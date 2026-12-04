"""Check a Panel ID against the MG5050's own start reply, through the gateway.

Sends identification and the start handshake only: no login, no write. The ID
is typed hidden and neither it nor the panel's is ever shown or saved; the only
result is whether they match. Stop PAI and the InField adapter first.
"""
import argparse
import getpass
from pathlib import Path
import re

import infield_identify_proxy as protocol
import infield_upgrade_proxy as upgrade

START = upgrade.upgrade_frame(b"\x5f\x20", bytes(29) + b"\x01")  # Source ID 1 at byte 33.


def compare(panel, typed):
    """"exact", "zero-as-a" (equal only if 0 and A are alike) or None."""
    panel, typed = panel.upper(), typed.upper()
    if panel == typed:
        return "exact"
    return "zero-as-a" if panel.replace("A", "0") == typed.replace("A", "0") else None


RESULTS = {
    "exact": "MATCH: this is exactly what your panel reports.",
    "zero-as-a": "MATCH ONLY WITH 0 AND A SWAPPED: your panel writes one of them as the other.",
    None: "NO MATCH: this is not the Panel ID your panel reports.",
}


def check(link, typed):
    link.preflight()
    try:
        protocol.panel_identification(link.host, link.data_port, protocol.IDENTIFY, transport=link)
        reply = protocol.panel_start(link.host, link.data_port, START, transport=link)
    finally:
        link.close()
    return compare(reply[8:10].hex(), typed)


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--gateway-key-file", type=Path, required=True)
    parser.add_argument("--gateway", default="192.168.0.160")
    parser.add_argument("--gateway-port", type=int, default=10001)
    parser.add_argument("--gateway-admin-port", type=int, default=10002)
    args = parser.parse_args()
    typed = getpass.getpass("Panel ID (4 characters, hidden): ").strip()
    if not re.fullmatch(r"[0-9A-Fa-f]{4}", typed):
        raise SystemExit("A Panel ID is 4 characters, 0-9 or A-F. Nothing was sent.")
    controller = protocol.GatewayBaud(args.gateway, args.gateway_key_file, args.gateway_admin_port)
    link = upgrade.GatewayLink(args.gateway, args.gateway_port, controller, immediate_acks=True)
    print(RESULTS[check(link, typed)])


if __name__ == "__main__":
    main()
