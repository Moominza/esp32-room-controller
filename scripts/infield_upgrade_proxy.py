"""InField firmware upgrade adapter for one MG5050 behind the Leonardo gateway.

DANGER: with --allow-format this forwards the command that is expected to erase
the panel's firmware. Everything the panel might answer from that point on is
untested: all bootloader replies seen so far were guesses made by a simulator.

Without --allow-enter and --allow-format no write of any kind is forwarded.

Before the format command the adapter fails closed: anything unexpected ends the
session. After it, stopping would only guarantee a dead panel, so the adapter
stays up, forwards InField's own retries, and merely withholds frames that do
not fit the upgrade protocol. It never resends anything by itself and never logs
panel data, codes or firmware.

Frame shapes come from InField 5.6.75's own code and from runs against the
simulator; see docs/infield-record-analysis.md.
"""
from __future__ import annotations

import argparse
import hmac
import os
from pathlib import Path
import signal
import socket
import threading
import time

import infield_fake_gateway as stand_in
import infield_identify_proxy as protocol

FLAG_ADDRESS = 0x0e2a  # Block InField modifies to enter programming.
MAX_BLOCK_SIZE = 4096  # (255 + 1) * 16, the largest a format reply can name.
MAX_IP_PAYLOAD = MAX_BLOCK_SIZE + 7
PATCHED_57600_SELECTOR = 0x83
RATE_SELECTORS = {0: 9600, 1: 19200, 2: 38400, 3: 57600, 4: 115200,
                  PATCHED_57600_SELECTOR: 57600}
GATEWAY_FIRMWARE = "0.4.0"
NO_REPLY_COMMANDS = (0x40, 0x33)
BLOCK_COMMANDS = (0x11, 0x31)
BOOT_NAMES = {0x30: "format", 0x36: "validate format", 0x40: "initialize",
              0x11: "write block", 0x31: "write block",
              0x32: "validate programming", 0x33: "exit programming"}
FIXED_LENGTHS = {0x30: 17, 0x36: 13, 0x40: 6, 0x32: 15, 0x33: 5}
BUDGETS = {"start": 4, "login": 4, "cpu": 4, "record": 4}
IDENTIFICATION_LIMIT = 64
WRITE_LIMIT = 2  # Per upgrade attempt: entering, and possibly leaving.
SLOW_BLOCK_SECONDS = 0.8
# InField asks for 2 s per block but, in rehearsal, only resent about 30 s later.
# A late reply delivered is safer than a block the panel receives twice.
BLOCK_WAIT_SECONDS = 10.0
CONNECTION_LIMIT = 4
BLOCK_LOG_INTERVAL = 100
SETTLE_SECONDS = 0.05  # After the gateway reports the bytes as written.
FF_RELEASE = 3


def say(text):
    print(f"{time.strftime('%H:%M:%S')} {text}", flush=True)


class Refused(Exception):
    """A frame outside the allowed protocol; the message holds no data."""


class SessionEnd(Exception):
    """InField closed its session (FF)."""


class Fatal(Exception):
    """Stop the whole adapter. Only raised while no format has been forwarded."""


def checksum_ok(frame):
    return len(frame) > 1 and sum(frame[:-1]) % 256 == frame[-1]


def upgrade_frame(prefix, data=b""):
    """The 37-byte shape InField builds for its upgrade reads, write and close."""
    frame = bytearray(37)
    frame[:len(prefix)] = prefix
    frame[4:4 + len(data)] = data
    frame[36] = sum(frame[:36]) % 256
    return bytes(frame)


FLAG_READ = upgrade_frame(bytes([0x50, 0]) + FLAG_ADDRESS.to_bytes(2, "big"))
CLOSE_FRAME = upgrade_frame(b"\x70\x00\x05\x00")


def flag_write_differences(payload, block):
    """Offsets where a write departs from "the block just read, first three bytes new".

    InField reads the flag block, replaces bytes 4..6 and writes all of it back.
    """
    if len(payload) != 37 or len(block) != 37:
        return list(range(37))
    expected = upgrade_frame(bytes([0x60, 0]) + FLAG_ADDRESS.to_bytes(2, "big"),
                             payload[4:7] + block[7:36])
    return [offset for offset in range(37) if payload[offset] != expected[offset]]


def flag_write_allowed(payload, block):
    return not flag_write_differences(payload, block)


def boot_command(payload):
    """The command byte of a well-formed bootloader frame, otherwise None."""
    if (len(payload) < 5 or payload[0] != 0xa5
            or int.from_bytes(payload[1:3], "little") != len(payload)):
        return None
    command = payload[3]
    if command not in BOOT_NAMES:
        return None
    if command == 0x33:  # A fixed final byte in place of a checksum.
        return command if len(payload) == 5 and payload[4] == 0xdd else None
    if command in BLOCK_COMMANDS:
        # InField chooses the size; the panel's format reply is not interpreted.
        if not 1 <= len(payload) - 7 <= MAX_BLOCK_SIZE:
            return None
    elif len(payload) != FIXED_LENGTHS[command]:
        return None
    return command if checksum_ok(payload) else None


def version(data):
    """Three identification bytes as InField displays them."""
    return f"{data[0]}.{data[1]:02x}.{data[2]:03d}"


class GatewayLink:
    """The one raw panel stream and the gateway's speed, shared by connections.

    Callers serialize access. Doubles as the `transport` of the read-only
    adapter's panel functions.
    """
    def __init__(self, host, data_port, controller, immediate_acks=False):
        self.host, self.data_port, self.controller = host, data_port, controller
        self.immediate_acks = immediate_acks
        self.session = protocol.PanelSession(host, data_port)
        self.session.frame_classes = (0, 1, 5, 6, 7, 0xc, 0xe)
        self.sent = 0
        self.baseline = 0

    def checked_status(self):
        fields = self.controller.status()
        if fields.get("Firmware") != GATEWAY_FIRMWARE or fields.get("Mode") != "UART":
            raise OSError("Gateway is not the expected firmware in UART mode")
        if fields.get("USB trace enabled", "0") != "0":
            raise OSError("Gateway USB trace is enabled; it would dump panel data")
        return fields

    def preflight(self):
        fields = self.checked_status()
        if fields.get("PAI connected") != "0":
            raise OSError("Another client holds the gateway; stop PAI / Home Assistant first")
        if fields.get("Baud") != "9600":
            raise OSError("Gateway is not at 9600 baud")
        return fields

    def open(self):
        if self.session.connection is not None:
            return
        fields = self.checked_status()
        if fields.get("PAI connected") != "0":
            raise OSError("Another client holds the gateway")
        self.baseline, self.sent = int(fields["UART TX bytes"]), 0
        connection = socket.create_connection((self.host, self.data_port), timeout=3)
        if self.immediate_acks:
            protocol.configure_immediate_acks(connection)
        self.session.connection = connection

    def close(self):
        self.session.close()

    def exchange(self, payload, expected, timeout=3):
        self.open()
        self.sent += len(payload)
        try:
            return self.session.exchange(payload, expected, timeout)
        except (OSError, EOFError, ValueError) as error:
            if not isinstance(error, TimeoutError):
                self.close()
            raise

    def await_event_quiet(self):
        self.session.await_event_quiet()

    def discard_input(self):
        """Drop anything received before the next request, so it cannot answer it."""
        self.session.pending.clear()
        connection = self.session.connection
        connection.settimeout(0)
        try:
            for _ in range(64):
                if not connection.recv(256):
                    raise EOFError("Panel stream closed")
        except (BlockingIOError, socket.timeout):
            pass

    def send(self, payload):
        try:
            self.open()
            self.discard_input()
            self.session.connection.settimeout(3)
            self.session.connection.sendall(payload)  # Once; never resent here.
            self.sent += len(payload)
        except (OSError, EOFError):
            self.close()
            raise

    def boot_exchange(self, payload, timeout, quiet=0.25):
        """One bootloader request; the reply as it arrived, or None.

        The panel's reply format is unverified, so nothing is rewritten. A reply
        that starts A5 and names a plausible length ends there; anything else
        ends after a quiet gap.
        """
        self.send(payload)
        reply = bytearray()
        deadline = time.monotonic() + timeout
        try:
            while len(reply) < protocol.MAX_PAYLOAD:
                if len(reply) >= 2 and reply[0] == 0xa5 and 5 <= reply[1] <= 64 and len(reply) >= reply[1]:
                    return bytes(reply[:reply[1]])
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    break
                self.session.connection.settimeout(min(quiet, remaining) if reply else remaining)
                try:
                    chunk = self.session.connection.recv(protocol.MAX_PAYLOAD - len(reply))
                except socket.timeout:
                    break
                if not chunk:
                    raise EOFError("Panel stream closed")
                reply.extend(chunk)
        except (OSError, EOFError):
            self.close()
            raise
        return bytes(reply) or None

    def drain(self, timeout=3):
        """Wait until the gateway reports every byte sent as written to the UART."""
        deadline = time.monotonic() + timeout
        while True:
            written = int(self.checked_status()["UART TX bytes"]) - self.baseline
            if written >= self.sent:
                time.sleep(SETTLE_SECONDS)
                return
            if time.monotonic() >= deadline:
                raise OSError("Gateway did not write all bytes to the panel")
            time.sleep(0.02)

    def set_rate(self, rate):
        """Change the UART speed. The gateway only allows it without a data client."""
        if self.checked_status().get("Baud") == str(rate):
            return
        if self.session.connection is not None:
            self.drain()
            self.close()
        deadline = time.monotonic() + 3
        while self.checked_status().get("PAI connected") != "0":
            if time.monotonic() >= deadline:
                raise OSError("Gateway still reports a data client")
            time.sleep(0.05)
        self.controller.restoration_needed = True
        if not self.controller.command(f"BAUD {rate}").startswith(f"OK: Baud {rate}"):
            raise OSError("Gateway refused the speed change")
        if self.checked_status().get("Baud") != str(rate):
            raise OSError("Gateway speed did not read back")
        say(f"UART speed verified: {rate}")


class Connection:
    def __init__(self, number):
        self.number = number
        self.passport = None
        self.source = 2
        self.authenticated = False  # Panel login, not the IP password.
        self.flag_read = False
        self.flag_block = b""  # Kept in memory only, to check the write against.
        self.record_returned = False
        self.held = False
        self.release_at = None
        self.unsupported_rates = 0


class Adapter:
    """State shared by all InField connections. One lock covers all panel I/O."""
    def __init__(self, link, *, allow_enter=False, allow_format=False,
                 expect_app="7.01.012", expect_boot="2.06.002", recovery=False):
        self.link = link
        self.allow_enter, self.allow_format = allow_enter, allow_format
        self.expect_app, self.expect_boot = expect_app, expect_boot
        self.recovery = recovery
        self.block_wait = BLOCK_WAIT_SECONDS
        self.lock = threading.RLock()
        self.stopped = threading.Event()
        self.budgets = dict(BUDGETS)
        self.identifications = 0
        self.identity_ok = False
        self.controller = None  # The connection that last started a panel session.
        self.cache = {}  # address -> last genuine status reply
        self.formatted = False  # Sticky: the point of no return has been passed.
        self.upgrading = None  # Connection running an upgrade attempt.
        self.writes = 0
        self.part_formatted = False
        self.next_index = 0
        self.accepted_index = None
        self.blocks = 0
        self.local = None  # Stand-in for an erased panel's application; see resume().
        self.rate_now = 9600
        self.transfer_rates = []  # Gateway speeds to try for blocks; empty: InField's.
        self.transfer_try = 0
        self.transfer_locked = False

    def resume(self, current_rate):
        """Carry on after an erase that was interrupted.

        An erased panel cannot answer InField's login steps, so a stand-in
        answers every application frame here and none of them reaches the panel.
        Bootloader frames go to the real panel. InField must be given the
        made-up Panel ID 1020.
        """
        self.local = stand_in.FakePanel()
        self.local.set_panel_id("1A2A")
        self.allow_enter = self.allow_format = self.formatted = True
        self.rate_now = current_rate

    def recover(self):
        """The panel is already erased and InField talks to its bootloader.

        Nothing is left to protect by refusing: retry limits other than logins are
        lifted and a format may arrive without the entry write.
        """
        self.recovery = self.allow_enter = self.allow_format = self.formatted = True

    def local_answer(self, conn, payload):
        reply = self.local.answer(payload, self.rate_now)
        if payload[:1] not in (b"r", b"P"):
            say(f"Connection {conn.number}: 0x{payload[0]:02x} answered here; not sent to the panel")
        return reply

    # Panel application frames -------------------------------------------------

    def identify(self, conn, query):
        cpu = query == protocol.IDENTIFY_VARIANT_ONE
        if self.upgrading not in (None, conn):
            return None
        if cpu:
            self.spend("cpu")
        self.identifications += 1
        if self.identifications > IDENTIFICATION_LIMIT and not self.formatted:
            raise Refused("identification limit")
        try:
            reply = protocol.panel_identification(self.link.host, self.link.data_port, query,
                                                  transport=self.link)
        except (TimeoutError, EOFError):
            say("No identification reply at this speed; nothing substituted")
            return None
        if not cpu:
            app, boot = version(reply[9:12]), version(reply[18:21])
            self.identity_ok = (reply[6:8] == b"\xa5\x91" and app == self.expect_app
                                and boot == self.expect_boot)
            say(f"Panel identification: application {app}, bootloader {boot}, "
                f"expected={self.identity_ok}")
        return reply

    def spend(self, name):
        if self.budgets[name] <= 0:
            # Logins stay limited: repeated rejected codes may lock the panel.
            if name == "login" or not self.formatted:
                raise Refused(f"{name} limit reached")
            say(f"{name} limit passed; allowed because the panel has been formatted")
        self.budgets[name] -= 1  # Before I/O: a lost reply never adds an attempt.

    def start(self, conn, payload):
        if self.upgrading not in (None, conn):
            raise Refused("another connection is upgrading")
        self.spend("start")
        reply = protocol.panel_start(self.link.host, self.link.data_port, payload,
                                     transport=self.link)
        conn.passport, conn.source = reply, payload[33]
        conn.authenticated, conn.flag_read = False, False
        self.controller = conn
        say(f"Connection {conn.number} started a panel session; others now get cached reads")
        return reply

    def login(self, conn, payload):
        if self.controller is not conn or conn.passport is None:
            raise Refused("login without a panel start")
        # Keep InField's own source number when it is one PAI knows, as in the
        # live trial that logged in; otherwise PAI's usual one.
        query = (protocol.canonical_login(payload, conn.passport, preserve_source=True)
                 or protocol.canonical_login(payload, conn.passport))
        if query is None or not protocol.login_allowed(query, conn.passport, query[33]):
            raise Refused("login structure")
        self.spend("login")
        reply = protocol.panel_login(self.link.host, self.link.data_port, query, conn.passport,
                                     query[33], transport=self.link)
        if reply[0] != 0x10:
            if not self.formatted:
                raise Fatal("panel login failed; not retrying")
            say("Panel login failed after the upgrade started")
            return reply
        conn.authenticated, conn.source = True, query[33]
        say("Panel login accepted")
        return reply

    def read(self, conn, payload):
        if payload == FLAG_READ:
            if self.controller is not conn or not conn.authenticated:
                raise Refused("flag read without a login")
            reply = self.link.exchange(
                payload, lambda p: (p[0] >> 4 == 5 and p[2:4] == payload[2:4]) or p[0] >> 4 == 7, 3)
            conn.flag_read = reply[0] >> 4 == 5
            conn.flag_block = reply if conn.flag_read else b""
            say(f"Flag block read; reply class {reply[0] >> 4}")
            return reply
        query = protocol.canonical_status_read(payload, allow_inventory_zero=True,
                                               source_id=conn.source)
        if query is None:
            raise Refused("read outside the allowed blocks")
        address = int.from_bytes(query[2:4], "big")
        conn.release_at = None
        if self.controller is not conn:
            return self.cache.get(address)  # Never reaches the panel.
        if not conn.authenticated:
            raise Refused("read without a login")
        if address == 0 and self.link.session.connection is not None:
            self.link.await_event_quiet()
        reply = protocol.panel_status_read(self.link.host, self.link.data_port, query,
                                           allow_inventory_zero=True, source_id=conn.source,
                                           transport=self.link)
        self.cache[address] = reply
        return reply

    def record(self, conn, payload):
        query = protocol.canonical_record_upload(payload)
        if query is None or self.controller is not conn or not conn.authenticated:
            raise Refused("record query")
        self.spend("record")
        reply = protocol.panel_record_upload(self.link.host, self.link.data_port, query,
                                             transport=self.link)
        conn.record_returned = True
        return reply

    def flag_write(self, conn, payload):
        if not self.allow_enter:
            raise Refused("writing is not enabled (--allow-enter)")
        if not (self.identity_ok or self.formatted or self.recovery):
            raise Refused("panel identity does not match the expected versions")
        if self.controller is not conn or not conn.authenticated or not conn.flag_read:
            raise Refused("write without login and flag read")
        differences = flag_write_differences(payload, conn.flag_block)
        if differences:
            raise Refused(f"write changes more than the three flag bytes; offsets {differences}")
        if self.upgrading is not conn:
            if self.upgrading is not None:
                raise Refused("another connection is upgrading")
            self.upgrading, self.writes = conn, 0
        if self.writes >= WRITE_LIMIT and not self.formatted:
            raise Refused("write limit")
        self.writes += 1
        say(f"WRITING three bytes at 0x{FLAG_ADDRESS:04x} (write {self.writes})")
        reply = self.link.exchange(payload, lambda p: p[0] >> 4 in (6, 7), 3)
        say(f"Write reply class {reply[0] >> 4}")
        return reply

    def close_frame(self, conn, payload):
        if payload != CLOSE_FRAME:
            raise Refused("close frame shape")
        entered = self.upgrading is conn and self.writes
        if not (self.allow_enter and self.controller is conn and conn.authenticated
                and (entered or (self.formatted and conn.flag_read))):
            raise Refused("close outside an upgrade")
        say("Sending close (0x70)")
        try:
            reply = self.link.exchange(payload, lambda p: p[0] >> 4 == 7, 3)
        except TimeoutError:
            say("No reply to close")
            return None
        say("Close answered")
        return reply

    # Bootloader frames --------------------------------------------------------

    def bootloader(self, conn, payload, timeout_hint):
        command = boot_command(payload)
        if command is None:
            raise Refused("malformed bootloader frame")
        if (self.local is not None or (self.recovery and self.formatted)) and self.upgrading is None:
            self.upgrading, self.writes = conn, 1
            if command != 0x30:  # InField is continuing a part already erased.
                self.part_formatted = True
        if self.upgrading is not conn or not self.writes:
            raise Refused("bootloader command before entering programming")
        if command == 0x30:
            return self.format(conn, payload, timeout_hint)
        if not self.part_formatted:
            raise Refused("bootloader command before format")
        if command in NO_REPLY_COMMANDS:
            say(f"Bootloader {BOOT_NAMES[command]}")
            self.link.send(payload)
            if command == 0x33:
                say(f"Part finished after {self.blocks} blocks in total")
                self.part_formatted = False
            return b"\x00"  # The network module's own answer; the panel sends none.
        block = command in BLOCK_COMMANDS
        if block:
            index = int.from_bytes(payload[4:6], "little")
            # Carried regardless: which reply makes InField advance is not known
            # for a real panel, and InField is the one that knows the file.
            if index not in (self.next_index, self.next_index - 1):
                say(f"Block index {index} is not the expected {self.next_index}; carrying it")
            self.next_index = index + 1
        timeout = max(timeout_hint, self.block_wait) if block else max(timeout_hint, self.block_wait, 3)
        if block and self.blocks == 0:
            say(f"InField asks for a {timeout_hint:.1f} s wait on each block; waiting up to {timeout:.1f} s")
        probing = self.transfer_rates and self.rate_now == 57600 and command in (0x11, 0x31, 0x32)
        if probing:
            speed = self.transfer_rates[self.transfer_try % len(self.transfer_rates)]
            self.link.set_rate(speed)
            if not self.transfer_locked:
                say(f"Trying this block with the gateway at {speed}")
        started = time.monotonic()
        reply = self.link.boot_exchange(payload, timeout)
        if probing and block:
            if reply is not None and not self.transfer_locked:
                self.transfer_locked = True
                say(f"*** The panel answered a block with the gateway at {speed}; keeping that speed ***")
            elif reply is None and not self.transfer_locked:
                self.transfer_try += 1  # The next resend tries the next speed.
        elapsed = time.monotonic() - started
        if block and (reply is None or elapsed > SLOW_BLOCK_SECONDS):
            say(f"Block index {index}: {'no reply' if reply is None else 'slow reply'} after {elapsed:.1f} s")
        status = None if reply is None or len(reply) < 5 else reply[4]
        if block:
            if status == 0 and index != self.accepted_index:
                self.accepted_index = index
                self.blocks += 1
            if status != 0 or self.blocks <= 3 or self.blocks % BLOCK_LOG_INTERVAL == 0:
                say(f"Block index {index}: {describe(reply)}; accepted total {self.blocks}")
        else:
            say(f"Bootloader {BOOT_NAMES[command]}: {describe(reply)}")
        return reply

    def format(self, conn, payload, timeout_hint):
        if not self.allow_format:
            raise Refused("format is not enabled (--allow-format); nothing was erased")
        if not (self.identity_ok or self.formatted or self.recovery):
            raise Refused("panel identity does not match the expected versions")
        say("*** FORMAT: point of no return. Do not close InField, this window or the PC. ***")
        say(f"Format is for area type {payload[15]}")
        self.formatted = True  # Before I/O: a lost reply does not mean nothing happened.
        self.part_formatted, self.next_index, self.accepted_index = True, 0, None
        reply = self.link.boot_exchange(payload, max(timeout_hint, self.block_wait, 3))
        say(f"Bootloader format: {describe(reply)}")
        if reply is not None and len(reply) > 6 and reply[4] == 0:
            say(f"Format reply byte 6 suggests {(reply[6] + 1) * 16}-byte blocks (unverified)")
        return reply

    # IP module ------------------------------------------------------------

    def serial(self, conn, payload, timeout_hint):
        if self.local is not None and payload and payload[0] != 0xa5:
            return self.local_answer(conn, payload)
        if self.upgrading not in (None, conn):
            # Only cached status reads may be answered beside an upgrade.
            if payload[:1] == b"\x50" and payload != FLAG_READ:
                return self.read(conn, payload)
            return None
        if payload in (protocol.IDENTIFY, protocol.IDENTIFY_VARIANT_ONE):
            return self.identify(conn, payload)
        if payload[:1] == b"\xa5":
            return self.bootloader(conn, payload, timeout_hint)
        if len(payload) != 37 or not checksum_ok(payload):
            raise Refused("unknown serial frame")
        if protocol.start_allowed(4, 0, payload):
            return self.start(conn, payload)
        handlers = {0x00: self.login, 0x50: self.read, 0x60: self.flag_write,
                    0x70: self.close_frame, 0xc8: self.record}
        if payload[0] not in handlers:
            raise Refused(f"serial command 0x{payload[0]:02x}")
        return handlers[payload[0]](conn, payload)

    def rate(self, conn, selector):
        if self.upgrading not in (None, conn):
            return None
        if selector == 7:  # Initial scan only: report a supported rate instead.
            conn.unsupported_rates += 1
            if conn.unsupported_rates > 2:
                raise Refused("unsupported speed negotiation loop")
            selector = 4
        if selector not in RATE_SELECTORS or (selector == PATCHED_57600_SELECTOR
                                              and not (self.part_formatted or self.local
                                                       or (self.recovery and self.formatted))):
            raise Refused(f"speed selector 0x{selector:02x}")
        self.link.set_rate(RATE_SELECTORS[selector])
        self.rate_now = RATE_SELECTORS[selector]
        return bytes([selector])

    def message(self, conn, header, payload):
        """(reply type, reply payload) or None. Raises Refused to end the session."""
        kind, command = header[3], header[5]
        local = {0xf2: b"\x00", 0xf3: b"\x01" + bytes(16), 0xf4: b"\x01", 0xf8: b"\x01"}
        if kind == 3 and command in local:
            if command == 0xf4:
                if conn.record_returned and self.upgrading is not conn:
                    conn.held = True
                elif self.controller is conn:
                    conn.authenticated, conn.passport = False, None
            return 1, local[command]
        if kind == 3 and command == 0xff:
            if conn.held:
                conn.release_at = conn.release_at or time.monotonic() + FF_RELEASE
                return None
            if self.upgrading is conn and self.part_formatted:
                return None  # Never drop an upgrade in the middle of a part.
            raise SessionEnd
        if kind == 3 and command == 0xfa and len(payload) == 1:
            say(f"Connection {conn.number} speed selector 0x{payload[0]:02x}")
            reply = self.rate(conn, payload[0])
            return None if reply is None else (1, reply)
        if (kind, command) == (4, 0):
            hint = min(max(header[7] / 10, 1.0), 10.0)
            reply = self.serial(conn, payload, hint)
            return None if reply is None else (2, reply)
        if (kind, command) == (3, 0xf5) and payload == protocol.IDENTIFY:
            reply = self.serial(conn, payload, 1.0)
            return None if reply is None else (1, reply)
        raise Refused(f"IP request type={kind} command=0x{command:02x}")

    def finished(self, conn):
        with self.lock:
            if self.upgrading is conn:
                if self.part_formatted:
                    say("!!! The upgrading connection ended in the middle of a part. "
                        "The panel may be left without firmware. Keep this adapter running "
                        "and retry the upgrade in InField. !!!")
                else:
                    say("Upgrading connection ended")
                self.upgrading, self.part_formatted = None, False
                self.next_index, self.accepted_index = 0, None
                self.budgets = dict(BUDGETS)  # A retry is deliberate, by the owner.
                try:
                    if self.local is None:
                        self.link.set_rate(9600)
                except (OSError, EOFError, ValueError):
                    say("Could not restore the gateway to 9600")
            if self.controller is conn:
                self.controller = None

    def serve(self, connection, number, password):
        """One InField connection."""
        conn = Connection(number)
        key = password
        authenticated = False
        try:
            while not self.stopped.is_set():
                idle = 600 if self.upgrading is conn else 60
                if conn.release_at is not None:
                    idle = max(conn.release_at - time.monotonic(), 0.01)
                header, payload = protocol.read_message(connection, key, idle=idle,
                                                        max_payload=MAX_IP_PAYLOAD)
                encrypted = bool(header[4] & 1)
                if not authenticated:
                    if (header[3], header[5]) != (3, 0xf0) or not hmac.compare_digest(payload, password):
                        say(f"Connection {number}: IP password rejected")
                        return
                    next_key = os.urandom(8).hex().upper().encode("ascii")
                    auth = b"\x00" + next_key + b"\x00\x20\x01\x20\x71\x00\x00\x00"
                    connection.sendall(protocol.encode(1, 0xf0, auth, key, encrypted=encrypted,
                                                       flags=0x38))
                    key, authenticated = next_key, True
                    continue
                try:
                    with self.lock:
                        if self.stopped.is_set():
                            return
                        answer = self.message(conn, header, payload)
                except SessionEnd:
                    say(f"Connection {number} ended its session")
                    return
                except Refused as refusal:
                    say(f"Connection {number} REFUSED: {refusal}; length={len(payload)}")
                    if self.upgrading is conn and self.formatted:
                        continue  # Never drop an upgrade over one frame.
                    return
                except (OSError, EOFError, ValueError) as error:
                    say(f"Connection {number} panel I/O failed: {type(error).__name__}")
                    if self.upgrading is conn and self.formatted:
                        continue  # InField times out and retries by its own rules.
                    return
                if answer is None:
                    continue
                reply_kind, reply = answer
                flags = 0x38 if header[3] == 3 and header[5] in (0xf2, 0xf3, 0xf4, 0xf8) else 0
                connection.sendall(protocol.encode(
                    reply_kind, header[5], reply, key, encrypted=encrypted, flags=flags,
                    subcommand=0 if flags else header[6]))
        except Fatal as error:
            say(f"STOPPING: {error}")
            self.stopped.set()
        except (OSError, EOFError, ValueError) as error:
            # Exception text may embed packet or key material.
            say(f"Connection {number} ended: {type(error).__name__}")
        finally:
            self.finished(conn)


def describe(reply):
    """Control fields of a bootloader reply; never its data."""
    if reply is None:
        return "NO REPLY"
    status = "none" if len(reply) < 5 else f"0x{reply[4]:02x}"
    return f"reply {len(reply)} bytes, first byte 0x{reply[0]:02x}, status {status}"


def keep_awake():
    if os.name == "nt":
        import ctypes
        # ES_CONTINUOUS | ES_SYSTEM_REQUIRED, for the life of this thread.
        ctypes.windll.kernel32.SetThreadExecutionState(0x80000001)
        say("Windows sleep is suppressed while the adapter runs")


def run(adapter, server, password, lifetime, allowed_peers):
    workers = []
    expiry = time.monotonic() + lifetime
    number = 0
    server.settimeout(0.5)
    while not adapter.stopped.is_set():
        # An upgrade in progress outlives the listening window.
        if time.monotonic() >= expiry and adapter.upgrading is None:
            break
        try:
            connection, peer = server.accept()
        except socket.timeout:
            continue
        workers = [w for w in workers if w.is_alive()]
        if peer[0] not in allowed_peers or len(workers) >= CONNECTION_LIMIT or number >= 50:
            connection.close()
            continue
        number += 1
        say(f"Connection {number} accepted")

        def work(connection=connection, number=number):
            with connection:
                adapter.serve(connection, number, password)
            say(f"Connection {number} closed")
        workers.append(threading.Thread(target=work, daemon=True))
        workers[-1].start()
    adapter.stopped.set()
    for worker in workers:
        worker.join(timeout=2)


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--key-file", type=Path, required=True, help="InField IP password")
    parser.add_argument("--gateway-key-file", type=Path, required=True)
    parser.add_argument("--bind", default="127.0.0.1",
                        help="Local IPv4 address; only same-host clients are accepted")
    parser.add_argument("--port", type=int, default=10000)
    parser.add_argument("--gateway", default="192.168.0.160")
    parser.add_argument("--gateway-port", type=int, default=10001)
    parser.add_argument("--gateway-admin-port", type=int, default=10002)
    parser.add_argument("--lifetime", type=int, default=900)
    parser.add_argument("--immediate-acks", action="store_true")
    parser.add_argument("--expect-app", default="7.01.012")
    parser.add_argument("--expect-boot", default="2.06.002")
    parser.add_argument("--allow-enter", action="store_true",
                        help="Forward the three-byte write and close that enter programming")
    parser.add_argument("--allow-format", action="store_true",
                        help="Forward format and everything after it. ERASES THE PANEL")
    parser.add_argument("--recovery", action="store_true",
                        help="Retry on a panel that no longer identifies with the expected versions")
    parser.add_argument("--transfer-rates", default="",
                        help="Comma-separated gateway speeds to try in turn for unanswered blocks")
    parser.add_argument("--resume-erased", action="store_true",
                        help="Panel already erased: answer login steps here, forward only firmware commands")
    args = parser.parse_args()
    if args.resume_erased:
        args.allow_enter = args.allow_format = True
    if args.allow_format and not args.allow_enter:
        parser.error("--allow-format needs --allow-enter")
    if args.recovery and not args.allow_format:
        parser.error("--recovery needs --allow-format")
    password = args.key_file.read_bytes().strip()
    if not 4 <= len(password) <= 32 or not 1 <= args.lifetime <= 3600:
        parser.error("Key length must be 4-32; lifetime 1-3600 seconds")
    controller = protocol.GatewayBaud(args.gateway, args.gateway_key_file, args.gateway_admin_port)
    link = GatewayLink(args.gateway, args.gateway_port, controller, args.immediate_acks)
    if args.resume_erased:  # The gateway may still be at the transfer speed.
        status = link.checked_status()
        if status.get("PAI connected") != "0":
            raise OSError("Another client holds the gateway; stop PAI / Home Assistant first")
    else:
        status = link.preflight()
    adapter = Adapter(link, allow_enter=args.allow_enter, allow_format=args.allow_format,
                      expect_app=args.expect_app, expect_boot=args.expect_boot,
                      recovery=args.recovery)
    adapter.transfer_rates = [int(r) for r in args.transfer_rates.split(",") if r]
    allowed = (*protocol.GatewayBaud.RATES.values(), *protocol.GatewayBaud.TRIAL_RATES)
    if any(r not in allowed for r in adapter.transfer_rates):
        parser.error("Unsupported transfer rate")
    if args.resume_erased:
        link.set_rate(9600)  # As a fresh IP module connection would find it.
        adapter.resume(9600)
    elif args.recovery:
        adapter.recover()
    interrupts = []

    def interrupt(*_):
        if adapter.part_formatted and not interrupts:
            interrupts.append(True)
            say("Upgrade in progress: press Ctrl+C again only if you accept a dead panel")
            return
        adapter.stopped.set()
    signal.signal(signal.SIGINT, interrupt)
    keep_awake()
    mode = ("RESUME AFTER ERASE: only firmware commands reach the panel" if args.resume_erased else
            "RECOVERY of an erased panel: InField talks to the real bootloader" if args.recovery else
            "FULL UPGRADE: format will be forwarded" if args.allow_format else
            "enter programming only; format blocked" if args.allow_enter else
            "no writes")
    with socket.socket() as server:
        server.bind((args.bind, args.port))
        server.listen(CONNECTION_LIMIT)
        say(f"Upgrade adapter listening on {args.bind}:{args.port}; gateway {args.gateway}; {mode}")
        try:
            run(adapter, server, password, args.lifetime, ("127.0.0.1", args.bind))
        finally:
            link.close()
            if controller.restoration_needed:
                link.set_rate(9600)
            say(f"Adapter stopped; format forwarded={adapter.formatted}; blocks={adapter.blocks}")


if __name__ == "__main__":
    main()
