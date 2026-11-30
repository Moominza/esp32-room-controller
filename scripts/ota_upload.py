"""Install firmware over Wi-Fi through the controller's /api/update endpoint.

    python scripts/ota_upload.py HOST [--bin FILE] [--serial PORT]

The password is the device setup key. It is taken from the ROOM_KEY environment
variable, read from the USB serial console with --serial (which restarts the
board once), or asked for. It is never printed. Needs only the standard library,
plus pyserial for --serial.
"""
import argparse
import getpass
import os
import re
import sys
import time
import urllib.error
import urllib.request
import uuid

DEFAULT_BIN = os.path.join(".pio", "build", "esp32dev", "firmware.bin")


def key_from_serial(port):
    import serial

    link = serial.Serial()
    link.port, link.baudrate, link.timeout = port, 115200, 0.2
    link.dtr = False
    link.rts = False
    link.open()
    try:
        time.sleep(0.2)
        deadline, seen, asked = time.time() + 20, b"", 0.0
        while time.time() < deadline:
            if time.time() - asked > 2:
                link.write(b"KEY\n")
                asked = time.time()
            seen += link.read(512)
            found = re.search(rb'web "admin" password\): (\S{12})', seen)
            if found:
                return found.group(1).decode()
    finally:
        link.close()
    raise SystemExit("The controller did not answer KEY on " + port)


def wait_for(url, seconds):
    deadline = time.time() + seconds
    while time.time() < deadline:
        try:
            with urllib.request.urlopen(url, timeout=3) as reply:
                return reply.read().decode()
        except OSError:
            time.sleep(1)
    raise SystemExit("No answer from " + url)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("host")
    parser.add_argument("--bin", default=DEFAULT_BIN)
    parser.add_argument("--serial", metavar="PORT")
    args = parser.parse_args()

    with open(args.bin, "rb") as handle:
        firmware = handle.read()
    if not firmware or firmware[0] != 0xE9:
        raise SystemExit(args.bin + " is not an ESP32 application image")

    key = os.environ.get("ROOM_KEY")
    if not key and args.serial:
        key = key_from_serial(args.serial)
    if not key:
        key = getpass.getpass("Setup key: ")

    base = "http://" + args.host
    wait_for(base + "/api/status", 30)

    boundary = uuid.uuid4().hex
    body = (
        f"--{boundary}\r\n"
        'Content-Disposition: form-data; name="firmware"; filename="firmware.bin"\r\n'
        "Content-Type: application/octet-stream\r\n\r\n"
    ).encode() + firmware + f"\r\n--{boundary}--\r\n".encode()

    passwords = urllib.request.HTTPPasswordMgrWithDefaultRealm()
    passwords.add_password(None, base, "admin", key)
    opener = urllib.request.build_opener(urllib.request.HTTPDigestAuthHandler(passwords))
    request = urllib.request.Request(
        base + "/api/update", data=body, method="POST",
        headers={"Content-Type": "multipart/form-data; boundary=" + boundary,
                 "X-Room-Request": "1"})
    print(f"Uploading {len(firmware)} bytes to {args.host}...")
    try:
        with opener.open(request, timeout=120) as reply:
            print(reply.read().decode())
    except urllib.error.HTTPError as error:
        raise SystemExit(f"Update refused: HTTP {error.code} {error.read().decode(errors='replace')}")

    time.sleep(5)
    status = wait_for(base + "/api/status", 60)
    found = re.search(r'"uptimeS":(\d+)', status)
    print(f"Controller is back, uptime {found.group(1) if found else '?'} s")


if __name__ == "__main__":
    sys.exit(main())
