"""Carry test for the Leonardo gateway with its serial pins looped back.

THE PANEL MUST BE DISCONNECTED, with only a jumper between pins 0 (RX) and
1 (TX). A short probe must come back unchanged before anything else is sent.

Mimics an upgrade's load: two rounds of full-size blocks at 57600 with the
speed changes between them. Test data is generated here; it is not firmware.
Looped-back data also fills the gateway's receive buffer, which a panel sending
short replies would not, so a failure may come from the test arrangement; a
clean pass cannot.
"""
import argparse
from pathlib import Path
import random
import socket
import time

import infield_identify_proxy as protocol
import infield_upgrade_proxy as upgrade

PROBE = b"\x55" * 8  # Not a panel command, in case the wiring is wrong.
FAILURE_LIMIT = 10


def test_frame(source, size):
    return b"\x55" + bytes(source.getrandbits(8) for _ in range(size - 1))


def echo(link, frame, timeout):
    """Send once and return what came back, at most len(frame) bytes."""
    link.send(frame)
    received = bytearray()
    deadline = time.monotonic() + timeout
    while len(received) < len(frame):
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            break
        link.session.connection.settimeout(remaining)
        try:
            chunk = link.session.connection.recv(len(frame) - len(received))
        except socket.timeout:
            break
        if not chunk:
            raise EOFError("Gateway closed the data connection")
        received.extend(chunk)
    return bytes(received)


def difference(sent, received):
    if received == sent:
        return None
    if len(received) < len(sent):
        return f"{len(sent) - len(received)} of {len(sent)} bytes missing"
    return f"{sum(a != b for a, b in zip(sent, received))} bytes changed"


def require_loopback(link):
    if echo(link, PROBE, 1) != PROBE:
        raise SystemExit("STOPPED: the probe did not come back. Check the jumper between "
                         "pins 0 and 1, and that the panel wires are removed.")


def run(link, rounds=((263, 484), (263, 484), (519, 100)), timeout=1.0, seed=1):
    """(blocks sent, blocks that failed). Leaves the gateway at 9600."""
    source = random.Random(seed)
    link.preflight()
    total = failed = 0
    try:
        require_loopback(link)
        print("Loopback confirmed at 9600", flush=True)
        for number, (size, count) in enumerate(rounds, 1):
            link.set_rate(9600)
            require_loopback(link)
            link.set_rate(57600)
            started, bad = time.monotonic(), 0
            for index in range(count):
                frame = test_frame(source, size)
                problem = difference(frame, echo(link, frame, timeout))
                total += 1
                if problem:
                    bad += 1
                    failed += 1
                    print(f"  round {number} block {index}: {problem}", flush=True)
                    time.sleep(0.5)  # Let stragglers arrive; send() discards them.
                    if failed >= FAILURE_LIMIT:
                        print("Too many failures; stopping", flush=True)
                        return total, failed
                elif (index + 1) % 100 == 0:
                    print(f"  round {number}: {index + 1} blocks", flush=True)
            elapsed = time.monotonic() - started
            print(f"Round {number}: {count} blocks of {size} bytes at 57600, {bad} failed, "
                  f"{elapsed:.0f} s ({elapsed / count * 1000:.0f} ms each)", flush=True)
        return total, failed
    finally:
        link.close()
        link.set_rate(9600)


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--gateway-key-file", type=Path, required=True)
    parser.add_argument("--gateway", default="192.168.0.160")
    parser.add_argument("--gateway-port", type=int, default=10001)
    parser.add_argument("--gateway-admin-port", type=int, default=10002)
    parser.add_argument("--panel-disconnected", action="store_true", required=True,
                        help="Confirms the panel wires are removed and pins 0 and 1 are linked")
    args = parser.parse_args()
    controller = protocol.GatewayBaud(args.gateway, args.gateway_key_file, args.gateway_admin_port)
    link = upgrade.GatewayLink(args.gateway, args.gateway_port, controller, immediate_acks=True)
    before = link.preflight()
    total, failed = run(link)
    after = link.checked_status()
    for name in ("UART TX bytes", "UART RX bytes", "Write errors", "Baud", "PAI connected"):
        print(f"Gateway {name}: before {before.get(name)}, after {after.get(name)}", flush=True)
    print(f"RESULT: {'PASS' if not failed else 'FAIL'}: {total} blocks, {failed} failed", flush=True)
    raise SystemExit(1 if failed else 0)


if __name__ == "__main__":
    main()
