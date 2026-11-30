# ESP32 Room Controller

Firmware that turns an ESP32 into a local presence-sensor gateway with its own
web dashboard. Home Assistant (MQTT) integration is planned and not yet built.

**Status: v0.2.0-alpha.** Phase 1 (LD2450 on the local UART with a live room
view and detection zones) runs on hardware. A physical accuracy walk test is
still to be done. See [ROADMAP.md](ROADMAP.md).

This is an experimental device. It is not a certified security detector and it
does not classify humans versus pets.

## What works

| Feature | State |
|---|---|
| LD2450 tracking: X, Y, speed, distance, target count | Verified on hardware with one target; 2-3 targets tested with simulated data |
| Top-down room view, room size, sensor mounting, four rectangular zones | Zones verified on hardware; mounting math tested on the PC |
| Sensor type selection (LD2450 / LD2410C) | Switching verified on hardware |
| Unreachable sensor reported as "unavailable", never "clear" | Verified on hardware |
| Wi-Fi station, reconnect | Connection verified on hardware |
| Setup access point and captive portal | Logic tested on the PC only |
| Web login for changes, firmware update over Wi-Fi | Verified on hardware |
| LD2410C readings and gate view | Simulated data only |
| LD2450 firmware version and tracking mode | **Not working**: the attached module does not answer these reads |
| LD2410C setting changes, Bluetooth sensors, MQTT, alarm output | Not implemented |

## Using the dashboard

Open `http://<controller-address>/` or `http://room-xxxx.local/`. The address is
printed on the serial console (command `WIFI`).

| Page | Contents |
|---|---|
| Overview | Every sensor: room, presence, communication health, zones |
| Live Tracking | Room plan with up to three targets, zones, 60 s history |
| Presence Sensors | Sensor details (LD2410C: distance gates); name, room, model |
| Calibration | Room size, sensor position and direction, mirroring, zones |
| Network | Wi-Fi, device name, restart |
| System Diagnostics | Memory, UART counters, firmware update, event log |

Viewing needs no login. To change anything, sign in as `admin` with the
**setup key**, which the serial command `KEY` shows. Pages use plain HTTP, so
use the controller only on a network you trust.

### First start without Wi-Fi

The controller opens the network `RoomCtl-XXXX` (password: the setup key, also
printed on the serial console at that moment). Join it, open
`http://192.168.4.1/`, and enter your Wi-Fi on the Network page. It also does
this when the stored network has been unreachable for 20 seconds.

## Build, test, install

Requirements: [PlatformIO](https://platformio.org/). Native tests also need a
host C++ compiler (on Windows, for example
`winget install BrechtSanders.WinLibs.POSIX.UCRT`).

```powershell
pio test -e native                                   # PC tests
pio run -e esp32dev                                  # compile
pio run -e esp32dev -t upload --upload-port COMx     # first install, USB
python scripts/ota_upload.py <address> --serial COMx # later updates, Wi-Fi
pio device monitor -p COMx                           # 115200 baud
```

If USB upload reports `Wrong boot mode detected`, hold **BOOT** while it
connects. Before a first install read
[docs/HARDWARE_BRINGUP.md](docs/HARDWARE_BRINGUP.md); uploading replaces
whatever the board is running.

## Wiring

| ESP32 | Radar |
|---|---|
| 5V / VIN | 5V / VCC |
| GND | GND |
| GPIO16 (RX) | TX |
| GPIO17 (TX) | RX |
| GPIO4 | OUT (LD2410C only, optional) |

See [docs/WIRING.md](docs/WIRING.md). Pins are set in
[include/BoardConfig.h](include/BoardConfig.h).

## Serial commands

`HELP`, `STATUS`, `RADAR`, `CONFIG`, `SENSOR [LD2450|LD2410C]`, `ZONES`,
`ENGINEERING ON|OFF`, `GATES`, `RAW`, `WIFI`, `KEY`, `MQTT`, `RESTART`.

## Documentation

- [Architecture](docs/ARCHITECTURE.md)
- [Web API](docs/API.md)
- [Wiring](docs/WIRING.md)
- [Hardware bring-up](docs/HARDWARE_BRINGUP.md)
- [Testing](docs/TESTING.md)
- [Dependencies](docs/DEPENDENCIES.md)
- [Reuse of the Barista Controller](docs/BARISTA_REUSE.md)
