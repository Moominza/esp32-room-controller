# Leonardo Ethernet gateway 0.5.2

> **Not for the panel upgrade.** This image cannot change speed. The upgrade
> used [`gateway-upgrade/`](../gateway-upgrade/README.md).

USB-updated transparent bridge, separate from the ESP32 radar firmware.
This is a diagnostics milestone, not a detector-zone serial API or central
room aggregation implementation. No alarm outputs, panel programming commands,
web server, cloud service or OTA implementation are included.

## Build and USB update

From the repository root (`pio` may require its full Windows path):

```powershell
pio run -d gateway -e leonardo
pio run -d gateway -e leonardo -t upload --upload-port COM11
python scripts/gateway_status.py --serial COM11
```

COM11 is an observation from commissioning, not a fixed setting. Identify the
board before upload. USB upload resets the bridge and interrupts PAI/BabyWare;
they must reconnect. Normal operation does not wait for USB to be connected.
An unattended remote USB host can run the same uploader, but this is not OTA.
Keep a private flash/EEPROM backup before replacing deployed firmware.

Board defaults live only in `include/BoardConfig.h`: MAC and static IP
192.168.0.160, gateway/DNS 192.168.0.3, UART Serial1 at 9600 8N1, data TCP
10001 and management TCP 10002, Ethernet CS 10 and SD CS 4. Confirm address
availability before deploying another copy. W5100/W5200/W5500 detection is
reported at runtime; link status can be unknown on hardware lacking support.

## Operation and diagnostics

- Port 10001 accepts one raw client. A second client is rejected, never spliced
  into the active stream. PAI stays the serial owner and continues providing
  BabyWare's emulated IP interface. No session idle timeout is imposed.
- USB commands at 115200: `STATUS`, `HELP`, `SETKEY <key>`. USB does not echo
  input or expose the stored key. Do not use a terminal configured to log keys.
- Remote commands: `<key> STATUS\n` or `<key> HELP\n`. Remote management is
  disabled until a valid key has been provisioned via USB. It is read-only.
- Provision with `python scripts/gateway_status.py --serial COM11 --set-key`.
  The prompt hides input. Stop PAI first: EEPROM writes are refused while a
  raw data client is connected. The default key policy is 16–32 printable
  non-space ASCII characters. For the owner's temporary testing period, the
  gateway build explicitly sets `GATEWAY_MIN_KEY_LENGTH=4` (maximum 32); the
  portable validator still defaults to 16. No password is hardcoded in source.
  To finish testing, provision a key of at least 16 characters, restore that
  build setting to 16 and upload. A marker and CRC detect interrupted/corrupt storage. This format
  uses EEPROM addresses 0–35; it does not migrate a v0.4.0 flash-embedded key.
- Query management with `python scripts/gateway_status.py --host 192.168.0.160`.
  Install pyserial for USB, or use PlatformIO's Python interpreter which
  already provides it. No key is accepted through command-line arguments.
  For a private local key file, append `--key-file PATH`; never commit that file.
- No HTTP server: HTTP/JSON/help without authentication is rejected. Each
  management connection accepts one bounded line and closes; incomplete input
  expires after 3 s. Overlong/control-byte commands are never executed.

STATUS reports firmware, detected Ethernet hardware/link, client occupancy,
TCP/UART counters, discarded bytes, write errors, management rejection/timeouts,
largest observed loop duration, application-entry reset flags and uptime.
"Data client connected" is socket occupancy, not proof PAI has authenticated
to the panel. "Panel status: not interpreted" is deliberate: zero received
bytes cannot establish a healthy panel. AVR UART driver overflow is not counted
by this version; the discarded counter only covers software-observed discards.
Reset flags may already have been changed by the installed bootloader.

## Timing, security and limitations

Forwarding and diagnostics process bounded chunks. Replies are streamed in
32-byte pieces rather than printing a whole status report synchronously. UART
RX has 128 bytes; no-client data and bytes buffered before a new raw connection
are discarded rather than replayed. Network failure can still lose bytes and
requires PAI to recover its panel session. Exactly-once serial delivery is not
claimed.

Ethernet 2.0.2 `socketSend()` has waits not bounded by
`EthernetClient::setConnectionTimeout()`. The reproducible post-build-setup
script patches this project-local dependency to terminate free-space/SEND_OK
waits after 40 ms, closing the socket on failure. This is a gateway-specific
latency tradeoff; slow LAN acknowledgements can cause extra reconnects and
must be measured under real PAI/BabyWare load. Driver SPI command waits are
not all patched; a 2 s application watchdog provides a final reset path, not
a guarantee of uninterrupted communication or bootloader recovery.

The management key is sent in plaintext on the local network. EEPROM storage
is not encrypted. Raw TCP 10001 remains unauthenticated to preserve the existing
PAI bare transport. Restrict both ports to trusted local clients; do not forward
them onto the internet. No firmware-signing or network-authentication upgrade
is implied. Raw USB packet tracing was omitted because panel traffic can contain
credentials. ECHO, BAUD, CLEAR and remote mode changes from v0.4.0 were omitted
to keep this image a fixed UART bridge. Do not send test bytes to 10001 on a
live panel; byte-integrity/load tests require an isolated serial peer.

## Reproducible dependencies and validation

- PlatformIO Atmel AVR 5.1.0; Arduino AVR framework package 5.2.0;
  AVR toolchain 1.70300.191015.
- Arduino Ethernet 2.0.2, source commit
  `d5672b707a85874bf69a312b8dce11df710a14d3`, MIT, reviewed before use.
  See `src/EthernetClient.cpp`, `src/socket.cpp`, `src/EthernetServer.cpp` and
  `gateway/patch_ethernet.py`. Only project-local library files are patched.
- New portable parser/key-validation/authentication/CRC/deadline tests run in
  the existing native suite; CI builds this image alongside both ESP32 targets.
- Current image: 21,368 bytes flash / 28,672 available; 1,756 bytes static RAM /
  2,560 available. Remaining 804 bytes include stack/runtime needs, not a proven
  stack margin. No claim of capacity for the full central gateway is made.

## Commissioning observations, 2026-12-01

### Owner-restored original sketch comparison

The owner subsequently uploaded their original sketch through Arduino IDE,
with their own management credential. Authenticated STATUS confirmed **0.4.0**,
W5500, 192.168.0.160, UART/9600. The current credential is kept only in the
ignored private local key file. The prepared application-only backup rollback
image was not uploaded by this test; this is the owner's recompiled original.

With PAI stopped, 7/7 authenticated requests across 30.59 s succeeded, with zero
raw connections, write errors or observed uptime resets. The owner reported
PAI had been stopped for about 10–20 minutes. That duration does not establish
the actual panel lockout had cleared: its configured state/duration was not read.

During a subsequent owner-started PAI retry, 19/19 management observations
succeeded with no observed uptime reset or write error. TCP RX/UART TX each
advanced 1,147 bytes; UART RX/TCP TX each advanced 999 bytes. Four raw connections
were accepted and none rejected. At the end the raw client was disconnected.
The owner's supplied log showed an installer-login attempt at 13:40:02.293 and
a decoded code-lockout error at 13:40:02.377, followed by PAI interface shutdown.
Its two logged outgoing and one incoming frame all had valid additive checksums.
A later management read confirmed PAI disconnected and uptime advancing.

Conclusion: the login failure persists on both firmware families; it is not
confined to 0.5.x. This does not exonerate earlier changes as a possible initial
trigger, because panel lockout state was not controlled between versions, nor
does it identify why the panel entered lockout. The reviewed PAI parser has
distinct error enums for code lockout (0x02) and invalid PC password (0x12).
Do not infer a wrong PC password solely from the lockout error. Next evidence
needed: installed PAI/add-on version, last-working configuration comparison
without disclosure of credentials, and read-only confirmation of applicable
panel lockout/PC-communication settings. Keep automatic login retries stopped;
no additional code guesses, panel reset or programming writes were performed.

Sources: [PAI error parser](https://github.com/ParadoxAlarmInterface/pai/blob/0f07579ed7f3f5683df3b957a918475a7ff6bcf5/paradox/hardware/spectra_magellan/parsers.py),
[MGSP manufacturer guide](https://www.paradox.com/Firmware/MGSP_Installation_Guide_Rev_16.pdf)
(PC communication and configurable keypad-lockout sections; exact installed
panel applicability and relation to the observed serial denial remain to verify).

### Diagnostic firmware history

At the owner's subsequent request, 0.5.2 was uploaded and byte-verified, and a
temporary short management credential provisioned via USB. A genuine
1200-baud-triggered restart followed by STATUS confirmed fresh uptime, firmware
0.5.2 and management still configured. The private local key file was updated;
neither its previous nor new value is committed. The previously proposed 0.4.0
comparison rollback was not performed. PAI's panel-communication credential and
panel programming were not changed. Ethernet is disconnected at this bench,
so actual TCP authentication with the new key initially awaited reinstallation.
All 88 native tests passed, as did the Leonardo and ESP32 builds.

After reinstallation, physical Ethernet authentication with that same private
key file succeeded. Seven authenticated STATUS requests across 30.23 s all
succeeded, with link up and no observed uptime reset or write error. Although
intended as an idle observation, a raw client was active: accepted connections
advanced from 3 to 5 during that window. Therefore this does not establish
idle stability or a successful panel session. Only management requests were
sent by this test; no raw-panel-port connection or login was initiated by it.
The owner reports PAI's PASSWORD is unchanged from the last working setup;
that value has not been independently verified. PAI/duplicate-client retries
must be stopped before investigating the previously logged panel code lockout.

Identified USB Leonardo ETH on COM7, VID 2A03/PID 8040; bootloader confirmed
ATmega32U4 signature 1E9587. Private pre-update flash and EEPROM backups are in
the ignored `backups/leonardo-before-0.5.0-20261201/` folder. The first 0.5.0
image was uploaded and byte-verified, then enumerated as Arduino Leonardo on
COM11 (VID 2341/PID 8036), because this build uses the standard Leonardo USB ID.

Physical USB tests passed for STATUS, unknown-command rejection, overlong and
embedded-NUL rejection, and subsequent STATUS recovery. Hardware reports W5500
with link down, not the initially reported W5100. A new management key was
provisioned without display and read back as configured; its value is in the
ignored local `secrets.gateway-management.secret`, not in Git or documentation.

Testing found the 0.5.0 application fed the watchdog during the core's
1200-baud-touch reset, preventing USB bootloader entry. The 0.5.1 source stops
feeding the watchdog for that request. Installing that correction requires a
one-time physical RESET. The corrected 0.5.1 image was subsequently uploaded
and byte-verified. A further ordinary PlatformIO USB upload using the 1200-baud
reset succeeded without pressing RESET; STATUS after that upload confirmed
0.5.1, fresh uptime and management configuration retained in EEPROM. The early
unsuccessful 0.5.0 reset attempts did not establish persistence; the successful
0.5.1 re-upload and fresh uptime did. This is update/restart persistence, not a
power-interruption or watchdog-hang recovery test.

Subsequent Ethernet tests, after the owner connected the gateway and started
PAI, confirmed W5500 link up at the same static address. Authenticated TCP
STATUS worked with the previously provisioned key after the restart. Wrong-key,
overlong and embedded-NUL requests were rejected; an incomplete management
connection closed after 2.98 s, followed by successful authenticated STATUS.
The response did not contain the key. These were physical network tests.

During 14 status observations across 26.42 s, management requests all succeeded
while the raw client repeatedly connected/disconnected. UART TX/TCP RX advanced
370 bytes each; UART RX/TCP TX advanced 370 bytes each. There were no observed
uptime resets or write errors. This proves byte forwarding occurred, not a
successful panel session. At the end: four accepted and four rejected raw
connections since restart; there were two new rejections and one new accepted
connection during the observation. The gateway does not identify the requesting
application, so attribution of every attempt to PAI is unproven.

A later observation reported uptime 109 s, below the earlier 159 s, so a restart
occurred between observation windows. Its cause is not established (owner
reset/power interruption versus firmware/watchdog). Do not extrapolate the
first window's zero observed resets into a continuous-stability claim.

BabyWare 5.6.68 was inspected read-only and showed Disconnected; its displayed
panel model/version may be cached. PAI reconnect logs are needed to diagnose the
cycling before calling the bridge/PAI/BabyWare regression successful. Full
bidirectional byte-integrity and fault-injection tests against an isolated peer
also remain pending. No invented panel commands or programming writes were
sent; PAI's existing traffic was forwarded. Private network counter snapshots
are in ignored `captures/gateway/`, without credentials or raw panel packets.

Required isolated bench checks before relying on this replacement: sustained
bidirectional byte comparison at 9600, slow/rejected/silent clients, network
disconnect/recovery, malformed/authenticated management load, USB host stalls,
watchdog recovery on the actual bootloader, power interruption during key
provisioning, and repeated PAI/BabyWare reconnects. Existing native tests do not
prove these electrical or operational behaviours. Consult the main engineering
review for the remaining supported-zone integration decision gates.
