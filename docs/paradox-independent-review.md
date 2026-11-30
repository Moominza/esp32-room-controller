# Paradox integration: independent engineering assessment

Date: 2026-11-30. Status: desk review and proposed architecture; no integration
firmware implemented, electrical measurements made, or panel connections changed.
This review supersedes the decision language in [the initial investigation](paradox-integration.md).
The initial report remains as historical research, not an implementation specification.

## 1. Decision and existing installation

**Continue the serial investigation first, but do not add a second serial
client. No supported MG5050 external-zone serial command has been established.**
Absence from PAI does not establish absence from the panel. The next serial
gate is authoritative model-specific documentation or a manufacturer response,
not experimentation on the operational panel.

Owner-reported installation (not independently measured):

| Component | Configuration |
|---|---|
| Gateway | Leonardo ATmega32U4, W5100 shield, custom firmware v0.4.0; source location unconfirmed |
| Transport | 192.168.0.160:10001 raw serial TCP; management :10002; 9600 baud, serial encryption disabled |
| PAI | IP connection, bare transport enabled, to gateway :10001; no physical IP150 |
| BabyWare | IP/static connection to the Home Assistant host :10000, served by PAI's IP interface |
| Panel | Reported MG5050, firmware 7.1 build -1; physical label/revision unconfirmed |
| Inputs | Five onboard; 1 tamper, 2 panic, 3–5 unused; EOL enabled, ATZ disabled; no expanders |

The topology is `panel ↔ Leonardo ↔ PAI ↔ BabyWare`. Preserve all four.
Do not probe either gateway port or acquire a panel session during this review.
Treat model/version identification as unresolved: the manufacturer's Rev 16
guide covers MG5050 v4.90 and MG5050E v7.14. A software-reported version is
insufficient to select a different model's electrical or programming guide. [S1]

If serial support is not substantiated, a genuine zone-input path is the most
defensible implementation. The three reported unused onboard inputs may permit
a first installation without a ZX8. Use a genuine compatible ZX8 when capacity
requires it. An independently designed bus participant remains research, with
no demonstrated compatibility and no operational deployment recommendation.

## 2. Evidence matrix

Classification: **documented** = manufacturer describes the capability;
**source-confirmed** = inspected software implements it; **not established** =
insufficient evidence; **out of scope** = excluded by project constraints.
"Unsupported" below means no applicable published support was established;
it does not mean physically impossible.

| ID | Question | Evidence and limits | Assessment / next proof |
|---|---|---|---|
| E1 | What is the panel serial connector for? | MGSP guide identifies serial use for IP/PCS and firmware service; 307USB explicitly supports MG5000/MG5050 and BabyWare. [S1,S2] | Documented service/communication path; not a published arbitrary detector-input API. |
| E2 | Does PAI set MG zone open/closed? | Inspected `ZONE_ACTIONS`, `control_zones()` and action parsers at pinned commit. Only bypass/clear-bypass actions; panel action toggles bypass. [S3] | Source-confirmed absence in this implementation. Does not rule out a different panel API. |
| E3 | Does IP150 emulation add detector inputs? | PAI authenticates an IP client and forwards serial payloads under its request lock. [S4] Owner confirms BabyWare works through it. | Emulation alone supplies transport, not a new panel zone source. No supported input command established. |
| E4 | Does BabyWare prove serial programming exceeds PAI's API? | MGSP programming section and 307USB instructions support manufacturer software programming; BabyWare release notes describe monitoring/diagnostic features. [S1,S2,S5] | Yes, PAI's high-level control list is not a complete description of legitimate programming functions. Programming a zone does not prove runtime state injection. |
| E5 | Can BabyWare create arbitrary MG bus modules? | No applicable documentation found. Bus scan in BabyWare 5.5.37 is explicitly EVOHD+ v1.10.022+; missing/tamper clearing in 5.6.68 is EVOHD+ v1.09.022+. [S5] | Not established for MG5050; do not generalize UI screenshots or another panel's diagnostics. |
| E6 | Does Paradox have a genuine integration interface? | PRT3 supports ASCII/C-Bus and virtual inputs; manufacturer describes EVO. BUS2SER is described as EVO bus-to-RS232. [S6,S7] | Documented interfaces exist. Neither establishes MG5050 compatibility. Request a model/firmware-specific compatibility statement. |
| E7 | Are virtual inputs just missing from PAI? | PAI's PRT3 encoder documents VO/VC as unimplemented; these belong to a separate PRT3 protocol/backend. [S8] | Missing software feature for that interface, not evidence of MG serial support. Implementing those strings would not establish panel compatibility. |
| E8 | Is a genuine wired expander supported? | Manufacturer ZX8 V6.0 sheet explicitly lists MG5000/MG5050 v2.0+, eight inputs, up to three units. [S9] | Documented for the stated family/version; verify actual panel and supplied module revision before purchase. |
| E9 | Is a custom bus device compatible? | ZX8 documentation describes installation, not a complete third-party bus protocol or conformance specification. [S9] | Electrical/protocol feasibility unresolved; no conclusive impossibility finding. |
| E10 | Can this Leonardo take the full gateway role? | ATmega32U4 has 32 KB flash, 2.5 KB SRAM, 1 KB EEPROM; existing firmware/source/resource margins unknown. [S10] | Not established. A small extension may fit; full authenticated multi-room web gateway needs a measured prototype on separate hardware. |
| E11 | Are serial/bus signal levels verified? | No measurements or board schematic for this installation. The initial report's categorical 5 V serial statement was not established here from a manufacturer electrical specification. | Unknown; never assume TTL, RS232, RS485 or direct ESP32 compatibility from connector names. |

Conclusive findings are limited to the inspected PAI implementation and stated
manufacturer compatibility scopes. There is no conclusive exclusion of every
possible MG firmware command. There is also no evidence sufficient to claim a
supported serial or custom-bus zone implementation.

## 3. Serial-first investigation and Leonardo reuse

BabyWare legitimately configures panel zone definitions/options, labels and
other supported parameters, and monitors states/events. For genuine expanders,
the ZX8 sheet specifies hardware jumper allocation for MG/SP; a software zone
record is not a replacement for the physical module. Exact available diagnostic
screens depend on panel and software version. Do not invoke locate, rescan,
reset, output tests, download-to-panel or firmware functions as a read-only survey.
An export already held by the owner is preferable to a new live session. [S1,S5,S9]

No manufacturer serial mechanism for presenting externally supervised detector
states on this exact installation has been identified. PRT3 is evidence that
Paradox supports virtual inputs on a specified interface/family; it is not a
command specification for the existing serial connector. BUS2SER is an
additional official interface to investigate with Paradox, also advertised for
EVO. Neither is an approved MG5050 purchase recommendation. [S6,S7]

Prepare these questions for the distributor/manufacturer; no message has been sent:

1. With the physical model/revision and firmware supplied, is there a supported
   serial API or approved module accepting external zone open, restore and
   fault states? Request document number, versions and a supported example.
2. Does any PRT3/BUS2SER variant support this panel specifically, including
   virtual input zone assignment and host-loss supervision, rather than just events?
3. What timeout, restart state and missing-host behaviour apply? Can an old
   clear state persist after host/network loss? How is that prevented?
4. What session ownership/coexistence rules preserve PAI and BabyWare?

Do not make another connection to :10001 to search for commands. Byte streams
from two clients cannot safely be interleaved merely by adding Ethernet sockets.
PAI already mediates BabyWare access; retain that ownership. The management port
is not an integration API until its source and specification establish one.

For Leonardo feasibility, first obtain the exact v0.4.0 source/build, dependency
versions, W5100 socket allocation, serial buffers, blocking paths and watchdog
policy. Review without modifying the installed gateway. Clone on a spare
Leonardo/W5100 with a simulated serial peer. Measure flash, stack high-water,
heap margin, UART overflow, TCP backpressure, reconnects and worst-case serial
service gaps while adding authentication and room load. AVR HMAC is possible in
principle; feasibility is a measured RAM/timing question, not a categorical CPU
exclusion. W5100 socket limits and SPI contention must be checked against its
actual driver/source before adding services.

Reusing the Leonardo for physical outputs is independent of finding a serial
zone command, but couples detection and PAI availability to one reset, power
domain and scheduler. Prefer preserving it as the transparent bridge. Use an
existing spare ESP32 plus Ethernet, or a service on an existing host with a
separate supervised output board, if the full feature set cannot fit with
verified margins. Do not claim either option validated yet. A host service
requires an independent output watchdog so a host freeze cannot retain clear.

## 4. Expansion bus: feasibility and isolated diagnostics

A genuine ZX8 is the supported bus endpoint in this proposal. Its sheet gives
12–16 V typical supply and 28 mA consumption, and shows RED/BLK/GRN/YEL bus
connections. These supply facts do not specify data thresholds or line drivers.
Compatible names/revisions such as ZX8SP/ZX82 must be checked against the exact
panel's compatibility table; do not treat their names as interchangeable. [S9]

An AVR can potentially capture slow signalling; an ESP32 offers more memory
and capture facilities. Neither establishes protocol timing compliance. ESP32
GPIOs are not a protected alarm-bus interface. A UART or an RS485 transceiver
must not be assumed suitable. Multi-wire direction, voltage, idle bias, edge
timing, addressing and collision behaviour must first be observed and documented.

**Proposed passive arrangement (not built):**

```text
spare panel -- normal four-wire harness -- genuine ZX8 + keypad
                     |
             receive-only protected taps
                     |
           isolated capture boundary -- logic analyser / PC
```

Use a separate spare panel, genuine module and keypad, fused/current-limited
approved supply, backup battery provision, enclosure and dummy resistor/contact
loads. Disconnect telephone, radio/cellular/IP reporting, siren and all building
wiring. The operational panel and Leonardo are not part of this setup.

First measure with appropriately rated high-impedance differential/isolated
scope probes. Avoid a grounded USB instrument creating a return path. Then
design protected receive-only taps: current-limiting impedance, rated input
protection, high-input-impedance comparators/buffers and galvanic isolation with
an isolated bus-side supply. Choose thresholds and protection from measured
extremes, not guesses. An ordinary optocoupler LED directly across a data line
can load it too heavily; isolation alone does not make a tap passive. No
transmit-capable pin or driver is connected to the bus. Measure tap loading,
capacitance and waveform changes before accepting captures.

Capture cold start, normal polling, input transitions, legitimate module loss,
recovery and bus power loss on this isolated rig. Use supported setup on the
spare panel only. Correlate captures with keypad/BabyWare indications and
repeatable timestamps. Check long-duration framing/CRC errors if identifiable,
missed polls, recovery time, voltage extremes and simultaneous genuine modules.
Preserve raw captures privately: they may contain identifiers or programming data.

| Risk | Required evidence on isolated bench |
|---|---|
| Electrical compatibility | Voltage/current/edge measurements; receiver loading and fault containment; no USB backfeed |
| Reliability | Repeatable decoding, bounded capture loss; load/cable tests using manufacturer limits |
| Supervision | Observed missing-ZX8/tamper response and measured delay under the selected settings |
| Power loss | Panel/ZX8/gateway/receiver supply removed separately; record displayed and logged results |
| Communication failure | Genuine-module harness interruptions on bench; restoration and restart behaviour |
| Genuine-hardware coexistence | Same results before/after passive tap, with multiple genuine modules/keypad |

These observations characterize genuine devices; they do not certify an emulator.
Do not implement module identity spoofing, undocumented bus transmissions,
security bypasses or traffic injection. A future custom active endpoint would
need a manufacturer-supported protocol/interface and a separate decision gate.
Passive reverse engineering cannot supply missing manufacturer support.

## 5. Physical fallback and hardware requirements

Start with reported free onboard inputs if confirmed suitable; otherwise use a
genuine ZX8. Keep existing tamper/panic wiring untouched. A genuine expander
supervises its panel connection, not the network sensor automatically. The
gateway must convert its own loss of validity into a distinct loop fault.

Candidate circuit, subject to exact manual and bench validation: series EOL
resistor plus a series healthy contact; alarm contact shunts a second resistor.
For a verified 1 kΩ/1 kΩ scheme, clear ≈1 kΩ, occupied ≈2 kΩ, unavailable=open;
cable short≈0 Ω. Use two normally open, energize-to-close paths per logical
zone, with hardware watchdog gating the healthy path. Do not infer the panel's
alarm/tamper response from resistance alone. EOL/tamper/force-arm policy and
zone timing must match the existing installation, without changing live settings.
Resistors belong at the supervised endpoint, not merely beside panel terminals.
The initial report's loop is a candidate, not a verified wiring instruction. [S1]

| Technology | Reliability / electrical behaviour | Consumption | Relative cost and supervision |
|---|---|---|---|
| Signal mechanical relay | Floating metallic contacts; select gold/low-level contacts for measured loop current; bounce, wear and stuck contacts possible | G5V-1 example: 150 mW coil, about 30 mA at 5 V per energized relay. Driver and flyback protection required. [S11] | Often low component cost, larger board/driver cost; coil drive is not proof of contact state |
| Reed relay | Sealed low-level contacts; long life depends on load, can stick, bounce or respond to magnetic fields. [S12] | Part-dependent; select coil resistance/temperature margin, no universal saving over mechanical | Usually medium cost; compact and isolated, still needs driver; same stuck-contact supervision gap |
| PhotoMOS, Form A | No contact bounce/wear; finite on-resistance, off-leakage and capacitance; semiconductor short failure possible | AQY212S example recommended LED drive starts at 5 mA. Two paths for eight zones can require 80 mA of LED drive when all closed. [S13] | Often medium/higher unit cost, simpler assembly; LED current is not proof that output opened |

Recommendation: prototype PhotoMOS and one low-level signal-relay channel.
AQY212S manufacturer's example limits include 2.5 Ω maximum on-resistance and
1 µA maximum off-leakage; verify complete part/package ratings against measured
loop thresholds, temperature and transient requirements. These figures do not
prove compatibility with this panel. Avoid latching contacts retaining clear
after power loss and anonymous mains-relay boards of unknown low-current behaviour. [S13]

All three need periodic proof tests. Independent isolated loop readback can
detect some driver/contact faults; firmware commanding a state is not readback.
A stuck alarm shunt can mask occupancy while the healthy contact remains closed.
A watchdog only helps faults that actually remove its permission; it cannot
prove detector accuracy or catch every welded/shorted output.

Hardware list, quantities for N physical zones:

- Existing inputs or `ceil(N/8)` compatible genuine ZX8 units, within actual
  panel allocation/total capacity; account separately for any shared trouble zone.
- Gateway platform after resource review; Ethernet preferred at the centre,
  rooms may retain Wi-Fi. No replacement Leonardo required for initial research.
- 2N isolated switching channels plus drivers, measured-value EOL/alarm
  resistors, terminal blocks, protected enclosure and enclosure tamper.
- Independent watchdog/brownout circuit with default-off output enable;
  optional independent isolated loop sensing and local service indicators.
- Properly rated backed-up supply/DC converter, fusing and wiring; include
  gateway, room nodes, access points and switch in outage calculations.
- Bench: spare panel/keypad/ZX8, dummy loops, meter, isolated/differential scope
  and analyser, receive-only protected tap. No active experimental bus adapter.

No supplier quotations or stock verification were obtained. Cost rankings are
engineering estimates; compare landed South African quotes for complete boards,
power/backup and enclosure, not just relay prices. Panel supply capacity must
be calculated from installed loads and battery autonomy before drawing power.

## 6. Common gateway architecture (design, not implemented)

```text
room radar task -> bounded snapshot -> optional publisher
                                         |
                               authenticated messages
                                         v
Ingress -> Auth/session gate -> Controller registry -> Freshness/sensor health
                                                        |
Configuration store -> Zone mapping -> Delay/hold engine -> Zone assessment
                                                        |
                              OutputBackend <-----------+
                              /
                       Simulation     isolated contacts (later)

Event log + read-only diagnostics consume snapshots; configuration API validates
changes. Existing Leonardo/PAI/BabyWare remain a separate communication path.
```

Put deterministic state/rule/timer code in a new Arduino-free `lib/zone_gateway`;
keep room sensing drivers in their existing modules. Reuse `Presence` semantics
and capability checks from `room_core`, not its fixed four-sensor array as a
network identity scheme. Platform adapters own crypto, sockets, NVS, HTTP and
GPIO. No implementation dependency is selected until its source/API and pinned
version are reviewed.

| Module | Contract |
|---|---|
| ControllerRegistry | Provisioned unique controller IDs and per-device key references; bounded controller/sensor/zone limits; no unauthenticated auto-enrolment |
| MessageVerifier | Versioned, length-bounded canonical encoding; HMAC-SHA256 over identity, gateway session challenge, boot ID, sequence and complete payload; constant-time tag check |
| SessionManager | Fresh unpredictable gateway challenge after each gateway restart; authenticated controller session binding; reject old/duplicate sequence and prior sessions; no clock-based replay assumption |
| HealthSupervisor | Separate network heartbeat age and radar sample age; valid heartbeat with stale radar remains unavailable; local monotonic deadlines |
| ZoneMapper | Stable logical IDs mapped explicitly to required controller/sensor/room-region IDs and physical outputs; reject duplicate outputs, missing members, unsupported geometry and empty zones |
| ZoneEngine | Deterministic clear/occupied/unavailable plus separate health and reason; configurable onset delay, minimum occupied hold, clear debounce and recovery qualification |
| ConfigStore | Versioned schema, validation, atomic replacement, last-known-good recovery; never persist a prior clear state as live; secrets excluded from exports/logs |
| OutputBackend | `apply(zone assessment)`, status, capability and optional readback; simulated backend default; physical backend unavailable unless explicitly commissioned |
| EventJournal | Bounded ring and wear-limited persistent event pages; transitions/reasons, sequence, boot ID, monotonic time, optional labelled wall time; export and overflow counter |
| Diagnostics | Authentication failures, rejected replay count, heartbeat/sample age, pending timers, mapping, desired output and independently observed state where available |

Use authenticated UDP state snapshots initially to avoid occupying the Leonardo
TCP bridge or introducing MQTT. Proposal: change messages plus 1 s heartbeat,
5 s initial network timeout, separately bounded radar sample age. These are
test parameters, not measured delivery guarantees. Retransmit complete state
in heartbeats; limit packet size below fragmentation, bound queues and rate-limit
per device so flooding cannot starve deadlines. Authenticate acknowledgements
if used; the controller must never wait for them in its radar task.

A random controller boot ID alone is insufficient replay protection after a
gateway restart. The challenge exchange must bind all subsequent messages to
the new gateway session. Retain a high-water sequence within that session and
require a fresh authenticated handshake for controller reboot. Do not change
session on an unauthenticated packet or reset freshness on rejected traffic.
Freshly authenticated but delayed samples must also be bounded: carry sample
age, require regularly renewed challenges/short session leases, and test
recorded-message delay attacks. HMAC authenticates; it does not encrypt or
provide availability. Key compromise permits false reports from that device.

Zone evaluation rules:

1. Startup, invalid configuration, unknown member, offline radar or expired
   authenticated heartbeat/sample -> unavailable immediately at the applicable
   deadline. Fault propagation bypasses occupancy delay and hold timers.
2. For an OR zone, any qualified occupied member establishes occupancy.
   Clear requires every required member fresh and clear. Unknown members keep
   a separate unhealthy flag even if another member is occupied; physical fault
   signalling takes priority. Do not silently discard failed members.
3. Continuous occupied input for onset delay D asserts occupied; clear resets a
   pending onset. Once asserted, hold for H and require clear debounce before
   restoration. Unavailability cancels pending clear; recovery starts with new
   fresh samples and a configurable qualification interval. Use rollover-safe
   monotonic timing. Bound D/H against the required detection latency.
4. Output has separate `alarmDemand` and `healthy` values. A physical backend
   maps unhealthy to fault regardless of the last alarmDemand. Simulated
   backend records both so tests cannot hide an outage behind a boolean.

Expose proposed `GET /api/gateway/status`, `/events`, `/controllers`, `/zones`
and diagnostics; authenticated configuration changes use `requireChange()` in
the existing WebServer pattern. Return null/unknown for missing observations,
age and reason alongside state; label commanded versus measured outputs.
Use local external script/style assets under the existing CSP. HMAC secrets and
stored passwords are write-only. Management transport needs protected local
access or a reviewed TLS terminator; the existing digest HTTP UI is not an
authenticated room-message channel. Define credential rotation and revocation.

Publisher work occurs on the network side with bounded snapshot copies;
radar updates never wait for transport, authentication or web requests.
Enable publishing explicitly per room only after regression checks. Keep
simulated/physical backends in a separate gateway build target so normal room
firmware cannot accidentally activate alarm wiring.

## 7. Phased plan and acceptance gates

| Phase | Deliverable | Exit evidence |
|---|---|---|
| R0 — this milestone | Independent review, evidence matrix and architecture | Source inspection and repository regression; no hardware claims |
| R1 — serial evidence | Physical label confirmed by owner; existing exports, v0.4.0 source and applicable official API/compatibility response | Explicit decision: supported external inputs plus supervision/coexistence, or serial path remains unestablished and hardware route selected |
| R2 — software simulation | Portable registry/rules, authenticated protocol/session design, simulated backend, config/journal and diagnostics | Automated fault/replay/timing tests; all outputs simulated; no installed-gateway changes |
| R3 — isolated bench | Spare gateway load tests; optional receive-only bus capture; one isolated loop output prototype | Measured electrical margins, power-loss/watchdog behaviour, genuine module supervision and repeatable logs |
| R4 — deployment proposal | Exact BOM, wiring, current budget, zone allocation, response policy and rollback | Owner/installer reviews concrete results; separate approval before live wiring, setting changes or gateway replacement |
| R5 — supplementary pilot | Initially one available input, or approved genuine ZX8, beside existing detectors | Walk/multiple-person tests; failure proof tests; PAI/BabyWare regression; restoration and monitored-system handling verified |

R2 automated tests must cover multiple rooms, capability/mapping validation,
every clear/occupied/unavailable transition, stale radar with healthy network,
loss/reorder/duplication/corruption, forged tags, controller and gateway restarts,
replay across sessions, delayed valid packets, key rotation, floods, timer wrap,
config power interruption and event-ring overflow. Assert fault deadlines and
that stale state never produces healthy clear. Simulation tests protocol and
logic; they cannot prove electrical compatibility or panel response.

Keep GitHub CI native tests and both ESP32 builds. Add protocol/rule tests when
R2 is implemented, pin new dependencies after API review, and update roadmap
and changelog/commit at each completed milestone. Hardware fault campaigns
must separately remove room power, AP/switch power, gateway power and output
power, freeze the gateway, interrupt links and test stuck-output detection.
Record observed panel behaviour and recovery delay, not just requested output.

Open decisions: actual panel identity, gateway source, desired room/zone count,
required maximum latency, fault response armed/disarmed, monitoring arrangement,
and accepted backup autonomy. No existing tamper/panic zone can be repurposed.
These radar zones remain supplementary; no pet immunity, species recognition
or detector certification is established.

## Sources and reproducibility

Repository validation for this documentation milestone: 80/80 native tests
passed; `esp32dev` and `esp32s3` builds passed with no compiler warnings emitted.
Native tests required adding the already-installed WinLibs compiler directory
to the command's PATH. No web assets or firmware source changed; no hardware
or live web checks were run. The proposed gateway itself remains unimplemented
and is not covered by these existing regression results.

Accessed 2026-11-30. Manufacturer-authored manuals on mirrors are identified;
the original official MGSP PDF was also located. Unsupported search snippets
and reseller compatibility claims were not used as proof.

- **S1:** [Paradox MGSP Installation Guide Rev 16](https://www.paradox.com/Firmware/MGSP_Installation_Guide_Rev_16.pdf), model cover, PCB layout, zone wiring/programming and BabyWare sections. Same title initially reviewed on Tremtech mirror. Applicable board/version remains unconfirmed.
- **S2:** [Paradox 307USB instructions, EI09](https://www.paradox.com/Downloader?ID=8511), compatibility and BabyWare connection setup. Documents service connection, not detector-state API.
- **S3:** [PAI Spectra/Magellan panel implementation](https://github.com/ParadoxAlarmInterface/pai/blob/0f07579ed7f3f5683df3b957a918475a7ff6bcf5/paradox/hardware/spectra_magellan/panel.py), `ZONE_ACTIONS` and `control_zones()`; action parser inspected in same tree. Public source cloned to a temporary directory, not the working repository.
- **S4:** [PAI IP client handler](https://github.com/ParadoxAlarmInterface/pai/blob/0f07579ed7f3f5683df3b957a918475a7ff6bcf5/paradox/interfaces/ip_interface/client_connection.py), authentication and `_handle_passthrough()`.
- **S5:** [Paradox BabyWare release notes](https://www.paradox.com/Download/Babyware.asp), 5.5.26, 5.5.37 and 5.6.68. Feature scope is explicitly model/version-dependent; installed BabyWare version unknown.
- **S6:** [Paradox special modules catalogue](https://www.paradox.com/Products/CAT_DIGIPLEX/SpecialModules.asp?CATID=7&Lng=2&SUBCATID=75), PRT3 and BUS2SER descriptions, both EVO-oriented.
- **S7:** [Paradox PRT3 C-Bus instructions](https://paradox.ee/wp-content/uploads/2024/02/CBUS.pdf), manufacturer document on regional mirror; supported family and virtual-input configuration. Does not establish MG support or validate an MG serial command.
- **S8:** [PAI PRT3 encoder](https://github.com/ParadoxAlarmInterface/pai/blob/0f07579ed7f3f5683df3b957a918475a7ff6bcf5/paradox/hardware/prt3/encoder.py), documented but unimplemented virtual-input commands; separate backend from S3.
- **S9:** [Paradox ZX8 V6.0, EI04, June 2014](https://paradox.ee/wp-content/uploads/2024/02/ZX8_paigaldusjuhend.pdf), manufacturer document on regional mirror; specifications, connections and MG/SP jumper allocation.
- **S10:** [Arduino Leonardo specifications](https://store.arduino.cc/products/arduino-leonardo-with-headers), ATmega32U4 resources. Does not identify custom W5100 shield or firmware resource use.
- **S11:** [Omron G5V-1 manufacturer page](https://components.omron.com/us-en/products/relays/G5V-1), signal relay and coil power example.
- **S12:** [Pickering reed-relay specification guidance](https://www.pickeringrelay.com/understanding-reed-relay-specifications/), coil and operating margins; [manufacturer help](https://www.pickeringrelay.com/help/), load-dependent life.
- **S13:** [Panasonic PhotoMOS GU 1 Form A catalogue](https://mediap.industry.panasonic.eu/assets/imported/industrial.panasonic.com/ac/cdn/e/control/relay/photomos/catalog/semi_eng_gu1a_aqy21_s.pdf), AQY212S electrical characteristics and recommended LED current. Candidate component only.
