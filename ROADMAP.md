# Roadmap

[x] done at the level stated, [ ] open.

## Bring-up (done)

- [x] Project, toolchain, CI, private repository
- [x] Board identified (ESP32-D0WD-V3, 4 MB), previous flash backed up
- [x] Upload and serial console on hardware
- [x] Moved to an ESP32-S3 (16 MB), previous flash backed up

## Phase 1 - LD2450 commissioning

- [x] LD2450 data driver; LD2410C driver retained
- [x] Selectable sensor type (verified on hardware)
- [x] Live X/Y, speed, distance, count observed on hardware (one target)
- [x] Dashboard ported from the Barista design
- [x] Top-down view, room size, mounting orientation
- [x] Four rectangular zones (verified against live data)
- [x] Communication diagnostics
- [x] Web login and firmware update over Wi-Fi
- [ ] Walk test: distance accuracy, left/right orientation, zone edges
- [ ] Two and three people on hardware (two-target frames seen, not controlled)
- [ ] LD2450 firmware version and tracking mode (module does not answer)
- [x] Setup access point and first-time Wi-Fi setup from a phone
- [x] Communication reliability on the S3: 48 minutes of load without a failed
      status request ([results](docs/RELIABILITY.md))
- [x] Dashboard recovers by itself after a controller restart
- [ ] Wi-Fi or router outage and recovery on hardware
- [ ] Task watchdog reset: reproduce and explain
- [ ] Physical sensor disconnect on hardware

## Phase 2 - Multi-sensor architecture

- [x] Common sensor model: id, name, room, model, transport, presence,
      communication status, last update, model data
- [x] Capability-driven interface
- [ ] Sensor registry holding several sensors with persistent registration
- [ ] LD2410C verified on hardware

## Phase 3 - Bluetooth sensors (after Phase 1 is validated)

- [ ] Confirm LD2410B/C Bluetooth service, authentication and frame format;
      check whether `ld2410::Link` can be reused
- [ ] Choose the BLE stack; check flash and RAM (application partition is 74 %
      full before Bluetooth, so the partition table will probably need changing)
- [ ] Scan, add, remove, name, reconnect, per-sensor diagnostics
- [ ] Store sensor passwords securely
- [ ] Reliability with three connected sensors alongside Wi-Fi

This is a custom BLE client gateway, not an ESPHome Bluetooth proxy.

## Phase 4 - Unified web interface

- [x] Overview, Live Tracking, Presence Sensors, Calibration, Network,
      System Diagnostics
- [ ] Bluetooth Devices page
- [ ] LD2410C setting changes with read-back verification
- [ ] Pet calibration recordings and CSV export

## Paradox integration (research, separate milestone)

- [x] Original-gateway baud control/read-back and actual InField fallback to
      9600; canonical identification replies and Product Login observed.
      Synthetic five-minute soak: 143 replies, six sessions, zero failures.
      [Evidence and limits](docs/infield-network-identification.md).
- [x] Source-backed, opt-in MG5050 StartCommunication shape filter; live
      synthetic handshake reply validated. Panel password login remains blocked.
- [x] Real InField StartCommunication round trip with source ID preserved;
      manufacturer login-form inspection and a host-tested single-attempt filter.
- [x] Validate actual application authentication using InField's supplied PC
      credential via canonical translation; prior raw-shape mismatches stayed blocked.
- [x] Host-tested canonical normal application-login translation, retaining only
      matched identity and opaque PC credential; extra client metadata discarded.
- [x] Live validation of canonical login. Source-backed inventory exchanges remain
      open; no reset/bootloader/firmware-write forwarding is enabled.
- [x] Actual canonical application login: real InField credentials accepted by
      MG5050, opcode-10 response checksum validated. No credential values logged.
- [x] Host-tested read filter for known RAM status blocks 8000..8007 only,
      requiring successful panel authentication and bounded read count.
- [x] Observe InField's next read address: 0000, blocked; panel login succeeds.
- [x] Prepare and host-test a disabled single opaque block-0000 read relay;
      owner approved one attempt; it failed to produce a validated reply.
- [x] Preserve one raw stream through application start/login/read; simulated
      fragmentation, events, noisy input and cleanup checks pass.
- [x] Owner-approved second block read succeeded with real InField on the
      continuous connection; the precise first-read failure remains unproven.
- [x] Block the next C8 operation; prepare software-only simulated panel and
      backend-denial tests for isolated client-header inspection.
- [x] Genuine InField simulator trial: C8 action 3, type 8, start 0, count 248;
      manufacturer code identifies the record-upload path. Live fields unverified.
- [x] Prepare disabled, bounded type-8 read/first-reply probe and host tests.
- [x] First owner-authorized live two-read trial: login/block-0000 succeeded,
      subsequent record-probe path timed out; no matching reply returned.
- [x] Prepare bounded record-reply range, longer deadline and payload-free frame
      diagnostics; simulated tests pass. Failure cause remains unverified.
- [ ] Owner-authorized further trials of these same reads; identify received
      frames or lack of response, then validate actual inventory/stability.
- [x] Owner granted three additional bounded read trials; trial 1 received a
      checksum-valid C-class frame. Literal-C0 matcher defect corrected against
      manufacturer command-mask implementation; host regressions pass.
- [x] Trial 2 logged in, then timed out on partial input after a valid live event;
      record upload was not reached. One further trial remains approved.
- [x] Prepare socket-local Windows immediate-ACK option; loopback API acceptance
      and host checks pass. No global settings or firmware changes.
- [x] Trial 3 returned both bounded read replies with the socket option accepted;
      InField then reported error 74. All three approved trials are consumed.
- [x] Screenshot shows an MG5050 device row and bootloader version, followed by
      an InField access violation. Located the crash instruction offline; actual
      failing caller remains unconfirmed.
- [x] Correct F4 panel-stream release/authentication cleanup; add private-data-free
      record control diagnostics with 38 passing host tests.
- [x] Additional approved live trial confirms F4 releases the panel stream and
      captures type-8 reply control status 2 / number 0 / count 0. Semantics open.
- [x] Owner confirmed EC 74 recurs with firmware selection empty; selected file
      is not a necessary trigger. Manufacturer record-handler branch verified as
      checksum validation rather than low-nibble status decoding.
- [x] Prepare isolated synthetic status-0/status-2 record comparison; 40 host
      tests pass and every simulator mode denies alarm-backend connections.
- [x] First simulator attempt stopped before record query; identified and fixed
      inconsistent simulated build bytes (decimal 12 versus hex 12).
- [x] Correct simulator rate-path mismatch: higher-rate identification silence
      and response on fallback to 9600, with 42 passing host tests.
- [x] Exact EC-74 warning identifies unsupported IP/PCS response. Manufacturer
      F4 handler expects 01; corrected local 00 reply with encrypted-wire test.
- [x] Diagnose expired F4-test listener with no client traffic; allow an explicit
      bounded one-hour simulator window for manual testing.
- [x] Corrected F4 acknowledgement progressed actual InField to fictional login
      and both simulated reads; EC 82 followed the empty status-2 record.
- [x] Reach the synthetic record path in actual InField with fictional login.
- [x] Compare otherwise identical status-0/status-2 empty records: both reached
      actual InField and EC 82; nibble change alone did not resolve the failure.
- [x] Approved corrected-F4 live trial: authentication/block read succeeded and
      real type-8 reply returned status 2 / number 0 / count 0; EC 82 remains.
      Allowance consumed, listener stopped and gateway idle at 9600 verified.
- [x] Document fixed/variable record paths and response-handler evidence in
      [offline analysis](docs/infield-record-analysis.md); no wire-volume expansion.
- [x] Owner authorized bounded development/live batches; defined first batch
      maximum three manual attempts with exact read limits and stop conditions.
- [x] Add payload-free timing/already-buffered-count diagnostic; 43 host tests pass.
- [x] Batch attempt 1: reply93ms / received37 / buffered0; F4 after250ms.
      One observation, not controlled performance evidence; listener stopped.
- [x] Test the experimental FF acknowledgement in software-only InField: fictional
      login/read reached, but owner reported EC 74; withdrew acknowledgement.
      F4 fix retained, FF blocked, 44 host tests pass.
- [x] Identify separate manufacturer CPUIdentifyMessage builder; remove wrong
      panel-query substitution and add opt-in one-use unchanged CPU query.
      Distinct simulator versions and 47 host tests pass.
- [x] Distinct CPU path reached actual software-only InField; empty record still
      led to EC 82.
- [x] Live batch attempt 2: real CPU reply shows RF3.21.001 versus Main7.01.012;
      actual login/reads completed, EC 82 remains. Listener stopped, one attempt left.
- [x] Prepare source-preserving normal login/read experiment from manufacturer
      builder and PAI enum evidence, with 49 passing host tests.
- [x] Final batch attempt: genuine source2, login accepted; first block timed
      out with a valid E event and no read reply. Record not reached; no changed
      source A/B occurred. Listener stopped; batch exhausted.
- [ ] Offline: distinguish intermittent first-read loss from prompt-record EC82;
      review bridge buffering/session behavior before proposing further live work.
- [ ] Establish active product handler and accepted reply contract before
      proposing another live login; EC 82 remains unresolved.
- [x] Simulator-only runtime trace: InField accepts the synthetic record; EC 82
      there follows the adapter closing on FF. With the connection held InField
      logged in and polled ([evidence](docs/infield-record-analysis.md)).
- [x] Simulator: held session about 267 s past the old 32-read limit, then
      Disconnect without an error.
- [x] Idle release after FF in the adapter, tested in the simulator.
- [x] Live: one bounded held session (about 34 s, 102 reads) and release after
      Disconnect on the real panel.
- [ ] Longer live session, with newly approved bounds.
- [x] Simulator: map Start Upgrade as far as the first 0x60 command.
- [x] Simulator: 0x60 targets the just-read 0x0E2A; InField then sends 0x70 and
      repeats it when unanswered. Upgrade mapping stopped there.
- [ ] Upgrade replies for 0x60 and 0x70 from a trustworthy source; upgrading is
      not implemented.
- [x] Simulator: identify the InField code that drives the upgrade.
- [x] Simulator: learn each upgrade step's result and why the task ended after
      the first stage (missing bootloader version).
- [x] Offline: InField's expected replies to the 0xA5 bootloader commands.
- [x] Simulator: run InField through format, programming and exit (both
      firmware parts).
- [x] Simulator: complete the non-firmware part and the end of the task.
- [x] Build the upgrade adapter: allowed commands, bounds, stop rules and
      gateway 57600 for the transfer (fake gateway tests only).
- [x] Rehearse real InField through the adapter against the fake gateway.
- [x] Gateway carry test of full-size frames at 57600, jumper in place of the
      panel: no bytes lost; occasional block delays up to 2.1 s.
- [x] Rehearse real InField with delayed block replies.
- [x] Repeat with the adapter's 10 s block wait.
- [x] Read-only live run through the upgrade adapter (owner approval): real
      panel login and flag read; the first write refused; nothing written.
- [x] Live upgrade of the real panel: 7.16.000 / RF 3.50.030 read back.
- [x] After the upgrade: PAI connects and reads status on 7.16.
- [x] After the upgrade: BabyWare connects through PAI; owner reports the
      programming intact.
- [x] Publish the upgrade method: guide, gateway firmware, licence.
- [ ] After the upgrade: alarm functions in a test period agreed with the
      control room, wireless devices, panel clock; then an alarm initiated from
      Home Assistant. Find out why InField's closing login was rejected.
- [ ] Document the panel-to-Leonardo wiring and signal levels.
- [ ] Go / no-go list in `docs/infield-upgrade-adapter.md`; owner approval
      before any use on the panel.
- [ ] A recovery plan agreed before any upgrade traffic reaches the panel.
- [ ] Establish record-response/product-error semantics offline; full InField
      compatibility remains open. Local FF remains blocked pending verification.
- [ ] Establish error-74/status semantics; sustained InField stability and the
      separate access-violation cause remain unconfirmed.
- [ ] Validate inventory and a sustained actual InField session. Successful
      login alone does not complete this gate.
- [ ] Source-backed panel-login/inventory exchange and completed stable InField
      connection; firmware transfer remains blocked.

- [x] Host-only InField identification adapter: bounded authenticated framing,
      exact read-only payload allowlist, six automated host tests and a live
      synthetic-client identification round trip through original Leonardo.
      [Results and remaining InField recognition gate](docs/infield-network-identification.md).
- [ ] Verify actual InField device recognition; firmware transfer remains outside
      the identification adapter's capabilities and authorization.
- [x] Actual InField IP authentication and identification exchange observed;
      Product Login dialog reached. FA baud request blocked, original UART 9600
      retained. Full inventory, baud negotiation and upgrade support unverified.

- [x] Restore PAI 3.8.1 authentication using the model-specific PC-password zero
      encoding; owner log confirms online status. Original gateway 0.4.0 retained.
- [x] First isolated software milestone: grouped zone policy and simulated output
      with native failure/delay/recovery tests; no physical backend or network
      publisher. [Current results and remaining gates](docs/paradox-test-results.md).

Implementation waits for radar commissioning and the owner's decision.

Owner authorized replacement of the Leonardo bridge on 2026-12-01; USB
updates selected, OTA deferred. Panel zone integration remains research.

- [x] Leonardo 0.5.1 diagnostic bridge source, separate build and native policy tests
      ([build, operation and limits](gateway/README.md))
- [ ] Isolated bridge byte-integrity/fault tests and full PAI/BabyWare regression
- [x] Install 0.5.1 via physical reset; verify normal subsequent USB update and
      EEPROM-key persistence across upload/restart (not power-loss testing)
- [x] Physical Ethernet management checks: static address, authentication,
      malformed/idle-client rejection and status recovery
- [ ] Diagnose cycling raw/PAI sessions from PAI logs; BabyWare still disconnected
- [x] Owner-restored 0.4.0 comparison: idle management baseline passed;
      code lockout also returned on the original sketch, and owner stopped PAI
- [x] Verify actual PAI version and applicable panel lockout/PC-communication
      settings read-only before further panel-login attempts
- [x] Temporary four-character gateway management key: provision on 0.5.2 and
      verify configured state survives USB-triggered restart
- [x] Verify new management credential over Ethernet after reinstallation;
      7/7 status requests succeeded, with raw-client reconnects still observed
- [ ] Restore minimum 16 and a longer gateway key after the owner's testing period

- [x] Desk research: virtual zones, IP150 emulators, PAI
      ([findings](docs/paradox-integration.md))
- [ ] Owner answers and read-only panel survey
- [x] Independent serial-first engineering review and evidence matrix;
      owner-reported Leonardo/PAI/BabyWare topology recorded
      ([assessment and phased gates](docs/paradox-independent-review.md))
- [ ] Confirm physical panel identity and gateway v0.4.0 source; establish
      manufacturer-supported serial external-input capability or choose fallback
- [ ] Isolated spare-panel passive bus diagnostics and supervised output bench tests
- [ ] Zone gateway and room controller publisher against a simulated panel
- [ ] One test zone on the panel, with approval

## Later

- [ ] MQTT and Home Assistant discovery
- [ ] Watchdogs and long-duration reliability tests
- [ ] Alarm output, disabled by default, with a validated electrical interface
      before any Paradox MG5050 connection
- [ ] PIR, BH1750, SHT40, contacts, relays, buzzer, LEDs, Ethernet

- [x] Implement bounded passive event-only quiet gate for next diagnostic (host tested).
- [ ] Run one owner-authorized quiet-gate live trial; full InField stability unconfirmed.

- [x] One quiet-gate live trial: authentication and bounded reads succeeded.
- [ ] Resolve post-record InField disconnect; stable connection not established.

- [x] Record owner-confirmed EC 82 after quiet-gate trial; next gate is offline record-decoder analysis.

- [x] Extended EC-82 online/static review; documented evidence and rejected unsupported remedies.
- [ ] Establish active InField record handler in a software-only trace before further live tests.
