#pragma once

#include <optional>

#include "ui/gestures.h"

namespace tt {

inline constexpr int kLogicHz = 50;
inline constexpr float kLogicStep = 1.f / kLogicHz;

class ConsolePreview;
class WebConsole;

struct ConsoleFrame {
    ConsolePreview* preview{};
    const uint16_t* pixels{};
    WebConsole* console{};
    int64_t (*clock)(){};
};

constexpr Rect aquarium_coordinates(PixelRect viewport)
{
    return {static_cast<float>(viewport.x), static_cast<float>(viewport.y),
            static_cast<float>(viewport.w), static_cast<float>(viewport.h)};
}

class AppFrame {
public:
    AppFrame(const BoardProfile& board, const Features& features, int width, int height,
             Settings& settings, Ecosystem& ecosystem, TouchMenu& menu, Gestures& gestures,
             AquariumClock& clock, NetworkClock& network, int64_t now);

    void begin(int64_t now, float elapsed);
    void poll_touch(TouchSample touch);
    bool apply_settings(bool screen_visible = true);
    bool holiday_save_due() const
    {
        return before_.celebrated_year != settings_.celebrated_year ||
               before_.lantern_unlocked != settings_.lantern_unlocked;
    }
    void refresh_viewport();
    unsigned local_minutes() const { return local_minutes_; }
    std::optional<unsigned> known_minutes() const { return known_minutes_; }
    void refresh_display_clock();
    uint8_t brightness();
    bool update_clock_layout();
    void confirm_feed();
    void step_ecosystem();
    void toggle_prism(int64_t when);

#if defined(TT_WEB_CONSOLE) || !defined(ESP_PLATFORM)
    bool update_console(WebConsole& console, bool enabled, bool provisioning_busy,
                        bool screen_visible, int64_t console_now);
#endif

    void prepare_display(bool clock_visible, float elapsed, int64_t companion_error_until,
                         std::optional<float> feed_hold = {});
    void draw(Canvas& canvas, const ConsoleFrame& console = {});

private:
    uint8_t scheduled_brightness();
    uint8_t show_brightness(uint8_t scheduled) const;
    void refresh_date();

    const BoardProfile& board_;
    const Features& features_;
    const int width_;
    const int height_;
    Settings& settings_;
    Ecosystem& ecosystem_;
    TouchMenu& menu_;
    Gestures& gestures_;
    AquariumClock& clock_;
    NetworkClock& network_;
    int64_t now_{};
    int64_t menu_activity_us_{};
    int64_t fade_start_us_{};
    uint8_t fade_from_{};
    uint8_t fade_target_{};
    uint64_t last_utc_{};
    unsigned local_minutes_{};
    unsigned last_minutes_{};
    uint32_t clock_edit_{};
    int64_t prism_notice_until_{};
    float accumulator_ = kLogicStep;
    Settings before_{};
    std::optional<ClockDate> date_;
    std::optional<unsigned> known_minutes_;
    std::optional<ClockDisplay> display_clock_;
    AquariumInteraction interaction_{};
};

}
