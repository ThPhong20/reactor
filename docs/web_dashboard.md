# Mobile sensor dashboard

The normal ESP32-S3 firmware can host a browser dashboard on the local network. The system status row shows the connection, reactor state, and age of the latest sample. The pH, EC, and turbidity panels each show a reading and sensor status. They stack vertically on a phone. Turbidity is shown as sensor board voltage.

## Setup

1. Activate the ESP-IDF environment and run `make menuconfig`.
2. Open **Reactor web dashboard** and enable it. The dashboard is off by default.
3. Select one Wi-Fi mode and enter its network name and password.

   | Mode | ESP32 connection | Phone connection |
   | --- | --- | --- |
   | Existing network | Joins a 2.4 GHz Wi-Fi network | Joins the same LAN |
   | Hotspot | Creates its own password-protected Wi-Fi network | Joins the ESP32 hotspot directly |

4. Flash with `make flash PORT=/dev/ttyACM0` and open the serial monitor with `make monitor PORT=/dev/ttyACM0`. Substitute your board's serial port if needed.
5. Open the printed dashboard URL in the phone's browser. The dashboard polls the ESP32 approximately once per second and marks stale readings or a lost connection automatically.

The dashboard uses local HTTP. Use a trusted network and keep the generated build configuration and firmware private because they contain the Wi-Fi credentials.

## Excel export

Select **Export Excel (.xlsx)**. The phone builds and downloads `reactor-readings.xlsx` from a copy of the latest 60 readings. If the ESP32 has collected fewer than 60, the workbook includes only the available readings. Rows run from oldest to newest.

The workbook includes the sample number and time since boot in milliseconds, pH, EC25 in mS/cm, EC temperature input, sensor board voltages in mV, and each sensor's status. A missing pH or EC value produces a blank cell while the status column preserves the reason. The sensor history lives in RAM and clears when the ESP32 restarts.

## Verification

The LAN and hotspot firmware builds passed, along with all 86 host tests. A browser test with simulated responses checked live values, stale and disconnected states, and the export payload. A separate workbook check confirmed that it contained 60 ordered readings and a blank entry for a missing sensor value.

On the physical board, check that:

1. A phone can open the dashboard in both Wi-Fi modes.
2. The three panels update and agree with serial readings. Pay particular attention to the TS-300B on GPIO11, which uses ADC2. Wi-Fi also uses ADC2, so compare turbidity readings with Wi-Fi active and inactive.
3. Turning the phone's Wi-Fi off shows a disconnected state, and reconnecting restores live readings.
4. After collecting at least 60 samples, the export opens in Excel with 60 data rows and the expected units and statuses.

## Source files

- [Wi-Fi setup](../src/application/web_dashboard/dashboard.cpp) handles Wi-Fi startup, reconnection, and publishing the URL on serial.
- [HTTP handlers](../src/application/web_dashboard/http.cpp) serve the dashboard, `/api/latest`, and `/api/history`. The server copies readings under the application lock and sends them after releasing it.
- [Dashboard](../src/application/web_dashboard/dashboard.html), [live updates](../src/application/web_dashboard/dashboard.js), and [workbook generation](../src/application/web_dashboard/workbook.js) run in the phone's browser.
