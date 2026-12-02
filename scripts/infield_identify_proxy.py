"""Local InField identification experiment. NOT a firmware upgrade proxy.

Wire layout/AES interoperability reference: ParadoxAlarmInterface/pai 3.8.1,
paradox/connections/ip/parsers.py and paradox/lib/crypto.py (EPL-2.0).
Only the exact legacy 37-byte InitiateCommunication query may reach the panel.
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
MAX_PAYLOAD = 512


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


def read_exact(connection: socket.socket, size: int) -> bytes:
    result = bytearray()
    # One absolute deadline, not a timeout renewed by each trickled byte.
    deadline = time.monotonic() + 4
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


def read_message(connection: socket.socket, key: bytes) -> tuple[bytes, bytes]:
    header = read_exact(connection, 16)
    size = int.from_bytes(header[1:3], "little")
    if header[0] != 0xaa or size > MAX_PAYLOAD:
        raise ValueError("Invalid IP frame")
    encrypted = bool(header[4] & 1)
    wire_size = (size + 15) // 16 * 16 if encrypted else size
    wire = read_exact(connection, wire_size)
    return header, (crypt(wire, key, decrypt=True)[:size] if encrypted else wire)


def identification_allowed(kind: int, command: int, payload: bytes) -> bool:
    return (kind, command) in ((3, 0xf5), (4, 0)) and payload == IDENTIFY


def panel_identification(host: str, port: int, payload: bytes) -> bytes:
    if payload != IDENTIFY:
        raise ValueError("Blocked non-identification request")
    with socket.create_connection((host, port), timeout=3) as panel:
        panel.sendall(payload)
        reply = read_exact(panel, 37)
    if sum(reply[:-1]) % 256 != reply[-1] or reply[0] >> 4 != 7 or reply[1] != 0xff:
        raise ValueError("Invalid panel identification response")
    return reply


def handle(connection: socket.socket, password: bytes, host: str, port: int) -> None:
    key = password
    authenticated = False
    identifications = 0
    deadline = time.monotonic() + 90
    for _ in range(24):
        if time.monotonic() >= deadline:
            break
        header, payload = read_message(connection, key)
        kind, command = header[3], header[5]
        encrypted = bool(header[4] & 1)
        print(f"IP request type={kind} command=0x{command:02x} bytes={len(payload)}", flush=True)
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
        if identification_allowed(kind, command, payload):
            if identifications >= 3:
                print("Identification limit reached", flush=True)
                return
            reply = panel_identification(host, port, payload)
            identifications += 1
            print("Panel identification received: 37 bytes, checksum valid", flush=True)
            connection.sendall(encode(1 if kind == 3 else 2, command, reply, key,
                                     encrypted=encrypted, subcommand=header[6]))
            continue
        # Only these local IP session controls have replies. Nothing is forwarded.
        local = {0xf2: b"\x00", 0xf3: b"\x01" + bytes(16),
                 0xf4: b"\x00", 0xf8: b"\x01"}
        if kind == 3 and command in local:
            connection.sendall(encode(1, command, local[command], key,
                                     encrypted=encrypted, flags=0x38))
            continue
        if kind == 3 and command == 0xfa and len(payload) == 1:
            # A baud selector is transport metadata, not credential material.
            # Record it without acknowledging or applying an unknown rate.
            print(f"Requested baud selector: 0x{payload[0]:02x}; NOT applied", flush=True)
        print(f"BLOCKED type={kind} command=0x{command:02x} bytes={len(payload)}; closing", flush=True)
        return


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--key-file", type=Path, required=True)
    parser.add_argument("--port", type=int, default=10000)
    parser.add_argument("--bind", default="127.0.0.1",
                        help="Local IPv4 address; only same-host clients are accepted")
    parser.add_argument("--gateway", default="192.168.0.160")
    parser.add_argument("--gateway-port", type=int, default=10001)
    parser.add_argument("--lifetime", type=int, default=900)
    args = parser.parse_args()
    password = args.key_file.read_bytes().strip()
    if not 4 <= len(password) <= 32:
        parser.error("Key file must contain 4-32 bytes")
    if not 1 <= args.lifetime <= 1800:
        parser.error("Lifetime must be 1-1800 seconds")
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
            with connection:
                if peer[0] not in ("127.0.0.1", args.bind):
                    print("Rejected non-local client", flush=True)
                    continue
                try:
                    handle(connection, password, args.gateway, args.gateway_port)
                except (OSError, EOFError, ValueError):
                    # Exceptions may embed packet/key material; never log their text.
                    print("Session ended: transport or validation failure", flush=True)
            print("Client connection closed", flush=True)
        print("Proxy stopped", flush=True)


if __name__ == "__main__":
    main()
