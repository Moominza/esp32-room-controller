"""Compress the dashboard files before they are embedded in the firmware.

Run by PlatformIO before each ESP32 build (see platformio.ini), or directly:
    python scripts/gzip_web.py
Output goes to web/dist/, which is not committed.
"""
import gzip
import os

FILES = ("index.html", "app.css", "app.js")


def compress(project):
    source = os.path.join(project, "web")
    target = os.path.join(source, "dist")
    os.makedirs(target, exist_ok=True)
    for name in FILES:
        with open(os.path.join(source, name), "rb") as handle:
            data = handle.read().replace(b"\r\n", b"\n")
        # mtime=0 keeps the output identical for identical input.
        packed = gzip.compress(data, compresslevel=9, mtime=0)
        path = os.path.join(target, name + ".gz")
        if not os.path.exists(path) or open(path, "rb").read() != packed:
            with open(path, "wb") as handle:
                handle.write(packed)
        print(f"web: {name} {len(data)} -> {len(packed)} bytes")


try:
    Import("env")  # type: ignore[name-defined]  # provided by PlatformIO
except NameError:
    compress(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
else:
    compress(env.subst("$PROJECT_DIR"))  # type: ignore[name-defined]
