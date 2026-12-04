# ESP32 Room Controller and Paradox MG5050 tools

This repository holds two related pieces of work:

1. **[Upgrading a Paradox MG5050 over a network serial gateway](docs/mg5050-upgrade-guide.md)**:
   InField, a PC-side adapter and an Arduino Leonardo ETH. Done once, on one
   panel (7.01.012 to 7.16.000). **It erases the panel's firmware; read the
   warnings first.**
2. **The ESP32 room controller** described below.

Not affiliated with or endorsed by Paradox; product names belong to their
owners. No Paradox software or firmware is included. Licensed under the
[MIT licence](LICENSE), without warranty.

## ESP32 room controller

Firmware that turns an ESP32 into a local presence-sensor gateway with its own
web dashboard. Home Assistant (MQTT) integration is planned and not yet built.

**Status: alpha, Phase 1 open.** Phase 1 (LD2450 on the local UART with a live
room view and detection zones) runs on an ESP32-S3. The physical accuracy walk
test and a controlled two-person test are still to be done. See
[ROADMAP.md](ROADMAP.md).

This is an experimental device. It is not a certified security detector and it
does not classify humans versus pets.

## What works

| Feature | State |
|---|---|
| LD2450 tracking: X, Y, speed, distance, target count | Verified on hardware with one target; some two-target frames seen without a controlled test; three targets simulated only |
| Top-down room view, room size, sensor mounting, four rectangular zones | Zones verified on hardware; mounting math tested on the PC |
| Sensor type selection (LD2450 / LD2410C) | Switching verified on hardware |
| Unreachable sensor reported as "unavailable", never "clear" | Verified on hardware |
| Wi-Fi station | Verified on hardware; reconnect after a router outage not tested |
| Moving to a much stronger access point of the same network | Verified on hardware |
| Setup access point and first-time Wi-Fi setup | Used once from a phone; the sign-in pop-up page did not work before setup was made sign-in free |
| Web login for changes, firmware update over Wi-Fi | Verified on hardware |
| LD2410C readings and gate view | Simulated data only |
| LD2450 tracking mode | Set commands are acknowledged; the module does not answer the read-back, so the mode is shown as not confirmed |
| LD2450 firmware version | **Not working**: the attached module does not answer |
| LD2410C setting changes, Bluetooth sensors, MQTT, alarm output | Not implemented |

## Using the dashboard

Open `http://<controller-address>/` or `http://room-xxxx.local/`. The address is
printed on the serial console (command `WIFI`).

| Page | Contents |
|---|---|
| Overview | Every sensor: room, presence, communication health, zones |
| Live Tracking | Room plan with up to three targets, zones, 60 s history |
| Presence Sensors | Sensor details (LD2410C: distance gates); name, room, model |
| Calibration | Tracking mode, room size, sensor position and direction, mirroring, zones |
| Radar Diagnostics | Raw target slots, targets per frame, raw recording, command trace |
| Network | Wi-Fi, device name, restart |
| System Diagnostics | Connection, web server, Wi-Fi, memory, radar timing, CSV export, firmware update, event log |

Viewing needs no login. To change anything, sign in as `admin` with the
**setup key**, which the serial command `KEY` shows. Pages use plain HTTP, so
use the controller only on a network you trust.

### First start without Wi-Fi

The controller opens the network `RoomCtl-XXXX` (password `12345678`). Join it,
open `http://192.168.4.1/#network`, and enter your Wi-Fi. No sign-in is needed
for this until the controller has connected to a network for the first time.

It also opens that network when the stored network has been unreachable for 20
seconds. After Wi-Fi details have worked once, changes need the `admin` sign-in
again, also on the hotspot. After you save new, not yet working details, setup
is sign-in free until they connect.

**Risk:** the hotspot password is public. While setup is open, anyone nearby can
configure the controller. Change `ROOM_SETUP_AP_PASSWORD` if that matters.

## Build, test, install

Requirements: [PlatformIO](https://platformio.org/). Native tests also need a
host C++ compiler (on Windows, for example
`winget install BrechtSanders.WinLibs.POSIX.UCRT`).

```powershell
pio test -e native                                   # PC tests
pio run -e esp32s3                                   # compile (default)
pio run -e esp32s3 -t upload --upload-port COMx      # first install, USB
python scripts/ota_upload.py <address> --serial COMx # later updates, Wi-Fi
pio device monitor -p COMx                           # 115200 baud
```

For a classic ESP32 use `-e esp32dev`, also with
`ota_upload.py --env esp32dev`. If USB upload reports
`Wrong boot mode detected`, hold **BOOT** while it connects. Before a first install read
[docs/HARDWARE_BRINGUP.md](docs/HARDWARE_BRINGUP.md); uploading replaces
whatever the board is running.

## Wiring

| ESP32-S3 or ESP32 | Radar |
|---|---|
| 5Vin / 5V / VIN | 5V / VCC |
| GND | GND |
| GPIO16 (RX) | TX |
| GPIO17 (TX) | RX |
| GPIO4 | OUT (LD2410C only, optional) |

See [docs/WIRING.md](docs/WIRING.md). Pins are set in
[include/BoardConfig.h](include/BoardConfig.h).

## Serial commands

`HELP`, `STATUS`, `RADAR`, `CONFIG`, `SENSOR [LD2450|LD2410C]`, `ZONES`,
`TRACK SINGLE|MULTI|STATUS`, `ENGINEERING ON|OFF`, `GATES`, `RAW`, `WIFI`,
`KEY`, `MQTT`, `RESTART`.

## Documentation

- [Architecture](docs/ARCHITECTURE.md)
- [Web API](docs/API.md)
- [Wiring](docs/WIRING.md)
- [Hardware bring-up](docs/HARDWARE_BRINGUP.md)
- [Testing](docs/TESTING.md)
- [Communication reliability](docs/RELIABILITY.md)
- [MG5050 firmware upgrade guide](docs/mg5050-upgrade-guide.md)
- [InField upgrade adapter and incident log](docs/infield-upgrade-adapter.md)
- [Gateway firmware used for the upgrade](gateway-upgrade/README.md)
- [Paradox integration research](docs/paradox-integration.md)
- [Independent Paradox engineering review and gateway architecture](docs/paradox-independent-review.md)
- [Leonardo Ethernet gateway: USB build and diagnostics](gateway/README.md)
- [Dependencies](docs/DEPENDENCIES.md)
- [Reuse of the Barista Controller](docs/BARISTA_REUSE.md)
