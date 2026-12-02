# InField network identification experiment

Date: 2026-12-02. Identification only; NOT an upgrade implementation.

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
