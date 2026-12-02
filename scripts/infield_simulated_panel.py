"""Software-only InField request inspection. NEVER connects to an alarm.

All panel replies are fictional fixtures. This cannot establish hardware
compatibility, authentication, firmware inventory or upgrade support.
"""
import argparse
import contextlib
import io
from pathlib import Path
import socket
from unittest.mock import patch

import infield_identify_proxy as protocol


def packet(data):
    data = bytearray(data)
    if len(data) != 36:
        raise ValueError("Fixture must have 36 bytes before checksum")
    return bytes(data) + bytes([sum(data) % 256])


def fixtures():
    identification = bytearray(36)
    identification[:12] = bytes([0x72, 0xff, 0, 0, 0, 0, 0xa5, 0x91, 1, 7, 1, 0x12])
    identification[28:36] = b"SIM ONLY"
    passport = bytearray(36)
    passport[4:8] = bytes([65, 7, 1, 12])
    passport[8:10] = b"\x11\x11"  # Fictional nonzero ID; avoids zero-code ambiguity.
    return packet(identification), packet(passport), packet(b"\x10" + bytes(35))


class SimulatedBaud:
    def select(self, selector):
        return selector in range(5)  # Fictional transport; no management call.


def run_session(connection, key):
    identification, passport, login_reply = fixtures()
    def read_reply(host, port, query, **kwargs):
        if protocol.canonical_status_read(query, allow_inventory_zero=True) != query:
            raise ValueError("Simulation rejected non-read")
        response = bytearray(36)
        response[:4] = query[:4]
        return packet(response)  # Fictional zero-filled block, never real data.
    output = io.StringIO()
    try:
        with contextlib.ExitStack() as stack:
            stack.enter_context(contextlib.redirect_stdout(output))
            stack.enter_context(patch.object(protocol, "panel_identification", return_value=identification))
            stack.enter_context(patch.object(protocol, "panel_start", return_value=passport))
            stack.enter_context(patch.object(protocol, "panel_login", return_value=login_reply))
            stack.enter_context(patch.object(protocol, "panel_status_read", side_effect=read_reply))
            # Defense against a forgotten live path: all backend connects fail.
            stack.enter_context(patch.object(socket, "create_connection",
                                             side_effect=RuntimeError("Simulation forbids backend connections")))
            protocol.handle(connection, key, "SIMULATION.invalid", 0, SimulatedBaud(),
                            allow_start=True, login_budget=[1], canonical_login_mode=True,
                            status_reads=True, inventory_budget=[1])
    finally:
        for line in output.getvalue().splitlines():
            print("SIMULATION: " + line, flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--key-file", type=Path, required=True)
    parser.add_argument("--bind", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=10003)
    parser.add_argument("--lifetime", type=int, default=600)
    args = parser.parse_args()
    key = args.key_file.read_bytes().strip()
    if not 4 <= len(key) <= 32 or not 1 <= args.lifetime <= 900:
        parser.error("Key length must be 4-32; lifetime 1-900 seconds")
    import time
    expiry = time.monotonic() + args.lifetime
    print(f"SIMULATION ONLY listening on {args.bind}:{args.port}; no alarm backend", flush=True)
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
                    run_session(connection, key)
                except (OSError, EOFError, ValueError) as error:
                    print(f"SIMULATION ended: {type(error).__name__}; no exception contents", flush=True)


if __name__ == "__main__":
    main()
