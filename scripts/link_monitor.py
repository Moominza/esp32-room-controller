"""Measure ping, HTTP and serial output of the controller side by side.

    python scripts/link_monitor.py HOST --minutes 30 --out DIR [--serial PORT]
        [--poll-interval 1.0] [--label NAME]

Writes ping.csv, http.csv and serial.log to DIR, all with the same clock
(seconds since start), and prints a summary. The serial port is opened without
resetting the board and nothing is written to it. Uses ping (Windows or Linux),
the standard library, and pyserial for --serial.
"""
import argparse
import csv
import http.client
import json
import os
import re
import socket
import subprocess
import sys
import threading
import time

WINDOWS = os.name == "nt"


def ping_loop(host, start, end, writer, lock):
    while time.time() < end:
        at = time.time()
        command = (["ping", "-n", "1", "-w", "3000", host] if WINDOWS
                   else ["ping", "-c", "1", "-W", "3", host])
        out = subprocess.run(command, capture_output=True, text=True).stdout
        found = re.search(r"time[=<]\s*([\d.]+)\s*ms", out)
        with lock:
            writer.writerow([f"{at - start:.2f}", found.group(1) if found else ""])
        time.sleep(max(0.0, 1.0 - (time.time() - at)))


def http_once(host, timeout):
    """One status request with phase timings. Never raises."""
    row = {"connect_ms": "", "first_byte_ms": "", "total_ms": "", "code": "", "error": "",
           "uptime": "", "radar_frames": "", "reset": "", "rssi": "", "comm": ""}
    started = time.perf_counter()
    elapsed = lambda: f"{(time.perf_counter() - started) * 1000:.0f}"
    connection = http.client.HTTPConnection(host, 80, timeout=timeout)
    stage = "connect"
    try:
        connection.connect()
        row["connect_ms"] = elapsed()
        stage = "response"
        connection.request("GET", "/api/status")
        reply = connection.getresponse()
        row["first_byte_ms"], row["code"] = elapsed(), str(reply.status)
        stage = "body"
        body = json.loads(reply.read())
        sensor = body["sensors"][0]
        row.update(uptime=body["device"]["uptimeS"], reset=body["device"]["resetReason"],
                   rssi=body["network"]["rssi"], comm=sensor["comm"],
                   radar_frames=sensor["stats"]["validFrames"])
    except (OSError, ValueError, KeyError, http.client.HTTPException) as error:
        kind = "timeout" if isinstance(error, socket.timeout) else type(error).__name__
        row["error"] = f"{stage}:{kind}"
    finally:
        connection.close()
    row["total_ms"] = elapsed()
    return row


def serial_loop(port, start, end, path):
    import serial

    link = serial.Serial()
    link.port, link.baudrate, link.timeout = port, 115200, 0.2
    link.dtr = False  # leave the reset lines alone
    link.rts = False
    link.open()
    pending = b""
    with open(path, "w", encoding="utf-8", errors="replace") as log:
        while time.time() < end:
            pending += link.read(2048)
            while b"\n" in pending:
                line, pending = pending.split(b"\n", 1)
                log.write(f"{time.time() - start:9.2f} {line.decode('utf-8', 'replace').rstrip()}\n")
            log.flush()
    link.close()


def percentile(values, q):
    return values[min(len(values) - 1, int(q * len(values)))] if values else None


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("host")
    parser.add_argument("--minutes", type=float, default=30)
    parser.add_argument("--out", required=True)
    parser.add_argument("--serial", metavar="PORT")
    parser.add_argument("--poll-interval", type=float, default=1.0)
    parser.add_argument("--timeout", type=float, default=10.0)
    parser.add_argument("--label", default="")
    parser.add_argument("--no-http", action="store_true", help="ping and serial only")
    args = parser.parse_args()

    os.makedirs(args.out, exist_ok=True)
    start = time.time()
    end = start + args.minutes * 60
    lock = threading.Lock()
    ping_file = open(os.path.join(args.out, "ping.csv"), "w", newline="", encoding="utf-8")
    ping_writer = csv.writer(ping_file)
    ping_writer.writerow(["t", "rtt_ms"])
    threads = [threading.Thread(target=ping_loop,
                                args=(args.host, start, end, ping_writer, lock), daemon=True)]
    if args.serial:
        threads.append(threading.Thread(
            target=serial_loop,
            args=(args.serial, start, end, os.path.join(args.out, "serial.log")), daemon=True))
    for thread in threads:
        thread.start()

    rows = []
    with open(os.path.join(args.out, "http.csv"), "w", newline="", encoding="utf-8") as handle:
        writer = None
        while args.no_http and time.time() < end:
            ping_file.flush()
            time.sleep(1)
        while time.time() < end:
            at = time.time()
            row = {"t": f"{at - start:.2f}", "wall": time.strftime("%H:%M:%S"),
                   **http_once(args.host, args.timeout)}
            if writer is None:
                writer = csv.DictWriter(handle, fieldnames=list(row))
                writer.writeheader()
            writer.writerow(row)
            handle.flush()
            ping_file.flush()
            rows.append(row)
            time.sleep(max(0.0, args.poll_interval - (time.time() - at)))
    for thread in threads:
        thread.join(timeout=8)
    ping_file.close()
    print(f"== {args.label or args.out}: {args.minutes} min")
    summarise(args.out)


def summarise(folder):
    with open(os.path.join(folder, "http.csv"), encoding="utf-8") as handle:
        rows = list(csv.DictReader(handle))
    with open(os.path.join(folder, "ping.csv"), encoding="utf-8") as handle:
        pings = [(float(r["t"]), float(r["rtt_ms"]) if r["rtt_ms"] else None)
                 for r in csv.DictReader(handle)]
    good = sorted(float(r["total_ms"]) for r in rows if not r["error"])
    failed = [r for r in rows if r["error"]]
    slow = [r for r in rows if not r["error"] and float(r["total_ms"]) > 1000]
    rtts = sorted(p for _, p in pings if p is not None)
    lost = sum(1 for _, p in pings if p is None)
    if rows:
      print(f"HTTP: {len(rows)} requests, {len(failed)} failed ({100 * len(failed) / max(1, len(rows)):.1f} %), "
          f"{len(slow)} slower than 1 s")
    if good:
        print(f"  ms: min {good[0]:.0f}, median {percentile(good, .5):.0f}, p95 {percentile(good, .95):.0f}, "
              f"p99 {percentile(good, .99):.0f}, max {good[-1]:.0f}")
    errors = {}
    for r in failed:
        errors[r["error"]] = errors.get(r["error"], 0) + 1
    if rows:
        print("  failures:", errors or "none")
    print(f"ping: {len(pings)} sent, {lost} lost ({100 * lost / max(1, len(pings)):.1f} %)", end="")
    if rtts:
        print(f"; ms median {percentile(rtts, .5):.0f}, p95 {percentile(rtts, .95):.0f}, max {rtts[-1]:.0f}")
    else:
        print()

    def link_bad(row):
        """Was a ping lost or slower than 500 ms while this request ran?"""
        a, b = float(row["t"]) - 1.0, float(row["t"]) + float(row["total_ms"]) / 1000 + 1.0
        near = [p for t, p in pings if a <= t <= b]
        return any(p is None or p > 500 for p in near)

    for name, group in (("failed", failed), ("slow", slow),
                        ("normal", [r for r in rows if not r["error"] and float(r["total_ms"]) <= 1000])):
        if group:
            share = 100 * sum(map(link_bad, group)) / len(group)
            print(f"  {name} requests with a lost or >500 ms ping alongside: {share:.0f} % of {len(group)}")

    seen = [(float(r["t"]), int(r["uptime"]), int(r["radar_frames"]), r) for r in rows
            if not r["error"] and r["uptime"] != ""]
    if len(seen) > 1:
        restarts = sum(1 for a, b in zip(seen, seen[1:]) if b[1] < a[1])
        rates = [(b[2] - a[2]) / (b[1] - a[1]) for a, b in zip(seen, seen[1:]) if b[1] - a[1] >= 3]
        t0, u0, f0, _ = seen[0]
        t1, u1, f1, last = seen[-1]
        print(f"controller: uptime {u0} -> {u1} s over {t1 - t0:.0f} s of test, restarts seen {restarts}, "
              f"last reset reason '{last['reset']}'")
        if u1 > u0:
            print(f"radar: {f1 - f0} frames, {(f1 - f0) / (u1 - u0):.1f} per second overall"
                  + (f"; across gaps of 3 s or more: min {min(rates):.1f}, max {max(rates):.1f} per second "
                     f"({len(rates)} gaps)" if rates else ""))
        states = {}
        for *_, r in seen:
            states[r["comm"]] = states.get(r["comm"], 0) + 1
        print("radar state seen:", states)
        signal = [int(r["rssi"]) for *_, r in seen if r["rssi"] not in ("", "None")]
        if signal:
            print(f"RSSI dBm: min {min(signal)}, max {max(signal)}")


if __name__ == "__main__":
    sys.exit(main())
