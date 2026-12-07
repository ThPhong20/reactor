#pragma once
#include "application/calibration_console/arguments.h"

namespace app::manual_pumps
{
// After startup, all calls here share the FSM control lock.
bool active();
// Stop through the FSM and report the result to the operator. Acquires the control lock.
void request_stop();
// FSM shutdown callback. Also cancel every manual timer.
bool stop_all();
// Stop expired channels and end manual operation on loss of USB or IDLE.
void tick(bool connected);
// Apply a validated serial command while preserving saved operating duties.
void command(const calibration_console::Arguments& args, bool calibration_pending);
} // namespace app::manual_pumps
