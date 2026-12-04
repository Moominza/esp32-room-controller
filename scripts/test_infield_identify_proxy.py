"""Host-only tests: no network listener and no alarm hardware required."""
import socket
import threading
import unittest
import contextlib
import io
from unittest.mock import Mock, patch

import infield_identify_proxy as proxy
import infield_simulated_panel as simulation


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
    def test_passive_quiet_gate_fragmented_events_without_transmit(self):
        body = bytes([0xe0]) + bytes(35)
        event = simulation.packet(body)
        transport = proxy.PanelSession("unused", 1)
        transport.connection = Mock()
        transport.connection.recv.side_effect = [event[:12], event[12:] + event, socket.timeout()]
        transport.await_event_quiet()
        self.assertEqual(transport.pending, b"")
        transport.connection.sendall.assert_not_called()

    def test_passive_quiet_gate_stops_unknown_partial_closed_and_capped(self):
        event = simulation.packet(bytes([0xe0]) + bytes(35))
        cases = [([proxy.IDENTIFY], ValueError),
                 ([event[:12], socket.timeout()], TimeoutError),
                 ([b""], EOFError),
                 ([event * 6 + event[:34]], TimeoutError),
                 ([bytes([0xe0]) + bytes(36)], ValueError)]
        for chunks, error in cases:
            transport = proxy.PanelSession("unused", 1)
            transport.connection = Mock()
            transport.connection.recv.side_effect = chunks
            with self.assertRaises(error):
                transport.await_event_quiet()
            transport.connection.sendall.assert_not_called()

    def test_source_preservation_changes_only_known_source_and_checksum(self):
        passport_body = bytearray(36)
        passport_body[4:10] = bytes([65, 7, 1, 12, 0x11, 0x11])
        passport = simulation.packet(passport_body)
        for source in (0, 1, 2, 3, 4, 5, 8, 255):
            body = bytearray(passport_body)
            body[10:12] = b"\xaa\xaa"
            body[13:33] = b"\xee" * 20
            body[33] = source
            incoming = simulation.packet(body)
            baseline = proxy.canonical_login(incoming, passport)
            preserved = proxy.canonical_login(incoming, passport, preserve_source=True)
            if source not in (1, 2, 3, 4):
                self.assertIsNone(preserved)
                continue
            self.assertEqual(preserved[:33], baseline[:33])
            self.assertEqual(preserved[34:36], baseline[34:36])
            self.assertEqual(preserved[33], source)
            self.assertEqual(preserved[10:12], incoming[10:12])
            self.assertTrue(proxy.login_allowed(preserved, passport, source))
            self.assertEqual(sum(preserved[:-1]) % 256, preserved[-1])

    def test_source_preservation_uses_authenticated_source_for_single_block_read(self):
        body = bytearray(36)
        body[4:10] = bytes([65, 7, 1, 12, 0x11, 0x11])
        passport = simulation.packet(body)
        body[10:12] = b"\xaa\xaa"
        body[33] = 4
        incoming = simulation.packet(body)
        start = simulation.packet(b"\x5f\x20" + bytes(34))
        block = simulation.packet(b"\x50" + bytes(35))
        login_budget, read_budget = [1], [1]
        def after(client, key):
            for item in (proxy.IDENTIFY, start, incoming, block):
                client.sendall(proxy.encode(4, 0, item, key))
                proxy.read_message(client, key)
            client.sendall(proxy.encode(4, 0, block, key))
            self.assertEqual(client.recv(1), b"")
        with patch.object(proxy, "panel_start", return_value=passport):
            with patch.object(proxy, "panel_login", return_value=b"\x10" + bytes(36)) as login:
                with patch.object(proxy, "panel_status_read", return_value=b"opaque fixture") as read:
                    self.session(proxy.encode(3, 0xf0, b"demo", b"demo"), after,
                                 allow_start=True, login_budget=login_budget,
                                 canonical_login_mode=True, inventory_budget=read_budget,
                                 preserve_client_source=True)
        self.assertEqual(login.call_args.args[2][33], 4)
        self.assertEqual(login.call_args.args[4], 4)
        self.assertEqual(read.call_args.args[2][33], 4)
        self.assertEqual(read.call_args.kwargs["source_id"], 4)
        login.assert_called_once()
        read.assert_called_once()
        self.assertEqual((login_budget, read_budget), ([0], [0]))

    def test_unverified_ip_disconnect_reply_remains_blocked(self):
        key = b"AB" * 8
        def header(command, encrypted=True):
            result = bytearray(16)
            result[3:6] = bytes([3, int(encrypted), command])
            return result
        for released, encrypted, payload, reacquired in (
                (True, True, key, False), (False, True, key, False),
                (True, False, key, False), (True, True, b"WRONG SESSION!!!", False),
                (True, True, key[:-1], False), (True, True, key, True)):
            connection, transport = Mock(), Mock()
            messages = [(header(0xf0), b"demo")]
            if released:
                messages.append((header(0xf4), b""))
            if reacquired:
                messages.append((header(0xf3), b""))
            messages.append((header(0xff, encrypted), payload))
            budgets = [0]
            output = io.StringIO()
            with contextlib.redirect_stdout(output):
                with patch.object(proxy.os, "urandom", return_value=b"\xab" * 8):
                    with patch.object(proxy, "read_message", side_effect=messages):
                        proxy._handle(connection, b"demo", "unused.invalid", 0,
                                      transport=transport, login_budget=budgets,
                                      inventory_budget=budgets, record_budget=budgets)
            expected_calls = 1 + int(released) + int(reacquired)
            self.assertEqual(connection.sendall.call_count, expected_calls)
            self.assertIn("BLOCKED type=3 command=0xff", output.getvalue())
            self.assertEqual(transport.close.call_count, int(released))
            transport.exchange.assert_not_called()
            self.assertEqual(budgets, [0])
            self.assertNotIn(key.decode(), output.getvalue())
            self.assertNotIn("WRONG SESSION", output.getvalue())

    def test_hold_experiment_applies_only_after_a_record_reply(self):
        # Without a returned record, F4 still releases and FF still closes.
        def header(command):
            result = bytearray(16)
            result[3:6] = bytes([3, 1, command])
            return result
        connection, transport = Mock(), Mock()
        messages = [(header(0xf0), b"demo"), (header(0xf4), b""), (header(0xff), bytes(16))]
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            with patch.object(proxy, "read_message", side_effect=messages):
                proxy._handle(connection, b"demo", "unused.invalid", 0,
                              transport=transport, hold_after_record=True)
        transport.close.assert_called_once_with()
        self.assertIn("BLOCKED type=3 command=0xff", output.getvalue())

    def test_hold_experiment_keeps_session_after_record(self):
        def header(kind, command):
            result = bytearray(16)
            result[3:6] = bytes([kind, 1, command])
            return result
        passport_body = bytearray(36)
        passport_body[4] = 65
        passport = simulation.packet(passport_body)
        query = bytearray(36)
        query[:10] = bytes.fromhex("c80025030008000000f8")
        record = simulation.packet(query)
        incoming = [(header(3, 0xf0), b"demo"),
                    (header(4, 0), proxy.IDENTIFY),
                    (header(4, 0), simulation.packet(b"_ " + bytes(34))),
                    (header(4, 0), passport),
                    (header(4, 0), record),
                    (header(3, 0xf4), b""), (header(3, 0xff), bytes(16)),
                    (header(3, 0xf2), b"")]
        connection = Mock()
        output = io.StringIO()
        with contextlib.ExitStack() as stack:
            stack.enter_context(contextlib.redirect_stdout(output))
            reader = stack.enter_context(patch.object(proxy, "read_message",
                                                     side_effect=incoming + [EOFError()]))
            stack.enter_context(patch.object(proxy, "panel_identification", return_value=proxy.IDENTIFY))
            stack.enter_context(patch.object(proxy, "panel_start", return_value=passport))
            stack.enter_context(patch.object(proxy, "panel_login", return_value=b"" + bytes(36)))
            stack.enter_context(patch.object(proxy, "panel_record_upload",
                                             return_value=simulation.record_fixture("status2-empty")))
            with self.assertRaises(EOFError):
                proxy._handle(connection, b"demo", "unused.invalid", 0, allow_start=True,
                              login_budget=[1], canonical_login_mode=True,
                              record_budget=[1], hold_after_record=True)
        self.assertEqual(reader.call_count, len(incoming) + 1)
        self.assertIn("FF left unanswered", output.getvalue())
        self.assertNotIn("BLOCKED", output.getvalue())

    def test_only_the_held_experiment_raises_simulated_session_limits(self):
        for hold, reads, messages in ((False, 32, 256),
                                      (True, simulation.HELD_READ_LIMIT,
                                       simulation.HELD_MESSAGE_LIMIT)):
            with patch.object(proxy, "handle") as handle:
                simulation.run_session(Mock(), b"demo", "status2-empty", hold)
            self.assertEqual(handle.call_args.kwargs["read_limit"], reads)
            self.assertEqual(handle.call_args.kwargs["message_limit"], messages)

    def test_repeated_start_is_allowed_only_for_the_simulated_upgrade(self):
        for ack_boot, repeats in ((False, 1), (True, simulation.UPGRADE_SESSION_REPEATS)):
            with patch.object(proxy, "handle") as handle:
                with simulation.backend("status2-empty", ack_writes=True,
                                        ack_boot=ack_boot) as serve:
                    serve(Mock(), b"demo", True)
            self.assertEqual(handle.call_args.kwargs["start_limit"], repeats)
            self.assertEqual(handle.call_args.kwargs["login_budget"], [repeats])
        start = b"\x5f\x20" + bytes(31) + b"\x02\x00\x00\x81"
        queries = [(3, 0xf0, b"demo"), (4, 0, proxy.IDENTIFY), (4, 0, start), (4, 0, start)]
        frames = [(proxy.encode(kind, command, payload, b"demo")[:16], payload)
                  for kind, command, payload in queries]
        for limits, calls in (({}, 1), ({"start_limit": 2}, 2)):
            output = io.StringIO()
            with contextlib.redirect_stdout(output):
                with patch.object(proxy, "read_message", side_effect=frames + [EOFError()]):
                    with patch.object(proxy, "panel_identification", return_value=b"ident"):
                        with patch.object(proxy, "panel_start", return_value=bytes(37)) as panel:
                            with contextlib.suppress(EOFError):
                                proxy._handle(Mock(), b"demo", "unused.invalid", 0,
                                              allow_start=True, **limits)
            self.assertEqual(panel.call_count, calls)

    def test_simulation_log_lines_are_prefixed_when_complete(self):
        stream = io.StringIO()
        output = simulation.PrefixedOutput(stream)
        output.write("one")
        self.assertEqual(stream.getvalue(), "")
        output.write(" line\ntwo\n")
        self.assertEqual(stream.getvalue(), "SIMULATION: one line\nSIMULATION: two\n")

    def test_simulator_answers_a_second_connection_while_one_is_open(self):
        first, first_server = socket.socketpair()
        second, second_server = socket.socketpair()
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            with simulation.backend("status2-empty") as serve:
                workers = [threading.Thread(target=simulation.serve_client,
                                            args=(serve, end, b"demo", True))
                           for end in (first_server, second_server)]
                for worker in workers:
                    worker.start()
                # The first stays idle; the second must still be authenticated.
                for client in (second, first):
                    client.settimeout(2)
                    client.sendall(proxy.encode(3, 0xf0, b"demo", b"demo"))
                    header, reply = proxy.read_message(client, b"demo")
                    self.assertEqual((header[3], header[5], reply[0]), (1, 0xf0, 0))
                first.close()
                second.close()
                for worker in workers:
                    worker.join(3)
                    self.assertFalse(worker.is_alive())

    def test_only_the_simulator_exploration_accepts_other_read_addresses(self):
        body = bytearray(36)
        body[:4] = bytes.fromhex("50000e2a")
        query = simulation.packet(body)
        strict = proxy.canonical_status_read
        with contextlib.redirect_stdout(io.StringIO()):
            for explore in (False, True):
                with simulation.backend("status2-empty", explore):
                    accepted = proxy.canonical_status_read(query, source_id=2)
                    self.assertEqual(accepted, query if explore else None)
                    self.assertIsNone(proxy.canonical_status_read(bytes(37), source_id=2))
        self.assertIs(proxy.canonical_status_read, strict)

    def test_only_the_simulator_acknowledges_0x60_after_a_block_read(self):
        def header(kind, command):
            result = bytearray(16)
            result[3:6] = bytes([kind, 1, command])
            return result
        passport_body = bytearray(36)
        passport_body[4] = 65
        passport = simulation.packet(passport_body)
        read = bytearray(36)
        read[:4] = bytes.fromhex("50000e2a")
        write = bytearray(36)
        write[:4] = bytes.fromhex("60000123")
        write[4:8] = bytes.fromhex("deadbeef")
        signed_in = [(header(3, 0xf0), b"demo"), (header(4, 0), proxy.IDENTIFY),
                     (header(4, 0), simulation.packet(b"_ " + bytes(34))),
                     (header(4, 0), passport)]
        read = (header(4, 0), simulation.packet(read))
        write = (header(4, 0), simulation.packet(write))
        end = (header(4, 0), simulation.packet(b"a" + bytes(35)))
        for ack, messages, acknowledged in ((True, [read, write, write, end], 2),
                                            (False, [read, write], 0),
                                            (True, [write], 0)):
            output, client = io.StringIO(), Mock()
            with contextlib.redirect_stdout(output):
                with patch.object(proxy, "read_message", side_effect=signed_in + messages):
                    with simulation.backend("blocked", True, ack) as serve:
                        with patch.object(proxy, "panel_start", return_value=passport):
                            serve(client, b"demo")
            log = output.getvalue()
            self.assertEqual(log.count("address field=0x0123"), acknowledged)
            self.assertNotIn("dead", log.lower())
            blocked = "0x61" if acknowledged else "0x60"
            self.assertIn("Blocked serial command byte: " + blocked, log)

    def test_simulator_leaves_0x70_after_a_write_unanswered_and_waits(self):
        def header(kind, command):
            result = bytearray(16)
            result[3:6] = bytes([kind, 1, command])
            return result
        def serial(start):
            body = bytearray(36)
            body[:len(start)] = start
            return header(4, 0), simulation.packet(body)
        read, write = serial(bytes.fromhex("50000e2a")), serial(b"`")
        close = serial(bytes.fromhex("70000500deadbeef"))
        end = (header(3, 0xf9), b"")
        for messages, held in (([read, write, close, end], True), ([read, close], False)):
            passport_body = bytearray(36)
            passport_body[4] = 65
            passport = simulation.packet(passport_body)
            incoming = [(header(3, 0xf0), b"demo"), (header(4, 0), proxy.IDENTIFY),
                        serial(b"_ "), (header(4, 0), passport)] + messages
            output, client = io.StringIO(), Mock()
            with contextlib.redirect_stdout(output):
                with patch.object(proxy, "read_message", side_effect=incoming) as reader:
                    with simulation.backend("blocked", True, True) as serve:
                        with patch.object(proxy, "panel_start", return_value=passport):
                            serve(client, b"demo")
            log = output.getvalue()
            self.assertEqual("header bytes 1..3=000500" in log, held)
            self.assertNotIn("dead", log.lower())
            # sign-in, identification, start, login, read, and the write if any
            self.assertEqual(client.sendall.call_count, 6 if held else 5)
            if held:
                self.assertEqual(reader.call_args.kwargs["idle"],
                                 simulation.UNANSWERED_70_IDLE)
                self.assertIn("BLOCKED type=3 command=0xf9", log)
            else:
                self.assertIn("Blocked serial command byte: 0x70", log)

    def test_simulator_can_answer_0x70_with_a_class_seven_frame(self):
        header = bytearray(16)
        header[3:6] = bytes([4, 1, 0])
        close = simulation.packet(bytes.fromhex("70000500") + bytes(32))
        end = (bytes(16), b"")
        for answer, sent in ((False, 0), (True, 1)):
            session = threading.local()
            session.writes, session.unanswered = 1, 0
            client = Mock()
            reader = simulation.acknowledging_reader(
                Mock(side_effect=[(header, close), end]), session, answer)
            with contextlib.redirect_stdout(io.StringIO()):
                with patch.object(proxy, "encode", return_value=b"wire") as encode:
                    self.assertEqual(reader(client, b"demo"), end)
            self.assertEqual(client.sendall.call_count, sent)
            if answer:
                reply = encode.call_args.args[2]
                self.assertEqual((len(reply), reply[0]), (37, 0x70))
                self.assertEqual(sum(reply[:-1]) % 256, reply[-1])

    def test_simulated_second_processor_version_can_be_chosen(self):
        self.assertEqual(simulation.cpu_fixture()[9:12], bytes([1, 2, 3]))
        reply = simulation.cpu_fixture("3.21.001")
        self.assertEqual(reply[9:12], bytes([3, 0x21, 1]))
        self.assertEqual(sum(reply[:-1]) % 256, reply[-1])
        for bad in ("3.21", "3.21.x", "3.21.999", "3.121.001"):
            with self.assertRaises(ValueError):
                simulation.version_bytes(bad)

    def test_simulated_bootloader_commands_are_opt_in_and_bounded_to_known_frames(self):
        def frame(command, length, fill=0):
            body = bytearray([0xa5]) + length.to_bytes(2, "little") + bytes([command])
            body += bytes([fill]) * (length - 5)
            return bytes(body) + bytes([sum(body) % 256])
        request = frame(0x30, 17, fill=7)
        self.assertEqual(simulation.boot_command(request), 0x30)
        reply = simulation.boot_fixture(request)
        self.assertEqual((len(reply), reply[4], (reply[6] + 1) * 16, reply[13]),
                         (18, 0, simulation.SIMULATED_BLOCK_SIZE, request[15]))
        self.assertEqual(reply[-1], sum(reply[:-1]) % 256)
        self.assertEqual(len(simulation.boot_fixture(frame(0x36, 13))), 6)
        self.assertEqual(simulation.boot_fixture(frame(0x40, 6)), b"\x00")
        leave = bytes([0xa5, 5, 0, 0x33, 0xdd])
        self.assertEqual(simulation.boot_command(leave), 0x33)
        block = frame(0x11, simulation.SIMULATED_BLOCK_SIZE + 7, fill=0x5a)
        self.assertEqual(simulation.boot_command(block), 0x11)
        for bad in (request[:-1] + bytes([request[-1] ^ 1]), frame(0x30, 18), frame(0x99, 17),
                    frame(0x11, 135), bytes([0xa5, 5, 0, 0x33, 0]), request[:4]):
            self.assertIsNone(simulation.boot_command(bad))

        header = bytearray(16)
        header[3:6] = bytes([4, 1, 0])
        header = bytes(header)
        end = (header, b"x")
        for writes, enabled, answered in ((1, True, True), (0, True, False), (1, False, False)):
            session = Mock(after_read=True, writes=writes, unanswered=0, blocks=0, boot=0)
            reader = simulation.acknowledging_reader(
                Mock(side_effect=[(header, block), end]), session, ack_boot=enabled)
            output = io.StringIO()
            with contextlib.redirect_stdout(output):
                with patch.object(proxy, "encode", return_value=b"wire") as encode:
                    result = reader(Mock(), b"key1")
            self.assertEqual(result, end if answered else (header, block))
            self.assertEqual(encode.call_count, int(answered))
            self.assertNotIn("5a5a", output.getvalue())

    def test_simulated_patched_rate_is_accepted_only_with_bootloader_replies(self):
        self.assertFalse(simulation.SimulatedBaud().select(0x83))
        patched = simulation.SimulatedBaud(allow_patched=True)
        self.assertTrue(patched.select(0x83))
        self.assertFalse(patched.select(0x84))

    def test_simulated_bootloader_version_is_opt_in(self):
        plain = simulation.fixtures()[0]
        self.assertEqual(plain[18:21], bytes(3))
        self.assertEqual(simulation.with_boot_version(plain, None), plain)
        reply = simulation.with_boot_version(plain, "2.06.002")
        self.assertEqual(reply[18:21], bytes([2, 6, 2]))
        self.assertEqual(reply[:18], plain[:18])
        self.assertEqual(sum(reply[:-1]) % 256, reply[-1])

    def test_session_note_reports_timing_only(self):
        with patch.object(proxy.time, "monotonic", return_value=12.5):
            note = proxy.session_note(2, "closed", 10.0)
        self.assertRegex(note, r"^\d\d:\d\d:\d\d connection 2 closed after 2500 ms$")
        self.assertRegex(proxy.session_note(1, "accepted"),
                         r"^\d\d:\d\d:\d\d connection 1 accepted$")

    def held_session(self, after, **limits):
        """Run a mocked session up to the record reply, then the given messages."""
        def header(kind, command):
            result = bytearray(16)
            result[3:6] = bytes([kind, 1, command])
            return result
        passport_body = bytearray(36)
        passport_body[4] = 65
        passport = simulation.packet(passport_body)
        query = bytearray(36)
        query[:10] = bytes.fromhex("c80025030008000000f8")
        status = bytearray(36)
        status[:4] = bytes.fromhex("50008000")
        status[33] = 2
        incoming = [(header(3, 0xf0), b"demo"), (header(4, 0), proxy.IDENTIFY),
                    (header(4, 0), simulation.packet(b"\x5f\x20" + bytes(34))),
                    (header(4, 0), passport),
                    (header(4, 0), simulation.packet(query))]
        messages = {"f4": (header(3, 0xf4), b""), "ff": (header(3, 0xff), bytes(16)),
                    "read": (header(4, 0), simulation.packet(status))}
        incoming += [messages.get(item, item) for item in after]
        output, transport = io.StringIO(), Mock()
        with contextlib.ExitStack() as stack:
            stack.enter_context(contextlib.redirect_stdout(output))
            reader = stack.enter_context(patch.object(proxy, "read_message", side_effect=incoming))
            stack.enter_context(patch.object(proxy, "panel_identification", return_value=proxy.IDENTIFY))
            stack.enter_context(patch.object(proxy, "panel_start", return_value=passport))
            stack.enter_context(patch.object(proxy, "panel_login", return_value=b"\x10" + bytes(36)))
            stack.enter_context(patch.object(proxy, "panel_record_upload",
                                             return_value=simulation.record_fixture("status2-empty")))
            panel_read = stack.enter_context(patch.object(proxy, "panel_status_read",
                                                          return_value=b"opaque fixture"))
            proxy._handle(Mock(), b"demo", "unused.invalid", 0, allow_start=True,
                          login_budget=[1], canonical_login_mode=True, status_reads=True,
                          record_budget=[1], transport=transport, hold_after_record=True,
                          **limits)
        return output.getvalue(), panel_read, reader

    def test_held_session_releases_when_nothing_follows_ff(self):
        output, panel_read, reader = self.held_session(
            ["f4", "ff", "read", "ff", TimeoutError()], ff_release=3)
        self.assertEqual(panel_read.call_count, 1)
        self.assertIn("released: no read after FF; held reads=1", output)
        # The read cancels the first FF's countdown; the second one is bounded.
        self.assertNotIn("idle", reader.call_args_list[-2].kwargs)
        self.assertLessEqual(reader.call_args_list[-1].kwargs["idle"], 3)

    def test_held_session_stops_at_read_limit_before_panel_io(self):
        output, panel_read, _ = self.held_session(
            ["f4", "ff", "read", "read", "read"], hold_reads=2, ff_release=3)
        self.assertEqual(panel_read.call_count, 2)
        self.assertIn("released: read limit; held reads=2", output)

    def test_held_session_stops_at_time_limit(self):
        output, panel_read, _ = self.held_session(["f4"], hold_seconds=0)
        panel_read.assert_not_called()
        self.assertIn("released: held time limit", output)

    def test_record_transport_summary_counts_existing_buffer_without_io(self):
        transport = proxy.PanelSession("unused.invalid", 0)
        private = b"PRIVATE BUFFER CONTENT"
        transport.pending.extend(private)
        transport.observation = {"received_bytes": 37 + len(private)}
        transport.connection = Mock()
        summary = proxy.record_transport_metadata(transport, 12)
        self.assertEqual(summary, {"exchange_ms": 12,
                                  "received_bytes": 37 + len(private),
                                  "buffered_bytes": len(private)})
        transport.connection.assert_not_called()
        self.assertEqual(transport.connection.mock_calls, [])
        self.assertEqual(transport.pending, private)
        self.assertNotIn("PRIVATE", repr(summary))
        self.assertEqual(proxy.record_transport_metadata(None, 0),
                         {"exchange_ms": 0, "received_bytes": None,
                          "buffered_bytes": None})

    def test_record_metadata_excludes_opaque_contents_and_checks_integrity(self):
        body = bytearray(36)
        body[:10] = bytes.fromhex("c200250300080001001a")
        body[10:26] = b"PRIVATE CONTENT!"
        reply = simulation.packet(body)
        metadata = proxy.record_reply_metadata(reply)
        self.assertEqual(metadata, {"status_nibble": 2, "record_type": 8,
                                    "record_number": 1, "count_field": 26})
        self.assertNotIn("PRIVATE", repr(metadata))
        damaged = bytearray(reply)
        damaged[-1] ^= 1
        with self.assertRaises(ValueError):
            proxy.record_reply_metadata(bytes(damaged))
        with self.assertRaises(ValueError):
            proxy.record_reply_metadata(bytes(37))

    def test_local_disconnect_releases_panel_without_replenishing_budgets(self):
        connection, transport = Mock(), Mock()
        budget = [0]
        auth_header = bytearray(16)
        auth_header[3:6] = bytes([3, 1, 0xf0])
        close_header = bytearray(auth_header)
        close_header[5] = 0xf4
        read_header = bytearray(auth_header)
        read_header[3], read_header[5] = 4, 0
        read = simulation.packet(b"\x50" + bytes(35))
        with patch.object(proxy, "read_message", side_effect=[
                (auth_header, b"demo"), (close_header, b""), (read_header, read)]):
            with patch.object(proxy, "panel_status_read") as panel_read:
                proxy._handle(connection, b"demo", "unused.invalid", 0,
                              inventory_budget=budget, login_budget=budget,
                              record_budget=budget, transport=transport)
        transport.close.assert_called_once_with()
        transport.exchange.assert_not_called()
        panel_read.assert_not_called()
        self.assertEqual(budget, [0])
        # Check the actual encrypted acknowledgement, not only backend cleanup.
        auth_wire = connection.sendall.call_args_list[0].args[0]
        _, auth = proxy.read_message(Fragments(auth_wire), b"demo")
        close_wire = connection.sendall.call_args_list[1].args[0]
        close_header, close_reply = proxy.read_message(Fragments(close_wire), auth[1:17])
        self.assertEqual((close_header[3], close_header[5]), (1, 0xf4))
        self.assertEqual(close_header[4] & 1, 1)
        self.assertEqual(close_reply, b"\x01")

    def test_disconnect_invalidates_an_authenticated_panel_session(self):
        connection, transport = Mock(), Mock()
        def header(kind, command):
            result = bytearray(16)
            result[3:6] = bytes([kind, 1, command])
            return result
        passport_body = bytearray(36)
        passport_body[4] = 65
        passport = simulation.packet(passport_body)
        start = simulation.packet(b"\x5f\x20" + bytes(34))
        query = simulation.packet(b"\x50" + bytes(35))
        login_budget, inventory_budget = [1], [1]
        incoming = [(header(3, 0xf0), b"demo"),
                    (header(4, 0), proxy.IDENTIFY),
                    (header(4, 0), start), (header(4, 0), passport),
                    (header(3, 0xf4), b""), (header(4, 0), query)]
        with contextlib.ExitStack() as stack:
            stack.enter_context(patch.object(proxy, "read_message", side_effect=incoming))
            stack.enter_context(patch.object(proxy, "panel_identification", return_value=proxy.IDENTIFY))
            stack.enter_context(patch.object(proxy, "panel_start", return_value=passport))
            login = stack.enter_context(patch.object(proxy, "panel_login", return_value=b"\x10" + bytes(36)))
            reader = stack.enter_context(patch.object(proxy, "panel_status_read"))
            proxy._handle(connection, b"demo", "unused.invalid", 0, allow_start=True,
                          login_budget=login_budget, canonical_login_mode=True,
                          inventory_budget=inventory_budget, transport=transport)
        login.assert_called_once()
        transport.close.assert_called_once_with()
        reader.assert_not_called()
        self.assertEqual(login_budget, [0])
        self.assertEqual(inventory_budget, [1])

    def test_windows_ack_option_uses_one_byte_and_stays_socket_local(self):
        import ctypes
        connection = Mock()
        connection.fileno.return_value = 123
        ws = Mock()
        ws.WSAIoctl.return_value = 0
        proxy.configure_immediate_acks(connection, ws_api=ws)
        connection.setsockopt.assert_called_once_with(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        args = ws.WSAIoctl.call_args.args
        self.assertEqual(args[0:2], (123, 0x98000017))
        self.assertEqual(args[3], 1)
        self.assertEqual(ctypes.cast(args[2], ctypes.POINTER(ctypes.c_ubyte)).contents.value, 1)
        self.assertEqual(args[4:6], (None, 0))
        ws.WSAIoctl.return_value = -1
        ws.WSAGetLastError.return_value = 10022
        with self.assertRaises(OSError) as failure:
            proxy.configure_immediate_acks(connection, ws_api=ws)
        self.assertEqual(failure.exception.errno, 10022)

    def test_ack_option_failure_prevents_panel_query(self):
        stream = Fragments(b"")
        stream.sendall = Mock()
        stream.close = Mock()
        transport = proxy.PanelSession("unused.invalid", 10001, immediate_acks=True)
        try:
            with patch.object(proxy.socket, "create_connection", return_value=stream):
                with patch.object(proxy, "configure_immediate_acks", side_effect=OSError):
                    with self.assertRaises(OSError):
                        transport.exchange(b"must not be sent", lambda _: True)
            stream.sendall.assert_not_called()
        finally:
            transport.close()

    def test_ack_option_configured_once_per_persistent_connection(self):
        reply = simulation.packet(b"\x10" + bytes(35))
        stream = Fragments(reply + reply)
        stream.sendall = Mock()
        stream.close = Mock()
        transport = proxy.PanelSession("unused.invalid", 10001, immediate_acks=True)
        try:
            with patch.object(proxy.socket, "create_connection", return_value=stream):
                with patch.object(proxy, "configure_immediate_acks") as configure:
                    transport.exchange(b"query one", lambda p: p[0] == 0x10)
                    transport.exchange(b"query two", lambda p: p[0] == 0x10)
                    configure.assert_called_once_with(stream)
        finally:
            transport.close()

    def test_record_probe_accepts_status_flags_and_ignores_request_echo(self):
        request = bytearray(36)
        request[:10] = bytes.fromhex("c80025030008000000f8")
        request = simulation.packet(request)
        body = bytearray(36)
        body[:10] = bytes.fromhex("c2002503000800010001")
        reply = simulation.packet(body)
        self.assertTrue(proxy.record_reply_matches(reply))
        body[0] = 0xd2
        self.assertFalse(proxy.record_reply_matches(simulation.packet(body)))
        stream = Fragments(request + reply)
        stream.sendall = Mock()
        stream.close = Mock()
        transport = proxy.PanelSession("unused.invalid", 10001)
        try:
            with patch.object(proxy.socket, "create_connection", return_value=stream):
                self.assertEqual(proxy.panel_record_upload("unused.invalid", 10001, request,
                                                          transport=transport), reply)
            stream.sendall.assert_called_once_with(request)
        finally:
            transport.close()

    def test_record_reply_range_and_diagnostics_hide_record_data(self):
        body = bytearray(36)
        body[:10] = bytes.fromhex("c0002503000800010001")
        body[10:26] = b"PRIVATE TEST TXT"
        reply = simulation.packet(body)
        self.assertTrue(proxy.record_reply_matches(reply))
        body[6:8] = (247).to_bytes(2, "big")
        self.assertTrue(proxy.record_reply_matches(simulation.packet(body)))
        body[6:8] = (248).to_bytes(2, "big")
        self.assertFalse(proxy.record_reply_matches(simulation.packet(body)))
        stream = Fragments(reply)
        stream.sendall = Mock()
        stream.close = Mock()
        transport = proxy.PanelSession("unused.invalid", 10001)
        output = io.StringIO()
        try:
            with contextlib.redirect_stdout(output):
                with patch.object(proxy.socket, "create_connection", return_value=stream):
                    with self.assertRaises(EOFError):
                        transport.exchange(b"one query", lambda _: False)
            self.assertEqual(transport.observation["received_bytes"], 37)
            self.assertEqual(transport.observation["record_headers"],
                             [{"type": 8, "number": 1, "count": 1}])
            self.assertNotIn("PRIVATE TEST TXT", output.getvalue())
            stream.sendall.assert_called_once_with(b"one query")
        finally:
            transport.close()

    def test_record_reply_uses_persistent_stream_and_skips_event(self):
        query = bytearray(36)
        query[:10] = bytes.fromhex("c80025030008000000f8")
        query = simulation.packet(query)
        body = bytearray(36)
        body[:6] = bytes.fromhex("c00025030008")
        reply = simulation.packet(body)
        event = simulation.packet(b"\xe0" + bytes(35))
        stream = Fragments(event + reply)
        stream.sendall = Mock()
        stream.close = Mock()
        transport = proxy.PanelSession("unused.invalid", 10001)
        try:
            with patch.object(proxy.socket, "create_connection", return_value=stream):
                self.assertEqual(proxy.panel_record_upload("unused.invalid", 10001, query,
                                                          transport=transport), reply)
            stream.sendall.assert_called_once_with(query)
        finally:
            transport.close()

    def test_record_probe_canonicalizes_only_exact_read_controls(self):
        request = bytearray(36)
        request[:10] = bytes.fromhex("c80025030008000000f8")
        request[10:36] = b"\xee" * 26
        query = proxy.canonical_record_upload(simulation.packet(request))
        self.assertIsNotNone(query)
        self.assertEqual(query[:10], request[:10])
        self.assertEqual(query[10:36], bytes(26))
        for index in range(10):
            altered = bytearray(request)
            altered[index] ^= 1
            self.assertIsNone(proxy.canonical_record_upload(simulation.packet(altered)))
        with self.assertRaises(ValueError):
            proxy.panel_record_upload("unused.invalid", 10001, bytes(37))

    def test_record_probe_requires_panel_login_encryption_and_one_use(self):
        passport = bytearray(37)
        passport[4] = 65
        incoming = bytearray(passport)
        incoming[-1] = sum(incoming[:-1]) % 256
        request = bytearray(36)
        request[:10] = bytes.fromhex("c80025030008000000f8")
        request = simulation.packet(request)
        start = b"\x5f\x20" + bytes(31) + b"\x02\x00\x00\x81"
        record_body = bytearray(36)
        record_body[:10] = bytes.fromhex("c200250300080000001a")
        record_body[10:29] = b"opaque record reply"
        record_reply = simulation.packet(record_body)
        for logged_in, encrypted, budget in ((False, True, [1]), (True, False, [1]),
                                              (True, True, None), (True, True, [1])):
            allowed = logged_in and encrypted and budget is not None
            def after(client, key):
                if logged_in:
                    for item in (proxy.IDENTIFY, start, bytes(incoming)):
                        client.sendall(proxy.encode(4, 0, item, key))
                        proxy.read_message(client, key)
                client.sendall(proxy.encode(4, 0, request, key, encrypted=encrypted))
                if allowed:
                    header, reply = proxy.read_message(client, key)
                    self.assertEqual(header[4] & 1, 1)
                    self.assertEqual(reply, record_reply)
                    client.sendall(proxy.encode(4, 0, request, key))
                self.assertEqual(client.recv(1), b"")
            with patch.object(proxy, "panel_start", return_value=bytes(passport)):
                with patch.object(proxy, "panel_login", return_value=b"\x10" + bytes(36)):
                    with patch.object(proxy, "panel_record_upload", return_value=record_reply) as reader:
                        self.session(proxy.encode(3, 0xf0, b"demo", b"demo"), after,
                                     allow_start=True, login_budget=[1], canonical_login_mode=True,
                                     record_budget=budget)
                        self.assertEqual(reader.call_count, int(allowed))
                        if allowed:
                            self.assertEqual(budget, [0])

    def test_record_metadata_inspection_rejects_writes_and_hides_extra_data(self):
        request = bytearray(36)
        request[:10] = bytes.fromhex("c8002503123400000001")
        self.assertEqual(proxy.record_upload_metadata(simulation.packet(request)),
                         {"record_type": 0x1234, "record_number": 0, "record_count": 1,
                          "extra_nonzero_offsets": []})
        for index in (10, 20, 35):
            changed = bytearray(request)
            changed[index] ^= 1
            metadata = proxy.record_upload_metadata(simulation.packet(changed))
            self.assertEqual(metadata["extra_nonzero_offsets"], [index])
        request[3] = 4
        self.assertIsNone(proxy.record_upload_metadata(simulation.packet(request)))
        self.assertIsNone(proxy.record_upload_metadata(bytes(37)))

    def test_simulation_forbids_any_backend_connection(self):
        def accidental_backend(*args, **kwargs):
            socket.create_connection(("192.168.0.160", 10001))
        for mode in ("blocked", "status0-empty", "status2-empty"):
            with patch.object(proxy, "handle", side_effect=accidental_backend):
                with self.assertRaisesRegex(RuntimeError, "Simulation forbids"):
                    simulation.run_session(Mock(), b"demo", mode)

    def test_simulated_discovery_requires_observed_fallback_to_9600(self):
        def inspect(connection, key, host, port, baud, **kwargs):
            expected, _, _ = simulation.fixtures()
            self.assertEqual(proxy.panel_identification(host, port, proxy.IDENTIFY), expected)
            for selector in (3, 4):
                self.assertTrue(baud.select(selector))
                with self.assertRaises(TimeoutError):
                    proxy.panel_identification(host, port, proxy.IDENTIFY)
            self.assertFalse(baud.select(7))
            self.assertEqual(baud.selector, 4)
            self.assertTrue(baud.select(0))
            self.assertEqual(proxy.panel_identification(host, port, proxy.IDENTIFY), expected)
            with self.assertRaises(ValueError):
                proxy.panel_identification(host, port, bytes(37))
        with patch.object(proxy, "handle", side_effect=inspect):
            simulation.run_session(Mock(), b"demo")

    def test_synthetic_record_comparison_changes_only_status_and_checksum(self):
        clear = simulation.record_fixture("status0-empty")
        alternate = simulation.record_fixture("status2-empty")
        self.assertEqual(clear[1:36], alternate[1:36])
        for mode, status in (("status0-empty", 0), ("status2-empty", 2)):
            reply = simulation.record_fixture(mode)
            self.assertEqual(proxy.record_reply_metadata(reply),
                             {"status_nibble": status, "record_type": 8,
                              "record_number": 0, "count_field": 0})
            self.assertEqual(reply[10:36], bytes(26))
        with self.assertRaises(ValueError):
            simulation.record_fixture("unknown")

    def test_simulated_firmware_build_is_decimal_twelve_in_both_identifiers(self):
        identification, passport, _ = simulation.fixtures()
        self.assertEqual(identification[9:12], bytes([7, 1, 12]))
        self.assertEqual(passport[5:8], identification[9:12])

    def test_simulated_record_mode_remains_bounded_and_has_no_real_backend(self):
        query = bytearray(36)
        query[:10] = bytes.fromhex("c80025030008000000f8")
        query = simulation.packet(query)
        for mode in ("status0-empty", "status2-empty"):
            def inspect(*args, **kwargs):
                self.assertEqual(kwargs["record_budget"], [1])
                self.assertEqual(proxy.panel_record_upload("SIMULATION.invalid", 0, query),
                                 simulation.record_fixture(mode))
                with self.assertRaises(ValueError):
                    proxy.panel_record_upload("SIMULATION.invalid", 0, bytes(37))
            with patch.object(proxy, "handle", side_effect=inspect):
                simulation.run_session(Mock(), b"demo", mode)
        with self.assertRaises(ValueError):
            simulation.run_session(Mock(), b"demo", "unknown")

    def test_simulation_inspects_control_header_without_logging_payload(self):
        client, server = socket.socketpair()
        client.settimeout(2)
        errors = []
        def worker():
            try:
                with server:
                    simulation.run_session(server, b"demo")
            except Exception as error:
                errors.append(type(error).__name__)
        output = io.StringIO()
        thread = threading.Thread(target=worker)
        with contextlib.redirect_stdout(output):
            thread.start()
            try:
                client.sendall(proxy.encode(3, 0xf0, b"demo", b"demo"))
                _, auth = proxy.read_message(client, b"demo")
                key = auth[1:17]
                identification, passport, _ = simulation.fixtures()
                for item in (identification, passport):
                    self.assertEqual(sum(item[:-1]) % 256, item[-1])
                start = b"\x5f\x20" + bytes(31) + b"\x02\x00\x00\x81"
                incoming = bytearray(passport)
                incoming[10:12] = b"\xaa\xaa"
                incoming[-1] = sum(incoming[:-1]) % 256
                read = b"\x50" + bytes(35) + b"\x50"
                for item in (proxy.IDENTIFY, start, bytes(incoming), read):
                    client.sendall(proxy.encode(4, 0, item, key))
                    proxy.read_message(client, key)
                blocked = bytearray(36)
                blocked[:4] = b"\xc8\x00\x25\x05"
                blocked[4:20] = b"PRIVATE TEST TXT"
                client.sendall(proxy.encode(4, 0, simulation.packet(blocked), key))
                self.assertEqual(client.recv(1), b"")
            finally:
                client.close()
                thread.join(3)
        self.assertFalse(thread.is_alive())
        self.assertEqual(errors, [])
        self.assertIn("SIMULATION:", output.getvalue())
        self.assertIn("002505", output.getvalue())
        self.assertNotIn("PRIVATE TEST TXT", output.getvalue())

    def test_persistent_panel_stream_skips_events_and_keeps_one_connection(self):
        def frame(opcode, address=0):
            result = bytearray(37)
            result[0] = opcode
            result[2:4] = address.to_bytes(2, "big")
            result[-1] = sum(result[:-1]) % 256
            return bytes(result)
        login_reply = frame(0x10)
        read_reply = frame(0x52)
        stream = Fragments(b"\x01\x02\x03" + frame(0xe0) + login_reply + read_reply)
        stream.sendall = Mock()
        stream.close = Mock()
        transport = proxy.PanelSession("unused.invalid", 10001)
        with patch.object(proxy.socket, "create_connection", return_value=stream) as create:
            self.assertEqual(transport.exchange(b"login query", lambda p: p[0] == 0x10), login_reply)
            self.assertEqual(transport.exchange(b"read query", lambda p: p[0] == 0x52), read_reply)
            create.assert_called_once()
            self.assertEqual(stream.sendall.call_count, 2)
            self.assertEqual([c.args[0] for c in stream.sendall.call_args_list],
                             [b"login query", b"read query"])
        transport.close()
        stream.close.assert_called_once()
        self.assertIsNone(transport.connection)

    def test_persistent_panel_stream_bounds_noise_and_never_resends(self):
        stream = Fragments(b"\xee" * 2048)
        stream.sendall = Mock()
        stream.close = Mock()
        transport = proxy.PanelSession("unused.invalid", 10001)
        with patch.object(proxy.socket, "create_connection", return_value=stream):
            with self.assertRaises(ValueError):
                transport.exchange(b"one read query", lambda _: False)
        stream.sendall.assert_called_once_with(b"one read query")
        transport.close()

    def test_persistent_stream_is_closed_on_session_failure(self):
        with patch.object(proxy, "PanelSession") as factory:
            with patch.object(proxy, "_handle", side_effect=TimeoutError):
                with self.assertRaises(TimeoutError):
                    proxy.handle(Mock(), b"demo", "unused.invalid", 10001, persistent_panel=True)
            factory.return_value.close.assert_called_once()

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

    def session(self, first, after=None, controller=None, allow_start=False, login_budget=None,
                canonical_login_mode=False, status_reads=False, inventory_budget=None,
                record_budget=None, cpu_budget=None, permitted_identifications=None,
                preserve_client_source=False):
        client, server = socket.socketpair()
        client.settimeout(2)
        errors = []
        def run():
            try:
                with server:
                    proxy.handle(server, b"demo", "unused.invalid", 10001, controller, allow_start,
                                 login_budget, canonical_login_mode, status_reads, inventory_budget,
                                 record_budget=record_budget, cpu_budget=cpu_budget,
                                 preserve_client_source=preserve_client_source)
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
                self.assertIn(call.args[2], permitted_identifications or (proxy.IDENTIFY,))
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
        self.assertEqual(proxy.canonical_identification(4, 0, proxy.IDENTIFY_VARIANT_ONE), proxy.IDENTIFY_VARIANT_ONE)
        self.assertIsNone(proxy.canonical_identification(3, 0xf5, proxy.IDENTIFY_VARIANT_ONE))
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

    def test_cpu_query_is_forwarded_unchanged_once_and_never_translated(self):
        def after(client, key):
            client.sendall(proxy.encode(4, 0, proxy.IDENTIFY_VARIANT_ONE, key))
            header, reply = proxy.read_message(client, key)
            self.assertEqual((header[3], header[5], reply), (2, 0, b"test reply"))
            client.sendall(proxy.encode(4, 0, proxy.IDENTIFY_VARIANT_ONE, key))
            self.assertEqual(client.recv(1), b"")
        budget = [1]
        self.assertEqual(self.session(proxy.encode(3, 0xf0, b"demo", b"demo"), after,
                                      cpu_budget=budget,
                                      permitted_identifications=(proxy.IDENTIFY_VARIANT_ONE,)), 1)
        self.assertEqual(budget, [0])

    def test_cpu_query_requires_opt_in_and_encryption(self):
        for budget, encrypted in ((None, True), ([0], True), ([1], False)):
            def after(client, key):
                client.sendall(proxy.encode(4, 0, proxy.IDENTIFY_VARIANT_ONE, key,
                                             encrypted=encrypted))
                self.assertEqual(client.recv(1), b"")
            self.assertEqual(self.session(proxy.encode(3, 0xf0, b"demo", b"demo"), after,
                                          cpu_budget=budget), 0)

    def test_cpu_reply_cannot_substitute_for_main_identification(self):
        def after(client, key):
            client.sendall(proxy.encode(4, 0, proxy.IDENTIFY_VARIANT_ONE, key))
            proxy.read_message(client, key)
            start = simulation.packet(b"\x5f\x20" + bytes(34))
            client.sendall(proxy.encode(4, 0, start, key))
            self.assertEqual(client.recv(1), b"")
        with patch.object(proxy, "panel_start") as start:
            self.session(proxy.encode(3, 0xf0, b"demo", b"demo"), after,
                         allow_start=True, cpu_budget=[1],
                         permitted_identifications=(proxy.IDENTIFY_VARIANT_ONE,))
            start.assert_not_called()

    def test_lost_cpu_reply_consumes_budget_and_stops_without_fallback(self):
        auth = bytearray(16)
        auth[3:6] = bytes([3, 1, 0xf0])
        query_header = bytearray(16)
        query_header[3:6] = bytes([4, 1, 0])
        budget = [1]
        with patch.object(proxy, "read_message", side_effect=[
                (auth, b"demo"), (query_header, proxy.IDENTIFY_VARIANT_ONE)]) as reader:
            with patch.object(proxy, "panel_identification", side_effect=TimeoutError) as panel:
                proxy._handle(Mock(), b"demo", "unused.invalid", 0, cpu_budget=budget)
        self.assertEqual(reader.call_count, 2)
        self.assertEqual(panel.call_args.args[2], proxy.IDENTIFY_VARIANT_ONE)
        panel.assert_called_once()
        self.assertEqual(budget, [0])

    def test_start_query_requires_exact_structure_and_opt_in(self):
        start = b"\x5f\x20" + bytes(31) + b"\x02\x00\x00\x81"
        self.assertTrue(proxy.start_allowed(4, 0, start))
        for index in range(37):
            changed = bytearray(start)
            changed[index] ^= 0x80
            changed[-1] = sum(changed[:-1]) % 256
            if index not in (33, 36):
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

    def test_login_matches_passport_and_consumes_process_budget(self):
        passport = bytearray(37)
        passport[4:10] = bytes([65, 7, 1, 12, 0x12, 0x34])
        login = bytearray(37)
        login[4:10] = passport[4:10]
        login[10:12] = b"\x12\x34"  # Fictional test credential.
        login[12] = 0x19
        login[33] = 2
        login[-1] = sum(login[:-1]) % 256
        login = bytes(login)
        passport = bytes(passport)
        self.assertTrue(proxy.login_allowed(login, passport, 2))
        for index in (0, 1, 4, 5, 8, 13, 14, 18, 32, 33, 34):
            changed = bytearray(login)
            changed[index] ^= 0x80
            changed[-1] = sum(changed[:-1]) % 256
            self.assertFalse(proxy.login_allowed(bytes(changed), passport, 2))
        start = b"\x5f\x20" + bytes(31) + b"\x02\x00\x00\x81"
        def after(client, key):
            for query in (proxy.IDENTIFY, start, login):
                client.sendall(proxy.encode(4, 0, query, key))
                proxy.read_message(client, key)
            client.sendall(proxy.encode(4, 0, login, key))
            self.assertEqual(client.recv(1), b"")
        budget = [1]
        with patch.object(proxy, "panel_start", return_value=passport):
            with patch.object(proxy, "panel_login", return_value=b"\x10" + bytes(36)) as panel:
                self.session(proxy.encode(3, 0xf0, b"demo", b"demo"), after,
                             allow_start=True, login_budget=budget)
                panel.assert_called_once_with("unused.invalid", 10001, login, passport, 2)
        self.assertEqual(budget, [0])

    def test_failed_or_lost_login_reply_never_retries(self):
        passport = bytearray(37)
        passport[4] = 65
        login = bytearray(passport)
        login[12] = 0x19
        login[33] = 2
        login[-1] = sum(login[:-1]) % 256
        start = b"\x5f\x20" + bytes(31) + b"\x02\x00\x00\x81"
        queries = [(3, 0xf0, b"demo"), (4, 0, proxy.IDENTIFY),
                   (4, 0, start), (4, 0, bytes(login))]
        frames = [(proxy.encode(kind, cmd, payload, b"demo")[:16], payload)
                  for kind, cmd, payload in queries]
        for failure, expected in ((TimeoutError(), TimeoutError),
                                  (b"\x70" + bytes(36), RuntimeError)):
            budget = [1]
            with patch.object(proxy, "read_message", side_effect=frames):
                with patch.object(proxy, "panel_identification", return_value=b"ident"):
                    with patch.object(proxy, "panel_start", return_value=bytes(passport)):
                        with patch.object(proxy, "panel_login") as panel:
                            if isinstance(failure, Exception):
                                panel.side_effect = failure
                            else:
                                panel.return_value = failure
                            with self.assertRaises(expected):
                                proxy.handle(Mock(), b"demo", "unused.invalid", 10001,
                                             allow_start=True, login_budget=budget)
                            panel.assert_called_once()
            self.assertEqual(budget, [0])

    def test_manufacturer_login_echo_cannot_change_cached_fields(self):
        passport = bytearray(range(37))
        passport[0] = 0
        passport[4] = 65
        passport[-1] = sum(passport[:-1]) % 256
        login = bytearray(passport)
        login[10:12] = b"\x12\x34"
        login[12] = 0x55  # Synthetic modem-response metadata, not a credential.
        login[33] = 4
        login[-1] = sum(login[:-1]) % 256
        self.assertTrue(proxy.login_allowed(bytes(login), bytes(passport), 0))
        for index in list(range(1, 10)) + list(range(13, 33)) + [34, 35]:
            altered = bytearray(login)
            altered[index] ^= 0x80
            altered[-1] = sum(altered[:-1]) % 256
            self.assertFalse(proxy.login_allowed(bytes(altered), bytes(passport), 0))

    def test_canonical_login_discards_extra_metadata_and_preserves_credentials(self):
        passport = bytearray(37)
        passport[4:10] = bytes([65, 7, 1, 12, 0x12, 0x34])
        incoming = bytearray(passport)
        incoming[10:12] = b"\x12\x34"  # Fictional credential.
        incoming[12:34] = b"\xee" * 22
        incoming[-1] = sum(incoming[:-1]) % 256
        incoming = bytes(incoming)
        passport = bytes(passport)
        query = proxy.canonical_login(incoming, passport)
        self.assertIsNotNone(query)
        self.assertTrue(proxy.login_allowed(query, passport, 2))
        self.assertEqual(query[10:12], incoming[10:12])
        self.assertEqual(query[13:33], bytes(20))
        self.assertEqual(query[33], 2)
        for index in (0, 1, 4, 5, 8, 34):
            altered = bytearray(incoming)
            altered[index] ^= 0x80
            altered[-1] = sum(altered[:-1]) % 256
            self.assertIsNone(proxy.canonical_login(bytes(altered), passport))
        start = b"\x5f\x20" + bytes(31) + b"\x02\x00\x00\x81"
        status_request = bytearray(37)
        status_request[:4] = b"\x50\x00\x80\x00"
        status_request[-1] = sum(status_request[:-1]) % 256
        def after(client, key):
            for request in (proxy.IDENTIFY, start, incoming):
                client.sendall(proxy.encode(4, 0, request, key))
                proxy.read_message(client, key)
            client.sendall(proxy.encode(4, 0, bytes(status_request), key))
            _, status_reply = proxy.read_message(client, key)
            self.assertEqual(status_reply, b"status reply")
            client.sendall(proxy.encode(4, 0, incoming, key))
            self.assertEqual(client.recv(1), b"")
        with patch.object(proxy, "panel_start", return_value=passport):
            with patch.object(proxy, "panel_login", return_value=b"\x10" + bytes(36)) as panel:
                with patch.object(proxy, "panel_status_read", return_value=b"status reply") as reader:
                    self.session(proxy.encode(3, 0xf0, b"demo", b"demo"), after,
                                 allow_start=True, login_budget=[1], canonical_login_mode=True,
                                 status_reads=True)
                    reader.assert_called_once_with("unused.invalid", 10001,
                                                   proxy.canonical_status_read(bytes(status_request)), source_id=2)
                panel.assert_called_once_with("unused.invalid", 10001, query, passport, 2)

    def test_status_reads_reject_eeprom_writes_and_bad_checksums(self):
        for address in (0, 0x730, 0x1fe0, 0x7fff, 0x8000, 0x8007, 0x8008, 0xffff):
            request = bytearray(37)
            request[0] = 0x50
            request[2:4] = address.to_bytes(2, "big")
            request[-1] = sum(request[:-1]) % 256
            result = proxy.canonical_status_read(bytes(request))
            self.assertEqual(result is not None, 0x8000 <= address <= 0x8007)
            request[-1] ^= 1
            self.assertIsNone(proxy.canonical_status_read(bytes(request)))
        request = bytearray(37)
        request[:4] = b"\x60\x00\x80\x00"
        request[-1] = sum(request[:-1]) % 256
        self.assertIsNone(proxy.canonical_status_read(bytes(request)))

    def test_status_read_cannot_precede_panel_authentication(self):
        request = bytearray(37)
        request[:4] = b"\x50\x00\x80\x00"
        request[-1] = sum(request[:-1]) % 256
        def after(client, key):
            client.sendall(proxy.encode(4, 0, bytes(request), key))
            self.assertEqual(client.recv(1), b"")
        with patch.object(proxy, "panel_status_read") as panel:
            self.session(proxy.encode(3, 0xf0, b"demo", b"demo"), after, status_reads=True)
            panel.assert_not_called()

    def test_inventory_zero_requires_explicit_encrypted_single_use_budget(self):
        passport = bytearray(37)
        passport[4] = 65
        incoming = bytearray(passport)
        incoming[-1] = sum(incoming[:-1]) % 256
        start = b"\x5f\x20" + bytes(31) + b"\x02\x00\x00\x81"
        request = b"\x50" + bytes(35) + b"\x50"
        self.assertIsNone(proxy.canonical_status_read(request))
        query = proxy.canonical_status_read(request, allow_inventory_zero=True)
        self.assertIsNotNone(query)
        for address in (1, 0x20, 0x100, 0x7fff):
            changed = bytearray(request)
            changed[2:4] = address.to_bytes(2, "big")
            changed[-1] = sum(changed[:-1]) % 256
            self.assertIsNone(proxy.canonical_status_read(bytes(changed), allow_inventory_zero=True))
        for encrypted, budget in ((True, [1]), (False, [1]), (True, None)):
            permitted = encrypted and budget is not None
            def after(client, key):
                for item in (proxy.IDENTIFY, start, bytes(incoming)):
                    client.sendall(proxy.encode(4, 0, item, key))
                    proxy.read_message(client, key)
                client.sendall(proxy.encode(4, 0, request, key, encrypted=encrypted))
                if permitted:
                    header, reply = proxy.read_message(client, key)
                    self.assertEqual(header[4] & 1, 1)
                    self.assertEqual(reply, b"opaque test reply")
                    client.sendall(proxy.encode(4, 0, request, key))
                self.assertEqual(client.recv(1), b"")
            with patch.object(proxy, "panel_start", return_value=bytes(passport)):
                with patch.object(proxy, "panel_login", return_value=b"\x10" + bytes(36)):
                    with patch.object(proxy, "panel_status_read", return_value=b"opaque test reply") as reader:
                        self.session(proxy.encode(3, 0xf0, b"demo", b"demo"), after,
                                     allow_start=True, login_budget=[1], canonical_login_mode=True,
                                     inventory_budget=budget)
                        self.assertEqual(reader.call_count, int(permitted))
                        if permitted:
                            reader.assert_called_once_with("unused.invalid", 10001, query,
                                                   allow_inventory_zero=True, source_id=2)
                            self.assertEqual(budget, [0])


if __name__ == "__main__":
    unittest.main()
