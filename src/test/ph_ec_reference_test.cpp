// Host reference vectors for the SEN0161-V2 and DFR0300 V2 signal paths.
#include "driver/ph/ph.h"
#include "driver/ec/ec.h"
#include "hal/adc/adc.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {
constexpr int ph_gpio = 8;
constexpr int ec_gpio = 10;
float ph_pin_mv = 0;
float ec_pin_mv = 0;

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
bool configure(int gpio) { return gpio == ph_gpio || gpio == ec_gpio; }

// Supply calibrated pin millivolts as the ADC would after averaging.
bool read(int gpio, Sample& sample)
{
    if (!configure(gpio)) return false;
    sample = {0, gpio == ph_gpio ? ph_pin_mv : ec_pin_mv, false};
    return true;
}
} // namespace hal::adc

int main()
{
    // Non-default references expose code that silently uses factory coefficients.
    if (!drivers::ph::init({ph_gpio, {1450, 2050, true}}) ||
        !drivers::ec::init({ec_gpio, 1.5f, 30.0f, {1.1f, 0.9f, true}})) {
        std::fputs("pH or EC initialization failed\n", stderr);
        return EXIT_FAILURE;
    }

    ph_pin_mv = 1450;
    expect("pH neutral buffer", drivers::ph::read(), 7.0f);
    ph_pin_mv = 2050;
    expect("pH acid buffer", drivers::ph::read(), 4.0f);
    ph_pin_mv = 1600;
    expect("pH quarter-span", drivers::ph::read(), 6.25f);

    // Fixed pin inputs from the inverse reference equation at 30 C:
    // pin_mV = EC25 * 164 * 1.0925 / (range_factor * divider_gain).
    ec_pin_mv = 153.43467f;
    expect("EC low standard", drivers::ec::read(), 1.413f);
    ec_pin_mv = 1709.41452f;
    expect("EC high standard", drivers::ec::read(), 12.88f);
    ec_pin_mv = 153.43467f;
    expect("EC return to low range", drivers::ec::read(), 1.413f);
}
