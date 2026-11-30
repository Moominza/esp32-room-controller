# Reuse of the Barista Controller

Reference: private repository `Moominza/BaristaController`, branch
`v1.6.1-rebuild`, commit `15bf00d` (v2.2.16). This is the newest code; `main` is
33 commits behind. It was read only; the original is unchanged.

## Reused

| Barista component | Here |
|---|---|
| Logo (`BrandAssets`) | `web/logo.png`, decoded from the data URI |
| Colour tokens, cards, tables, status tones, buttons, breakpoints | `web/app.css` |
| Header, status bar, underlined tab navigation with URL hash | `web/index.html`, `showTab` |
| Wi-Fi NVS namespace and keys (`wifi`: `ssid`, `pass`, `bssid`, `channel`, `useBssid`) | `src/config/SettingsStore.cpp`; stored credentials carry over on the same board |
| Web and network task on core 0 | `src/net/NetworkTask.cpp` |

## Modified

| Barista component | Change |
|---|---|
| `WifiOta` Wi-Fi manager | Non-blocking state machine instead of 20 s and 15 s waits; per-device access point name and password; no debug keys written to NVS; asynchronous scan |
| Status polling with overlap guard | 250 ms on live pages; all values shown unavailable when the connection is lost |
| Canvas graphs and tooltips | Room plan, history and gate charts |
| Read-back check when saving Wi-Fi | Shorter |
| `WebServer` | Subclass that drops silent connections, which otherwise delay other requests by 5 s |
| Firmware upload (`/update`) | Per-device key with digest login instead of a constant; refuses writes unless authorised; dedicated request handler |
| Event log | Portable ring of 40 text entries without machine context |

## Replaced

| Barista component | Replacement | Reason |
|---|---|---|
| uPlot from a CDN | Own canvas drawing | Must work without internet |
| HTML built in C++ `String`s and streamed in chunks; `WebUICommon` | Static files embedded in flash, filled from JSON | No large strings to build; files can be edited and tested directly |
| `JsonHelpers` | ArduinoJson 7.4.3 | Escaping and PC tests |
| All brew, heater, PID, grinder, flow and cleaning logic and pages | Sensor monitoring and room zones | |

## New here (not found in Barista)

- Login on configuration pages. Barista had no web authentication; only its
  update form checked a fixed password.
- Request header check against cross-site requests, content security policy.

## Not carried over yet

Settings export/import, offline snapshot export, runtime timing diagnostics.

## Pin map warning

Barista uses GPIO4, GPIO16 and GPIO17 for front-panel LEDs, the pins used for
the radar here. The two must not share a board as wired.
