# ESP32 Room Controller

Firmware for an ESP32-WROOM-32 room controller using an HLK-LD2410C mmWave
radar, intended to integrate locally with Home Assistant.

**Status: v0.1.0-alpha, Milestone 1 in progress.** The firmware runs on an
ESP32-D0WD-V3 with a working serial console. The radar attached during bring-up
sends **LD2450** frames, so **LD2410C communication has not been verified on
hardware**; that logic is tested with simulated data only. See
[docs/HARDWARE_BRINGUP.md](docs/HARDWARE_BRINGUP.md).

This is an experimental device. It is not a certified security detector, it does
not classify humans versus pets, and the LD2410C cannot report target height or
X/Y position.

## What works in this version

| Feature | State |
|---|---|
| LD2410C data frames, basic and engineering mode | Simulated tests only |
| Radar offline detection (1.5 s), UART frame counters | Simulated tests only |
| Read radar firmware, resolution, gates, sensitivities, timeout | Simulated tests only |
| Engineering mode on/off | Compiled, command logic simulated |
| Serial console | Verified on hardware |
| Writing radar settings | Not implemented (Milestone 4) |
| Wi-Fi, MQTT, Home Assistant, web UI, OTA, alarm output | Not implemented |

See [ROADMAP.md](ROADMAP.md).

## Build, test, upload

Requirements: [PlatformIO](https://platformio.org/) (VS Code extension or CLI).
Native tests also need a host C++ compiler (on Windows, for example
`winget install BrechtSanders.WinLibs.POSIX.UCRT`).

```powershell
pio test -e native          # tests on the PC, simulated radar data
pio run -e esp32dev         # compile
pio run -e esp32dev -t upload --upload-port COMx
pio device monitor -p COMx  # 115200 baud
```

Before the first upload read
[docs/HARDWARE_BRINGUP.md](docs/HARDWARE_BRINGUP.md). Confirm which board is on
the port; uploading replaces whatever it is running.

## Wiring

| ESP32 | LD2410C |
|---|---|
| 5V / VIN | VCC |
| GND | GND |
| GPIO16 (RX) | TX |
| GPIO17 (TX) | RX |
| GPIO4 | OUT (optional) |

Details and cautions: [docs/WIRING.md](docs/WIRING.md). Pins are set in
[include/BoardConfig.h](include/BoardConfig.h); local overrides go in
`platformio_override.ini` (see
[platformio_override.example.ini](platformio_override.example.ini)).

## Serial commands

`HELP`, `STATUS`, `RADAR`, `CONFIG`, `ENGINEERING ON`, `ENGINEERING OFF`,
`GATES`, `RAW`, `WIFI`, `MQTT`, `RESTART`. `WIFI` and `MQTT` only report that
they arrive in Milestone 2.

## Documentation

- [Architecture](docs/ARCHITECTURE.md)
- [Wiring](docs/WIRING.md)
- [Hardware bring-up](docs/HARDWARE_BRINGUP.md)
- [Testing](docs/TESTING.md)
- [Dependencies](docs/DEPENDENCIES.md)
- [Reuse of the Barista Controller web UI](docs/BARISTA_REUSE.md)
