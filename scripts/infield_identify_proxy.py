"""Local InField identification experiment. NOT a firmware upgrade proxy.

Wire layout/AES interoperability reference: ParadoxAlarmInterface/pai 3.8.1,
paradox/connections/ip/parsers.py and paradox/lib/crypto.py (EPL-2.0).
Default: only the exact legacy InitiateCommunication query reaches the panel.
An opt-in additionally permits one strictly validated StartCommunication query.
Separate opt-in permits one identity-matched application login per process.
"""
from __future__ import annotations

import argparse
import hmac
import os
from pathlib import Path
import socket
import time

from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes

IDENTIFY = bytes([0x72]) + bytes(35) + bytes([0x72])
IDENTIFY_VARIANT_ONE = bytes([0x72, 1]) + bytes(34) + bytes([0x73])
MAX_PAYLOAD = 512


# Owner-approved bounds for holding a live session after the record reply.
HOLD_SECONDS = 60
HOLD_READS = 300
HOLD_FF_RELEASE = 3
HOLD_MESSAGES = 400


def session_note(number, event, started=None):
    """Timing line for one frontend connection; no addresses or contents."""
    stamp = time.strftime("%H:%M:%S")
    elapsed = "" if started is None else f" after {round((time.monotonic() - started) * 1000)} ms"
    return f"{stamp} connection {number} {event}{elapsed}"


def transpose(data: bytes) -> bytes:
    return b"".join(data[offset + row:offset + 16:4]
                    for offset in range(0, len(data), 16) for row in range(4))


def crypt(data: bytes, key: bytes, *, decrypt: bool = False) -> bytes:
    if not key or len(data) % 16:
        raise ValueError("Invalid crypto input")
    cipher = Cipher(algorithms.AES(key[:32].ljust(32, b"\xee")), modes.ECB())
    worker = cipher.decryptor() if decrypt else cipher.encryptor()
    return transpose(worker.update(transpose(data)) + worker.finalize())


def encode(kind: int, command: int, payload: bytes, key: bytes,
           *, encrypted: bool = True, subcommand: int = 0, flags: int = 0) -> bytes:
    if len(payload) > MAX_PAYLOAD:
        raise ValueError("Oversize payload")
    header = bytearray(b"\xee" * 16)
    header[0] = 0xaa
    header[1:3] = len(payload).to_bytes(2, "little")
    header[3:10] = bytes([kind, (flags & 0xfe) | int(encrypted), command,
                          subcommand, 0, 3 if kind in (1, 2) else 0, 0])
    wire = crypt(payload + b"\xee" * (-len(payload) % 16), key) if encrypted else payload
    return bytes(header) + wire


def read_exact(connection: socket.socket, size: int, timeout: float = 4) -> bytes:
    result = bytearray()
    # One absolute deadline, not a timeout renewed by each trickled byte.
    deadline = time.monotonic() + timeout
    while len(result) < size:
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise TimeoutError("Frame deadline")
        connection.settimeout(remaining)
        chunk = connection.recv(size - len(result))
        if not chunk:
            raise EOFError("Connection closed")
        result.extend(chunk)
    return bytes(result)


def read_message(connection: socket.socket, key: bytes, idle: float = 60,
                 max_payload: int = MAX_PAYLOAD) -> tuple[bytes, bytes]:
    # Allow user interaction / normal 10-second keep-alive gaps, while bounding
    # partial-frame delivery separately from the idle wait.
    header = read_exact(connection, 1, timeout=idle) + read_exact(connection, 15)
    size = int.from_bytes(header[1:3], "little")
    if header[0] != 0xaa or size > max_payload:
        raise ValueError("Invalid IP frame")
    encrypted = bool(header[4] & 1)
    wire_size = (size + 15) // 16 * 16 if encrypted else size
    wire = read_exact(connection, wire_size)
    return header, (crypt(wire, key, decrypt=True)[:size] if encrypted else wire)


def identification_allowed(kind: int, command: int, payload: bytes) -> bool:
    return (kind, command) in ((3, 0xf5), (4, 0)) and payload == IDENTIFY


def canonical_identification(kind: int, command: int, payload: bytes):
    if identification_allowed(kind, command, payload):
        return IDENTIFY
    # DLL CPUIdentifyMessage dispatch at 0x61EA88 -> VMT+C8 ->
    # 0x621074 builds this distinct query. Never substitute panel identity.
    if (kind, command) == (4, 0) and payload == IDENTIFY_VARIANT_ONE:
        return IDENTIFY_VARIANT_ONE
    return None


def configure_immediate_acks(connection, ws_api=None):
    """Windows per-socket ACK frequency; no registry or global setting changes.

    Microsoft WinSock SIO_TCP_SET_ACK_FREQUENCY (0x98000017), input structure
    TCP_ACK_FREQUENCY_PARAMETERS containing one UCHAR. Fail closed on rejection.
    ws_api injection is for host tests, including non-Windows CI.
    """
    if os.name != "nt" and ws_api is None:
        raise OSError("Immediate ACK option requires Windows")
    import ctypes
    from ctypes import wintypes
    ws = ws_api if ws_api is not None else ctypes.WinDLL("Ws2_32")
    ws.WSAIoctl.argtypes = [ctypes.c_size_t, wintypes.DWORD, ctypes.c_void_p,
                           wintypes.DWORD, ctypes.c_void_p, wintypes.DWORD,
                           ctypes.POINTER(wintypes.DWORD), ctypes.c_void_p, ctypes.c_void_p]
    ws.WSAIoctl.restype = ctypes.c_int
    ws.WSAGetLastError.restype = ctypes.c_int
    connection.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    frequency = ctypes.c_ubyte(1)
    returned = wintypes.DWORD()
    result = ws.WSAIoctl(connection.fileno(), 0x98000017, ctypes.byref(frequency),
                         ctypes.sizeof(frequency), None, 0, ctypes.byref(returned), None, None)
    if result != 0:
        raise OSError(ws.WSAGetLastError(), "Per-socket ACK frequency rejected")


class PanelSession:
    """One lazy raw TCP stream for application handshake/login/read continuity."""
    frame_classes = (0, 1, 5, 7, 0xc, 0xe)  # Reply classes consumed as whole frames.

    def __init__(self, host: str, port: int, *, immediate_acks=False):
        self.host, self.port = host, port
        self.connection = None
        self.pending = bytearray()
        self.immediate_acks = immediate_acks

    def close(self):
        if self.connection is not None:
            self.connection.close()
            self.connection = None
        self.pending.clear()

    def await_event_quiet(self):
        """Passive, bounded event-only drain; never sends or logs frame contents."""
        if self.connection is None:
            raise ValueError("Quiet gate requires existing authenticated stream")
        started = time.monotonic()
        deadline = started + 0.5
        received = len(self.pending)
        events = 0
        if received >= 256:
            raise ValueError("Passive pending byte bound")
        while True:
            while len(self.pending) >= 37:
                frame = self.pending[:37]
                if frame[0] >> 4 != 0xe or sum(frame[:-1]) % 256 != frame[-1]:
                    raise ValueError("Unexpected frame at passive quiet gate")
                del self.pending[:37]
                events += 1
            remaining = deadline - time.monotonic()
            if remaining <= 0 or received >= 256:
                raise TimeoutError("Passive quiet gate bound")
            self.connection.settimeout(min(0.075, remaining))
            try:
                chunk = self.connection.recv(min(256 - received, 256))
            except socket.timeout:
                if self.pending or time.monotonic() >= deadline:
                    raise TimeoutError("Incomplete or busy passive event stream")
                print(f"Passive quiet gate: events={events} received_bytes={received} "
                      f"elapsed_ms={round((time.monotonic() - started) * 1000)}", flush=True)
                return
            if not chunk:
                raise EOFError("Panel stream closed at quiet gate")
            self.pending.extend(chunk)
            received += len(chunk)

    def exchange(self, payload: bytes, expected, timeout=3):
        self.observation = {"received_bytes": len(self.pending), "valid_frame_classes": {},
                            "c_headers": [], "record_headers": []}
        try:
            return self._exchange(payload, expected, timeout)
        except (OSError, EOFError, ValueError):
            # Only framing/control metadata; never data, serial IDs or codes.
            print(f"Panel frame diagnostics: {self.observation}", flush=True)
            raise

    def _exchange(self, payload: bytes, expected, timeout):
        if self.connection is None:
            self.connection = socket.create_connection((self.host, self.port), timeout=3)
            if self.immediate_acks:
                configure_immediate_acks(self.connection)
                print("Gateway TCP immediate ACK option accepted for this socket", flush=True)
        self.connection.sendall(payload)  # Exactly one request, never resent.
        deadline = time.monotonic() + timeout
        received = len(self.pending)
        while True:
            # MG5050 legacy application packets are 37 bytes. Events may arrive
            # between replies, or the first bytes may be a partial idle event.
            # Search only bounded buffered data; never log any packet contents.
            while len(self.pending) >= 37:
                candidate = bytes(self.pending[:37])
                if (sum(candidate[:-1]) % 256 == candidate[-1]
                        and candidate[0] >> 4 in self.frame_classes):
                    frame_class = candidate[0] >> 4
                    classes = self.observation["valid_frame_classes"]
                    classes[frame_class] = classes.get(frame_class, 0) + 1
                    if frame_class == 0xc and len(self.observation["c_headers"]) < 3:
                        self.observation["c_headers"].append(
                            {"opcode": candidate[0], "length": int.from_bytes(candidate[1:3], "big"),
                             "action": candidate[3]})
                    if candidate[0] >> 4 == 0xc and candidate[1:4] == bytes.fromhex("002503"):
                        headers = self.observation["record_headers"]
                        if len(headers) < 3:
                            headers.append({"type": int.from_bytes(candidate[4:6], "big"),
                                            "number": int.from_bytes(candidate[6:8], "big"),
                                            "count": int.from_bytes(candidate[8:10], "big")})
                    # Consume a complete unrelated event as a frame; do not
                    # accidentally match an inner zero-filled event window.
                    del self.pending[:37]
                    if expected(candidate):
                        return candidate
                else:
                    del self.pending[:1]
            if received >= 1024:
                raise ValueError("Panel framing bound exceeded")
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError("Panel response deadline")
            self.connection.settimeout(remaining)
            chunk = self.connection.recv(min(256, 1024 - received))
            if not chunk:
                raise EOFError("Panel stream closed")
            self.pending.extend(chunk)
            received += len(chunk)
            self.observation["received_bytes"] = received


def exchange_panel(host, port, payload, expected, timeout, transport=None):
    if transport is not None:
        return transport.exchange(payload, expected, timeout)
    with socket.create_connection((host, port), timeout=3) as panel:
        panel.sendall(payload)
        return read_exact(panel, 37, timeout=timeout)


def panel_identification(host: str, port: int, payload: bytes, *, transport=None) -> bytes:
    if payload not in (IDENTIFY, IDENTIFY_VARIANT_ONE):
        raise ValueError("Blocked non-identification request")
    reply = exchange_panel(host, port, payload,
                           lambda p: p[0] >> 4 == 7 and p[1] == 0xff, 1, transport)
    if sum(reply[:-1]) % 256 != reply[-1] or reply[0] >> 4 != 7 or reply[1] != 0xff:
        raise ValueError("Invalid panel identification response")
    return reply


def start_allowed(kind: int, command: int, payload: bytes) -> bool:
    # PAI 3.8.1 hardware/parsers.py StartCommunication, zero user ID.
    # Source ID is a one-byte field, not a command or credential. Preserve the
    # genuine client's value unchanged; do not substitute another identity.
    return ((kind, command) == (4, 0) and len(payload) == 37
            and payload[:2] == b"\x5f\x20" and payload[2:33] == bytes(31)
            and payload[34:36] == bytes(2)
            and sum(payload[:-1]) % 256 == payload[-1])


def panel_start(host: str, port: int, payload: bytes, *, transport=None) -> bytes:
    if not start_allowed(4, 0, payload):
        raise ValueError("Blocked invalid start query")
    reply = exchange_panel(host, port, payload,
                           lambda p: (p[0] >> 4 == 0 and p[4] == 65) or p[0] == 0x70,
                           2, transport)
    # MG5050 legacy application response only. Never log response contents:
    # they include the panel ID. No other model or bootloader is accepted.
    if sum(reply[:-1]) % 256 != reply[-1] or reply[0] >> 4 != 0 or reply[4] != 65:
        raise ValueError("Invalid MG5050 start response")
    return reply


def login_allowed(payload: bytes, passport: bytes, source: int) -> bool:
    # PAI 3.8.1 spectra_magellan/parsers.py InitializeCommunication. Password
    # bytes 10:12 remain opaque, are never logged, and are forwarded unchanged.
    if not (len(payload) == 37 and len(passport) == 37 and payload[0] == 0
            and payload[4] == 65 and payload[4:10] == passport[4:10]
            and sum(payload[:-1]) % 256 == payload[-1]):
        return False
    # Manufacturer InField 5.6.75 ParadoxNetwork.dll, installer-login builder
    # 0x620088: copy cached application buffer, insert PC password at 10:12;
    # optional modem-response byte 12 and source 4 at byte 33. Preserve the
    # real request. Unknown changes elsewhere never qualify as an echo.
    echo = bytearray(passport)
    echo[0] = 0
    echo[10:12] = payload[10:12]
    if payload[33] == 4:
        echo[12] = payload[12]
        echo[33] = 4
    echo[-1] = sum(echo[:-1]) % 256
    if payload == bytes(echo):
        return True
    return (payload[0] == 0
            and payload[1:4] == bytes(3) and payload[4:10] == passport[4:10]
            and payload[4] == 65 and payload[12] in (0, 0x19)
            and payload[13:33] == bytes(20) and payload[33] == source
            and payload[34:36] == bytes(2)
            and sum(payload[:-1]) % 256 == payload[-1])


def panel_login(host: str, port: int, payload: bytes, passport: bytes, source: int,
                *, transport=None) -> bytes:
    if not login_allowed(payload, passport, source):
        raise ValueError("Blocked invalid login shape")
    reply = exchange_panel(host, port, payload, lambda p: p[0] in (0, 0x10, 0x70),
                           3, transport)
    if sum(reply[:-1]) % 256 != reply[-1]:
        raise ValueError("Invalid login reply checksum")
    return reply


def canonical_login(payload: bytes, passport: bytes, *, preserve_source=False):
    """Build only PAI's normal application login; discard extra client metadata.

    Credential bytes are taken unchanged from the manufacturer-verified offsets.
    This cannot request a special mode, reset, firmware write or user-code login.
    """
    if not (len(payload) == len(passport) == 37 and payload[:4] == bytes(4)
            and passport[4] == 65 and payload[4:10] == passport[4:10]
            and payload[34:36] == bytes(2)
            and sum(payload[:-1]) % 256 == payload[-1]):
        return None
    # Exact PAI 3.8.1 InitializeCommunication fields: matched identity,
    # opaque PC password, metadata 0x19, Winload_IP source 2; all else zero.
    query = bytearray(37)
    query[4:10] = passport[4:10]
    query[10:12] = payload[10:12]
    query[12] = 0x19
    # PAI common.py: Winload Direct/IP/GSM/Dialer = 1/2/3/4.
    # DLL 0x620088 conditionally selects dialer source 4; not universal.
    source = payload[33] if preserve_source else 2
    if source not in (1, 2, 3, 4):
        return None
    query[33] = source
    query[-1] = sum(query[:-1]) % 256
    return bytes(query)


def canonical_status_read(payload: bytes, *, allow_inventory_zero: bool = False, source_id=2):
    # PAI 3.8.1 MG/SP RAM status blocks 0..7 only. Never read arbitrary EEPROM
    # (which may contain access codes). Unknown metadata is not forwarded.
    if not (len(payload) == 37 and payload[:2] == b"\x50\x00"
            and payload[34:36] == bytes(2)
            and sum(payload[:-1]) % 256 == payload[-1]):
        return None
    address = int.from_bytes(payload[2:4], "big")
    if address not in range(0x8000, 0x8008) and not (allow_inventory_zero and address == 0):
        return None
    query = bytearray(37)
    query[:4] = payload[:4]
    if source_id not in (1, 2, 3, 4):
        return None
    query[33] = source_id
    query[-1] = sum(query[:-1]) % 256
    return bytes(query)


def record_upload_metadata(payload: bytes):
    # Installed WinLoad37 serializer 0x627ABC, RecordTransferMessage:
    # C8 00 25 action, then three big-endian words; upload action is 3.
    # Inspect only control parameters; forwarding requires the separate exact whitelist.
    if not (len(payload) == 37 and payload[:4] == b"\xc8\x00\x25\x03"
            and sum(payload[:-1]) % 256 == payload[-1]):
        return None
    return {"record_type": int.from_bytes(payload[4:6], "big"),
            "record_number": int.from_bytes(payload[6:8], "big"),
            "record_count": int.from_bytes(payload[8:10], "big"),
            "extra_nonzero_offsets": [i for i in range(10, 36) if payload[i]]}


def canonical_record_upload(payload: bytes):
    metadata = record_upload_metadata(payload)
    if metadata is None or (metadata["record_type"], metadata["record_number"],
                            metadata["record_count"]) != (8, 0, 248):
        return None
    query = bytearray(37)
    query[:10] = bytes.fromhex("c80025030008000000f8")
    query[-1] = sum(query[:-1]) % 256
    return bytes(query)


def record_reply_matches(reply):
    # Manufacturer WinLoad command decoder 0x61E920 masks with F0; low bits
    # are status, not part of the command class.
    return (len(reply) == 37 and reply[0] & 0xf0 == 0xc0
            and reply[1:6] == bytes.fromhex("0025030008")
            and int.from_bytes(reply[6:8], "big") in range(248))


def record_reply_metadata(reply):
    """Control fields only; a matching envelope is not semantic success."""
    if (not record_reply_matches(reply)
            or sum(reply[:-1]) % 256 != reply[-1]):
        raise ValueError("Invalid record reply envelope")
    return {"status_nibble": reply[0] & 0x0f,
            "record_type": int.from_bytes(reply[4:6], "big"),
            "record_number": int.from_bytes(reply[6:8], "big"),
            "count_field": int.from_bytes(reply[8:10], "big")}


def record_transport_metadata(transport, elapsed_ms):
    """Counts from bytes already received; never drain or expose buffered data."""
    result = {"exchange_ms": elapsed_ms, "received_bytes": None,
              "buffered_bytes": None}
    if isinstance(transport, PanelSession):
        result["received_bytes"] = transport.observation["received_bytes"]
        result["buffered_bytes"] = len(transport.pending)
    return result


def panel_record_upload(host, port, payload, *, transport=None):
    if canonical_record_upload(payload) != payload:
        raise ValueError("Blocked non-canonical record request")
    reply = exchange_panel(host, port, payload,
                           lambda p: (record_reply_matches(p) and p != payload) or p[0] == 0x70,
                           10, transport)
    if (sum(reply[:-1]) % 256 != reply[-1]
            or not record_reply_matches(reply) or reply == payload):
        print(f"Record reply rejected: opcode_class={reply[0] >> 4}; "
              f"checksum_valid={sum(reply[:-1]) % 256 == reply[-1]}", flush=True)
        raise ValueError("Invalid record-upload reply")
    return reply


def panel_status_read(host: str, port: int, payload: bytes, *, allow_inventory_zero=False,
                      transport=None, source_id=2) -> bytes:
    if canonical_status_read(payload, allow_inventory_zero=allow_inventory_zero,
                             source_id=source_id) != payload:
        raise ValueError("Blocked non-status read")
    reply = exchange_panel(host, port, payload,
                           lambda p: (p[0] >> 4 == 5 and p[2:4] == payload[2:4]) or p[0] == 0x70,
                           4, transport)
    if (sum(reply[:-1]) % 256 != reply[-1] or reply[0] >> 4 != 5
            or reply[2:4] != payload[2:4]):
        print(f"Read reply rejected: opcode_class={reply[0] >> 4}; "
              f"checksum_valid={sum(reply[:-1]) % 256 == reply[-1]}; "
              f"address_match={reply[2:4] == payload[2:4]}", flush=True)
        raise ValueError("Invalid status reply")
    return reply


class GatewayBaud:
    # 0=9600, 3=57600 and 4=115200 observed in InField display/traffic.
    # 1/2 remain provisional until corroborated; no firmware writes.
    RATES = {0: 9600, 1: 19200, 2: 38400, 3: 57600, 4: 115200}
    # Only on a gateway rebuilt to allow them: on a 16 MHz Leonardo they are sent
    # as 55556 and 57143, where "57600" is really 58824.
    TRIAL_RATES = (55556, 57601)

    def __init__(self, host: str, key_file: Path, admin_port: int = 10002):
        self.host, self.key_file, self.admin_port = host, key_file, admin_port
        self.restoration_needed = False

    def command(self, command: str) -> str:
        if command != "STATUS" and command not in {
                f"BAUD {r}" for r in (*self.RATES.values(), *self.TRIAL_RATES)}:
            raise ValueError("Disallowed management command")
        key = self.key_file.read_bytes().strip()
        with socket.create_connection((self.host, self.admin_port), timeout=3) as management:
            management.settimeout(3)
            management.sendall(key + b" " + command.encode("ascii") + b"\n")
            reply = bytearray()
            while len(reply) < 2048:
                part = management.recv(min(256, 2048 - len(reply)))
                if not part:
                    break
                reply.extend(part)
        return reply.decode("ascii")

    def status(self) -> dict:
        return dict(line.split(": ", 1) for line in self.command("STATUS").splitlines()
                    if ": " in line)

    def set_rate(self, rate: int) -> bool:
        fields = self.status()
        if (fields.get("Mode") != "UART" or fields.get("PAI connected") != "0"
                or fields.get("Firmware") != "0.4.0"):
            return False
        if fields.get("Baud") != str(rate):
            # Mark before sending: an acknowledgement can be lost after a change.
            self.restoration_needed = True
            if not self.command(f"BAUD {rate}").startswith(f"OK: Baud {rate}"):
                return False
        return self.status().get("Baud") == str(rate)

    def select(self, selector: int) -> bool:
        rate = self.RATES.get(selector)
        if rate is None or not self.set_rate(rate):
            return False
        print(f"UART read-back verified: selector={selector} actual_baud={rate}", flush=True)
        return True

    def restore(self) -> None:
        if self.restoration_needed:
            if not self.set_rate(9600):
                raise RuntimeError("Could not verify restoration to UART 9600")
            self.restoration_needed = False
            print("Gateway UART 9600 restoration verified", flush=True)


def _handle(connection: socket.socket, password: bytes, host: str, port: int,
           baud_controller=None, allow_start: bool = False, login_budget=None,
           canonical_login_mode: bool = False, status_reads: bool = False,
           inventory_budget=None, transport=None, record_budget=None, cpu_budget=None,
           preserve_client_source=False, quiet_before_inventory=False,
           hold_after_record=False, read_limit=32, message_limit=256,
           hold_seconds=None, hold_reads=None, ff_release=None, start_limit=1) -> None:
    transport_args = {"transport": transport} if transport is not None else {}
    key = password
    authenticated = False
    identifications = 0
    last_identification = None
    unsupported_rate_requests = 0
    starts = 0
    passport = None
    start_source = None
    panel_authenticated = False
    panel_source = 2
    reads = 0
    record_returned_at = None
    held = False
    held_reads = 0
    release_at = None  # Set by a held FF; cancelled by the next read.
    deadline = time.monotonic() + 900
    for _ in range(message_limit):
        if time.monotonic() >= deadline:
            break
        limits = []
        if held and hold_seconds is not None:
            limits.append((record_returned_at + hold_seconds, "held time limit"))
        if release_at is not None:
            limits.append((release_at, "no read after FF"))
        if limits:
            until, reason = min(limits)
            remaining = until - time.monotonic()
            try:
                if remaining <= 0:
                    raise TimeoutError(reason)
                header, payload = read_message(connection, key, idle=min(60, remaining))
            except TimeoutError:
                print(f"Held session released: {reason}; held reads={held_reads}", flush=True)
                return
        else:
            header, payload = read_message(connection, key)
        kind, command = header[3], header[5]
        encrypted = bool(header[4] & 1)
        print(f"IP request type={kind} command=0x{command:02x} bytes={len(payload)}", flush=True)
        if record_returned_at is not None:
            print(f"Client request after record reply: {int((time.monotonic() - record_returned_at) * 1000)} ms", flush=True)
        if not authenticated:
            if kind != 3 or command != 0xf0 or not hmac.compare_digest(payload, password):
                print("Authentication rejected; no panel connection", flush=True)
                return
            next_key = os.urandom(8).hex().upper().encode("ascii")
            # Same IP150-compatible auth layout as PAI; synthetic module metadata,
            # not a claim that a physical IP150 exists. Never changes panel identity.
            auth = b"\x00" + next_key + b"\x00\x20\x01\x20\x71\x00\x00\x00"
            connection.sendall(encode(1, command, auth, key, encrypted=encrypted, flags=0x38))
            key = next_key
            authenticated = True
            print("IP authentication succeeded", flush=True)
            continue
        identification = canonical_identification(kind, command, payload)
        if (kind, command) == (4, 0) and payload and payload[0] == 0xc8:
            query = canonical_record_upload(payload)
            if (query is not None and encrypted and panel_authenticated
                    and record_budget is not None and record_budget[0] > 0):
                record_budget[0] -= 1  # Before I/O; one query / one reply, no retries.
                print("Attempting approved type-8 record read once", flush=True)
                exchange_started = time.monotonic()
                reply = panel_record_upload(host, port, query, **transport_args)
                metadata = record_reply_metadata(reply)
                summary = record_transport_metadata(
                    transport, int((time.monotonic() - exchange_started) * 1000))
                connection.sendall(encode(2, command, reply, key,
                                         encrypted=True, subcommand=header[6]))
                record_returned_at = time.monotonic()
                print(f"Record reply control metadata: {metadata}", flush=True)
                print(f"Record transport counts: {summary}", flush=True)
                print("One structurally validated record reply returned; semantic success unconfirmed", flush=True)
                continue
        if (kind, command) == (4, 0) and payload and payload[0] == 0x50:
            inventory_request = len(payload) == 37 and payload[2:4] == bytes(2)
            inventory_enabled = (inventory_budget is not None and inventory_budget[0] > 0
                                 and encrypted)
            read_source = panel_source if preserve_client_source else 2
            query = canonical_status_read(payload, allow_inventory_zero=inventory_enabled,
                                          source_id=read_source)
            if held and hold_reads is not None and held_reads >= hold_reads:
                print(f"Held session released: read limit; held reads={held_reads}", flush=True)
                return
            permitted = inventory_enabled if inventory_request else status_reads
            if not permitted or not panel_authenticated or query is None or reads >= read_limit:
                if len(payload) == 37:
                    print(f"Blocked read address: 0x{int.from_bytes(payload[2:4], 'big'):04x}", flush=True)
                print("Read blocked: only authenticated, bounded RAM status blocks may pass", flush=True)
                return
            reads += 1
            if held:
                held_reads += 1
                release_at = None
            if inventory_request:
                # Consume before I/O. No retries following a lost response.
                inventory_budget[0] -= 1
                if quiet_before_inventory:
                    if transport is None:
                        raise ValueError("Quiet gate requires persistent transport")
                    transport.await_event_quiet()
                reply = panel_status_read(host, port, query, allow_inventory_zero=True,
                                          source_id=read_source, **transport_args)
            else:
                reply = panel_status_read(host, port, query, source_id=read_source, **transport_args)
            connection.sendall(encode(2, command, reply, key,
                                     encrypted=encrypted, subcommand=header[6]))
            print("Validated read reply returned; contents not logged", flush=True)
            continue
        if (kind, command) == (4, 0) and passport is not None and payload and payload[0] == 0:
            login_query = (canonical_login(payload, passport, preserve_source=preserve_client_source)
                           if canonical_login_mode else payload)
            login_source = login_query[33] if canonical_login_mode and login_query is not None else start_source
            if (login_budget is None or login_budget[0] < 1 or login_query is None
                    or not login_allowed(login_query, passport, login_source)):
                print("Panel login blocked: opt-in, single-attempt budget or structure", flush=True)
                if len(payload) == 37:
                    print(f"Login structure: passport_match={payload[4:10] == passport[4:10]}; "
                          f"prefix_padding_zero={payload[1:4] == bytes(3)}; "
                          f"method_and_padding_zero={payload[13:33] == bytes(20)}; "
                          f"metadata_recognized={payload[12] in (0, 0x19)}; "
                          f"source_matches_start={payload[33] == start_source}; "
                          f"zero_user={payload[34:36] == bytes(2)}; "
                          f"checksum_valid={sum(payload[:-1]) % 256 == payload[-1]}", flush=True)
                return
            # Consume before I/O: a lost response must never cause another try.
            login_budget[0] -= 1
            if canonical_login_mode:
                print("Translating to normal PAI application login; extra metadata discarded", flush=True)
            if preserve_client_source:
                print(f"Preserving recognized WinLoad client source: {login_source}", flush=True)
            reply = panel_login(host, port, login_query, passport, login_source, **transport_args)
            connection.sendall(encode(2, command, reply, key,
                                     encrypted=encrypted, subcommand=header[6]))
            if reply[0] != 0x10:
                raise RuntimeError("Panel authentication did not succeed; server stopped without retry")
            panel_authenticated = True
            panel_source = login_source
            print("Panel authentication succeeded; writes and bootloader entry remain blocked", flush=True)
            continue
        if allow_start and last_identification is not None and start_allowed(kind, command, payload):
            if starts >= start_limit:  # Live use keeps the default of one.
                print("Start handshake repeat blocked; no login retry", flush=True)
                return
            starts += 1
            print(f"StartCommunication client source ID: {payload[33]}", flush=True)
            reply = panel_start(host, port, payload, **transport_args)
            passport, start_source = reply, payload[33]
            connection.sendall(encode(2, command, reply, key,
                                     encrypted=encrypted, subcommand=header[6]))
            print("MG5050 start handshake reply received", flush=True)
            continue
        if identification is not None:
            cpu_identification = identification == IDENTIFY_VARIANT_ONE
            if cpu_identification:
                if not encrypted or cpu_budget is None or cpu_budget[0] <= 0:
                    print("CPU identification blocked: encrypted one-use opt-in required", flush=True)
                    return
                cpu_budget[0] -= 1  # Before I/O; no retry after a lost reply.
            if identifications >= 32:
                print("Identification limit reached", flush=True)
                return
            identifications += 1
            try:
                identify_args = transport_args if transport is not None and transport.connection is not None else {}
                reply = panel_identification(host, port, identification, **identify_args)
            except (TimeoutError, EOFError):
                if cpu_identification:
                    print("CPU identification did not reply; stopping without substitution or retry", flush=True)
                    return
                print("No identification response at current UART rate; no synthetic response sent", flush=True)
                continue
            if not cpu_identification:
                last_identification = reply
            print(f"{'CPU' if cpu_identification else 'Panel'} identification received: 37 bytes, checksum valid", flush=True)
            connection.sendall(encode(1 if kind == 3 else 2, command, reply, key,
                                     encrypted=encrypted, subcommand=header[6]))
            continue
        # Only these local IP session controls have replies. Nothing is forwarded.
        # Installed InField DLL F4 dispatcher 0x644246 -> VMT+B8 ->
        # 0x6451CC accepts exactly 01 (0x6451F5..0x64520B). PAI's 00
        # response for a session not marked CLOSING is not compatible here.
        local = {0xf2: b"\x00", 0xf3: b"\x01" + bytes(16),
                 0xf4: b"\x01", 0xf8: b"\x01"}
        if kind == 3 and command == 0xff and held:
            if ff_release is not None and release_at is None:
                release_at = time.monotonic() + ff_release
            print("EXPERIMENT: FF left unanswered; connection and session held", flush=True)
            continue
        if kind == 3 and command in local:
            connection.sendall(encode(1, command, local[command], key,
                                     encrypted=encrypted, flags=0x38))
            if command == 0xf4 and hold_after_record and record_returned_at is not None:
                # Opt-in experiment; live use is bounded by the HOLD_ limits.
                held = True
                print("EXPERIMENT: F4 acknowledged; session held after record", flush=True)
            elif command == 0xf4:
                # Upload/download disconnect ends panel access even if the
                # frontend TCP connection remains open. Never send a panel
                # logout/reset or replenish one-use process budgets here.
                if transport is not None:
                    transport.close()
                panel_authenticated = False
                panel_source = 2
                passport = None
                start_source = None
                print("IP upload/download disconnected; panel stream released", flush=True)
            continue
        if kind == 3 and command == 0xfa and len(payload) == 1:
            # A baud selector is transport metadata, not credential material.
            # Record it without acknowledging or applying an unknown rate.
            print(f"Requested baud selector: 0x{payload[0]:02x}", flush=True)
            accepted_selector = payload[0]
            if accepted_selector == 7:
                unsupported_rate_requests += 1
                if unsupported_rate_requests > 2:
                    print("Unsupported-rate negotiation loop; stopping", flush=True)
                    return
                # Report the supported, read-back-verified selector 4 rather
                # than pretending the unsupported requested rate was applied.
                accepted_selector = 4
            if baud_controller is not None and baud_controller.select(accepted_selector):
                if accepted_selector != payload[0]:
                    print(f"Unsupported selector {payload[0]}; reporting actual selector {accepted_selector}", flush=True)
                connection.sendall(encode(1, command, bytes([accepted_selector]), key,
                                         encrypted=encrypted, subcommand=header[6]))
                continue
        if (kind, command) in ((3, 0xf5), (4, 0)) and payload:
            print(f"Blocked serial command byte: 0x{payload[0]:02x}; length={len(payload)}", flush=True)
            if payload[0] == 0xc8 and len(payload) >= 4:
                # Installed manufacturer serializers use these as length /
                # operation header bytes. Never record the following payload.
                print(f"Blocked C8 control header bytes 1..3: {payload[1:4].hex()}", flush=True)
                metadata = record_upload_metadata(payload)
                if metadata is not None:
                    print(f"Blocked record-upload control parameters: {metadata}", flush=True)
            if payload[0] == 0x5f and len(payload) == 37:
                print(f"Start structure: validation_20={payload[1] == 0x20}; "
                      f"padding_nonzero_offsets={[i for i in range(2, 33) if payload[i]]}; "
                      f"source_id={payload[33]}; "
                      f"zero_user={payload[34:36] == bytes(2)}; "
                      f"checksum_valid={sum(payload[:-1]) % 256 == payload[-1]}", flush=True)
            if payload[0] == 0x72 and last_identification is not None:
                differences = [i for i, (a, b) in enumerate(zip(payload, last_identification)) if a != b]
                print(f"Compared with last identification: same_length={len(payload)==len(last_identification)} changed_offsets={differences}", flush=True)
                if len(payload) == 37:
                    query_differences = [i for i in range(36) if payload[i] != IDENTIFY[i]]
                    print(f"Compared with plain query: changed_offsets={query_differences}; checksum_valid={sum(payload[:-1])%256==payload[-1]}", flush=True)
                    print(f"Blocked query byte 1: {payload[1]}", flush=True)
        print(f"BLOCKED type={kind} command=0x{command:02x} bytes={len(payload)}; closing", flush=True)
        return


def handle(connection, password, host, port, baud_controller=None, allow_start=False,
           login_budget=None, canonical_login_mode=False, status_reads=False,
           inventory_budget=None, persistent_panel=False, record_budget=None,
           immediate_acks=False, cpu_budget=None, preserve_client_source=False, quiet_before_inventory=False,
           hold_after_record=False, read_limit=32, message_limit=256,
           hold_seconds=None, hold_reads=None, ff_release=None, start_limit=1):
    transport = PanelSession(host, port, immediate_acks=immediate_acks) if persistent_panel else None
    try:
        return _handle(connection, password, host, port, baud_controller, allow_start,
                       login_budget, canonical_login_mode, status_reads, inventory_budget, transport,
                       record_budget, cpu_budget, preserve_client_source, quiet_before_inventory,
                       hold_after_record, read_limit, message_limit,
                       hold_seconds, hold_reads, ff_release, start_limit)
    finally:
        # Release raw stream before main() tries authenticated baud restoration.
        if transport is not None:
            transport.close()


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--key-file", type=Path, required=True)
    parser.add_argument("--port", type=int, default=10000)
    parser.add_argument("--bind", default="127.0.0.1",
                        help="Local IPv4 address; only same-host clients are accepted")
    parser.add_argument("--gateway", default="192.168.0.160")
    parser.add_argument("--gateway-port", type=int, default=10001)
    parser.add_argument("--lifetime", type=int, default=900)
    parser.add_argument("--negotiate-baud", action="store_true",
                        help="Experimentally negotiate actual gateway UART rates with read-back")
    parser.add_argument("--gateway-key-file", type=Path)
    parser.add_argument("--start-handshake", action="store_true",
                        help="Allow one validated MG5050 start query; does not itself enable login")
    parser.add_argument("--login-once", action="store_true",
                        help="Allow one identity-matched normal MG5050 authentication attempt per process")
    parser.add_argument("--canonical-login", action="store_true",
                        help="Translate to PAI's normal application login, preserving opaque PC password")
    parser.add_argument("--status-reads", action="store_true",
                        help="Permit bounded RAM status blocks 0..7 after successful panel login")
    parser.add_argument("--inventory-zero-once", action="store_true",
                        help="Owner-approved exception: relay one opaque block at 0000 to encrypted local InField")
    parser.add_argument("--record-eight-once", action="store_true",
                        help="Owner-approved probe: one record upload (type 8, start 0, count 248), one reply")
    parser.add_argument("--immediate-acks", action="store_true",
                        help="Windows-only per-gateway-socket ACK frequency 1; no global settings")
    parser.add_argument("--cpu-identify-once", action="store_true",
                        help="Relay one exact manufacturer CPU identification query unchanged; no translation")
    parser.add_argument("--preserve-client-source", action="store_true",
                        help="Preserve recognized genuine WinLoad login source 1-4 and use it for bounded block reads")
    parser.add_argument("--quiet-before-inventory", action="store_true",
                        help="Passive event-only quiet gate: 75ms gap, 500ms/256-byte caps before single block read")
    parser.add_argument("--hold-after-record", action="store_true",
                        help=f"Owner-approved trial: keep the session through F4/FF after the record, "
                             f"at most {HOLD_SECONDS} s or {HOLD_READS} reads, released {HOLD_FF_RELEASE} s "
                             "after FF without a read; the proxy stops after the login session")
    args = parser.parse_args()
    password = args.key_file.read_bytes().strip()
    if not 4 <= len(password) <= 32:
        parser.error("Key file must contain 4-32 bytes")
    if not 1 <= args.lifetime <= 3600:
        parser.error("Lifetime must be 1-3600 seconds")
    if args.negotiate_baud and args.gateway_key_file is None:
        parser.error("Baud negotiation requires gateway key file for actual setting verification")
    if args.login_once and not args.start_handshake:
        parser.error("Single login requires validated start handshake")
    if args.canonical_login and not args.login_once:
        parser.error("Canonical login requires single-attempt login option")
    if args.preserve_client_source and not args.canonical_login:
        parser.error("Client source preservation requires canonical login filtering")
    if args.status_reads and not args.login_once:
        parser.error("Status reads require single-attempt login option")
    if args.inventory_zero_once and not args.login_once:
        parser.error("Inventory read requires single-attempt login option")
    if args.record_eight_once and not args.login_once:
        parser.error("Record probe requires single-attempt login option")
    if args.quiet_before_inventory and not args.inventory_zero_once:
        parser.error("Quiet gate requires single inventory read")
    if args.hold_after_record and not (args.record_eight_once and args.status_reads
                                       and args.canonical_login):
        parser.error("Held session requires record probe, status reads and canonical login")
    hold_args = (dict(hold_after_record=True, read_limit=HOLD_READS + 32,
                      message_limit=HOLD_MESSAGES, hold_seconds=HOLD_SECONDS,
                      hold_reads=HOLD_READS, ff_release=HOLD_FF_RELEASE)
                 if args.hold_after_record else {})
    controller = GatewayBaud(args.gateway, args.gateway_key_file) if args.negotiate_baud else None
    login_budget = [1] if args.login_once else None
    inventory_budget = [1] if args.inventory_zero_once else None
    record_budget = [1] if args.record_eight_once else None
    cpu_budget = [1] if args.cpu_identify_once else None
    with socket.socket() as server:
        server.bind((args.bind, args.port))
        server.listen(1)
        server.settimeout(1)
        print(f"Identification-only proxy listening on {args.bind}:{args.port}", flush=True)
        expiry = time.monotonic() + args.lifetime
        sessions = 0
        while time.monotonic() < expiry and sessions < 10:
            try:
                connection, peer = server.accept()
            except socket.timeout:
                continue
            sessions += 1
            accepted = time.monotonic()
            print(session_note(sessions, "accepted"), flush=True)
            with connection:
                if peer[0] not in ("127.0.0.1", args.bind):
                    print("Rejected non-local client", flush=True)
                    continue
                try:
                    handle(connection, password, args.gateway, args.gateway_port, controller,
                           args.start_handshake, login_budget, args.canonical_login,
                           args.status_reads, inventory_budget, persistent_panel=True,
                           record_budget=record_budget, immediate_acks=args.immediate_acks,
                           cpu_budget=cpu_budget, preserve_client_source=args.preserve_client_source,
                           quiet_before_inventory=args.quiet_before_inventory, **hold_args)
                except (OSError, EOFError, ValueError) as error:
                    # Exceptions may embed packet/key material; never log their text.
                    print(f"Session ended: {type(error).__name__}; exception details not logged", flush=True)
                finally:
                    # Restoration failure is fatal, not a recoverable client
                    # failure after which another experiment could begin.
                    if controller is not None:
                        controller.restore()
            print(session_note(sessions, "closed", accepted), flush=True)
            if args.hold_after_record and login_budget == [0]:
                print("Login session finished; held trial is single use", flush=True)
                break
        print("Proxy stopped", flush=True)


if __name__ == "__main__":
    main()
