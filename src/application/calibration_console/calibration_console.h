#pragma once
namespace app::calibration_console
{
// Initialize native USB command input and restore saved pH/EC settings.
void init();
// Start the independent serial/pump task after application initialization.
void start();
// Report manual operation or pending calibration; caller holds the control lock.
bool busy();
// Read one bounded USB batch and service timed pumps from the control task.
void poll_input();
// Wait up to the specified interval for one request in the sensor-owning task.
void poll(int wait_ms = 0);
// Whether periodic sensor telemetry is requested by the operator.
bool streaming();
} // namespace app::calibration_console
