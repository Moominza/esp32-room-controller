# Paradox MG5050 integration: research findings

> Historical initial investigation. See the [independent engineering review](paradox-independent-review.md)
> for the current evidence matrix, owner-confirmed communication topology,
> serial-first decision gates and proposed architecture. In particular, absence
> from PAI does not prove absence from panel firmware; electrical levels and
> the candidate loop circuit below have not been verified on this installation.

Research date: 2026-11-30. **Desk research only.** Nothing was connected to a
panel, no panel setting was read or changed, the existing Arduino Ethernet
gateway and PAI connection were not touched, and no integration code exists.

## Answers

| Question | Answer |
|---|---|
| Does the MG5050 support externally controlled virtual zones? | **No supported method found.** The panel's documented zone sources are hardwired inputs (on board or on expanders), keypad zones and wireless transmitters. |
| Is there a supported software interface to publish zone states to it? | **None found.** The one documented software zone input, the PRT3 module's virtual inputs, is listed for EVO and Digiplex panels only. |
| Does IP150 emulation help? | **No.** An IP module carries the panel's serial protocol, and that protocol, as implemented by PAI, cannot set a zone's state. |
| Is a central ESP32 zone gateway feasible? | **Yes, with isolated dry contacts on real zone inputs.** Not as a supported bus or software device. |

"None found" cannot prove that nothing exists. Ask Paradox or a distributor if
this decides a purchase.

## Evidence

### Panel documentation

From the Paradox *MGSP Installation Guide* (covers MG5050 v4.90 and MG5050E
v7.14; your panel's version is not known):

- 32 zones, any of which can be wireless or keypad zones.
- MG5050: 5 on-board zone inputs. ATZ zone doubling puts two detectors on one
  input.
- ZX8, ZX8SP or ZX82 expanders: up to 3, counted within 15 keypads plus
  expanders.
- The list of compatible modules has no virtual input module and no PRT3.
- Auxiliary output: 600 mA typical, 700 mA maximum, shutdown at 1.1 A. Bell and
  auxiliary current together must stay within 1.3 A.
- The zone input voltage and current are not stated in what was read.

### PRT3 virtual inputs

The Paradox *PRT3 C-Bus Programming Instructions* describe 16 virtual inputs
"programmed in the same way as a traditional zone input". Listed compatibility:
EVO48, EVO96, EVO192, DGP-848 (V4.11 and up) and DGP-NE96 (V1.60 and up). The
Magellan and Spectra SP panels are not listed. One reseller listing found by
search also names the older Spectra 1728/1738, not the MG5050.

PAI's source notes the PRT3 ASCII commands `VOnnn` / `VCnnn` (virtual input
open / closed) and leaves them unimplemented. The PRT3 ASCII programming guide
itself could not be opened.

### Paradox Alarm Interface (PAI)

Source read at commit `0f07579` (2026-11-20), licence EPL-2.0.

- For Spectra/Magellan panels it sends: arm and disarm variants, **zone
  bypass** (a toggle, and the only zone action), PGM output control and panic.
  It reads zone states and events. **No command sets a zone open or closed.**
- Its "IP interface" lets client software connect to PAI as if it were an IP
  module: it checks a password and forwards raw messages to the panel. This is
  the nearest thing found to an IP150 emulator, and it adds no panel functions.
- Connections: panel serial port (9600 baud for Spectra/Magellan), IP100/IP150,
  or serial over TCP. IP modules generally allow one session at a time. A second
  client can therefore disturb an existing PAI connection.

### Other open-source projects

Described from their project pages; their code was not reviewed.

| Project | Connects to | Can send to the panel | Notes |
|---|---|---|---|
| [maragelis/ParadoxRs232toMqtt](https://github.com/maragelis/ParadoxRs232toMqtt) | Serial, ESP8266 | Arm, disarm, bypass, PGM | MIT; newest release note 2020 |
| [maragelis/ParadoxMqtt32](https://github.com/maragelis/ParadoxMqtt32) | Serial, ESP32 | Arm, disarm, bypass, PGM | GPL-3.0; newest release note 2021 |
| [romapi/esphome-paradox-spectra](https://github.com/romapi/esphome-paradox-spectra) | Serial, ESP32 | Describes itself as read-only | MIT |
| [nplourde/esp-homekit-paradox1738](https://github.com/nplourde/esp-homekit-paradox1738) | Serial, ESP32 | No command path described | No licence found |
| [Tertiush/ParadoxIP150v2](https://github.com/Tertiush/ParadoxIP150v2) | IP150, as a client | Arm, disarm, PGM | Archived 2023 |
| [Serial-to-Wi-Fi bridge for PAI](https://geriaune.pro/howto/2023/06/28/paradox-alarm-system-and-home-assistant-with-esp8266-esp32-without-ip150/) | Serial, transparent | Whatever PAI sends | Not an IP150 |

None creates or injects a zone, emulates an IP150 module or emulates a zone
expander. Expander emulation exists for other makes (for example
[Honeywell Vista](https://github.com/Dilbert66/esphome-vistaECP)); no Paradox
equivalent was found.

The panel serial port uses 5 V signals. Never wire it directly to an ESP32.

## Options

| Option | Verdict | Reason |
|---|---|---|
| **A. Central gateway with dry contacts on zone inputs** | **Recommended** | Uses documented panel inputs; can report faults; no bus or serial access |
| B. Wireless transmitter ([DCTXP2](https://cdn.shopify.com/s/files/1/0047/9510/5391/files/PDX-DCTXP2_Installation_Guide.pdf) universal input, driven by a dry contact) | Possible for a few zones | No zone wiring to the panel, but batteries, one external input per unit, and a lost transmitter is noticed only after the 80 minute or 24 hour check-in |
| C. Panel PGM output wired back to a zone, switched over serial or IP | Rejected | Needs the panel connection PAI already uses, and the zone keeps its last state if that link dies |
| D. Change to an EVO panel with PRT3 | Possible, large change | The only documented software zones found; replaces the panel and its programming |
| E. Imitate an expander on the bus, or a transmitter over radio | Rejected | Undocumented and unsupported; a mistake can disturb keypads, expanders or reception |

## Recommended design (option A)

```
Room controllers --- local network ---> Zone gateway (ESP32, wired Ethernet)
  radar, zones        signed state            |
                      + heartbeat        isolated contacts
                                              |
                                       MG5050 zone inputs

Existing Arduino gateway and PAI: unchanged and independent
```

### Two contacts per zone

The installation guide (Figure 3) shows 1 kOhm wiring that separates alarm from
tamper. With two isolated contacts the gateway can use it to separate motion
from failure:

```
Zone --[ FAULT contact ]--[ 1k EOL ]--+--[ ALARM contact ]--+-- COM
                                      +-------[ 1k ]--------+
```

| State | FAULT contact | ALARM contact | Resistance expected |
|---|---|---|---|
| Clear | closed | closed | 1 kOhm |
| Occupied | closed | open | 2 kOhm |
| Fault, stale data, no power | open | any | open circuit |
| Shorted cable | - | - | 0 Ohm |

Without end-of-line resistors, leave out the 1k EOL: the guide's matching
diagram then gives 0 Ohm clear, 1 kOhm occupied, open for a fault, and a short
looks clear. **The end-of-line setting (section [706] option 2) applies to the
panel's zones as a whole**, so match the existing wiring; do not change it for
the gateway.

How the panel reacts to each resistance must be confirmed on a test zone.

### Panel settings to review

Report only; the owner or installer changes them.

| Setting | Why it matters |
|---|---|
| Tamper recognition, section [705] options [3] and [4] | Decides whether a fault is ignored, a trouble or an alarm, armed and disarmed |
| Force Zone, zone option [8] (**on by default**) | An open force zone is ignored at arming, so a failed or occupied gateway zone could be silently left out |
| Restrict arming on tamper, section [703] option [6] (off by default) | Whether the system may arm with a failed zone |
| Zone timer (guide: default 600 ms) | The gateway should hold "occupied" for at least 1 s |
| Zone definition and auto zone shutdown | Behaviour on repeated false triggers |

### Failure behaviour

- Use normally open solid-state relays (PhotoMOS) that are closed only while
  healthy. Power loss, reset and start-up then open the FAULT contact.
- A separate hardware watchdog should remove relay drive if the firmware hangs,
  so that "clear" cannot stay latched.
- No data, a rejected message, or a sensor reported `unavailable` means fault,
  never clear.
- A relay that fails closed is not detected by the gateway. Walk-test
  periodically.
- Keep the contacts floating: no connection between gateway ground and panel.
- Back up the gateway, network switch and access point with a battery.
  Otherwise a mains failure faults every zone while the panel keeps running.
- If the gateway is powered from the panel, budget its current first. A
  separate backed-up supply is preferred.

### Capacity

Each logical zone uses one panel zone and two relay outputs. Free inputs are
limited by the 5 on-board inputs, expanders (8 each, up to 3) and the 32 zone
total. Leave ATZ doubling out of the first version.

## Room controller interface (proposal, not implemented)

A separate firmware module, **disabled by default**. Radar processing must not
wait for it. It needs no broker and no internet.

| Item | Proposal |
|---|---|
| Transport | UDP to the gateway's local address |
| Sent | On every change, and a heartbeat every 1 s |
| Header | Protocol version, controller id, boot id, sequence number, uptime |
| Per zone | Configurable logical zone id; presence `clear`, `occupied` or `unavailable`; motion `true`, `false` or unknown |
| Faults | Radar offline, configuration invalid |
| Alarm state | Reserved field; the controller has no alarm logic today |
| Authentication | HMAC-SHA256 with a key per controller; old boot ids and repeated sequence numbers rejected; keys never shown by logs or the web API |
| Gateway timeout | 5 s without a valid message gives a fault (configurable) |

The timeout is a starting value. In the S3 tests (see
[RELIABILITY.md](RELIABILITY.md)) single requests occasionally took 1-3 s, and
a restart interrupts service for several seconds, which should show as a fault.
UDP delivery itself has not been measured.

## Limits to accept before building

- The radar modules are not certified intrusion detectors, give no pet immunity
  and no human classification. A fixed object has already appeared as a target
  in testing. Use these zones as an addition to certified detectors, not a
  replacement.
- Anyone who can jam or disrupt the network can force faults. With signed
  messages they should not be able to force "clear".
- Tell the monitoring company and insurer before connecting to a monitored
  system, and have the panel wiring done by a qualified person.

## Test plan

1. **Simulated panel:** gateway on the bench, a multimeter reading each loop
   resistance, messages from a PC script. Pull power, reset, hang the firmware,
   cut the network, replay old messages. Every case must read as fault.
2. **Panel survey, read only:** model and firmware, free zones, settings above,
   and measured voltage on an unused zone input.
3. **One test zone**, only with the owner's approval: siren and reporting
   considered, then clear, occupied, fault and short checked on the keypad.
4. **Parallel run** beside an existing detector before relying on any zone.

## Needed from the owner

1. MG5050 firmware and board version.
2. Zones in use, free inputs and any expanders.
3. Current end-of-line, ATZ and tamper settings.
4. What the existing Arduino Ethernet gateway does, and how PAI connects
   (serial or IP150).
5. Is the system monitored?
6. Should a gateway fault while armed raise an alarm or only a trouble?
7. How many rooms or zones are wanted?

## Sources

- [MGSP Installation Guide](https://store.tremtech.com/content/12379/MGSP_Installation_Guide_Rev_16.pdf)
- [MG5050 "What's New" wiring sheet](https://cdn.shopify.com/s/files/1/0269/1088/3897/files/MG5050.pdf)
- [PRT3 C-Bus Programming Instructions](https://www.paradox.ee/wp-content/uploads/2024/02/CBUS.pdf)
- [Paradox module page](https://www.paradox.com/Products/default.asp?CATID=7&SUBCATID=75&PRD=234)
- [PAI](https://github.com/ParadoxAlarmInterface/pai) and its
  [connection methods](https://github.com/ParadoxAlarmInterface/pai/wiki/Connection-methods)
- [DCTXP2 installation sheet](https://cdn.shopify.com/s/files/1/0047/9510/5391/files/PDX-DCTXP2_Installation_Guide.pdf)

Manual copies on reseller sites may not be the latest. Check them against the
documents for your panel version.
