# Leonardo gateway used for the MG5050 upgrade (0.4.0 plus two speeds)

This is the firmware that was running on the Arduino Leonardo ETH (W5500) when
the panel was upgraded. The upgrade adapter needs it, or something that speaks
the same protocol: [`gateway/`](../gateway/README.md) holds a later
diagnostics image (0.5.x) that **cannot change speed** and does not work for an
upgrade.

Differences from what ran on the panel: the management key is replaced by
`CHANGE_ME`. This copy builds, but has not itself been flashed.

## Before building

Edit `src/main.cpp`:

- `ADMIN_KEY`: your own key, without spaces. While it is `CHANGE_ME` every
  remote command is refused. **Never commit your key.**
- `mac`, `ip`, `gateway`, `subnet`: your network.

```powershell
pio run -d gateway-upgrade -e leonardo
pio run -d gateway-upgrade -e leonardo -t upload --upload-port COMx
```

Identify the board first and keep a backup of what it was running. A backup of
this firmware contains your key.

## Interface

| Port | Use |
|---|---|
| TCP 10001 | Raw bytes to and from `Serial1` (the panel), one client |
| TCP 10002 | One line `<key> <command>`: `STATUS`, `HELP`, `BAUD n`, `TRACE ON/OFF`, `ECHO`, `UART`, `CLEAR` |

`BAUD` accepts 9600, 19200, 38400, 57600, 115200, 55556 and 57601, and starts at
9600 after every restart. Speed changes are refused while a client is on 10001.

## Why 57601

On a 16 MHz AVR the Arduino core has a special case for exactly 57600 that
produces about **58824 baud (+2.1 %)**. The panel's bootloader answered no
firmware block at that speed. Asking for 57601 avoids the special case and
gives about **57143 baud (-0.8 %)**; the first block was then answered at once
and the transfer completed.

## Security

Both ports are plain, unencrypted TCP, and 10001 needs no password. Use it only
on a trusted network and never forward the ports to the internet. `TRACE ON`
prints panel traffic, which can contain codes, to USB.
