import hashlib
import json
import struct
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch

from circle.garden import Garden, Mode, simulate
from circle.releases import create, deploy, plan, previous, rollback, verify
from circle.workspace import read_json, write_json


class GardenTests(unittest.TestCase):
    def test_quantized_state_and_local_operation(self):
        garden = Garden(42, 0.3, 0.75, 0.35, 1)
        decoded = Garden.from_payload(garden.payload())
        self.assertAlmostEqual(decoded.phase, garden.phase, places=4)
        garden.step(0.1)
        self.assertNotEqual(garden.phase, 0.3)
        self.assertLess(garden.pulse, 1)
        garden.rotate(100000)
        self.assertEqual(garden.frequency_hz, 4)

    def test_loss_and_partition_run_is_reproducible(self):
        with TemporaryDirectory() as temporary:
            root = Path(temporary)
            first = simulate(root, seconds=3, seed=42, loss=1)
            second = simulate(root, seconds=3, seed=42, loss=1)
            self.assertEqual(
                (first / "trace.jsonl").read_bytes(), (second / "trace.jsonl").read_bytes()
            )
            report = json.loads((first / "simulation.json").read_text())
            self.assertEqual(report["received"], 0)
            self.assertEqual(report["snapshot_frame_bytes"], 48)
            records = [
                json.loads(line) for line in (first / "trace.jsonl").read_text().splitlines()
            ]
            self.assertNotEqual(records[0]["phases"], records[-1]["phases"])

    def test_modes_touch_and_schema_compatibility(self):
        race, duet, repel = [Garden(1, mode=m) for m in (Mode.RACE, Mode.DUET, Mode.REPEL)]
        for garden in (race, duet, repel):
            garden.step(0.1, 0.25)
        self.assertLess(repel.phase, race.phase)
        self.assertLess(race.phase, duet.phase)
        race.touch(1, 0.5)
        self.assertEqual(race.angle, 0)
        self.assertTrue(race.touching)
        self.assertEqual(race.pulse, 1)
        self.assertEqual(Garden.from_payload(race.payload()).mode, Mode.RACE)
        self.assertEqual(Garden.from_payload(race.legacy_payload()).mode, Mode.DUET)
        bad = bytearray(race.payload())
        bad[23] = 4
        with self.assertRaises(ValueError):
            Garden.from_payload(bad)


PROFILE = {"inventory_id": "crowpanel-small", "usb_serial": "AA:BB", "flash_bytes": 16777216}


def fake_build(root):
    build = root / "build"
    output = build / "output"
    output.mkdir(parents=True)
    (output / "test.ino.bootloader.bin").write_bytes(b"boot")
    (output / "test.ino.bin").write_bytes(b"app")
    (output / "test.ino.partitions.bin").write_bytes(
        struct.pack("<HBBII16sI", 0x50AA, 0, 0, 0x10000, 0x300000, b"app0", 0)
    )
    source = build / "source"
    source.mkdir()
    (source / "test.ino").write_text("void setup() {}")
    core = root / ".circle/arduino/data/packages/esp32/hardware/esp32/2.0.14/tools/partitions"
    core.mkdir(parents=True)
    (core / "boot_app0.bin").write_bytes(b"boot-app")
    write_json(
        build / "build.json",
        {
            "board": "crowpanel-small",
            "project": {"id": "diagnostic", "version": "0.1.0", "app_id": 1},
            "toolchain": {
                "fqbn": "esp32:esp32:esp32s3:PartitionScheme=huge_app",
                "arduino_core": "esp32:esp32@2.0.14",
            },
            "vendor_revision": "a" * 40,
            "source_snapshot": "source",
            "source_sha256": {
                "test.ino": hashlib.sha256((source / "test.ino").read_bytes()).hexdigest()
            },
            "binaries_sha256": {
                str(path.relative_to(build)): hashlib.sha256(path.read_bytes()).hexdigest()
                for path in output.glob("*.bin")
            },
        },
    )
    return build


class ReleaseTests(unittest.TestCase):
    def test_c3_release_selects_c3_for_backup_and_upload(self):
        with TemporaryDirectory() as temporary:
            root = Path(temporary)
            build = fake_build(root)
            profile = {
                "inventory_id": "bike-sensor",
                "model_id": "esp32-c3-supermini",
                "chip": "esp32c3",
                "usb_serial": "AA:BB:CC:DD:EE:04",
                "flash_bytes": 4194304,
            }
            metadata = read_json(build / "build.json")
            metadata["board"] = profile["model_id"]
            write_json(build / "build.json", metadata)
            with self.assertRaisesRegex(ValueError, "different chip"):
                create(root, build, profile)
            metadata["toolchain"]["fqbn"] = "esp32:esp32:esp32c3:PartitionScheme=huge_app"
            write_json(build / "build.json", metadata)
            release = create(root, build, profile)
            self.assertEqual(plan(root, release, profile)["chip"], "esp32c3")
            with self.assertRaisesRegex(ValueError, "different board model"):
                verify(release, {**profile, "chip": "esp32s3"})

            def read_flash(_root, command, **_kwargs):
                self.assertEqual(command[command.index("--chip") + 1], "esp32c3")
                self.assertIn("read-flash", command)
                with Path(command[-1]).open("r+b") as image:
                    image.truncate(profile["flash_bytes"])

            with (
                patch("circle.operations.require_package"),
                patch("circle.operations.connected_port", return_value="/dev/c3"),
                patch("circle.operations.run", side_effect=read_flash) as backup,
                patch("circle.releases.require_package"),
                patch("circle.releases.connected_port", return_value="/dev/c3"),
                patch("circle.releases.run") as upload,
            ):
                deploy(root, release, profile)
                backup.assert_called_once()
                command = upload.call_args.args[1]
                self.assertEqual(command[command.index("--chip") + 1], "esp32c3")
                self.assertIn("write-flash", command)

    def test_history_only_advances_on_success_and_rollback_skips_repeated_release(self):
        with TemporaryDirectory() as temporary:
            root = Path(temporary)
            build = fake_build(root)
            first = create(root, build, PROFILE)
            metadata = json.loads((build / "build.json").read_text())
            metadata["project"]["version"] = "0.2.0"
            write_json(build / "build.json", metadata)
            second = create(root, build, PROFILE)
            ledger = root / ".circle/devices/AA-BB.json"
            with (
                patch("circle.releases.require_package"),
                patch("circle.releases._backup", return_value=root / "recovery"),
                patch("circle.releases.connected_port", return_value="/dev/mock"),
                patch("circle.releases.run") as uploader,
            ):
                deploy(root, first, PROFILE)
                uploader.side_effect = RuntimeError("upload failed")
                with self.assertRaises(RuntimeError):
                    deploy(root, second, PROFILE)
                self.assertEqual(len(json.loads(ledger.read_text())["history"]), 1)
                uploader.side_effect = None
                deploy(root, second, PROFILE)
                deploy(root, second, PROFILE)
                self.assertEqual(previous(root, PROFILE), first)
                rollback(root, PROFILE)
                self.assertEqual(
                    json.loads(ledger.read_text())["history"][-1]["release_id"], first.name
                )

    def test_content_addressed_releases_survive_current_toolchain_changes(self):
        with TemporaryDirectory() as temporary:
            root = Path(temporary)
            build = fake_build(root)
            first = create(root, build, PROFILE)
            self.assertEqual(create(root, build, PROFILE), first)
            write_json(root / "toolchain.json", {"arduino_core": "a different future toolchain"})
            self.assertEqual(verify(first, PROFILE)["project"]["id"], "diagnostic")
            with self.assertRaises(ValueError):
                verify(first, {**PROFILE, "inventory_id": "crowpanel-large"})
            (first / "app.bin").write_bytes(b"modified")
            with self.assertRaises(ValueError):
                verify(first, PROFILE)

    def test_release_upload_is_blocked_if_backup_fails(self):
        with TemporaryDirectory() as temporary:
            root = Path(temporary)
            release = create(root, fake_build(root), PROFILE)
            with (
                patch("circle.releases.require_package"),
                patch("circle.releases._backup", side_effect=RuntimeError("backup failed")),
                patch("circle.releases.run") as uploader,
            ):
                with self.assertRaisesRegex(RuntimeError, "backup failed"):
                    deploy(root, release, PROFILE)
                uploader.assert_not_called()
