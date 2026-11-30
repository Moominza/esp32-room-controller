# Instructions for coding agents

## Commands

- `pio test -e native` - must pass before every commit.
- `pio run -e esp32dev` - must build without new warnings.
- `python scripts/ota_upload.py HOST --serial COMx` - update over Wi-Fi.
- `python scripts/hw_check_web.py HOST COMx` - run after web changes.
- `python scripts/test_dashboard_link.py` - run after `web/` changes (simulated).
- `python scripts/reliability_test.py HOST --out DIR` and
  `summarise_reliability.py DIR` - communication measurements.
- PlatformIO on Windows may only be at
  `%USERPROFILE%\.platformio\penv\Scripts\platformio.exe`.

## Layout

- `lib/ld2410_protocol`, `lib/ld2450_protocol`, `lib/room_core`: portable C++,
  no Arduino headers.
  Anything testable without hardware belongs here.
- `src/<module>`: Arduino-facing modules.
- `include/BoardConfig.h`: the only place for pin and UART defaults.
- `web/`: dashboard files embedded in flash. No inline scripts or styles (the
  content security policy blocks them) and no external resources.
- `toRoom` exists in `RoomLayout.cpp` and `web/app.js`; change both.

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
- Do not claim pet immunity, species classification or height. X/Y tracking
  exists only on the LD2450.
- Offer only what a sensor model supports (`capabilitiesOf`).
- Never register an upload callback with `WebServer::on` (see the handler in
  `WebInterface.h`).
- Every route that changes state must use `requireChange()`.
- Never show old readings as current; a failed request is not an empty room.
- Headless browsers must be closed with `Browser.close`; ending only the first
  process leaks the others and overloads the PC.
- Compare network results only between runs on an otherwise idle PC.
- Complete and validate Phase 1 before Bluetooth work. MQTT and Home Assistant
  are currently out of scope. Paradox is research only
  (`docs/paradox-integration.md`): connect nothing to the panel, change no panel
  setting and leave the existing gateway and PAI connection alone unless the
  owner approves it.
- The Barista Controller repository is a read-only reference. Copy from it; do
  not modify it. See `docs/BARISTA_REUSE.md`.
- Check library APIs against their source before using them; pin versions.
- Update `ROADMAP.md` and `CHANGELOG.md` with each milestone and commit each
  completed milestone.
