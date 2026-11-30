"""Install firmware over Wi-Fi through the controller's /api/update endpoint.

    python scripts/ota_upload.py HOST [--bin FILE] [--serial PORT]

The password is the device setup key. It is taken from the ROOM_KEY environment
variable, read from the USB serial console with --serial, or asked for. It is
never printed. A failed attempt leaves the running firmware in place and is
retried. Needs only the standard library, plus pyserial for --serial.
"""
import argparse
import getpass
import hashlib
import http.client
import json
import os
import re
import sys
import time
import urllib.error
import urllib.request
import uuid

def default_bin(env):
    return os.path.join(".pio", "build", env, "firmware.bin")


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
            with urllib.request.urlopen(url, timeout=5) as reply:
                return reply.read().decode()
        except (OSError, http.client.HTTPException):
            time.sleep(1)
    raise SystemExit("No answer from " + url)


def md5(text):
    return hashlib.md5(text.encode()).hexdigest()


def authorization(base, key, uri):
    """Digest header for one POST, so the image is not sent twice."""
    try:
        urllib.request.urlopen(base + "/api/config", timeout=15)
    except urllib.error.HTTPError as error:
        challenge = dict(re.findall(r'(\w+)="([^"]*)"', error.headers.get("WWW-Authenticate", "")))
    else:
        raise SystemExit("The controller did not ask for a login")
    cnonce, count = uuid.uuid4().hex, "00000001"
    ha1 = md5(f"admin:{challenge['realm']}:{key}")
    response = md5(f"{ha1}:{challenge['nonce']}:{count}:{cnonce}:auth:{md5('POST:' + uri)}")
    return (f'Digest username="admin", realm="{challenge["realm"]}", nonce="{challenge["nonce"]}", '
            f'uri="{uri}", qop=auth, nc={count}, cnonce="{cnonce}", response="{response}", '
            f'opaque="{challenge["opaque"]}"')


def uptime(base):
    return json.loads(wait_for(base + "/api/status", 60))["device"]["uptimeS"]


def attempt(base, key, body, boundary):
    """Returns the reply text, or raises OSError for a network failure."""
    request = urllib.request.Request(
        base + "/api/update", data=body, method="POST",
        headers={"Content-Type": "multipart/form-data; boundary=" + boundary,
                 "X-Room-Request": "1",
                 "Authorization": authorization(base, key, "/api/update")})
    try:
        with urllib.request.urlopen(request, timeout=90) as reply:
            return reply.read().decode()
    except urllib.error.HTTPError as error:
        message = error.read().decode(errors="replace")
        if error.code in (401, 403):
            raise SystemExit(f"Update refused: HTTP {error.code}. Check the setup key.")
        raise OSError(f"HTTP {error.code} {message}")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("host")
    parser.add_argument("--env", default="esp32s3", choices=("esp32s3", "esp32dev"),
                        help="which build to install (default: esp32s3)")
    parser.add_argument("--bin", help="a firmware file instead of the build for --env")
    parser.add_argument("--serial", metavar="PORT")
    args = parser.parse_args()

    args.bin = args.bin or default_bin(args.env)
    with open(args.bin, "rb") as handle:
        firmware = handle.read()
    if not firmware or firmware[0] != 0xE9:
        raise SystemExit(args.bin + " is not an ESP32 application image")
    chip = {0: "esp32dev", 9: "esp32s3"}.get(firmware[12] if len(firmware) > 12 else -1)
    if chip != args.env and not os.path.dirname(args.bin).endswith(chip or "?"):
        print(f"Note: the file is built for {chip}")

    key = os.environ.get("ROOM_KEY")
    if not key and args.serial:
        key = key_from_serial(args.serial)
    if not key:
        key = getpass.getpass("Setup key: ")

    base = "http://" + args.host
    uptime(base)

    boundary = uuid.uuid4().hex
    body = (
        f"--{boundary}\r\n"
        'Content-Disposition: form-data; name="firmware"; filename="firmware.bin"\r\n'
        "Content-Type: application/octet-stream\r\n\r\n"
    ).encode() + firmware + f"\r\n--{boundary}--\r\n".encode()

    for number in range(1, 5):
        before, started = uptime(base), time.time()
        print(f"Attempt {number}: uploading {len(firmware)} bytes to {args.host}...", flush=True)
        try:
            print(attempt(base, key, body, boundary))
        except (OSError, http.client.HTTPException) as error:
            print(f"  failed after {time.time() - started:.0f} s: {error}", flush=True)
            time.sleep(8)
            # The reply can be lost after a successful install: check for a restart.
            if uptime(base) >= before:
                continue
        time.sleep(5)
        print(f"Controller is back after {time.time() - started:.0f} s, uptime {uptime(base)} s")
        return
    raise SystemExit("Update failed after 4 attempts. The previous firmware is still running.")


if __name__ == "__main__":
    sys.exit(main())
