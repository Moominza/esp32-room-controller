"""Hold the dashboard open in headless Edge/Chrome and record what the browser sees.

    python scripts/browser_load.py HOST --instances 1 --seconds 300 --out FILE

Each instance is a separate browser, so every page counts as visible and polls
at its full rate. Like a person, it reloads a page that has received no status
reply for 30 s. Records request durations, failed requests, console errors, how
many loads were needed and when the page first worked. Standard library only.
"""
import argparse
import base64
import json
import os
import shutil
import socket
import struct
import subprocess
import tempfile
import threading
import time
import urllib.request

BROWSERS = [r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
            r"C:\Program Files\Microsoft\Edge\Application\msedge.exe",
            "msedge", "google-chrome", "chromium"]


class DevTools:
    def __init__(self, browser, workdir):
        self.profile = tempfile.mkdtemp(dir=workdir)
        self.process = subprocess.Popen(
            [browser, "--headless", "--disable-gpu", "--no-first-run", "--remote-debugging-port=0",
             "--disable-background-timer-throttling", "--disable-renderer-backgrounding",
             "--disable-backgrounding-occluded-windows",
             f"--user-data-dir={self.profile}", "about:blank"],
            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        port_file = os.path.join(self.profile, "DevToolsActivePort")
        for _ in range(200):
            if os.path.exists(port_file) and open(port_file).read().strip():
                break
            time.sleep(0.1)
        port = int(open(port_file).read().split()[0])
        pages = json.load(urllib.request.urlopen(f"http://127.0.0.1:{port}/json/list", timeout=10))
        path = next(p for p in pages if p["type"] == "page")["webSocketDebuggerUrl"].split(str(port), 1)[1]
        self.sock = socket.create_connection(("127.0.0.1", port), timeout=10)
        key = base64.b64encode(os.urandom(16)).decode()
        self.sock.sendall((f"GET {path} HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\nUpgrade: websocket\r\n"
                           f"Connection: Upgrade\r\nSec-WebSocket-Key: {key}\r\n"
                           "Sec-WebSocket-Version: 13\r\n\r\n").encode())
        self.buffer = b""
        while b"\r\n\r\n" not in self.buffer:
            self.buffer += self.sock.recv(4096)
        self.buffer = self.buffer.split(b"\r\n\r\n", 1)[1]
        self.counter = 0

    def send(self, method, **params):
        self.counter += 1
        data = json.dumps({"id": self.counter, "method": method, "params": params}).encode()
        mask, n = os.urandom(4), len(data)
        head = bytes([0x81, 0x80 | n]) if n < 126 else bytes([0x81, 0xFE]) + struct.pack(">H", n)
        self.sock.sendall(head + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(data)))
        return self.counter

    def _need(self, n, deadline):
        while len(self.buffer) < n:
            if time.time() > deadline:
                raise TimeoutError
            try:
                self.sock.settimeout(1)
                piece = self.sock.recv(65536)
            except socket.timeout:
                continue
            if not piece:
                raise ConnectionError("browser closed")
            self.buffer += piece

    def receive(self, deadline):
        """Next message, or None at the deadline. Partial data is kept."""
        try:
            self._need(2, deadline)
            n, header = self.buffer[1] & 0x7F, 2
            if n == 126:
                self._need(4, deadline)
                n, header = struct.unpack(">H", self.buffer[2:4])[0], 4
            elif n == 127:
                self._need(10, deadline)
                n, header = struct.unpack(">Q", self.buffer[2:10])[0], 10
            self._need(header + n, deadline)
        except TimeoutError:
            return None
        body, self.buffer = self.buffer[header:header + n], self.buffer[header + n:]
        return json.loads(body)

    def close(self):
        # Ending only the first process leaves the browser's other processes
        # running, so ask the whole browser to quit.
        try:
            self.send("Browser.close")
            time.sleep(1.5)
        except OSError:
            pass
        if os.name == "nt":
            subprocess.run(["taskkill", "/F", "/T", "/PID", str(self.process.pid)],
                           capture_output=True)
        else:
            self.process.kill()
        self.process.wait()
        shutil.rmtree(self.profile, ignore_errors=True)


def watch(index, browser, url, seconds, workdir, result):
    page = DevTools(browser, workdir)
    started, requests = {}, []
    log = {"instance": index, "requests": requests, "console": [], "page": None, "loads": 1,
           "working_after_s": None}
    try:
        for domain in ("Network", "Runtime", "Log", "Page"):
            page.send(domain + ".enable")
        # Without this the page can end up "hidden", where it polls far less
        # often and the test puts much less load on the controller.
        page.send("Emulation.setFocusEmulationEnabled", enabled=True)
        page.send("Page.navigate", url=url)
        begin = loaded = time.time()
        while True:
            event = page.receive(min(begin + seconds, time.time() + 1))
            now = time.time()
            if now >= begin + seconds:
                break
            if log["working_after_s"] is None and now - loaded >= 30:
                page.send("Page.reload", ignoreCache=False)
                log["loads"] += 1
                loaded = now
            if event is None:
                continue
            method, p = event.get("method"), event.get("params", {})
            if method == "Network.requestWillBeSent":
                started[p["requestId"]] = (p["timestamp"], p["request"]["url"], time.time() - begin)
            elif method in ("Network.loadingFinished", "Network.loadingFailed"):
                item = started.pop(p["requestId"], None)
                if item:
                    requests.append({"t": round(item[2], 2), "url": item[1].split(url.split("#")[0])[-1],
                                     "ms": round((p["timestamp"] - item[0]) * 1000),
                                     "error": p.get("errorText", "") if method.endswith("Failed") else ""})
                    if (log["working_after_s"] is None and not requests[-1]["error"]
                            and item[1].endswith("api/status")):
                        log["working_after_s"] = round(time.time() - begin, 1)
            elif method == "Runtime.exceptionThrown":
                log["console"].append(p["exceptionDetails"].get("text", "") + " " +
                                      p["exceptionDetails"].get("exception", {}).get("description", "")[:300])
            elif method == "Log.entryAdded" and p["entry"]["level"] == "error":
                log["console"].append(p["entry"]["text"][:200])
        log["unfinished"] = len(started)
        # What the page itself reports, if this firmware's page provides it.
        wanted = page.send("Runtime.evaluate", returnByValue=True,
                           expression="window.linkStats ? JSON.stringify(Object.assign("
                                      "window.linkStats(), {hidden: document.hidden})) : null")
        end = time.time() + 10
        while True:
            event = page.receive(end)
            if event is None:
                break
            if event.get("id") == wanted:
                value = event.get("result", {}).get("result", {}).get("value")
                log["page"] = json.loads(value) if value else None
                break
    except ConnectionError as error:
        log["console"].append(str(error))
    finally:
        page.close()
        result[index] = log


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("host")
    parser.add_argument("--instances", type=int, default=1)
    parser.add_argument("--seconds", type=float, default=300)
    parser.add_argument("--tab", default="live")
    parser.add_argument("--out", required=True)
    args = parser.parse_args()

    browser = next((b for b in BROWSERS if os.path.exists(b) or shutil.which(b)), None)
    if not browser:
        raise SystemExit("No Edge or Chrome found")
    result = {}
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as workdir:
        threads = [threading.Thread(target=watch, args=(
            i, browser, f"http://{args.host}/#{args.tab}", args.seconds, workdir, result))
            for i in range(args.instances)]
        for thread in threads:
            thread.start()
        for thread in threads:
            thread.join()
    with open(args.out, "w", encoding="utf-8") as handle:
        json.dump([result[i] for i in sorted(result)], handle)
    for i in sorted(result):
        requests = result[i]["requests"]
        status = sorted(r["ms"] for r in requests if r["url"].endswith("api/status") and not r["error"])
        times = [r["t"] for r in requests if r["url"].endswith("api/status")]
        spacing = sorted(b - a for a, b in zip(times, times[1:]))
        failed = [r for r in requests if r["error"]]
        errors = {}
        for r in failed:
            errors[r["error"]] = errors.get(r["error"], 0) + 1
        line = f"browser {i + 1}: {len(requests)} requests, {len(failed)} failed {errors}"
        if status:
            line += (f"; status ms median {status[len(status) // 2]}, "
                     f"p95 {status[int(len(status) * .95)]}, max {status[-1]}")
        if spacing:
            line += (f"; {len(times)} status requests, typical spacing "
                     f"{spacing[len(spacing) // 2]:.1f} s, last at {times[-1]:.0f} s")
        working = result[i]["working_after_s"]
        print(line + f"; console errors {len(result[i]['console'])}; page loads {result[i]['loads']}, "
              + ("never worked" if working is None else f"working after {working} s"))
        if result[i]["page"]:
            print("  page reports:", result[i]["page"])


if __name__ == "__main__":
    main()
