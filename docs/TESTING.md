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

None performed yet. Use the acceptance table in
[HARDWARE_BRINGUP.md](HARDWARE_BRINGUP.md) and record results with the radar
firmware version.
