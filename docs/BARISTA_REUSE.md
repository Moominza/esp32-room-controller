# Reuse of the Barista Controller

Reference: private repository `Moominza/BaristaController`, branch
`v1.6.1-rebuild`, commit `15bf00d` (v2.2.16). This is the newest code; `main` is
33 commits behind. Inspected read-only on 2026-11-30. **No code has been copied
yet**; the porting happens in Milestones 2, 5 and 6.

## What Barista does

| Area | Implementation |
|---|---|
| Server | Synchronous core `WebServer`, port 80, in a FreeRTOS task on core 0 (16 KB stack) |
| Page delivery | Root page streamed in chunks of about 1 KB (`RootPageStreamWriter`); settings and firmware tabs loaded on demand |
| Navigation | Tab buttons: Live, Commissioning, Diagnostics, Debug, Settings, System; URL hash |
| UI standard | `ICEBERG_EMBEDDED_UI_STANDARD.md`: operator first, one owner per data item, collapsible detail |
| Theme | Background `#101418`, panel `#171d24`, border `#2b3440`, text `#e7eef5`, copper `#c9864a` / `#d9a36d` / `#7a4b2f`, Arial, Celtic Munne logo as data URI |
| Responsive | Breakpoints at 1200, 900, 760, 700, 600 and 560 px |
| Live data | Polls `/status.json` every 1 s (cached JSON, overlap guard); graphs and events slower |
| Graphs | Own canvas renderer, plus uPlot loaded from the unpkg CDN |
| Wi-Fi | NVS namespace `wifi`, scan, optional BSSID lock, read-back verification, setup AP at 192.168.4.1 with captive DNS, mDNS, forget |
| Settings | `Preferences`; JSON export/import |
| MQTT | PubSubClient; blank password field keeps the stored one |
| Firmware update | `/update` upload page using `Update` |
| Diagnostics | 150-entry event log ring, health endpoints, timing and reset reason, offline snapshot export |

## Plan

| Barista component | Action | Notes |
|---|---|---|
| CSS tokens, cards, tables, buttons, status tones, breakpoints | Reuse | Remove machine-button styles |
| Logo (`BrandAssets`) and header layout | Reuse | New product title |
| Tab navigation JavaScript | Reuse | Tabs: Overview, Live radar, Calibration, Network, Diagnostics (System) |
| Chunked page streaming | Reuse | |
| `WebUICommon`, `JsonHelpers`, `TimeFormat` | Reuse | Escape input values in the HTML helpers |
| Canvas graph renderer and tooltips | Modify | Add G0-G8 bars, threshold markers, history |
| uPlot from CDN | Replace | The room controller must work without internet; use canvas only |
| Status polling | Modify | Radar status JSON |
| Event log | Modify | Replace machine context fields with radar context |
| Wi-Fi manager (`WifiOta`) | Modify | Connect without the blocking waits (20 s Wi-Fi, 15 s NTP); configurable time zone and static IP; per-device AP name and password; trim debug keys written to NVS |
| OTA upload page | Modify | Password from configuration instead of a constant in source |
| Settings storage and export/import | Modify | New keys; never export passwords |
| MQTT code | Modify | Move into its own module with Last Will and discovery |
| Offline snapshot export | Reuse later | Optional |
| Brew, heater, PID, grinder, flow, cleaning logic and pages | Replace | Radar monitoring, calibration, alarm settings |

## Gaps: new work, not reuse

- **Web authentication.** No HTTP authentication was found on any Barista route;
  only the firmware upload checks a password. The room controller needs
  authentication on configuration, command and update routes.
- **Offline operation.** Barista's main graphs rely on a CDN.

## Compatibility

Barista targets `esp32dev` with the Arduino framework, like this project.
Its `platformio.ini` does not pin the platform version; the port must be
compiled and tested against `espressif32@6.9.0`.

## Pin map warning

Barista uses GPIO4, GPIO16 and GPIO17 for front-panel LEDs. The radar wiring in
this project uses the same pins, so the two must not share a board as wired.
