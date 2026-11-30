"""Alternate Wi-Fi power saving on and off and measure each period.

    python scripts/compare_power_save.py HOST --minutes 3 --rounds 2 --out DIR [--serial PORT]

Alternating periods spreads changes in the radio link over both settings. The
setting is not stored, and is switched back off at the end.
"""
import argparse
import getpass
import json
import os
import subprocess
import sys
import time
import urllib.parse
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from ota_upload import authorization, key_from_serial, wait_for  # noqa: E402


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("host")
    parser.add_argument("--minutes", type=float, default=3)
    parser.add_argument("--rounds", type=int, default=2)
    parser.add_argument("--out", required=True)
    parser.add_argument("--serial", metavar="PORT")
    args = parser.parse_args()
    key = os.environ.get("ROOM_KEY") or (
        key_from_serial(args.serial) if args.serial else getpass.getpass("Setup key: "))
    base = "http://" + args.host

    def set_mode(mode):
        for _ in range(20):
            try:
                request = urllib.request.Request(
                    base + "/api/diagnostics/power-save",
                    data=urllib.parse.urlencode({"mode": mode}).encode(),
                    headers={"X-Room-Request": "1",
                             "Content-Type": "application/x-www-form-urlencoded",
                             "Authorization": authorization(base, key, "/api/diagnostics/power-save")})
                urllib.request.urlopen(request, timeout=15).read()
                time.sleep(12)  # the driver state is sampled every 10 s
                state = json.loads(wait_for(base + "/api/diagnostics", 60))["wifi"]["powerSave"]
                if state == (mode == "on"):
                    return
            except OSError:
                time.sleep(2)
        raise SystemExit("Could not set power saving " + mode)

    wait_for(base + "/api/status", 60)
    try:
        for number in range(1, args.rounds + 1):
            for mode in ("on", "off"):
                set_mode(mode)
                name = f"round{number}-power-save-{mode}"
                print(f"\n######## {name} (confirmed by the Wi-Fi driver) {time.strftime('%H:%M:%S')}",
                      flush=True)
                subprocess.run([sys.executable, os.path.join(HERE, "link_monitor.py"), args.host,
                                "--minutes", str(args.minutes), "--label", name,
                                "--out", os.path.join(args.out, name)], check=False)
    finally:
        set_mode("off")
        print("power saving restored to off")


if __name__ == "__main__":
    main()
