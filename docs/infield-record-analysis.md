# InField EC-82 offline analysis

> Chronological research notes. Some conclusions here were later overturned.
> For the working method see the [upgrade guide](mg5050-upgrade-guide.md).

Date: 2026-12-03; runtime tracing added 2026-12-04.

Current status: tracing InField against the simulator shows that it accepts the
type-8 record reply, and that EC 82 in the simulator is caused by the adapter
closing the TCP connection on FF. See the 2026-12-04 section at the end, which
supersedes earlier readings of EC 82 as a record-validation failure. The live
adapter's default behaviour is unchanged and no live trial has run since.
All earlier approved batches remain consumed.

## Established observations

The corrected local F4 acknowledgement (01) progressed actual InField beyond
its prior EC-74 IP/PCS warning. Both fictional and real panel sessions then
reached application authentication and two bounded reads before EC 82. The
real record reply had command/status byte C2, length 0025, action 03, type 8,
number 0 and count field 0. Opaque contents were not retained or inspected.
Changing only the low nibble to 0 in the empty synthetic fixture did not remove
EC 82. This does not prove that the actual record body is empty or invalid.

## Manufacturer-code evidence

Inspection uses the unchanged installed InField 5.6.75 binary and DLL; hashes
and unpacking provenance are in infield-network-identification.md. Addresses
are virtual addresses for those exact copies, not portable API entry points.

| Component | Location | Observation | Limit |
| --- | --- | --- | --- |
| WinLoad37 record serializer | DLL 00627ABC | Builds C8 / 0025 / action and three big-endian record words; fixed 37-byte buffer | Does not document record type 8's meaning |
| WinLoad37 record upload parser | DLL 00627DA0 | Checks checksum result, seeks to offset 10 and copies 26 data bytes | Does not establish that arbitrary record contents constitute a valid product inventory |
| Variable record serializer | DLL 0062ED8C | Upload action 3 uses header length 000B; expected reply size is count times record size plus 11 | Different wire path from observed 0025 request; not permission to expand relay bounds |
| Record-size lookup | DLL 005BB33C | Masks type with 7F; type 8 table entry returns 17 | Size applies where this function is called, notably variable serializer; catalogue schema unverified |
| Executable record builder | EXE 00ADF218..00ADF303 | TEVOCommunicator upload builder creates an 11-byte upload header with type, start and count | Static code presence does not show this is the active MG5050 path |
| Executable record result handler | EXE 00ADF436..00ADF4E1 | TEVO handler uses declared packet length minus 11 to copy data from offset 10, with a 523-byte declared-length ceiling | Active handler and complete parser state were not observed |
| Legacy MG response validation | EXE 00AE7304..00AE74AD | MG handler checks checksum, decoded command and additional current-command fields | No active call stack proves this handler accepted/rejected the observed C frame |
| Command decoding | EXE 006B79AC / 006B79B4 | Separates high command nibble and low nibble | Does not itself assign error semantics to low nibble 2 |

The observed outgoing C8 header 0025 is evidence of a fixed-length request;
it is not evidence that the variable-length expected-size formula should be
applied to that request. For example, 248 times 17 plus 11 equals 4227, but
claiming this is the actual expected reply size would conflate different
serializer paths. No such 4227-byte read or relay is enabled.

The manufacturer's fixed upload handler checks constants 02000400 and
82000401 returned by checksum validation. Those checks are not low-nibble
record-status decoding. The existing adapter accepts only an exact bounded
record target and one checksum-valid matching 37-byte reply; that establishes
transport integrity and scope, not semantic success.

## Remaining explanations to distinguish

- The panel may return no useful type-8 records for this request, or may require
  a different legitimate sequence. Count-field zero alone does not prove either.
- The selected InField product communicator may expect a different reply layout
  or context than our narrow adapter supplies. Its active class/handler has not
  been established from a runtime trace.
- The adapter canonicalizes application login and strips unverified request
  metadata. Accepted normal PAI-style authentication is not proof of equivalence
  to every InField-specific capability or subsequent exchange.
- FF is named disconnect by PAI, but this adapter currently closes on it without
  implementing a reply. It follows F4 after discovery and after the failed
  operation; packet order alone cannot establish it causes EC 82.

These are unresolved alternatives, not diagnosed faults. Neither a panel
firmware upgrade nor a Leonardo reflash is justified as a remedy by this evidence.

## Next meaningful gate

No further identical live login is requested. Before another live attempt,
establish the active product communicator and its accepted record-response
contract, or obtain a manufacturer/reference transaction that demonstrates it.
Any proposed code correction must retain exact read targeting, opaque encrypted
delivery, no payload logging, consumed one-use budgets, no writes/resets/output,
and gateway restoration. Changes in accepted data volume or catalogue access
would require a separate concrete scope and owner approval.

The current offline result is a narrower diagnosis and verified distinctions,
not a completed EC-82 fix or evidence that Ethernet integration is impossible.


## Approved bounded batch and first diagnostic purpose

The owner subsequently authorized development plus bounded live-test batches.
Batch 1 is explicitly capped at three manual login/read attempts. Each retains
the previous exact block-0000/type-8 request and one matching 37-byte record
reply limit. No automatic authentication retries, other record targets, writes,
resets, alarm outputs or firmware operations are enabled. Stop on authentication
rejection/lockout, ownership conflict or failed UART restoration. Unexpected
operations stop their session; an unchanged outcome without a new diagnostic
purpose does not justify spending the remaining attempts. Reservation and
consumption are tracked in an ignored private ledger, separate from old spent
one-trial allowances.

The first candidate measures the record exchange duration, already-received
byte count, already-buffered byte count and time to subsequent client requests.
It does not drain the panel socket, decode or expose buffered contents, relay
additional records, or alter the reply. It can show a coalesced tail already in
the process buffer, but a zero buffered count cannot rule out bytes still in
the OS, Ethernet shield, UART, or bytes arriving later. A delay before F4 can
be consistent with waiting, but does not identify an active InField handler or
prove a timeout cause. No timing comparison is valid unless the PC is otherwise
idle. Diagnostic host tests verify no socket calls, no buffer mutation and no
private fixture contents in the counts summary.


## Batch 1, attempt 1: observed timing and buffer counts

The actual panel authenticated; block-0000 and the structurally valid type-8
reply were returned. The record exchange took 93 ms, with 37 received bytes
and zero bytes left in the adapter's process buffer when the reply was selected.
Reply control fields were again status 2 / type 8 / number 0 / count 0.
InField sent F4 250 ms after the reply was sent and FF 359 ms after it.
The trace establishes a prompt record reply and prompt client teardown, not
a long wait for the first serial response. It does not identify the failed
application check or prove the record is semantically valid.

Zero process-buffered bytes rules out an already-received coalesced tail in
that buffer at selection time; it cannot rule out pending socket/UART data or
later replies. No additional socket drain or record delivery was performed.
No inference about a longer stream should bypass the existing one-reply bound.
The trace alone does not establish the UI error shown during this attempt.

The listener was stopped and trial 1 marked consumed. Two attempts remain in
the approved batch, but an unchanged repeat has no distinct diagnostic purpose.
Management verified gateway firmware 0.4.0, UART 9600, raw client 0, zero write
errors and connection count 459. There were no writes, resets or alarm outputs.
Before trial 2, prioritize application reply/sequence validation rather than
changing passwords, UART rate, or blindly increasing timeouts. Timing is one
observation, not a controlled performance comparison; PC-idle confirmation
was requested but not independently established.


## Offline next gate: checksum selector and complete local disconnect

Executable 006EC404 uses additive checksum when its selector is true and an
8-bit reflected CRC otherwise (006EC464). The common communicator method at
00ABD988 derives that selector from the current connection object's mode.
Static presence of both algorithms is insufficient reason to replace the
actual panel's checksum or claim that EC 82 is a checksum error. No checksum
translation was added.

A distinct source-backed local-session defect was found instead. DLL
00644168 dispatches FF through virtual slot E0, which the IP100 class resolves
to 00644E00. That response parser accepts byte 00 or 01 and reports success;
other values return 83000001. Disconnect builder 00644DB0 sends 16 bytes from
object offset A7. Connect-response parser 00644B94 reads 25 bytes at A6, with
the session key at A7..B6, establishing the FF payload as that session key.
The adapter previously blocked FF and closed without a response.

The adapter now answers local FF with encrypted 00 only after authenticated F4
release, for an encrypted 16-byte request matching the current ephemeral session
key in constant time. It then ends the frontend session. An intervening acquire
or StartCommunication invalidates the release state. No FF payload or session
key is printed, no command reaches the panel, no read allowance is replenished,
and invalid closes end without a reply. Rejection diagnostics report only
release/encryption/key-match booleans and length.

Forty-four host tests pass, including valid encrypted wire acknowledgement,
wrong/stale-length tokens, unencrypted requests, missing F4, reacquisition,
unchanged consumed budgets and no backend exchange. This is a real protocol
completion correction, but EC-82 causation remains unverified. Test it first
with the isolated status2-empty simulator, preserving the remaining two live
batch attempts. The previous packet order cannot establish whether FF follows
an existing product error or introduces a separate teardown error.


## FF acknowledgement application result: withdrawn, not an EC-82 fix

The owner reported EC 74 with the FF-completion simulator. Logs show discovery
and its FF acknowledgement, then a second session reaching fictional login,
block-0000 and the synthetic record reply. F4 followed the record reply by
186 ms and FF by 297 ms; both FF requests were acknowledged. Thus this was
not an authentication rejection and did not use the real alarm. The association
with the changed FF wire response warrants withdrawing that response, but
packet order alone does not locate the precise application check or establish
that the underlying product-read problem disappeared.

The manufacturer's low-level FF result parser accepting 00/01 was insufficient
to prove that our complete response frame, callback routing and close timing
were compatible. The earlier description of this as a verified completion
correction overstated the evidence: only the isolated parser rule was verified.
No further FF result variant or frame flag is guessed.

The local FF acknowledgement code was removed. FF again follows the existing
blocked-command closure path; F4 still returns the application-validated 01
and releases the backend immediately. A host regression now checks that FF
produces no acknowledgement even with the current key after F4, and that no
backend exchange or budget replenishment occurs. The simulator was stopped.
All 44 host tests pass. Neither of the remaining two live batch attempts was
used. No new live login is ready until a distinct supported diagnostic or
complete response-contract correction is established offline.


## Distinct CPU-identification request: substitution removed

Further manufacturer-code inspection identified the previously translated
`72 01` query as a different request class, not an interchangeable panel query.
DLL class reference 005B2CD0 is TNXPID0004_CPUIdentifyMessage. Request dispatch
at 0061EA88..0061EAA2 tests that class and invokes virtual slot C8. The
WinLoad37 class slot at 00624BDC points to builder 00621074, which clears a
37-byte buffer, writes 72 at byte 0 and 01 at byte 1, then finalizes it.
Ordinary panel builder 00620E78 instead writes byte 1 as 00. The response
processing paths also populate distinct descriptor fields (panel parser
00621140 versus the alternate identification parser at 00621A9C). This does
not independently prove which physical CPU is addressed or establish RF
version semantics, but it disproves treating the requests as synonymous.

The proxy had changed the genuine InField CPU request into panel identification
and returned the panel reply. That substitution is removed. Default behavior
now blocks CPU identification rather than fabricating its equivalence. The
explicit --cpu-identify-once option permits one encrypted, exact observed
37-byte CPU request per proxy process, forwarded unchanged only when InField
actually sends it. The budget is consumed before I/O; a missing response
ends the session without retry or substitution. No other changed bytes, IP
command forms, CPU selectors, writes or new record addresses qualify. The
CPU reply does not overwrite cached panel identification used to gate startup.
Existing reply checksum/header limits remain strict; actual CPU reply
compatibility with those limits is not yet validated on hardware.

The isolated simulator accepts this exact request and returns a deliberately
different fictional CPU version 1.2.3 (panel remains 7.1.12). This permits a
software-only check that the request/response paths remain distinct. It is not
a claim that these versions match the owner's RF CPU or panel. All 47 host
tests pass, including opt-in/encryption, unchanged forwarding, spent-budget
repeat rejection, no main-identity substitution, and missing-reply stop.

This is a supported request-meaning correction at the proxy, not an observed
EC-82 fix. Validate the application behavior with the simulator before any
new live attempt. Two prior batch attempts remain unused. A future live
cycle must explicitly state the one CPU-identification query in its bounds;
the previous block-0000/type-8 limits do not silently expand.


## Batch 1, attempt 2: real CPU identification corrected, EC 82 persists

Under the owner's standing bounded-development approval, the cycle's stated
bounds explicitly added one unchanged genuine CPUIdentifyMessage emitted by
InField. Existing one-login/block-0000/type-8/one-record-reply caps remained.
The first listener expired with no client traffic; its unused reservation was
restarted, not counted as another panel attempt.

The real CPU-identification reply validated. The owner's screenshot now shows
Main 7.01.012 / RF 3.21.001 and bootloader 2.06.002. This confirms the old
CPU-to-panel substitution hid the distinct RF version. Identification is now
correct at that visible stage; full InField compatibility is not established.
The screenshot also shows a selected firmware file and EC 82. No firmware
operation was sent or enabled by the proxy; the selected filename does not
establish causation, especially given earlier empty-field EC-82 observations.
The displayed 57600 baud label remains inconsistent with actual gateway
management read-back of 9600 and is not a UART measurement.

A subsequent session did reach real application login and both bounded reads.
The record reply again had status 2 / type 8 / number 0 / count 0. It arrived
in 77 ms with 37 received bytes and no process-buffered tail. InField sent
F4 202 ms after relay and FF 297 ms after relay, then the owner showed EC 82.
No additional record query was observed. This is another prompt-reply/failure
observation, not a controlled timing comparison or proof of reply semantics.

The listener was stopped. Gateway read-back showed original firmware 0.4.0,
UART 9600, raw client 0, zero write errors and connection counter 469. Trial 2
is consumed; one live attempt remains. The source-backed CPU correction stays;
there is no basis for an unchanged third attempt. No credentials, serial
identifier or opaque record contents are reproduced in this assessment.


## Prepared final batch diagnostic: preserve genuine WinLoad source

The owner requested preparation of the next live test and reaffirmed approval.
One attempt remains in batch 1. The selected distinct diagnostic is the normal
WinLoad client source: previous canonical login/read builders forced source 2
(Winload_IP), discarding the actual InField source. Manufacturer installer-login
builder 00620088 uses source 4; PAI 3.8.1 hardware/common.py independently names
sources 1..4 Winload_Direct, Winload_IP, Winload_GSM and Winload_Dialer. This
is a normal communication-source field, not an expansion-module identity.

The explicit --preserve-client-source option keeps only a recognized original
source 1..4 from InField's validated, identity-matched normal login. It still
forwards the exact opaque password bytes unchanged, uses normal metadata 19,
zero user ID and zeroed unverified metadata. It is not a full unfiltered
InField login passthrough. The normal block-read builder uses that authenticated
source consistently. The C8 record request has no new source field inserted;
its validated ten control bytes/zero padding/checksum remain unchanged. CPU
identification forwarding and all other protocol options stay as in attempt 2.

Unknown/NeWare source values are rejected before login I/O. No credential
guessing, alternate-code retry, writes, resets, outputs or firmware operation
is added. Existing once-per-process login/block/record/CPU budgets remain.
The diagnostic logs only the recognized source ID, not credentials or opaque
metadata. If InField already supplies source 2, this is not a changed-source
experiment; the recorded source must qualify any result interpretation.

Forty-nine host tests pass, including fixed versus preserved login equality
outside source/checksum, credential preservation, rejection of unrecognized
sources and an authenticated source-4 session using source 4 for its single
block read while blocking repetition. This is an evidence-backed controlled
source experiment, not a demonstrated EC-82 remedy. Authentication rejection
still terminates the process without retry. Final live validation is pending.


For this final attempt the optional live-adapter listener window is bounded at
one hour (default unchanged), matching the simulator's manual-test window.
Previously several untouched reservations expired before the owner could
connect. This only extends listening time: session deadlines, connection limits,
UART ownership checks and all one-use read/authentication budgets are unchanged.


## Final batch attempt: genuine source is already 2; first block timed out

The owner submitted the real login. Identification and the real CPU query
validated, then InField supplied recognized WinLoad source 2. The normal
filtered login therefore had the same source as the previous forced-IP
baseline, and the panel accepted authentication. The source-preservation
option did not create a changed-source A/B trial. The manufacturer's source-4
builder exists, but it was not evidence that this running client supplied 4.
No source-ID remedy for EC 82 can be inferred from this run.

The block-0000 request then timed out. The response parser received 37 bytes
containing one valid E-class live event and no matching read response. The
record query was never reached. This is a different observed failure point
from the preceding two batch attempts that returned the record promptly.
The event demonstrates received panel traffic, not successful delivery of
the requested block. Zero bridge write errors do not rule out dropped UART
input or other transport/session faults. Neither checksum translation, a
password error, wiring failure nor a need for firmware upgrade is established.
The trace does not itself establish which UI error the owner saw in this run.

The listener was stopped. Management read-back confirmed original gateway
0.4.0, UART 9600, raw client 0, zero write errors and connection counter 479.
Trial 3 is consumed and batch 1 exhausted; no automatic retry, alternate
password/source, record read, write, reset or firmware operation followed.

The next offline gate must distinguish intermittent first-read loss from the
separate prompt-record/EC-82 failure. Review the legacy bridge's bounded UART
receive buffer and synchronous Ethernet writes, session lifetimes and event/
reply interleaving before proposing more live activity. Any bridge changes
need isolated bench validation and identified hardware; the current gateway
was not reflashed. The previously observed 64-byte partial stream and this
event-only response make buffering/timing worth investigating, not diagnosed.

## Next single diagnostic: passive event quiet gate

After batch 1 exhausted its three attempts, the owner authorized one next live
test. The optional `--quiet-before-inventory` consumes the one-read budget before
passively receiving from the existing authenticated stream. It permits only
checksum-valid complete E-class events, waits for a 75 ms receive gap, and caps
the phase at 500 ms / 256 bytes. Unknown frames, partial frames at a gap, EOF,
or exhausted bounds stop the attempt without sending the read. Event contents
are neither logged nor forwarded. This tests timing, not a proven UART-loss fix.
The exact CPU-identification, login, block0000 and single type8 record budgets
remain unchanged; no writes, firmware transfer, reset or automatic retries.
Host tests cover fragmented/coalesced events and fail-closed cases. Live result
is pending. A receive gap does not establish electrical/UART quiet or health.

### Quiet-gate live result

One real trial authenticated successfully. Passive gate consumed one complete
E event (37 bytes), reaching its receive gap after 78 ms. Block0000 returned
a validated reply; the single type8 record reply arrived in 77 ms (37 bytes,
no buffered remainder). InField sent F4 at 297 ms and FF at 391 ms after the
record reply; FF remained blocked. Owner reported login. No stable-session
claim: the client disconnected, and the earlier record-stage failure remains
unresolved. Listener stopped after budgets consumed; gateway verified idle9600.
The first-read success does not establish that the quiet gate fixed its
intermittent timeout. No writes, resets or firmware transfers occurred.

### Owner-confirmed UI outcome: EC 82

The owner confirmed EC 82 after the quiet-gate trial. Accepted authentication
and checksum-valid read envelopes therefore did not produce successful InField
operation. The 77 ms record exchange and F4 at 297 ms distinguish this from
the earlier first-block timeout: increasing that read timeout or repeating
credentials has no support as an EC-82 remedy. Low status nibble 2 and count
field 0 remain semantically unverified; do not describe the record transfer
as successful inventory retrieval. Next offline work must establish the active
record decoder and required reply semantics/context, before changing the wire
format or requesting a further live trial. The quiet gate is not a proven fix.

## Extended online and installed-code review after confirmed EC 82

Reviewed 2026-12-03. Offline only; no panel connection or new listener.

### Online evidence and its limits

- [Paradox InField product page](https://www.paradox.com/products/cat_software/software.asp?CATID=9&SUBCATID=186)
  documents remote IP100/PCS and local 307USB/CV4USB connections and automatic
  transfer-speed adjustment. It does not document compatibility with an arbitrary
  transparent TCP bridge, nor explain this EC 82. Its displayed 5.6.69 differs
  from installed 5.6.75; this does not justify downgrading software.
- [Paradox IP150 family page](https://www.paradox.com/Products/CAT_GSMIPVOICE/IP.asp?CATID=3&SUBCATID=38)
  explicitly lists InField access and MG5050 compatibility for IP150+. This
  establishes a genuine supported interface, not functional equivalence of our
  synthetic IP module or a requirement to purchase one to continue research.
- [PAI source](https://github.com/ParadoxAlarmInterface/pai/blob/v3.8.1/paradox/interfaces/ip_interface/client_connection.py)
  inspected in the local 3.8.1 checkout leaves F5/FB handling unimplemented.
  Its normal monitoring/programming support therefore cannot establish complete
  InField support. Its F4 response also differs from the installed InField
  parser, as already demonstrated experimentally. Absence in PAI is not absence
  in the panel.
- Searches for the exact InField EC-82 wording, MG5050/82 and record-transfer
  names found no authoritative protocol explanation or reproducible fix.
  Reports involving real IP-module firmware/version restrictions describe
  different topologies. Do not apply their upgrade/downgrade/reset procedures
  to a Leonardo installation with no physical IP150.

### Installed-code checks and actionable limits

Rechecked the previously identified manufacturer routines against the unchanged
binaries. DLL 00627ABC builds the fixed record request, writes ten header bytes
at 00627B70..00627B7D, and copies a body only for action 4 at
00627B80..00627B9F. Action 3 is the observed read. At 00627BCB..00627BDC it
explicitly sets expected response size 0x25 and command class C0. This supports
keeping the 37-byte response bound. The variable serializer's 4227-byte formula
is not a correction for this fixed serializer.

DLL 00627BF4 dispatches action 3 to 00627DA0; the latter validates checksum and
copies 26 bytes starting at packet offset 10 at 00627E3D..00627E73. It does not
itself prove the body is valid inventory data, decode count-zero as failure,
or assign a record error meaning to low nibble 2. No real opaque body was
retained, decoded or inspected during this review.

The executable contains a separate MG send path at 00AE5D1C. Its C8 branch at
00AE5EEE..00AE5F43 consults the current command and state and follows a different
completion path from ordinary commands; its validator at 00AE7304 additionally
checks current-command fields. This is evidence that session context matters,
not proof that these functions were active in the failed live transaction.
The running handler must be established before changing its presumed contract.

The login builder at DLL 00620088 conditionally writes metadata at offset 12
and source 4 at offset 33 only when object flag A0 is set
(0062016A..0062019A). The old shorthand that this builder 'uses source 4' must
not be interpreted as a universal requirement. Actual observed InField source
was 2, and source preservation did not change it. No forced-source-4 trial is
justified by this static branch.

PAI's IP response flags also differ from this narrow adapter in some paths.
That is a compatibility question, not an identified fix: several preceding
replies were accepted with the existing envelope. Do not mirror arbitrary
flags, fabricate catalogue contents, substitute success/status values or widen
record delivery without validating the active manufacturer's handler.

### Decision and next gate

No new wire correction is supported by this review, so no further live login
is requested and no firmware, settings, outputs or gateway software changed.
The retained quiet gate is a bounded diagnostic, not an EC-82 remedy.

The next useful experiment is software-only: identify the active record
completion/validation handler using fictional credentials and a synthetic
panel, recording only code locations, fixed control fields and return/result
codes. No raw packet, credential, memory dump or product-data body should be
captured; built-in hex-stream logging is unsuitable. First validate any tracing
tool offline and ensure it has no panel backend. If the result demonstrates a
specific adapter defect, implement and regression-test that defect before
opening a fresh, explicitly bounded live attempt. A genuine reference
transaction is another valid source of evidence if hardware later becomes
available; none is currently available here.

## 2026-12-04: runtime trace and held-connection experiment (simulator only)

All of this used actual InField 5.6.75 against `infield_simulated_panel.py`
with fictional credentials and zero-filled data. No panel or gateway was used.

`scripts/infield_trace.py` (Frida, pinned in
`scripts/requirements-infield-trace.txt`) attaches to InField only after the
binary hashes match. It records probe names, static code addresses, result
codes, command bytes, lengths and Winsock error numbers. It captures no frames,
credentials or record bodies, refuses to run beside a listener on port 10000,
and makes InField connections to ports 10000-10002 fail.

```powershell
python scripts/infield_simulated_panel.py --key-file secrets.infield-proxy.secret --bind PC-ADDRESS --record-mode status2-empty
python scripts/infield_trace.py
```

| Observation | Meaning |
| --- | --- |
| None of the four `ParadoxNetwork.dll` record probes fired | The DLL record parser analysed earlier is not on this path |
| `TMG5KCommunicator.PrepareUploadRecord` builds C8; `ProcessUploadRecordResult` (00AEB004) returned 0 while bytes arrived, then 2 | The synthetic type-8 reply is accepted, status nibble 2 and count 0 included |
| F4 about 250 ms and FF about 355 ms after the C8 request, then another 0x50 read on the same socket | InField goes on using the connection after F4/FF |
| The adapter had closed on FF; a retry about 13 s after the C8 request failed with Winsock 10053 | `TNXBlockDevice.OnProcessStatus` to `TGen_Com.OnGenComPortError` raised result 0x30 |
| Result 0x30 in window message 0x5AB selects the dialog number in 00BF4634 | 0x30 is shown as EC 82; 0x40 would be EC 83 |

Experiment (`--hold-after-record`, simulator only, no live-adapter option):
after the record reply, acknowledge F4 without releasing the session, leave FF
unanswered and keep the connection. InField then sent block reads about every
250 ms, each accepted, and the owner reported that it logged in. This continued
for about 8 s until the simulator's own limit of 32 reads blocked the next one
and closed the connection.

Not established: what FF means or whether it expects a reply later; behaviour
beyond about 8 s; anything on the live panel. Earlier live runs showed the same
F4/FF order before EC 82, which makes the same cause likely, but no live run
was traced. Firmware transfer remains unimplemented and untested.

Stability: during tracing, Windows recorded one InField crash (09:33:19,
exception 0xC0000409, unknown module) and one hang (09:40:02, during
discovery). Neither cause is known; the tracer modifies the running process and
is not ruled out. The experiment run itself was traced without either.

Next gate: decide the live session bounds. Holding after F4 means continuous
panel polling through an authenticated session, which needs a time limit, a
read limit and the owner's approval before any live use. First extend the
simulator run past the 32-read limit.

### First bounded live attempt: login not reached

Discovery against the panel completed. InField then opened a second connection
that closed without sending any request, and showed EC 82. The login budget was
not used; the held-session code was not reached. Gateway read-back afterwards:
0.4.0, UART 9600, PAI not connected, no write errors.

InField had not been restarted since the 267 s simulator session and still held
that session's socket (never closed after Disconnect). Leftover InField state is
a suspect, not an established cause: connections were not timestamped. The
adapter now logs accept and close times. Start live attempts with a freshly
started InField.

### Second bounded live attempt: held session worked

With a freshly started InField, on the real panel through the unchanged 0.4.0
gateway at 9600: real login accepted, one passive event consumed by the quiet
gate, block 0000 and the type-8 record (status 2, number 0, count 0, 92 ms)
returned. InField sent F4 and FF, both held, then 102 status reads were
answered over about 34 s. At the owner's Disconnect it sent FF; with no read for
3 s the adapter released the panel and stopped. No read was blocked or failed.
Afterwards: UART 9600, raw client 0, no write errors.

This is one live session of about 35 s after the record reply. It establishes
that holding the connection avoids the earlier EC 82 at that step on this panel.
It does not establish long-session stability, the meaning of the record's count
0, or anything about firmware transfer. The single-use allowance is consumed.

### Start Upgrade against the simulator (no panel)

Owner pressed Start Upgrade with
`MG5050_PID91h_V7_16_000_RF_V3_50_030.PUF` against the simulator only.

- InField keeps the monitoring session polling and opens a second connection.
  A one-connection server never answers it (InField gave up after 30 s), so the
  simulator now serves connections in parallel. The live adapter still serves
  one, and would stall at "Connecting".
- First upgrade connection: F0, F2, F3, FA selector 0, identification; about 3 s
  later InField sent F0 again on the same connection, which was rejected. Cause
  of the wait and repeat unknown.
- Retry: sign-in, StartCommunication with source ID 1, login, then a block read
  at 0x0E2A, blocked. InField stayed on "Connecting" for about 64 s, then showed
  "An error occured while connecting to product" (Error Code 3).

`--explore-reads` (simulator only) answers any well-formed block read with
fictional zeros and logs the address.

With 0x0E2A answered (simulator only), the upgrade connection went through
identification, StartCommunication, login and that read, then within a few
milliseconds sent a 37-byte serial command 0x60. It was blocked and the
connection closed.

What 0x60 means is **not verified**:

- Inferred: a panel memory write. PAI has a commented-out dispatch of 0x60 to
  `WriteEEPROM`, beside its 0x50 `ReadEEPROM`, but no definition of that message.
- A static search of InField did not locate the code that builds the frame. The
  address and contents were not logged.

Until shown otherwise, treat 0x60 as a write: InField would change panel data
while still showing "Connecting", before any formatting or transfer step. It
must not be forwarded to a real panel. Answering the zero-filled 0x0E2A may
also have steered InField differently from a real panel. No format or transfer
command has been seen. Nothing here validates the firmware file or an upgrade.

`--ack-writes` (simulator only) answers 0x60 after a block read on the same
connection, up to 64 per connection. It logs byte 1 and bytes 2..3, taken to be
the address as in the 0x50 read, and never the data. The reply (header echoed,
zero data) is a **guess**; whatever InField does next may not match its
behaviour with a real panel. Nothing is stored, and the live adapter has no
such path.

Result of one run with `--ack-writes` (simulator only, no tracer):

- The first upgrade connection again repeated F0 after identification and was
  rejected; InField retried about 32 s later.
- Retry: login, read 0x0E2A, one 0x60 with byte 1 = 0x00 and address field
  0x0E2A, i.e. the block just read.
- After the guessed reply InField sent a 37-byte 0x70. PAI uses a 0x70 from the
  PC as close-connection; its fields here were not logged. The simulator blocked
  it and closed that connection (about 4 s after it opened).
- InField then stayed on "Connecting" for more than 4 minutes without opening
  another connection, while the monitoring connection kept polling.

This does not show whether 0x70 is InField's normal next step or its reaction to
the guessed reply. `--ack-writes` now logs bytes 1..3 of a 0x70 that follows a
simulated write, sends no reply and keeps that connection open for up to 600 s
of silence.

Next run, with the 0x70 left unanswered (simulator only):

- Same path: F0 repeat on the first attempt, then on the retry login, read
  0x0E2A, 0x60 to 0x0E2A.
- InField sent 0x70 with bytes 1..3 = 00 05 00. PAI's close-connection frame
  starts 70 00 05.
- With no reply it sent the same header again, four times in under two minutes as of
  the last reading (spacing estimated from the monitoring polls, about 30 s).
  No other command arrived and the screen stayed on "Connecting".

So InField appears to wait for an answer to 0x70. What a panel answers is not
known here.

### Where the upgrade mapping stops

Stopped here by agreement. Observed against the simulator only: login, read
0x0E2A, 0x60 to 0x0E2A, 0x70. "Formatting" and "Transferring" were never
reached. The 0x0E2A data and the 0x60 reply were invented, so the order after
the read may differ on a real panel. Going further needs real reply formats from
a trustworthy source, such as a recording of a genuine upgrade; guessing more
replies would only test the guesses. No upgrade has been attempted on the real
panel, and nothing here shows the firmware file suits it.

### Offline: what InField may expect after 0x70

Upgrading is the owner's priority, through the network adapter. Static reading
only; none of this is confirmed at run time.

- ParadoxNetwork.dll builds a frame starting 70 00 05 at 0x628D84 and 0x6E6270.
  The first then records an expected reply length (37, or 5 in a short mode) and
  expected first byte 0x70. Whether either runs during an upgrade is unknown.
- InField.exe's MG reply check (0x00AE7304) accepts a class-7 reply on its first
  byte class and checksum, and a class-6 reply when bytes 2..3 echo the address,
  which the guessed 0x60 reply did. Earlier traces show that check running only
  for the monitoring connection, not the upgrade one.

`--answer-close` (simulator only) therefore answers 0x70 with a 37-byte frame
starting 0x70, zero data. It is a guess. Two tracer probes record whether either
DLL serializer runs.

Result of one traced run with `--answer-close` (simulator only):

- The monitoring connection had already ended at the simulator's 900 s session
  limit (InField reported EC 82 then), so only the upgrade connections were live.
- Same F0 repeat on the first attempt; retry 32 s later.
- Retry: login, read 0x0E2A, 0x60, 0x70. After the guessed 0x70 reply InField
  did not resend 0x70, so it apparently took the reply. It then sent nothing
  further in the traced time, with the TCP connection still open.
- Neither DLL probe (0x628D84, 0x6E6270) fired: that library code is not what
  sends this 0x70, and the static reading above does not explain this path.

Unknown: what InField waits for next, and whether the dead monitoring
connection affected it.

Repeat with a live monitoring connection (simulator only, traced): same path.
After the guessed 0x70 reply InField sent nothing more on the upgrade connection
for over two minutes, both connections stayed open, monitoring kept polling, and
the tracer saw no error code and neither library probe. So the expired monitor
was not why the previous run went quiet. What InField waits for is unknown.

### Offline: finding the code that drives the upgrade

The network thread only forwards a buffer (field +0x10C, sent from 0x0087C750).
Code on another thread must use the connection class's virtual methods to fill
it. The tracer now records callers of seven of them (open 0x008762B4, close
0x008771CC, 0x00876CD8, 0x008768FC, 0x008769E8, TxRaw 0x00876EC0, 0x0087DA10);
no data is read. All 24 probes installed on a running InField. Which of them the
upgrade uses is not yet known.

### The upgrade driver (found by trace, then read offline)

In a traced simulator run the connection probes showed a separate upgrade
thread (InField's `TProduct.Execute_TaskBegin`, 0x00A712F0). Its first stage is
logged as "EnterProgramming". Static reading of what it calls:

- Log in (0x009BC6E0).
- Read the block, then replace 3 bytes in it and send it back as command 0x60
  (0x009BCE28). So **0x60 is a write**, by InField's own code. The address comes
  from a configuration string; 0x0E2A was seen. The meaning of the 3 bytes is
  unknown.
- A reply is accepted as success when its checksum is right and its first byte
  has high nibble 6. The simulator's guessed reply meets that.
- Wait about 2 s, close with 0x70 (0x009BC9E0), and return the write's result.

If that result is success, the log strings name these later stages per product
area: EnterProg, Validate, Format, Initialize, ValidateFormat, Programming,
ValidateProgramming, ExitProg, then ExitProgramming and Disconnect. In this run
the upgrade thread had ended about 20 s after 0x70 with no further traffic; why
is not yet known. New probes record each step's result and only the log lines
beginning `TProduct.Execute_TaskBegin`. All 29 probes install.

Step results from the next traced run (simulator only):

| Stage | Result |
| --- | --- |
| Connect (first attempt) | retried after about 31 s |
| SelectPart | Success |
| Login, block read, 3-byte write, close | each returned success |
| EnterProgramming | Success |
| Then | `ExitProgramming`, `END` |

No product area was entered: no EnterProg, Format or Programming line, and no
further traffic. So InField finished the task after the first stage. Static
reading shows the per-part loop is skipped when there is no part, or no part
flagged for work (field +0x41C). Why is unknown; the simulated panel's invented
versions and zero-filled block are candidates. The screen's final state was not
yet reported.

The upgrade screen stayed on "Connecting" after the task ended (owner's
screenshot).

Offline: after SelectPart, InField's task asks each processor entry of the
selected product whether it is to be upgraded (stored at part field +0x41C) and
only then walks its areas. The deciding code is behind a run-time callback.
New probes record the callback address, each part's choice, the part and area
counts and each area's skip flag. `--rf-version` lets the simulator report a
second-processor version; the simulated main version already matched the real
panel, and the boot version is not simulated. So invented versions are only one
possible cause. All 34 probes install.

Traced run with `--rf-version` (simulator only). InField showed RF 3.15.001:
the simulator had encoded the middle number as decimal 21, which InField prints
in hexadecimal. Fixed afterwards.

- Parts 0, 1 and 2 of 4 were chosen for upgrade.
- EnterProgramming succeeded. Part 0 has one area, not flagged to skip.
- No `EnterProg` line followed; the loop ended and InField logged
  `ExitProgramming`, `END`.

Static reading of the code between those two points: InField looks up the
firmware data for the area (0x00A703E8) using the area type and several bytes it
holds about the product; when nothing is found it sets result 0x65 and leaves
without programming. This path fits the trace but was not itself probed. Which
panel replies supply those bytes is not yet known; the boot version, which the
simulator does not report, is a candidate.

Offline: the lookup at 0x00A703E8 dispatches on area type (type 1 goes to
0x009B82DC and 0x009B7CC0), which compares a version object against fixed
thresholds and picks a different firmware-file class for each range. So the file
is chosen from version numbers InField holds. Which replies supply them is
easier to observe than to trace statically: new probes record the area type and
version arguments, the chosen file name and the section count. All 37 install.

Traced run with the lookup probes (simulator only): one lookup, area type 1,
with version arguments 0,0,0 (then 1,0,0), and no file found. So InField held a
zero version at that point. PAI's identification reply layout puts a bootloader
version in bytes 18..20, which the simulator left zero; the same layout matches
the simulator's product, main version and zero serial as InField displays them.
`--boot-version` now fills those bytes. Whether InField's zero version is this
field is an inference until a run shows the arguments change.

Run with `--boot-version 2.06.002` (simulator only): **InField reached
formatting.**

| Stage | Result |
| --- | --- |
| Part choice | part 0 not chosen; parts 1 and 2 chosen |
| EnterProgramming | Success |
| Part 1 lookup, area type 1, versions 2,6,2 | firmware data found, 1 section |
| EnterProg | Success |
| Validate | Success |
| Format | sent a 17-byte serial command 0xA5, blocked by the simulator |
| Format | Timeout after 60 s; task ended, Error Code 4 |

So the zero version was the bootloader field. InField's strings call 0xA5 a
bootloader protocol command; on a real panel this stage is expected to erase
firmware (inferred from its name, not verified). Nothing was erased or written:
there is no panel behind the simulator, and the live adapter forwards neither
0x60, 0x70 nor 0xA5. The lookup probe printed the first characters of the
firmware data as `????`; it now reports only whether data was found.

### Bootloader commands, read offline

From `TBoot_2_02_000` in InField. Not observed against a real panel. Frames are
`A5`, length (two bytes, low first), command, data, checksum.

| Step | Command | Request bytes | What InField checks in the reply |
|---|---|---:|---|
| Format | 0x30 | 17 | 18 bytes: byte 4 = 0; byte 6 gives the block size, (n+1)×16; byte 11 erase wait in seconds; byte 13 equals request byte 15 |
| ValidateFormat | 0x36 | 13 | 6 bytes: byte 4 = 0 |
| Initialize | 0x40 | 6 | no panel reply expected; the network module answers one zero byte; byte 4 selects a rate |
| Programming | 0x11 or 0x31 | block size + 7 | 6 bytes: byte 4 = 0; bytes 4..5 of the request are the block index |
| ValidateProgramming | 0x32 | 15 | 6 bytes: byte 4 = 0 |
| ExitProg | 0x33 | 5 (last byte 0xDD, no checksum) | no panel reply expected |

The connection layer itself rejects a reply whose first byte has high nibble E.
A sixth command, 0x41, is built by one routine but sent through a method that
does nothing on a network connection.

The simulator's `--ack-bootloader` (needs `--ack-writes`) answers these frames
with guessed replies after a simulated write on the same connection. It reports
a 256-byte block size, which is a guess, discards block data unread, and logs
only the command, length and block index. The live adapter is unchanged and
forwards none of them.

First simulator run with these replies: InField reported success for Format,
Initialize, ValidateFormat and a second Initialize. It then sent the network
rate command with 0x83, which the simulator refused. `TConnectionIP.DoInit`
substitutes that byte for 57600 ("Do to patch value=1") and requires it echoed;
the simulator now does so with `--ack-bootloader`. A live adapter would have to
set the gateway to 57600 for it.

### Both firmware parts transferred (simulator)

| Step, for each of the two firmware parts | Result reported by InField |
|---|---|
| Format, Initialize, ValidateFormat, Initialize | Success |
| Programming: 484 blocks of 256 bytes | Success |
| ValidateProgramming, ExitProg | Success |

InField then took up a third part that is not firmware (area type 3). EnterProg
and Validate-stage identification followed, then it repeated the start
handshake on the same connection, which the adapter allows only once; the
session closed there. The simulator now allows repeats with `--ack-bootloader`.
The live adapter keeps one start and one login per connection.

This shows only that InField accepts the guessed replies. No data was checked
or stored, the block size was chosen by the simulator, and a panel may answer
differently.

### Upgrade task ran to its end (simulator)

With repeats allowed, InField ran the whole task. Both firmware parts again
reported success (968 blocks in total). It then repeated identification, start
and login, read the block at 0x0E2A, sent 0x70 and closed with F4 and FF. For
the non-firmware part no bootloader command and no further 0x60 write was seen.
The last steps logged were `ExitProgramming - Result=No cheked` (InField's
spelling) and `END`. InField then showed "Transfer completed successfully!"
(owner's screenshot), while connected to the simulator.

The reads behind those last steps returned fictional zeros, so the behaviour of
`ExitProgramming` against real panel memory is unknown.

### Longer held session (simulator, no tracer)

With the simulator-only limits raised to 4,000 reads and 4,500 messages (the
900 s session deadline unchanged), one session ran for about 267 s after the
record reply: 1,065 reads answered, none more than 283 ms apart, and no blocked
command. The owner saw no error, then clicked Disconnect and saw no error.

At Disconnect InField sent only FF (16 bytes), left unanswered, then nothing
more. It had not closed the TCP connection when the simulator's 60 s idle
timeout closed its end. So the same FF is followed by further reads after the
record reply and by silence on Disconnect. A live adapter therefore cannot
release the panel on FF alone; it needs a short idle release after FF, which
cancels if reads resume. Reads arrived every 250 ms, so a few seconds of
silence is a clear margin in this simulation; live timing is not measured.

All replies were zero-filled fixtures. Live panel replies, live events mixed
into the stream and a session past 267 s remain untested.
