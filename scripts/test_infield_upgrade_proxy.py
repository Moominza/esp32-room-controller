"""The upgrade adapter against the fake gateway and panel, over loopback only."""
import contextlib
import io
import socket
import tempfile
import threading
import unittest
from pathlib import Path

import gateway_loopback_test as loopback
import infield_fake_gateway as fake
import infield_identify_proxy as protocol
import infield_upgrade_proxy as upgrade

PASSWORD = b"demo"
GATEWAY_KEY = b"gate"
BLOCK = 256  # What the fake panel reports.


def boot(command, length, body=b""):
    frame = bytearray(length - 1)
    frame[:4] = bytes([0xa5, length & 0xff, length >> 8, command])
    frame[4:4 + len(body)] = body
    return bytes(frame) + bytes([sum(frame) % 256])


def block(index, fill=0x5a):
    return boot(0x11, BLOCK + 7, index.to_bytes(2, "little") + bytes([fill]) * BLOCK)


EXIT = bytes([0xa5, 5, 0, 0x33, 0xdd])
START = b"\x5f\x20" + bytes(31) + b"\x02\x00\x00\x81"
FLAG_BLOCK = upgrade.upgrade_frame(bytes([0x50, 0, 0x0e, 0x2a]), fake.FakePanel.FLAG_DATA)
WRITE = upgrade.upgrade_frame(bytes([0x60, 0, 0x0e, 0x2a]), bytes([1, 2, 3]) + FLAG_BLOCK[7:36])
STATUS_READ = upgrade.upgrade_frame(b"\x50\x00\x80\x00")


class Client:
    """Speaks to one adapter connection the way InField was seen to."""
    def __init__(self, test, number=1):
        self.test = test
        self.socket, server = socket.socketpair()
        self.worker = threading.Thread(target=self.run, args=(server, number), daemon=True)
        self.worker.start()
        self.key = PASSWORD
        _, reply = self.request(3, 0xf0, PASSWORD)
        self.key = reply[1:17]

    def run(self, server, number):
        with server:
            self.test.adapter.serve(server, number, PASSWORD)

    def send(self, kind, command, payload):
        self.socket.sendall(protocol.encode(kind, command, payload, self.key)
                            if len(payload) <= protocol.MAX_PAYLOAD else b"")

    def request(self, kind, command, payload, timeout=5):
        self.send(kind, command, payload)
        return protocol.read_message(self.socket, self.key, idle=timeout)

    def serial(self, frame):
        return self.request(4, 0, frame)[1]

    def unanswered(self, kind, command, payload):
        self.send(kind, command, payload)
        with self.test.assertRaises(TimeoutError):
            protocol.read_message(self.socket, self.key, idle=0.4)

    def refused(self, kind, command, payload):
        self.send(kind, command, payload)
        with self.test.assertRaises((EOFError, ConnectionError)):
            protocol.read_message(self.socket, self.key, idle=3)

    def speed(self, selector):
        self.test.assertEqual(self.request(3, 0xfa, bytes([selector]))[1], bytes([selector]))

    def login(self):
        self.test.assertEqual(self.serial(protocol.IDENTIFY)[0], 0x72)
        passport = self.serial(START)
        login = bytearray(passport)
        login[:4] = bytes(4)
        login[10:12] = b"\x12\x34"
        login[12], login[33] = 0x19, 2
        login[-1] = sum(login[:-1]) % 256
        self.test.assertEqual(self.serial(bytes(login))[0], 0x10)

    def enter(self):
        self.speed(0)
        self.login()
        self.test.assertEqual(self.serial(upgrade.FLAG_READ)[0] >> 4, 5)
        self.test.assertEqual(self.serial(WRITE)[0] >> 4, 6)
        self.test.assertEqual(self.serial(upgrade.CLOSE_FRAME)[0] >> 4, 7)

    def prepare_part(self):
        self.speed(0)
        self.test.assertEqual(len(self.serial(boot(0x30, 17, bytes(11) + b"\x01"))), 18)
        self.test.assertEqual(self.serial(boot(0x40, 6)), b"\x00")
        self.speed(0)
        self.test.assertEqual(self.serial(boot(0x36, 13))[4], 0)
        self.test.assertEqual(self.serial(boot(0x40, 6)), b"\x00")
        self.speed(0x83)

    def close(self):
        self.socket.close()
        self.worker.join(timeout=10)


class UpgradeAdapterTests(unittest.TestCase):
    def setUp(self):
        self.output = io.StringIO()
        redirect = contextlib.redirect_stdout(self.output)
        redirect.__enter__()
        self.addCleanup(redirect.__exit__, None, None, None)
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.key_file = Path(folder.name) / "gateway"
        self.key_file.write_bytes(GATEWAY_KEY)
        self.panel = fake.FakePanel()
        self.gateway = fake.FakeGateway(GATEWAY_KEY, self.panel)
        self.addCleanup(self.gateway.close)

    def build(self, **options):
        controller = protocol.GatewayBaud("127.0.0.1", self.key_file, self.gateway.admin_port)
        self.link = upgrade.GatewayLink("127.0.0.1", self.gateway.data_port, controller)
        self.addCleanup(self.link.close)
        self.adapter = upgrade.Adapter(self.link, **options)
        self.adapter.block_wait = 1.0  # Keep silent-panel tests short.

    def full(self, **options):
        self.build(allow_enter=True, allow_format=True, **options)

    def client(self, number=1):
        client = Client(self, number)
        self.addCleanup(client.close)
        return client

    def commands(self):
        return [boot if first == 0xa5 else first for first, boot, _ in self.panel.received]

    def test_two_parts_run_through_with_polling_kept_off_the_panel(self):
        self.full()
        monitor = self.client(1)
        monitor.speed(0)
        monitor.login()
        first = monitor.serial(STATUS_READ)
        worker = self.client(2)
        worker.enter()
        index = 0
        for part in range(2):
            worker.prepare_part()
            for index in range(3):
                seen = len(self.panel.received)
                self.assertEqual(monitor.serial(STATUS_READ), first)  # From the cache.
                self.assertEqual(len(self.panel.received), seen)
                self.assertEqual(worker.serial(block(index))[4], 0)
            self.assertEqual(worker.serial(boot(0x32, 15))[4], 0)
            self.assertEqual(worker.serial(EXIT), b"\x00")
        worker.speed(0)
        worker.login()
        self.assertEqual(worker.serial(upgrade.FLAG_READ)[0] >> 4, 5)
        self.assertEqual(worker.serial(upgrade.CLOSE_FRAME)[0] >> 4, 7)
        worker.request(3, 0xf4, b"")
        worker.refused(3, 0xff, bytes(16))
        worker.worker.join(timeout=10)
        self.assertEqual(self.panel.blocks, 6)
        self.assertEqual(self.adapter.blocks, 6)
        self.assertEqual(self.gateway.baud, 9600)
        self.assertEqual({rate for first_, boot_, rate in self.panel.received if boot_ == 0x11}, {57600})
        self.assertEqual(self.commands().count(0x60), 1)
        self.assertNotIn("5a5a", self.output.getvalue())
        self.assertNotIn("REFUSED", self.output.getvalue())

    def test_nothing_is_written_without_the_enter_option(self):
        self.build()
        worker = self.client()
        worker.speed(0)
        worker.login()
        worker.serial(upgrade.FLAG_READ)
        worker.refused(4, 0, WRITE)
        self.assertNotIn(0x60, self.commands())

    def test_format_needs_its_own_option(self):
        self.build(allow_enter=True)
        worker = self.client()
        worker.enter()
        worker.refused(4, 0, boot(0x30, 17))
        self.assertNotIn(0x30, self.commands())
        self.assertFalse(self.adapter.formatted)

    def test_unexpected_panel_version_blocks_writing(self):
        self.full(expect_app="7.15.002")
        worker = self.client()
        worker.speed(0)
        worker.login()
        worker.serial(upgrade.FLAG_READ)
        worker.refused(4, 0, WRITE)
        self.assertNotIn(0x60, self.commands())

    def test_writes_elsewhere_or_longer_are_refused(self):
        rest = FLAG_BLOCK[7:36]
        new = bytes([1, 2, 3])
        write = bytes([0x60, 0, 0x0e, 0x2a])
        longer = upgrade.upgrade_frame(write, new + bytes([4]) + rest[1:])
        for bad in (upgrade.upgrade_frame(bytes([0x60, 0, 0x0e, 0x2b]), new + rest), longer,
                    upgrade.upgrade_frame(write, new),  # Rest of the block zeroed.
                    upgrade.upgrade_frame(bytes([0x60, 1, 0x0e, 0x2a]), new + rest)):
            self.assertFalse(upgrade.flag_write_allowed(bad, FLAG_BLOCK))
        self.assertTrue(upgrade.flag_write_allowed(WRITE, FLAG_BLOCK))
        self.assertFalse(upgrade.flag_write_allowed(WRITE, b""))
        self.assertEqual(upgrade.flag_write_differences(longer, FLAG_BLOCK), [7, 36])
        self.assertEqual(upgrade.CLOSE_FRAME[-1], 0x75)  # InField's own constant.

    def test_bootloader_commands_need_entry_then_format(self):
        self.full()
        early = self.client(1)
        early.speed(0)
        early.login()
        early.refused(4, 0, boot(0x30, 17))
        worker = self.client(2)
        worker.enter()
        worker.refused(4, 0, boot(0x36, 13))
        self.assertNotIn(0xa5, [first for first, _, _ in self.panel.received])

    def test_after_format_bad_frames_are_withheld_without_ending_the_session(self):
        self.full()
        worker = self.client()
        worker.enter()
        worker.prepare_part()
        self.assertEqual(worker.serial(block(0))[4], 0)
        damaged = block(1)[:-1] + bytes([block(1)[-1] ^ 1])
        worker.unanswered(4, 0, damaged)
        worker.unanswered(4, 0, WRITE[:-1] + b"\x00")
        self.assertEqual(self.panel.blocks, 1)
        self.assertEqual(worker.serial(block(1))[4], 0)  # InField can carry on.
        self.assertEqual(worker.serial(block(1))[4], 0)  # And repeat a block.
        self.assertEqual((self.panel.blocks, self.adapter.blocks), (3, 2))

    def test_after_format_unforeseen_sizes_order_and_counts_are_carried(self):
        self.full()
        worker = self.client()
        worker.enter()
        worker.prepare_part()
        self.adapter.budgets.update(start=0)
        self.assertEqual(worker.serial(block(5))[4], 0)
        # A size the fake panel does not use is still a well-formed block.
        self.assertEqual(upgrade.boot_command(boot(0x11, 135, bytes(130))), 0x11)
        self.assertIn("carrying it", self.output.getvalue())
        worker.serial(EXIT)
        worker.speed(0)
        passport = worker.serial(START)
        login = bytearray(passport)
        login[:4] = bytes(4)
        login[12], login[33] = 0x19, 2
        login[-1] = sum(login[:-1]) % 256
        worker.serial(bytes(login))
        self.assertNotIn("REFUSED", self.output.getvalue())

    def test_resume_answers_login_here_and_forwards_only_firmware(self):
        self.build()
        self.gateway.baud = 57600
        self.adapter.resume(57600)
        self.panel.silent_application = True
        worker = self.client()
        worker.speed(3)
        self.assertEqual(worker.serial(block(0))[4], 0)  # Carrying on mid-part.
        self.assertEqual(worker.serial(EXIT), bytes(1))
        worker.speed(0)
        worker.serial(protocol.IDENTIFY)
        passport = worker.serial(START)
        login = bytearray(passport)
        login[:4] = bytes(4)
        login[-1] = sum(login[:-1]) % 256
        worker.serial(bytes(login))
        worker.serial(upgrade.FLAG_READ)
        worker.serial(WRITE)
        worker.serial(upgrade.CLOSE_FRAME)
        worker.prepare_part()
        self.assertEqual(worker.serial(block(0))[4], 0)
        self.assertEqual({first for first, _, _ in self.panel.received}, {0xa5})
        self.assertNotIn("REFUSED", self.output.getvalue())

    def test_recovery_accepts_format_without_the_entry_write(self):
        self.build()
        self.adapter.recover()
        worker = self.client()
        worker.speed(0)
        worker.serial(protocol.IDENTIFY)
        worker.prepare_part()
        self.assertEqual(worker.serial(block(0))[4], 0)
        self.assertNotIn(0x60, self.commands())
        self.assertNotIn("REFUSED", self.output.getvalue())

    def test_unanswered_blocks_walk_through_the_transfer_speeds(self):
        self.build()
        self.adapter.recover()
        self.adapter.transfer_rates = [9600, 57600]
        worker = self.client()
        worker.speed(0)
        worker.serial(protocol.IDENTIFY)
        worker.prepare_part()
        worker.send(4, 0, block(0))  # At 9600 the fake panel hears nothing.
        with self.assertRaises(TimeoutError):
            protocol.read_message(worker.socket, worker.key, idle=2)
        self.assertEqual(worker.serial(block(0))[4], 0)
        self.assertEqual(worker.serial(block(1))[4], 0)
        self.assertEqual(self.gateway.baud, 57600)
        self.assertIn("keeping that speed", self.output.getvalue())

    def test_logins_stay_limited_after_format(self):
        self.full()
        worker = self.client()
        worker.enter()
        worker.prepare_part()
        worker.serial(EXIT)
        worker.speed(0)
        passport = worker.serial(START)
        self.adapter.budgets.update(login=0)
        login = bytearray(passport)
        login[:4] = bytes(4)
        login[12], login[33] = 0x19, 2
        login[-1] = sum(login[:-1]) % 256
        worker.unanswered(4, 0, bytes(login))
        self.assertIn("login limit reached", self.output.getvalue())

    def test_a_silent_panel_gets_no_invented_reply_and_no_resend(self):
        self.full()
        worker = self.client()
        worker.enter()
        worker.prepare_part()
        self.panel.silent.add(0x11)
        worker.send(4, 0, block(0))
        with self.assertRaises(TimeoutError):
            protocol.read_message(worker.socket, worker.key, idle=2)
        self.assertEqual(self.panel.blocks, 1)
        self.panel.silent.clear()
        self.assertEqual(worker.serial(block(0))[4], 0)

    def test_a_late_block_reply_is_delivered_without_a_resend(self):
        self.full()
        self.adapter.block_wait = 4.0
        worker = self.client()
        worker.enter()
        worker.prepare_part()
        self.panel.stalls = {1: 2.5}  # Longer than the wait InField asks for.
        self.assertEqual(worker.serial(block(0))[4], 0)
        self.assertEqual((self.panel.blocks, self.adapter.blocks), (1, 1))

    def test_a_lost_upgrade_connection_is_reported_and_allows_a_retry(self):
        self.full()
        worker = self.client(1)
        worker.enter()
        worker.prepare_part()
        worker.serial(block(0))
        worker.close()
        self.assertIn("middle of a part", self.output.getvalue())
        self.assertEqual(self.gateway.baud, 9600)
        retry = self.client(2)
        retry.enter()
        retry.prepare_part()
        self.assertEqual(retry.serial(block(0))[4], 0)

    def test_a_failed_login_before_format_stops_the_adapter(self):
        self.full()
        self.panel.login = fake.simulation.packet(b"\x70" + bytes(35))
        worker = self.client()
        worker.speed(0)
        worker.serial(protocol.IDENTIFY)
        passport = worker.serial(START)
        login = bytearray(passport)
        login[:4] = bytes(4)
        login[12], login[33] = 0x19, 2
        login[-1] = sum(login[:-1]) % 256
        worker.refused(4, 0, bytes(login))
        self.assertTrue(self.adapter.stopped.is_set())

    def loop(self, panel, rounds=((263, 5), (519, 3))):
        self.gateway.panel = panel
        self.build()
        return loopback.run(self.link, rounds=rounds, timeout=0.5)

    def test_loopback_carry_test_passes_and_restores_the_speed(self):
        self.assertEqual(self.loop(fake.LoopbackPanel()), (8, 0))
        self.assertEqual(self.gateway.baud, 9600)

    def test_loopback_carry_test_counts_damaged_blocks(self):
        total, failed = self.loop(fake.LoopbackPanel(damage_every=4), rounds=((263, 8),))
        self.assertEqual(total, 8)
        self.assertGreater(failed, 0)
        self.assertEqual(self.gateway.baud, 9600)

    def test_loopback_carry_test_stops_after_the_probe_without_a_jumper(self):
        self.build()
        with self.assertRaises(SystemExit):
            loopback.run(self.link, timeout=0.5)
        self.assertEqual(self.gateway.uart_tx, len(loopback.PROBE))

    def test_preflight_refuses_a_held_or_wrong_speed_gateway(self):
        self.build()
        self.link.preflight()
        self.gateway.baud = 57600
        with self.assertRaises(OSError):
            self.link.preflight()
        self.gateway.baud = 9600
        with socket.create_connection(("127.0.0.1", self.gateway.data_port), timeout=3):
            for _ in range(100):
                if self.gateway.clients:
                    break
                threading.Event().wait(0.02)
            with self.assertRaises(OSError):
                self.link.preflight()


if __name__ == "__main__":
    unittest.main()
