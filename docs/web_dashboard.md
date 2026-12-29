# Mobile dashboard

The ESP32-S3 serves two pages on the local network. **Status monitoring** shows
the reactor state, sample age, anode pH, cathode pH, and turbidity. **System control** contains
the pump controls and calibration forms. On a phone, select the setting and
then the pump or sensor.

## Setup

1. Activate ESP-IDF and run `make menuconfig`.
2. In **Reactor web dashboard**, enable the dashboard. Set the SSID and
   Wi-Fi password for your 2.4 GHz LAN or ESP32 hotspot.
3. Set a separate web control password of 12–64 printable ASCII characters.
   An empty password leaves monitoring and CSV export available.
4. Flash with `make flash PORT=/dev/ttyACM0`. Open the serial monitor with
   `make monitor PORT=/dev/ttyACM0` and use the printed URL on your phone.
   Substitute your board's serial port if needed.

Use a trusted local network. The pages use HTTP, so the control password and
readings are visible to anyone who can observe the connection. Keep the build
configuration and firmware files private because they contain the credentials.

## Pump control

Unlock **System control** with the web control password. Select a pump or **All
pumps**, then enter the flow target in mL/min and a duration of 1–60 whole seconds.
The Grothen G328 inlet uses the linear calibration fit
`Q = 1.66214 × PWM − 69.56428`. For a flow target `Q` in mL/min, the dashboard
and firmware use `PWM (%) = (Q + 69.56428) ÷ 1.66214`. A target of 70 mL/min
commands about 84.0% PWM. The fit covers 65–100% PWM, or about 38.47–96.65 mL/min.
The dashboard accepts 38.5–96.6 mL/min in 0.1 mL/min steps.

The group run retains the 70/30 outlet split and each outlet's own reference
point. The whole group request is rejected if any requested PWM is out of range. Automatic reactor operation remains blocked by its readiness checks.

The shared firmware task supervises the deadlines. A browser check-in renews
web supervision for four seconds. Closing or leaving the control page stops
check-ins, and the firmware commands the pumps off after the supervision
interval expires. A different browser cannot take over an active run. USB STOP
and the web **Stop all pumps** both go through the FSM. An individual stop during
a grouped web run stops the group to avoid changing the flow balance. Keep the
motor power disconnect accessible during testing.

## Sensor calibration

Calibration requires IDLE with all manual pumps stopped. **Read sensor voltages**
takes a fresh sample and reports anode pH, cathode pH, and turbidity board voltages and statuses
without changing saved settings. The monitoring task owns sensor reads and NVS.

Enter the selected probe’s measured pH 7 and pH 4 reference voltages, or
a known turbidity reference and measured voltage. The web forms use the same
validation and persistence as the [USB calibration commands](serial_calibration.md).
Saving a turbidity reference leaves the live output in volts.

## Research CSV

**Export CSV (.csv)** downloads up to 60 samples in chronological order. Use
`time_since_boot_s` as the X-axis and `anode_ph`, `cathode_ph`, and
`turbidity_board_voltage_v` as the measurement columns. The remaining columns give
the sample number, sensor statuses, and
the two pH board voltages in mV. Missing or invalid plotted measurements stay blank.
Time and history reset when the ESP32 reboots.

## Hardware checks

- Open both pages from a phone in LAN mode and hotspot mode. Confirm control
  rejects an incorrect password.
- Confirm individual and grouped starts, timer expiry, USB STOP, and web STOP.
  Disconnect the phone during a supervised run and measure the actual stop delay.
- Compare sensor voltages with serial. The TS-300B uses ADC2, which Wi-Fi also uses.
- Check calibration with actual reference solutions and confirm saved values
  after restart. Export the CSV and plot the three measurement columns.
