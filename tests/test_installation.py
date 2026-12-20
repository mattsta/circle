import json
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch

from circle.discovery import Device
from circle.group_simulation import simulate_group
from circle.installation import command_text
from circle.inventory import register
from circle.toolchain import build_settings
from circle.workspace import (
    board,
    build_board,
    hardware_model,
    inventory_path,
    read_json,
    write_json,
)


class InstallationTests(unittest.TestCase):
    def test_operator_ranges_and_line_injection_are_rejected(self):
        self.assertEqual(command_text("mode", "gravity"), "mode gravity")
        self.assertEqual(command_text("identity", 16), "identity 16")
        for action, value in (
            ("frequency", float("nan")),
            ("brightness", 1),
            ("mode", "duet\npulse"),
            ("identity", 65535),
            ("group", -1),
        ):
            with self.assertRaises(ValueError):
                command_text(action, value)

    def test_asset_identity_is_distinct_from_model_and_duplicate_serial_rejected(self):
        with TemporaryDirectory() as temporary:
            root = Path(temporary)
            write_json(
                root / "config/boards.json",
                {
                    "schema_version": 1,
                    "aliases": {"small": "crowpanel-small"},
                    "models": {"crowpanel-small": {"flash_bytes": 16777216}},
                },
            )
            self.assertNotIn("usb_serial", build_board(root, "small"))
            self.assertFalse(inventory_path(root).exists())
            with self.assertRaises(ValueError):
                board(root, "small")
            asset = register(root, "dial-c", "AA:BB:CC:DD:EE:03", "small")
            self.assertEqual(hardware_model(asset), "crowpanel-small")
            self.assertEqual(set(asset), {"inventory_id", "model_id", "usb_serial"})
            self.assertEqual(read_json(inventory_path(root))["artifacts"], [asset])
            self.assertEqual(board(root, "dial-c")["flash_bytes"], 16777216)
            self.assertNotIn("usb_serial", build_board(root, "dial-c"))
            with self.assertRaises(ValueError):
                register(root, "dial-d", "AA:BB:CC:DD:EE:03", "small")

    def test_full_group_publishes_once_per_node_not_once_per_pair(self):
        with TemporaryDirectory() as temporary:
            artifact = simulate_group(Path(temporary), nodes=16, seconds=3, seed=42, loss=0.3)
            report = json.loads((artifact / "simulation.json").read_text())
            self.assertEqual(report["radio_transmissions"], 16 * 3 * 20)
            self.assertEqual(report["frame_bytes"], 48)
            self.assertEqual(report["max_peer_slots_per_node"], 15)
            self.assertGreater(report["duplicates_rejected"], 0)

    def test_sender_model_builds_offline_but_uploads_require_an_asset(self):
        with TemporaryDirectory() as temporary:
            root = Path(temporary)
            model = "esp32-s3-n8"
            write_json(root / "toolchain.json", {"fqbn": "default-display"})
            write_json(
                root / "config/boards.json",
                {
                    "schema_version": 1,
                    "aliases": {},
                    "models": {model: {"fqbn": "sender-8mb", "flash_bytes": 8388608}},
                },
            )
            profile = build_board(root, model)
            self.assertEqual(hardware_model(profile), model)
            self.assertEqual(profile["flash_bytes"], 8388608)
            self.assertNotIn("usb_serial", profile)
            with self.assertRaises(ValueError):
                board(root, model)
            serial = "AA:BB:CC:DD:EE:04"
            register(root, "bike-sensor", serial, model)
            device = board(root, "bike-sensor")
            self.assertEqual(device["usb_serial"], serial)
            self.assertEqual(build_settings(root, profile), build_settings(root, device))
            self.assertEqual(build_settings(root, device)["fqbn"], "sender-8mb")

    def test_auto_registration_requires_one_unregistered_espressif_board(self):
        with TemporaryDirectory() as temporary:
            root = Path(temporary)
            write_json(
                root / "config/boards.json",
                {
                    "schema_version": 1,
                    "aliases": {"small": "crowpanel-small"},
                    "models": {"crowpanel-small": {"flash_bytes": 16777216}},
                },
            )
            known = Device("/dev/known", "Test", 0x303A, 1, "AA:BB:CC:DD:EE:01")
            new = Device("/dev/new", "Test", 0x303A, 1, "aa:bb:cc:dd:ee:02")
            missing = Device("/dev/no-serial", "Test", 0x303A, 1, None)
            other = Device("/dev/other", "Test", 1, 1, "AA:BB:CC:DD:EE:03")
            with patch("circle.inventory.discover", return_value=[known, new, missing, other]):
                with self.assertRaisesRegex(ValueError, "exactly one"):
                    register(root, "test-dial", None, "small")
                register(root, "crowpanel-small", known.serial, "small")
                asset = register(root, "test-dial", None, "small")
            self.assertEqual(asset["usb_serial"], new.serial.upper())
            self.assertEqual(board(root, "small")["usb_serial"], known.serial)
