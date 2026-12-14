# ESP32-S3 Reactor Monitoring & Control

Embedded firmware for monitoring pH and electrical conductivity, displaying sensor readings, and controlling three peristaltic pumps in a reactor system.

**Stack:** C++ · ESP-IDF · ESP32-S3 · ADC · SPI/TFT · PWM

## Project overview

The firmware separates application logic, device drivers, and hardware interfaces. Sensor readings pass through acquisition and filtering into a 60-record RAM history, serial telemetry, and a TFT display. Pump control is exposed through explicit commands; automatic reactor operation is still in development.

**Project status:** In development. Integrated hardware validation remains pending.

[Architecture](docs/architecture.md) · [Development progress](docs/progress.md) · [Sensors](docs/sensors.md) · [Pump control](docs/pumps.md) · [Display](docs/display.md)

## Implementation status

ESP-IDF C++ firmware organized around the reactor system architecture.
The design targets the ESP32-S3 DevKitC-1 N16R8 and uses the installed SDK's
default C++ standard (currently C++26).

The monitor reads pH, EC and turbidity voltage, keeps 60 samples in RAM and
updates the TFT. Native USB provides independent timed pump commands, calibration
storage and optional streaming. Automatic START awaits flow verification,
interlocks and power control. See [the state machine](docs/state_machine.md)
and [serial commands](docs/serial_calibration.md).
See [development progress](docs/progress.md) for the status and next steps.

See [system simulation](docs/simulation.md) for repeatable software checks,
injected sensor/display failures, and captured TFT output.

## Structure

```text
reactor/
├── main/CMakeLists.txt          # Registers firmware sources and SDK dependencies
├── src/
│   ├── main.cpp                # Single ESP-IDF app_main entry point
│   ├── application/
│   │   ├── app.{h,cpp}          # Application orchestration
│   │   ├── calibration_console/ # USB input, timed manual pumps and saved calibration
│   │   ├── hardware_test/      # Separate integrated test application
│   │   ├── data_store/         # Latest 60 sensor records in RAM
│   │   ├── display_manager/    # Sensor values and status for TFT
│   │   ├── scheduler/          # Timer / scheduler
│   │   ├── sensor_manager/     # Read / filter / calibrate
│   │   ├── turbidity_manager/  # TS-300B voltage monitoring
│   │   ├── state_machine/      # Guarded transitions, stop, faults, and reset
│   │   ├── pump_manager/       # Pump 1 / Pump 2 / Pump 3
│   │   └── telemetry/          # Telemetry / serial monitor
│   ├── driver/
│   │   ├── pump_pwm/           # Pump PWM driver
│   │   ├── ph/                 # pH driver
│   │   ├── ec/                 # EC driver
│   │   ├── turbidity/          # TS-300B raw-voltage driver
│   │   ├── tft/                # Text renderer for 240x240 TFT
│   │   └── serial/             # Serial output driver
│   ├── hal/
│   │   ├── timers_watchdog/    # Timers / watchdog
│   │   ├── pwm/                # PWM / LEDC
│   │   ├── adc/                # ADC
│   │   ├── lcd/                # SPI2 / ST7789 / DMA transfers
│   │   └── serial/             # Native USB transport
│   ├── common/                # Shared configuration and utilities
│   └── test/                  # Pump, sensor, storage/display host tests
├── docs/                      # Architecture and module responsibilities
├── sdkconfig                  # Existing active target configuration
├── sdkconfig.defaults.esp32s3  # N16R8 board defaults
└── build/                     # Generated output (ignored)
```

Implemented modules have matching headers and implementation files.
See [the architecture guide](docs/architecture.md) for the layer boundaries.

## Build (ESP-IDF)

For supervised hardware tests, see [hardware bring-up](docs/hardware_bringup.md).
`make hardware-build` creates an integrated native-USB hardware test with timed commands;
it is separate from the normal monitoring firmware. `make check` runs host tests.

Activate the ESP-IDF environment first. To build for the architecture's
ESP32-S3 N16R8 board using a separate build directory and configuration:

```bash
idf.py -B build/esp32s3 \
  -D IDF_TARGET=esp32s3 \
  -D SDKCONFIG=build/esp32s3/sdkconfig \
  -D SDKCONFIG_DEFAULTS=sdkconfig.defaults.esp32s3 build
```

Use the same options with `flash monitor` to flash that build. The board profile
selects 16 MB flash and Octal PSRAM. Pump GPIOs are assigned in shared configuration.

The Makefile uses those same settings: `make build`, `make flash`, and
`make monitor` all select the N16R8 build. `make clean` cleans only that build.

`idf.py build` continues to use the existing root `sdkconfig` (currently ESP32-S3,
2 MB flash, PSRAM disabled).
The separate S3 build preserves that configuration.

## Mobile sensor dashboard

1. Activate ESP-IDF and run `make menuconfig`. Under **Reactor web dashboard**,
   enable the dashboard and choose an existing 2.4 GHz network or the ESP32
   hotspot. Enter the SSID and password. In hotspot mode, choose your own password.
2. Flash with `make flash PORT=/dev/ttyACM0` and open the serial monitor to find
   the printed dashboard URL.
3. Connect your phone to the same Wi-Fi network, or to the ESP32 hotspot, and
   open that URL. The read-only page refreshes approximately once per second.
4. Select **Export Excel (.xlsx)** to download up to 60 readings, oldest first.
   The workbook includes sample time since boot, sensor readings, units, and
   sensor statuses. Turbidity is recorded as board voltage.

The dashboard is off by default. Use it on a trusted local network and keep
the generated build configuration and firmware private because they contain
the Wi-Fi credentials. The phone builds the workbook locally without internet
access. Export before power-off if you need to keep the readings. See the
[dashboard guide](docs/web_dashboard.md) for the workbook fields and hardware checks.

## Notes

Local per-component bench tests live in the sibling folder `../benchtest/`,
outside this repository and its firmware build.

The pump manager configures three PWM outputs at startup, all initially off:
GPIO 4 is the 70 mL/min inlet, GPIO 5 is the 49 mL/min outlet, and GPIO 6 is the
21 mL/min outlet. PWM uses 10 kHz and 10-bit resolution. The inlet's saved duty is
90%, measured at 70 mL/min; outlet 1 uses 65%, measured at 49 mL/min.
Outlet 2 uses 42%, measured at 21 mL/min.
Saved duties are applied only when explicitly commanded, not at startup.
See [pump control](docs/pumps.md) for APIs, calibration, and host tests.

pH (SEN0161-V2) uses GPIO8; EC (DFR0300 V2 K=1) uses GPIO10 through a 10k/20k
voltage divider. The main loop averages 32 ADC samples per sensor and sends
periodic readings when streaming is enabled. Default coefficients are marked as
uncalibrated estimates. EC uses a manual temperature setting, initially 25 C.
See [sensor acquisition](docs/sensors.md) for wiring, calibration, and tests.

Each sample is saved with its uptime and status in a 60-record RAM history,
then sent to serial telemetry and the GMT130/ST7789 240x240 TFT. The TFT uses
GPIO7 SCLK, GPIO9 MOSI, GPIO2 DC, and GPIO1 RESET on the DevKitC-1 N16R8.
GPIO11 (ADC2 channel 0) reads TS-300B board voltage through its installed
10 kΩ / 10 kΩ divider. NTU conversion and EC-based theoretical pH remain pending.
RAM history clears at power-off. NVS retains the saved sensor calibration.
See [sensor storage and TFT](docs/display.md) and the [code review](docs/code_review.md).
