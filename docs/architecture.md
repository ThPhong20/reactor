# Reactor firmware architecture

The ESP32-S3 DevKitC-1 N16R8 uses two tasks for monitoring and serial control. The monitoring task owns the sensors, their calibration, sample history and TFT. A priority-3 FreeRTOS task handles USB input and the three manual pump timers. At boot the firmware commands zero duty on all pumps and evaluates the reactor state machine. [Entry point](../src/main.cpp) · [Startup and monitoring loop](../src/application/app.cpp)

```mermaid
flowchart LR
    USB[Native USB] --> Console[Serial control task]
    Console -->|one calibration request| Monitor[Monitoring task]
    ADC[Anode pH / cathode pH / turbidity] --> Monitor
    Monitor --> History[60 records in RAM]
    History --> FSM[Reactor state machine]
    History --> TFT[TFT changed rows]
    History --> Stream[Optional serial reports]
    History --> Web[Optional HTTP server task]
    Web --> Phone[Phone dashboard and CSV export]
    Monitor --> NVS[Saved calibration]
    Console -->|manual pump commands| Pumps[Pump manager]
    FSM -->|coordinated start or shutdown| Pumps
    Pumps --> PWM[3 LEDC outputs]
```

## How a command runs

- **Manual pump.** In IDLE, `pump inlet 90 5` commands the inlet at 90% duty for five seconds. Each pump has its own deadline. The serial task checks deadlines and USB presence on a 20 ms schedule. Sampling, display transfers and flash storage run outside the control lock. The 20 ms interval is a scheduling target. Physical stop latency still needs measurement.
- **Shutdown.** The control lock serializes FSM transitions and PWM writes. Both `pump stop` and `!` send STOP through the FSM. Its shutdown callback cancels all manual timers and attempts to stop every pump, including after a failed write. A single-channel stop in IDLE leaves the other channels on their own timers. A detected USB disconnect ends an active manual run.
- **Calibration.** The serial task validates the command and copies its action and numeric values into a one-item queue. A pending request reserves the sensors and blocks pump starts. The monitor wakes on a request during the sample delay and commits new coefficients before applying them. The two pH driver instances use separate NVS records and validate both buffer voltages on save and restore. NVS also holds one turbidity reference pair.
- **Reporting.** `stream on` enables periodic sensor reports. Boot defaults to quiet monitoring. Command replies and state changes use the same nonblocking USB transport. A full TX buffer can drop a line.

[Serial commands and calibration](serial_calibration.md) · [FSM guards and transitions](state_machine.md)

## Where to make changes

| Responsibility | Source |
| --- | --- |
| Task startup, shared control lock, monitoring cycle | [app.cpp](../src/application/app.cpp) |
| USB line editing, command dispatch, task and queue | [calibration_console.cpp](../src/application/calibration_console/calibration_console.cpp) |
| Manual duties, per-pump deadlines and shared shutdown | [manual_pumps.cpp](../src/application/calibration_console/manual_pumps.cpp) |
| Calibration requests, versioned NVS records and live settings | [calibration.cpp](../src/application/calibration_console/calibration.cpp) |
| Reactor states, readiness checks and output order | [state_machine.cpp](../src/application/state_machine/state_machine.cpp) |
| Device wiring, operating duties, calibration limits | [system_config.h](../src/common/system_config.h) and [system_config.cpp](../src/common/system_config.cpp) |
| Sensor snapshots, timestamps and per-input status | [sensor_manager](../src/application/sensor_manager/) and [data_store](../src/application/data_store/) |
| Optional Wi-Fi dashboard, HTTP endpoints, supervised controls, and browser export | [Web dashboard](../src/application/web_dashboard/) |
| Display labels and units, then text rendering | [display_manager](../src/application/display_manager/) and [TFT driver](../src/driver/tft/) |
| Device conversions and outputs, then ESP-IDF peripheral calls | [Drivers](../src/driver/) and [hardware abstraction](../src/hal/) |

## Sensors, storage and outputs

Each monitoring cycle timestamps the start of acquisition, reads the enabled inputs and saves a snapshot with each input's status. RAM holds the latest 60 records, including failures, until restart. The monitor evaluates the FSM with the latest snapshot and updates the TFT. The first frame fills the screen. Subsequent updates transfer only rows with changed text or color. [Sensor storage and display](display.md)

When Wi-Fi monitoring is enabled, the ESP-IDF HTTP server runs in its own task.
It copies the latest record or the current history under the shared control lock
and releases the lock before sending data. The phone builds the CSV from the
history response. Authenticated control requests share the USB pump supervision
and the monitoring task’s calibration queue. [Wi-Fi setup and export](web_dashboard.md)

| Peripheral | GPIO | Configuration |
| --- | --- | --- |
| Anode pH, SEN0161-V2 | 8 | Direct ADC input, two-buffer calibration |
| Cathode pH, SEN0161-V2 | 10 | Direct ADC input, independent two-buffer calibration |
| Turbidity, TS-300B | 11 | 10 kΩ / 10 kΩ divider, board voltage with gain 2 |
| Inlet, outlet 1, outlet 2 | 4, 5, 6 | 10 kHz, 10-bit PWM. Saved duties 90%, 65%, 42% for targets 70, 49, 21 mL/min |
| ST7789 TFT | 7, 9, 2, 1 | SPI clock, data, DC, reset respectively |

Automatic reactor START remains blocked pending combined flow verification, calibrated sensor readiness, physical interlocks and an electrode power-control backend. The turbidity reference still needs a conversion model for NTU. [Pump configuration](pumps.md) · [Sensor acquisition](sensors.md)

## Hardware-test image and host tests

`make hardware-build` selects a separate entry path. Its watchdog-supervised actuator task receives fresh sensor records from a monitoring task through a queue. Both images share the native USB HAL and device drivers. The hardware-test image has its own command set and controller. [Hardware bring-up](hardware_bringup.md)

`make check` runs the host tests, including three 90-cycle monitoring simulations. Console tests exercise the normal command parser, FSM callbacks and queue handoff with simulated USB, time, storage and pump outputs. `make build` compiles the normal ESP32-S3 image. [Host simulation](simulation.md) · [Build targets](../Makefile)
