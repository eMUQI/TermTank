#include "aquarium.h"

#include "creatures.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <string_view>

namespace tt {
namespace {

constexpr float pi = std::numbers::pi_v<float>;
constexpr auto companion_gold = TT_RGB565(255, 209, 102);
constexpr auto companion_coral = TT_RGB565(255, 93, 143);

int round_pixel(float value)
{
    return static_cast<int>(std::lround(value));
}

Pixels pixel(Vec value)
{
    return {round_pixel(value.x), round_pixel(value.y)};
}

unsigned opacity(float amount)
{
    return static_cast<unsigned>(std::clamp(amount, 0.f, 1.f) * 255.f);
}

uint16_t particle_color(const Particle& particle, const ThemePalette& theme)
{
    switch (particle.kind) {
    case ParticleKind::Food: return particle.gold ? companion_gold : theme.food_color;
    case ParticleKind::Debris: return theme.seaweed_tip;
    case ParticleKind::Feedback:
        return particle.glyph[0] == '+' ? theme.slots[COLOR_SLOT_GOLD] : theme.slots[COLOR_SLOT_CORAL];
    case ParticleKind::Trail: return theme.slots[particle.variant == 1 ? COLOR_SLOT_GOLD : COLOR_SLOT_ACCENT];
    case ParticleKind::Monologue: return theme.hud_text;
    case ParticleKind::Bubble:
    case ParticleKind::Splash:
    case ParticleKind::MealBubble: return theme.bubble_color;
    }
    return theme.bubble_color;
}

struct Drift {
    Pixels origin{};
    PixelFraction fraction{};

    Pixels nearest() const
    {
        return {origin.x + (fraction.x >= 128), origin.y + (fraction.y >= 128)};
    }
};

struct DriftPattern {
    int radius;
    unsigned vertical_step_sec;
};

constexpr DriftPattern clock_drift{6, 31};
constexpr DriftPattern weed_drift{4, 79};

Drift pixel_shift(const Ecosystem& ecosystem, const BoardProfile& profile, DriftPattern pattern)
{
    const unsigned interval = profile.render.pixel_shift_interval_sec;
    const int radius = pattern.radius;
    if (!profile.hardware.is_amoled || !interval || !radius) {
        return {};
    }
    const auto axis = [&](unsigned seconds) {
        const auto time = ecosystem.running_seconds();
        const int step = (time / seconds + radius) % (4 * radius);
        const float phase = (time % seconds + ecosystem.fraction_of_second()) / seconds;
        const float progress = seconds < interval ? phase : std::clamp((phase - .25f) * 2.f, 0.f, 1.f);
        const int part = round_pixel(progress * 256.f);
        return step < 2 * radius ? (step - radius) * 256 + part : (3 * radius - step) * 256 - part;
    };
    const int x = axis(interval);
    const int y = axis(pattern.vertical_step_sec);
    return {{x >> 8, y >> 8}, {static_cast<uint8_t>(x), static_cast<uint8_t>(y)}};
}

void background(Canvas& canvas, const BoardProfile& profile, int w, int h,
                const ThemePalette& theme, bool prism)
{
    canvas.full_view();
    canvas.clear(prism ? 0 : theme.bg_amoled);
    if (prism || !profile.render.use_water_gradient) {
        return;
    }
    for (int y = 0; y < h; ++y) {
        auto color = mix565(theme.bg_lcd_top, theme.bg_lcd_bottom, 255 * y / std::max(1, h - 1));
        if (y % 4 == 0) {
            color = mix565(color, theme.scanline_tint, 36);
        }
        canvas.rect({0, y, w, 1}, color);
    }
}

void surface(Canvas& canvas, PixelRect viewport, bool round, bool gradient, bool caustics,
             const ThemePalette& theme, Daypart daypart, double elapsed)
{
    constexpr int step = 4;
    constexpr float frequency = 0.045f;
    const float sine_step = std::sin(step * frequency);
    const float cosine_step = std::cos(step * frequency);
    const int center_x = viewport.x + viewport.w / 2;
    const int reach = round ? static_cast<int>(std::sqrt(6.f * viewport.w)) + step : viewport.w;
    const int left = viewport.x + std::max(0, (center_x - reach - viewport.x) / step * step);
    const int right = std::min(viewport.x + viewport.w, center_x + reach);
    const float phase = left * frequency + static_cast<float>(std::fmod(elapsed, 2.0 * pi / 1.6) * 1.6);
    float sine = std::sin(phase);
    float cosine = std::cos(phase);
    const auto height = [&](float value) { return viewport.y + static_cast<int>(4.5f + 1.6f * value); };
    const bool dusk = daypart == Daypart::Dusk;
    const auto ink = theme.slots[dusk ? COLOR_SLOT_GOLD : COLOR_SLOT_SECONDARY];
    const unsigned alpha = dusk ? 128 : caustics ? 150 : 90;
    const uint16_t color = gradient ? ink : mix565(theme.bg_amoled, ink, alpha);
    const unsigned draw_alpha = gradient ? alpha : 255;
    int start = left;
    int y = height(sine);
    for (int x = left + step; x <= right; x += step) {
        const float next_sine = sine * cosine_step + cosine * sine_step;
        cosine = cosine * cosine_step - sine * sine_step;
        sine = next_sine;
        const int next_y = height(sine);
        if (next_y != y) {
            const int midpoint = x - step / 2;
            canvas.rect({start, y, midpoint - start, 1}, color, draw_alpha);
            start = midpoint;
            y = next_y;
        }
    }
    canvas.rect({start, y, right - start, 1}, color, draw_alpha);
    if (caustics) {
        constexpr int count = 9;
        const float t = static_cast<float>(elapsed);
        for (int i = 0; i < count; ++i) {
            const float phase = i * 1.7f;
            const unsigned shine = opacity(std::sin(t * 1.3f + phase) * 0.35f);
            if (shine == 0) {
                continue;
            }
            const int x = viewport.x + (2 * i + 1) * viewport.w / (2 * count) +
                          round_pixel(6.f * std::sin(t * 0.22f + phase));
            const int depth = 10 + (i * 13) % 35;
            canvas.rect({x, viewport.y + 5 + depth, i % 2 == 0 ? 2 : 4, 1}, ink, shine);
        }
    }
}

void plankton(Canvas& canvas, const Ecosystem& ecosystem, bool round, uint16_t color)
{
    constexpr int count = 12;
    const auto water = ecosystem.water_bounds();
    const float t = static_cast<float>(ecosystem.elapsed());
    for (int i = 0; i < count; ++i) {
        const float phase = i * 2.399963f;
        const float x = water.x + water.w * (((i * 7) % count + .5f) / count);
        const float floor = ecosystem.floor_at(x);
        const float top = round ? water.y + water.h - (floor - water.y) : water.y;
        const float depth = floor - top;
        const float speed = 3.f + ((i * 5) % 11) * .4f;
        const float offset = depth * (((i * 5) % count + .5f) / count);
        const float y = top + std::fmod(offset + t * speed, depth);
        const float sway = 4.f * std::sin(t * .5f + phase);
        const float alpha = .38f * (.6f + .4f * std::sin(t * 2.f + phase));
        canvas.rect({round_pixel(x + sway), round_pixel(y), 2, 2}, color, opacity(alpha));
    }
}

void sand(Canvas& canvas, const Ecosystem& ecosystem, const BoardProfile& profile,
          const ThemePalette& theme, Pixels shift, FontFace face, bool prism)
{
    const Rect water = ecosystem.water_bounds();
    const Rect vp = ecosystem.viewport();
    const int line_height = Canvas::line_height(face);
    const unsigned alpha = prism ? 140 : 180;
    constexpr std::string_view grains[] = {".", ",", "~", "_", "·"};
    if (profile.hardware.shape == SCREEN_SHAPE_ROUND) {
        const float radius = std::min(vp.w, vp.h) / 2.f - 11.f;
        constexpr int grain_count = 42;
        for (int i = 0; i < grain_count; ++i) {
            const float angle = pi * (.10f + .80f * i / (grain_count - 1));
            const float distance = radius - (i * 13 % 9);
            const int x = round_pixel(vp.x + vp.w / 2.f + std::cos(angle) * distance) + shift.x;
            const int y = round_pixel(vp.y + vp.h / 2.f + std::sin(angle) * distance) + shift.y;
            canvas.centered(x, y - line_height / 2, grains[i % 5], face, theme.sand_color, alpha);
        }
        return;
    }

    const int floor = round_pixel(water.y + water.h) + shift.y;
    const int left = round_pixel(water.x) + shift.x;
    const int right = left + round_pixel(water.w);
    for (int i = 0, x = left; x < right; ++i, x += 10 + (i * 13 % 16)) {
        const int y = floor + 2 + (i * 23 % 11);
        canvas.centered(x, y - line_height / 2, grains[i % 5], face, theme.sand_color, alpha);
    }
    if (profile.scene.has_wide_aquascape && !prism) {
        constexpr std::string_view reef =
            "     _/\\__\n"
            "   _/:::::\\_\n"
            "  /::/   \\::\\\n"
            " /::|     |::\\\n"
            "/:::|     |:::\\\n"
            "####|_____|####";
        canvas.text({12 * round_pixel(vp.w) / profile.ui.ref_width, floor - 6 * line_height + 6},
                    reef, face, theme.sand_color, 225);
    }
}

void sonar(Canvas& canvas, int w, int h, const ThemePalette& theme, double elapsed, Pixels shift)
{
    constexpr float turn = 2.f * pi;
    constexpr int tick_count = 24;
    constexpr int sweep_segments = 14;
    constexpr float sweep_step = .045f;
    constexpr float tick_wake = .6f;
    const float radius = std::min(w, h) / 2.f - 7.f;
    const int cx = w / 2 + shift.x;
    const int cy = h / 2 + shift.y;
    const float head = static_cast<float>(std::fmod(elapsed, 8.0) / 8.0) * turn;
    const uint16_t highlight = theme.slots[COLOR_SLOT_PRIMARY];
    static const auto directions = [] {
        std::array<Point, tick_count> result{};
        for (int i = 0; i < tick_count; ++i) {
            const float angle = turn * i / tick_count;
            result[i] = {std::cos(angle), std::sin(angle)};
        }
        return result;
    }();
    const auto point = [cx, cy](Point direction, float r) {
        return Point{cx + direction.x * r, cy + direction.y * r};
    };
    for (int i = 0; i < tick_count; ++i) {
        const float angle = turn * i / tick_count;
        const float behind = head >= angle ? head - angle : head - angle + turn;
        const float inner = radius - (i % 6 == 0 ? 9.f : 4.f);
        const auto direction = directions[i];
        if (behind < tick_wake) {
            canvas.stroke(point(direction, inner), point(direction, radius), 1.5f, highlight,
                          opacity(.9f * (1.f - behind / tick_wake)));
        } else {
            canvas.line({cx + round_pixel(direction.x * inner), cy + round_pixel(direction.y * inner)},
                        {cx + round_pixel(direction.x * radius), cy + round_pixel(direction.y * radius)},
                        theme.hud_muted, 139);
        }
    }

    const float sine_step = std::sin(sweep_step);
    const float cosine_step = std::cos(sweep_step);
    Point direction{std::cos(head), std::sin(head)};
    auto tip = point(direction, radius - 2.f);
    for (int i = 0; i < sweep_segments; ++i) {
        direction = {direction.x * cosine_step + direction.y * sine_step,
                     direction.y * cosine_step - direction.x * sine_step};
        const auto tail = point(direction, radius - 2.f);
        canvas.stroke(tail, tip, 2.f, highlight, opacity(.55f * (1.f - static_cast<float>(i) / sweep_segments)));
        tip = tail;
    }
}

void weeds(Canvas& canvas, const Ecosystem& ecosystem, const ThemePalette& theme, FontFace face,
           bool glow, bool front, const BoardProfile& profile, Drift drift, bool festive)
{
    constexpr int filtered_root_segments = 2;
    const int height = Canvas::line_height(face);
    const unsigned alpha = (front ? 242 : 255) * (ecosystem.night() && !festive ? 55 : 100) / 100;
    const auto plants = ecosystem.weeds();
    for (size_t index = 0; index < plants.size(); ++index) {
        const Seaweed& weed = plants[index];
        if (weed.front != front) {
            continue;
        }
        const bool distant = profile.render.tint_distant_weeds && !front && (index == 1 || index == 5 || index == 7);
        const unsigned weed_alpha = distant ? alpha * 65 / 100 : alpha;
        const auto tint = [&](uint16_t color) { return distant ? mix565(color, TT_RGB565(28, 95, 138), 89) : color; };
        const uint16_t stem_color = tint(theme.seaweed_base);
        const uint16_t tip_color = tint(theme.seaweed_tip);
        const int segments = std::max(1, round_pixel(weed.height / (height * .73f)));
        const bool tip_flip = static_cast<int>(ecosystem.elapsed() * 1.4 + weed.phase) % 2 != 0;
        for (int i = 0; i < segments; ++i) {
            const float along = segments == 1 ? .5f : static_cast<float>(i) / (segments - 1);
            auto position = ecosystem.weed_point(weed, along);
            PixelFraction fraction = drift.fraction;
            if (i >= filtered_root_segments) {
                position.x += fraction.x / 256.f;
                position.y += fraction.y / 256.f;
                fraction = {};
            }
            const Pixels point = pixel(position);
            const auto color = mix565(stem_color, tip_color, opacity(along));
            const bool flipped = i == segments - 1 ? tip_flip : i % 2 != 0;
            const float root = profile.hardware.is_amoled ? std::max(0.f, 1.f - 4.f * along) : 0.f;
            const unsigned segment_alpha = round_pixel(weed_alpha * (1.f - .35f * root));
            canvas.centered(point.x + drift.origin.x, point.y + drift.origin.y - height / 2,
                            flipped ? ")" : "(", face, color, segment_alpha, glow, fraction);
        }
    }
}

void draw_fish(Canvas& canvas, const Ecosystem& ecosystem, const Fish& fish, const ThemePalette& theme,
               FontFace face, bool glow, bool night, Pixels shift, float fade = 1.0f)
{
    const auto& species = TT_SPECIES[fish.species];
    const bool neon_evo = fish.stage() == STAGE_NEON_EVO;
    const bool garden_eel = fish.species == SPECIES_GARDEN_EEL;
    CreaturePose pose{
        .center = {fish.position.x, fish.position.y},
        .unit = static_cast<float>(Canvas::advance('o', face)),
        .size = fish.body_scale(),
        .pitch = fish.species == SPECIES_CRAB ? 0.f : fish.pitch,
        .squeeze = fish.turn_width(),
        .beat = fish.swim_phase(),
        .time = fish.clock(),
        .pulse = fish.pulse(),
        .facing_right = fish.faces_right(),
        .special = fish.special_pose(),
        .seed = fish.art_seed(),
        .night = night,
        .neon_evo = neon_evo,
        .body_stage = fish.body_stage(),
    };
    if (fish.species == SPECIES_SEAHORSE) {
        pose.seahorse_peck_offset = fish.seahorse_peck_offset();
    }
    if (garden_eel) {
        pose.size = ecosystem.eel_scale();
        pose.center.x += shift.x;
        pose.center.y += shift.y - kGardenEelCenterAboveFloorPx * pose.size;
        pose.eel_extension = fish.eel_extension();
        pose.eel_lean = fish.eel_lean();
        const auto layout = garden_eel_layout(pose.body_stage);
        for (unsigned i = 0; i < layout.count; ++i) {
            const float dx = layout.offset(i) * pose.size;
            pose.eel_floor_offsets[i] = ecosystem.floor_at(fish.position.x + dx) - fish.position.y;
        }
    }
    const unsigned flash = opacity(fish.knock_flash() * 0.75f);
    const auto lit = [&](uint16_t color) { return flash == 0 ? color : mix565(color, 0xffffu, flash); };
    const auto brighten = [&](uint16_t color) { return neon_evo ? mix565(color, 0xffffu, 56) : color; };
    const CreatureColors colors{
        .body = lit(brighten(theme.slots[species.color_slot])),
        .accent = lit(brighten(theme.slots[species.accent_slot])),
        .detail = theme.hud_text,
        .eye = neon_evo ? theme.slots[COLOR_SLOT_GOLD] : theme.hud_text,
        .alpha = opacity(fish.glow(night) * fade),
        .sand = theme.sand_color,
    };
    draw_creature(canvas, fish.species, pose, colors, face, glow);
}

void particles(Canvas& canvas, const Ecosystem& ecosystem, const ThemePalette& theme,
               float scale, bool prism, bool glow)
{
    constexpr float food_radii[] = {1.8f, 2.4f, 2.9f};
    constexpr auto particle_face = FontFace::EcoSmall;
    for (const Particle& particle : ecosystem.particles()) {
        const auto color = particle_color(particle, theme);
        const bool bubble = particle.kind == ParticleKind::Bubble;
        const bool trail = particle.kind == ParticleKind::Trail;
        const float twinkle = trail ? 0.55f + 0.45f * std::abs(std::sin(9.0f * particle.age + particle.twinkle_phase())) : 1.0f;
        const unsigned alpha = bubble ? (prism ? 217u : 140u) : opacity(particle.opacity() * twinkle);
        if (particle.kind == ParticleKind::Food) {
            canvas.dot({particle.position.x, particle.position.y}, food_radii[particle.variant] * scale,
                       color, alpha, glow);
            continue;
        }
        if (particle.kind == ParticleKind::Splash) {
            canvas.dot({particle.position.x, particle.position.y}, 1.3f * scale, color, alpha);
            continue;
        }
        const bool highlight = glow && (trail || particle.kind == ParticleKind::Feedback);
        const auto p = pixel(particle.position);
        canvas.centered(p.x, p.y - Canvas::line_height(particle_face) / 2, particle.glyph,
                        particle_face, color, alpha, highlight);
    }
    constexpr Point semicircle[]{
        {1.f, 0.f}, {.965926f, .258819f}, {.866025f, .5f}, {.707107f, .707107f},
        {.5f, .866025f}, {.258819f, .965926f}, {0.f, 1.f}, {-.258819f, .965926f},
        {-.5f, .866025f}, {-.707107f, .707107f}, {-.866025f, .5f}, {-.965926f, .258819f}, {-1.f, 0.f},
    };
    const uint16_t ripple_color = theme.slots[COLOR_SLOT_PRIMARY];
    for (const Ripple& ripple : ecosystem.ripples()) {
        for (int ring = 0; ring < Ripple::ring_count; ++ring) {
            const float age = ripple.age - Ripple::ring_interval * ring;
            if (age < 0.f || age >= Ripple::ring_seconds) {
                continue;
            }
            const float progress = age / Ripple::ring_seconds;
            const float radius = std::lerp(12.f, 108.f, progress) * scale;
            const unsigned alpha = opacity(.85f * (1.f - progress));
            for (float side : {-1.f, 1.f}) {
                Point points[std::size(semicircle)];
                for (size_t i = 0; i < std::size(points); ++i) {
                    points[i] = {ripple.position.x + semicircle[i].x * radius,
                                 ripple.position.y + semicircle[i].y * radius * side};
                }
                canvas.polyline(points, std::size(points), 1.6f * scale, ripple_color, alpha);
            }
        }
    }
}

void slash(Canvas& canvas, const AquariumInteraction& interaction, uint16_t color, bool glow)
{
    for (const auto& segment : interaction.slash_trail) {
        const unsigned alpha = opacity(1.f - static_cast<float>(interaction.time - segment.time) / kSlashLifeUs);
        if (alpha == 0) {
            continue;
        }
        const Pixels from = pixel(segment.from);
        const Pixels to = pixel(segment.to);
        if (glow) {
            const bool horizontal = std::abs(to.x - from.x) >= std::abs(to.y - from.y);
            const int dx = horizontal ? 0 : 1;
            const int dy = horizontal ? 1 : 0;
            canvas.line({from.x - dx, from.y - dy}, {to.x - dx, to.y - dy}, color, alpha / 4);
            canvas.line({from.x + dx, from.y + dy}, {to.x + dx, to.y + dy}, color, alpha / 4);
        }
        canvas.line(from, to, color, alpha);
    }
}

namespace new_year {
constexpr uint16_t gold = TT_RGB565(255, 204, 96);
constexpr uint16_t amber = TT_RGB565(255, 140, 48);
constexpr uint16_t warm_white = TT_RGB565(255, 243, 203);
constexpr uint16_t ruby = TT_RGB565(255, 86, 103);
constexpr float tau = 6.2831853f;

float smooth(float x)
{
    x = std::clamp(x, 0.f, 1.f);
    return x * x * (3.f - 2.f * x);
}

// The show is a pure function of time, so every star reads its character from a hash.
float noise(unsigned n)
{
    n = (n ^ (n >> 15)) * 0x2c1b3c6du;
    n = (n ^ (n >> 12)) * 0x297a2d39u;
    return static_cast<float>((n ^ (n >> 15)) & 0xffff) / 65535.f;
}

// Visiting fish are drawn separately from the resident ecosystem and never enter its save. They cruise
// in open water, then dive below the shells and watch until the show ends.
void visitors(Canvas& canvas, PixelRect view, const Ecosystem& tank, const ThemePalette& theme,
              FontFace face, bool glow, bool night, float t)
{
    struct Guest {
        SpeciesId species;
        float x, sweep, rate, lag, open, deep, size;
    };
    constexpr float school = .24f;
    constexpr std::array guests{
        Guest{SPECIES_SILVERFISH, .40f, .20f, school, .00f, .500f, .765f, .92f},
        Guest{SPECIES_JELLYFISH, .80f, .02f, .31f, 1.2f, .530f, .755f, .86f},
        Guest{SPECIES_TURTLE, .25f, .11f, .13f, .40f, .690f, .875f, .84f},
        Guest{SPECIES_SILVERFISH, .52f, .20f, school, .16f, .535f, .795f, .80f},
        Guest{SPECIES_SILVERFISH, .47f, .20f, school, .10f, .450f, .725f, .86f},
        Guest{SPECIES_CRAB, .63f, .06f, .17f, 2.6f, .900f, .900f, .80f},
        Guest{SPECIES_SILVERFISH, .35f, .20f, school, .24f, .565f, .822f, .74f},
        Guest{SPECIES_SILVERFISH, .30f, .20f, school, .30f, .460f, .728f, .78f},
    };
    const float remaining = tank.fireworks_remaining();
    const float age = tank.fireworks_duration() - remaining;
    const float dive = remaining > 0.f ? std::min(smooth(age / 2.4f), smooth(remaining / 2.4f)) : 0.f;
    const size_t limit = std::min(view.w, view.h) < 260 ? 6 : guests.size();
    for (size_t i = 0; i + tank.fish().size() < limit; ++i) {
        const auto& guest = guests[i];
        const auto& fish = TT_SPECIES[guest.species];
        const float phase = std::fmod(t * guest.rate - guest.lag + tau, tau);
        const float bob = .010f * std::sin(.9f * t + 1.7f * i);
        CreaturePose pose;
        pose.center = {view.x + view.w * (guest.x + guest.sweep * std::sin(phase)),
                       view.y + view.h * (std::lerp(guest.open, guest.deep, dive) + bob)};
        pose.unit = Canvas::advance('o', face);
        pose.size = guest.size;
        // Jellyfish and crabs never turn. Other visitors flip as quickly as the residents do.
        if (fish.directional) {
            constexpr float half_turn = .15f;
            const float to_reversal = std::abs(std::cos(phase)) / guest.rate;
            pose.facing_right = std::cos(phase) > 0;
            pose.squeeze = std::clamp(to_reversal / half_turn, .25f, 1.f);
            pose.pitch = .10f * std::cos(.9f * t + 1.7f * i) + .45f * dive * (1.f - dive) * (age < remaining ? 1.f : -1.f);
        }
        pose.beat = t + .7f * i;
        pose.time = t;
        pose.seed = i * .51f;
        pose.night = night;
        draw_creature(canvas, guest.species, pose, {theme.slots[fish.color_slot], theme.slots[fish.accent_slot],
                      theme.hud_text, theme.hud_text, 220, theme.sand_color}, face, glow);
    }
}

struct Powder {
    uint16_t hot, rim, ember;
};

// Stars leave on a sphere, brake in the water and then sink at a steady speed. Each trail joins places the
// star has really been, so it is long while the star is fast and bends as the star starts to fall.
void burst(Canvas& c, Point center, float radius, int stars, float age, const Powder& powder, bool willow, unsigned seed)
{
    const float life = willow ? 3.9f : 2.9f;
    if (age < 0.f || age >= life) return;
    const float drag = willow ? 1.9f : 2.8f;
    const float sinking = radius * (willow ? .36f : .20f);
    const float memory = willow ? .72f : .36f;
    struct Flight {
        float reach, drop;
    };
    const auto flight = [&](float t) -> Flight {
        t = std::max(t, 0.f);
        const float braked = (1.f - std::exp(-drag * t)) / drag;
        return {braked * drag * radius, sinking * (t - braked)};
    };
    const Flight now = flight(age);
    const Flight recent = flight(age - memory * .4f);
    const Flight old = flight(age - memory);
    const float tilt = tau * noise(seed * 31u + 7u);
    const float tilt_x = std::cos(tilt);
    const float tilt_y = std::sin(tilt);
    const float width = std::clamp(radius / 40.f, 1.f, 2.3f);
    const float cooling = smooth((age - .6f * life) / (.4f * life));
    const auto tone = mix565(mix565(powder.hot, powder.rim, opacity(age / .4f)), powder.ember, opacity(cooling));
    const auto trail_tone = mix565(powder.rim, powder.ember, opacity(.35f + .65f * cooling));

    for (int i = 0; i < stars; ++i) {
        const unsigned id = seed * 257u + i * 3u;
        const float span = life * (.62f + .38f * noise(id));
        if (age >= span) continue;
        const float up = 1.f - (2.f * i + 1.f) / stars;
        const float ring = std::sqrt(1.f - up * up);
        const float turn = 2.3999632f * i + seed;
        const float side = ring * std::cos(turn);
        const float toward = ring * std::sin(turn);
        const float push = .84f + .20f * noise(id + 1u);
        const float weight = .8f + .4f * noise(id + 2u);
        const Point way{(side * tilt_x - up * tilt_y) * push, (side * tilt_y + up * tilt_x) * push};
        const auto at = [&](const Flight& f) -> Point {
            return {center.x + way.x * f.reach, center.y + way.y * f.reach + f.drop * weight};
        };
        const float left = 1.f - age / span;
        const bool crackles = left < .42f && i % 3 == 0;
        float light = std::min(1.f, 3.2f * left) * (.84f + .16f * toward);
        if (crackles) light *= .3f + .7f * noise(id + 97u * static_cast<unsigned>(age * 15.f));
        // Coarse steps keep the canvas falloff cache warm.
        const unsigned alpha = std::min(255u, (opacity(light) + 12u) / 24u * 24u);
        if (alpha == 0) continue;
        const Point head = at(now);
        const Point middle = at(recent);
        c.stroke(at(old), middle, width * .7f, trail_tone, alpha / 2);
        c.stroke(middle, head, width, tone, alpha);
        if (crackles && i % 2 == 0 && radius > 40.f) {
            const Pixels whole{static_cast<int>(std::floor(head.x)), static_cast<int>(std::floor(head.y))};
            const PixelFraction part{static_cast<uint8_t>((head.x - whole.x) * 255.f),
                                     static_cast<uint8_t>((head.y - whole.y) * 255.f)};
            c.centered(whole.x, whole.y - 6, i % 4 ? "+" : "*", FontFace::EcoSmall, powder.hot, alpha, false, part);
        } else if (toward > .1f) {
            c.dot(head, width * .9f, mix565(tone, powder.hot, 150), alpha);
        }
    }
    constexpr float flash = .22f;
    if (age < flash) {
        const float glare = 1.f - age / flash;
        constexpr auto glare_tone = TT_RGB565(255, 216, 150);
        for (int layer = 6; layer > 0; --layer) {
            c.dot(center, radius * .032f * layer, glare_tone, opacity(glare * glare * .14f));
        }
    }
}

// A shell climbs as one small light that slows and dims on the way up. It has no solid tail. The sparks it
// sheds stay where they left it, drift, fall and go out one by one, even after the shell has opened.
void climb(Canvas& c, Point from, Point to, float age, float lift, float scale, const Powder& powder, unsigned seed)
{
    constexpr int sparks = 26;
    constexpr float longest = .75f;
    if (age < 0.f || age > lift + longest) return;
    const auto at = [&](float time) -> Point {
        const float p = std::clamp(time / lift, 0.f, 1.f);
        const float rest = (1.f - p) * (1.f - p);
        return {std::lerp(from.x, to.x, p), std::lerp(to.y, from.y, rest)};
    };
    for (unsigned i = 0; i < sparks; ++i) {
        const unsigned id = seed * 131u + i * 5u;
        const float shed = lift * .94f * (i + noise(id)) / sparks;
        const float old = age - shed;
        const float span = longest * (.40f + .60f * noise(id + 1u));
        if (old < 0.f || old >= span) continue;
        const Point origin = at(shed);
        const float left = 1.f - old / span;
        const float glint = .55f + .45f * noise(id + 97u * static_cast<unsigned>(age * 18.f));
        const float drift = (noise(id + 2u) - .5f) * 34.f * scale * old;
        const float sink = (10.f * old + 46.f * old * old) * scale;
        c.dot({origin.x + drift, origin.y + sink}, scale * (.8f + .7f * noise(id + 3u)),
              mix565(powder.rim, powder.hot, opacity(left * .6f)), std::min(255u, (opacity(1.4f * left * glint) + 12u) / 24u * 24u));
    }
    if (age < lift) {
        const float p = age / lift;
        const float light = std::min(1.f, 8.f * p) * (1.f - .8f * smooth((p - .62f) / .38f));
        c.dot(at(age), 1.6f * scale, mix565(powder.rim, powder.hot, 190), opacity(light), true);
    }
}

struct Cue {
    float opens;
    short x, y, radius;
    uint8_t powder;
    bool willow;
};

// Coordinates sit on a 480 px stage. The clock keeps the band above and the fish keep the band below.
constexpr Cue midnight_score[]{
    {.60f, 240, 254, 106, 0, false},
    {1.80f, 112, 268, 68, 1, false}, {2.15f, 368, 262, 72, 2, false},
    {3.50f, 240, 246, 92, 3, false}, {4.35f, 86, 272, 52, 0, false}, {4.60f, 396, 268, 54, 1, false},
    {5.60f, 160, 246, 76, 2, false}, {6.20f, 330, 262, 70, 0, false},
    {7.50f, 240, 236, 104, 0, true},
    {8.90f, 90, 268, 56, 1, false}, {9.10f, 390, 268, 56, 1, false},
    {10.40f, 240, 256, 88, 3, false}, {11.20f, 130, 252, 64, 2, false}, {11.50f, 352, 252, 64, 1, false},
    {13.00f, 74, 286, 44, 0, false}, {13.18f, 157, 266, 50, 2, false}, {13.36f, 240, 254, 54, 1, false},
    {13.54f, 323, 266, 50, 2, false}, {13.72f, 406, 286, 44, 0, false},
    {15.00f, 330, 248, 84, 3, false}, {15.60f, 146, 254, 84, 1, false},
    {16.90f, 240, 250, 98, 2, false},
    {18.50f, 240, 236, 110, 0, true},
    {19.00f, 108, 252, 86, 0, true}, {19.00f, 372, 252, 86, 0, true},
    {19.60f, 240, 266, 74, 3, false},
};
constexpr Cue lantern_score[]{
    {.70f, 240, 250, 108, 0, false},
    {1.90f, 120, 262, 76, 1, false}, {1.90f, 360, 262, 76, 1, false},
    {3.30f, 240, 236, 104, 0, true},
    {4.70f, 90, 268, 54, 2, false}, {4.90f, 390, 268, 54, 2, false},
    {6.00f, 166, 250, 78, 3, false}, {6.60f, 322, 262, 72, 0, false},
    {7.90f, 406, 284, 44, 0, false}, {8.08f, 323, 266, 50, 2, false}, {8.26f, 240, 254, 54, 1, false},
    {8.44f, 157, 266, 50, 2, false}, {8.62f, 74, 286, 44, 0, false},
    {10.00f, 240, 252, 102, 1, false}, {10.90f, 104, 260, 64, 2, false}, {11.10f, 376, 260, 64, 2, false},
    {12.60f, 170, 250, 80, 0, false}, {13.00f, 310, 250, 80, 3, false},
    {14.60f, 240, 236, 112, 0, true},
    {15.10f, 106, 250, 88, 0, true}, {15.10f, 374, 250, 88, 0, true},
    {15.70f, 240, 268, 74, 1, false},
};

void draw_show(Canvas& c, PixelRect view, float time, bool lantern)
{
    constexpr Powder midnight_powders[]{
        {warm_white, gold, amber},
        {warm_white, TT_RGB565(86, 244, 219), TT_RGB565(80, 160, 255)},
        {warm_white, TT_RGB565(202, 140, 255), TT_RGB565(255, 120, 200)},
        {warm_white, ruby, amber},
    };
    constexpr Powder lantern_powders[]{
        {warm_white, gold, amber},
        {warm_white, TT_RGB565(255, 92, 64), TT_RGB565(255, 170, 64)},
        {warm_white, TT_RGB565(255, 232, 172), gold},
        {warm_white, ruby, amber},
    };
    const float scale = std::min(view.w, view.h) / 480.f;
    const auto score = lantern ? std::span<const Cue>(lantern_score) : std::span<const Cue>(midnight_score);
    unsigned seed = lantern ? 101 : 1;
    for (const auto& cue : score) {
        ++seed;
        const float lift = std::min(cue.opens, 1.15f);
        const float age = time - cue.opens;
        if (age < -lift) continue;
        const auto& powder = (lantern ? lantern_powders : midnight_powders)[cue.powder];
        const Point center{view.x + cue.x * view.w / 480.f, view.y + cue.y * view.h / 480.f};
        // Shells leave from near the middle and lean outward, so the braking climb becomes an arc.
        const float lean = view.w * (.16f * (.5f - cue.x / 480.f) + (seed % 2 ? .055f : -.055f));
        climb(c, {center.x + lean, view.y + view.h * .88f}, center, age + lift, lift, std::max(.7f, scale), powder, seed);
        if (age < 0.f) continue;
        const float radius = cue.radius * scale;
        const int stars = std::clamp(static_cast<int>(radius * .62f) + 8, 14, cue.willow ? 54 : 70);
        burst(c, center, radius, stars, age, powder, cue.willow, seed);
        // Large shells carry a small heart in the next color.
        if (cue.radius > 80 && !cue.willow) {
            const auto& heart = (lantern ? lantern_powders : midnight_powders)[(cue.powder + 3) % 4];
            burst(c, center, radius * .46f, stars / 3, age, heart, false, seed + 50);
        }
    }
}

} // namespace new_year

void new_year_notice(Canvas& canvas, const BoardProfile& profile, int w, int h, int year,
                     float remaining, const ThemePalette& theme, Translation tr)
{
    const auto face = profile.ui.compact ? FontFace::UiSmall : FontFace::UiCompact;
    const bool round = profile.hardware.shape == SCREEN_SHAPE_ROUND;
    const int max_width = round ? w * 3 / 4 : w - 12;
    char title[80];
    std::snprintf(title, sizeof(title), tr("◆ %d 元旦快乐", "◆ %d Happy New Year"), year);
    const auto hint = tr("上滑打开礼遇", "Swipe up for gift");
    char line[128];
    std::snprintf(line, sizeof(line), "%s · %s", title, hint);
    const bool split = Canvas::measure(line, face).x + 20 > max_width;
    const int width = 20 + (split ? std::max(Canvas::measure(title, face).x, Canvas::measure(hint, face).x)
                                  : Canvas::measure(line, face).x);
    const int height = Canvas::line_height(face);
    const int bottom = round ? h * 83 / 100 : h - 8;
    const PixelRect pill{(w - width) / 2, bottom - height * (split ? 2 : 1) - 10,
                         width, height * (split ? 2 : 1) + 10};
    const auto alpha = opacity(std::min(1.f, remaining));
    constexpr auto gold = TT_RGB565(255, 209, 102);
    canvas.round_rect(pill, pill.h / 2, mix565(theme.menu_bg, gold, 42), alpha);
    canvas.round_outline(pill, pill.h / 2, gold, alpha);
    canvas.centered(w / 2, pill.y + 5, split ? title : line, face, gold, alpha);
    if (split) {
        canvas.centered(w / 2, pill.y + 5 + height, hint, face, gold, alpha);
    }
}

void prism_notice(Canvas& canvas, const BoardProfile& profile, int w, int h, const ThemePalette& theme,
                  bool prism, float remaining_seconds, Translation tr)
{
    const std::string_view message = prism ? tr("棱镜模式 · 再长按 1 秒退出", "Prism · Hold 1s to exit")
                                           : tr("已退出棱镜模式", "Prism off");
    const auto face = profile.ui.compact ? FontFace::UiSmall : FontFace::UiLarge;
    const Pixels size = Canvas::measure(message, face);
    const int padding_x = profile.ui.compact ? 12 : 20;
    const int padding_y = profile.ui.compact ? 6 : 10;
    const PixelRect box{(w - size.x) / 2 - padding_x, (h - size.y) / 2 - padding_y,
                        size.x + 2 * padding_x, size.y + 2 * padding_y};
    const float fade = std::min(1.f, remaining_seconds / 0.4f);
    const uint16_t gold = theme.slots[COLOR_SLOT_GOLD];
    canvas.round_rect(box, box.h / 2, mix565(theme.menu_bg, gold, 54), opacity(fade * .92f));
    canvas.round_outline(box, box.h / 2, gold, opacity(fade));
    canvas.centered(w / 2, box.y + padding_y, message, face, gold, opacity(fade));
}

void hold_ring(Canvas& canvas, HoldProgress hold, uint16_t color)
{
    constexpr int steps = 48;
    constexpr int radius = 25;
    const int progress = round_pixel(hold.fraction * steps);
    const auto point = [position = hold.position](int step, int r) {
        const float angle = 2.f * pi * step / steps - pi / 2.f;
        return Pixels{position.x + round_pixel(std::cos(angle) * r),
                      position.y + round_pixel(std::sin(angle) * r)};
    };
    for (int i = 0; i < steps; ++i) {
        const bool filled = i < progress;
        canvas.line(point(i, radius), point(i + 1, radius), color, filled ? 255 : 78);
        if (filled) {
            canvas.line(point(i, radius - 1), point(i + 1, radius - 1), color);
        }
    }
}

void format_clock(char (&time)[8], const ClockDisplay& clock)
{
    const unsigned minute = clock.minutes % (24 * 60);
    std::snprintf(time, sizeof(time), "%02u:%02u", minute / 60, minute % 60);
}

unsigned unset_clock_alpha(const Ecosystem& ecosystem, ClockSyncState state)
{
    if (state != ClockSyncState::Syncing) {
        return 128;
    }
    const float breath = 0.5f + 0.5f * std::sin(static_cast<float>(ecosystem.elapsed() * (2.0 * pi / 2.4)));
    return opacity(0.38f + 0.24f * breath);
}

std::string_view unset_clock_status(ClockSyncState state, Translation tr)
{
    switch (state) {
    case ClockSyncState::Syncing: return tr("校时中", "Syncing...");
    case ClockSyncState::Failed: return tr("校时失败 · 点此调时", "Sync failed · Tap to set");
    case ClockSyncState::Idle: return tr("未校时 · 点此调时", "Tap to set the time");
    }
    return tr("未校时 · 点此调时", "Tap to set the time");
}

int clock_digits_y(const BoardProfile& profile, PixelRect viewport)
{
    const bool wide = profile.ui.menu_layout == MENU_LAYOUT_WIDE_4COL;
    const bool small_square = profile.ui.menu_layout == MENU_LAYOUT_COMPACT_SQUARE;
    const bool round = profile.hardware.shape == SCREEN_SHAPE_ROUND;
    return viewport.y + (small_square ? 14 : wide ? 8 : round ? 69 : 55) * viewport.h / profile.ui.ref_height;
}

FontFace prism_clock_face(const BoardProfile& profile, PixelRect viewport)
{
    constexpr int side_margin = 8;
    const auto fits = [&](FontFace face) {
        const int width = Canvas::measure("00:00", face).x + 2 * side_margin;
        if (profile.hardware.shape != SCREEN_SHAPE_ROUND) {
            return width <= viewport.w;
        }
        const float radius = viewport.h * 0.5f;
        const int margin = profile.hardware.is_amoled ? clock_drift.radius : 0;
        const float dy = radius - static_cast<float>(clock_digits_y(profile, viewport) - viewport.y - margin);
        const float chord = dy < radius ? 2.0f * std::sqrt(radius * radius - dy * dy) : 0.0f;
        return static_cast<float>(width) <= chord;
    };
    if (!profile.ui.compact && fits(FontFace::ClockLarge)) {
        return FontFace::ClockLarge;
    }
    return fits(FontFace::ClockSmall) ? FontFace::ClockSmall : FontFace::EcoSmall;
}

struct PrismClockLayout {
    PixelRect band;
    PixelFraction fraction;
    FontFace face;
};

PrismClockLayout prism_clock_layout(const BoardProfile& profile, PixelRect viewport, const Ecosystem& ecosystem)
{
    const auto face = prism_clock_face(profile, viewport);
    const auto size = Canvas::measure("00:00", face);
    const auto shift = pixel_shift(ecosystem, profile, clock_drift);
    const int x = viewport.x + (viewport.w - size.x) / 2 + shift.origin.x;
    const int y = clock_digits_y(profile, viewport) + shift.origin.y;
    return {{x, y, size.x + (shift.fraction.x != 0), size.y + (shift.fraction.y != 0)}, shift.fraction, face};
}

bool draw_new_year_clock(Canvas& canvas, PixelRect view, const ClockDisplay& clock)
{
    if (clock.new_year_countdown < 0 || !clock.date) return false;
    const int seconds = clock.new_year_countdown;
    const auto& date = *clock.date;
    char day[20];
    std::snprintf(day, sizeof(day), "%04d.%02d.%02d", date.year, date.month, date.day);
    constexpr std::array times{"00:00:00", "23:59:59", "23:59:58", "23:59:57"};
    const int x = view.x + view.w / 2;
    const auto color = seconds ? new_year::warm_white : new_year::gold;
    auto face = FontFace::ClockLarge;
    for (const auto candidate : {FontFace::ClockLarge, FontFace::ClockSmall, FontFace::EcoSmall}) {
        face = candidate;
        if (Canvas::measure(times[seconds], face).x < view.w * 9 / 10 &&
            Canvas::line_height(face) <= view.h / 5) break;
    }
    const int top = view.y + view.h * 57 / 480;
    canvas.centered(x, top, day, FontFace::UiSmall, color);
    canvas.centered(x, top + Canvas::line_height(FontFace::UiSmall) + 3, times[seconds], face, color);
    return true;
}

void prism_clock(Canvas& canvas, const BoardProfile& profile, PixelRect viewport,
                 const ThemePalette& theme, const Ecosystem& ecosystem, const ClockDisplay& clock)
{
    if (!clock.known) {
        return;
    }
    const auto layout = prism_clock_layout(profile, viewport, ecosystem);
    char time[8];
    format_clock(time, clock);
    canvas.text({layout.band.x, layout.band.y}, time, layout.face, theme.clock_color, 240, false, layout.fraction);
}

void clock_overlay(Canvas& canvas, const BoardProfile& profile, int w, int h, const Ecosystem& ecosystem,
                   const ThemePalette& theme, const ClockDisplay& clock, Translation tr)
{
    const auto drift = pixel_shift(ecosystem, profile, clock_drift);
    const auto shift = drift.origin;
    const bool wide = profile.ui.menu_layout == MENU_LAYOUT_WIDE_4COL;
    const bool small_square = profile.ui.menu_layout == MENU_LAYOUT_COMPACT_SQUARE;
    const bool round = profile.hardware.shape == SCREEN_SHAPE_ROUND;
    const int x = w / 2 + shift.x;
    const int digits_y = clock_digits_y(profile, {0, 0, w, h}) + shift.y;
    const int summary_y = (small_square ? 73 : wide ? 49 : round ? 138 : 124) * h / profile.ui.ref_height + shift.y;
    const auto face = wide || small_square ? FontFace::ClockSmall : FontFace::ClockLarge;
    const Pixels radius{(small_square ? 112 : wide ? 136 : round ? 150 : 180) * w / profile.ui.ref_width,
                        (small_square ? 54 : wide ? 50 : round ? 84 : 100) * h / profile.ui.ref_height};
    canvas.dim_ellipse({x, digits_y + Canvas::line_height(face) / 2}, radius, !profile.render.use_water_gradient && theme.bg_amoled == 0);
    if (!clock.known) {
        const unsigned alpha = unset_clock_alpha(ecosystem, clock.sync_state);
        canvas.centered(x, digits_y, "--:--", face, theme.clock_color, alpha, false, drift.fraction);
        const auto label_face = wide || small_square ? FontFace::UiSmall : FontFace::UiLarge;
        const unsigned label_alpha = clock.sync_state == ClockSyncState::Syncing ? alpha
                                   : clock.sync_state == ClockSyncState::Failed ? 150u : 135u;
        canvas.centered(x, summary_y, unset_clock_status(clock.sync_state, tr), label_face, theme.clock_color,
                        label_alpha, false, drift.fraction);
        return;
    }

    char time[8];
    format_clock(time, clock);
    canvas.centered(x, digits_y, time, face, theme.clock_color, 240, false, drift.fraction);

    constexpr double item_seconds = 6.0;
    constexpr double fade_seconds = 0.6;
    const double cycle = std::fmod(ecosystem.elapsed(), 3 * item_seconds);
    const int item = static_cast<int>(cycle / item_seconds);
    const double age = cycle - item * item_seconds;
    const float fade = static_cast<float>(std::min(age, item_seconds - age) / fade_seconds);
    const unsigned alpha = opacity(std::min(fade, 1.f) * .62f);
    char summary[40];
    switch (item) {
    case 0:
        std::snprintf(summary, sizeof(summary), tr("陪伴第 %u 天", "Day %u"), ecosystem.running_seconds() / 86400 + 1);
        break;
    case 1:
        std::snprintf(summary, sizeof(summary), tr("今日进食 %lu", "Meals today %lu"), static_cast<unsigned long>(ecosystem.today_feed_count()));
        break;
    default:
        unsigned unlocked = 0;
        for (const auto& species : TT_SPECIES) {
            unlocked += ecosystem.unlocked(species.id);
        }
        std::snprintf(summary, sizeof(summary), tr("图鉴 %u / %u", "Species %u / %u"), unlocked, static_cast<unsigned>(SPECIES_COUNT));
        break;
    }
    canvas.centered(x, summary_y, summary, FontFace::SceneSmall, theme.clock_color, alpha, false, drift.fraction);
}

void hud(Canvas& canvas, const BoardProfile& profile, int w, int h, const Ecosystem& ecosystem,
         const ThemePalette& theme, float hud_opacity, Pixels shift, bool clock_visible)
{
    const bool wide = profile.ui.menu_layout == MENU_LAYOUT_WIDE_4COL;
    const bool round = profile.hardware.shape == SCREEN_SHAPE_ROUND;
    const Pixels bar{56 * w / profile.ui.ref_width, wide ? 3 : 4};
    const int bottom_inset = (round ? 14 : wide ? 7 : 10) * h / profile.ui.ref_height;
    const int bar_y = h - bottom_inset - bar.y + 2 * shift.y;
    canvas.round_rect({(w - bar.x) / 2 + shift.x, bar_y, bar.x, bar.y}, bar.y / 2, theme.hud_text, 64);
    if (hud_opacity <= 0.f) {
        return;
    }

    char capacity[16];
    ecosystem.format_fish_capacity(capacity, sizeof(capacity));
    char counts[44];
    std::snprintf(counts, sizeof(counts), "o %lu · %s", static_cast<unsigned long>(ecosystem.points()), capacity);
    const auto face = FontFace::SceneSmall;
    const auto size = Canvas::measure(counts, face);
    const int capsule_height = size.y + 8;
    const bool bottom = wide || (clock_visible && profile.ui.menu_layout == MENU_LAYOUT_COMPACT_SQUARE);
    const int y = bottom ? bar_y - capsule_height - 4 * h / profile.ui.ref_height
                       : (round ? 12 : 8) * h / profile.ui.ref_height;
    const PixelRect capsule{(w - size.x) / 2 - 12, y, size.x + 24, capsule_height};
    canvas.round_rect(capsule, capsule.h / 2, theme.menu_bg, opacity(hud_opacity * .84f));
    canvas.round_outline(capsule, capsule.h / 2, theme.hud_muted, opacity(hud_opacity * .65f));
    canvas.centered(w / 2, y + 4, counts, face, theme.hud_text, opacity(hud_opacity));
}

}

PixelRect aquarium_viewport(const BoardProfile& profile, int w, int h, const Settings& settings)
{
    if (!settings.prism_enabled) {
        return {0, 0, w, h};
    }
    const int size_x = (profile.scene.prism_square_crop ? std::min(w, h) : w) * settings.prism_viewport_scale / 100;
    const int size_y = (profile.scene.prism_square_crop ? std::min(w, h) : h) * settings.prism_viewport_scale / 100;
    return {(w - size_x) / 2, (h - size_y) / 2, size_x, size_y};
}

PixelRect prism_clock_band(const BoardProfile& profile, PixelRect viewport, const Ecosystem& ecosystem)
{
    return prism_clock_layout(profile, viewport, ecosystem).band;
}

PixelRect aquarium_menu_hotzone(const BoardProfile& profile, int w, int h)
{
    const int width = profile.ui.menu_hot_width_px * w / profile.ui.ref_width;
    const int height = profile.ui.menu_hot_height_px * h / profile.ui.ref_height;
    return {(w - width) / 2, h - height, width, height};
}

PixelRect aquarium_clock_hotzone(const BoardProfile& profile, int w, int h)
{
    const bool wide = profile.ui.menu_layout == MENU_LAYOUT_WIDE_4COL;
    const bool small_square = profile.ui.menu_layout == MENU_LAYOUT_COMPACT_SQUARE;
    const bool round = profile.hardware.shape == SCREEN_SHAPE_ROUND;
    const int width = (small_square ? 192 : wide ? 200 : round ? 276 : 280) * w / profile.ui.ref_width;
    const int y = (small_square ? 12 : wide ? 0 : round ? 54 : 40) * h / profile.ui.ref_height;
    const int height = (small_square ? 84 : wide ? 72 : 122) * h / profile.ui.ref_height;
    return {(w - width) / 2, y, width, height};
}

Pixels aquarium_cell(const BoardProfile& profile, int w, int h)
{
    return {std::max(5, (profile.scene.char_w * w + profile.ui.ref_width / 2) / profile.ui.ref_width),
            std::max(8, (profile.scene.char_h * h + profile.ui.ref_height / 2) / profile.ui.ref_height)};
}

// A single slow burst for the greeting card, made of the same stars as the midnight show.
void draw_greeting_bloom(Canvas& canvas, Pixels center, int radius, float time, uint16_t rim, uint16_t core)
{
    constexpr float cycle = kGreetingBloomLift + 3.4f;
    if (time < 0.f) return;
    const float age = std::fmod(time, cycle);
    const unsigned seed = 7u + center.x + static_cast<unsigned>(time / cycle);
    const Point middle{static_cast<float>(center.x), static_cast<float>(center.y)};
    const new_year::Powder powder{core, rim, rim};
    const float lean = radius * (seed % 2 ? .25f : -.25f);
    new_year::climb(canvas, {middle.x + lean, middle.y + radius}, middle, age, kGreetingBloomLift, .8f, powder, seed);
    new_year::burst(canvas, middle, radius, radius >= 32 ? 34 : 16, age - kGreetingBloomLift, powder, false, seed);
}

void draw_aquarium(Canvas& canvas, const BoardProfile& profile, const Features& features, int w, int h,
                   const Ecosystem& ecosystem, const Settings& settings,
                   const AquariumInteraction& interaction, const std::optional<ClockDisplay>& clock)
{
    const ThemePalette& theme = TT_THEMES[settings.theme];
    const bool prism = settings.prism_enabled;
    const bool glow = profile.hardware.is_amoled || prism;
    const bool night = ecosystem.night();
    const auto face = profile.scene.char_w < 12 ? FontFace::EcoSmall : FontFace::EcoLarge;
    const DriftPattern scenery{profile.render.pixel_shift_max_px, weed_drift.vertical_step_sec};
    const auto shift = pixel_shift(ecosystem, profile, scenery).nearest();
    const auto plant_drift = pixel_shift(ecosystem, profile, weed_drift);

    background(canvas, profile, w, h, theme, prism);
    const auto viewport = aquarium_viewport(profile, w, h, settings);
    const bool round = profile.hardware.shape == SCREEN_SHAPE_ROUND;
    canvas.viewport(viewport, prism && settings.prism_mirror_h, prism && settings.prism_mirror_v);
    if (!prism && !night) {
        auto waterline = viewport;
        waterline.y += shift.y;
        surface(canvas, waterline, round, profile.render.use_water_gradient, profile.render.use_surface_caustics,
                theme, ecosystem.daypart(), ecosystem.elapsed());
    } else if (night && (round || profile.scene.has_wide_aquascape)) {
        plankton(canvas, ecosystem, round, theme.bubble_color);
    }
    sand(canvas, ecosystem, profile, theme, shift, face, prism);
    const bool festive = interaction.new_year || interaction.new_year_eve;
    weeds(canvas, ecosystem, theme, face, glow, false, profile, plant_drift, festive);
    if (festive) {
        new_year::visitors(canvas, viewport, ecosystem, theme, face, glow, night,
                           static_cast<float>(ecosystem.elapsed()) + interaction.step_lead);
    }
    for (const auto& fish : ecosystem.fish()) {
        draw_fish(canvas, ecosystem, fish, theme, face, glow, night, shift);
    }
    for (const auto& fish : ecosystem.departing()) {
        draw_fish(canvas, ecosystem, fish, theme, face, glow, night, shift);
    }
    if (const auto* fish = ecosystem.cameo()) {
        draw_fish(canvas, ecosystem, *fish, theme, face, glow, night, shift, ecosystem.cameo_opacity());
    }
    weeds(canvas, ecosystem, theme, face, glow, true, profile, plant_drift, festive);
    particles(canvas, ecosystem, theme, profile.scene.char_w / 12.f, prism, glow);
    const float fireworks = ecosystem.fireworks_remaining();
    if (interaction.new_year && fireworks > 0 && !interaction.menu_open) {
        const float duration = ecosystem.fireworks_duration();
        new_year::draw_show(canvas, viewport, duration - fireworks + interaction.step_lead, duration == kLanternShowSeconds);
    }
    if (prism && clock && !interaction.menu_open) {
        if (!draw_new_year_clock(canvas, viewport, *clock)) prism_clock(canvas, profile, viewport, theme, ecosystem, *clock);
    }
    slash(canvas, interaction, theme.slots[COLOR_SLOT_PRIMARY], glow);
    canvas.full_view();

    if (!prism) {
        if (features.sonar && settings.sonar_visible) {
            sonar(canvas, w, h, theme, ecosystem.elapsed(), shift);
        }
        if (!interaction.menu_open) {
            if (clock && !draw_new_year_clock(canvas, viewport, *clock)) {
                clock_overlay(canvas, profile, w, h, ecosystem, theme, *clock, {settings.language});
            }
            hud(canvas, profile, w, h, ecosystem, theme, interaction.hud_opacity, shift, static_cast<bool>(clock));
        }
    }
    const float notice = fireworks - ecosystem.fireworks_duration() + 5.f;
    if (!prism && !interaction.menu_open && interaction.new_year && notice > 0 && fireworks > 0) {
        new_year_notice(canvas, profile, w, h, interaction.new_year, notice, theme, {settings.language});
    }
    if (interaction.hold) {
        hold_ring(canvas, *interaction.hold, theme.slots[COLOR_SLOT_PRIMARY]);
    }
    if (!interaction.menu_open && interaction.prism_notice_until > interaction.time) {
        const float remaining = static_cast<float>(interaction.prism_notice_until - interaction.time) * 1.e-6f;
        prism_notice(canvas, profile, w, h, theme, prism, remaining, {settings.language});
    }
    if (!interaction.menu_open && interaction.companion_error_until > interaction.time) {
        const float remaining = static_cast<float>(interaction.companion_error_until - interaction.time) * 1.e-6f;
        const unsigned alpha = opacity(std::min(1.0f, remaining) * (0.5f + 0.5f * std::sin(remaining * 14.0f)));
        const int radius = profile.hardware.shape == SCREEN_SHAPE_ROUND ? std::min(w, h) / 2 - 3 : 22;
        for (int offset = -1; offset <= 1; ++offset) {
            const int inset = 3 + offset;
            canvas.round_outline({inset, inset, w - 2 * inset, h - 2 * inset}, radius - offset, companion_coral, alpha);
        }
    }

}

}
