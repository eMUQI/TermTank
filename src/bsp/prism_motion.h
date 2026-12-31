#pragma once

#ifdef TT_TAP_DIAGNOSTICS
#include <cstdio>
#endif

#include "motion_tap.h"
#include "components/motion/qmi8658/qmi8658.h"

namespace tt {

class PrismMotion {
public:
    void init(i2c_master_bus_handle_t bus, Qmi8658::Range range = Qmi8658::Range::G8)
    {
        sensor_.init(bus, range);
    }
    bool available() const { return sensor_.available(); }

    bool read_tap(const BoardHardware& hardware, bool visible, bool prism)
    {
        Qmi8658::AccelerationBatch batch;
#ifdef TT_TAP_DIAGNOSTICS
        // Capture motion in normal view without enabling feeding outside prism mode.
        const bool recording = true;
        const auto now = esp_timer_get_time();
        if (now >= next_report_) {
            std::printf("TT:IMU %d %d %d\n", visible, prism, sensor_.available());
            next_report_ = now + 1'000'000;
        }
#else
        const bool recording = prism;
#endif
        if (!sensor_.read_acceleration(visible, recording, batch)) {
            return false;
        }
        if (!prism || batch.discontinuity) {
            detector_.reset_sample();
        }
#ifdef TT_TAP_DIAGNOSTICS
        uint32_t hits = 0;
#endif
        // Skip the last FIFO sample if its Z-axis high byte
        // is 0x80 to prevent a false tap from a sudden acceleration change.
        const bool invalid_tail = hardware.tap_profile != TapProfile::Vertical && batch.count &&
                                  batch.data[batch.count * 6 - 1] == 0x80;
        const size_t valid_count = batch.count - invalid_tail;
        bool tapped = false;
        for (size_t i = batch.latest_only ? batch.count - 1 : 0; i < valid_count; ++i) {
            if (prism && detector_.sample(hardware, batch.at(i), batch.time_at(i))) {
                tapped = true;
#ifdef TT_TAP_DIAGNOSTICS
                hits |= 1u << i;
#endif
            }
        }
#ifdef TT_TAP_DIAGNOSTICS
        if (batch.count) {
            // Each line contains one FIFO batch in the original little-endian byte order.
            constexpr char hex[] = "0123456789abcdef";
            std::array<char, 2 * std::tuple_size_v<decltype(batch.data)> + 1> data;
            for (size_t i = 0; i < batch.count * 6; ++i) {
                data[2 * i] = hex[batch.data[i] >> 4];
                data[2 * i + 1] = hex[batch.data[i] & 15];
            }
            data[batch.count * 12] = 0;
            const int flags = batch.latest_only | (invalid_tail << 1) |
                              ((batch.range == Qmi8658::Range::G2) << 2);
            std::printf("TT:TAP %u %lld %d %d %d %u %s\n", sequence_++, batch.newest_at,
                        prism, batch.discontinuity, flags,
                        static_cast<unsigned>(hits), data.data());
        }
#endif
        return tapped && !batch.latest_only;
    }

private:
#ifdef TT_TAP_DIAGNOSTICS
    unsigned sequence_{};
    int64_t next_report_{};
#endif
    Qmi8658 sensor_;
    TopTapDetector detector_;
};

}
