# Hardware bring-up

## Findings on 2026-11-30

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

## If this board is part of the Barista machine

Do not flash it. Barista also uses GPIO4, GPIO16 and GPIO17 for front-panel
LEDs, which conflicts with the radar wiring. Use a separate ESP32.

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

## Acceptance checks

| Check | Expected |
|---|---|
| Boot banner | Version, chip, flash size, pin list without errors |
| Frames | `[radar] ONLINE: valid data frames received` |
| `RADAR` | Data frame count rising, invalid count not steadily rising |
| Movement | `moving` state and plausible distance |
| Unplug radar TX | `OFFLINE` within about 2 s, measurements unavailable |
| `CONFIG` | Radar firmware, resolution, gates and sensitivities |
| `ENGINEERING ON`, `GATES` | Energies for G0-G8 |
| OUT pin | Follows presence (radar default configuration) |
