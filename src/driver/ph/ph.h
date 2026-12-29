#pragma once

#include "common/sensor_data.h"
#include "common/system_config.h"

namespace drivers::ph {
// Each probe owns its input pin and its own pair of buffer voltages.
class Sensor {
public:
    bool init(const system_config::PhConfig& config);
    sensor_data::Reading read() const;
    bool set_calibration(const system_config::PhCalibration& calibration);

private:
    system_config::PhConfig settings{};
    bool ready = false;
};
} // namespace drivers::ph
