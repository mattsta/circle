import io
import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from circle.gallery import APPS, command_text, evaluate
from circle.installation import Session


class GalleryTests(unittest.TestCase):
    def test_instrument_codecs_reject_unknown_flags_and_preserve_quantized_controls(self):
        from circle.instruments import LoomControl, TraceView

        for value in (TraceView(4, 5, True), LoomControl(x=-1, y=1, touching=True)):
            self.assertEqual(type(value).decode(value.encode()).encode(), value.encode())
        for data in (b"", bytes((1, 5, 0, 0)), bytes((1, 0, 6, 0)), bytes((1, 0, 0, 2))):
            with self.assertRaises(ValueError):
                TraceView.decode(data)
        for value in (LoomControl(energy=float("nan")), LoomControl(x=2)):
            with self.assertRaises(ValueError):
                value.encode()
        with self.assertRaises(ValueError):
            LoomControl.decode(bytes((1, 8)) + bytes(8))

    def test_startup_recovers_only_missing_port_once(self):
        class Stream:
            opens = 0

            def close(self):
                pass

            def open(self):
                self.opens += 1

        with tempfile.TemporaryDirectory() as directory:
            live = Session(Path(directory), {"ready": {}, "cold": {}}, "test")
            live.streams = {"ready": Stream(), "cold": Stream()}
            live.latest = {"ready": {"session": 1}}
            ticks = iter(range(100))

            def pump():
                if live.streams["cold"].opens:
                    live.latest["cold"] = {"session": 2}

            live.pump = pump
            with (
                patch("circle.installation.time.monotonic", side_effect=lambda: next(ticks)),
                patch("circle.installation.connected_port", return_value="/dev/cold"),
            ):
                live.await_startup()
            self.assertEqual(live.streams["ready"].opens, 0)
            self.assertEqual(live.streams["cold"].opens, 1)
            self.assertTrue((live.artifact / "startup-recovery.json").exists())

    def test_app_registry_has_unique_persistence_and_matches_catalog_and_operator(self):
        from circle.catalog import projects

        root = Path(__file__).resolve().parents[1]
        registry = json.loads((root / "projects/gallery-apps.json").read_text())["applications"]
        catalog = {p["id"]: p for p in projects(root)}
        self.assertEqual(tuple(p["id"] for p in registry), APPS)
        self.assertEqual(len({p["settings_namespace"] for p in registry}), len(APPS))
        for app in registry:
            self.assertEqual(app["wire_id"], catalog[app["id"]]["app_id"])
            self.assertLessEqual(app["payload_bytes"] + 24, 250)

    def test_operator_rejects_invalid_ranges_and_injected_commands(self):
        for action, value in (
            ("tempo", float("nan")),
            ("tempo", 300),
            ("steps", 4.5),
            ("steps", 0),
            ("pattern", 0x100000000),
            ("app", "polyrhythm\nsave"),
            ("source", "distance"),
            ("trace-channel", 5),
            ("trace-scale", 2.5),
            ("scrub", -1),
            ("flow", float("inf")),
        ):
            with self.subTest(action=action, value=value), self.assertRaises(ValueError):
                command_text(action, value)
        self.assertEqual(command_text("pattern", 0xFFFFFFFF), "pattern 4294967295")
        self.assertEqual(command_text("app", APPS[1]), "app polyrhythm")
        self.assertEqual(command_text("radio", "11-standard"), "radio 11 standard")
        self.assertEqual(command_text("tx-power", 8), "tx-power 8")
        with self.assertRaises(ValueError):
            command_text("tx-power", 2.1)

    def test_serial_routing_accepts_only_the_expected_project(self):
        class Stream:
            def read(self, _):
                return (
                    b'{"project":"phase-garden","session":1}\n{"project":"gallery","session":2}\n'
                )

        with tempfile.TemporaryDirectory() as directory:
            for expected, session_id in ((None, 1), ("gallery", 2)):
                live = Session(Path(directory), {"dial": {}}, "test", expected_project=expected)
                live.streams = {"dial": Stream()}
                live.trace, live.commands = io.StringIO(), io.StringIO()
                rows = live.pump()
                self.assertEqual(len(rows), 1)
                self.assertEqual(live.latest["dial"]["session"], session_id)
                self.assertEqual(
                    json.loads(live.trace.getvalue())["telemetry"]["session"], session_id
                )

    def test_qualification_rejects_missing_samples_wrong_apps_and_queue_drops(self):
        expected = {"dial": APPS[0]}
        self.assertFalse(evaluate([], expected)["passed"])
        state = dict(
            session=1,
            app=APPS[0],
            fps=25,
            render_p95_us=40000,
            input_p95_us=60000,
            conflicts=0,
            peers=1,
            radio_drops=0,
            signal_drops=0,
        )
        rows = [
            {"board": "dial", "elapsed_s": i * 0.05, "telemetry": dict(state, frames=i, received=i)}
            for i in range(3)
        ]
        self.assertTrue(evaluate(rows, expected)["passed"])
        rows[-1]["telemetry"]["radio_drops"] = 1
        self.assertFalse(evaluate(rows, expected)["passed"])
        rows[-1]["telemetry"]["radio_drops"] = 0
        rows[-1]["telemetry"]["app"] = APPS[2]
        self.assertFalse(evaluate(rows, expected)["passed"])
