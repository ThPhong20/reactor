#pragma once
#include "common/system_config.h"
#include <cstdint>
#include "application/calibration_console/arguments.h"

namespace app::manual_pumps
{
// After startup, all calls here share the FSM control lock.
bool active();
// Stop through the FSM and report the result to the operator. Acquires the control lock.
void request_stop();
// FSM shutdown callback. Also cancel every manual timer.
bool stop_all();
// Check pump deadlines and the USB or browser connection for the active run.
void tick(bool connected);
// One browser owns web runs until all its channels stop. Zero identifies USB.
const char* start_web(std::string_view name, float flow, float seconds, std::uint32_t session,
                      std::uint32_t expected_generation, bool calibration_pending);
// Run one pump at an exact commanded duty for a calibration trial.
const char* start_pwm_web(std::string_view name, float duty, float seconds, std::uint32_t session,
                          std::uint32_t expected_generation, bool calibration_pending);
const char* stop_web(std::string_view name);
std::uint32_t start_generation();
bool renew_web(std::uint32_t session);
std::array<float, system_config::pump_count> commanded_duties();
// Apply a validated serial command while preserving saved operating duties.
void command(const calibration_console::Arguments& args, bool calibration_pending);
} // namespace app::manual_pumps
