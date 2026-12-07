# Serial calibration — normal firmware

Use native USB at 115200 baud after flashing the normal image. Commands end
with Enter. Input is echoed and Backspace is supported. A dedicated priority-3 FreeRTOS task checks serial input and pump deadlines
every 20 ms. Sensor reads and TFT transfers run in the monitoring task.
Unfinished commands expire after 5 seconds without input; press Enter and retype.
USB bus disconnect/reconnect clears unfinished commands and buffered input.
Periodic sensor reports are OFF at boot. Use `stream on` to enable them and
`stream off` to silence them; sampling and TFT updates continue. Calibration
requires reactor IDLE. Keep pump and electrode power off while handling standards.
The hardware-test image does not expose these commands.

```
help
cal read
cal show
```

`cal read` reports current reconstructed sensor-board millivolts and numeric
status codes. Never use clipped, failed, or out-of-range samples as references.
Check the normal sensor telemetry for readable status explanations.

## pH

Rinse between reference buffers. Record stable board millivolts in pH 7.00 and
pH 4.00 buffers at similar temperature, then enter:

```
cal ph V7_mV V4_mV
```

Replace placeholders with your measured numbers. Accepted windows are
1322 < V7 < 1678 and 1854 < V4 < 2210 mV. The command saves both references in
NVS and applies them to the initialized pH driver. Do not enter defaults as
though they were measurements.

## EC

Measure board millivolts in 1.413 and 12.88 mS/cm standards. Calculate each
factor using the standard's reference conductivity at 25 C and measured liquid
temperature T:
    
K = reference_EC25 * (1 + 0.0185 * (T - 25)) / (board_mV / 164)

```
cal ec Klow Khigh
```

Both factors must be strictly between 0.5 and 1.5. Values are saved and applied.
The operating compensation temperature remains manually configured (default
25 C); this command does not measure temperature or change that setting.

## TS-300B turbidity

```
cal turb reference_NTU board_mV
```

Records one known reference point in NVS, replacing the previous point.
NTU must be nonnegative and board voltage must be >0 and <=4500 mV.
This is reference storage only: it does not enable NTU conversion, change TFT
units, or satisfy calibrated-turbidity FSM readiness. A verified model and
additional reference measurements are still needed.

## Persistence and failures

`cal show` prints saved pairs. pH/EC records are validated and restored after
sensor initialization on reboot. Invalid records are rejected. Storage failures
are reported; firmware never automatically erases the NVS partition. A saved
record may fail to apply if the sensor is not initialized; the console reports
that distinction. Commands do not start pumps or relax reactor START guards.

Build: `make build`. Flash: `make flash PORT=/dev/ttyACM0` after SDK activation.
No calibration values should be saved without actual reference measurements.

## Independent manual pump commands

Normal firmware accepts these commands over native USB (press Enter):

```
pump inlet 90 5
pump outlet1 65 5
pump outlet2 42 5
pump inlet stop
pump stop
pump status
```

Each start affects only the named pump. Duty is greater than 0 and at most 100%;
duration is 1–60 whole seconds. Different pumps can run concurrently with separate
timers. Stop an already-running pump before changing its duty or duration.
`pump stop` stops all three; `!` requests all-pump shutdown without Enter (press
Enter afterward to discard any unfinished input). Values are temporary; saved
operating duties do not change. Status reports commanded duty, not measured flow.

These are supervised manual water tests in reactor IDLE, bypassing sensor guards.
Calibration commands are blocked until all manual pump timers have stopped.
Hardware errors stop all pumps and latch a fault until reboot. USB bus loss
also requests shutdown, but closing a terminal may leave the USB bus connected.

The serial task owns manual timers and input. A short shared control lock
serializes PWM writes with FSM transitions; it is never held for sensor, TFT,
or NVS operations. Calibration requests use a one-item queue and run in the
sensor-owning task; pump starts are blocked until the request finishes.
USB writes do not wait for the host; output can be dropped if its buffer is full.

The 20 ms interval is a scheduling target, not a hardware safety guarantee.
No independent motor cutoff or fast task watchdog is introduced. Keep the motor
power disconnect accessible and electrode power disconnected during manual tests.
Closing a terminal does not necessarily disconnect the USB bus.

Host tests exercise the normal console and FSM together with simulated USB,
clock, queue, NVS and pump adapters. A `!` anywhere in one USB read discards
all commands in that batch.
These tests do not establish real-board timing or replace a physical STOP test.
