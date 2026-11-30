# Communication reliability

Symptom: the dashboard reported "Connection to the controller lost". All results
here are physical measurements on 2026-11-30 unless marked otherwise.

## Method

`scripts/reliability_test.py` runs four phases from a PC on the same network:
ping only; ping plus one status request per second; one headless browser; three
headless browsers. `summarise_reliability.py` produces the tables. Run on an
otherwise idle PC.

## Result in short

| | Classic ESP32 (first board) | ESP32-S3 (current board) |
|---|---|---|
| Pings lost | 6-18 % in every run | 2 of 2,877 |
| Status requests failed | 1-57 % | 0 of 2,394 |
| Typical reply (median) | 0.2-5.5 s | 22-30 ms |
| Test browsers | Often never loaded | Loaded within 3 s |
| Controller restarts during runs | 0 | 0 |
| Radar | Kept running | Kept running, 19.3 frames/s |

## Classic ESP32

Wi-Fi power saving off, associated with one locked access point, signal about
-58 to -71 dBm.

| Run | Pings lost | Status requests failed | Note |
|---|---|---|---|
| Baseline | 6.0-14.3 % | 3.9-10.8 % | Browsers received no status; files truncated |
| After server changes | 5.8-17.9 % | 1.0-1.7 % | Browsers still failed to load (8 s reply limit) |
| After compressing the pages | 6.3-16.3 % | 25-57 % | Poor link period; browsers worked after about 440-460 s or never |

- Power saving on against off: 11.3 % / 11.3 % against 9.9 % / 10.0 % (pings
  lost / requests failed). No meaningful difference.
- In the last run, 96-100 % of failed requests coincided with a lost or slow
  ping. Radar processing was unaffected: no invalid frames, no UART overflows,
  no Wi-Fi disconnects.

Conclusion: the radio link of this board or its placement was the main fault.
The firmware changes did not make it reliable. The exact cause was not isolated.

## ESP32-S3

### Access point selection

Several access points share the network name. The board first joined a weak one
(-81 dBm while another offered -52 dBm).

| Firmware | Restarts | Result |
|---|---|---|
| All-channel scan, strongest first | 6 | 4 ended on the strong access point; 2 on weaker ones (-69, -86 dBm) |
| Plus moving away from a weak signal | 8 | All 8 ended at -54 to -57 dBm; 2 started weak and moved about 23 s after start |

The firmware looks for a better access point after 15 s at -68 dBm or weaker,
moves only for a gain of 12 dB or more, and doubles the interval between looks
from 1 minute up to 30 minutes. It never does so when locked to one access
point.

### Test runs

Radar connected, board powered independently of the PC. A photo shows it in its
enclosure at 19:38, early in run 1, and it stayed there for run 2. No serial log
was recorded.

| Run, phase (8 min each) | Pings lost | Status requests failed | Slower than 1 s | Median / p95 / max |
|---|---|---|---|---|
| 1, ping only | 0/480 | - | - | - |
| 1, one request per second | 1/478 | 0/479 | 3 | 29 / 131 / 2091 ms |
| 1, one browser (background) | 1/479 | 0/480 | 1 | 25 / 70 / 1555 ms |
| 1, three browsers (background) | 0/480 | 0/478 | 5 | 22 / 79 / 1956 ms |
| 2, one browser (visible) | 0/480 | 0/478 | 6 | 30 / 168 / 1619 ms |
| 2, three browsers (visible) | 0/480 | 0/479 | 5 | 24 / 229 / 1298 ms |

Signal ranged from -48 to -78 dBm. No restarts or Wi-Fi disconnects during the
runs.

**Browser test correction.** In run 1 the headless pages became "hidden" after
about 17 s and polled once every 4 s or less. That also applies to the browser
phases of the classic ESP32 runs, whose load was therefore lighter than a
visible dashboard once a page had loaded. `browser_load.py` now keeps pages
visible. In run 2 each browser polled about every 0.5 s: 3,478 browser requests
finished and 2 failed, both the first page request when three browsers started
together; those pages then loaded.

### Recovery

Restarting the board while a dashboard was open:

| Page state | Gap in status replies | Result |
|---|---|---|
| Background | 13 s | One timed-out request; recovered without a reload |
| Visible | 3.5 s | No failed request; continued without a reload |

A long outage, such as minutes without power or a router restart, has not been
tested on hardware. The page's lost and recovered states for those cases are
covered by `scripts/test_dashboard_link.py`, which is simulated.

### Resets seen

- One power-on reset between restarts: Windows recorded the board's USB serial
  port being removed at 19:28:53, about 15 s before it. Why it was removed is
  not established.
- One task watchdog reset earlier, after saving Wi-Fi details from the web
  page. It did not recur in the later web restarts; saving Wi-Fi was not
  repeated. Cause unknown.

## What this does not show

The two boards were not compared under identical conditions: access point
choice, position, enclosure and power differ. The longest S3 run is 32 minutes;
nothing is known about days of operation.
