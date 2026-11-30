# Changelog

Versions follow [Semantic Versioning](https://semver.org/).

## [0.1.0-alpha] - unreleased

Not tagged yet: hardware validation (Milestone 1) is still open.

### Added

- PlatformIO project for `esp32dev` with pinned platform versions.
- Portable LD2410C protocol library: resynchronising frame parser, data and ACK
  decoding, communication timeout that is safe across `millis()` rollover, and a
  non-blocking command transaction.
- Radar driver on UART2 at 256000 baud; optional OUT pin input.
- Serial console at 115200 baud with live readings and commands.
- Central pin configuration with boot-time pin checks.
- Native tests using simulated radar frames.
- GitHub Actions build and test workflow.
- Documentation, including the Barista Controller reuse analysis.
- `RAW` serial command: hex dump of bytes received from the radar.

### Fixed

- Serial line buffer lost the completed line on the second character of CR/LF
  (found by a native test before release).
