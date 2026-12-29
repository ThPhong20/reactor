// Host reference vectors for the two SEN0161-V2 signal paths.
#include "driver/ph/ph.h"
#include "hal/adc/adc.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {
constexpr int ph_gpio = 8;
constexpr int cathode_gpio = 10;
float ph_pin_mv = 0;
float cathode_pin_mv = 0;

// Compare the public driver result, including its calibration status.
void expect(const char* label, sensor_data::Reading reading, float expected)
{
    if (reading.status != sensor_data::Status::Ok || !std::isfinite(reading.value) ||
        std::fabs(reading.value - expected) > 0.0001f) {
        std::fprintf(stderr, "%s: expected %.4f, got %.4f (status %d)\n",
                     label, expected, reading.value, static_cast<int>(reading.status));
        std::exit(EXIT_FAILURE);
    }
}
} // namespace

namespace hal::adc {
bool configure(int gpio) { return gpio == ph_gpio || gpio == cathode_gpio; }

// Supply calibrated pin millivolts as the ADC would after averaging.
bool read(int gpio, Sample& sample)
{
    if (!configure(gpio)) return false;
    sample = {0, gpio == ph_gpio ? ph_pin_mv : cathode_pin_mv, false};
    return true;
}
} // namespace hal::adc

int main()
{
    // Non-default references expose code that silently uses factory coefficients.
    drivers::ph::Sensor anode, cathode;
    if (!anode.init({ph_gpio, {1450, 2050, true}}) ||
        !cathode.init({cathode_gpio, {1480, 2080, true}})) {
        std::fputs("pH initialization failed\n", stderr);
        return EXIT_FAILURE;
    }

    ph_pin_mv = 1450;
    expect("pH neutral buffer", anode.read(), 7.0f);
    ph_pin_mv = 2050;
    expect("pH acid buffer", anode.read(), 4.0f);
    ph_pin_mv = 1600;
    expect("pH quarter-span", anode.read(), 6.25f);

    cathode_pin_mv = 1180;
    expect("cathode alkaline reading", cathode.read(), 8.5f);
    expect("anode still uses its own references", anode.read(), 6.25f);
}
