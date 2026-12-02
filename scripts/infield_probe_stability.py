"""Read-only identification soak via the local filtered IP adapter.

Synthetic client, not InField. Run only while InField is disconnected and PAI
is stopped. No login, reset, baud-change, output or firmware command is sent.
"""
import argparse
import json
from pathlib import Path
import socket
import time

import infield_identify_proxy as protocol


def run(host, port, key, duration, interval):
    started = time.monotonic()
    deadline = started + duration
    latencies = []
    failures = []
    sessions = 0
    while time.monotonic() < deadline:
        try:
            with socket.create_connection((host, port), timeout=3) as connection:
                connection.sendall(protocol.encode(3, 0xf0, key, key))
                _, auth = protocol.read_message(connection, key)
                if len(auth) != 25 or auth[0] != 0:
                    raise ValueError("Authentication response")
                session_key = auth[1:17]
                sessions += 1
                for _ in range(25):
                    if time.monotonic() >= deadline:
                        break
                    began = time.monotonic()
                    connection.sendall(protocol.encode(3, 0xf5, protocol.IDENTIFY, session_key))
                    header, reply = protocol.read_message(connection, session_key)
                    if not (header[5] == 0xf5 and len(reply) == 37 and reply[1] == 255
                            and sum(reply[:-1]) % 256 == reply[-1]):
                        raise ValueError("Identification response")
                    latencies.append(time.monotonic() - began)
                    time.sleep(min(interval, max(0, deadline - time.monotonic())))
        except (OSError, EOFError, ValueError) as error:
            failures.append({"elapsed_s": round(time.monotonic() - started, 3),
                             "error_type": type(error).__name__})
            # End on failure; do not hide a fault behind automatic retries.
            break
    return {"client": "synthetic identification only", "elapsed_s": round(time.monotonic() - started, 3),
            "sessions": sessions, "successes": len(latencies), "failures": failures,
            "response_seconds": {"min": min(latencies), "max": max(latencies),
                                 "mean": sum(latencies) / len(latencies)} if latencies else None,
            "limitations": "Not an InField session or firmware-transfer test; PC idle not assured"}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=10000)
    parser.add_argument("--key-file", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--duration", type=float, default=300)
    parser.add_argument("--interval", type=float, default=2)
    args = parser.parse_args()
    if not 1 <= args.duration <= 600 or not 1 <= args.interval <= 30:
        parser.error("Duration must be 1-600 seconds, interval 1-30 seconds")
    result = run(args.host, args.port, args.key_file.read_bytes().strip(), args.duration, args.interval)
    args.out.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(result))
    return int(bool(result["failures"]) or result["successes"] == 0)


if __name__ == "__main__":
    raise SystemExit(main())
