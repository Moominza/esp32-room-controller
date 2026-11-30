"""Summarise the folders written by reliability_test.py as a Markdown table.

    python scripts/summarise_reliability.py DIR [DIR ...]
"""
import collections
import csv
import json
import os
import re
import sys


def pick(values, q):
    return values[min(len(values) - 1, int(q * len(values)))] if values else None


def text(value, unit=""):
    return "-" if value is None else f"{value:.0f}{unit}"


def phase(folder):
    result = {}
    with open(os.path.join(folder, "ping.csv"), encoding="utf-8") as handle:
        pings = [r["rtt_ms"] for r in csv.DictReader(handle)]
    times = sorted(float(p) for p in pings if p)
    result["pings"] = len(pings)
    result["ping_lost"] = len(pings) - len(times)
    result["ping_median"], result["ping_p95"] = pick(times, .5), pick(times, .95)

    with open(os.path.join(folder, "http.csv"), encoding="utf-8") as handle:
        rows = list(csv.DictReader(handle))
    good = sorted(float(r["total_ms"]) for r in rows if not r["error"])
    result.update(http=len(rows), failed=len(rows) - len(good),
                  slow=sum(1 for v in good if v > 1000), median=pick(good, .5),
                  p95=pick(good, .95), max=good[-1] if good else None)
    result["errors"] = collections.Counter(r["error"] for r in rows if r["error"])
    seen = [r for r in rows if not r["error"] and r["uptime"]]
    result["restarts"] = sum(1 for a, b in zip(seen, seen[1:]) if int(b["uptime"]) < int(a["uptime"]))

    serial = os.path.join(folder, "serial.log")
    result["serial_errors"] = collections.Counter()
    result["live_gap"], previous = None, None
    if os.path.exists(serial):
        with open(serial, encoding="utf-8", errors="replace") as handle:
            for line in handle:
                found = re.match(r"\s*([\d.]+) (.*)", line)
                if not found:
                    continue
                at, body = float(found.group(1)), found.group(2)
                if "[radar] LD2450 targets" in body:
                    if previous is not None:
                        result["live_gap"] = max(result["live_gap"] or 0, at - previous)
                    previous = at
                elif re.search(r"\[E\]|rst:0x|Guru|panic|Brownout|abort\(\)|offline|disconnect|\[wifi\]", body):
                    key = re.sub(r"^\[\s*\d+\]", "", body)
                    key = re.sub(r"fd \d+", "fd N", key)[:110]
                    result["serial_errors"][key] += 1

    browser = os.path.join(folder, "browser.json")
    result["browser"] = None
    if os.path.exists(browser):
        with open(browser, encoding="utf-8") as handle:
            pages = json.load(handle)
        requests = [r for page in pages for r in page["requests"]]
        status = sorted(r["ms"] for r in requests if r["url"].endswith("api/status") and not r["error"])
        result["browser"] = {
            "requests": len(requests),
            "status_ok": len(status),
            "failed": sum(1 for r in requests if r["error"]),
            "errors": collections.Counter(r["error"] for r in requests if r["error"]),
            "median": pick(status, .5), "p95": pick(status, .95),
            "pages": [page.get("page") for page in pages],
            "loads": [page.get("loads") for page in pages],
            "working": [page.get("working_after_s") for page in pages],
            "unfinished": sum(page.get("unfinished", 0) for page in pages),
        }
    return result


def main():
    for root in sys.argv[1:]:
        print(f"\n### {root}\n")
        print("| Phase | Pings lost | Ping median / p95 | HTTP failed | HTTP > 1 s | HTTP median / p95 / max "
              "| Restarts | Largest gap in radar output |")
        print("|---|---|---|---|---|---|---|---|")
        details = []
        for name in sorted(os.listdir(root)):
            folder = os.path.join(root, name)
            if not os.path.isfile(os.path.join(folder, "ping.csv")):
                continue
            r = phase(folder)
            share = f"{r['ping_lost']}/{r['pings']} ({100 * r['ping_lost'] / max(1, r['pings']):.1f} %)"
            http = bool(r["http"])
            gap = "-" if r["live_gap"] is None else "%.1f s" % r["live_gap"]
            print(f"| {name} | {share} | {text(r['ping_median'])} / {text(r['ping_p95'], ' ms')} | "
                  + (f"{r['failed']}/{r['http']} ({100 * r['failed'] / r['http']:.1f} %) | {r['slow']} | "
                     f"{text(r['median'])} / {text(r['p95'])} / {text(r['max'], ' ms')} | {r['restarts']} | "
                     if http else "- | - | - | - | ")
                  + f"{gap} |")
            details.append((name, r))
        for name, r in details:
            if r["errors"]:
                print(f"\n{name} HTTP failures: {dict(r['errors'])}")
            if r["browser"]:
                b = r["browser"]
                print(f"{name} browser: {b['requests']} finished requests, {b['status_ok']} good status replies "
                      f"(median {text(b['median'])}, p95 {text(b['p95'], ' ms')}), {b['failed']} failed "
                      f"{dict(b['errors'])}, {b['unfinished']} unfinished")
                if any(b["loads"]):
                    print(f"  page loads {b['loads']}, seconds until working {b['working']}")
                for page in b["pages"]:
                    if page:
                        print(f"  page reports {page}")
            for message, count in r["serial_errors"].most_common(6):
                print(f"{name} serial x{count}: {message}")


if __name__ == "__main__":
    main()
