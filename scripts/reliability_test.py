"""Run the four-phase communication test.

    python scripts/reliability_test.py HOST --minutes-per-phase 5 --out DIR [--serial PORT]

Phases: 1 ping only; 2 plus status polling; 3 plus one browser; 4 plus three
browsers. Serial output is logged throughout. Close other dashboard tabs first.
"""
import argparse
import os
import subprocess
import sys
import time

PHASES = [("1-ping-only", False, 0), ("2-http-poll", True, 0),
          ("3-one-browser", True, 1), ("4-three-browsers", True, 3)]


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("host")
    parser.add_argument("--minutes-per-phase", type=float, default=5)
    parser.add_argument("--out", required=True)
    parser.add_argument("--serial", metavar="PORT")
    parser.add_argument("--phases", help="comma-separated phase names; default all")
    args = parser.parse_args()

    here = os.path.dirname(os.path.abspath(__file__))
    wanted = args.phases.split(",") if args.phases else [p[0] for p in PHASES]
    for name, http, browsers in [p for p in PHASES if p[0] in wanted]:
        folder = os.path.join(args.out, name)
        os.makedirs(folder, exist_ok=True)
        print(f"\n######## {name} started {time.strftime('%H:%M:%S')}", flush=True)
        monitor = [sys.executable, os.path.join(here, "link_monitor.py"), args.host,
                   "--minutes", str(args.minutes_per_phase), "--out", folder, "--label", name]
        if args.serial:
            monitor += ["--serial", args.serial]
        if not http:
            monitor += ["--no-http"]
        load = None
        if browsers:
            load = subprocess.Popen(
                [sys.executable, os.path.join(here, "browser_load.py"), args.host,
                 "--instances", str(browsers), "--seconds", str(args.minutes_per_phase * 60),
                 "--out", os.path.join(folder, "browser.json")],
                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        subprocess.run(monitor, check=False)
        if load:
            print(load.communicate(timeout=120)[0].strip(), flush=True)
    print("\nfinished", time.strftime("%H:%M:%S"))


if __name__ == "__main__":
    main()
