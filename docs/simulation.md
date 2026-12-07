# Host system simulation

The 2026-11-30 host run exercised the normal monitoring loop against synthetic
inputs and a virtual clock. The console suite separately exercises commands,
pump timers and calibration with deterministic task and queue adapters.

## What runs

`src/test/system_simulation.cpp` links the actual `app.cpp`, scheduler,
pump/sensor managers and drivers, RAM store, TFT formatter/renderer, and serial
telemetry. Simulated ADC, PWM, LCD, clock/delay, and serial boundaries replace
hardware. Each scenario runs the real application loop for 90 cycles with a
virtual clock. A host-only exception ends the infinite loop at its delay boundary.

The inputs are synthetic voltages around the default pH and EC calibration
points. They are not predictions of the reactor chemistry. The turbidity input supplies board voltage. NTU and theoretical pH remain pending. Pumps remain at zero duty,
matching current application behavior. Pump actuation/failure scenarios are
covered separately by the existing pump host tests.

This rerun uses saved pump duties of 90% (70 mL/min inlet), 65% (49 mL/min
outlet 1), and 42% (21 mL/min outlet 2). Those flows are user measurements,
not simulation results. The application starts in `IDLE / VERIFY PUMP FLOWS`
and rejects START; saved duties do not turn outputs on at boot.

## Run again

```bash
cmake -S src/test -B build/host-tests
cmake --build build/host-tests
ctest --test-dir build/host-tests --output-on-failure

# Run only the three simulations and print their summaries:
ctest --test-dir build/host-tests -R '^simulation_' -V
```

Outputs are under `build/host-tests/simulation/normal/`, `faults/`, and `slow_sensor/`:

- `summary.txt`: result and counters.
- `trace.csv`: report timestamps, sensor/display states, and pump duties.
- `serial.log`: actual application telemetry generated during the run.
- `tft-normal.svg`: actual TFT renderer pixels at cycle 5.
- `tft-ph-check.svg`: actual TFT renderer pixels at cycle 22, including the
  injected pH error in the faults scenario. These are framebuffer captures;
  they do not validate physical SPI transfer, panel colors, or orientation.

Generated outputs are ignored build artifacts and are regenerated on each run.

## Scenarios and results

| Scenario | Injected behavior | Result |
| --- | --- | --- |
| Normal | Changing pH/EC voltages over 90 cycles | Passed; 90 reads per sensor, 91 complete TFT frames including startup |
| Slow TFT | Cycles 10–19: 20 ms per strip instead of 2 ms | Passed; monitoring continues, report spacing grows |
| pH failure | Cycles 20–24: ADC read fails | Passed; pH unavailable, EC continues; pH recovers afterward |
| EC failure | Cycles 40–44: ADC read fails | Passed; EC unavailable, pH continues; EC recovers afterward |
| TFT timeout | Cycle 60: simulated 250 ms failure response | Passed; failure reported, further TFT writes stop, sensor sampling continues through cycle 89 |
| Slow sensor | Separate run, cycle 30: EC read delayed by 4 seconds | Passed after fix; batch marked stale, next normal batch recovers |
| Pump startup | All cycles | Passed; all simulated outputs remain zero |

| 90-cycle run | pH / EC / turbidity reads | Completed TFT updates including boot | Strips sent | Virtual elapsed time |
| --- | --- | --- | --- | --- |
| Normal | 90 / 90 / 90 | 91 | 242 | 91,564 ms |
| Injected faults | 90 / 90 / 90 | 61 | 167 | 92,006 ms |
| Slow EC read | 90 / 90 / 90 | 91 | 244 | 95,568 ms |

Previously, the same normal scenario sent 910 strips. Caching each row’s text
and color avoided 668 transfers. The fault run still erased failed readings,
reported the TFT timeout, and continued collecting samples after display shutdown.
The slow EC scenario inserted a four-second delay at cycle 30, showed stale
data for that batch and recovered on cycle 31.

## Timing interpretation

Timing assumptions are 4 ms per averaged sensor read, 2 ms per normal TFT strip,
20 ms per slow strip, and 250 ms for the failed transfer. Serial output and CPU
calculation time are assigned zero virtual duration. These are controlled test
inputs, not measured ESP32 timings or worst-case bounds.

| Condition | Simulated interval between serial reports |
| --- | --- |
| Normal (maximum) | 1,018 ms |
| Slow TFT (maximum during cycles 10–19) | 1,072 ms |
| TFT timeout cycle | 1,262 ms |
| After TFT is disabled | 1,012 ms |
| Slow sensor cycle | 5,020 ms |

These intervals describe the monitoring loop. The USB pump task runs separately
on the ESP32. Its scheduling latency, stack use and physical STOP timing require
board measurements.
