#pragma once
#include "application/calibration_console/calibration.h"
namespace app::calibration_console
{
// Initialize native USB command input and restore saved anode/cathode pH settings.
void init();
// Start the independent serial/pump task after application initialization.
void start();
// Report manual operation or pending calibration; caller holds the control lock.
bool busy();
// Command handlers call these under the shared control lock.
bool ready();
bool calibration_active();
const char* submit(const calibration::Request& request, std::uint32_t* ticket = nullptr);
struct CalibrationResult {
    std::uint32_t ticket = 0;
    const char* message = nullptr;
    bool has_sample = false;
    sensor_data::Snapshot sample;
};
CalibrationResult last_calibration();
// Read one bounded USB batch and service timed pumps from the control task.
void poll_input();
// Wait up to the specified interval for one request in the sensor-owning task.
void poll(int wait_ms = 0);
// Whether periodic sensor telemetry is requested by the operator.
bool streaming();
} // namespace app::calibration_console
