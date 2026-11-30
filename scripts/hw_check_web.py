"""Physical hardware check: web authentication, hostile requests and zones.

    python scripts/hw_check_web.py HOST SERIAL_PORT

Needs a running controller with an LD2450. Saves test zones, compares them with
live target positions, then restores the previous layout. Sends deliberately bad
requests. The setup key is read over serial (this restarts the board once) and
is never printed.
"""
import json
import os
import sys
import time
import urllib.error
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ota_upload import key_from_serial, wait_for  # noqa: E402

if len(sys.argv) != 3:
    raise SystemExit(__doc__)
base, port = "http://" + sys.argv[1], sys.argv[2]
key = key_from_serial(port)
wait_for(base + "/api/status", 30)


def opener(password):
    manager = urllib.request.HTTPPasswordMgrWithDefaultRealm()
    manager.add_password(None, base, "admin", password)
    return urllib.request.build_opener(urllib.request.HTTPDigestAuthHandler(manager))


retries = []


def call(path, body=None, auth=None, header=True, ctype="application/json"):
    headers = {}
    if body is not None:
        headers["Content-Type"] = ctype
        if header:
            headers["X-Room-Request"] = "1"
    request = urllib.request.Request(base + path, data=body, headers=headers)
    client = opener(auth) if auth else urllib.request.build_opener()
    # Every request made here is safe to repeat; a weak Wi-Fi link can stall one.
    for attempt in range(1, 5):
        try:
            with client.open(request, timeout=10) as reply:
                return reply.status, reply.read().decode()
        except urllib.error.HTTPError as error:
            return error.code, error.read().decode(errors="replace")
        except OSError:
            retries.append(path)
            if attempt == 4:
                raise


def check(name, ok, detail=""):
    print(("PASS " if ok else "FAIL ") + name + (f"  [{detail}]" if detail else ""))


original = json.loads(call("/api/layout")[1])
layout_body = json.dumps(original).encode()

check("config needs a login", call("/api/config")[0] == 401)
check("wrong password refused", call("/api/config", auth="wrong-password")[0] == 401)
check("save without request header refused",
      call("/api/layout", layout_body, auth=key, header=False)[0] == 403)
check("save without login refused", call("/api/layout", layout_body)[0] == 401)
code, text = call("/api/config", auth=key)
config = json.loads(text) if code == 200 else {}
check("config with login", code == 200, f"model {config.get('model')}")
wifi = config.get("wifi", {})
check("config never returns the Wi-Fi password",
      set(wifi) == {"ssid", "bssid", "channel", "useBssid", "passwordSet"})
check("restart without login refused", call("/api/restart", b"")[0] == 401)
boot_uptime = json.loads(call("/api/status")[1])["device"]["uptimeS"]
check("raw update without login refused",
      call("/api/update", b"x", ctype="text/plain")[0] == 401)
check("raw update without header refused",
      call("/api/update", b"x", ctype="application/octet-stream", header=False)[0] == 403)
check("raw update with login rejected",
      call("/api/update", b"x", auth=key, ctype="text/plain")[0] == 400)
check("empty update rejected", call("/api/update", b"", ctype="text/plain")[0] == 401)
CRLF = chr(13) + chr(10)
form = CRLF.join(['--b', 'Content-Disposition: form-data; name="firmware"; filename="f.bin"',
                  'Content-Type: application/octet-stream', '', 'not firmware', '--b--', '']).encode()
multipart = "multipart/form-data; boundary=b"
check("form update without login refused",
      call("/api/update", form, ctype=multipart)[0] == 401)
code, text = call("/api/update", form, auth=key, ctype=multipart)
check("invalid firmware rejected", code == 500, text)
for path in ("/api/settings", "/api/wifi/save", "/api/wifi/forget", "/api/wifi/scan"):
    check("form upload to " + path + " refused", call(path, form, ctype=multipart)[0] == 401)
check("no restart during hostile requests",
      json.loads(call("/api/status")[1])["device"]["uptimeS"] >= boot_uptime)

form_type = "application/x-www-form-urlencoded"
for path, body in (("/api/radar/tracking", b"mode=multi"), ("/api/radar/query", b""),
                   ("/api/radar/counts/reset", b""), ("/api/radar/capture", b"action=start"),
                   ("/api/diagnostics/power-save", b"mode=on")):
    check(path + " needs a login", call(path, body, ctype=form_type)[0] == 401)
    check(path + " needs the request header",
          call(path, body, auth=key, header=False, ctype=form_type)[0] == 403)
check("unknown tracking mode rejected",
      call("/api/radar/tracking", b"mode=both", auth=key, ctype=form_type)[0] == 400)

bad = dict(original, width=100)
code, text = call("/api/layout", json.dumps(bad).encode(), auth=key)
check("invalid layout rejected", code == 400, text)

# A zone covering the whole room, and one in a corner far from the sensor.
test = json.loads(json.dumps(original))
test["zones"][0] = {"enabled": True, "name": "Whole room", "x": 0, "y": 0,
                    "width": test["width"], "depth": test["depth"]}
test["zones"][1] = {"enabled": True, "name": "Far corner", "x": 0,
                    "y": test["depth"] - 200, "width": 200, "depth": 200}
try:
    code, text = call("/api/layout", json.dumps(test).encode(), auth=key)
    check("test zones saved", code == 200, text)
    samples, agree, occupied, counts = 0, 0, 0, set()
    for _ in range(40):
        sensor = json.loads(call("/api/status")[1])["sensors"][0]
        if sensor["comm"] == "online":
            samples += 1
            tracking = sensor["tracking"]
            counts.add(tracking["targetCount"])
            zones = {z["name"]: z["presence"] for z in tracking["zones"]}
            expect = "occupied" if any(t["inRoom"] for t in tracking["targets"]) else "clear"
            far = "occupied" if any(
                0 <= t["roomX"] <= 200 and t["roomY"] >= test["depth"] - 200
                and t["roomY"] <= test["depth"] for t in tracking["targets"]) else "clear"
            agree += zones.get("Whole room") == expect and zones.get("Far corner") == far
            occupied += zones.get("Whole room") == "occupied"
        time.sleep(0.25)
    check("zone states match live target positions", samples > 0 and agree == samples,
          f"{agree}/{samples} samples, room occupied in {occupied}, target counts {sorted(counts)}")
    check("revision changed", json.loads(call("/api/layout")[1])["revision"] > original["revision"])
finally:
    code, text = call("/api/layout", layout_body, auth=key)
    check("original layout restored", code == 200
          and json.loads(call("/api/layout")[1])["zones"] == original["zones"])
print(f"network retries needed: {len(retries)}")
