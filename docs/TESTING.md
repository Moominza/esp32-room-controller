# Testing

## PC tests (no hardware)

`pio test -e native`

| Suite | Covers | Data |
|---|---|---|
| `test_radar_frames` | LD2410C parsing, bad frames, timeout, rollover | simulated |
| `test_radar_commands` | Command bytes, replies, timeouts, command spacing | simulated |
| `test_ld2450` | Tracking frames, signs, resynchronisation, timeout | two frames captured from hardware, others simulated |
| `test_room` | Presence rules, transform, zones, layout validation, API JSON, no secrets in status, event log, name and Wi-Fi validation | made up |
| `test_wifi_policy` | Connect, access point, retry, roaming, rollover | made up |
| `test_core` | Pin checks, console commands | - |

PC tests say nothing about a physical sensor.

## ESP32-S3 checks (2026-11-30, physical hardware)

| Check | How | Result |
|---|---|---|
| Web protection, zones, live data | `scripts/hw_check_web.py` | Passed; zones agreed 40/40 |
| Firmware update over Wi-Fi | `scripts/ota_upload.py` | Passed |
| Reliability and recovery | see [RELIABILITY.md](RELIABILITY.md) | No failed status requests |
| Tracking mode | `TRACK MULTI` | Acknowledged; read-back not answered |

The web checks and the update ran before the access point roaming change.

## Physical hardware checks (2026-11-30)

Board: ESP32-D0WD-V3. Sensor: module sending LD2450 frames, on UART2.

| Check | How | Result |
|---|---|---|
| Live tracking | Serial and `/api/status` | One target, plausible changing X, Y and speed |
| Stability | 60 samples over about 70 s | Online in 60/60, 0 invalid frames |
| Authentication and hostile requests | `scripts/hw_check_web.py` | Passed, no restart |
| Zones | same script: whole-room and corner zone against live positions | Two runs, 40/40 samples agreed each (room occupied in 7 and 38) |
| Sensor type selection, unavailable reporting | `scripts/hw_check_sensor.py` | Passed |
| Firmware update over Wi-Fi | `scripts/ota_upload.py` | Passed |
| Pages at 1280 and 390 px | Headless Edge screenshots | Loaded, no console errors |

LD2410C views and settings forms were exercised in a browser against a mock
controller with made-up data.

## Network behaviour measured on 2026-11-30

- A silent TCP connection delayed requests by about 5 s before
  `DashboardServer`; about 0.25 s afterwards (one of five samples 1.0 s).
- With that fixed, some requests still took 2-12 s. Over 90 s, 6 of 111 pings to
  the board were lost and the slowest took 2.5 s, coinciding with slow requests.
  RSSI was about -60 dBm. The cause has not been isolated; the stored settings
  lock the board to one access point.

## Not yet tested on hardware

- Position accuracy against a tape measure, and left/right orientation
- Two or three simultaneous people, controlled
- Unplugging the sensor
- Captive portal pop-up; router outage
- LD2410C
- Runs longer than about half an hour
