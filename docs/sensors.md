# Sensor acquisition

| Input | ESP32-S3 pin | Analog connection |
| --- | --- | --- |
| Anode pH, SEN0161-V2 | GPIO8, ADC1 | Board A directly to the pin |
| Cathode pH, SEN0161-V2 | GPIO10, ADC1 | Second board A directly to the pin |
| Turbidity, TS-300B | GPIO11, ADC2 | Existing 10 kΩ series and 10 kΩ to ground, gain 2 |

When replacing EC, disconnect the DFR0300 board and remove its 10 kΩ / 20 kΩ divider from GPIO10.
Both pH channels expect board millivolts directly. Each SEN0161-V2 uses its own interface board with a common signal ground to the ESP32.

## Acquisition and storage

The monitoring task reads each input in sequence. The ADC HAL averages 32 samples per input and flags clipping before conversion. One acquisition timestamp links both pH readings to the turbidity board voltage. Each pH reading carries its own raw count, millivolts, value and status. A failed ADC read leaves that probe's pH unavailable while the other channels continue sampling. A floating analog pin can still produce an in-range voltage.

The latest 60 snapshots feed the TFT, serial reporting and web export. The TS-300B reports board voltage until an NTU conversion is established. [Display and storage](display.md) · [Dashboard and CSV](web_dashboard.md)

## Independent pH calibration

The sensor manager owns two instances of the same SEN0161-V2 driver. Each stores the measured board voltages in pH 7 and pH 4 buffers and applies the two-point equation.

```text
pH = 7 + 3 × (board_mV − V7) / (V7 − V4)
```

Factory estimates use 1500 and 2032.44 mV. A probe shows **Needs calibration** until its measured pair is saved. Calibrate and measure at similar temperatures because the calculation has no temperature correction. The normal firmware restores each probe independently on reboot. [Serial calibration](serial_calibration.md)

## Verification

Run `make check` to exercise separate buffer references, ADC failures, calibration storage, and the monitoring loop. On the board, use the normal firmware with the pumps stopped. Place one probe in pH 7 buffer and the other in pH 4, record the labeled readings, then rinse and swap buffers. Compare the TFT, serial output and exported CSV to verify the physical channel assignment.
