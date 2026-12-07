#include "common/system_config.h"

namespace system_config {

// Return the default DevKitC-1 TFT wiring and panel settings.
DisplayConfig default_display_config()
{
    return {};
}

// Return the monitoring interval and serial-logging setting.
RuntimeConfig default_config()
{
    // Baseline runtime configuration values.
    return RuntimeConfig{1000, true};
}

// Return pump pins, target flows, and saved operating duties.
PumpConfigs default_pump_config()
{
    // Target flow balance: inlet 70 = outlet 49 + outlet 21 mL/min.
    // User measurement: inlet delivered 70 mL/min at 90% duty, 10 kHz, 10-bit PWM.
    // User measurement: outlet 1 delivered 49 mL/min at 65% duty.
    // User measurement: outlet 2 delivered 21 mL/min at 42% duty.
    // These operating points do not define a linear flow-to-duty formula.
    // Saved duties are used by start_all(); initialization always sets outputs off.
    // Fields: GPIO, target flow in mL/min, operating duty in percent.
    return {{{4, 70.0f, 90.0f},  // Inlet: measured operating duty.
             {5, 49.0f, 65.0f},  // Outlet 1: measured operating duty.
             {6, 21.0f, 42.0f}}}; // Outlet 2: measured operating duty.
}

// Return sensor wiring, calibration defaults, and manual EC temperature.
SensorConfig default_sensor_config()
{
    // ESP32-S3 DevKitC-1 N16R8: use GPIO numbers, not the XIAO D0 label.
    // pH SEN0161-V2: analog output directly to GPIO8 (ADC1 channel 7).
    // EC DFR0300 V2 K=1: output -> 10k -> GPIO10 (ADC1 channel 9) -> 20k -> GND.
    // Restore EC board voltage by multiplying the ADC pin voltage by 1.5.
    // GPIO4/5/6 remain reserved for pumps. Temperature defaults to MANUAL 25 C.
    // TS-300B GPIO11: verified 10k/10k divider; report voltage until NTU calibration.
    return {{8, {}}, {10, 1.5f, 25.0f, {}}, 11};
}

// Check enabled TFT pins and vertical offset against board limits.
bool valid_display_config(const DisplayConfig& display)
{
    if (!display.enabled) {
        return true; // Disabled hardware reserves no pins.
    }
    // DevKitC-1 N16R8 policy: keep the TFT away from USB, strapping,
    // flash/PSRAM pins, and default pump pins. Sensor conflicts are checked
    // separately against the supplied sensor map in valid_pin_assignments().
    const std::array pins{display.sclk, display.mosi, display.dc, display.reset};
    for (std::size_t i = 0; i < pins.size(); ++i) {
        if (pins[i] != 1 && pins[i] != 2 && (pins[i] < 7 || pins[i] > 18)) {
            return false;
        }
        for (std::size_t j = 0; j < i; ++j) {
            if (pins[i] == pins[j]) {
                return false;
            }
        }
    }
    return display.y_offset >= 0 && display.y_offset <= 80;
}

// Reject shared sensor pins and sensor/display/pump pin conflicts.
bool valid_pin_assignments(const SensorConfig& sensors, const DisplayConfig& display)
{
    // Check sensor ownership even if a display setting is invalid: its selected
    // pins must never be taken by an ADC input while the display is enabled.
    // Analog input support itself is checked by the ADC HAL.
    const std::array sensor_pins{sensors.ph.gpio, sensors.ec.gpio, sensors.turbidity_gpio};
    const std::array display_pins{display.sclk, display.mosi, display.dc, display.reset};
    for (std::size_t i = 0; i < sensor_pins.size(); ++i) {
        const int pin = sensor_pins[i];
        if (pin < 0) {
            return false;
        }
        for (std::size_t j = 0; j < i; ++j) {
            if (pin == sensor_pins[j]) return false;
        }
        for (const auto& pump : default_pump_config()) {
            if (pin == pump.gpio) {
                return false;
            }
        }
        if (display.enabled) {
            for (int display_pin : display_pins) {
                if (pin == display_pin) {
                    return false;
                }
            }
        }
    }
    if (display.enabled) {
        for (int pin : display_pins) {
            for (const auto& pump : default_pump_config()) {
                if (pin == pump.gpio) {
                    return false;
                }
            }
        }
    }
    return true;
}

} // namespace system_config
