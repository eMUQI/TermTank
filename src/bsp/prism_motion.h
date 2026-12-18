#pragma once

#include "motion_tap.h"
#include "components/motion/qmi8658/qmi8658.h"

namespace tt {

class PrismMotion {
public:
    void init(i2c_master_bus_handle_t bus) { sensor_.init(bus); }
    bool available() const { return sensor_.available(); }

    bool read_tap(const BoardHardware& hardware, bool visible, bool prism)
    {
        Qmi8658::AccelerationBatch batch;
        if (!sensor_.read_acceleration(visible, prism, batch)) {
            return false;
        }
        if (batch.discontinuity) {
            detector_.reset_sample();
        }
        if (batch.latest_only) {
            detector_.sample(hardware, batch.at(batch.count - 1), batch.newest_at);
            return false;
        }
        bool tapped = false;
        for (size_t i = 0; i < batch.count; ++i) {
            tapped |= detector_.sample(hardware, batch.at(i), batch.time_at(i));
        }
        return tapped;
    }

private:
    Qmi8658 sensor_;
    TopTapDetector detector_;
};

}
