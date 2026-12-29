#include "application/sensor_manager/sensor_manager.h"
#include "application/telemetry/telemetry.h"
#include "driver/ph/ph.h"
#include "driver/serial/serial.h"
#include "hal/adc/adc.h"

#include <array>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace {
namespace sensors = app::sensor_manager;
using sensor_data::Status;
constexpr int ph_gpio = 8;
constexpr int cathode_gpio = 10;
constexpr int turbidity_gpio = 11;
constexpr std::size_t gpio_count = 12; // GPIO-indexed ADC1/ADC2 inputs.
constexpr float invalid_float = std::numeric_limits<float>::quiet_NaN();
std::array<hal::adc::Sample, gpio_count> inputs{};
std::array<bool, gpio_count> configured{};
std::array<unsigned, gpio_count> reads{};
int fail_configure = -1;
int fail_read = -1;
unsigned configure_calls = 0;
std::vector<std::string> messages;

// Fail the test immediately when a required condition is false.
void require(bool condition, const char* message)
{
    if (!condition) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

// Check a converted value against the expected numerical tolerance.
void near(float value, float expected)
{
    require(std::isfinite(value) && std::fabs(value - expected) < 0.002f, "unexpected converted value");
}

// Set the simulated pH board voltage.
void ph_voltage(float mv)
{
    inputs[ph_gpio] = {2000, mv, false};
}

// Set simulated cathode pH board voltage.
void cathode_voltage(float board_mv)
{
    inputs[cathode_gpio] = {1000, board_mv, false};
}

// Check whether captured serial output contains the requested text.
bool logged(const char* text)
{
    for (const auto& message : messages) {
        if (message.find(text) != std::string::npos) return true;
    }
    return false;
}
} // namespace

namespace hal::adc {
// Simulate ADC initialization and optional channel failure.
bool configure(int gpio)
{
    ++configure_calls;
    require(gpio == ph_gpio || gpio == cathode_gpio || gpio == turbidity_gpio, "unexpected ADC GPIO");
    if (gpio == fail_configure) return false;
    configured[gpio] = true;
    return true;
}

// Return a configured ADC sample or an injected read failure.
bool read(int gpio, Sample& sample)
{
    require(gpio == ph_gpio || gpio == cathode_gpio || gpio == turbidity_gpio, "unexpected read GPIO");
    require(configured[gpio], "must configure input before reading");
    ++reads[gpio];
    if (gpio == fail_read) {
        sample = {};
        return false;
    }
    sample = inputs[gpio];
    return true;
}
} // namespace hal::adc

namespace drivers::serial {
// Capture serial messages for output assertions.
void write_line(const char* message)
{
    messages.emplace_back(message);
}
} // namespace drivers::serial

// Run the requested test scenario and return its result.
int main(int argc, char** argv)
{
    require(argc == 2, "provide a scenario");
    const std::string scenario = argv[1];
    auto snapshot = sensors::sample();
    require(snapshot.anode_ph.status == Status::NotInitialized && snapshot.cathode_ph.status == Status::NotInitialized,
            "read before init must be unavailable");
    require(std::isnan(snapshot.anode_ph.value) && std::isnan(snapshot.cathode_ph.value), "no invented startup measurements");
    ph_voltage(1500);
    inputs[turbidity_gpio] = {830, 750.0f, false};
    cathode_voltage(2032.44f);

    if (scenario == "partial_init") {
        fail_configure = ph_gpio;
        require(!sensors::init(), "report partial init failure");
        snapshot = sensors::sample();
        require(snapshot.anode_ph.status == Status::NotInitialized, "pH init failure is visible");
        near(snapshot.cathode_ph.value, 4);
        require(reads[ph_gpio] == 0 && reads[cathode_gpio] == 1, "Cathode pH must still be sampled");
        fail_configure = cathode_gpio;
        require(!sensors::init(), "report cathode pH init failure");
        snapshot = sensors::sample();
        near(snapshot.anode_ph.value, 7);
        require(snapshot.cathode_ph.status == Status::NotInitialized, "Cathode pH init failure is visible");
        return 0;
    }

    require(sensors::init(), "default sensor init");
    snapshot = sensors::sample();
    require(snapshot.anode_ph.status == Status::NeedsCalibration && snapshot.cathode_ph.status == Status::NeedsCalibration,
            "default coefficients must not claim calibration");

    if (scenario == "conversion") {
        require(snapshot.turbidity.status == Status::RawOnly, "default config must sample turbidity");
        near(snapshot.turbidity.board_mv, 1500.0f);
        near(snapshot.anode_ph.value, 7);
        near(snapshot.cathode_ph.value, 4);
        near(snapshot.cathode_ph.board_mv, snapshot.cathode_ph.pin_mv);
        ph_voltage(2032.44f);
        cathode_voltage(1500);
        snapshot = sensors::sample();
        near(snapshot.anode_ph.value, 4);
        near(snapshot.cathode_ph.value, 7);
        ph_voltage((1500.0f + 2032.44f) / 2);
        near(sensors::sample().anode_ph.value, 5.5f);
        return 0;
    }

    if (scenario == "calibration") {
        require(sensors::set_ph_calibration(system_config::PhProbe::Anode, {1520, 2050, true}), "accept measured pH references");
        ph_voltage(1520);
        snapshot = sensors::sample();
        near(snapshot.anode_ph.value, 7);
        require(snapshot.anode_ph.status == Status::Ok, "measured pH calibration status");
        for (const auto cal : {system_config::PhCalibration{1520, 1520, true},
                               system_config::PhCalibration{invalid_float, 2050, true},
                               system_config::PhCalibration{2050, 1520, true}}) {
            require(!sensors::set_ph_calibration(system_config::PhProbe::Anode, cal), "reject invalid reference pair");
        }
        near(sensors::sample().anode_ph.value, 7); // Failed updates preserve valid calibration.
        ph_voltage(2050);
        near(sensors::sample().anode_ph.value, 4);
        require(snapshot.cathode_ph.status == Status::NeedsCalibration, "anode update leaves cathode uncalibrated");
        require(sensors::set_ph_calibration(system_config::PhProbe::Cathode, {1460, 2070, true}),
                "accept cathode buffers");
        cathode_voltage(1460);
        snapshot = sensors::sample();
        near(snapshot.cathode_ph.value, 7);
        near(snapshot.anode_ph.value, 4);
        require(snapshot.cathode_ph.status == Status::Ok, "independent cathode calibration");
        return 0;
    }

    if (scenario == "invalid_readings") {
        fail_read = ph_gpio;
        snapshot = sensors::sample();
        require(snapshot.anode_ph.status == Status::AdcError && std::isnan(snapshot.anode_ph.value), "no stale pH after ADC failure");
        near(snapshot.cathode_ph.value, 4);
        fail_read = cathode_gpio;
        snapshot = sensors::sample();
        near(snapshot.anode_ph.value, 7);
        require(snapshot.cathode_ph.status == Status::AdcError && std::isnan(snapshot.cathode_ph.value), "no stale cathode pH after ADC failure");
        fail_read = -1;
        for (float mv : {0.0f, 3001.0f, invalid_float, std::numeric_limits<float>::infinity()}) {
            ph_voltage(mv);
            snapshot = sensors::sample();
            require(snapshot.anode_ph.status == Status::VoltageOutOfRange && std::isnan(snapshot.anode_ph.value), "reject bad pH voltage");
        }
        ph_voltage(1500);
        inputs[ph_gpio].clipped = true;
        require(sensors::sample().anode_ph.status == Status::VoltageOutOfRange, "reject clipped pH samples");
        ph_voltage(2990); // Valid board voltage, but conversion falls outside pH 0..14.
        require(sensors::sample().anode_ph.status == Status::ValueOutOfRange, "reject impossible pH");
        for (float mv : {0.0f, 3401.0f, invalid_float}) {
            cathode_voltage(mv);
            snapshot = sensors::sample();
            require(snapshot.cathode_ph.status == Status::VoltageOutOfRange && std::isnan(snapshot.cathode_ph.value), "reject bad cathode pH voltage");
        }
        cathode_voltage(164);
        inputs[cathode_gpio].clipped = true;
        require(sensors::sample().cathode_ph.status == Status::VoltageOutOfRange, "reject clipped cathode pH samples");
        cathode_voltage(2990); // Inside the board voltage range, outside pH 0..14.
        require(sensors::sample().cathode_ph.status == Status::ValueOutOfRange, "reject cathode pH outside sensor range");
        return 0;
    }

    if (scenario == "pin_conflict") {
        const auto previous_calls = configure_calls;
        auto config = system_config::default_sensor_config();
        require(config.turbidity_gpio == 11, "reserve ADC2 GPIO11 for turbidity");
        for (int pin : {-1, 1, 2, 4, 5, 6, 7, 8, 9, 10}) {
            config = system_config::default_sensor_config();
            config.turbidity_gpio = pin;
            require(!sensors::init(config), "reject turbidity conflicts before configuring ADC");
        }
        config = system_config::default_sensor_config();
        config.anode_ph.gpio = config.turbidity_gpio;
        require(!sensors::init(config), "pH must not take the turbidity input");
        config = system_config::default_sensor_config();
        config.cathode_ph.gpio = config.turbidity_gpio;
        require(!sensors::init(config), "Cathode pH must not take the turbidity input");
        config = system_config::default_sensor_config();
        config.cathode_ph.gpio = config.anode_ph.gpio;
        require(!sensors::init(config), "reject shared sensor pin");
        for (int pin : {4, 5, 6}) {
            config = system_config::default_sensor_config();
            config.anode_ph.gpio = pin;
            require(!sensors::init(config), "reject pump pin for pH");
            config = system_config::default_sensor_config();
            config.cathode_ph.gpio = pin;
            require(!sensors::init(config), "reject pump pin for cathode pH");
        }
        for (int pin : {7, 9, 1, 2}) {
            config = system_config::default_sensor_config();
            config.anode_ph.gpio = pin;
            require(!sensors::init(config), "reject TFT pin for pH before touching ADC");
            config = system_config::default_sensor_config();
            config.cathode_ph.gpio = pin;
            require(!sensors::init(config), "reject TFT pin for cathode pH before touching ADC");
        }
        auto display = system_config::default_display_config();
        display.dc = 8;
        config = system_config::default_sensor_config();
        config.anode_ph.gpio = 8;
        require(!sensors::init(config, display), "honor custom display pin map");
        display.enabled = false;
        require(system_config::valid_pin_assignments(config, display), "disabled TFT reserves no pins");
        require(configure_calls == previous_calls, "pin conflicts must not touch hardware");
        snapshot = sensors::sample();
        require(snapshot.anode_ph.status == Status::NotInitialized && snapshot.cathode_ph.status == Status::NotInitialized,
                "invalid reinit must not expose readings from old configuration");
        require(!sensors::set_ph_calibration(system_config::PhProbe::Anode, {1500, 2032.44f, true}), "invalid init blocks calibration");
        return 0;
    }

    if (scenario == "invalid_output") {
        for (auto status : {Status::Ok, Status::NeedsCalibration}) {
            for (float value : {invalid_float, std::numeric_limits<float>::infinity(), -1.0f}) {
                snapshot.anode_ph.status = status;
                snapshot.anode_ph.value = value;
                require(!sensor_data::has_value(snapshot.anode_ph), "invalid numeric value is unavailable to every consumer");
                messages.clear();
                app::telemetry::report_sensors(snapshot);
                require(logged("pH unavailable") && logged("sensor value outside range"), "serial rejects invalid value/status pair");
                require(!logged("pH=nan") && !logged("pH=inf") && !logged("pH=-1"), "no invalid number printed as calibrated");
            }
        }
        return 0;
    }

    require(scenario == "telemetry", "unknown scenario");
    app::telemetry::report_sensors(snapshot);
    require(logged("pH=7.000") && logged("Cathode pH=4.000"), "report both readings with correct units");
    require(logged("estimate; needs calibration"), "expose assumptions in output");
    messages.clear();
    fail_read = ph_gpio;
    app::telemetry::report_sensors(sensors::sample());
    require(logged("pH unavailable") && logged("ADC read failed"), "display unavailable after failed read");
    require(!logged("pH=7.000"), "never log stale pH as a fresh reading");
    return 0;
}
