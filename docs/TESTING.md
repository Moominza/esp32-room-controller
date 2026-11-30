# Testing

## Simulated tests (PC, no hardware)

`pio test -e native`

All radar data in these tests is hand-built from the protocol layout
(`test/support/SimulatedFrames.h`). Passing them does **not** show that a real
sensor communicates correctly.

| Suite | Covers |
|---|---|
| `test_radar_frames` | Basic and engineering parsing, noise, truncated and corrupt frames, timeout, `millis()` rollover |
| `test_radar_commands` | Command bytes, ACK decoding, transaction success, timeouts, failures |
| `test_core` | Pin checks, serial command parsing |

Still to be written with their features: configuration validation, alarm logic,
MQTT payloads, Home Assistant discovery.

## Physical hardware tests

Upload, boot, serial console and radar UART command acknowledgement were
verified on 2026-11-30. LD2410C measurements have **not** been verified: the
attached sensor sends LD2450 frames. Results and the acceptance table are in
[HARDWARE_BRINGUP.md](HARDWARE_BRINGUP.md).
