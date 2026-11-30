"""Browser test of the dashboard's link handling against a SIMULATED controller.

    python scripts/test_dashboard_link.py [--screenshot FILE]

Serves web/ locally with made-up data, makes the fake controller slow,
unreachable and radar-less, and checks what the page shows. Uses headless Edge
or Chrome. No hardware involved.
"""
import argparse
import base64
import json
import os
import shutil
import sys
import tempfile
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from browser_load import BROWSERS, DevTools  # noqa: E402

WEB = os.path.join(HERE, "..", "web")
FILES = {"/": ("index.html", "text/html"), "/app.js": ("app.js", "application/javascript"),
         "/app.css": ("app.css", "text/css"), "/logo.png": ("logo.png", "image/png")}
state = {"mode": "ok", "uptime": 100}
CAPTURE = [f"{1000 + i * 50},AA FF 03 00 {i % 256:02X}\n" for i in range(60)]


def sensor():
    online = state["mode"] != "radar-off"
    return {"id": "sim-uart2", "name": "Sim", "room": "Sim room", "model": "LD2450", "transport": "UART",
            "comm": "online" if online else "offline", "presence": "clear" if online else "unavailable",
            "moving": False if online else None, "stationary": False if online else None,
            "lastUpdateAgeMs": 50 if online else 9000, "firmware": None,
            "capabilities": {"tracking": True, "distanceGates": False, "outPin": False},
            "stats": {"bytes": 1, "validFrames": 1, "invalidFrames": 0, "ackFrames": 0},
            "tracking": {"mode": None, "targetCount": 0 if online else None, "targets": [] if online else None,
                         "zones": [], "framesWithTargets": [1, 0, 0, 0], "frame": 1, "slots": None,
                         "config": {"requested": None, "setResult": "not_run", "queryResult": "not_run",
                                    "firmwareResult": "not_run", "busy": False, "confirmedAgeS": None},
                         "sensorFilter": {"queryResult": "not_run", "type": None}}}


def stat():
    return {"count": 3, "last": 5000, "min": 1000, "average": 2000, "max": 9000}


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def reply(self, body, kind="application/json", headers=()):
        data = body if isinstance(body, bytes) else json.dumps(body).encode()
        self.send_response(200)
        self.send_header("Content-Type", kind)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Content-Security-Policy", "default-src 'self'")
        for name, value in headers:
            self.send_header(name, value)
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        path, _, query = self.path.partition("?")
        if path in FILES:
            name, kind = FILES[path]
            with open(os.path.join(WEB, name), "rb") as handle:
                return self.reply(handle.read(), kind)
        mode = state["mode"]
        if mode == "down":
            self.close_connection = True
            return  # close without any reply
        if path == "/api/status":
            try:
                time.sleep({"slow": 1.8, "hang": 7}.get(mode, 0))
                state["uptime"] += 1
                self.reply({"device": {"name": "SIM", "version": "sim", "resetReason": "-",
                                       "uptimeS": state["uptime"], "freeHeap": 1, "minFreeHeap": 1},
                            "network": {"mode": "connected", "connected": True, "ssid": "sim", "ip": "",
                                        "hostname": "sim", "rssi": -60, "apOpen": state["mode"] == "setup",
                                        "openSetup": state["mode"] == "setup", "apSsid": "",
                                        "apIp": "", "apClients": 0, "reconnects": 0},
                            "layoutRevision": 1, "sensors": [sensor()]})
            except OSError:
                pass  # the browser gave up waiting
            return
        if path == "/api/config":
            return self.reply({"deviceName": "SIM", "sensorName": "Sim", "roomName": "Sim room",
                               "model": "LD2450", "wifi": {"ssid": "", "bssid": "", "channel": 0,
                                                           "useBssid": False, "passwordSet": False}})
        if path == "/api/layout":
            return self.reply({"revision": 1, "width": 4000, "depth": 5000, "sensorX": 2000, "sensorY": 0,
                               "heading": 0, "mirrorX": False, "zones": [
                                   {"enabled": False, "name": "", "x": 0, "y": 0, "width": 0, "depth": 0}] * 4})
        if path == "/api/events":
            return self.reply({"events": [{"uptimeS": 90, "text": "Simulated event"}]})
        if path == "/api/diagnostics":
            return self.reply({"system": {"uptimeS": 100, "resetReason": "sim", "freeHeap": 200000,
                                          "minFreeHeap": 150000, "largestBlock": 100000,
                                          "minLargestBlock": 90000, "loopStackFree": 5000,
                                          "loopStackSize": 8192, "netStackFree": 6000,
                                          "netStackSize": 12288, "maxLockWaitUs": 40},
                               "web": {"requests": 10, "slowRequests": 1, "sendFailures": 2,
                                       "silentDropped": 3, "requestMs": stat(), "connectionMs": stat()},
                               "wifi": {"disconnects": 1, "reconnects": 1, "channel": 10,
                                        "bssid": "00:00:00:00:00:01", "lockedToBssid": True,
                                        "powerSave": False,
                                        "signal": [[i * 10, -55 - i % 15] for i in range(100)],
                                        "reasons": [{"uptimeS": 50, "code": 200, "text": "beacons lost"}]},
                               "radar": {"bytes": 100, "validFrames": 3, "invalidFrames": 0,
                                         "loopGapUs": stat(), "maxBacklogBytes": 60, "uartOverflows": 0,
                                         "uartErrors": 0, "sensorTimeouts": 0, "sensorPausesForCommands": 1}})
        if path == "/api/radar":
            return self.reply({"capture": {"recording": False, "full": False, "bytes": 600,
                                           "capacity": 65536, "seconds": 3}, "trace": []})
        if path == "/api/radar/capture":
            offset = int(query.split("=")[1]) if "=" in query else 0
            page = CAPTURE[offset // 10:offset // 10 + 25]
            return self.reply("".join(page).encode(), "text/plain",
                              [("X-Next-Offset", str(offset + 10 * len(page))),
                               ("X-Total", str(10 * len(CAPTURE)))])
        self.send_response(404)
        self.end_headers()


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--screenshot")
    args = parser.parse_args()
    browser = next((b for b in BROWSERS if os.path.exists(b) or shutil.which(b)), None)
    if not browser:
        raise SystemExit("No Edge or Chrome found")

    server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    server.daemon_threads = True
    threading.Thread(target=server.serve_forever, daemon=True).start()
    results = []

    def check(name, ok, detail=""):
        results.append(ok)
        print(("PASS " if ok else "FAIL ") + name + (f"  [{detail}]" if detail else ""), flush=True)

    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as work:
        page = DevTools(browser, work)
        console = []

        def call(method, **params):
            wanted = page.send(method, **params)
            end = time.time() + 30
            while True:
                message = page.receive(end)
                if message is None:
                    raise TimeoutError(method)
                if message.get("method") == "Runtime.exceptionThrown":
                    console.append(json.dumps(message["params"])[:300])
                if message.get("id") == wanted:
                    return message.get("result", {})

        def run(expression):
            return call("Runtime.evaluate", expression=expression, returnByValue=True,
                        awaitPromise=True).get("result", {}).get("value")

        def view():
            return json.loads(run(
                "JSON.stringify(Object.assign(window.linkStats(), {presence: topPresence.textContent,"
                "age: topAge.textContent, lost: lostBanner.classList.contains('active'),"
                "slow: slowBanner.classList.contains('active'),"
                "radar: radarBanner.classList.contains('active'),"
                "cards: [...document.querySelectorAll('#overviewCards .value-large')].map(e => e.textContent)}))"))

        def until(condition, seconds):
            """Poll the page until the condition holds; return (met, last view, time)."""
            start = time.time()
            while True:
                seen = view()
                if condition(seen) or time.time() - start > seconds:
                    return condition(seen), seen, time.time() - start
                time.sleep(0.25)

        try:
            call("Runtime.enable")
            call("Page.enable")
            call("Page.navigate", url=f"http://127.0.0.1:{server.server_port}/#overview")
            time.sleep(3)
            # Count status requests in flight as the browser sees them.
            run("(() => { window.__now = 0; window.__most = 0; const real = window.fetch;"
                "window.fetch = (url, options) => { if (!String(url).includes('/api/status'))"
                " return real(url, options); window.__most = Math.max(window.__most, ++window.__now);"
                "return real(url, options).finally(() => window.__now--); }; })()")
            ok, v, _ = until(lambda v: v["state"] == "online" and v["presence"] == "CLEAR", 8)
            check("healthy controller: online, presence shown", ok, v["state"])

            state["mode"] = "slow"
            ok, v, _ = until(lambda v: v["state"] == "slow" and v["slow"], 10)
            check("slow replies are reported as slow, not lost", ok and not v["lost"], v["state"])

            state["mode"] = "down"
            ok, v, took = until(lambda v: v["state"] == "lost", 20)
            check("unreachable controller is reported as lost", ok and v["lost"], f"after {took:.1f} s")
            check("no stale or empty reading while lost", v["presence"] == "UNAVAILABLE"
                  and not v["showingData"] and v["cards"] == ["UNAVAILABLE"],
                  f"{v['presence']}, cards {v['cards']}")
            check("age of the last update is shown", v["age"].endswith("s ago"), v["age"])
            time.sleep(3)
            older = view()
            check("age keeps counting while lost",
                  float(older["age"].split()[0]) > float(v["age"].split()[0]), older["age"])

            state["mode"] = "ok"
            ok, v, took = until(lambda v: v["state"] == "online" and v["presence"] == "CLEAR", 15)
            check("recovers without a page reload", ok and v["recoveries"] >= 1, f"after {took:.1f} s")

            state["mode"] = "hang"
            ok, v, took = until(lambda v: v["state"] == "lost", 30)
            check("requests that never answer time out into lost", ok and v["timeouts"] >= 1,
                  f"after {took:.1f} s, {v['timeouts']} timeouts")
            check("data goes unavailable once stale", v["presence"] == "UNAVAILABLE")
            state["mode"] = "ok"
            ok, v, took = until(lambda v: v["state"] == "online", 25)
            check("recovers after hung requests", ok, f"after {took:.1f} s")

            state["mode"] = "radar-off"
            ok, v, _ = until(lambda v: v["radar"], 8)
            check("radar loss is distinct from connection loss",
                  ok and v["state"] == "online" and not v["lost"] and v["presence"] == "UNAVAILABLE",
                  f"{v['state']}, {v['presence']}")
            state["mode"] = "ok"
            ok, v, _ = until(lambda v: not v["radar"] and v["presence"] == "CLEAR", 8)
            check("radar recovery clears the warning", ok)
            most = run("window.__most")
            check("status requests never overlap", most == 1, f"most at once: {most}")

            run("location.hash = 'overview'")
            time.sleep(1)
            check("forms are locked on the home network", run(
                "document.querySelector('#wifiForm fieldset').disabled") is True)
            state["mode"] = "setup"
            time.sleep(4)
            check("first-time setup opens the Wi-Fi form without sign-in", run(
                "!document.querySelector('#wifiForm fieldset').disabled && location.hash === '#network'"
                " && document.querySelector('#updateForm fieldset').disabled"
                " && document.querySelector('#layoutForm fieldset').disabled") is True)
            state["mode"] = "ok"
            run("location.hash = 'diagnostics'")
            time.sleep(5)
            check("diagnostics page filled", run(
                "['browserRows','webRows','wifiRows','memoryRows','processingRows','reasonRows']"
                ".every(id => document.getElementById(id).children.length > 0)"))
            csv = run("(() => { let text; window.saveFile = (n, t) => { text = t; }; "
                      "document.getElementById('exportCsv').click(); return text; })()") or ""
            wanted = ('"section"', '"browser"', '"request"', '"rssi"', '"disconnect"', '"event"', '"timeout"')
            check("CSV export holds browser, device and event data", all(w in csv for w in wanted),
                  f"{csv.count(chr(10))} lines")
            if args.screenshot:
                size = run("document.documentElement.scrollHeight")
                call("Emulation.setDeviceMetricsOverride", width=1280, height=900,
                     deviceScaleFactor=1, mobile=False)
                time.sleep(1)
                size = run("document.documentElement.scrollHeight")
                shot = call("Page.captureScreenshot", captureBeyondViewport=True,
                            clip={"x": 0, "y": 0, "width": 1280, "height": min(size, 2400), "scale": 1})
                with open(args.screenshot, "wb") as handle:
                    handle.write(base64.b64decode(shot["data"]))
            run("location.hash = 'radar'")
            time.sleep(4)
            downloaded = run("new Promise(resolve => { window.saveFile = (n, t) => resolve(t); "
                             "document.getElementById('captureLink').click(); "
                             "setTimeout(() => resolve(null), 15000); })")
            check("paged recording download is complete", downloaded == "".join(CAPTURE))
            check("no script errors", not console, console[0] if console else "")
        finally:
            page.close()
            server.shutdown()
    print(f"{sum(results)} of {len(results)} checks passed")
    return 0 if all(results) else 1


if __name__ == "__main__":
    sys.exit(main())
