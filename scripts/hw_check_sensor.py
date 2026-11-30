"""Physical hardware check: sensor type selection and unavailable reporting.

    python scripts/hw_check_sensor.py HOST SERIAL_PORT

Run only with an LD2450 attached. Selects LD2410C (expects "unavailable", never
"clear"), then restores LD2450. The controller restarts several times.
"""
import json
import os
import sys
import time
import urllib.parse
import urllib.request

import serial

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ota_upload import key_from_serial, wait_for  # noqa: E402

if len(sys.argv) != 3:
    raise SystemExit(__doc__)
base, port = "http://" + sys.argv[1], sys.argv[2]
key = key_from_serial(port)
manager = urllib.request.HTTPPasswordMgrWithDefaultRealm()
manager.add_password(None, base, "admin", key)
admin = urllib.request.build_opener(urllib.request.HTTPDigestAuthHandler(manager))


def status():
    return json.loads(wait_for(base + "/api/status", 40))


def check(name, ok, detail=""):
    print(("PASS " if ok else "FAIL ") + name + (f"  [{detail}]" if detail else ""))


def save(values):
    request = urllib.request.Request(base + "/api/settings",
                                     data=urllib.parse.urlencode(values).encode(),
                                     headers={"X-Room-Request": "1"})
    with admin.open(request, timeout=10) as reply:
        return json.loads(reply.read())


with admin.open(base + "/api/config", timeout=10) as reply:
    config = json.loads(reply.read())
names = {k: config[k] for k in ("deviceName", "sensorName", "roomName")}

try:
    save(dict(names, sensorName="Rename check", model="LD2450"))
    time.sleep(1)
    check("rename applies without restart", status()["sensors"][0]["name"] == "Rename check")
    result = save(dict(names, model="LD2410C"))
    check("web switch to LD2410C accepted", result["ok"], result["message"])
    time.sleep(8)
    s = status()
    sensor = s["sensors"][0]
    check("controller restarted", s["device"]["resetReason"] == "software restart"
          and s["device"]["uptimeS"] < 20, f"uptime {s['device']['uptimeS']} s")
    check("LD2410C selected", sensor["model"] == "LD2410C")
    check("wrong sensor type is unavailable, not clear",
          sensor["presence"] == "unavailable" and sensor["comm"] == "never_seen",
          f"{sensor['comm']}, {sensor['stats']['bytes']} bytes received")
    check("no measurement invented", sensor["gates"]["measurement"] is None
          and sensor["moving"] is None)
    check("only LD2410C features offered", "tracking" not in sensor
          and sensor["capabilities"]["distanceGates"])
finally:
    link = serial.Serial()
    link.port, link.baudrate = port, 115200
    link.dtr = False
    link.rts = False
    link.open()
    time.sleep(0.3)
    link.write(b"SENSOR LD2450\n")
    time.sleep(9)
    link.close()
    s = status()
    sensor = s["sensors"][0]
    check("serial switch back to LD2450", sensor["model"] == "LD2450")
    check("LD2450 online again", sensor["comm"] == "online",
          f"presence {sensor['presence']}, {sensor['stats']['validFrames']} frames")
    check("names unchanged", sensor["name"] == names["sensorName"]
          and sensor["room"] == names["roomName"])
    print("firmware:", sensor["firmware"], "mode:", sensor["tracking"]["mode"])
