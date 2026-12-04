# Changelog

Versions follow [Semantic Versioning](https://semver.org/).

## [Unreleased]

### Added

- Upgrade guide, the key-free copy of the gateway firmware used for the upgrade
  (`gateway-upgrade/`), and an MIT licence.

### Verified

- BabyWare 5.6.68 connects through PAI after the upgrade; the owner reports the
  programming intact.
- PAI connects to the upgraded panel and reads status as firmware 7.16 (owner's
  log). Arming and disarming through it were not exercised.

### Fixed

- Upgrade adapter: InField writes the whole 0x0E2A block back, so only bytes 4..6
  may differ from the block just read (the first live attempt stopped here, before
  any write). After format, block size, block order and retry limits no longer
  refuse InField's frames.

### Added

- Real MG5050 upgraded to 7.16.000 / RF 3.50.030 through the adapter and the
  Leonardo gateway at 57143 baud. Alarm functions are not yet verified.
- Upgrade adapter `--recovery` for an erased panel and `--transfer-rates`.
- Read-only live run of the upgrade adapter on the real panel: InField logged in
  and read the flag block; the first write was refused. Nothing was written.
- `scripts/check_panel_id.py`: checks a hidden-typed Panel ID against the
  panel's start reply without logging in; reports a 0/A difference.
- Fake gateway `--panel-id` for a made-up Panel ID.
- Simulator serves parallel connections and can explore other block reads, to
  map InField's upgrade start. Reached the upgrade connection's login and a read
  at 0x0E2A. No panel involved; upgrading is not implemented.
- Simulator only: with 0x0E2A answered, InField next sent serial command 0x60
  (blocked). Probably a panel memory write; not verified.
- Simulator `--ack-writes`: logs the 0x60 address field (never data) and returns
  a guessed acknowledgement, to see what InField sends next. One run: 0x60 went
  to the just-read 0x0E2A, then InField sent 0x70 (blocked) and stayed on
  "Connecting". The simulator now leaves that 0x70 unanswered and waits.
- Simulator: unanswered, InField repeats 0x70 (bytes 1..3 = 00 05 00) and stays
  on "Connecting". Upgrade mapping stopped there.
- Resumed offline: simulator `--answer-close` sends a guessed class-7 reply to
  0x70, and two tracer probes watch the library code that builds that frame.
  One run: InField stopped repeating 0x70 but sent nothing further; neither
  library probe fired.
- Tracer keeps its ready report with more than 16 probes.
- Repeat with monitoring alive: same silence after the answered 0x70.
- Tracer records callers of InField's IP connection methods, to find the code
  that drives the upgrade.
- Found InField's upgrade driver: its first stage writes 3 bytes into the panel
  (command 0x60) and closes (0x70). Added probes for its step results.
- Simulator run: first stage reported success, then InField ended the task
  without entering any area to format or program.
- Added probes for InField's part/area choice and a simulator `--rf-version`.
- Run: three parts chosen, but no area was programmed; probably no matching
  firmware data for the simulated panel. Fixed the simulated version encoding.
- Added probes for InField's firmware file lookup. Run: it searched with a zero
  version and found no file. Simulator `--boot-version` added.
- Simulator run with the bootloader version: InField passed Validate and sent
  bootloader command 0xA5 to format; blocked, ending in Error Code 4.
- Read InField's bootloader commands offline (format to exit). Simulator
  `--ack-bootloader` answers them with guessed replies and discards firmware
  data. First run: format, initialise and format check succeeded; the rate
  request 0x83 (57600) was refused and is now echoed by the simulator.
- Simulator run: InField reported success for both firmware parts (484 blocks
  each), then stopped at the next part on a repeated start handshake, which
  the simulator now allows. Live limits unchanged.
- Simulator run to the end of InField's upgrade task (`END`), 968 blocks over
  two firmware parts; InField showed "Transfer completed successfully!".
  Not tried against the panel.
- Added `scripts/infield_upgrade_proxy.py` (writes and format opt-in) and a fake
  gateway and panel to rehearse it; tested over loopback only. See
  `docs/infield-upgrade-adapter.md`.
- Rehearsal: real InField ran its upgrade to the end through the adapter against
  the fake gateway (968 blocks). Nothing sent to the gateway or panel.
- Added `scripts/gateway_loopback_test.py`, a jumper loopback carry test.
- Carry test on the real Leonardo, panel wires removed: the script run failed on
  one 519-byte block not back within 1 s; a timed rerun with a 10 s wait returned
  all 1968 blocks intact, three delayed 1.2 to 2.1 s. No bytes lost in either.
  The adapter now logs InField's block wait and slow replies; the fake gateway
  gained `--stall` to delay block replies.
- Delay rehearsal with real InField and the fake gateway: it completed, resending
  each of three blocks whose replies exceeded its 2 s wait, after about 30 s.
  The adapter now waits up to 10 s for a block reply.
- Second delay rehearsal: real InField accepted replies held 2.5 to 6 s without
  a resend, recovered from a 12 s one with a single resend, and reported
  success. Fake gateway and panel only.

- Live: with the connection held, real InField logged in to the panel and read
  status for about 34 s (102 reads), then disconnected; the adapter released the
  panel 3 s after FF. One short session; firmware transfer untouched.

- Added opt-in `--hold-after-record` to the live adapter for one owner-approved
  trial: at most 60 s or 300 reads after the record reply, release 3 s after FF
  without a read, and stop after the login session. 58 host tests pass; live
  result pending.

- Held simulator session ran about 267 s (1,065 reads) and InField disconnected
  without an error, sending only FF and then falling silent. Simulator-only read
  and message limits raised for this; its log is now written as the session
  runs.

- Added simulator-only InField runtime tracing (`scripts/infield_trace.py`) and
  a `--hold-after-record` simulator experiment. InField accepts the synthetic
  record; EC 82 there came from the connection closing on FF. With it held,
  InField logged in and polled until the simulator's 32-read limit. Live
  adapter default unchanged; nothing verified on the panel.

- Prepared an opt-in passive event quiet gate before the single inventory read:
  75 ms receive gap, 500 ms total and 256 byte caps; unexpected, partial or
  malformed traffic stops the attempt. No extra commands or retries. Host
  simulation passes; the next single live result remains pending.

- Final batch trial authenticated with genuine InField source 2, unchanged from
  baseline. First block read timed out after one valid live event; record query
  not reached. Stopped listener, verified gateway idle9600 and marked batch
  exhausted. No source-ID fix or transport-fault cause is claimed.

- Prepared opt-in preservation of InField's recognized WinLoad source 1-4 in
  normal filtered login and bounded block reads. Password bytes remain unchanged;
  unknown metadata stays discarded, read targets/budgets unchanged. Forty-nine
  host tests pass. Final approved live experiment and EC-82 outcome pending.

- Bounded live attempt 2 verified distinct CPU identification: InField now shows
  Main 7.01.012 / RF 3.21.001 and bootloader 2.06.002. Real login and reads
  completed, but EC 82 persists; record77ms / received37 / buffered0. Listener
  stopped and gateway idle9600 verified; one approved live attempt remains.

- Manufacturer CPUIdentifyMessage evidence disproves substituting panel `72 00`
  for InField's `72 01` query. Removed translation; added encrypted single-use
  unchanged forwarding opt-in with no retry/substitution on missing response.
  Simulator uses distinct fictional CPU/panel versions; 47 host tests pass.
  Actual application/hardware validation and EC-82 resolution remain pending.

- Withdrew the experimental FF acknowledgement after actual simulator login/read
  progressed but the owner reported EC 74. The low-level result parser alone
  did not establish full response compatibility. FF remains blocked; F4 fix
  retained. Forty-four host tests pass; both remaining live attempts preserved.

- Source-backed local FF disconnect completion: after F4, accept only an encrypted
  request matching the current 16-byte session key, acknowledge encrypted 00 and
  close locally. No panel command or budget reset. Forty-four host tests pass;
  software-only application verification pending, EC-82 causation unconfirmed.

- Bounded batch attempt 1 measured a real record reply in 93 ms (37 received
  bytes, zero process-buffered bytes); InField disconnected 250 ms after relay.
  Listener stopped, gateway idle at 9600 verified; two batch attempts remain.
  The failed application check remains unidentified; no timeout workaround claimed.

- Owner-authorized bounded batch capped at three manual live login/two-read
  attempts, with stop conditions and unchanged privacy/read limits. Added record
  exchange timing and counts of already received/buffered bytes without draining
  or exposing data. Forty-three host tests pass; first batch trial pending.

- Offline record-path assessment distinguishes fixed and variable serializers,
  checksum checks and application response handlers without assuming an active
  call stack. No EC-82 fix or expanded read/relay is claimed; no live test ran.

- Corrected-F4 live trial authenticated and returned both real replies, including
  type-8 status 2 / number 0 / count 0; owner still reported EC 82. Consumed the
  single allowance, stopped the listener and verified gateway idle at 9600.
  Record semantics and full InField compatibility remain unresolved.

- Actual InField reached both synthetic record variants; status 0 and 2 with
  identical empty bodies both produced EC 82. Stopped the simulator and recorded
  the comparison's limits. Corrected F4 acknowledgement still awaits a newly
  authorized bounded live-read trial; gateway verified idle at 9600.

- Actual InField now reaches fictional product login and both reads in the
  isolated simulator after the F4 acknowledgement correction. Owner reports
  EC 82 rather than EC 74 after the synthetic status-2/count-0 record. Prepared
  an otherwise identical status-0 comparison; outcome pending. No live panel used.

- Permit an explicitly selected one-hour software-only simulator window. The
  previous F4-corrected listener expired without any client request, so that
  attempt did not validate or disprove the acknowledgement correction.

- Exact EC-74 screenshot narrowed the error to an unsupported IP/PCS response.
  Manufacturer F4 parser accepts payload 01; corrected our incompatible 00
  acknowledgement and verified the encrypted reply plus disconnect cleanup in
  host tests. Actual InField confirmation remains pending; no live read ran.

- Corrected a simulator discovery-path mismatch: identification now models the
  observed panel's silence at higher selected rates and response after fallback
  to 9600, instead of answering at every rate. Forty-two host tests pass. The
  operational gateway/adapter is unchanged; EC-74 causation remains unverified.

- First simulator EC-74 report occurred before any record query; the proposed
  status comparison was not reached. Screen inspection exposed inconsistent
  synthetic build bytes (018 versus intended 012); corrected the fixture and
  added a regression. Forty-one host tests pass; actual application retest pending.

- Software-only InField simulator modes compare synthetic record status 0 and 2
  with identical zero-filled bodies and count 0. Backend connections remain
  forbidden in every mode; default record forwarding remains blocked. Forty
  host tests pass. Actual InField UI comparison has not yet been performed.

- Owner confirmed EC 74 with firmware selection empty. Corrected the offline
  interpretation of manufacturer record-handler checks: they validate checksum,
  rather than establish status-nibble semantics. No additional live test ran.

- Additional owner-approved live trial captured record control status 2, type 8,
  number 0 and count field 0 after successful authentication/block-0000 read.
  F4 immediately released the panel stream; UART 9600/raw-client 0 verified.
  Reply semantics and application stability remain unconfirmed; trial consumed.

- Offline InField access-violation investigation located the reported invalid
  destination write; the failing caller and error-74 meaning remain unconfirmed.
  F4 now releases the adapter's panel stream and invalidates panel authentication
  immediately. Record diagnostics expose only validated control fields, never
  opaque contents. Thirty-eight host tests, 94 native tests and ESP32 build pass;
  no additional live reads, firmware changes or upgrades were performed.

- Read trial 2 logged in but received only 64 bytes including a valid live event
  while awaiting block-0000; the record query was not reached. Added an optional
  Windows per-socket ACK-frequency experiment, validated on loopback and guarded
  to stop before panel I/O if rejected. No global settings or firmware changes.
  Trial 3 subsequently returned both bounded replies before InField error 74;
  full inventory/stability remains unconfirmed. All three trials are consumed.
  Thirty-five host tests, 94 native tests and the ESP32 build pass.

- First trial under the owner's three-trial read allowance received a valid
  C-class panel frame, but the literal-C0 matcher rejected it. Corrected the
  command mask against manufacturer decoder evidence, retained strict read
  controls and rejected exact request echoes. Added header-only C-frame failure
  diagnostics. Thirty-two host tests, 94 native tests and the ESP32 build pass;
  corrected live trial 2 is pending, with one additional approved trial remaining.

- First approved live type-8 trial passed login/block-0000, then timed out without
  a matching record reply; panel support remains inconclusive. Added payload-free
  frame diagnostics, a ten-second deadline and a bounded first-reply record-number
  range. Requests are never resent. Thirty-one host tests pass; further live
  opaque-read trials await explicit owner authorization.

- Real InField against the isolated simulator generated C8 RecordUpload action
  3, type 8, start 0, count field 248. Manufacturer serializer/dispatcher inspection
  distinguishes it from write action 4 and upgrade-start subcommand 5; the full
  earlier live C8 request remains unverified. Prepared a disabled one-request,
  one-reply type-8 probe with strict controls and no payload logging. Thirty host
  tests pass. A new live block-0000/type-8 trial requires explicit owner approval.

- Approved InField block-0000 retry succeeded over a continuous raw stream;
  response validated and returned without content logging. The next C8 command
  was blocked. Added a separate software-only panel simulator with fictional
  fixtures and enforced backend-connection denial to inspect client requests
  without further panel access. Twenty-six host tests pass. Full InField device
  inventory and sustained session stability remain unverified.

- The approved single InField block-0000 read was attempted after successful
  panel login but produced no validated reply; no automatic retry followed.
  Replaced per-command raw reconnects with a persistent application-session
  stream, bounded framing/event handling and payload-free failure diagnostics.
  Twenty-four host tests pass; the exact first-read failure and live correction
  remain unverified. Further opaque block access needs renewed explicit approval.

- InField's next read is confirmed as address 0000 and remains blocked.
  Prepared a disabled, owner-approved-only single-block relay: authenticated
  panel session, encrypted local client, one read per process, validated reply,
  no content logging. The block's contents remain unverified; explicit approval
  is required under AGENTS.md's stored-password rule. Twenty-one host tests pass;
  no live inventory-block read has occurred.

- Real InField application authentication now succeeds through canonical PAI
  login translation. Its following opcode-50 read was blocked; inventory and
  complete InField stability remain unverified. Optional read forwarding is
  restricted to eight known RAM status blocks after authentication; arbitrary
  EEPROM, writes and resets remain blocked. Twenty host tests, 94 native tests
  and the ESP32 build passed.

- Optional canonical MG5050 application-login translation after real InField
  metadata also failed the narrow echo filter. Only the matched panel identity
  and unchanged PC-password bytes populate PAI's established login layout;
  extra metadata is discarded. Eighteen host tests pass. Live authentication
  and a completed InField session remain pending; no writes are enabled.

- Real InField MG5050 start handshake verified with original client source ID.
  Optional single-attempt application login checks panel identity and either
  PAI's form or the installed InField library's exact cached-reply form. No
  password login reached the panel in the initial filtered trials; the revised
  manufacturer form awaits live validation. Seventeen host tests pass, including
  failure/no-retry cases; output, reset and firmware traffic stays blocked.

- InField baud experiment: authenticated control and read-back of the original
  Leonardo UART, actual InField fallback to 9600, and verified session-end
  restoration. Narrow identification variant translation reaches Product Login;
  panel login/inventory and firmware transfer remain unverified and blocked.
  Fourteen host tests and a synthetic 300-second, 143-reply read-only soak passed.
  Opt-in, strictly validated MG5050 StartCommunication also passed a live
  synthetic round trip; no password authentication is forwarded.

- InField follow-up: real client authenticated and received checksum-valid panel
  identification through the filtered adapter, reaching Product Login. Its FA
  baud request was blocked; rate negotiation, full inventory and upgrades remain
  unverified. Temporary listeners stopped; original gateway retained at 9600.

- Identification-only host adapter for InField IP requests and the existing
  raw Leonardo tunnel. Exact payload filtering blocks reset, login and firmware
  writes. Six host tests added to CI. A synthetic client completed a live panel
  identification round trip; actual InField recognition remains unverified.

- Simulation-only supervised zone policy core with multiple sensor groups,
  onset and hold timers, latched stale observations and immediate unavailable
  state on member failure. Six native tests cover failure and recovery paths.
  No network publisher, physical output or panel emulation is installed.
- Dated Paradox test results record restored PAI 3.8.1 authentication with the
  MG/SP alternate zero encoding, retained original Leonardo firmware and the
  distinction between working communication and unestablished serial zone input.

- Original-sketch comparison recorded after the owner restored 0.4.0: management
  baseline and observation requests passed, but PAI received code lockout again.
  This narrows the investigation without proving the initial trigger or ruling
  out an earlier regression; automatic login retries remain stopped.

- Gateway 0.5.2 supports an explicit minimum-key-length build setting (default
  16, temporarily 4 at the owner's request). Panel/PAI credentials are separate;
  no credential values are committed. Helper and native authentication tests
  cover short keys under the explicit testing policy.
  Uploaded/byte-verified on the identified Leonardo; USB provisioning and key
  configuration persistence after restart passed. All 88 native tests, the
  Leonardo build and the required ESP32 build passed. After reinstallation,
  Ethernet management authentication passed (7/7 status requests); a raw client
  continued reconnecting, so panel/PAI regression remains unresolved.

- Leonardo Ethernet gateway 0.5.1: separate USB build, bounded USB/network
  diagnostics, EEPROM-provisioned management key, watchdog, project-local
  Ethernet send timeout patch and portable command/authentication tests.
  Preserves the single-client 9600-baud raw bridge; no panel zone injection,
  cloud/OTA update or web server. See [gateway notes](gateway/README.md).
  Hardware testing of the initial 0.5.0 image exposed a watchdog/USB-upload
  interaction; 0.5.1 corrects it. Physical recovery upload, a subsequent normal
  USB upload and EEPROM-key retention were verified on the identified board.
  Subsequent physical Ethernet tests verified link up, authenticated status and
  malformed/idle-client handling. Bidirectional bytes were observed, but the
  raw/PAI session cycles and BabyWare is disconnected; regression remains open.

- ESP32-S3 (16 MB) support and default build environment.
- LD2450 single/multi-target commands (`TRACK`, Calibration page) that report a
  mode only when the module confirms it; raw target slots, frame recording and
  command trace on a Radar Diagnostics page.
- Connection diagnostics with CSV export; dashboard states for slow, lost and
  radar unavailable, with the age of the data.
- Moving to a much stronger access point of the same network when the signal
  stays weak.
- Sign-in free Wi-Fi setup until the first successful connection; setup hotspot
  password `12345678`.
- Reliability, browser load and capture scripts.
- Research: [Paradox MG5050 integration](docs/paradox-integration.md).
- Independent [Paradox engineering review](docs/paradox-independent-review.md):
  serial evidence matrix, existing Leonardo/PAI/BabyWare topology, passive bus
  bench proposal, isolated-output comparison, modular gateway design and phased
  acceptance gates. Research only; no live alarm or firmware changes.

### Changed

- Page files are served compressed; replies that stall are abandoned.
- Wi-Fi power saving is off; the strongest access point is chosen at start.

### Fixed

- A weak link could truncate page files and block the web server.
- The browser load test measured hidden pages, which poll far less often.

### Known issues

- Multi-target tracking is not verified with a controlled two-person test.
- One task watchdog reset after saving Wi-Fi from the web page; cause unknown.

## [0.2.0-alpha] - 2026-11-30

### Added

- HLK-LD2450 driver: up to three targets with position, speed and distance.
- Selectable local sensor type (LD2450 or LD2410C).
- Common sensor model with capabilities and "unavailable" presence.
- Room plan, sensor mounting and four rectangular detection zones.
- Web dashboard adapted from the Barista Controller: Overview, Live Tracking,
  Presence Sensors, Calibration, Network, System Diagnostics.
- Wi-Fi manager with setup access point, captive portal, mDNS and scan.
- Web login with a per-device setup key; firmware update over Wi-Fi.
- Serial commands `SENSOR`, `ZONES`, `KEY` and `RAW`.
- `scripts/ota_upload.py` and physical hardware check scripts.

### Changed

- Radar commands are spaced 100 ms apart.
- The radar driver is split into a UART manager and per-model drivers.

### Fixed

- A silent connection (such as a spare browser connection) delayed all other
  web requests by about 5 s.
- An unauthenticated non-form `POST` to the firmware update route restarted the
  controller (found by a hardware check before release; the core web server
  calls upload callbacks for such bodies).

### Known issues

- The attached LD2450-compatible module does not answer the firmware version or
  tracking mode reads.
- USB upload to the development board needs the BOOT button.

## [0.1.0-alpha] - 2026-11-30 (not tagged)

- Project, LD2410C protocol library, serial console, native tests and CI.
- Serial line buffer lost the completed line on CR/LF (found by a test).

- Quiet-gate live trial: accepted panel login, one event consumed in 78 ms,
  successful block read and 77 ms record reply. InField then disconnected;
  stability remains unconfirmed. Listener stopped and gateway idle9600 verified.

- Owner confirmed EC 82 after the quiet-gate exchange. Validated reply framing
  and accepted login do not establish inventory success; live testing stopped.

- Extended EC-82 desk review with primary online sources and installed serializer/
  validator checks. Qualified conditional source-4 behavior; retained fixed
  37-byte scope. No evidence-backed wire fix found; next gate is software-only
  active-handler tracing, with live adapter stopped.
