"""Software-only InField request inspection. NEVER connects to an alarm.

All panel replies are fictional fixtures. This cannot establish hardware
compatibility, authentication, firmware inventory or upgrade support.
"""
import argparse
import contextlib
from pathlib import Path
import socket
import sys
import threading
import time
from unittest.mock import patch

import infield_identify_proxy as protocol

# Bounds for the held-session experiment: InField polls about four times a
# second and the adapter's 900 s session deadline still applies.
HELD_READ_LIMIT = 4000
HELD_MESSAGE_LIMIT = 4500
SIMULATED_WRITE_LIMIT = 64  # per connection
UNANSWERED_70_LIMIT = 8  # per connection
UNANSWERED_70_IDLE = 600  # seconds the simulator then waits for InField

# 0xA5 bootloader frames, read from InField's TBoot_2_02_000 code:
# A5, length (two bytes, low first), command, ..., checksum.
BOOT_COMMANDS = {0x30: "format", 0x36: "validate format", 0x40: "initialize",
                 0x11: "write block", 0x31: "write block",
                 0x32: "validate programming", 0x33: "exit programming"}
BOOT_LENGTHS = {0x30: 17, 0x36: 13, 0x40: 6, 0x32: 15, 0x33: 5}
SIMULATED_BLOCK_SIZE = 256  # GUESS; the format reply tells InField this size
SIMULATED_BLOCK_LIMIT = 20000  # per connection
SIMULATED_BOOT_LIMIT = 200  # other bootloader commands, per connection
BLOCK_LOG_INTERVAL = 200
# After the firmware parts InField repeats the start handshake and login on the
# same connection for the next part.
UPGRADE_SESSION_REPEATS = 4
UPGRADE_WRITE_LIMIT = 4000
# InField's TConnectionIP.DoInit can replace the rate index with this byte
# ("Set baud rate to 57600 (Do to patch value=1)") and wants it echoed.
PATCHED_57600_SELECTOR = 0x83


def packet(data):
    data = bytearray(data)
    if len(data) != 36:
        raise ValueError("Fixture must have 36 bytes before checksum")
    return bytes(data) + bytes([sum(data) % 256])


def write_fixture(request):
    """GUESSED acknowledgement for 0x60: header echoed, zero data, nothing stored."""
    response = bytearray(36)
    response[:4] = request[:4]
    return packet(response)


def boot_command(payload):
    """The command byte of a well-formed 0xA5 frame, otherwise None."""
    if (len(payload) < 5 or payload[0] != 0xa5
            or int.from_bytes(payload[1:3], "little") != len(payload)):
        return None
    command = payload[3]
    if command not in BOOT_COMMANDS:
        return None
    expected = BOOT_LENGTHS.get(command, SIMULATED_BLOCK_SIZE + 7)
    if len(payload) != expected:
        return None
    if command == 0x33:  # Fixed final byte in place of a checksum.
        return command if payload[4] == 0xdd else None
    return command if sum(payload[:-1]) % 256 == payload[-1] else None


def boot_fixture(request):
    """GUESSED answer to a bootloader command; only the fields InField reads.

    Initialize and exit are sent without expecting a panel reply: InField wants
    a single zero byte from the network module. Otherwise byte 4 is the status.
    """
    command = request[3]
    if command in (0x40, 0x33):
        return b"\x00"
    response = bytearray(18 if command == 0x30 else 6)
    response[:4] = bytes([0xa5, len(response), 0, command])
    if command == 0x30:
        response[6] = SIMULATED_BLOCK_SIZE // 16 - 1
        response[11] = 1  # erase wait in seconds
        response[12] = 1
        response[13] = request[15]  # InField compares this with the area type
    response[-1] = sum(response[:-1]) % 256
    return bytes(response)


def acknowledging_reader(read, session, answer_close=False, ack_boot=False):
    write_limit = UPGRADE_WRITE_LIMIT if ack_boot else SIMULATED_WRITE_LIMIT
    """Wrap the adapter's reader so the SIMULATOR answers 0x60 itself.

    Only after a block read on the same connection, which the adapter has by
    then accepted. A 0x70 following such a write is left unanswered with the
    connection kept open. Logs header fields only, never the data.
    """
    def reader(connection, key, **kwargs):
        while True:
            header, payload = read(connection, key, **kwargs)
            command = boot_command(payload) if ack_boot else None
            if (command is not None and header[3] in (3, 4) and header[5] == 0
                    and getattr(session, "writes", 0)):
                block = command in (0x11, 0x31)
                if block:
                    session.blocks += 1
                    index = int.from_bytes(payload[4:6], "little")
                    allowed = session.blocks <= SIMULATED_BLOCK_LIMIT
                    if allowed and (session.blocks <= 3 or session.blocks % BLOCK_LOG_INTERVAL == 0):
                        print(f"Simulated bootloader block number {session.blocks}: "
                              f"command=0x{command:02x} index={index}; data discarded unread",
                              flush=True)
                else:
                    session.boot += 1
                    allowed = session.boot <= SIMULATED_BOOT_LIMIT
                    if allowed:
                        extra = f"; byte4=0x{payload[4]:02x}" if command == 0x40 else ""
                        print(f"Simulated bootloader {BOOT_COMMANDS[command]}: "
                              f"command=0x{command:02x} length={len(payload)} "
                              f"kind={header[3]} blocks so far={session.blocks}{extra}; "
                              "guessed reply, nothing stored", flush=True)
                if not allowed:
                    return header, payload
                kwargs["idle"] = UNANSWERED_70_IDLE
                connection.sendall(protocol.encode(2, header[5], boot_fixture(payload), key,
                                                   encrypted=bool(header[4] & 1),
                                                   subcommand=header[6]))
                continue
            serial = ((header[3], header[5]) == (4, 0) and len(payload) == 37
                      and sum(payload[:-1]) % 256 == payload[-1])
            if serial and payload[0] == 0x50:
                session.after_read = True
            if (serial and payload[0] == 0x70 and getattr(session, "writes", 0)
                    and session.unanswered < UNANSWERED_70_LIMIT):
                session.unanswered += 1
                print(f"Simulated 0x70 number {session.unanswered}: header bytes 1..3="
                      f"{payload[1:4].hex()}; "
                      f"{'guessed reply sent' if answer_close else 'no reply'}, "
                      "connection kept open", flush=True)
                kwargs["idle"] = UNANSWERED_70_IDLE
                if answer_close:
                    connection.sendall(protocol.encode(2, header[5], close_fixture(), key,
                                                       encrypted=bool(header[4] & 1),
                                                       subcommand=header[6]))
                continue
            if not (serial and payload[0] == 0x60 and getattr(session, "after_read", False)
                    and session.writes < write_limit):
                return header, payload
            session.writes += 1
            print(f"Simulated 0x60 number {session.writes}: byte1=0x{payload[1]:02x} "
                  f"address field=0x{int.from_bytes(payload[2:4], 'big'):04x}; "
                  "guessed acknowledgement, nothing stored", flush=True)
            connection.sendall(protocol.encode(2, header[5], write_fixture(payload), key,
                                               encrypted=bool(header[4] & 1),
                                               subcommand=header[6]))
    return reader


def close_fixture():
    """GUESSED answer to 0x70. InField's code points to a 37-byte class-7 reply."""
    return packet(b"p" + bytes(35))


def with_boot_version(reply, version):
    """An identification reply reporting a bootloader version in bytes 18..20.

    Offset from PAI's InitiateCommunicationResponse. None leaves it zero.
    """
    if version is None:
        return reply
    response = bytearray(reply[:-1])
    response[18:21] = version_bytes(version)
    return packet(response)


class PrefixedOutput:
    """Mark every adapter log line as simulated, as soon as it is complete.

    Lines are assembled per thread; a numbered connection thread is named in
    the prefix so parallel sessions stay readable.
    """
    def __init__(self, stream):
        self.stream = stream
        self.local = threading.local()
        self.lock = threading.Lock()

    def write(self, text):
        *lines, self.local.partial = (getattr(self.local, "partial", "") + text).split("\n")
        name = threading.current_thread().name
        tag = f"[{name}] " if name.isdigit() else ""
        with self.lock:
            for line in lines:
                self.stream.write("SIMULATION: " + tag + line + "\n")
            self.stream.flush()
        return len(text)

    def flush(self):
        self.stream.flush()


def fixtures():
    identification = bytearray(36)
    identification[:12] = bytes([0x72, 0xff, 0, 0, 0, 0, 0xa5, 0x91, 1, 7, 1, 12])
    identification[28:36] = b"SIM ONLY"
    passport = bytearray(36)
    passport[4:8] = bytes([65, 7, 1, 12])
    passport[8:10] = b"\x11\x11"  # Fictional nonzero ID; avoids zero-code ambiguity.
    return packet(identification), packet(passport), packet(b"\x10" + bytes(35))


class SimulatedBaud:
    def __init__(self, allow_patched=False):
        self.selector = 0
        self.allowed = set(range(5)) | ({PATCHED_57600_SELECTOR} if allow_patched else set())

    def select(self, selector):
        if selector not in self.allowed:
            return False
        self.selector = selector  # Fictional transport; no management call.
        return True


def version_bytes(text):
    """"3.21.001" as the three version bytes of an identification reply."""
    parts = text.split(".")
    # InField shows the middle byte in hexadecimal digits and the others in
    # decimal: 3.21.001 is carried as 03 21 01.
    if (len(parts) != 3 or not all(p.isdigit() for p in parts) or len(parts[1]) > 2
            or int(parts[0]) > 255 or int(parts[2]) > 255):
        raise ValueError("Version must look like 3.21.001")
    return bytes([int(parts[0]), int(parts[1], 16), int(parts[2])])


def cpu_fixture(version="1.02.003"):
    """Second-processor identification; the default is deliberately fictional."""
    identification, _, _ = fixtures()
    response = bytearray(identification[:-1])
    response[9:12] = version_bytes(version)
    return packet(response)


def record_fixture(mode):
    """Synthetic control comparison, never a replay of private panel data."""
    if mode not in ("status0-empty", "status2-empty"):
        raise ValueError("Unknown synthetic record mode")
    response = bytearray(36)
    response[:10] = bytes.fromhex("c0002503000800000000")
    response[0] |= 2 if mode == "status2-empty" else 0
    return packet(response)


@contextlib.contextmanager
def backend(record_mode="blocked", explore_reads=False, ack_writes=False,
            answer_close=False, rf_version="1.02.003", boot_version=None, ack_boot=False):
    """Replace all panel I/O once; yield a function serving one connection.

    The fictional UART is shared, so parallel connections are possible, as
    InField opens a second one for an upgrade.
    """
    if record_mode not in ("blocked", "status0-empty", "status2-empty"):
        raise ValueError("Unknown simulation mode")
    identification, passport, login_reply = fixtures()
    cpu_reply = with_boot_version(cpu_fixture(rf_version), boot_version)
    identification = with_boot_version(identification, boot_version)
    session = threading.local()  # One connection per thread.
    baud = SimulatedBaud(allow_patched=ack_boot)
    strict_read = protocol.canonical_status_read
    def explored_read(payload, **kwargs):
        # Simulator exploration: any well-formed block read, so that InField's
        # later requests become visible. The live adapter keeps its allowlist.
        known = strict_read(payload, **kwargs)
        if known is None and len(payload) == 37 and payload[0] == 0x50                 and sum(payload[:-1]) % 256 == payload[-1]:
            return payload
        return known
    def identify_reply(host, port, query, **kwargs):
        # Reproduce the observed operational panel discovery path: successful
        # transport-rate selection is not proof that the panel answers there.
        # No real UART, management interface or network timeout is involved.
        if query not in (protocol.IDENTIFY, protocol.IDENTIFY_VARIANT_ONE):
            raise ValueError("Simulation rejected non-canonical identification")
        if baud.selector != 0:
            raise TimeoutError("Synthetic silence outside observed 9600 rate")
        return cpu_reply if query == protocol.IDENTIFY_VARIANT_ONE else identification
    def read_reply(host, port, query, **kwargs):
        if protocol.canonical_status_read(query, allow_inventory_zero=True) != query:
            raise ValueError("Simulation rejected non-read")
        if explore_reads and strict_read(query, allow_inventory_zero=True) != query:
            print(f"Explored read: address=0x{int.from_bytes(query[2:4], 'big'):04x}; "
                  "answered with fictional zeros", flush=True)
        response = bytearray(36)
        response[:4] = query[:4]
        return packet(response)  # Fictional zero-filled block, never real data.
    def record_reply(host, port, query, **kwargs):
        if protocol.canonical_record_upload(query) != query:
            raise ValueError("Simulation rejected non-canonical record query")
        return record_fixture(record_mode)
    def serve(connection, key, hold_after_record=False):
        session.after_read, session.writes, session.unanswered = False, 0, 0
        session.blocks, session.boot = 0, 0
        repeats = UPGRADE_SESSION_REPEATS if ack_boot else 1
        inventory = 8 if hold_after_record else 1
        protocol.handle(connection, key, "SIMULATION.invalid", 0, baud,
                        allow_start=True, login_budget=[repeats], canonical_login_mode=True,
                        status_reads=True, inventory_budget=[inventory * repeats],
                        record_budget=[repeats] if record_mode != "blocked" else None,
                        cpu_budget=[repeats], start_limit=repeats,
                        hold_after_record=hold_after_record,
                        read_limit=HELD_READ_LIMIT if hold_after_record else 32,
                        message_limit=HELD_MESSAGE_LIMIT if hold_after_record else 256)
    output = PrefixedOutput(sys.stdout)
    with contextlib.ExitStack() as stack:
        stack.enter_context(contextlib.redirect_stdout(output))
        stack.enter_context(patch.object(protocol, "panel_identification", side_effect=identify_reply))
        stack.enter_context(patch.object(protocol, "panel_start", return_value=passport))
        stack.enter_context(patch.object(protocol, "panel_login", return_value=login_reply))
        stack.enter_context(patch.object(protocol, "panel_status_read", side_effect=read_reply))
        stack.enter_context(patch.object(protocol, "panel_record_upload", side_effect=record_reply))
        # Defense against a forgotten live path: all backend connects fail.
        stack.enter_context(patch.object(socket, "create_connection",
                                         side_effect=RuntimeError("Simulation forbids backend connections")))
        if explore_reads:
            stack.enter_context(patch.object(protocol, "canonical_status_read",
                                             side_effect=explored_read))
        if ack_writes:
            stack.enter_context(patch.object(protocol, "read_message",
                                             side_effect=acknowledging_reader(protocol.read_message,
                                                                              session, answer_close,
                                                                              ack_boot)))
        yield serve


def run_session(connection, key, record_mode="blocked", hold_after_record=False):
    with backend(record_mode) as serve:
        serve(connection, key, hold_after_record)


def serve_client(serve, connection, key, hold_after_record):
    with connection:
        print("connection accepted " + time.strftime("%H:%M:%S"), flush=True)
        try:
            serve(connection, key, hold_after_record)
        except (OSError, EOFError, ValueError) as error:
            print(f"ended: {type(error).__name__}; no exception contents", flush=True)
        print("connection closed " + time.strftime("%H:%M:%S"), flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--key-file", type=Path, required=True)
    parser.add_argument("--bind", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=10003)
    parser.add_argument("--lifetime", type=int, default=600,
                        help="Listener window in seconds, bounded to 1-3600")
    parser.add_argument("--record-mode", choices=("blocked", "status0-empty", "status2-empty"),
                        default="blocked", help="Synthetic controls only; both have fictional zero data")
    parser.add_argument("--hold-after-record", action="store_true",
                        help="Keep the session open through F4/FF after the record reply")
    parser.add_argument("--explore-reads", action="store_true",
                        help="Answer any well-formed block read with fictional zeros and log its address")
    parser.add_argument("--ack-writes", action="store_true",
                        help="After a block read, answer 0x60 with a guessed reply (nothing stored) "
                             "and hold the connection open on a following 0x70")
    parser.add_argument("--answer-close", action="store_true",
                        help="With --ack-writes, answer the following 0x70 with a guessed reply")
    parser.add_argument("--ack-bootloader", action="store_true",
                        help="With --ack-writes, answer 0xA5 bootloader commands with guessed "
                             "replies; firmware data is discarded unread")
    parser.add_argument("--rf-version", default="1.02.003", type=str,
                        help="Version the simulated second processor reports")
    parser.add_argument("--boot-version",
                        help="Bootloader version both simulated identifications report")
    args = parser.parse_args()
    if args.answer_close and not args.ack_writes:
        parser.error("--answer-close needs --ack-writes")
    if args.ack_bootloader and not args.ack_writes:
        parser.error("--ack-bootloader needs --ack-writes")
    key = args.key_file.read_bytes().strip()
    if not 4 <= len(key) <= 32 or not 1 <= args.lifetime <= 3600:
        parser.error("Key length must be 4-32; lifetime 1-3600 seconds")
    expiry = time.monotonic() + args.lifetime
    print(f"SIMULATION ONLY listening on {args.bind}:{args.port}; no alarm backend; mode={args.record_mode}; hold_after_record={args.hold_after_record}", flush=True)
    with socket.socket() as server, backend(args.record_mode, args.explore_reads, args.ack_writes,
                                         args.answer_close, args.rf_version,
                                         args.boot_version, args.ack_bootloader) as serve:
        server.bind((args.bind, args.port))
        server.listen(4)
        server.settimeout(1)
        sessions = 0
        while time.monotonic() < expiry and sessions < 50:
            try:
                connection, peer = server.accept()
            except socket.timeout:
                continue
            if peer[0] not in ("127.0.0.1", args.bind) or threading.active_count() > 4:
                connection.close()
                continue
            sessions += 1
            threading.Thread(target=serve_client, name=str(sessions), daemon=True,
                             args=(serve, connection, key, args.hold_after_record)).start()


if __name__ == "__main__":
    main()
