"""Serial capture, recovery backups, and uploads selected by board identity."""

import fcntl
import hashlib
import time
from contextlib import contextmanager
from importlib import metadata
from pathlib import Path

from circle.toolchain import arduino, build_settings, require_core
from circle.workspace import connected_port, hardware_chip, new_run, read_json, run, write_json


@contextmanager
def device_lock(root: Path, profile: dict):
    directory = root / ".circle" / "locks"
    directory.mkdir(parents=True, exist_ok=True)
    filename = profile["usb_serial"].replace(":", "-") + ".lock"
    with (directory / filename).open("a") as handle:
        try:
            fcntl.flock(handle, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            raise RuntimeError(
                f"Another circle operation is using {profile['inventory_id']}."
            ) from None
        try:
            yield
        finally:
            fcntl.flock(handle, fcntl.LOCK_UN)


def require_package(name: str, expected: str) -> None:
    try:
        actual = metadata.version(name)
    except metadata.PackageNotFoundError:
        actual = "missing"
    if actual != expected:
        raise RuntimeError(f"Need {name}=={expected} (found {actual}); run uv run circle setup.")


def _backup(root: Path, profile: dict) -> Path:
    require_package("esptool", "5.5.0")
    port = connected_port(profile)
    artifact = new_run(root, f"backup-{profile['inventory_id']}")
    artifact.chmod(0o700)
    image = artifact / "flash.bin"
    # Create a private file before esptool opens it for writing.
    image.touch(mode=0o600)
    run(
        root,
        [
            "uv",
            "run",
            "esptool",
            "--chip",
            hardware_chip(profile),
            "--port",
            port,
            "--baud",
            "460800",
            "read-flash",
            "0",
            "ALL",
            str(image),
        ],
        timeout=1800,
    )
    expected_size = profile["flash_bytes"]
    if image.stat().st_size != expected_size:
        raise RuntimeError(
            f"Backup size differs from the documented {expected_size} bytes: {image}"
        )
    write_json(
        artifact / "backup.json",
        {
            "board": profile["inventory_id"],
            "usb_serial": profile["usb_serial"],
            "port": port,
            "bytes": image.stat().st_size,
            "sha256": hashlib.sha256(image.read_bytes()).hexdigest(),
            "restore_offset": "0x0",
            "image": "flash.bin",
            "status": "full read completed and file hashed; restore has not been tested",
        },
    )
    return artifact


def backup(root: Path, profile: dict) -> Path:
    with device_lock(root, profile):
        return _backup(root, profile)


def monitor(root: Path, profile: dict, seconds: float = 10) -> Path:
    if not 0 < seconds <= 3600:
        raise ValueError("Capture duration must be greater than zero and at most 3600 seconds.")
    require_package("pyserial", "3.5")
    import serial

    with device_lock(root, profile):
        port = connected_port(profile)
        artifact = new_run(root, f"monitor-{profile['inventory_id']}")
        artifact.chmod(0o700)
        stream = serial.Serial(port=None, baudrate=115200, timeout=0.2, exclusive=True)
        stream.dtr = False
        stream.rts = False
        stream.port = port
        count = 0
        record = {
            "board": profile["inventory_id"],
            "usb_serial": profile["usb_serial"],
            "port": port,
            "requested_seconds": seconds,
            "status": "capturing",
        }
        write_json(artifact / "capture.json", record)
        try:
            stream.open()
            with (artifact / "serial.bin").open("wb") as output:
                deadline = time.monotonic() + seconds
                while time.monotonic() < deadline:
                    chunk = stream.read(4096)
                    output.write(chunk)
                    count += len(chunk)
            record["status"] = "completed"
        except BaseException:
            record["status"] = "interrupted or failed"
            raise
        finally:
            stream.close()
            record["bytes"] = count
            write_json(artifact / "capture.json", record)
    return artifact


def validate_build(artifact: Path, profile: dict) -> dict:
    record = read_json(artifact / "build.json")
    from circle.workspace import hardware_model

    if record["board"] != hardware_model(profile):
        raise ValueError("Build belongs to a different board model; refusing upload.")
    files = record.get("binaries_sha256", {})
    if not files:
        raise ValueError("Build contains no recorded firmware binaries.")
    for name, expected in files.items():
        path = (artifact / name).resolve()
        if not path.is_relative_to(artifact.resolve()):
            raise ValueError("Build manifest contains a path outside the build artifact.")
        if hashlib.sha256(path.read_bytes()).hexdigest() != expected:
            raise ValueError(f"Build binary changed after compilation: {name}")
    actual = {str(path.relative_to(artifact)) for path in artifact.rglob("*.bin")}
    if actual != set(files):
        raise ValueError("Build binary set changed after compilation.")
    if not (artifact / "output").is_dir():
        raise ValueError("Build output directory is missing.")
    return record


def flash(root: Path, profile: dict, artifact: Path) -> Path:
    """Upload a matching build, retaining a full device backup before each write."""
    artifact = artifact.resolve()
    record = validate_build(artifact, profile)
    if record["toolchain"] != build_settings(root, profile):
        raise ValueError("Build toolchain differs from current pin; rebuild before upload.")
    require_core(root)
    with device_lock(root, profile):
        recovery = _backup(root, profile)
        # USB can briefly disappear when the backup tool resets the chip.
        deadline = time.monotonic() + 15
        while True:
            try:
                port = connected_port(profile)
                break
            except RuntimeError:
                if time.monotonic() >= deadline:
                    raise
                time.sleep(0.25)
        # Recheck binaries after backup, immediately before upload.
        validate_build(artifact, profile)
        result = new_run(root, f"flash-{profile['inventory_id']}")
        receipt = {
            "board": profile["inventory_id"],
            "usb_serial": profile["usb_serial"],
            "port": port,
            "build": str(artifact),
            "backup": str(recovery),
            "status": "uploading",
        }
        write_json(result / "flash.json", receipt)
        try:
            run(
                root,
                arduino(
                    root,
                    "upload",
                    "--fqbn",
                    record["toolchain"]["fqbn"],
                    "--port",
                    port,
                    "--input-dir",
                    str(artifact / "output"),
                    "--verify",
                    "--upload-property",
                    "tools.esptool_py.upload.pattern=uv run esptool {upload.pattern_args}",
                    "--upload-property",
                    "tools.esptool_py.upload.pattern.linux=uv run esptool {upload.pattern_args}",
                ),
                timeout=600,
            )
            receipt["status"] = "uploader succeeded; visual behavior needs device observation"
        except BaseException:
            receipt["status"] = "upload failed or interrupted; backup retained"
            raise
        finally:
            write_json(result / "flash.json", receipt)
    return result
