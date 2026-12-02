"""Host-only tests: no network listener and no alarm hardware required."""
import socket
import threading
import unittest
from unittest.mock import patch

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

    def session(self, first, after=None):
        client, server = socket.socketpair()
        client.settimeout(2)
        errors = []
        def run():
            try:
                with server:
                    proxy.handle(server, b"demo", "unused.invalid", 10001)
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


if __name__ == "__main__":
    unittest.main()
