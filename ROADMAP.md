# Roadmap

Legend: [x] done, [ ] open. "Done" for firmware behaviour means verified at the
level stated.

## Milestone 1 - Project and hardware bring-up (in progress)

- [x] PlatformIO project and toolchain
- [x] Minimal radar firmware compiles
- [x] Serial adapter found (CH340)
- [ ] **Blocked:** confirm which board may be flashed (the connected one runs
      Barista Controller firmware)
- [ ] Read chip type and flash size
- [ ] Upload firmware
- [ ] Verify serial console on hardware
- [ ] Confirm valid LD2410C frames and live measurements
- [ ] Confirm command reads (firmware, parameters, resolution)
- [ ] Tag `v0.1.0-alpha`

## Milestone 2 - Networking

- [ ] Wi-Fi manager (adapted from Barista, made non-blocking)
- [ ] Configuration manager (NVS) with validation tests
- [ ] First-boot access point and commissioning page
- [ ] HTTP authentication (new; Barista has none)
- [ ] MQTT manager with reconnect, Last Will and availability

## Milestone 3 - Home Assistant

- [ ] MQTT Discovery with MAC-based unique IDs
- [ ] Basic radar entities; unavailable when radar is offline
- [ ] Payload and discovery tests

## Milestone 4 - Calibration

- [ ] Per-gate data over MQTT
- [ ] Write sensitivities, max gates and timeout, with read-back verification
- [ ] Bluetooth, resolution and factory reset (explicit confirmation)
- [ ] Verify persistence across radar power cycles

## Milestone 5 - Local dashboard

- [ ] Port the Barista UI shell, styling and polling
- [ ] Overview, Live radar, Calibration, Network, Diagnostics pages
- [ ] Event log
- [ ] Labelled recording sessions and CSV export for pet calibration

## Milestone 6 - Reliability and security

- [ ] Watchdogs
- [ ] Sensor, Wi-Fi and MQTT outage tests
- [ ] OTA updates
- [ ] Security review of configuration access
- [ ] Alarm output manager (disabled by default) and its tests
- [ ] Electrical interface and failure behaviour validated before any
      connection to the Paradox MG5050

## Later (extension points only)

LD2450, PIR input, BH1750, SHT40, contacts, digital inputs, relays, buzzer,
status LEDs, Ethernet, Bluetooth proxy.
