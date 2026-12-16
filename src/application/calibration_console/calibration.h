#pragma once
#include "application/calibration_console/arguments.h"
#include "common/sensor_data.h"
#include "common/system_config.h"

namespace app::calibration
{
enum class Action { Read, Show, Ph, Ec, Turbidity, PumpPoint };
struct Request {
    Action action{};
    float first = 0;
    float second = 0;
    system_config::Pump pump{};
};
// Restore saved pH and EC coefficients after sensor initialization.
void init();
// Validate the serial request before queuing it. A null result means success.
const char* parse(const calibration_console::Arguments& args, Request& request);
// Execute in the monitoring task, which owns both sensor access and storage.
const char* execute(const Request& request, sensor_data::Snapshot* reading = nullptr);
} // namespace app::calibration
