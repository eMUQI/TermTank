#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <sys/time.h>
#include <unistd.h>

#include "app/app_frame.h"
#include "bsp/frame_presenter.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_log.h"
#include "sys/net_ntp.h"

namespace tt {
namespace {

constexpr auto& profile = active_board_profile;
constexpr int width = 480;
constexpr int height = 480;
// The take opens this many seconds before 2027-01-01 00:00 in the device's local timezone. The countdown
// digits appear three seconds before midnight, which leaves time to step back after pressing a button.
constexpr time_t local_new_year = 1798761600;
constexpr float midnight = 8.f;
constexpr float drawer = midnight + kNewYearShowSeconds;
constexpr float greeting = drawer + 3.f;
constexpr float prize = greeting + 5.f;
constexpr float apply = prize + 2.5f;
constexpr float finale = apply + 2.5f;
constexpr float end = finale + kLanternShowSeconds;
constexpr float fade_in = .6f;

// Tall weeds frame the shells and short ones leave the middle open. Only the menu shows the residents. On stage
// the visiting fish play every part, because they know to dive below the shells.
void stage_tank(Ecosystem& tank, const Settings& settings, bool residents)
{
    constexpr float weed_heights[]{.46f, .33f, .43f, .20f, .10f, .13f, .12f, .15f, .10f};
    const auto bounds = aquarium_coordinates(aquarium_viewport(profile, width, height, settings));
    const auto cell = aquarium_cell(profile, width, height);
    const Vec size{static_cast<float>(cell.x), static_cast<float>(cell.y)};
    tank.init(profile, bounds, 2027, nullptr, size);
    auto scene = tank.save();
    std::copy(std::begin(weed_heights), std::end(weed_heights), scene.weed_heights.begin());
    scene.weed_count = std::size(weed_heights);
    if (!residents) scene.fish_count = 0;
    tank.init(profile, bounds, 2027, &scene, size);
}

enum class Remote { None, Take, Still };

Remote remote_input()
{
    static char line[10]{};
    static size_t used{};
    Remote result = Remote::None;
    char ch;
    while (read(STDIN_FILENO, &ch, 1) == 1) {
        if (ch == '\n') {
            if (used == 4 && std::memcmp(line, "TAKE", 4) == 0) result = Remote::Take;
            if (used == 5 && std::memcmp(line, "STILL", 5) == 0) result = Remote::Still;
            used = 0;
        } else if (ch != '\r' && used < sizeof(line)) {
            line[used++] = ch;
        }
    }
    return result;
}

// Still capture samples the frame prior to submission. Run-length encoding limits USB traffic.
void export_still(const uint16_t* pixels)
{
    constexpr int side = width;
    static char line[6 * side + 1];
    constexpr char hex[] = "0123456789abcdef";
    puts("STILL BEGIN");
    for (int y = 0; y < side; ++y) {
        int used = 0;
        for (int x = 0; x < side;) {
            const uint16_t color = pixels[y * width + x];
            int count = 1;
            while (count < 255 && x + count < side && pixels[y * width + x + count] == color) ++count;
            line[used++] = hex[count >> 4];
            line[used++] = hex[count & 15];
            for (int shift = 12; shift >= 0; shift -= 4) line[used++] = hex[(color >> shift) & 15];
            x += count;
        }
        line[used] = 0;
        printf("S%03d %s\n", y, line);
    }
    puts("STILL END");
}
void run_film()
{
    static BoardHal board;
    auto init = board.init();
    ESP_ERROR_CHECK(init.error);
    const auto features = features_for(profile, init.caps);
    auto* pixels = static_cast<uint16_t*>(heap_caps_aligned_alloc(CONFIG_ESP32S3_DATA_CACHE_LINE_SIZE,
        width * height * sizeof(uint16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    ESP_ERROR_CHECK(pixels ? ESP_OK : ESP_ERR_NO_MEM);
    static Canvas canvas(pixels, width, height);
    static FramePresenter presenter(board, canvas, pixels, width, height);
    ESP_ERROR_CHECK(board.set_brightness(kStandardBrightness));

    static Settings settings = default_settings_for(profile);
    settings.smart_night = false;
    settings.brightness_level = 1;
    settings.sonar_visible = false;
    settings.clock_enabled = true;
    static Ecosystem tank;
    stage_tank(tank, settings, false);
    static TouchMenu menu;
    menu.set_features(features);
    static Gestures gestures;
    static NetworkClock network;
    int64_t previous = esp_timer_get_time();
    static AquariumClock clock(0, previous);
    static AppFrame app(profile, features, width, height, settings, tank, menu, gestures, clock, network, previous);
    timeval eve{local_new_year - static_cast<time_t>(midnight) - settings.utc_offset_minutes * 60, 0};
    ESP_ERROR_CHECK(settimeofday(&eve, nullptr) == 0 ? ESP_OK : ESP_FAIL);
    clock.network_update(true);
    int64_t started = 0;
    int64_t pressed_at = 0;
    bool button_held = true;  // Ignore a button that is still down from power-on.
    uint8_t brightness = kStandardBrightness;
    unsigned frames = 0;
    int64_t drawing = 0;
    int64_t slowest = 0;
    bool first_frame = true;
    unsigned cue = 0;
    const auto select = [&](Pixels point) {
        menu.release(point, point, profile, width, height, tank, settings, app.local_minutes(), network);
    };

    usb_serial_jtag_vfs_set_rx_line_endings(ESP_LINE_ENDINGS_LF);
    ESP_LOGI("film", "Ready for take. Press KEY3 or PWR to start.");
    for (;;) {
        const int64_t now = esp_timer_get_time();
        const float elapsed = std::min(.133f, (now - previous) * .000001f);
        previous = now;
        const auto touch = board.read_touch();
        if (touch.pressed && !pressed_at) pressed_at = now;
        const bool released = !touch.pressed && !touch.cancelled && (pressed_at || touch.release_position);
        const bool retake = released && pressed_at && now - pressed_at >= 1'200'000;
        if (!touch.pressed || touch.cancelled) pressed_at = 0;
        const auto buttons = board.read_buttons();
        const bool button_down = buttons.feed || buttons.power;
        const bool button_pressed = button_down && !button_held;
        button_held = button_down;
        if (button_pressed) ESP_LOGI("film", "%s pressed", buttons.feed ? "KEY3" : "PWR");
        if (!started && !cue) clock.adjust(23 * 60 + 59, now, settings.utc_offset_minutes);
        const auto remote = remote_input();
        if (button_pressed || (!started && released) || retake || remote == Remote::Take) {
            started = now;
            cue = 0;
            frames = 0;
            drawing = slowest = 0;
            menu.close();
            settings.theme = profile.scene.default_theme;
            settings.lantern_unlocked = false;
            settings.celebrated_year = 0;
            stage_tank(tank, settings, false);
            timeval tv{local_new_year - static_cast<time_t>(midnight) - settings.utc_offset_minutes * 60, 0};
            ESP_ERROR_CHECK(settimeofday(&tv, nullptr) == 0 ? ESP_OK : ESP_FAIL);
            clock.network_update(true);
            ESP_LOGI("film", "Take started");
        }
        const float t = started ? (now - started) * .000001f : -1.f;
        // The fade from black confirms the button and gives the edit a clean opening.
        const auto target = static_cast<uint8_t>(kStandardBrightness * (started ? std::clamp(t / fade_in, 0.f, 1.f) : 1.f));
        if (target != brightness && board.set_brightness(target) == ESP_OK) brightness = target;
        app.begin(now, elapsed);
        if (started) {
            ++frames;
            if (cue == 0 && t >= drawer) {
                stage_tank(tank, settings, true);
                menu.open();
                ++cue;
                ESP_LOGI("film", "First show complete, year=%u, frames=%u, draw=%lld us, slowest=%lld us", settings.celebrated_year,
                         frames, drawing / frames, slowest);
            }
            if (cue == 1 && t >= greeting) { select({224, 115}); ++cue; }
            if (cue == 2 && t >= prize) {
                select({355, 400});
                ++cue;
                ESP_LOGI("film", "Card claimed, theme=%u unlocked=%u", settings.theme, settings.lantern_unlocked);
            }
            if (cue == 3 && t >= apply) {
                select({355, 400});
                ++cue;
                ESP_LOGI("film", "Gift applied, theme=%u", settings.theme);
            }
            if (cue == 4 && t >= finale) {
                while (tank.remove_fish(0)) {}
                select({118, 400});
                ++cue;
            }
            if (cue == 5 && t >= end) {
                started = 0;
                ESP_LOGI("film", "Ready for retake, year=%u menu=%u frames=%u, slowest=%lld us", settings.celebrated_year,
                         menu.visible(), frames, slowest);
            }
        }

        app.apply_settings();
        app.confirm_feed();
        const bool clock_visible = app.update_clock_layout();
        app.step_ecosystem();
        app.prepare_display(clock_visible, elapsed, 0);
        auto& back = presenter.canvas();
        const int64_t draw_start = esp_timer_get_time();
        app.draw(back);
        const int64_t draw_end = esp_timer_get_time();
        drawing += draw_end - draw_start;
        slowest = std::max(slowest, draw_end - draw_start);
        if (remote == Remote::Still) export_still(presenter.pixels());
        if (auto completed = presenter.finish()) ESP_ERROR_CHECK(completed->result);
        presenter.submit(first_frame, now, draw_start, draw_end);
        first_frame = false;
        const auto budget = profile.render.frame_interval_us - (esp_timer_get_time() - now);
        vTaskDelay(std::max<TickType_t>(1, pdMS_TO_TICKS(std::max<int64_t>(0, budget) / 1000)));
    }
}
}
}

extern "C" void app_main()
{
    tt::run_film();
}
