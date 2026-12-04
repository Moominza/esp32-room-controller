"""Host tests for the InField tracer; no InField, Frida or hardware needed."""
import re
import socket
import unittest

import infield_trace as trace


class ReadyReportTest(unittest.TestCase):
    def test_ready_report_for_every_probe_is_kept(self):
        agent = trace.AGENT.read_text(encoding="utf-8")
        names = re.findall(r"\{ name: '([^']+)'", agent)
        self.assertGreater(len(names), 16)
        ready = {"status": "ready", "installed": names, "expected": len(names)}
        self.assertEqual(trace.sanitise(ready), ready)


class UpgradeStepTest(unittest.TestCase):
    def test_upgrade_step_text_is_kept_and_shown(self):
        event = trace.sanitise({"probe": "exe.upgrade_step", "phase": "enter",
                                "step": "Format - Result=Ok", "body": "dropped"})
        self.assertEqual(event["step"], "Format - Result=Ok")
        self.assertNotIn("body", event)
        self.assertIn("step=Format - Result=Ok", trace.describe(event))
        self.assertIsNone(trace.sanitise({"probe": "x", "step": "a" * 65}))


class DecisionFieldTest(unittest.TestCase):
    def test_index_and_value_are_kept_and_shown(self):
        event = trace.sanitise({"probe": "exe.part_choice", "phase": "hit",
                                "index": 1, "value": 0})
        self.assertEqual((event["index"], event["value"]), (1, 0))
        self.assertIn("index=1 value=0", trace.describe(event))


class TraceTests(unittest.TestCase):
    def test_hashes_are_full_sha256(self):
        for digest in trace.HASHES.values():
            self.assertRegex(digest, r"^[0-9a-f]{64}$")

    def test_sanitise_drops_unknown_fields(self):
        event = trace.sanitise({"probe": "x", "phase": "leave", "result": 3,
                                "buffer": "secret"})
        self.assertEqual(event, {"probe": "x", "phase": "leave", "result": 3})

    def test_sanitise_rejects_unexpected_values(self):
        for payload in (None, "text", {}, {"result": {"a": 1}}, {"result": True},
                        {"probe": "x" * 65}, {"callers": ["a"] * 17},
                        {"callers": [1]}):
            self.assertIsNone(trace.sanitise(payload), payload)

    def test_describe_shows_result_and_callers(self):
        text = trace.describe({"sequence": 1, "probe": "p", "phase": "leave",
                               "result": 0x82000401,
                               "callers": ["InField.exe!00AE7304"]})
        self.assertIn("0x82000401", text)
        self.assertIn("InField.exe!00AE7304", text)

    def test_listener_detection(self):
        with socket.socket() as server:
            server.bind(("127.0.0.1", 0))
            server.listen(1)
            port = server.getsockname()[1]
            self.assertTrue(trace.port_listening(port, ["127.0.0.1"]))
        self.assertFalse(trace.port_listening(port, ["127.0.0.1"]))

    def test_agent_blocks_live_ports_and_sends_no_buffers(self):
        source = trace.AGENT.read_text(encoding="utf-8")
        self.assertIn("BLOCKED_PORTS = [10000, 10001, 10002]", source)
        # send() must never carry a binary second argument.
        self.assertIsNone(re.search(r"\bsend\([^;]*readByteArray", source))
        self.assertEqual(source.count("readByteArray"), 1)  # code-byte check only


if __name__ == "__main__":
    unittest.main()
