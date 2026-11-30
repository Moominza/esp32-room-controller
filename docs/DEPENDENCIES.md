# Dependencies

## In use

| Component | Version | Pinned in |
|---|---|---|
| PlatformIO platform `espressif32` | 6.9.0 | `platformio.ini` |
| Arduino ESP32 core (`framework-arduinoespressif32`) | 2.0.17 (package 3.20017.0) | via platform |
| Xtensa toolchain | 8.4.0+2021r2-patch5 | via platform |
| esptool.py | 4.5.1 | via platform |
| PlatformIO platform `native` | 1.2.1 | `platformio.ini` |
| Unity (tests) | 2.6.1 | `platformio.ini` |
| ArduinoJson | 7.4.3 | `platformio.ini`, `lib/room_core/library.json` |
| Core libraries: WiFi, WebServer, DNSServer, ESPmDNS, Preferences, Update | with core 2.0.17 | via platform |
| PlatformIO Core | 6.1.19 | CI workflow |
| Host compiler for local tests | WinLibs GCC 16.2.0 | not pinned |

ArduinoJson is the only third-party firmware library.

## LD2450 protocol reference

A small own driver (`lib/ld2450_protocol`), checked against:

- Hi-Link "HLK-LD2450 Serial Communication Protocol" V1.03 (2023-10-17), from the
  manufacturer's document folder. Command words, values and reply layouts match;
  several of its example replies are used as test data.
- ESPHome `ld2450` component (dev branch, commit `1992be177a`), which also
  pauses 50 ms between commands.
- ESPHome `rd03d` component, a compatible module for which it sends only the two
  tracking-mode commands.

## LD2410C library evaluation

**MyLD2410 1.2.8** (MIT, `iavorvel/MyLD2410`): source reviewed. It covers the
command set well, but for this project:

- commands busy-wait for up to 2 s, and frame reads for up to 100 ms per stage;
- several getters send commands implicitly;
- there is no invalid-frame counter;
- deadlines compare `millis()` with a sum, which misbehaves at rollover;
- it depends on Arduino `Stream`, so it cannot be tested on the PC as is;
- command replies are not matched to the command that was sent.

Decision: a small protocol layer in `lib/ld2410_protocol`, using MyLD2410 as a
cross-reference for byte layouts. Consult it again when implementing the write
commands in Milestone 4.

**ncmreynolds/ld2410 0.2.2** (LGPL-2.1): downloaded, not reviewed in detail.

## Candidates for later work (not yet tested)

| Library | Latest seen in registry | Use |
|---|---|---|
| knolleary/PubSubClient | 2.8 | MQTT (Barista uses it) |
| A BLE stack (core Bluedroid or NimBLE) | not evaluated | Phase 3 |
