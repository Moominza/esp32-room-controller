# Architecture

```
main.cpp
  AppController            schedules modules, never blocks
    RadarDriver            UART2, OUT pin
      ld2410::Link         framing, decoding, counters, timeout
      ld2410::Session      non-blocking command transaction
    SerialConsole          commands and reports
      room::LineBuffer / parseCommand / checkPin
```

## Modules

| Module | Location | State |
|---|---|---|
| Application controller | `src/app` | Implemented |
| Radar driver | `src/radar`, `lib/ld2410_protocol` | Implemented (read-only settings) |
| Diagnostics | `src/console` | Serial console only |
| Configuration manager | `src/config` | Milestone 2 |
| Wi-Fi manager | `src/net` | Milestone 2 |
| MQTT manager | `src/mqtt` | Milestone 2 |
| Home Assistant discovery | `src/ha` | Milestone 3 |
| Local web interface | `src/web` | Milestone 5 |
| OTA update manager | `src/ota` | Milestone 6 |
| Alarm output manager | `src/alarm` | Milestone 6 |

## Rules

- Dependencies point inwards: user interfaces and networking read from the radar
  driver; the radar driver knows nothing about them.
- `loop()` work is bounded. `RadarDriver::update` reads at most 512 bytes per
  call. Blocking network work (Milestones 2 and 5) must run in its own task,
  following the Barista core split: web and network on core 0, sensing on core 1.
  Shared data will then be passed as snapshots, and radar commands queued to the
  sensing core.
- Time comparisons use unsigned subtraction. Offline state is latched.

## Radar protocol

Data frames: header `F4 F3 F2 F1`, 2-byte length, payload, tail `F8 F7 F6 F5`.
Command and ACK frames: `FD FC FB FA` ... `04 03 02 01`.

Commands used: `0x00FF` enable configuration, `0x00A0` firmware, `0x0061`
parameters, `0x00AB` resolution, `0x0062`/`0x0063` engineering mode on/off,
`0x00FE` end configuration. The sensor stops sending data while in
configuration mode. Engineering mode is not retained after a radar power cycle.

The layout was cross-checked against the MyLD2410 1.2.8 source. It still needs
confirmation against the physical sensor and its firmware version.

## Extension points

- Another sensor (for example LD2450, PIR, BH1750, SHT40): add a driver beside
  `src/radar` with `begin(now)` and `update(now)`, and a portable protocol or
  logic library under `lib/` if it has testable behaviour. Own it in
  `AppController`.
- New serial command: extend `room::Command`, `parseCommand` and
  `SerialConsole::execute`.
- Digital inputs and outputs: add pins to `BoardConfig.h` and to the list in
  `SerialConsole::printPins` so they are validated.
- Web and MQTT (later) should consume a sensor-neutral list of readings so new
  sensors appear without changes to the transport.
