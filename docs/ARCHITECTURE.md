# Architecture

The controller is a regional sensor gateway: sensors feed a common model, and
interfaces read only that model.

```
core 1 (Arduino loop)                    core 0 ("room-net" task)
  AppController                            WifiManager  (WifiPolicy)
    RadarManager  UART2                    WebInterface (WebServer, web/)
      Ld2450Sensor | Ld2410Sensor                |
    SerialConsole                                |
            |                                    |
            +------------ SharedState -----------+
                 SensorState[4], RoomLayout,
                 NetworkStatus, event log (copies under a mutex)
```

## Layers

| Location | Contents | Arduino-free |
|---|---|---|
| `lib/ld2410_protocol` | LD2410 frames; Hi-Link command transaction and byte trace (also used for LD2450) | yes |
| `lib/ld2450_protocol` | LD2450 tracking frames and link state | yes |
| `lib/room_core` | Sensor model, room transform and zones, validation, Wi-Fi policy, event log, recording buffer, diagnostics, API JSON, console parsing | yes |
| `src/radar` | UART and local sensor drivers | no |
| `src/config` | NVS settings | no |
| `src/system` | State shared between tasks | no |
| `src/net`, `src/web` | Wi-Fi, access point, web server | no |
| `src/console`, `src/app` | Serial console, orchestration | no |
| `web/` | Dashboard HTML, CSS, JavaScript and logo, embedded in flash | - |

## Sensor abstraction

`SensorState` holds what every sensor has: identifier, name, room, model,
transport, communication status, last update, statistics and firmware. Model
data (`ld2450`, or `ld2410` with its settings) sits beside it.
`capabilitiesOf(model)` decides which readings, pages and options are offered.

`presence()` returns `Unavailable` whenever the sensor is not online.

## Dashboard link handling

The page polls with one request at a time (4 s timeout) and judges the link from
the age of the last good reply:

| State | Condition | Readings |
|---|---|---|
| Online | Fresh reply, under 1.5 s | shown |
| Slow | A slow or failed request, or data older than 3 s | shown only while under 3 s old |
| Lost | 3 failures in a row, or nothing fresh for 10 s | unavailable |

"Radar unavailable" is separate: the controller answers but the sensor is
silent. Sensor cards stay listed during an outage, with every reading removed.
Polling continues in every state, so recovery needs no reload.

## Tracking-mode confirmation

A mode counts as confirmed only when the sensor reports it back. An
acknowledged select command is remembered and re-sent once after a restart. A
sensor that does not answer the query stays "not confirmed".

## Threading rules

- Radar and console code runs only on core 1; Wi-Fi and web code only on core 0.
- They exchange copies through `SharedState`. Settings that change the radar
  driver are stored and applied by a restart.
- Nothing in the sensing loop waits for the network.
- `RadarManager::update` reads at most 512 bytes per call.

## Room coordinates

Millimetres, origin at the top-left corner of the plan, x right, y down.
Heading is the direction the sensor faces, clockwise, 0 = down. A sensor point
(x lateral, y forward) maps to
`sensor + (x', 0) rotated by heading + (0, y) rotated by heading`, where `x'` is
`-x` when mirrored. `RoomLayout.cpp` and `toRoom` in `web/app.js` implement the
same formula; change them together.

## Radar protocols

| | LD2450 | LD2410C |
|---|---|---|
| UART | 256000 8N1 | 256000 8N1 |
| Data frame | `AA FF 03 00`, 3 x 8 bytes, `55 CC` | `F4 F3 F2 F1`, length, payload, `F8 F7 F6 F5` |
| Commands | `FD FC FB FA` ... `04 03 02 01` | same |
| Reads used | enable `FF`, firmware `A0`, tracking mode `91`, end `FE` | enable, `A0`, parameters `61`, resolution `AB`, engineering `62`/`63`, end |

Sensors send no data while being configured, so a command read is kept shorter
than the 1.5 s offline timeout.

The LD2450 layout was cross-checked against ESPHome's `ld2450` component.

## Extension points

- **Bluetooth sensors (Phase 3):** a driver that owns a `SensorState` with
  `Transport::Ble` and publishes it with the local one. The array holds four.
  `ld2410::Link` takes single bytes, so it can be fed from notifications if the
  Bluetooth payloads prove to use the same frames (to be verified).
- **Second UART sensor:** another `RadarManager` on UART1.
- **MQTT and Home Assistant:** a consumer of `SharedState` on core 0, like the
  web interface.
- **Alarm output:** a consumer of `SensorState` on core 1, so that it works
  without the network. `ROOM_ALARM_OUTPUT_PIN` is `-1`; nothing drives it.
