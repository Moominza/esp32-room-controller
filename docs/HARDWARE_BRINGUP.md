# Hardware bring-up

## Current board: ESP32-S3 (2026-11-30, physical hardware)

The owner supplied a second spare board to replace the one with the unreliable
Wi-Fi link (see [RELIABILITY.md](RELIABILITY.md)).

| Item | Result |
|---|---|
| Chip | ESP32-S3, revision 0.2, N16R8 module |
| Flash | 16 MB |
| PSRAM | Not enabled or used by this build; GPIO35-37 are reported as reserved |
| Serial adapter | CH343, COM10 at the time; automatic reset works |
| Previous firmware | A `led_strip` demo; whole flash backed up and checksum verified (`backups/`, not in git) |
| Upload | Successful over USB; later updates over Wi-Fi |
| Radar | Silent at first. Online after 5 V was measured on `5Vin` (see [WIRING.md](WIRING.md)) |
| Wi-Fi | Set up from a phone through the setup access point; station connection verified |

Build and install with `-e esp32s3` (the default environment). Everything below
concerns the first board.

## First inspection on 2026-11-30 (before upload)

| Item | Result |
|---|---|
| Serial adapter | USB CH340 (VID 1A86, PID 7523), COM9 at the time |
| Device on it | An original-series ESP32 running **Barista Controller** firmware (it announces `barista.local` at boot) |
| Chip type, revision, flash size | **Not verified**: download mode was not entered |
| Download mode | `esptool` failed with "Wrong boot mode detected (0x13)"; GPIO0 stayed high during automatic reset, also with a longer reset delay |
| Upload | Not attempted |
| Radar | Not tested |

The board was reset several times while probing. Nothing was written to it.

A possible cause of the download failure: Barista drives LEDs on GPIO0 and GPIO2.
If the board is mounted on Barista hardware, that circuit may defeat automatic
reset. This is unconfirmed.

## Results after the owner confirmed it is a spare board

The owner confirmed it is a spare development board, not connected to the coffee
machine, and may be overwritten.

| Item | Result (physical hardware) |
|---|---|
| Chip | ESP32-D0WD-V3, revision 3.0, 2 cores, 40 MHz crystal |
| Flash | 4 MB |
| PSRAM | None reported (the build does not enable PSRAM) |
| Automatic reset | Intermittent: often needs several attempts before download mode is entered |
| Flash backup | 4,194,304 bytes, checksum verified against the chip, kept in `backups/` (not in git) |
| Upload | Successful, all segment hashes verified |
| Serial console, 115200 baud | Boot banner, pin list and commands work |
| Radar UART, 256000 baud | Bytes received and commands acknowledged on GPIO16/17 |
| LD2410C data frames | **None. The connected sensor does not send LD2410C frames** |

### The connected sensor behaves like an HLK-LD2450

The stream consists of 30-byte frames `AA FF 03 00` + three 8-byte target slots
+ `55 CC`, which is the LD2450 tracking format. Example captured frame:

```
AA FF 03 00 9D 81 D7 82 00 00 4A 01 00 00 00 00
00 00 00 00 00 00 00 00 00 00 00 00 55 CC
```

Decoded with the LD2450 layout: one target, x = +413 mm, y = 727 mm,
speed 0, resolution 330 mm. Across captures x ranged from about -115 mm to
+424 mm with small speed values.

Command replies seen: enable configuration (`FF 01 00 00 01 00 40 00`) and end
configuration. No reply was seen to the firmware, parameter or resolution reads.
The module marking has not been checked yet.

## Entering download mode on this board

`esptool` usually reports `Wrong boot mode detected (0x13)`. A probe of 166
control-line sequences restarted the board but never pulled GPIO0 low. Hold
**BOOT** while the upload connects. After the first install, update over Wi-Fi
with `scripts/ota_upload.py`. Keep USB and the BOOT button as the recovery path:
there is no automatic rollback if new firmware fails to start.

## Phase 1 result

The project owner confirmed that the connected radar is to be used as an LD2450.
Firmware 0.2.0-alpha reads it, joins Wi-Fi using the credentials already stored
on the board, and serves the dashboard. See [TESTING.md](TESTING.md).

## Procedure for a confirmed board

1. Disconnect the radar and anything else wired to GPIO0, 2, 4, 5, 12 and 15.
2. Close serial monitors (including Arduino IDE) that use the port.
3. Identify the chip and flash size:

   ```powershell
   $py = "$env:USERPROFILE\.platformio\penv\Scripts\python.exe"
   $esptool = "$env:USERPROFILE\.platformio\packages\tool-esptoolpy\esptool.py"
   & $py $esptool --port COMx flash_id
   ```

   If it cannot connect, hold **BOOT** while it prints `Connecting...`.
4. If the existing firmware matters, back it up first (size in bytes from step
   3; `0x400000` is 4 MB):

   ```powershell
   & $py $esptool --port COMx read_flash 0 0x400000 backups/original.bin
   ```

   `backups/` is ignored by git because the image can contain Wi-Fi and MQTT
   credentials.
5. Check that the module is WROOM-32 and the flash is at least 4 MB.
6. Upload and monitor:

   ```powershell
   pio run -e esp32dev -t upload --upload-port COMx
   pio device monitor -p COMx
   ```

7. Wire the radar with power off, following [WIRING.md](WIRING.md).

## LD2410C acceptance checks

| Check | Expected |
|---|---|
| Boot banner | Version, chip, flash size, pin list without errors |
| Frames | `[radar] ONLINE: valid data frames received` |
| `RADAR` | Data frame count rising, invalid count not steadily rising |
| Movement | `moving` state and plausible distance |
| Unplug radar TX | `OFFLINE` within about 2 s, measurements unavailable |
| `CONFIG` | Radar firmware, resolution, gates and sensitivities |
| `ENGINEERING ON`, `GATES` | Energies for G0-G8 |
| `RAW` | LD2410C data frames start `F4 F3 F2 F1` and end `F8 F7 F6 F5` |
| OUT pin | Follows presence (radar default configuration) |
