# Upgrading a Paradox MG5050 over a network serial gateway

How one MG5050 was upgraded with Paradox InField through an Arduino Leonardo
Ethernet gateway and an adapter running on a PC, without a 307USB or IP150.

> **Read this first.** The upgrade erases the panel's firmware. If it fails you
> can be left without a working alarm until you recover it, possibly only with
> the manufacturer's own hardware (307USB). This was done **once, on one panel**.
> It is not a Paradox product, not supported or endorsed by Paradox, and comes
> with no warranty. Use it only on a panel you own or are authorised to service.
> Tell your monitoring company first. Your use of InField is subject to
> Paradox's licence terms. The supported route is Paradox's own hardware.

## Result

| | Before | After |
|---|---|---|
| Application | 7.01.012 | 7.16.000 |
| RF | 3.21.001 | 3.50.030 |
| Bootloader | 2.06.002 | 2.06.002 |

Date: 4 December 2026. InField 5.6.75, firmware file
`MG5050_PID91h_V7_16_000_RF_V3_50_030.PUF`.

Afterwards: InField logged in with the previous codes, the Panel ID was
unchanged, Paradox Alarm Interface (PAI) read the panel, and BabyWare 5.6.68
connected through PAI with the owner reporting the programming intact.

Not yet verified: arming, disarming, zones, wireless devices, sirens and
reporting on the new firmware. The panel clock was about nine hours behind in
PAI's log afterwards; set and check it.

## How it fits together

```
InField (PC) --IP150-style protocol--> adapter (same PC, port 10003)
   adapter --raw TCP 10001 + management 10002--> Leonardo ETH
   Leonardo Serial1 (pins 0/1) <--> panel serial port
```

InField believes it is talking to an IP module. The adapter forwards only frames
that fit the upgrade sequence and changes the gateway's speed when InField asks.

## What you need

- An MG5050 with a working serial connection to an Arduino Leonardo ETH (W5500).
  **The wiring and signal levels of that connection are not documented here.**
  Do not assume them from connector names; connect a panel only with an
  interface you know is electrically right for it.
- The gateway firmware in [`gateway-upgrade/`](../gateway-upgrade/README.md).
- Windows PC with Paradox InField (installed with BabyWare), Python 3.12 and
  this repository.
- The firmware `.PUF` file from Paradox or your distributor. It is not included.
- Your Panel ID, PC password and installer code, and a saved copy of the
  panel's programming.
- Healthy mains and battery on the panel; PC on mains power.
- A recovery plan if it fails.

## Setup

```powershell
python -m venv .venv
.venv\Scripts\python -m pip install -r scripts/requirements-infield.txt
```

Create two private files in the repository root (both ignored by git):

| File | Contents |
|---|---|
| `secrets.infield-proxy.secret` | A password of 4 to 32 characters; type the same into InField's IP password field |
| `secrets.gateway-management.secret` | The gateway's `ADMIN_KEY` |

In the commands below, replace `PC-ADDRESS` and `GATEWAY-ADDRESS`. The adapter
accepts connections only from the PC it runs on. Without `--bind` it listens on
127.0.0.1; InField here was pointed at the PC's own network address.

## Step 1: rehearse with nothing connected

```powershell
New-Item -ItemType Directory -Force captures | Out-Null
Set-Content -NoNewline -Path captures/fake.key -Value "rehearsal-key"
python scripts/infield_fake_gateway.py --gateway-key-file captures/fake.key --panel-id 1A2A
python scripts/infield_upgrade_proxy.py --key-file secrets.infield-proxy.secret `
  --gateway-key-file captures/fake.key --gateway 127.0.0.1 `
  --bind PC-ADDRESS --port 10003 --lifetime 3600 --allow-enter --allow-format
```

Run the two scripts in separate terminals. In InField connect to
`PC-ADDRESS`, port 10003. The made-up Panel ID is entered as `1020`. Finish with
"Transfer completed successfully!". The fake panel's replies are guesses, so a
rehearsal shows that your PC setup works, not that your panel will.

## Step 2: check the gateway, panel wires removed

With the panel disconnected and a jumper between Leonardo pins 0 and 1:

```powershell
python scripts/gateway_loopback_test.py --panel-disconnected `
  --gateway GATEWAY-ADDRESS --gateway-key-file secrets.gateway-management.secret
```

It exercises 57600; it does not test the 57601 setting or the panel.

## Step 3: read-only run on the panel

Stop PAI / Home Assistant and close BabyWare. Make sure no USB serial monitor
is on the gateway.

```powershell
python scripts/check_panel_id.py --gateway GATEWAY-ADDRESS `
  --gateway-key-file secrets.gateway-management.secret
python scripts/infield_upgrade_proxy.py --key-file secrets.infield-proxy.secret `
  --gateway-key-file secrets.gateway-management.secret --gateway GATEWAY-ADDRESS `
  --bind PC-ADDRESS --port 10003 --lifetime 3600
```

In InField connect, press Start Upgrade and enter your Panel ID and PC password.
Without write options the adapter refuses the first write, so InField ends with
an error. Success here means a login was accepted.

## Step 4: the upgrade

Only after steps 1 to 3, and only if you accept a dead panel as a possible
outcome:

```powershell
python scripts/infield_upgrade_proxy.py --key-file secrets.infield-proxy.secret `
  --gateway-key-file secrets.gateway-management.secret --gateway GATEWAY-ADDRESS `
  --bind PC-ADDRESS --port 10003 --lifetime 3600 `
  --allow-enter --allow-format --transfer-rates 57601
```

- **Do not stop the adapter, InField, the PC or the gateway once the transfer may
  have started.** Read the live log, not one you looked at a few seconds ago,
  before touching anything. Stopping at the wrong moment is what went wrong here.
- A panel with other versions needs `--expect-app` and `--expect-boot`. Other
  versions and models are untested.
- The real upgrade succeeded in a recovery run, after an interrupted first
  attempt. A single clean pass with these exact options has not been run on a
  real panel.

## If it stops after the erase

The erased panel's bootloader still answered at 9600 (application 0.00.000).
InField showed "Main: none / RF: none" and offered the upgrade without a login.
Run the adapter again with `--recovery` added:

```powershell
python scripts/infield_upgrade_proxy.py --key-file secrets.infield-proxy.secret `
  --gateway-key-file secrets.gateway-management.secret --gateway GATEWAY-ADDRESS `
  --bind PC-ADDRESS --port 10003 --lifetime 3600 `
  --allow-enter --allow-format --recovery --transfer-rates 57601
```

Erasing again worked. `--resume-erased` exists in the adapter but was never
needed or proven on a panel.

## Afterwards

1. Reconnect InField with writing disabled (step 3) and read the versions.
2. Set the panel date and time.
3. Compare programming with your saved copy. In BabyWare, untick "Automatically
   upload panel changes to BabyWare upon connection" first, so the stored copy
   is not overwritten before you compare.
4. Check keypad troubles, every zone, remotes and wireless devices, arm and
   disarm, siren and reporting, in a test period agreed with monitoring.
5. Restart PAI and watch its log. Stop it if logins keep failing.

## Troubleshooting (as seen here)

| Symptom | Cause found |
|---|---|
| Error 44, Invalid Panel ID | The panel stores the digit 0 of the Panel ID as hex A. InField converts it when you accept its Panel ID prompt. `check_panel_id.py` shows whether what you type matches. Why the first attempts failed is not established |
| Error 3 on connect | The adapter was not running or had refused a frame |
| Error 82, lost connection | The connection closed, for example because the adapter was stopped |
| Firmware blocks get no reply | Gateway speed. See [why 57601](../gateway-upgrade/README.md#why-57601) |
| Error 170, NRFP encryption ID mismatch | One erase refused after the main part had failed; a new session worked. Interpretation not proven |
| InField's closing login rejected after the transfer | Cause unknown. Versions read back correctly afterwards |
| BabyWare "Opening Socket TimeOut" through PAI | PAI was not running, so nothing listened on its IP port |

InField's bootloader status codes seen in its code: 0x00 success, 0x05
incomplete serial number, 0x10 encryption ID mismatch, 0x13 boot version not
compatible, 0x85 system in programming, 0x88 partition in alarm, 0x89 entry
delay, 0x8A armed, 0x8C exit delay, 0x8D login required.

## Protocol findings

| Item | Finding |
|---|---|
| PC link | IP150-style: 16-byte header, AES; header byte 7 is the serial wait in units of 100 ms |
| IP commands | F0 authenticate; local F2, F3, F4, F8; FA speed selector; FF end. Serial passthrough is type 4, command 0 |
| Speed selector | 0x00 = 9600, 0x03 = 57600, 0x04 = 115200, 0x83 "patched 57600"; 0x07 appears during InField's scan |
| Panel frames (37 bytes) | 0x72 identify, 0x5F start, 0x00 login (PC password in bytes 10-11), 0x50 read, 0x60 write, 0x70 close |
| Start reply | Bytes 8-9 are the Panel ID |
| Entering programming | InField reads the 32-byte block at 0x0E2A, replaces bytes 4-6 and writes the whole block back, then closes |
| Panel quirks | Writes are answered with reply class 6; the first close reply may look identical to the request and must be passed on |
| Bootloader frames | A5 frames: 0x30 format, 0x36 validate format, 0x40 initialize, 0x11 and 0x31 blocks, 0x32 validate programming, 0x33 exit |
| This panel | 512-byte blocks, 242 per part; format reply 18 bytes, block reply 6 bytes, status 0; both erases name area type 87 |

## Further reading

- [Adapter behaviour, evidence and the incident log](infield-upgrade-adapter.md)
- [Network identification research](infield-network-identification.md) and
  [record analysis](infield-record-analysis.md): chronological notes, including
  conclusions later overturned
- [Test results on the panel link](paradox-test-results.md)

Tests, none of which need hardware:

```powershell
python scripts/test_infield_upgrade_proxy.py
python scripts/test_infield_identify_proxy.py
python scripts/test_infield_trace.py
```
