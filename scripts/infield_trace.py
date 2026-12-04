"""Trace InField's record handling against the SIMULATOR only.

Attaches Frida to a running InField.exe and records probe names, static code
addresses and result codes. No packets, credentials, memory dumps or record
bodies are captured. Refuses to run beside a live-adapter listener, and the
agent makes InField connections to the adapter/gateway ports fail.

Host-only diagnostic; needs scripts/requirements-infield-trace.txt.
"""
import argparse
import hashlib
import json
from pathlib import Path
import socket
import sys
import time

AGENT = Path(__file__).with_name("infield_trace_agent.js")
# InField 5.6.75, the copy whose addresses were analysed.
HASHES = {
    "InField.exe": "7d4de59e0921d815ecce01fc99249d0cf2b5a142bd17f2cb9cda4474fe8d3fc1",
    "ParadoxNetwork.dll": "4d24964806e0cd09ab4005ad2eb2eafda8c34af5e9e719e155fd0f7d70a673c4",
}
ALLOWED_FIELDS = ("probe", "phase", "result", "callers", "sequence", "thread", "ms",
                  "status", "installed", "expected", "reason",
                  "opcode", "length", "message", "code", "step",
                  "index", "value")
# Call chains are capped at 16; the ready report names every installed probe.
LIST_LIMITS = {"callers": 16, "installed": 64}


def hash_matches(actual, expected):
    return actual.lower() == expected.lower()


def verify_binaries(directory):
    for name, expected in HASHES.items():
        digest = hashlib.sha256((directory / name).read_bytes()).hexdigest()
        if not hash_matches(digest, expected):
            raise SystemExit(f"{name} is not the analysed build; probe addresses do not apply")


def sanitise(payload):
    """Keep only the fixed trace fields, with bounded, expected value types."""
    if not isinstance(payload, dict):
        return None
    clean = {}
    for key in ALLOWED_FIELDS:
        if key not in payload:
            continue
        value = payload[key]
        if isinstance(value, bool) or value is None:
            return None
        if isinstance(value, int):
            clean[key] = value
        elif isinstance(value, str) and len(value) <= 64:
            clean[key] = value
        elif (isinstance(value, list) and len(value) <= LIST_LIMITS.get(key, 0)
              and all(isinstance(item, str) and len(item) <= 64 for item in value)):
            clean[key] = value
        else:
            return None
    return clean or None


def describe(event):
    if "status" in event:
        return " ".join(f"{key}={event[key]}" for key in event)
    text = f"{event.get('sequence', 0):4d} {event.get('probe')} {event.get('phase')}"
    if "result" in event:
        text += f" result={event['result']} (0x{event['result'] & 0xffffffff:08X})"
    for key in ("opcode", "length", "message", "code"):
        if key in event:
            text += f" {key}=0x{event[key] & 0xffffffff:X}"
    for key in ("index", "value"):
        if key in event:
            text += f" {key}={event[key]}"
    if "step" in event:
        text += f" step={event['step']}"
    if event.get("callers"):
        text += "\n       callers: " + " < ".join(event["callers"])
    return text


def port_listening(port, addresses):
    for address in addresses:
        with socket.socket() as probe:
            probe.settimeout(0.5)
            if probe.connect_ex((address, port)) == 0:
                return True
    return False


def local_addresses():
    found = {"127.0.0.1"}
    found.update(item[4][0] for item in socket.getaddrinfo(socket.gethostname(), None,
                                                          socket.AF_INET))
    return sorted(found)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--infield-dir", type=Path, default=Path(
        r"C:\Program Files (x86)\Paradox Security Systems\BabyWare\In-Field"))
    parser.add_argument("--out", type=Path, default=Path("captures/infield-trace"))
    parser.add_argument("--duration", type=int, default=3600)
    parser.add_argument("--check-only", action="store_true",
                        help="Install probes, report them and detach")
    args = parser.parse_args()
    if not 1 <= args.duration <= 3600:
        parser.error("Duration must be 1-3600 seconds")
    verify_binaries(args.infield_dir)
    if port_listening(10000, local_addresses()):
        raise SystemExit("Something listens on port 10000 (live adapter?); stop it first")

    import frida  # optional dependency, not needed by the host tests

    args.out.mkdir(parents=True, exist_ok=True)
    log = args.out / time.strftime("trace-%Y%m%d-%H%M%S.jsonl")
    device = frida.get_local_device()
    matches = [p for p in device.enumerate_processes() if p.name.lower() == "infield.exe"]
    if len(matches) != 1:
        raise SystemExit(f"Expected exactly one running InField.exe, found {len(matches)}")
    session = device.attach(matches[0].pid)
    state = {"ready": None, "detached": False}
    with log.open("w", encoding="utf-8") as stream:
        def on_message(message, data):
            if message.get("type") != "send":
                print("Agent error:", str(message.get("description", "unknown"))[:200], flush=True)
                return
            event = sanitise(message.get("payload"))
            if event is None:
                print("Dropped a message outside the trace format", flush=True)
                return
            if event.get("status") == "ready":
                state["ready"] = event
            stream.write(json.dumps(event) + "\n")
            stream.flush()
            print(describe(event), flush=True)

        session.on("detached", lambda *unused: state.update(detached=True))
        script = session.create_script(AGENT.read_text(encoding="utf-8"))
        script.on("message", on_message)
        script.load()
        try:
            script.exports_sync.install()
            time.sleep(0.5)
            ready = state["ready"]
            if ready is None or len(ready["installed"]) != ready["expected"]:
                raise SystemExit("Not all probes installed; nothing is concluded from this run")
            if not args.check_only:
                print(f"Tracing; log {log}. SIMULATOR USE ONLY. Ctrl+C to stop.", flush=True)
                expiry = time.monotonic() + args.duration
                while time.monotonic() < expiry and not state["detached"]:
                    time.sleep(0.5)
        except KeyboardInterrupt:
            pass
        finally:
            if not state["detached"]:
                session.detach()
    return 0


if __name__ == "__main__":
    sys.exit(main())
