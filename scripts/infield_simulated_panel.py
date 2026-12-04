"""Software-only InField request inspection. NEVER connects to an alarm.

All panel replies are fictional fixtures. This cannot establish hardware
compatibility, authentication, firmware inventory or upgrade support.
"""
import argparse
import contextlib
from pathlib import Path
import socket
import sys
from unittest.mock import patch

import infield_identify_proxy as protocol

# Bounds for the held-session experiment: InField polls about four times a
# second and the adapter's 900 s session deadline still applies.
HELD_READ_LIMIT = 4000
HELD_MESSAGE_LIMIT = 4500


def packet(data):
    data = bytearray(data)
    if len(data) != 36:
        raise ValueError("Fixture must have 36 bytes before checksum")
    return bytes(data) + bytes([sum(data) % 256])


class PrefixedOutput:
    """Mark every adapter log line as simulated, as soon as it is complete."""
    def __init__(self, stream):
        self.stream = stream
        self.partial = ""

    def write(self, text):
        *lines, self.partial = (self.partial + text).split("\n")
        for line in lines:
            self.stream.write("SIMULATION: " + line + "\n")
        self.stream.flush()
        return len(text)

    def flush(self):
        self.stream.flush()


def fixtures():
    identification = bytearray(36)
    identification[:12] = bytes([0x72, 0xff, 0, 0, 0, 0, 0xa5, 0x91, 1, 7, 1, 12])
    identification[28:36] = b"SIM ONLY"
    passport = bytearray(36)
    passport[4:8] = bytes([65, 7, 1, 12])
    passport[8:10] = b"\x11\x11"  # Fictional nonzero ID; avoids zero-code ambiguity.
    return packet(identification), packet(passport), packet(b"\x10" + bytes(35))


class SimulatedBaud:
    def __init__(self):
        self.selector = 0

    def select(self, selector):
        if selector not in range(5):
            return False
        self.selector = selector  # Fictional transport; no management call.
        return True


def cpu_fixture():
    identification, _, _ = fixtures()
    response = bytearray(identification[:-1])
    response[9:12] = bytes([1, 2, 3])  # Deliberately different fictional CPU version.
    return packet(response)


def record_fixture(mode):
    """Synthetic control comparison, never a replay of private panel data."""
    if mode not in ("status0-empty", "status2-empty"):
        raise ValueError("Unknown synthetic record mode")
    response = bytearray(36)
    response[:10] = bytes.fromhex("c0002503000800000000")
    response[0] |= 2 if mode == "status2-empty" else 0
    return packet(response)


def run_session(connection, key, record_mode="blocked", hold_after_record=False):
    if record_mode not in ("blocked", "status0-empty", "status2-empty"):
        raise ValueError("Unknown simulation mode")
    identification, passport, login_reply = fixtures()
    baud = SimulatedBaud()
    def identify_reply(host, port, query, **kwargs):
        # Reproduce the observed operational panel discovery path: successful
        # transport-rate selection is not proof that the panel answers there.
        # No real UART, management interface or network timeout is involved.
        if query not in (protocol.IDENTIFY, protocol.IDENTIFY_VARIANT_ONE):
            raise ValueError("Simulation rejected non-canonical identification")
        if baud.selector != 0:
            raise TimeoutError("Synthetic silence outside observed 9600 rate")
        return cpu_fixture() if query == protocol.IDENTIFY_VARIANT_ONE else identification
    def read_reply(host, port, query, **kwargs):
        if protocol.canonical_status_read(query, allow_inventory_zero=True) != query:
            raise ValueError("Simulation rejected non-read")
        response = bytearray(36)
        response[:4] = query[:4]
        return packet(response)  # Fictional zero-filled block, never real data.
    def record_reply(host, port, query, **kwargs):
        if protocol.canonical_record_upload(query) != query:
            raise ValueError("Simulation rejected non-canonical record query")
        return record_fixture(record_mode)
    output = PrefixedOutput(sys.stdout)
    with contextlib.ExitStack() as stack:
        stack.enter_context(contextlib.redirect_stdout(output))
        stack.enter_context(patch.object(protocol, "panel_identification", side_effect=identify_reply))
        stack.enter_context(patch.object(protocol, "panel_start", return_value=passport))
        stack.enter_context(patch.object(protocol, "panel_login", return_value=login_reply))
        stack.enter_context(patch.object(protocol, "panel_status_read", side_effect=read_reply))
        stack.enter_context(patch.object(protocol, "panel_record_upload", side_effect=record_reply))
        # Defense against a forgotten live path: all backend connects fail.
        stack.enter_context(patch.object(socket, "create_connection",
                                         side_effect=RuntimeError("Simulation forbids backend connections")))
        protocol.handle(connection, key, "SIMULATION.invalid", 0, baud,
                        allow_start=True, login_budget=[1], canonical_login_mode=True,
                        status_reads=True, inventory_budget=[8 if hold_after_record else 1],
                        record_budget=[1] if record_mode != "blocked" else None,
                        cpu_budget=[1], hold_after_record=hold_after_record,
                        read_limit=HELD_READ_LIMIT if hold_after_record else 32,
                        message_limit=HELD_MESSAGE_LIMIT if hold_after_record else 256)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--key-file", type=Path, required=True)
    parser.add_argument("--bind", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=10003)
    parser.add_argument("--lifetime", type=int, default=600,
                        help="Listener window in seconds, bounded to 1-3600")
    parser.add_argument("--record-mode", choices=("blocked", "status0-empty", "status2-empty"),
                        default="blocked", help="Synthetic controls only; both have fictional zero data")
    parser.add_argument("--hold-after-record", action="store_true",
                        help="Keep the session open through F4/FF after the record reply")
    args = parser.parse_args()
    key = args.key_file.read_bytes().strip()
    if not 4 <= len(key) <= 32 or not 1 <= args.lifetime <= 3600:
        parser.error("Key length must be 4-32; lifetime 1-3600 seconds")
    import time
    expiry = time.monotonic() + args.lifetime
    print(f"SIMULATION ONLY listening on {args.bind}:{args.port}; no alarm backend; mode={args.record_mode}; hold_after_record={args.hold_after_record}", flush=True)
    with socket.socket() as server:
        server.bind((args.bind, args.port))
        server.listen(1)
        server.settimeout(1)
        sessions = 0
        while time.monotonic() < expiry and sessions < 10:
            try:
                connection, peer = server.accept()
            except socket.timeout:
                continue
            sessions += 1
            with connection:
                if peer[0] not in ("127.0.0.1", args.bind):
                    continue
                try:
                    run_session(connection, key, args.record_mode, args.hold_after_record)
                except (OSError, EOFError, ValueError) as error:
                    print(f"SIMULATION ended: {type(error).__name__}; no exception contents", flush=True)


if __name__ == "__main__":
    main()
