"""Leonardo gateway v0.5: USB STATUS/key provisioning or authenticated TCP STATUS.

No secrets in command-line arguments, log output or firmware source. Optional
private local key files must never be committed.
Requires pyserial for USB only. Never connect this tool to raw panel port 10001.
"""
import argparse
import getpass
import socket
import time
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    target = parser.add_mutually_exclusive_group(required=True)
    target.add_argument("--serial", help="USB COM port, e.g. COM7")
    target.add_argument("--host", help="Gateway IP; uses management port 10002")
    parser.add_argument("--set-key", action="store_true", help="Provision via USB; stop PAI first")
    parser.add_argument("--key-file", type=Path, help="Read a private local key file instead of prompting")
    args = parser.parse_args()
    if args.set_key and not args.serial:
        parser.error("Key provisioning requires USB")
    key = None
    if args.set_key or args.host:
        key = args.key_file.read_text().strip() if args.key_file else getpass.getpass("Management key (hidden): ")
        if not 4 <= len(key) <= 32 or any(not 33 <= ord(c) <= 126 for c in key):
            parser.error("Key must be 4-32 printable non-space ASCII characters; firmware policy may require 16")
    command = "SETKEY " + key if args.set_key else (key + " STATUS" if args.host else "STATUS")
    payload = (command + "\n").encode("ascii")
    if args.serial:
        import serial
        # 115200 does not invoke Leonardo's 1200-baud bootloader reset.
        with serial.Serial(args.serial, 115200, timeout=0.2, write_timeout=1) as port:
            port.reset_input_buffer()
            port.write(payload)
            result = bytearray()
            deadline = time.monotonic() + 3
            while time.monotonic() < deadline and len(result) < 2048:
                result.extend(port.read(128))
    else:
        with socket.create_connection((args.host, 10002), timeout=3) as client:
            client.settimeout(3)
            client.sendall(payload)
            result = bytearray()
            while len(result) < 2048:
                block = client.recv(min(256, 2048 - len(result)))
                if not block:
                    break
                result.extend(block)
    text = result.decode("ascii", errors="replace")
    if key:
        text = text.replace(key, "[redacted]")
    print(text if text else "No diagnostic response", end="" if text.endswith("\n") else "\n")
    return 0 if text and not text.startswith("ERROR:") else 1


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, TimeoutError) as exc:
        raise SystemExit("Diagnostic connection failed: " + type(exc).__name__)
