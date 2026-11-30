# Web API

Port 80, JSON replies. "Admin" means HTTP digest authentication as `admin` with
the setup key. "Change" means admin plus the request header
`X-Room-Request: 1`.

| Method and path | Access | Purpose |
|---|---|---|
| `GET /api/status` | open | Device, network and every sensor |
| `GET /api/layout` | open | Room, mounting and zones |
| `GET /api/events` | open | Recent events |
| `GET /api/diagnostics` | open | Server, Wi-Fi, memory, task and UART measurements |
| `POST /api/diagnostics/power-save` | change | `mode=on` or `off`; comparison tests only, not stored |
| `GET /api/radar` | open | Recording state and the bytes of the last command session |
| `GET /api/radar/capture?offset=N` | open | One page of the recording; headers `X-Next-Offset`, `X-Total` |
| `POST /api/radar/capture` | change | `action=start` or `stop` |
| `POST /api/radar/tracking` | change | `mode=single` or `multi` (LD2450) |
| `POST /api/radar/query` | change | Read mode, firmware and filtering (LD2450) |
| `POST /api/radar/counts/reset` | change | Reset the targets-per-frame counts |
| `GET /api/config` | admin | Names, model, Wi-Fi settings (never the password) |
| `POST /api/layout` | change | JSON body in the same shape as the GET reply |
| `POST /api/settings` | change | Form: `deviceName`, `sensorName`, `roomName`, `model` |
| `POST /api/wifi/scan` | change | Start a scan |
| `GET /api/wifi/scan` | admin | Scan results |
| `POST /api/wifi/save` | change | Form: `ssid`, `password`, `open`, `useBssid`, `bssid`, `channel` |
| `POST /api/wifi/forget` | change | Remove stored Wi-Fi and restart |
| `POST /api/restart` | change | Restart |
| `POST /api/update` | change | Multipart firmware image |

## Status rules

- `presence` is `occupied`, `clear` or `unavailable`. An unreachable sensor is
  always `unavailable`.
- Measurements of an unreachable sensor are `null`, not zero or empty.
- A sensor only carries the objects its model supports: `tracking` (LD2450) or
  `gates` (LD2410C).
- `tracking.mode` is the mode read back from the sensor, or `null`. A mode that
  was only requested or acknowledged appears under `tracking.config`.
- `tracking.slots` holds the three target slots exactly as received.
- Distances in `tracking` are millimetres and speeds cm/s; LD2410C distances are
  centimetres.

Status endpoints are readable by anyone on the network, including sensor
readings and the network name.

## Security limits

- No TLS. Digest authentication keeps the key off the wire, but traffic can be
  read and altered by someone on the network.
- The core web server handles one request at a time and does not limit request
  body size. `DashboardServer` drops a silent connection when another is
  waiting, and abandons a reply that makes no progress for 5 s (or one write
  that lasts 30 s), closing the connection. A hostile client on the network can still make
  the dashboard slow or unavailable. Sensing runs on the other core.
- Uploaded firmware is not signed.
