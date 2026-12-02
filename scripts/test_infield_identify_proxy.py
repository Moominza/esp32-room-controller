"""Host-only tests: no network listener and no alarm hardware required."""
import socket
import threading
import unittest
from unittest.mock import Mock, patch

import infield_identify_proxy as proxy


class Fragments:
    def __init__(self, data):
        self.data = data

    def settimeout(self, _):
        pass

    def recv(self, size):
        count = min(size, 3)
        result, self.data = self.data[:count], self.data[count:]
        return result


class ProxyTests(unittest.TestCase):
    def test_fragmented_and_coalesced_encrypted_frames(self):
        key = b"example-test-key"
        wire = proxy.encode(3, 0xf5, proxy.IDENTIFY, key)
        stream = Fragments(wire + wire)
        for _ in range(2):
            header, payload = proxy.read_message(stream, key)
            self.assertEqual(header[5], 0xf5)
            self.assertEqual(payload, proxy.IDENTIFY)
        self.assertEqual(stream.data, b"")

    def test_reject_oversize_before_reading_body(self):
        header = bytearray(proxy.encode(3, 0xf5, b"", b"example"))
        header[1:3] = (513).to_bytes(2, "little")
        with self.assertRaises(ValueError):
            proxy.read_message(Fragments(bytes(header)), b"example")

    def test_allowlist_is_exact_not_opcode_only(self):
        self.assertTrue(proxy.identification_allowed(3, 0xf5, proxy.IDENTIFY))
        self.assertTrue(proxy.identification_allowed(4, 0, proxy.IDENTIFY))
        for kind, command in ((3, 0xf9), (3, 0xfa), (3, 0xfb), (3, 0xfe), (4, 0xf5)):
            self.assertFalse(proxy.identification_allowed(kind, command, proxy.IDENTIFY))
        for index in range(37):
            altered = bytearray(proxy.IDENTIFY)
            altered[index] ^= 1
            self.assertFalse(proxy.identification_allowed(3, 0xf5, bytes(altered)))
        self.assertFalse(proxy.identification_allowed(3, 0xf5, proxy.IDENTIFY * 2))

    def session(self, first, after=None, controller=None, allow_start=False):
        client, server = socket.socketpair()
        client.settimeout(2)
        errors = []
        def run():
            try:
                with server:
                    proxy.handle(server, b"demo", "unused.invalid", 10001, controller, allow_start)
            except Exception as error:
                errors.append(type(error).__name__)
        worker = threading.Thread(target=run)
        with patch.object(proxy, "panel_identification", return_value=b"test reply") as panel:
            worker.start()
            try:
                client.sendall(first)
                if after:
                    header, auth = proxy.read_message(client, b"demo")
                    self.assertEqual(header[5], 0xf0)
                    self.assertEqual(auth[0], 0)
                    self.assertEqual(len(auth), 25)
                    after(client, auth[1:17])
                else:
                    self.assertEqual(client.recv(1), b"")
            finally:
                client.close()
                worker.join(3)
            self.assertFalse(worker.is_alive())
            self.assertEqual(errors, [])
            for call in panel.call_args_list:
                self.assertEqual(call.args[2], proxy.IDENTIFY)
            return panel.call_count

    def test_wrong_password_never_opens_panel(self):
        self.assertEqual(self.session(proxy.encode(3, 0xf0, b"wrong", b"demo")), 0)

    def test_unauthenticated_identification_never_opens_panel(self):
        self.assertEqual(self.session(proxy.encode(3, 0xf5, proxy.IDENTIFY, b"demo")), 0)

    def test_authenticated_session_forwards_only_identification(self):
        def after(client, key):
            client.sendall(proxy.encode(3, 0xf5, proxy.IDENTIFY, key))
            header, reply = proxy.read_message(client, key)
            self.assertEqual((header[3], header[5], reply), (1, 0xf5, b"test reply"))
            # Bootloader command envelope with a destructive payload is blocked.
            client.sendall(proxy.encode(3, 0xf5, b"\x00" * 37, key))
            self.assertEqual(client.recv(1), b"")
        self.assertEqual(self.session(proxy.encode(3, 0xf0, b"demo", b"demo"), after), 1)

    def test_experimental_baud_requires_actual_verification(self):
        def after(client, key):
            client.sendall(proxy.encode(3, 0xfa, b"\x03", key))
            header, reply = proxy.read_message(client, key)
            self.assertEqual((header[5], reply), (0xfa, b"\x03"))
            client.sendall(proxy.encode(3, 0xfa, b"\x04", key))
            self.assertEqual(client.recv(1), b"")
        controller = Mock()
        controller.select.side_effect = lambda selector: selector == 3
        self.assertEqual(self.session(proxy.encode(3, 0xf0, b"demo", b"demo"), after,
                                      controller=controller), 0)

    def test_baud_not_acknowledged_when_setting_is_unverified(self):
        def after(client, key):
            client.sendall(proxy.encode(3, 0xfa, b"\x03", key))
            self.assertEqual(client.recv(1), b"")
        for controller in (None, Mock(select=Mock(return_value=False))):
            self.assertEqual(self.session(proxy.encode(3, 0xf0, b"demo", b"demo"), after,
                                          controller=controller), 0)

    def test_real_baud_change_and_restore_require_readback(self):
        controller = proxy.GatewayBaud("unused.invalid", None)
        state = {"rate": 9600, "busy": False}
        commands = []
        def management(command):
            commands.append(command)
            if command == "STATUS":
                return f'Firmware: 0.4.0\nMode: UART\nPAI connected: {int(state["busy"])}\nBaud: {state["rate"]}\n'
            state["rate"] = int(command.split()[1])
            return f'OK: Baud {state["rate"]}\n'
        with patch.object(controller, "command", side_effect=management):
            self.assertTrue(controller.select(3))
            self.assertEqual(state["rate"], 57600)
            self.assertTrue(controller.restoration_needed)
            controller.restore()
            self.assertEqual(state["rate"], 9600)
            self.assertFalse(controller.restoration_needed)
            before = len(commands)
            self.assertFalse(controller.select(255))
            self.assertEqual(len(commands), before)
            state["busy"] = True
            self.assertFalse(controller.select(3))
            self.assertEqual(state["rate"], 9600)

    def test_lost_ack_still_requires_restoration(self):
        controller = proxy.GatewayBaud("unused.invalid", None)
        with patch.object(controller, "status", return_value={"Firmware":"0.4.0", "Mode":"UART", "PAI connected":"0", "Baud":"9600"}):
            with patch.object(controller, "command", side_effect=TimeoutError):
                with self.assertRaises(TimeoutError):
                    controller.select(3)
        self.assertTrue(controller.restoration_needed)

    def test_unsupported_rate_reports_actual_supported_selector(self):
        controller = Mock()
        controller.select.side_effect = lambda selector: selector == 4
        def after(client, key):
            client.sendall(proxy.encode(3, 0xfa, b"\x07", key))
            header, reply = proxy.read_message(client, key)
            self.assertEqual((header[5], reply), (0xfa, b"\x04"))
            client.sendall(proxy.encode(3, 0xf9, b"", key))
            self.assertEqual(client.recv(1), b"")
        self.assertEqual(self.session(proxy.encode(3, 0xf0, b"demo", b"demo"), after,
                                      controller=controller), 0)
        controller.select.assert_called_once_with(4)

    def test_noncanonical_identification_never_forwards_reserved_bytes(self):
        self.assertEqual(proxy.canonical_identification(4, 0, proxy.IDENTIFY_VARIANT_ONE), proxy.IDENTIFY)
        candidate = bytearray(proxy.IDENTIFY)
        candidate[8:12] = b"test"
        candidate[35] = 1
        candidate[-1] = sum(candidate[:-1]) % 256
        self.assertIsNone(proxy.canonical_identification(4, 0, bytes(candidate)))
        for marker in (0xa0, 0xa1, 0xba):
            candidate[35] = marker
            candidate[-1] = sum(candidate[:-1]) % 256
            self.assertIsNone(proxy.canonical_identification(4, 0, bytes(candidate)))
        self.assertIsNone(proxy.canonical_identification(4, 0, bytes(37)))

    def test_variant_translation_sends_only_canonical_query_and_stops_repeat(self):
        def after(client, key):
            client.sendall(proxy.encode(4, 0, proxy.IDENTIFY_VARIANT_ONE, key))
            header, reply = proxy.read_message(client, key)
            self.assertEqual((header[3], header[5], reply), (2, 0, b"test reply"))
            client.sendall(proxy.encode(4, 0, proxy.IDENTIFY_VARIANT_ONE, key))
            self.assertEqual(client.recv(1), b"")
        self.assertEqual(self.session(proxy.encode(3, 0xf0, b"demo", b"demo"), after), 1)

    def test_start_query_requires_exact_structure_and_opt_in(self):
        start = b"\x5f\x20" + bytes(31) + b"\x02\x00\x00\x81"
        self.assertTrue(proxy.start_allowed(4, 0, start))
        for index in range(37):
            changed = bytearray(start)
            changed[index] ^= 0x80
            changed[-1] = sum(changed[:-1]) % 256
            if index != 36:
                self.assertFalse(proxy.start_allowed(4, 0, bytes(changed)))
        self.assertFalse(proxy.start_allowed(3, 0xf5, start))
        def after(client, key):
            client.sendall(proxy.encode(4, 0, proxy.IDENTIFY, key))
            proxy.read_message(client, key)
            client.sendall(proxy.encode(4, 0, start, key))
            self.assertEqual(client.recv(1), b"")
        with patch.object(proxy, "panel_start") as panel:
            self.session(proxy.encode(3, 0xf0, b"demo", b"demo"), after)
            panel.assert_not_called()
        def enabled(client, key):
            client.sendall(proxy.encode(4, 0, proxy.IDENTIFY, key))
            proxy.read_message(client, key)
            client.sendall(proxy.encode(4, 0, start, key))
            _, reply = proxy.read_message(client, key)
            self.assertEqual(reply, b"start reply")
            client.sendall(proxy.encode(4, 0, start, key))
            self.assertEqual(client.recv(1), b"")
        with patch.object(proxy, "panel_start", return_value=b"start reply") as panel:
            self.session(proxy.encode(3, 0xf0, b"demo", b"demo"), enabled, allow_start=True)
            panel.assert_called_once_with("unused.invalid", 10001, start)


if __name__ == "__main__":
    unittest.main()
