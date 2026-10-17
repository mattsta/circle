import hashlib
import json
import subprocess
import unittest
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch

from circle.discovery import Device
from circle.operations import device_lock, flash, validate_build
from circle.toolchain import executable, install, require_core
from circle.vendor import pin_sources, sync_sources, verified_checkout
from circle.workspace import connected_port, write_json

PROFILE = {"inventory_id": "crowpanel-small", "usb_serial": "AA:BB", "flash_bytes": 16777216}


def make_build(root):
    artifact = root / "build"
    image = artifact / "output" / "demo.ino.bin"
    image.parent.mkdir(parents=True)
    image.write_bytes(b"firmware")
    record = {
        "board": "crowpanel-small",
        "toolchain": {"version": "test"},
        "binaries_sha256": {"output/demo.ino.bin": hashlib.sha256(image.read_bytes()).hexdigest()},
    }
    write_json(artifact / "build.json", record)
    write_json(root / "toolchain.json", record["toolchain"])
    return artifact


class DeviceWorkflowTests(unittest.TestCase):
    def test_port_is_resolved_from_serial_after_reconnection(self):
        attached = [Device("/dev/cu.new-port", "ESP", 0x303A, 0x1001, "AA:BB")]
        with patch("circle.discovery.discover", return_value=attached):
            self.assertEqual(connected_port(PROFILE), "/dev/cu.new-port")
        with patch("circle.discovery.discover", return_value=[]):
            with self.assertRaises(RuntimeError):
                connected_port(PROFILE)

    def test_wrong_model_and_changed_image_are_rejected(self):
        with TemporaryDirectory() as temporary:
            artifact = make_build(Path(temporary))
            validate_build(artifact, PROFILE)
            with self.assertRaises(ValueError):
                validate_build(artifact, {"inventory_id": "crowpanel-large"})
            (artifact / "output" / "demo.ino.bin").write_bytes(b"modified")
            with self.assertRaises(ValueError):
                validate_build(artifact, PROFILE)

    def test_manifest_cannot_reference_an_external_image(self):
        with TemporaryDirectory() as temporary:
            root = Path(temporary)
            artifact = make_build(root)
            record = json.loads((artifact / "build.json").read_text())
            record["binaries_sha256"] = {"../../outside.bin": "0" * 64}
            write_json(artifact / "build.json", record)
            with self.assertRaises(ValueError):
                validate_build(artifact, PROFILE)

    def test_upload_does_not_start_when_backup_fails(self):
        with TemporaryDirectory() as temporary:
            root = Path(temporary)
            artifact = make_build(root)
            with (
                patch("circle.operations.require_core"),
                patch("circle.operations._backup", side_effect=RuntimeError("read failed")),
                patch("circle.operations.run") as uploader,
            ):
                with self.assertRaisesRegex(RuntimeError, "read failed"):
                    flash(root, PROFILE, artifact)
                uploader.assert_not_called()

    def test_device_lock_excludes_a_second_operator(self):
        with TemporaryDirectory() as temporary:
            root = Path(temporary)
            with device_lock(root, PROFILE):
                with self.assertRaises(RuntimeError):
                    with device_lock(root, PROFILE):
                        self.fail("Second operation entered a held lock")
            with device_lock(root, PROFILE):
                pass


class VendorWorkflowTests(unittest.TestCase):
    def test_pinned_arduino_core_json_contract(self):
        with TemporaryDirectory() as temporary:
            root = Path(temporary)
            write_json(root / "toolchain.json", {"arduino_core": "esp32:esp32@2.0.14"})
            # Arduino CLI 1.5 uses installed_version, rather than the old installed key.
            result = json.dumps(
                {"platforms": [{"id": "esp32:esp32", "installed_version": "2.0.14"}]}
            )
            with (
                patch("circle.toolchain.arduino", return_value=["arduino-cli"]),
                patch("circle.toolchain.run", return_value=result),
            ):
                require_core(root)
            result = json.dumps(
                {"platforms": [{"id": "esp32:esp32", "installed_version": "3.0.0"}]}
            )
            with (
                patch("circle.toolchain.arduino", return_value=["arduino-cli"]),
                patch("circle.toolchain.run", return_value=result),
            ):
                with self.assertRaises(RuntimeError):
                    require_core(root)

    def test_missing_pin_and_explicit_upgrade(self):
        with TemporaryDirectory() as temporary:
            root = Path(temporary)
            write_json(
                root / "vendor-sources.json",
                {
                    "sources": [
                        {
                            "id": "board",
                            "url": "https://example.invalid/vendor.git",
                            "ref": "refs/heads/master",
                            "revision": None,
                        }
                    ]
                },
            )
            with patch(
                "circle.vendor.run", return_value="a" * 40 + "\trefs/heads/master\n"
            ) as remote:
                self.assertEqual(pin_sources(root)[0]["revision"], "a" * 40)
                pin_sources(root)
                self.assertEqual(remote.call_count, 1)
                pin_sources(root, update=True)
                self.assertEqual(remote.call_count, 2)

    def test_checkout_is_repeatable_and_local_edits_are_preserved(self):
        # Real local git repositories exercise fetch, detached checkout, and dirty checks.
        with TemporaryDirectory() as temporary:
            root = Path(temporary)
            upstream = root / "upstream"
            upstream.mkdir()

            def git(*args):
                return subprocess.check_output(
                    ["git", *args], cwd=upstream, stderr=subprocess.DEVNULL, text=True
                ).strip()

            git("init")
            (upstream / "demo.txt").write_text("original")
            git("add", "demo.txt")
            git(
                "-c",
                "user.name=Test",
                "-c",
                "user.email=test@example.invalid",
                "commit",
                "-m",
                "initial",
            )
            source = {"id": "board", "url": str(upstream), "revision": git("rev-parse", "HEAD")}
            write_json(root / "vendor-sources.json", {"sources": [source]})
            sync_sources(root)
            sync_sources(root)
            checkout = verified_checkout(root, source)
            (checkout / "demo.txt").write_text("my changes")
            with self.assertRaisesRegex(RuntimeError, "Refusing"):
                sync_sources(root)
            self.assertEqual((checkout / "demo.txt").read_text(), "my changes")

    def test_corrupt_tool_download_is_not_installed(self):
        with TemporaryDirectory() as temporary:
            root = Path(temporary)
            write_json(
                root / "toolchain.json",
                {
                    "arduino_cli_version": "1.5.1",
                    "arduino_cli_archive_sha256": {"macOS_ARM64": "0" * 64},
                },
            )
            with (
                patch("circle.toolchain.platform.system", return_value="Darwin"),
                patch("circle.toolchain.platform.machine", return_value="arm64"),
                patch("circle.toolchain.download", return_value=b"corrupt archive"),
            ):
                with self.assertRaisesRegex(RuntimeError, "checksum mismatch"):
                    install(root)
            self.assertFalse(executable(root).exists())
