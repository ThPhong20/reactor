#pragma once
#include "application/calibration_console/arguments.h"

namespace app::calibration
{
enum class Action { Read, Show, Ph, Ec, Turbidity };
struct Request {
    Action action{};
    float first = 0;
    float second = 0;
};
// Restore saved pH and EC coefficients after sensor initialization.
void init();
// Validate the serial request before queuing it. A null result means success.
const char* parse(const calibration_console::Arguments& args, Request& request);
// Execute in the monitoring task, which owns both sensor access and storage.
void execute(const Request& request);
} // namespace app::calibration
