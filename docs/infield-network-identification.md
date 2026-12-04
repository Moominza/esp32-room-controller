# InField network identification experiment

> Chronological research notes. Some conclusions here were later overturned.
> For the working method see the [upgrade guide](mg5050-upgrade-guide.md).

Date: 2026-12-02. Identification only; NOT an upgrade implementation.

## Current checkpoint: device row observed; InField crash unresolved

Latest offline correction (2026-12-03): manufacturer CPUIdentifyMessage is the
distinct exact `72 01` request. Its old translation to `72 00` was removed.
CPU forwarding now requires a single-use opt-in; software-only application
validation remains pending. See [record analysis](infield-record-analysis.md).
FF acknowledgement remains withdrawn; F4 fix retained.


The owner's subsequent screenshot shows an MG5050 row with Main/RF 7.01.012
and bootloader 2.06.002, followed by an InField.exe access violation at 0073AFE5
writing address 00000068. This establishes UI device recognition, not completed
inventory, sustained stability or upgrade compatibility. The earlier error-74
report and this access violation are separate observations; their causal
relationship is unconfirmed. A firmware file was selected in that screenshot;
no upgrade was authorized or executed by this adapter.

Offline inspection on 2026-12-02 found a definite adapter cleanup defect and
prepared bounded control-field diagnostics, described at the end of this note.
No further live trial was run. All previously approved trials remain consumed.

The owner authorized temporary transport-rate experiments with PAI stopped.
Original gateway firmware 0.4.0 supports authenticated management BAUD commands
while no raw client is connected. The adapter now optionally uses that facility,
checks UART mode, firmware and client ownership, and reads the resulting rate
back before acknowledging FA. It restores 9600 at session end; failure to verify
restoration stops the server. Abrupt process termination cannot guarantee cleanup,
so management read-back is required before returning the connection to PAI.
No panel setting, gateway firmware or panel firmware was changed.

| Evidence | Observation | What it establishes |
| --- | --- | --- |
| Real InField display and FA traffic | Selector 3 at 57600; selector 4 at 115200; selector 0 at 9600 | These three selector mappings are corroborated |
| Gateway management read-back | Actual UART changed to requested supported rates | A gateway reflash is unnecessary for this transport control |
| Real InField fallback | Unsupported selector 7 answered with actual supported selector 4; InField subsequently requested selector 0 | Observed client accepts this truthful supported-rate fallback |
| Real panel identification | No identification response at tested higher UART rates; valid response at 9600 | Application identification works at 9600 in these trials; no conclusion about bootloader rates |
| Real InField follow-up | Canonical identification followed by a 37-byte variant differing at byte 1 (value 1) and checksum | Variant semantics remain unestablished; it is not proven to be a length field |
| Narrow experimental translation | Only that exact variant is replaced locally with the canonical read-only query; actual reply returned unchanged; InField reached Product Login | Progress to credential entry, not successful panel login or bootloader inventory |
| Synthetic client soak | 300.0 seconds, six IP sessions, 143 valid identification replies, zero failures | Bounded read-only transport stability; not InField or upgrade stability |

An early hypothesis that selector 3 meant 9600 was disproved by InField's
57600 display and abandoned. A later hypothesis that the variant's byte 1 was
the frame length was also disproved: its observed value was 1, not 37.
These are rejected hypotheses, not compatibility claims.

Selectors 1/2 are provisionally mapped to 19200/38400 in the experimental table.
Synthetic hardware rate cycling verified setting/read-back at those rates, but
did not independently establish InField's selector meanings. Selector 7's numeric
requested baud is not established here. The adapter never reports that selector
7 was applied; it reports selector 4 only after verifying actual 115200.

The variant itself never reaches the alarm. Its substitution cannot implement
an unknown requested mode change. Only one translated request is accepted per
session; a repetition stops the experiment. Authentication, reset, bootloader
entry, erase, program, alarm and output payloads remain blocked. No credentials
are written to logs. Product Login requires a manual owner handoff under the
Computer Use skill, and the panel-login protocol is not yet enabled.

The current limits are 32 identification attempts, 256 IP messages and 900 seconds
per session; at most ten sessions per process. An idle frame wait is 60 seconds,
with separate bounded header/body deadlines. The configured server lifetime
bounds accepting new sessions, not an already active session's duration.

To enable actual baud control, add these options to the command below:

```powershell
--negotiate-baud --gateway-key-file secrets.gateway-management.secret
```

For a separate read-only synthetic stability measurement, disconnect InField
and keep PAI stopped, then run against the listening adapter:

```powershell
python scripts/infield_probe_stability.py --host 127.0.0.1 --key-file secrets.infield-proxy.secret --out captures/infield-stability.json --duration 300 --interval 2
```

The measured response times were 78–125 ms, mean 99.2 ms. PC idle was not assured;
these numbers are not compared with another run or a performance guarantee.
Raw captures and local measurement output remain ignored. Fourteen host tests
cover filtering, canonical substitution, repeat limits, verified baud replies,
lost acknowledgements and restoration marking. The existing 94 native tests and
ESP32 build are regression checks, not InField hardware qualification.

Next gate: identify the application-requested panel-login/inventory exchange
from applicable source and a credential-free description of the actual request.
Do not expand to transparent forwarding to satisfy the UI. Reaching a bootloader
or transferring firmware needs its own validated protocol, image compatibility,
backup/recovery arrangement and authorization.

### Next handshake isolated successfully

After Product Login, real InField sent a 37-byte serial opcode 0x5F. This was
blocked in that run. Inspection of the exact PAI 3.8.1
[StartCommunication parser](https://github.com/ParadoxAlarmInterface/pai/blob/3.8.1/paradox/hardware/parsers.py)
identified the application handshake. The opt-in `--start-handshake` now allows
one strictly validated request after identification: opcode 5F, validation 20,
31 zero padding bytes, the client's source ID preserved, zero user ID and correct checksum.
The response must be a checksum-valid legacy MG5050 application reply. No reply
contents or panel ID are logged. Authentication remains blocked; the option
does not authorize a bootloader entry or any settings/firmware write.

A synthetic client exercised this new path on the live panel and obtained the
expected 37-byte MG5050 response. This proves that specific handshake through
the original gateway, not that the full InField login/inventory now works.
The host suite checks default rejection, strict shape validation, opt-in
acceptance and rejection of a second start request. Native regression passed
94/94 and the ESP32 build completed without compiler warnings.

### Real InField start and bounded login preparation

The first live start trial was blocked because InField used source ID 0 rather
than PAI's usual 1/2. Source ID is a defined byte field in StartCommunication;
the filter now preserves it unchanged instead of restricting it to PAI's choices.
All other shape/checksum restrictions remain. The subsequent real InField
request passed, received an actual validated MG5050 reply and proceeded to a
37-byte opcode-00 authentication request. The filter blocked that request, and
InField displayed error 82. This specific failure was caused by the local filter;
it is not evidence of failed serial wiring or a rejected panel password.

The initial opt-in authentication validator accepted PAI's reconstructed,
mostly-zero InitializeCommunication form. Actual InField matched the returned
panel identity and checksum but differed in connection metadata, so it remained
blocked; no password was sent to the panel in that trial.

Read-only inspection of installed InField 5.6.75's ParadoxNetwork.dll identified
the installer-login builder at virtual address 0x620088. It copies a cached
application buffer, inserts the PC password at offsets 10/11, and conditionally
sets modem-response metadata at offset 12 and source ID 4 at offset 33. This is
implementation evidence for that installed version, not an official documented
integration contract or proof of firmware-transfer support. No manufacturer
binary was modified or redistributed.

`--start-handshake --login-once` now additionally permits one normal application
authentication attempt per adapter process. It accepts either the strict PAI
form or an exact echo of the real start reply, allowing only those specific
credential/metadata changes and a recalculated checksum. Password bytes are
opaque and forwarded unchanged; the adapter does not translate or guess codes.
All other cached fields must match. The budget is consumed before network I/O;
a lost reply cannot trigger a second attempt. A negative reply stops the server.
No settings/output/reset/bootloader/firmware command is enabled by this option.
This manufacturer-form authentication path is prepared and host-tested; its live
result remains pending at this checkpoint.

Seventeen host tests now include exact echo validation, matching panel identity,
single-use process budget, negative authentication and lost-reply behavior. The
94 native regressions passed again. The prior ESP32 build remains unchanged.

### Canonical application-login translation (live validation pending)

A later retry passed the IP password check and real StartCommunication, but
the proposed exact-echo login filter also rejected InField's metadata. The
packet matched the panel identity and checksum, but neither the reconstructed
PAI form nor the restricted echo form. No panel password attempt occurred in
those blocked runs. The earlier echo hypothesis is therefore insufficient for
this actual request; it must not be presented as a proven InField packet model.

The separately opt-in `--canonical-login` path avoids forwarding that metadata.
It accepts only an opcode-00, checksum-valid 37-byte client login with zero
prefix padding/user ID and identity matching the actual MG5050 start reply.
It copies only the opaque PC-password bytes at manufacturer-verified offsets
10/11 and builds the normal PAI 3.8.1 application-login request: matching
product/firmware/panel ID, metadata 19, source Winload_IP (2), zero user code,
zero remaining padding, correct checksum. No additional client metadata reaches
the panel. This is explicit protocol translation, not transparent forwarding
or a claim that an unknown requested mode has been implemented. The returned
reply is the panel's real response, never fabricated authentication success.

This option requires both `--start-handshake` and `--login-once`. The same
one-attempt process budget applies and is consumed before I/O. The normal
outgoing layout was checked against PAI 3.8.1's
[MG/SP initializer](https://github.com/ParadoxAlarmInterface/pai/blob/3.8.1/paradox/hardware/spectra_magellan/panel.py)
and [packet schema](https://github.com/ParadoxAlarmInterface/pai/blob/3.8.1/paradox/hardware/spectra_magellan/parsers.py).
Eighteen host tests now verify metadata cannot leak through this translation,
identity mismatch rejection, unchanged credential bytes and no second attempt.
At the initial checkpoint live authentication, inventory and stable InField
connection remained pending. The following result supersedes authentication.

### Actual panel authentication succeeded

Real InField authenticated to the local IP adapter, received genuine MG5050
StartCommunication data, and supplied an identity-matched login packet. The
canonical translation sent one normal PAI application-login request using its
unchanged credential bytes. The panel returned opcode 10 with a valid checksum:
application authentication succeeded. No credentials were logged or guessed.
InField then requested a 37-byte opcode-50 read, which the filter blocked.
Completed inventory, bootloader recognition and InField session stability are
still unverified. Successful authentication does not qualify firmware transfer.

PAI 3.8.1 defines opcode 50 as ReadEEPROM and uses addresses 8000..8007 for RAM
status blocks. The separately opt-in `--status-reads` now accepts only those
eight addresses after successful panel login, canonicalizes metadata to the
known read shape, limits reads to 32 per session and validates actual replies
by checksum, opcode and matching address. Other addresses remain blocked and
only their address is logged. It does not forward arbitrary EEPROM contents.
The following retry established address 0000. It was blocked, and the panel
again returned successful authentication before that read. Address 0000 is
outside the known RAM status blocks. Neither the inspected PAI schema nor the
available manufacturer documentation establishes this block's complete content.
Twenty host tests cover these read bounds, pre-authentication rejection and
authenticated forwarding in addition to login/baud tests. Native regression
passed 94/94 and the ESP32 build passed without compiler warnings.

### Prepared exception for one opaque inventory read (not enabled)

`--inventory-zero-once` is implemented but has not been enabled against the
panel. It requires `--login-once` and permits exactly one 32-byte block read
at address 0000 per process, only after successful panel authentication and
only for an encrypted incoming IP request. The output is also encrypted and
goes only to the same authenticated local InField connection. The source query
is canonical opcode 50 with address 0000, zero padding/user ID, source 2 and
a valid checksum. No write/reset/bootloader command is added. The real reply
must match opcode, address and checksum. A process-wide budget is consumed
before I/O, so loss of a reply cannot cause an automatic second read. No reply
bytes, raw packets, credentials or serial identifiers are logged or persisted.

The packet's read semantics and 32-byte response layout follow the inspected
PAI ReadEEPROM schema. This does not establish that the block is free of stored
credentials or that it is sufficient for InField inventory. Its contents remain
unverified; no secret-free-content or compatibility claim is made.

AGENTS.md says "Never print or serve stored passwords." The prepared exception
therefore awaits explicit owner approval to relay this opaque block unchanged
to their local InField application, despite its unverified content. Approval
would cover only that one opaque block; it would not authorize displaying its
contents here, arbitrary EEPROM reads, code recovery or any writes.

Twenty-one host tests passed at that checkpoint, including default rejection, encrypted-only access,
panel-authentication prerequisites, rejection of other EEPROM addresses and
the single-use block budget. These tests use simulated transport. No live
address-0000 read had occurred at that checkpoint.

### Approved first block attempt and transport correction

The owner explicitly approved one opaque block-0000 read to local InField.
The flag was enabled for that trial. Actual InField completed panel login and
sent the block read; its one-request budget was consumed. The read operation
then ended in a transport/validation exception, and no validated block was
returned to InField. The old sanitized log did not distinguish timeout, EOF or
invalid reply, so it cannot establish the precise failure cause. No block
contents or credentials were logged. This authorization is treated as consumed;
the adapter has not automatically retried the read.

Code review identified a transport weakness: start, login and read each opened
and closed a raw serial TCP connection. Once the panel is authenticated,
asynchronous events or partial frames could interfere with the next connection.
That is a plausible explanation, not a demonstrated cause of the failed read.

Production sessions now keep one lazy raw stream open from StartCommunication
through login/reads and close it on every exit, before baud restoration. Baud
discovery retains short-lived identification connections so management rate
changes never compete with the raw client. The persistent stream sends each
query once, assembles legacy 37-byte packets, skips complete unrelated events,
resynchronizes partial input, and matches replies by expected opcode/address.
An absolute response deadline and 1024-byte receive bound prevent indefinite
waiting. No raw stream contents are logged. Future failure logs include only
exception class or checksum/opcode/address-match diagnostics, not payload data.

Twenty-four host tests pass, adding fragmented event/reply continuity on one
connection, bounded noisy input without retransmission, and stream cleanup on
session failure. These are simulated transport tests. Actual InField continuity
and a successful inventory read remained unverified at that checkpoint; the
following successful read supersedes that limit.

### Corrected transport: live block read succeeded, C8 blocked

The owner explicitly approved one further opaque block read. Real InField
completed the usual baud fallback, StartCommunication and canonical application
login. With one continuous raw stream, the block-0000 reply passed its 37-byte
checksum/opcode/address validation and was returned over the encrypted local
connection. No response contents were logged or persisted. This consumed the
second single-read approval. It demonstrates that read over the corrected
transport, but does not prove the exact cause of the earlier failed attempt.

InField's next request was a 37-byte serial opcode C8. It was blocked and not
sent to the panel. The gateway was verified afterward at UART 9600, no raw
client and zero reported write errors. Full InField device inventory and a
sustained connected session remain unverified.

Read-only inspection of the installed manufacturer library identifies
`TNXPID0004_RequestToStartFirmwareUpgradeMessage` and
`TNXPID0004_CancelFirmwareUpgradeMessage`. Adjacent WinLoadVariable serializer
functions at virtual addresses 62E954 and 62EBF8 both construct C8 envelopes;
the paired response-parser diagnostic strings name start/cancel upgrade
operations. This establishes that C8 is used by upgrade operations, not that
the observed request necessarily resets the panel. Its remaining header was
not recorded during the live trial; opcode alone is insufficient to identify
the exact suboperation. No C8 implementation or upgrade acknowledgement was
added. Unknown operations remain blocked.

### Isolated software simulation for client-request inspection

`scripts/infield_simulated_panel.py` provides a separate local listener, default
port 10003, with fictional MG5050-like identity/start/login/read fixtures. Its
identifier label is `SIM ONLY`, serial number is zero, panel ID is fictional
1111, and block
contents are generated zeros. It does not read real panel data. All panel I/O
functions are replaced for the simulation, and attempted backend TCP connects
raise immediately. There is no gateway-host CLI option. Simulated session logs
are prefixed `SIMULATION`; no simulated success establishes hardware behavior.

The real live adapter is stopped before the simulator is used. InField connects
to the simulator's different port with the local IP key, then uses fictional
Panel ID/PC password 1111/1111 if prompted. Firmware remains empty. The simulator
can expose the client's next blocked control-header bytes without contacting
the alarm or using another live opaque-block approval. The C8 payload itself
is never logged and never executed.

Twenty-six host tests pass, including backend-connection denial, a complete
synthetic IP/start/login/read exchange to the simulator, checksum-valid fixtures,
and rejection of C8 with only its three control-header bytes logged. Genuine
InField behavior against the simulator was not yet observed at that checkpoint.

### Actual InField against the simulator: C8 record upload

The initial all-zero panel-ID fixture reached StartCommunication, after which
InField closed before sending its password packet. The precise reason was not
established. A fictional nonzero ID 1111, with manual fictional credentials
1111/1111, allowed real InField to continue through the simulated login/read.
These are not actual alarm credentials or authentication evidence. The simulator
now permits at most ten sessions within its bounded lifetime; backend connects
remain prohibited.

The actual client-generated request in this simulation had header
`C8 00 25 03`. Manufacturer WinLoad37 serializer 627ABC type-checks the
`TNXPID0004_RecordTransferMessage` class, constructs that header, then writes
three big-endian words. The paired response dispatcher at 627BF4 routes action
3 to 627DA0 (`Process_RecordUpload`) and action 4 to 627C84
(`Process_RecordDownload`). This evidence distinguishes the simulated request
from the separate upgrade-start serializer using subcommand 5. It does not
establish the full live request, whose earlier log recorded only opcode C8.

Control-only inspection of a subsequent simulated exchange established:

- Action: 3 (RecordUpload, panel-to-client read side).
- Record type: 8.
- Starting record number: 0.
- Record-count field: 248. Its units/content are not independently established.
- Additional bytes were nonzero at several offsets. Only positions were logged;
  their values and potential meaning remain unverified. They are not treated as
  safe data to relay unchanged.

All C8 requests in these trials were blocked. No simulated data establishes
that the real panel supports type 8 or that its records are free of credentials.

### Prepared exact type-8 read probe (not enabled)

`--record-eight-once` requires the single-attempt login option and permits only
an encrypted local client's exact type-8/action-3/start-0/count-248 request after
successful panel authentication. The outgoing canonical request retains those
ten control bytes, zeroes all remaining pre-checksum bytes and recomputes the
checksum. Unknown client bytes are discarded. The process-wide one-request
budget is consumed before I/O; there is no resend. Only one 37-byte reply frame
is accepted, with checksum and `C0 00 25 03 00 08 00 00` header validation, and returned
encrypted without content logging. This is a first-reply probe, not a complete
multi-frame record-transfer or firmware-upgrade implementation.

The live adapter must also repeat the normal preceding block-0000 read to let
InField reach this operation. Both earlier opaque-block approvals are consumed.
Under AGENTS.md's stored-password rule, the next live trial therefore awaits
explicit owner approval for one new block-0000 read plus one exact type-8 probe
and its single reply. No such live trial has occurred at this checkpoint.
No record-download/write, upgrade-start/cancel, reset or bus injection is enabled.

Before returning to the live adapter, the owner must replace the simulator's
fictional 1111/1111 fields with their real section-910/911 values. The adapter IP
key stays unchanged. All thirty host tests pass, including exact control-field
bounds, rejection of other actions/targets, encryption/authentication gates,
single-use budgets and a C0 reply interleaved with an event on the persistent
stream. Full live inventory and sustained actual InField stability remain open.

### First owner-approved type-8 trial: no matching reply before deadline

The owner approved one live two-read trial. The adapter was restarted on port
10000 with one-use block-0000 and type-8 budgets. Actual panel authentication
and the block-0000 read succeeded. The following read path ended with a
TimeoutError and no validated type-8 reply returned to InField. The previous
implementation discarded unmatched frames without a diagnostic summary, so the
log does not distinguish a silent panel, an unexpected reply header, framing
trouble or a slow response. It does not establish absence of panel support.
The gateway was checked idle at 9600 with zero reported write errors afterward.
The two-read allowance was consumed; no automatic retry occurred.

Review found two limitations in that probe: a three-second deadline and a reply
record number restricted to exactly zero. The revised first-reply matcher uses
the bounded candidate range 0..247 for the request's start-0/count-248 controls,
still requiring type 8, action 3, fixed frame length and valid checksum. This is
a conservative matching rule for further investigation, not independent proof
of the record catalogue's semantics. The deadline is now ten seconds. The query
is still transmitted once and at most one matching frame is returned.

Persistent-stream failures now report received-byte count, valid frame-class
counts and at most three C0/0025/action-3 control headers (type, number, count).
No record data or credentials are logged. The approved-request path also logs
its attempt before I/O, so future logs identify the stage unambiguously.
Thirty-one host tests pass, including reply numbers 1/247, rejection of 248,
and proof that error diagnostics omit synthetic private record contents.

A further live trial remains disabled until new owner authorization. To reduce
per-attempt interruptions, the prepared diagnostic procedure can use an expressly
approved allowance of up to three trials of these same two reads. Each process
still has one panel-login attempt, one block-0000 request and one exact type-8
request; no automatic login/read retries, other record types, writes, resets or
upgrade-start operations are included. No such multi-trial approval exists at
this checkpoint.

### Three-trial allowance: first result and command-mask correction

The owner subsequently approved up to three further manual trials of the same
two reads. Each process retains its one-login/one-block/one-record-request limits;
there are no automatic retries. A private ignored ledger records reserved and
remaining trials. This approval covers opaque encrypted delivery to local
InField only; no payload logging, other record targets or writes are included.

Allowance trial 1 passed panel login and block-0000. Its record attempt received
37 bytes containing one checksum-valid C-class frame. No matching reply was
returned, and the probe timed out. Thus a panel response is demonstrated; silence
is no longer the explanation for that trial. Its exact header was not recorded
because the diagnostic branch also required literal C0, so this result alone
does not prove which header field caused rejection.

Manufacturer decoder 61E920 computes command = first_byte AND F0; 61E928
separately extracts the low nibble. The probe's literal-C0 reply check was too
strict. It now accepts the C command class while retaining operation, type,
record-range, fixed-length and checksum checks. An exact request echo is never
accepted as a response. Failure diagnostics now include up to three C-class
opcode/length/action headers regardless of whether the expected record header
matches; the record body is still never logged.

Thirty-two host tests pass, including a C2 status-bearing reply preceded by a
request echo. Native regression passed 94/94 and the ESP32 build passed without
compiler warnings. Allowance trial 2 has been reserved and its corrected adapter
started, awaiting manual InField login. One further trial remains after trial 2.
The hardware result of this correction and full InField stability are still open.

### Allowance trial 2: partial input while waiting for block-0000

Panel login succeeded. The block-0000 read then received 64 bytes containing one
checksum-valid E-class live event, but no complete matching read reply before
the deadline. The type-8 request was not reached. This used trial 2; one approved
trial remains. The gateway was idle at UART 9600 with zero reported write errors
afterward. These counters do not rule out UART overruns or truncated input.

PAI's MG/SP LiveEvent and ReadEEPROMResponse schemas are both 37 bytes. Thus the
observed 64 bytes are insufficient for both full frames. The owner's supplied
original gateway source uses a 64-byte transfer buffer and synchronous
EthernetClient.write while servicing UART. The installed Arduino AVR core's
default RX buffer is also 64 bytes; the deployed image's compiled RX size has
not been independently verified. Buffer loss or timing is plausible, not proven.
The timeout is not evidence that the panel lacks the record-upload feature.

### Prepared socket-local immediate-ACK experiment for trial 3

`--immediate-acks` requests ACK frequency 1 on the persistent gateway TCP socket,
using Windows WSAIoctl SIO_TCP_SET_ACK_FREQUENCY and its one-UCHAR parameter. It
also sets TCP_NODELAY on that socket. There are no registry, firewall, global
network, panel or gateway-firmware changes. If Windows rejects the option, the
adapter closes the backend without sending its panel query; no fallback is
silently represented as success. The option lasts only for that TCP connection.
The block/status reply deadline is now four seconds; no query is resent.

Primary API references are Microsoft's
[WinSock constant](https://microsoft.github.io/windows-docs-rs/doc/windows/Win32/Networking/WinSock/constant.SIO_TCP_SET_ACK_FREQUENCY.html),
[SDK parameter structure](https://raw.githubusercontent.com/microsoft/win32metadata/main/generation/WinSDK/RecompiledIdlHeaders/shared/mstcpip.h)
and [delayed-ACK description](https://learn.microsoft.com/en-us/troubleshoot/windows-server/networking/registry-entry-control-tcp-acknowledgment-behavior).
A loopback-only API probe on this PC returned success for frequency 1; no alarm
traffic was generated. This proves API acceptance, not a change in measured ACK
timing or a fix for the live partial-frame symptom.

Thirty-five host tests pass, adding parameter-layout, socket-local configuration,
configure-once behavior and rejection-before-query checks. The last approved
live trial is to use this option after regression builds finish. It has not
been run at this checkpoint. No performance comparison or causal attribution
is justified without otherwise idle-PC measurements.

## Earlier checkpoints (historical)

## Why an adapter is needed

The deployed Leonardo firmware 0.4.0 exposes a transparent TCP serial connection
at 192.168.0.160:10001 and authenticated management at :10002. InField's Static
IP mode expects an IP-module protocol, not a bare byte stream. Port renumbering
does not fix the mismatch. A previous InField attempt via PAI authenticated to
the IP interface, but PAI logged unimplemented IP command 0xF5 with the panel's
read-only identification query as its payload. This was not proof of a failed
panel or a firmware transfer.

The owner stopped PAI and authorized an identification-only network adapter
test. Management confirmed no raw client and no reported gateway write errors.
No gateway firmware, panel settings or panel firmware were changed.

## Implemented boundary

`scripts/infield_identify_proxy.py` accepts IP-module-style authentication,
negotiates a temporary session key and handles bounded TCP frames. Its wire
layout and legacy AES byte ordering follow the inspected
[PAI 3.8.1 IP parser](https://github.com/ParadoxAlarmInterface/pai/blob/3.8.1/paradox/connections/ip/parsers.py)
and [crypto implementation](https://github.com/ParadoxAlarmInterface/pai/blob/3.8.1/paradox/lib/crypto.py).
The local IP-module metadata is synthetic compatibility metadata, not a physical
IP150 identification. Actual panel identification bytes are returned unchanged.

Only the exact 37-byte PAI `InitiateCommunication` query (0x72, zero padding,
checksum) may reach the Leonardo. It must arrive under IP request 0xF5 or normal
serial-passthrough request 0x00 after IP authentication. All other panel payloads
are blocked; there is no override switch. In particular this does not forward
login, reset, baud change, bootloader entry, erase, program, memory write, alarm
or output commands. A 0xF5 envelope alone does not confer permission to forward
arbitrary data. A few ordinary IP session-control requests are answered locally.

At most three identification requests are accepted per client session; frame,
message count, session count and server lifetime limits prevent indefinite
resource use. Logs contain command types, lengths and validation results, not
keys, passwords, raw encrypted frames or panel serial numbers. The listener
defaults to loopback. A selected local interface may be used with `--bind`;
only clients originating from loopback or that same interface address are
accepted. No firewall settings or router forwarding are changed.

The F5 response wrapper is an interoperability hypothesis. A synthetic client
accepting it is not proof that InField does, nor that any upgrade is safe.

## Reproduce

Install the optional host dependency in an isolated Python environment:

```powershell
python -m pip install -r scripts/requirements-infield.txt
python scripts/test_infield_identify_proxy.py
python scripts/infield_identify_proxy.py --key-file secrets.infield-proxy.secret
```

The private, ignored key file must hold the password configured in the local
InField IP-password field. Never put a secret in a shell argument, log or commit.
The experiment reused the owner's existing IP-interface test credential; this
is not a recommended production credential policy. There is no panel-password
configuration because panel authentication is not part of identification.

Stop PAI and close other panel clients first. InField connects to
127.0.0.1:10000 for the default listener. If loopback is unsuitable, bind the
PC's actual local IPv4 address and enter that exact address in InField. The
Leonardo address is the adapter's backend, not InField's frontend. Choose only
Connect; leave the firmware field empty. Never choose Start Upgrade. Stop the
adapter afterward with Ctrl+C and restore normal PAI ownership.

During this session optional Python packages were installed only under the
temporary `paradox-packet-validation` directory, not into deployed firmware.
The listener was moved from loopback to the PC's observed address
192.168.0.248:10000 for the manual InField retry; that address is not a permanent
gateway setting. It automatically stops after 15 minutes unless restarted.

## Observed results and limits

- Six host tests passed: encrypted framing across fragmentation/coalescing,
  size bound, exact payload allowlist, bad authentication, unauthenticated
  identification rejection and authenticated forwarding with a blocked follow-up.
  These tests use mock panel transport, not alarm hardware.
- Encryption output matched the separately inspected PAI implementation for
  six message lengths, including the 37-byte identification request.
- A synthetic IP client authenticated to the running adapter on this PC and
  performed a live round trip through the original Leonardo. A complete
  37-byte identification response passed checksum validation. Application
  version bytes correspond to 7.01.012. Panel identification family/product
  bytes were 0xA5/0x91; these are not a substitute for physical PCB identity or
  manufacturer firmware compatibility confirmation. The client then closed.
- The initial actual InField attempt at loopback remained at Opening port;
  the adapter saw no client connection. It was cancelled. No identification
  request reached the panel from that attempt. The app did not reliably accept
  automated keystrokes; a manual local-interface endpoint retry was requested.
- Actual InField product/bootloader recognition is still unverified at this
  checkpoint. No inference about firmware-transfer support follows from the
  synthetic round trip. The adapter cannot perform a transfer by design.

GitHub CI runs the host-only tests alongside the existing native and firmware
checks. Native regression passed all 94 cases. No web assets or radar firmware
logic were edited. The ESP32 build is a regression check, not proof of this
host-only adapter's hardware compatibility.

Next proof is actual InField recognition from the unmodified panel response.
If it requests another operation, record only the request type/length and
identify its semantics before expanding the allowlist. Never remove the filter
just to make Connect succeed. Actual upgrading needs separately validated
image compatibility, baud/reset sequencing, sustained transport, error recovery,
verified backups and a fresh authorization; the current milestone supplies none
of those guarantees.

## Actual InField follow-up result

After the owner re-entered the endpoint and copied the local proxy credential,
the real InField application completed IP authentication. Earlier local
authentication failures opened no panel connection. The successful request
sequence was IP connect F0, keep-alive F2, upload/download session F3, then F5
containing the allowed 37-byte identification query. The real panel returned
37 checksum-valid bytes, which the adapter wrapped and returned to InField.

InField then sent FA (`set_baud_rate`) with a one-byte payload. The adapter
blocked it and closed the session without acknowledging or applying a baud
change. The selector value was not captured in that run and must not be guessed.
The adapter now logs that single transport selector if encountered again; this
does not expand the forwarding allowlist. Source inspection shows the owner's
original 0.4.0 gateway exposes an authenticated management BAUD command while
the raw client is disconnected. It was not exercised. Thus missing baud
handling does not yet establish that a gateway reflash is necessary.

A subsequent screen observation showed InField's Product Login dialog. This
establishes progress to that stage, not completed panel authentication, a
populated firmware/bootloader inventory, or firmware-transfer compatibility.
The owner controls credential entry; no automated panel login was added.
The dialogue's Panel ID is section 910, separate from PC password section 911.
The adapter would reject a login payload even if submitted by the application.

All temporary diagnostic listeners were stopped. A final management read
confirmed original firmware 0.4.0, UART 9600, no raw client, no additional rejected
raw connections and zero reported write errors. No reset, alarm, panel login,
baud change or firmware write was forwarded in this identification experiment.
The stalled InField operation was cancelled and the main connection screen was
observed. Coordinate-based mouse control worked; keystroke/accessibility entry
was intermittent. Original PAI can reclaim the raw connection when restarted.

Concrete next gate: establish FA selector and acknowledgement semantics from
applicable source or a genuine-interface capture, including what rate the panel
expects and how restoration to 9600 is guaranteed. Do not fake an accepted baud
change merely to pass the UI. Then separately investigate the read-only login
and inventory exchange. Upgrade transfer remains a later, separately authorized
stage after backup, image matching and recovery validation.


### Allowance trial 3: both bounded replies returned; InField error 74

On 2026-12-02 the actual Windows gateway socket accepted the immediate-ACK
option. Real InField authenticated to the panel, received the validated block-0000
reply, and received one checksum-valid, structurally matching type-8 record reply.
The client then sent local F4; the owner reported InField error 74. No further
record request was observed in this attempt. The opaque record contents and
status semantics were not interpreted, so structural validation does not prove
that the record represents a successful inventory result. Error 74 has not been
mapped to a verified manufacturer definition.

This is progress beyond trial 2's partial first-read timeout, but does not prove
that immediate ACKs caused the improvement: the read deadline also changed and
there is no controlled repeat measurement. Full inventory recognition and a
stable actual InField session remain unconfirmed. A single bounded record reply
is not a complete implementation of a possibly multi-record exchange.

All three authorized live trials are consumed. The adapter listener was stopped;
management read-back confirmed original firmware 0.4.0, UART 9600, no raw client
and zero reported write errors. PAI was not restarted by the agent. No firmware
write, bootloader-entry command, reset or alarm output was sent. Further work can
inspect the installed manufacturer's error/record handling offline before
proposing any additional narrowly scoped live test.

Validation: 35 host adapter tests and 94 native tests passed; esp32dev built
successfully without new compiler warnings.


### Offline crash inspection and disconnect cleanup correction

The installed InField 5.6.75 executable is UPX-packed. A temporary copy was
unpacked using official UPX v5.3.1; the installed executable was not modified,
executed under a debugger, or patched. Manufacturer binaries and unpacked copies
are not committed. Reproducibility fingerprints (SHA-256):

- Installed InField.exe: `7D4DE59E0921D815ECCE01FC99249D0CF2B5A142BD17F2CB9CDA4474FE8D3FC1`
- Installed ParadoxNetwork.dll: `4D24964806E0CD09AB4005AD2EB2EAFDA8C34AF5E9E719E155FD0F7D70A673C4`

At 0073AFD8, the executable starts a structure-copy routine. At the reported
0073AFE5 instruction it executes `mov BYTE PTR [ebx], al`, with EBX assigned
from the destination argument. The reported write address 00000068 is therefore
consistent with an invalid destination pointer. Multiple call sites exist: for
example, 00AA2685 calls an accessor at 00A78B24, adds 68 hex to its result, and
calls the copy routine at 00AA2696 without an intervening null check. A null
accessor result could reproduce this destination. This is a static candidate,
not an observed call stack or proof of the specific failing caller. It does not
establish a panel fault, firmware incompatibility, or a safe executable patch.

The installed DLL's Process_RecordUpload at 00627DA0 checks checksum-validation
results before copying 26 data bytes from offset 10 (00627E34..00627E62). The
earlier interpretation of this branch as record-status decoding was incorrect.
Envelope validation alone is insufficient to call a record successful. The prior live
reply's status/count were not retained, and cannot now be reconstructed without
another read. Error 74's manufacturer meaning remains unverified. The adapter
now logs only status nibble, record type/number and the raw count field after
checksum/header validation. Count-field units and status meanings remain open;
no record body, credentials or identifiers are logged or newly exposed.

A separate confirmed lifecycle defect was corrected: local F4 upload/download
disconnect acknowledged the client but left the persistent panel socket held
until frontend TCP closure. It now releases that socket immediately and clears
its panel-authenticated state and cached login passport, even if the frontend
stays connected. Process-wide read/login allowances are not replenished. No
panel logout, reset, write, automatic retry or firmware command is introduced.
PAI 3.8.1 client_connection.py independently names F4 as
`upload_download_disconnection`; its session implementation is not otherwise
claimed identical. This cleanup fix is not a demonstrated access-violation fix.

Validation: 38 host tests pass, including an authenticated session that sends
F4 then attempts another read: the backend is released and that read is blocked
without consuming a fresh inventory allowance. Metadata tests verify checksum
rejection and omission of private fixture contents. All 94 native tests pass;
esp32dev builds without new compiler warnings. No diagnostic listeners remain.

Next controlled application test: start a fresh InField process with firmware
selection empty, and observe whether the device row is followed by a crash
without selecting a firmware file. Before any new live read, obtain a new narrow
allowance and use the corrected status diagnostics. Do not start an upgrade.
This separates device detection from firmware-file/UI handling; a clean run or
a crash would still require analysis, not an automatic firmware-transfer test.


### Additional approved fresh-session trial: control fields captured

The owner approved one further trial of the same two reads. The actual panel
authenticated, the block-0000 reply validated, and the record reply had control
fields: status nibble 2, type 8, number 0, count field 0. These are control
metadata only; no opaque reply contents were retained. Their semantic meaning
remains unverified: neither a successful catalogue nor a rejected request is
established merely by these numbers. The requested count was 248; the reply
count field was zero, but field units and response status must be established
before interpreting that difference. No automatic retry was performed.

InField then sent F4. The corrected code immediately released the panel stream;
management confirmed UART 9600, raw client 0 and zero reported write errors. The
listener was stopped and the private one-trial ledger marked consumed. Earlier
connections in this process reached StartCommunication then closed before login;
the one-login/read budgets were used only by the final authenticated attempt.
The logs cannot establish whether the owner kept firmware selection empty or
whether the access violation recurred; those are UI observations still needed.
No firmware command, reset, output or configuration write was sent.


### Owner-confirmed application result and checksum/status distinction

The owner confirmed that the additional trial showed EC 74 with the firmware
field empty. Firmware-file selection is therefore not a necessary trigger for
EC 74 in this setup. This does not establish whether the separate access
violation also occurs without a selected file; that crash was not reported in
this trial. The adapter remains stopped; no new panel reads were authorized.

Offline Delphi class metadata for TPID0004_WinLoad37 resolves its virtual
method at offset A8 to 0061F8E8. That dispatcher selects checksum routines via
virtual offsets AC/B0. The additive-checksum routine at 0061F99C compares the
sum to the last byte and returns 02000400 on match or 82000401 on mismatch.
Those are the exact values checked in Process_RecordUpload at 00627E10 and
00627E34. Consequently these branches establish checksum validity, not the
meaning of the record reply's low status nibble. Status 2 must not be labelled
rejection, unsupported feature, or success on this evidence. Count-field 0
also remains uninterpreted. No data was fabricated to suppress EC 74.


### Prepared isolated status-field comparison (not yet run in InField)

The simulator now offers `--record-mode blocked` (default), `status0-empty`,
and `status2-empty`. The two optional modes answer one canonical type-8 request
with a synthetic 37-byte record frame: type 8, number 0, count field 0 and
26 zero data bytes. Only the low opcode nibble and resulting checksum differ.
Neither reply is a replay of the panel's private contents, nor claimed to be
a semantically valid inventory. Both modes retain the simulator's unconditional
backend-connection denial. No gateway-management interface is used.

Host validation passes 40 tests, including the identical-body comparison,
checksum validation, exact request restriction, one-use budget selection, and
backend denial in every mode. This is preparation for an actual InField
application comparison, not proof that either fixture reproduces or resolves
EC 74. Different simulated results would isolate a status-field effect for
these fixtures; matching results would not establish that the real opaque
record body is irrelevant.

Run the simulator on the PC-only port 10003 with the existing local IP key.
Use fictional Product Login values 1111/1111, firmware selection empty, and
record the UI result once per mode. Keep the physical alarm disconnected from
this experiment; no PAI stop or gateway connection is required. An InField
login dialog still requires manual user entry under the Computer Use guidance.


### First simulator comparison attempt did not reach the record fixture

The owner reported EC 74 after connecting to the status2-empty simulator. The
trace, however, contains only IP authentication, identification/FA discovery and
F4; no StartCommunication, application login, block read or C8 record query was
received. Therefore this attempt does not reproduce EC 74 as a reaction to the
synthetic status-2 record reply. Changing that reply to status 0 would not be a
valid comparison until the fixture path is reached.

A subsequent read-only screen inspection showed a simulated MG5050 row with
result OK, zero serial number, version Main/RF 7.01.018, and a retained firmware
file selection. No error modal was visible at that observation. This does not
disprove the earlier reported error, nor prove that firmware selection caused
it. No upgrade was clicked. The simulator was stopped after inspection.

A definite fixture bug explains the version discrepancy: the identification
fixture encoded build 12 as hexadecimal 12 (decimal 18), whereas its legacy
passport encoded decimal 12. The identification fixture now uses decimal 12,
matching the passport. A host regression verifies both fields. Forty-one host
tests pass. Actual InField acceptance of this corrected fixture remains untested;
this is not a demonstrated EC-74 fix. No live-panel commands were sent.


### 2026-12-03: simulator discovery rate-path mismatch corrected

The corrected-build simulator attempt again received only identification, FA
selector 3, identification/variant queries and F4; no application login or C8
request occurred. Thus neither attempted application run tested record status.
The simulator was stopped.

Independent comparison found a definite discovery-path mismatch: SimulatedBaud
previously accepted rate selections without tracking the selected rate, while
its identification stub returned a valid response at every rate. The observed
real panel stayed silent for identification at selectors 3/4, then answered at
selector 0. The simulator's early high-rate response could make InField take a
different discovery path; causation of EC 74 remains unproven.

The simulator now tracks its fictional selected rate and returns synthetic
silence (a local TimeoutError, not a real network timeout) for identification
outside selector 0. It answers at selector 0, preserving truthful local rate
acknowledgements and the existing selector-7-to-4 fallback. This models only the
observed panel's discovery behavior, not a universal MG5050 baud limitation.
No hardware management commands or backend connections are introduced. The
operational adapter is unchanged.

Forty-two host tests pass, including rate selection without a panel response,
unsupported selection preserving the previous rate, identification after
fallback to 9600, and rejection of noncanonical queries. Actual InField
application validation of this correction remains pending. The exact full
EC-74 message/location was requested because the prior screen observation
showed Result OK, not the reported error; no manufacturer error meaning has
been assigned without that evidence.


### 2026-12-03: exact EC-74 warning and source-backed F4 correction

The owner supplied the actual warning: "IP/PCS module returned an unsupported
response. Please review product and software versions then try again. Error
Code: 74." The simulator trace now follows the observed high-rate silence and
fallback to selector 0, but again ends at F4 without application login or C8.
This rules out claiming that these simulator warnings test record status.

Inspection found a concrete IP-session response incompatibility. Installed
ParadoxNetwork.dll dispatches F4 at 00644246 through virtual slot B8
(00644268). Class metadata resolves that slot to 006451CC for TPIDXXXX_IP100
and its ParadoxNetwork, AutoDetect, Winload_37, Unified_SP and Winload_Variable
stacks. The handler reads one payload byte at 006451E6..006451F2 and accepts
exactly 01 at 006451F5..00645209; otherwise it returns 83000001 at 0064520B.
Our local F4 stub returned 00. PAI's conditional F4 reply was copied without
replicating its closing-state semantics, so PAI interoperability was insufficient
evidence for this InField acknowledgement.

The adapter now acknowledges local F4 with 01, while retaining immediate panel
stream release, authentication invalidation and consumed-budget preservation.
No F4 message is forwarded to the panel. A regression decrypts the actual
authenticated response and verifies IP-response type, F4 command, encryption and
01 payload alongside backend cleanup. All 42 host tests pass. This is a verified
parser/stub mismatch and a strong candidate explanation for the observed
IP/PCS warning; disappearance of EC 74 in actual InField is not yet verified.
The separate access violation and record-response semantics remain unresolved.


### F4-corrected trial was not reached before listener expiry

The next reported detecting/logging-in screen had no corresponding connection
in the F4-corrected simulator log. The listener had expired: its last startup
was 07:36:56 and the check was 07:53:21 local time on 2026-12-03, beyond the
900-second window. The process and listener were absent; the PC still held
192.168.0.248. This is not evidence that the corrected F4 response failed.

The simulator's optional lifetime maximum is now 3600 seconds (default remains
600), retaining finite sessions, authenticated same-PC access and unconditional
backend denial. This permits a one-hour manual test window without repeatedly
expiring before the owner's attempt. Session framing/read bounds are unchanged.
The operational adapter and gateway firmware are unchanged.


### F4-corrected simulator reaches product login; EC 82 follows empty record

The owner reported EC 82: "Failed to communicate with product. Please review
all communication settings and software versions, then try again." Unlike the
previous attempts, the trace shows discovery completing, F4 followed by local
FF (16-byte payload, blocked), then a new authenticated IP session reaching
StartCommunication, fictional application login, block-0000 and the synthetic
record reply (status 2 / type 8 / number 0 / count 0). A final F4 and blocked FF
followed. Thus the record fixture was actually reached, and EC 74 was not
reported for this run. This is software-only progress, not a real panel login
or completed inventory.

FF payload contents were not logged, forwarded or interpreted. PAI 3.8.1
connections/ip/parsers.py names FF `disconnect`; the applicable InField payload
and reply requirements have not yet been verified. Timing in this trace does
not establish whether EC 82 originates from the empty record, another fixture
limitation, or blocked local control handling. No response to FF is invented.

Prepared the status0-empty comparison at the same isolated port, with every
other fixture byte/control unchanged except the opcode nibble and checksum.
The comparison outcome is pending. This A/B comparison can isolate a difference
for these synthetic fixtures; it cannot establish the actual opaque panel
record's validity or contents. No live alarm connection was used.


### Status comparison completed: both empty fixtures produce EC 82

The owner reported the same EC 82 in the status0-empty run. Its trace confirms
actual InField reached fictional application login, block-0000 and the record
reply with status 0 / type 8 / number 0 / count 0, followed by F4 and blocked FF.
The corresponding status2-empty run reached the same stages and EC 82. Only
the record opcode nibble and checksum differed between these fixture modes.
Changing that nibble alone therefore did not resolve the error for these
empty synthetic bodies; this does not establish status-nibble irrelevance for
real panel data. Both the block-0000 and record bodies are fictional zero data,
so a valid product inventory cannot be inferred or required of this simulator.
The simulator listener was stopped; no further identical fixture retry is useful.

Further source inspection confirms the manufacturer class explicitly names
the three words RecordType, RecordNo and RecordCount (DLL metadata at
005B9E7D/005B9E94/005B9EA9), and its upload serializer expects a 37-byte C-class
reply. This still does not establish the catalogue encoding, valid payload,
record-count units, or complete transfer protocol. No invented catalogue is
passed off as real data.

The corrected F4 acknowledgement has only been validated with the isolated
simulator. The prior live two-read attempts used the old 00 acknowledgement.
A new narrowly approved real two-read trial through the corrected adapter can
distinguish the fixture limitation from a continuing live communication failure.
No new live login/read was run or authorized by this comparison. A read-only
management check confirmed original gateway 0.4.0, UART 9600, raw client 0, zero
write errors and unchanged raw connection counter 439. No gateway reflash,
firmware operation, panel reset, output or configuration change is needed.


### Corrected-F4 live trial: real login/read replies, EC 82 remains

The owner explicitly approved one further normal login and the same bounded
block-0000/type-8 reads with opaque encrypted local delivery and no payload
logging, writes, resets or firmware transfer. The actual gateway was verified
idle at 9600 before launch. InField completed discovery/fallback and started
a new IP session, authenticated to the real panel, received the block-0000
reply and one structurally/checksum-valid real record reply: status nibble 2,
type 8, number 0, count field 0. InField then sent F4 (acknowledged 01, backend
released) and FF (blocked locally), and the owner reported EC 82. EC 74 was
not reported in this corrected live run.

This confirms the product failure is not confined to the simulator's fictional
zero data. It also establishes successful authentication and bidirectional
serial communication through the existing gateway; it does not establish a
complete catalogue or interpret status 2/count 0. Only one matching record
frame was relayed, as authorized. No next record query was observed. FF's role
in the final UI failure is not resolved by packet order alone. The local F4
correction remains valid, but it is not a complete InField compatibility fix.

The one-trial allowance is consumed and the listener stopped. Management
confirmed original 0.4.0 gateway, UART 9600, raw client 0, zero reported write
errors and connection counter 449. No panel reset, setting, firmware command
or alarm output was sent; PAI was not restarted by the agent. Further work
should establish record-response and product-error semantics offline before
requesting any more live reads. Repeated password/baud changes or a gateway
reflash are not justified by this result.
