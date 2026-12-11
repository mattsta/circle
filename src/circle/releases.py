"""Content-addressed firmware releases independent of the current build toolchain."""

import hashlib
import json
import shutil
import struct
import time
from pathlib import Path
from tempfile import TemporaryDirectory

from circle.operations import _backup, device_lock, require_package, validate_build
from circle.workspace import (
    connected_port,
    hardware_chip,
    hardware_model,
    new_run,
    read_json,
    run,
    write_json,
)


def digest(record: dict) -> str:
    return hashlib.sha256(
        json.dumps(record, sort_keys=True, separators=(",", ":")).encode()
    ).hexdigest()


def create(root: Path, artifact: Path, profile: dict) -> Path:
    root = root.resolve()
    artifact = artifact.resolve()
    build = validate_build(artifact, profile)
    project = build.get("project")
    if not project:
        raise ValueError("Release builds need project metadata. Use uv run circle project build.")
    fqbn = build["toolchain"]["fqbn"]
    chip = hardware_chip(profile)
    if not fqbn.startswith(f"esp32:esp32:{chip}:"):
        raise ValueError("Build toolchain targets a different chip")
    if "PartitionScheme=huge_app" not in fqbn:
        raise ValueError("Release packaging currently supports the validated huge_app layout only.")
    output = artifact / "output"

    def one(pattern: str) -> Path:
        files = list(output.glob(pattern))
        if len(files) != 1:
            raise ValueError(f"Expected exactly one {pattern} in build output")
        return files[0]

    boot = one("*.ino.bootloader.bin")
    partitions = one("*.ino.partitions.bin")
    app = one("*.ino.bin")
    app_size = None
    data = partitions.read_bytes()
    for offset in range(0, len(data) - 31, 32):
        magic, kind, subtype, start, size, label, flags = struct.unpack_from(
            "<HBBII16sI", data, offset
        )
        if magic == 0x50AA and kind == 0 and start == 0x10000:
            app_size = size
            break
    if app_size is None or app.stat().st_size > app_size:
        raise ValueError("App image does not fit the expected partition at 0x10000")
    core, version = build["toolchain"]["arduino_core"].split("@")
    if core != "esp32:esp32" or "/" in version or ".." in version:
        raise ValueError("Unsupported firmware core")
    boot_app = (
        root
        / ".circle"
        / "arduino"
        / "data"
        / "packages"
        / "esp32"
        / "hardware"
        / "esp32"
        / version
        / "tools"
        / "partitions"
        / "boot_app0.bin"
    )
    images = [
        (0, "bootloader.bin", boot),
        (0x8000, "partitions.bin", partitions),
        (0xE000, "boot_app0.bin", boot_app),
        (0x10000, "app.bin", app),
    ]
    segments = [
        {
            "offset": offset,
            "file": name,
            "bytes": path.stat().st_size,
            "sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
        }
        for offset, name, path in images
    ]
    for index, segment in enumerate(segments):
        limit = segments[index + 1]["offset"] if index + 1 < len(segments) else 0x10000 + app_size
        if segment["offset"] + segment["bytes"] > min(limit, profile["flash_bytes"]):
            raise ValueError("Release flash segments overlap or exceed device capacity")
    record = {
        "schema_version": 1,
        "project": project,
        "board": hardware_model(profile),
        "chip": chip,
        "flash_bytes": profile["flash_bytes"],
        "toolchain": build["toolchain"],
        "vendor_revision": build["vendor_revision"],
        "source_sha256": build["source_sha256"],
        "runtime_sha256": build.get("runtime_sha256", {}),
        "segments": segments,
        "state_compatibility": "No state migration implemented; applications must namespace persisted state by app/schema",
        "health": "Not hardware-qualified by packaging",
    }
    release_id = digest(record)
    record["release_id"] = release_id
    directory = root / ".circle" / "releases"
    directory.mkdir(parents=True, exist_ok=True)
    destination = directory / release_id
    if not destination.exists():
        with TemporaryDirectory(prefix=".stage-", dir=directory) as temporary:
            stage = Path(temporary) / "release"
            stage.mkdir()
            for _, name, path in images:
                shutil.copyfile(path, stage / name)
            source = (artifact / build["source_snapshot"]).resolve()
            if not source.is_relative_to(artifact):
                raise ValueError("Source snapshot escapes build")
            for name, expected in build["source_sha256"].items():
                path = (source / name).resolve()
                if (
                    not path.is_relative_to(source)
                    or hashlib.sha256(path.read_bytes()).hexdigest() != expected
                ):
                    raise ValueError("Source snapshot changed after compilation")
            shutil.copytree(source, stage / "source")
            if build.get("runtime_sha256"):
                runtime = artifact / "runtime_libraries"
                for name, expected in build["runtime_sha256"].items():
                    path = (runtime / name).resolve()
                    if (
                        not path.is_relative_to(runtime.resolve())
                        or hashlib.sha256(path.read_bytes()).hexdigest() != expected
                    ):
                        raise ValueError("Runtime snapshot changed after compilation")
                shutil.copytree(runtime, stage / "runtime_libraries")
            write_json(stage / "release.json", record)
            stage.rename(destination)
    verify(destination, profile)
    return destination


def verify(directory: Path, profile: dict) -> dict:
    directory = directory.resolve()
    record = read_json(directory / "release.json")
    unsigned = {key: value for key, value in record.items() if key != "release_id"}
    if record["release_id"] != digest(unsigned):
        raise ValueError("Release metadata differs from its content ID")
    if record["schema_version"] != 1 or record["chip"] not in ("esp32s3", "esp32c3"):
        raise ValueError("Unsupported release format or chip")
    if (
        record["board"] != hardware_model(profile)
        or record["chip"] != hardware_chip(profile)
        or record["flash_bytes"] != profile["flash_bytes"]
    ):
        raise ValueError("Release targets a different board model")
    end = 0
    if not record["segments"]:
        raise ValueError("Empty release")
    for segment in record["segments"]:
        path = (directory / segment["file"]).resolve()
        if not path.is_relative_to(directory):
            raise ValueError("Release file escapes its directory")
        data = path.read_bytes()
        if len(data) != segment["bytes"] or hashlib.sha256(data).hexdigest() != segment["sha256"]:
            raise ValueError(f"Release image changed: {segment['file']}")
        if segment["offset"] < end or not data:
            raise ValueError("Invalid or overlapping release segments")
        end = segment["offset"] + len(data)
        if end > profile["flash_bytes"]:
            raise ValueError("Release exceeds device flash")
    return record


def plan(root: Path, directory: Path, profile: dict) -> dict:
    record = verify(directory, profile)
    return {
        "release_id": record["release_id"],
        "project": record["project"]["id"],
        "version": record["project"]["version"],
        "board": profile["inventory_id"],
        "chip": record["chip"],
        "usb_serial": profile["usb_serial"],
        "segments": record["segments"],
        "backup_before_write": True,
        "requires_build_toolchain": False,
        "health_status": "Upload verification does not establish application health",
    }


def deploy(
    root: Path, directory: Path, profile: dict, *, expected_current: str | None = None
) -> Path:
    root = root.resolve()
    directory = directory.resolve()
    record = verify(directory, profile)
    require_package("esptool", "5.5.0")
    ledger = root / ".circle" / "devices" / (profile["usb_serial"].replace(":", "-") + ".json")
    with device_lock(root, profile):
        state = (
            read_json(ledger)
            if ledger.exists()
            else {"usb_serial": profile["usb_serial"], "history": []}
        )
        if expected_current is not None and (
            not state["history"] or state["history"][-1]["release_id"] != expected_current
        ):
            raise ValueError("Deployment history changed while preparing rollback; plan it again")
        recovery = _backup(root, profile)
        deadline = time.monotonic() + 15
        while True:
            try:
                port = connected_port(profile)
                break
            except RuntimeError:
                if time.monotonic() >= deadline:
                    raise
                time.sleep(0.25)
        verify(directory, profile)
        artifact = new_run(root, "release-deploy")
        receipt = {
            "release_id": record["release_id"],
            "board": profile["inventory_id"],
            "usb_serial": profile["usb_serial"],
            "project": record["project"]["id"],
            "backup": str(recovery),
            "status": "writing",
        }
        write_json(artifact / "deploy.json", receipt)
        command = [
            "uv",
            "run",
            "esptool",
            "--chip",
            record["chip"],
            "--port",
            port,
            "--baud",
            "460800",
            "write-flash",
        ]
        for segment in record["segments"]:
            command.extend([hex(segment["offset"]), str(directory / segment["file"])])
        try:
            run(root, command, timeout=600)
            receipt["status"] = "uploader-verified; application health unconfirmed"
        except BaseException:
            receipt["status"] = "failed or interrupted; recovery backup retained"
            raise
        finally:
            write_json(artifact / "deploy.json", receipt)
        state["history"].append(
            {
                "release_id": record["release_id"],
                "directory": str(directory.relative_to(root))
                if directory.is_relative_to(root)
                else str(directory),
                "receipt": str((artifact / "deploy.json").relative_to(root)),
            }
        )
        write_json(ledger, state)
    return artifact


def previous(root: Path, profile: dict) -> Path:
    root = root.resolve()
    ledger = root / ".circle" / "devices" / (profile["usb_serial"].replace(":", "-") + ".json")
    history = read_json(ledger)["history"] if ledger.exists() else []
    if len(history) < 2:
        raise ValueError("No previous deployed release recorded for this device")
    for item in reversed(history[:-1]):
        if item["release_id"] != history[-1]["release_id"]:
            path = Path(item["directory"])
            if not path.is_absolute():
                path = root / path
            verify(path, profile)
            return path
    raise ValueError("No previous distinct release recorded for this device")


def rollback(root: Path, profile: dict) -> Path:
    ledger = root / ".circle" / "devices" / (profile["usb_serial"].replace(":", "-") + ".json")
    current = read_json(ledger)["history"][-1]["release_id"] if ledger.exists() else None
    target = previous(root, profile)
    return deploy(root, target, profile, expected_current=current)
