# Instructions for coding agents

## Commands

- `pio test -e native` - must pass before every commit.
- `pio run -e esp32dev` - must build without new warnings.
- PlatformIO on Windows may only be at
  `%USERPROFILE%\.platformio\penv\Scripts\platformio.exe`.

## Layout

- `lib/ld2410_protocol` and `lib/room_core`: portable C++, no Arduino headers.
  Anything testable without hardware belongs here.
- `src/<module>`: Arduino-facing modules.
- `include/BoardConfig.h`: the only place for pin and UART defaults.

## Rules

- Never upload to a board that has not been identified. If it runs other
  firmware, get the owner's explicit confirmation first.
- Do not claim hardware behaviour that was only simulated. Say which it was.
- Never commit credentials, flash backups or `platformio_override.ini`.
- Never print or serve stored passwords.
- Radar processing must not depend on Wi-Fi, MQTT or the web server. No long
  delays or unbounded connection waits.
- Report radar data as unavailable when the link is down, never as "clear".
- Do not write radar settings unless the user asked; verify writes by reading
  back.
- Do not drive any alarm output by default.
- Do not claim pet immunity, species classification, X/Y tracking or height.
- The Barista Controller repository is a read-only reference. Copy from it; do
  not modify it. See `docs/BARISTA_REUSE.md`.
- Check library APIs against their source before using them; pin versions.
- Update `ROADMAP.md` and `CHANGELOG.md` with each milestone and commit each
  completed milestone.
