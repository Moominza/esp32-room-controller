# InField upgrade adapter

`scripts/infield_upgrade_proxy.py` carries Paradox InField 5.6.75 to one MG5050
panel through the Leonardo gateway (original firmware 0.4.0, see
[`gateway-upgrade/`](../gateway-upgrade/README.md)). It upgraded the real panel
on 4 December 2026. To repeat it, start with the
[upgrade guide](mg5050-upgrade-guide.md). Sections below are in the order the
work happened, so earlier ones describe what was unknown at the time.

## What has been shown, and with what

| Claim | Evidence |
|---|---|
| InField completes its whole upgrade task over this protocol | Real InField against the simulator |
| The adapter carries the sequence, speed changes included | Automated tests against a fake gateway and panel |
| Real InField through this adapter, upgrade task to its end | One rehearsal against the fake gateway and panel |
| Identification, panel login and the flag block read on the real panel through this adapter | One read-only live run with real InField |
| The real panel accepts the entry write and bootloader commands | Live upgrade |
| Real bootloader reply format and block size | Live upgrade: 6-byte block replies, 512-byte blocks |
| The Leonardo carries full-size blocks at 57600 on its UART pins | Jumper loopback on the real board: no bytes lost, some delays over 1 s |

## Levels

| Options | Forwards |
|---|---|
| none | identification, panel login, allowed reads |
| `--allow-enter` | also the write back to 0x0E2A (only bytes 4..6 may differ from the block just read) and close (0x70) |
| `--allow-enter --allow-format` | also format and the whole transfer; **erases the panel** |

`--recovery` additionally permits a retry on a panel that no longer identifies
as application 7.01.012 / bootloader 2.06.002.

## Behaviour

- Before format it fails closed: a refused frame ends that connection, and a
  rejected panel login stops the adapter.
- After format it does not give up: a refused or failed frame is withheld, the
  session stays, and InField applies its own timeouts and retries. The adapter
  never resends and never invents a panel reply. The one exception to the latter
  is the single zero byte the network module returns for Initialize and Exit,
  for which InField expects no panel reply.
- Bootloader frames must match InField's shape, length and checksum. Block size
  and order are not enforced; an unexpected index is logged. Panel replies are
  passed on unchanged.
- After format, the limits on starts, identifications and writes (not logins) no
  longer refuse anything, so an InField retry is not blocked.
- Whichever connection last started a panel session owns the panel. InField's
  other, still polling connection is answered from the last genuine replies.
- A speed change waits until the gateway reports every byte as written to the
  UART, closes the data connection, sets the speed and reads it back.
- It refuses to start if another client holds the gateway, the gateway is not
  at 9600, or USB tracing (which would print panel data) is on.
- Logs contain commands, lengths, status bytes and block counts, never data.

## Rehearsal (nothing real connected)

```powershell
python scripts/infield_fake_gateway.py --gateway-key-file captures/infield-trace/fake-gateway.key
python scripts/infield_upgrade_proxy.py --key-file secrets.infield-proxy.secret `
  --gateway-key-file captures/infield-trace/fake-gateway.key --gateway 127.0.0.1 `
  --bind PC-ADDRESS --port 10003 --lifetime 3600 --allow-enter --allow-format
```

Point InField at PC-ADDRESS port 10003.

### First rehearsal result

Real InField, the adapter with both write options, fake gateway and panel on the
same PC. Entry write and close, then two parts of 484 blocks each at 57600, then
the closing login, flag read and close; the upgrading connection ended normally
about 3 minutes after it opened. The only refused request was InField's repeated
IP authentication on a short-lived probe connection, as in earlier simulator
runs. The fake gateway has none of the Leonardo's serial timing or buffering.

## Gateway carry test

`scripts/gateway_loopback_test.py` with the panel wires removed and a jumper
between Leonardo pins 0 and 1. It sends nothing more unless an 8-byte probe comes
back, then two rounds of 484 blocks of 263 bytes and one of 100 blocks of 519
bytes at 57600, changing speed between rounds, and restores 9600.

```powershell
python scripts/gateway_loopback_test.py --panel-disconnected `
  --gateway-key-file secrets.gateway-management.secret
```

### Carry test result (real Leonardo, panel wires removed)

Test data came back through the jumper; no panel was involved.

| Run | Blocks at 57600 | Result |
|---|---|---|
| Script, 1 s wait | 968 of 263 bytes, 100 of 519 bytes | **FAIL**: one 519-byte block had not returned after 1 s; the next read was then wrong, consistent with the late echo |
| Longer 10 s wait, each block timed (one-off script) | 968 of 263 bytes, 1000 of 519 bytes | All intact; three took 1.2, 1.7 and 2.1 s (medians 47 and 94 ms) |

In both runs the gateway's UART receive count rose by exactly its transmit count
(306516 and 773608 bytes, the latter equal to what the test sent) with no write
errors, and speed changes between 9600 and 57600 read back correctly. So no
bytes were lost, but about one block in 750 was delayed by more than a second.
Where the delay arises (network or gateway) is not known. How InField and the
adapter cope with a late block reply has not yet been rehearsed. The loopback
says nothing about the panel's own timing or replies.

### Delayed block replies (real InField, adapter, fake gateway and panel)

InField asks for a 2.0 s wait on each block. With the adapter then waiting only
that long, the fake panel held back four replies: the 1.5 s one passed through;
after those held 2.5, 4 and 6 s InField went quiet for about 30 s, then sent the
block again and carried on. It ended with "Transfer completed successfully!":
968 blocks accepted, 971 received by the fake panel. Whether the real bootloader
accepts a block twice is unknown.

The adapter now waits up to 10 s for a block reply, so a delay of the size seen
on the gateway should not cause a resend.

Second rehearsal with that wait: replies held 2.5, 4 and 6 s were accepted and
InField carried straight on. One held 12 s was given up after 10 s, resent and
accepted. "Transfer completed successfully!", 968 blocks accepted, 969 received
by the fake panel.

## Read-only live run (real panel, no write options)

InField's speed scan (57600, 115200, back to 9600), panel login, then after
Start Upgrade a second login and the flag block read (reply class 5). The write
at 0x0E2A was refused by the adapter. The adapter was stopped seconds later and
InField then showed Error 82 (lost connection); in the same run against the fake
panel it showed Error 3. Nothing was written. Afterwards the gateway was at
9600 with no write errors.

### Panel ID and Error 44

Earlier live runs ended in InField's Error 44 (Invalid Panel ID) before any
login was sent. `scripts/check_panel_id.py` (identification and start handshake
only) showed that the panel reports the digit 0 of the Panel ID as hexadecimal A.
InField's code replaces 0 with A when its Panel ID prompt is accepted, and with
a made-up ID containing zeros real InField logged in to the fake panel
(`infield_fake_gateway.py --panel-id`). The following live run logged in. Why
the earlier runs got Error 44 is not established.

## First live attempt with the write options (stopped before any write)

Identification, panel login and the flag block read succeeded. The adapter then
refused InField's write: its rule required all bytes after the three new ones to
be zero, which only the fake panel's all-zero block satisfied. InField writes the
whole block back. Nothing was written or erased; the panel then identified as
before. The fake panel now returns a non-zero block, and rules that rested on
guessed panel replies were relaxed as described above. Real bootloader replies
are still unknown.

### Rehearsal after those changes

Real InField, adapter with both write options, fake panel with a non-zero flag
block and a made-up Panel ID containing zeros: "Transfer completed
successfully!". The write was accepted, both parts (968 blocks) were carried and
the closing login, read and close ran.

## Live upgrade, 4 December 2026 (real panel): succeeded

Result read back from the panel: application 7.01.012 to **7.16.000**, RF
3.21.001 to **3.50.030**, bootloader 2.06.002 unchanged. Real InField, this
adapter, the Leonardo gateway.

What went wrong on the way:

1. The adapter threw away the panel's first answer to close (0x70). InField
   resent it, got an answer and erased the panel. The operator's log reading was
   a few seconds old and **the adapter was stopped just as the transfer began**,
   on the wrong belief that nothing had been erased. Check live state
   immediately before stopping anything.
2. The erased panel's bootloader still answers identification at 9600
   (application 0.00.000), and InField then offers the upgrade itself without a
   login. `--recovery` carries this. The erase could be repeated.
3. No block was answered at the gateway's 9600, 38400, 57600 or 115200 (19200
   was not reached). A 16 MHz Leonardo sends "57600" as 58824 (+2.1 %), because of
   an exception in the Arduino core. At 57143 (gateway `BAUD 57601`) the first
   block was answered and all 484 followed.
4. One erase was refused with status 0x10, "Encryption ID Mismatch" in InField's
   table (Error 170), after the main part had failed. It was taken to be the next
   part being attempted; not proven. A new session erased normally.
5. After the transfer InField's closing login was rejected repeatedly and its
   final close was never sent. Cause unknown. The adapter had lifted its login
   limit after format; logins are now limited again.

Facts about this panel: 512-byte blocks, 242 per part; both erases name area
type 87.

The gateway now runs a copy of its own sketch that also accepts `BAUD 55556` and
`BAUD 57601`; the previous flash was saved first (kept outside git, as it holds
the key). The adapter's `--transfer-rates 57601` selects the accurate speed.
`--resume-erased` (a stand-in answers InField's login steps) was written during
the incident and **was not needed or proven on the panel**.

Afterwards the start handshake alone (no login) showed the Panel ID unchanged,
not a factory 0000. A later run with writing disabled: real InField logged in
with the owner's existing codes and showed 7.16.000 / RF 3.50.030, status OK.
The cause of the rejected closing login is still unknown.

PAI was then restarted. Its log (supplied by the owner) shows it reading the
panel as MG5050 with firmware 7.16, with status replies in about 0.08 s and one
discarded byte (checksum mismatch) in the excerpt. The panel clock read about
nine hours behind. Arming or disarming through PAI was not exercised.

Not yet verified: alarm functions, wireless devices, settings and codes on the
new firmware.

## Go / no-go list used before the attempt

Format is treated as the point of no return (inferred from its name and place in
the sequence). If anything fails after it, assume the alarm does not work until
recovered. The owner has said a 307USB can be arranged by the end of December
2026 and that other options exist.

- [x] Rehearsal with real InField ends in "Transfer completed successfully!".
- [x] Gateway carry test of full-size frames at 57600, panel disconnected: no
      bytes lost; occasional delays up to 2.1 s (see above).
- [x] Rehearsal with delayed block replies (`--stall` on the fake gateway).
- [x] Repeat it with the 10 s block wait: late replies accepted, one longer than
      10 s still recovered.
- [x] Gateway speed change 9600 / 57600 / 9600 on the real Leonardo.
- [ ] Home Assistant / PAI stopped; no USB serial monitor on the gateway.
- [ ] Panel configuration saved and installer code at hand.
- [ ] Panel mains and battery healthy; PC on mains power and not restarting.
- [ ] Confirmed that firmware 7.16 suits this panel, and accepted that the
      existing Home Assistant connection may behave differently afterwards.
- [ ] A working alarm is not needed until recovery could be completed, including
      while away.
- [ ] Owner's explicit approval for the level being run.

An intermediate run with only `--allow-enter` would show how the real panel
answers the write and close without erasing anything. InField then fails at
format, and the panel may stay in its programming state; whether a power cycle
returns it to normal is not known.
