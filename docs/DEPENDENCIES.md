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
| PlatformIO Core | 6.1.19 | CI workflow |
| Host compiler for local tests | WinLibs GCC 16.2.0 | not pinned |

The firmware uses no third-party libraries yet.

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

## Candidates for later milestones (not yet tested)

| Library | Latest seen in registry | Use |
|---|---|---|
| knolleary/PubSubClient | 2.8 | MQTT (Barista uses it) |
| bblanchon/ArduinoJson | 7.4.3 | JSON and discovery payloads |
| Core libraries: WiFi, Preferences, WebServer, DNSServer, ESPmDNS, Update, ArduinoOTA | with core 2.0.17 | Networking, storage, web, OTA |

Each is pinned when first used and tested.
