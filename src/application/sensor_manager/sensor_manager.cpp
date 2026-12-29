#include "application/sensor_manager/sensor_manager.h"

#include "driver/ph/ph.h"
#include "application/turbidity_manager/turbidity_manager.h"

namespace app::sensor_manager {

namespace {
drivers::ph::Sensor anode;
drivers::ph::Sensor cathode;
bool turbidity_ready = false;
} // namespace

// Check pin ownership before initializing each sensor independently.
bool init(const system_config::SensorConfig& config, const system_config::DisplayConfig& display)
{
    anode = {};
    cathode = {};
    turbidity_ready = false;
    // Validate before configuring ADC pins, including pins owned by the TFT.
    if (!system_config::valid_pin_assignments(config, display)) {
        return false;
    }
    const bool anode_ready = anode.init(config.anode_ph);
    const bool cathode_ready = cathode.init(config.cathode_ph);
    turbidity_ready = turbidity_manager::init(config);
    return anode_ready && cathode_ready && turbidity_ready;
}

// Read available sensors into a fresh snapshot, preserving error status.
sensor_data::Snapshot sample()
{
    // Sample every ready input, even after a different input fails. Each reading carries its own error/calibration
    // status; no failed sample is substituted with an older successful value.
    sensor_data::Snapshot readings;
    readings.anode_ph = anode.read();
    readings.cathode_ph = cathode.read();
    readings.turbidity = turbidity_ready ? turbidity_manager::sample() : sensor_data::Reading{};
    return readings;
}

// Apply pH calibration in RAM when the pH driver is ready.
bool set_ph_calibration(system_config::PhProbe probe, const system_config::PhCalibration& calibration)
{
    auto& sensor = probe == system_config::PhProbe::Anode ? anode : cathode;
    return sensor.set_calibration(calibration);
}

} // namespace app::sensor_manager
