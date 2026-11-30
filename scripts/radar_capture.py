"""Record raw radar bytes on the controller, download and analyse them.

    python scripts/radar_capture.py HOST --seconds 90 --out capture.txt [--serial PORT]

Recording happens on the controller, so a weak Wi-Fi link does not lose data.
The setup key comes from ROOM_KEY, the serial console, or a prompt, and is never
printed. Analysis is done by analyze_capture.py.
"""
import argparse
import getpass
import http.client
import json
import os
import subprocess
import sys
import time
import urllib.error
import urllib.parse
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ota_upload import authorization, key_from_serial, wait_for  # noqa: E402


def request(url, data=None, headers=None, tries=5):
    """Repeats on network errors: every request used here is safe to repeat."""
    for number in range(1, tries + 1):
        try:
            extra = headers() if headers else {}
            call = urllib.request.Request(url, data=data, headers=extra)
            with urllib.request.urlopen(call, timeout=60) as reply:
                return reply.read()
        except urllib.error.HTTPError as error:
            # A 401 can follow another client's sign-in attempt; sign in again.
            if error.code != 401 or number == tries:
                raise SystemExit(f"HTTP {error.code}: {error.read().decode(errors='replace')}")
        except (OSError, http.client.HTTPException) as error:
            if number == tries:
                raise SystemExit(f"Network failure: {error}")
        time.sleep(2)


def download(base):
    """Fetch the recording page by page, repeating pages lost on the way."""
    parts, offset, total = [], 0, None
    while total is None or offset < total:
        for number in range(1, 21):
            try:
                url = f"{base}/api/radar/capture?offset={offset}"
                with urllib.request.urlopen(url, timeout=15) as reply:
                    page = reply.read()
                    following = int(reply.headers["X-Next-Offset"])
                    total = int(reply.headers["X-Total"])
                break
            except (OSError, http.client.HTTPException) as error:
                if number == 20:
                    raise SystemExit(f"Download stopped at byte {offset}: {error}")
                time.sleep(1)
        if following <= offset < total:
            raise SystemExit("The controller made no progress")
        parts.append(page)
        offset = following
        print(f"\r  downloaded {100 * offset // max(1, total)} %", end="", flush=True)
    print()
    return b"".join(parts)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("host")
    parser.add_argument("--seconds", type=int, default=90)
    parser.add_argument("--out", default="radar-capture.txt")
    parser.add_argument("--serial", metavar="PORT")
    args = parser.parse_args()

    key = os.environ.get("ROOM_KEY")
    if not key and args.serial:
        key = key_from_serial(args.serial)
    if not key:
        key = getpass.getpass("Setup key: ")
    base = "http://" + args.host

    def post(path, fields):
        def headers():
            return {"X-Room-Request": "1", "Content-Type": "application/x-www-form-urlencoded",
                    "Authorization": authorization(base, key, path)}
        return json.loads(request(base + path, urllib.parse.urlencode(fields).encode(), headers))

    wait_for(base + "/api/status", 60)
    post("/api/radar/capture", {"action": "start"})
    print(f"RECORDING for {args.seconds} s. Start the test now.", flush=True)
    time.sleep(args.seconds)
    post("/api/radar/capture", {"action": "stop"})
    state = json.loads(request(base + "/api/radar"))["capture"]
    print(f"Stopped: {state['bytes']} bytes, {state['seconds']} s"
          + (" (buffer filled before the time was up)" if state["full"] else ""))

    data = download(base)
    with open(args.out, "wb") as handle:
        handle.write(data)
    print("Saved", os.path.abspath(args.out), flush=True)
    subprocess.run([sys.executable,
                    os.path.join(os.path.dirname(os.path.abspath(__file__)), "analyze_capture.py"),
                    args.out], check=False)


if __name__ == "__main__":
    main()
