import json
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory

from circle.group_simulation import simulate_group
from circle.installation import command_text
from circle.inventory import register
from circle.toolchain import build_settings
from circle.workspace import board, build_board, hardware_model, write_json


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
            template = {
                "inventory_id": "crowpanel-small",
                "usb_serial": "AA:BB:CC:DD:EE:01",
                "wifi_sta_mac": "old",
                "flash_bytes": 16777216,
            }
            write_json(root / "config/boards-legacy.json", {"artifacts": [template]})
            asset = register(root, "dial-c", "AA:BB:CC:DD:EE:03", "small")
            self.assertEqual(hardware_model(asset), "crowpanel-small")
            self.assertNotIn("wifi_sta_mac", asset)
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
            write_json(root / "config/boards-legacy.json", {"artifacts": []})
            write_json(
                root / "toolchain.json",
                {
                    "fqbn": "default-display",
                    "board_profiles": {model: {"fqbn": "sender-8mb", "flash_bytes": 8388608}},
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
