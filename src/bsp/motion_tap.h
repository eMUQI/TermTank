#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "board_description.h"

namespace tt {

using Acceleration = std::array<float, 3>;

class TopTapDetector {
public:
    bool sample(const BoardHardware& hardware, Acceleration acceleration, int64_t now_us)
    {
        if (hardware.tap_profile == TapProfile::SensitiveMultiAxis) {
            // Establish the vertical axis once per continuous capture. Keep
            // the lateral axes in cyclic order throughout each tap window.
            if (!has_sample_) {
                vertical_axis_ = 2;
                for (unsigned axis = 0; axis < 2; ++axis) {
                    if (std::abs(acceleration[axis]) > std::abs(acceleration[vertical_axis_])) {
                        vertical_axis_ = axis;
                    }
                }
            }
            acceleration = {acceleration[(vertical_axis_ + 1) % 3],
                            acceleration[(vertical_axis_ + 2) % 3], acceleration[vertical_axis_]};
        }
        const auto previous = previous_;
        previous_ = acceleration;
        if (!has_sample_) {
            has_sample_ = true;
            return false;
        }

        const float dz = std::abs(acceleration[2] - previous[2]);
        bool lateral_tap = false;
        if (hardware.tap_profile != TapProfile::Vertical) {
            // Large multi-axis shocks during relocation can be followed by
            // several seconds of lateral vibration as the enclosure settles.
            const float xy = std::max(std::abs(acceleration[0] - previous[0]),
                                      std::abs(acceleration[1] - previous[1]));
            const bool settling = now_us < stable_at_;
            const bool relocating = dz > 0.10f && xy > 0.05f;
            if (relocating) {
                stable_at_ = now_us + 4'000'000;
            } else if (dz > 0.03f) {
                stable_at_ = std::max(stable_at_, now_us + 600'000);
            }
            if (dz > 0.006f) {
                quiet_at_ = now_us + 400'000;
            }
            history_[cursor_] = acceleration;
            cursor_ = (cursor_ + 1) % history_.size();
            count_ = std::min<unsigned>(count_ + 1, history_.size());
            if (now_us >= ready_at_ && handheld_tap()) {
                confirmation_samples_ = 0;
                ready_at_ = now_us + 300'000;
                return true;
            }
            lateral_tap = sample_lateral(acceleration, now_us, hardware.tap_profile) &&
                          now_us >= stable_at_;
            if (settling || relocating) {
                return false;
            }
        }
        if (now_us < ready_at_) {
            return false;
        }

        constexpr float epsilon_g = 0.04f;
        const float lateral = std::abs(acceleration[0] - previous[0]) +
                              std::abs(acceleration[1] - previous[1]);
        if (!lateral_tap && (dz <= hardware.imu_tap_z_delta_g ||
                             dz <= hardware.imu_tap_z_ratio * (lateral + epsilon_g))) {
            return false;
        }

        // The delayed handheld check must not count a direct Z hit twice.
        const auto vertical_cooldown = hardware.tap_profile != TapProfile::Vertical ? 500'000 : 300'000;
        ready_at_ = now_us + (lateral_tap ? 170'000 : vertical_cooldown);
        return true;
    }

    void reset_sample()
    {
        has_sample_ = false;
        count_ = 0;
        confirmation_samples_ = 0;
    }

private:
    // Handheld taps produce a short vertical impulse while the grip allows
    // slow changes in orientation. Compare the quiet intervals on either side
    // of the impulse without requiring a particular resting angle.
    bool handheld_tap() const
    {
        if (count_ < history_.size()) {
            return false;
        }
        const auto at = [&](unsigned i) -> const Acceleration& {
            return history_[(cursor_ + i) % history_.size()];
        };
        constexpr unsigned start = 20;
        if (std::abs(at(start)[2] - at(start - 1)[2]) < 0.05f) {
            return false;
        }
        auto low = at(start);
        auto high = low;
        for (unsigned axis = 0; axis < 3; ++axis) {
            float before = 0, after = 0;
            for (unsigned i = 0; i < start; ++i) {
                const float x = at(i)[axis];
                const float y = at(history_.size() - start + i)[axis];
                if (std::abs(x - at(0)[axis]) > 0.06f ||
                    std::abs(y - at(history_.size() - 1)[axis]) > 0.10f) {
                    return false;
                }
                before += x;
                after += y;
            }
            if (std::abs(after - before) > start * 0.09f) {
                return false;
            }
            for (unsigned i = start + 1; i < start + 32; ++i) {
                low[axis] = std::min(low[axis], at(i)[axis]);
                high[axis] = std::max(high[axis], at(i)[axis]);
            }
        }
        return high[2] - low[2] > 0.15f &&
               std::max(high[0] - low[0], high[1] - low[1]) > 0.06f;
    }

    // At 250 Hz the first 16 samples establish a quiet baseline. The next 44
    // capture the lateral vibration of the enclosure and vertical desk motion.
    bool sample_lateral(const Acceleration& a, int64_t now_us, TapProfile profile)
    {
        constexpr unsigned window = 60;
        if (count_ < window) {
            return false;
        }
        const auto at = [&](unsigned i) -> const Acceleration& {
            return history_[(cursor_ + history_.size() - window + i) % history_.size()];
        };
        const auto delta = [&](unsigned i, unsigned axis) {
            return std::abs(at(i)[axis] - at(i - 1)[axis]);
        };
        // Cancel pending feed if the device moves away from its original pose.
        if (confirmation_samples_) {
            for (unsigned axis = 0; axis < 3; ++axis) {
                if (std::abs(a[axis] - baseline_[axis]) > 0.014f) {
                    confirmation_samples_ = 0;
                    return false;
                }
            }
            return --confirmation_samples_ == 0;
        }
        // Use the same onset threshold for isolated taps and repeated taps.
        const bool sensitive = profile == TapProfile::SensitiveMultiAxis;
        const float onset = delta(16, 0) + delta(16, 1);
        if (onset < (sensitive ? 0.0016f : 0.004f)) {
            return false;
        }
        // Require a quiet interval before the onset to avoid counting ringing twice.
        bool quiet = true;
        auto low = at(0);
        auto high = low;
        for (unsigned i = 1; i < 16; ++i) {
            if (delta(i, 0) + delta(i, 1) > 0.006f || delta(i, 2) > 0.005f) {
                quiet = false;
            }
            for (unsigned axis = 0; axis < 3; ++axis) {
                low[axis] = std::min(low[axis], at(i)[axis]);
                high[axis] = std::max(high[axis], at(i)[axis]);
                if (high[axis] - low[axis] > (axis == 2 ? 0.015f : 0.024f)) {
                    return false;
                }
            }
        }
        float horizontal = 0, vertical = 0;
        unsigned impulses = 0, onset_samples = 0, active_samples = 0;
        float lateral_energy = 0, vertical_energy = 0, cross = 0, sharpness = 0;
        for (unsigned i = 16; i < window; ++i) {
            const float xy = std::max(delta(i, 0), delta(i, 1));
            impulses += xy >= 0.005f;
            if (i < 28) {
                const float x = at(i)[0] - at(i - 1)[0];
                const float y = at(i)[1] - at(i - 1)[1];
                const float z = delta(i, 2);
                const float ddx = x - (at(i - 1)[0] - at(i - 2)[0]);
                const float ddy = y - (at(i - 1)[1] - at(i - 2)[1]);
                sharpness += ddx * ddx + ddy * ddy;
                cross += x * y;
                active_samples += x * x + y * y >= 0.003f * 0.003f;
                onset_samples += x * x + y * y >= 0.005f * 0.005f;
                lateral_energy += x * x + y * y;
                vertical_energy += z * z;
            }
            horizontal = std::max(horizontal, xy);
            vertical = std::max(vertical, delta(i, 2));
            if (std::abs(at(i)[2] - at(15)[2]) > 0.025f) {
                return false;
            }
        }
        // A strong lateral swing can bias the window mean even after the
        // enclosure returns to rest. Confirm the resting position separately.
        if (sensitive && quiet && horizontal >= 0.007f && vertical < 0.0015f &&
            lateral_energy > 0.00005f && now_us >= ready_at_ && now_us >= stable_at_) {
            baseline_ = at(0);
            confirmation_samples_ = 30;
            return false;
        }
        // Reject sustained changes in acceleration or tilt during pickup.
        constexpr unsigned mean_samples = 10;
        for (unsigned axis = 0; axis < 3; ++axis) {
            float drift = 0;
            for (unsigned i = 0; i < mean_samples; ++i) {
                drift += at(window - mean_samples + i)[axis] - at(i)[axis];
            }
            if (std::abs(drift) > mean_samples * 0.006f) {
                return false;
            }
        }
        const bool strong = onset >= 0.006f &&
                            impulses >= 3 && horizontal >= 0.007f && horizontal > 2 * vertical;
        // Light taps may excite both axes together or produce a short burst
        // dominated by a single lateral axis during the first 48 ms.
        // Ignore weak oscillations following a vertical shock or a recent tap.
        const bool correlated = std::abs(cross) > 0.000040f && std::abs(cross) > 0.43f * lateral_energy;
        const bool burst = onset_samples >= 3 && lateral_energy > 0.0001f &&
                           (vertical < 0.005f || std::abs(cross) < 0.3f * lateral_energy);
        const bool light = quiet && high[2] - low[2] < 0.008f &&
                           now_us >= quiet_at_ && now_us >= ready_at_ + 100'000 &&
                           ((correlated && vertical < 0.005f) || (burst && vertical < 0.006f)) &&
                           lateral_energy > 3 * vertical_energy;
        // A grip can generate repeated small impulses before any visible tilt.
        // Confirm sustained vibration only if the device remains at rest.
        if (strong) {
            float residual = 0;
            for (unsigned i = window - 12; i < window; ++i) {
                const float x = delta(i, 0), y = delta(i, 1);
                residual += x * x + y * y;
            }
            if (impulses >= 18 && horizontal < 0.030f) {
                return false;
            }
            // A clean impact uses the normal response time. Allow roughly
            // 300 ms for a possible lift when vibration persists at the end.
            if (residual > 0.0001f) {
                if (now_us < ready_at_ || now_us < stable_at_) {
                    return false;
                }
                baseline_ = at(0);
                confirmation_samples_ = 70;
                return false;
            }
            for (unsigned i = window - 6; i < window; ++i) {
                for (unsigned axis = 0; axis < 3; ++axis) {
                    if (std::abs(at(i)[axis] - at(0)[axis]) > 0.015f) {
                        return false;
                    }
                }
            }
            return true;
        }
        // Compare the energy of second and first differences to reject slow
        // changes in acceleration without requiring a previous successful tap.
        const bool isolated = now_us >= ready_at_ + 180'000 && sharpness > 1.35f * lateral_energy &&
                              lateral_energy > 0.000060f && lateral_energy > 1.5f * vertical_energy &&
                              vertical < 0.009f && active_samples >= 2 && high[2] - low[2] < 0.010f;
        // A weak top tap on the LCD 1.54 enclosure can excite opposite
        // lateral directions. Measure the swing over 52 ms around onset
        // to avoid accepting an isolated step between FIFO batches.
        const float swing = std::abs(at(22)[0] - at(9)[0]) + std::abs(at(22)[1] - at(9)[1]);
        const bool short_tap = swing > 0.0075f && cross < -0.25f * lateral_energy &&
                               lateral_energy > 0.000004f && vertical < 0.0006f;
        const bool sustained = onset >= 0.0019f && lateral_energy > 0.0000055f;
        const bool weak = sensitive && quiet && now_us >= quiet_at_ &&
                          now_us >= ready_at_ + 100'000 && vertical < 0.002f &&
                          horizontal < 0.014f && (horizontal >= 0.0016f ||
                          (sustained && cross < -0.45f * lateral_energy)) &&
                          lateral_energy > 10 * vertical_energy &&
                          (short_tap || sustained);
        if ((light || isolated || weak) && horizontal < 0.014f && now_us >= stable_at_) {
            baseline_ = at(0);
            confirmation_samples_ = 30;
        }
        return false;
    }

    std::array<Acceleration, 96> history_{};
    unsigned confirmation_samples_{};
    Acceleration baseline_{};
    unsigned cursor_{};
    unsigned count_{};
    Acceleration previous_{};
    int64_t quiet_at_{};
    int64_t stable_at_{};
    int64_t ready_at_{};
    unsigned vertical_axis_ = 2;
    bool has_sample_{};
};

}
