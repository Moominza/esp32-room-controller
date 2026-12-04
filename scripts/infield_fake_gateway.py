"""Stand-in for the Leonardo gateway AND the panel, to rehearse the upgrade adapter.

Software only; it never connects anywhere. Management and raw data behaviour
follow the owner's gateway 0.4.0 sketch. Every panel reply is a fiction taken
from the simulator: passing a rehearsal says nothing about a real panel.
Firmware blocks are counted and discarded.
"""
import argparse
import hmac
from pathlib import Path
import socket
import threading
import time

import infield_simulated_panel as simulation
import infield_identify_proxy as protocol

BOOT_VERSION = "2.06.002"


class FakePanel:
    # Made-up contents of the block at 0x0E2A. Not all zero: a real panel's is not,
    # and InField writes the whole block back.
    FLAG_DATA = bytes(range(0x61, 0x81))

    def __init__(self, block_rate=57600):
        identification, self.passport, self.login = simulation.fixtures()
        self.identification = simulation.with_boot_version(identification, BOOT_VERSION)
        self.cpu = simulation.with_boot_version(simulation.cpu_fixture("3.21.001"), BOOT_VERSION)
        self.block_rate = block_rate
        self.received = []  # (command byte, bootloader command or None, rate)
        self.blocks = 0
        self.silent = set()  # Bootloader commands to leave unanswered, for tests.
        self.stalls = {}  # Block number -> seconds to hold back its reply.

    def set_panel_id(self, text):
        panel_id = bytes.fromhex(text)
        if len(panel_id) != 2:
            raise ValueError("A Panel ID is 4 hexadecimal characters")
        passport = bytearray(self.passport[:36])
        passport[8:10] = panel_id
        self.passport = simulation.packet(passport)

    def frames(self, buffer):
        """Consume and return the complete frames in a bytearray."""
        while buffer:
            if buffer[0] == 0xa5:
                if len(buffer) < 3:
                    return
                size = int.from_bytes(buffer[1:3], "little")
                if not 5 <= size <= 4103:
                    del buffer[:1]
                    continue
            else:
                size = 37
            if len(buffer) < size:
                return
            frame = bytes(buffer[:size])
            del buffer[:size]
            yield frame

    def answer(self, frame, rate):
        boot = frame[3] if frame[0] == 0xa5 else None
        self.received.append((frame[0], boot, rate))
        if boot is not None:
            if simulation.boot_command(frame) is None:
                return None
            block = boot in (0x11, 0x31)
            # InField checks and leaves programming at the transfer speed.
            if rate != (self.block_rate if boot in (0x11, 0x31, 0x32, 0x33) else 9600):
                return None  # A panel hears nothing at the wrong speed.
            self.blocks += block
            if boot in (0x40, 0x33) or boot in self.silent:
                return None
            return simulation.boot_fixture(frame)
        if rate != 9600 or sum(frame[:-1]) % 256 != frame[-1]:
            return None
        if frame == protocol.IDENTIFY:
            return self.identification
        if frame == protocol.IDENTIFY_VARIANT_ONE:
            return self.cpu
        if frame[0] == 0x5f:
            return self.passport
        if frame[0] == 0x00:
            return self.login
        if frame[0] == 0x50:
            reply = bytearray(36)
            reply[:4] = frame[:4]
            if frame[2:4] == bytes([0x0e, 0x2a]):
                reply[4:36] = self.FLAG_DATA
            return simulation.packet(reply)
        if frame[0] == 0x60:
            return simulation.write_fixture(frame)
        if frame[0] == 0x70:
            return simulation.close_fixture()
        if frame[0] == 0xc8:
            return simulation.record_fixture("status2-empty")
        return None


class LoopbackPanel:
    """Pins 0 and 1 linked: everything sent comes straight back."""
    blocks = 0

    def __init__(self, damage_every=0):
        self.damage_every, self.chunks = damage_every, 0

    def frames(self, buffer):
        if buffer:
            data = bytes(buffer)
            buffer.clear()
            yield data

    def answer(self, data, rate):
        self.chunks += 1
        if self.damage_every and self.chunks % self.damage_every == 0:
            return data[:-1] + bytes([data[-1] ^ 1])
        return data


class FakeGateway:
    def __init__(self, key, panel, bind="127.0.0.1", data_port=0, admin_port=0, log=False):
        self.key, self.panel, self.log = key, panel, log
        self.baud, self.uart_tx, self.clients = 9600, 0, 0
        self.stopped = threading.Event()
        self.servers = []
        ports = []
        for port, handler in ((data_port, self.data), (admin_port, self.admin)):
            server = socket.socket()
            server.bind((bind, port))
            server.listen(4)
            server.settimeout(0.1)
            self.servers.append(server)
            ports.append(server.getsockname()[1])
            threading.Thread(target=self.accept, args=(server, handler), daemon=True).start()
        self.data_port, self.admin_port = ports

    def accept(self, server, handler):
        while not self.stopped.is_set():
            try:
                connection, _ = server.accept()
            except socket.timeout:
                continue
            except OSError:
                return
            threading.Thread(target=handler, args=(connection,), daemon=True).start()

    def data(self, connection):
        with connection:
            if self.clients:
                return  # One raw client, as the gateway does.
            self.clients = 1
            try:
                buffer = bytearray()
                connection.settimeout(0.1)
                while not self.stopped.is_set():
                    try:
                        chunk = connection.recv(512)
                    except socket.timeout:
                        continue
                    if not chunk:
                        return
                    self.uart_tx += len(chunk)
                    buffer.extend(chunk)
                    for frame in self.panel.frames(buffer):
                        reply = self.panel.answer(frame, self.baud)
                        block = frame[0] == 0xa5 and frame[3] in (0x11, 0x31)
                        delay = getattr(self.panel, "stalls", {}).get(self.panel.blocks) if block else None
                        if delay and reply:
                            if self.log:
                                print(f"FAKE panel: holding block reply {self.panel.blocks} for {delay} s",
                                      flush=True)
                            self.stopped.wait(delay)
                        if reply:
                            connection.sendall(reply)
                        if self.log and frame[0] == 0xa5 and frame[3] in (0x11, 0x31):
                            if self.panel.blocks % 100 == 0 and self.panel.blocks:
                                print(f"FAKE panel: {self.panel.blocks} blocks at {self.baud}", flush=True)
                        elif self.log and frame[0] != 0x50:
                            detail = f" command 0x{frame[3]:02x}" if frame[0] == 0xa5 else ""
                            print(f"FAKE panel: frame 0x{frame[0]:02x}{detail} at {self.baud}", flush=True)
            except OSError:
                return
            finally:
                self.clients = 0

    def status(self):
        return (f"Firmware: 0.4.0\nBoard: Leonardo ETH\nMode: UART\nBaud: {self.baud}\n"
                f"PAI connected: {self.clients}\nUART TX bytes: {self.uart_tx}\n"
                "USB trace enabled: 0\n")

    def admin(self, connection):
        with connection:
            try:
                connection.settimeout(3)
                line = bytearray()
                while not line.endswith(b"\n") and len(line) < 128:
                    chunk = connection.recv(128)
                    if not chunk:
                        return
                    line.extend(chunk)
                key, _, command = bytes(line).strip().partition(b" ")
                if not hmac.compare_digest(key, self.key):
                    reply = "ERROR: Access denied\n"
                elif command == b"STATUS":
                    reply = self.status()
                elif command.startswith(b"BAUD "):
                    if self.clients:
                        reply = "ERROR: Stop PAI first\n"
                    else:
                        self.baud = int(command[5:])
                        reply = f"OK: Baud {self.baud}\n"
                        if self.log:
                            print(f"FAKE gateway: speed {self.baud}", flush=True)
                else:
                    reply = "ERROR: Unknown command\n"
                connection.sendall(reply.encode("ascii"))
            except (OSError, ValueError):
                return

    def close(self):
        self.stopped.set()
        for server in self.servers:
            server.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--gateway-key-file", type=Path, required=True)
    parser.add_argument("--data-port", type=int, default=10001)
    parser.add_argument("--admin-port", type=int, default=10002)
    parser.add_argument("--lifetime", type=int, default=3600)
    parser.add_argument("--stall", action="append", default=[], metavar="BLOCK:SECONDS",
                        help="Hold back one block reply, as the real gateway path sometimes does")
    parser.add_argument("--panel-id", metavar="HEX",
                        help="Made-up Panel ID the fake panel reports, such as 1A2A. Never a real one")
    args = parser.parse_args()
    panel = FakePanel()
    if args.panel_id:
        panel.set_panel_id(args.panel_id)
    panel.stalls = {int(block): float(seconds) for block, seconds in
                    (item.split(":") for item in args.stall)}
    gateway = FakeGateway(args.gateway_key_file.read_bytes().strip(), panel,
                          data_port=args.data_port, admin_port=args.admin_port, log=True)
    print(f"FAKE gateway and panel on 127.0.0.1:{gateway.data_port}/{gateway.admin_port}; "
          "nothing real is connected", flush=True)
    try:
        time.sleep(min(max(args.lifetime, 1), 7200))
    except KeyboardInterrupt:
        pass
    finally:
        gateway.close()
        print(f"FAKE panel saw {gateway.panel.blocks} blocks", flush=True)


if __name__ == "__main__":
    main()
