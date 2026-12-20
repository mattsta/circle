"""Workspace discovery and local process artifacts; no global tool state."""

import json
import os
import re
import subprocess
from datetime import datetime, timezone
from pathlib import Path
from uuid import uuid4

DEVICE_NAME = re.compile(r"[a-z][a-z0-9-]*")
USB_SERIAL = re.compile(r"(?:[0-9A-F]{2}:){5}[0-9A-F]{2}")


def project_root(start: Path | None = None) -> Path:
    current = (start or Path.cwd()).resolve()
    for path in (current, *current.parents):
        if (path / "config" / "boards.json").is_file() and (path / "toolchain.json").is_file():
            return path
    raise RuntimeError("Run circle from this project's directory, or pass --project PATH.")


def read_json(path: Path) -> dict:
    return json.loads(path.read_text())


def write_json(path: Path, value: dict) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(f".{path.name}.{uuid4().hex}.tmp")
    temporary.write_text(json.dumps(value, indent=2) + "\n")
    temporary.replace(path)


def new_run(root: Path, operation: str) -> Path:
    stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    path = root / ".circle" / "runs" / f"{stamp}-{operation}-{uuid4().hex[:8]}"
    path.mkdir(parents=True)
    return path


def run(root: Path, command: list[str], *, cwd: Path | None = None, timeout: int = 600) -> str:
    """Log a tool invocation and return stdout; no shell interpretation."""
    artifact = new_run(root, "tool")
    record = {"argv": command, "cwd": str(cwd or root), "status": "running"}
    write_json(artifact / "command.json", record)
    env = os.environ.copy()
    env["UV_CACHE_DIR"] = str(root / ".circle" / "cache" / "uv")
    env["GIT_TERMINAL_PROMPT"] = "0"
    env["ARDUINO_BUILD_CACHE_PATH"] = str(root / ".circle" / "cache" / "arduino-build")
    try:
        with (
            (artifact / "stdout.log").open("w") as stdout,
            (artifact / "stderr.log").open("w") as stderr,
        ):
            result = subprocess.run(
                command,
                cwd=cwd or root,
                env=env,
                stdout=stdout,
                stderr=stderr,
                text=True,
                timeout=timeout,
                check=False,
            )
    except (OSError, subprocess.SubprocessError) as exc:
        record.update(status="failed", error=str(exc))
        write_json(artifact / "command.json", record)
        raise
    output = (artifact / "stdout.log").read_text()
    errors = (artifact / "stderr.log").read_text()
    record.update(status="ok" if result.returncode == 0 else "failed", returncode=result.returncode)
    write_json(artifact / "command.json", record)
    if result.returncode:
        detail = (errors or output)[-1500:].strip()
        raise RuntimeError(f"Command failed ({result.returncode}). Logs: {artifact}\n{detail}")
    return output


def board(root: Path, name: str) -> dict:
    board_id = board_aliases(root).get(name, name)
    for item in local_inventory(root)["artifacts"]:
        if item["inventory_id"] == board_id:
            return model_profile(root, item["model_id"]) | item
    raise ValueError(f"No registered device named {name}. Run 'uv run circle inventory add' first.")


def board_config(root: Path) -> dict:
    config = read_json(root / "config" / "boards.json")
    if config.get("schema_version") != 1:
        raise ValueError("Unsupported board configuration schema")
    return config


def board_aliases(root: Path) -> dict:
    return board_config(root)["aliases"]


def board_profiles(root: Path) -> dict:
    return board_config(root)["models"]


def model_profile(root: Path, name: str) -> dict:
    config = board_config(root)
    model = config["aliases"].get(name, name)
    if model not in config["models"]:
        raise ValueError(f"Unknown board model: {name}")
    return config["models"][model] | {"inventory_id": model, "model_id": model}


def inventory_path(root: Path) -> Path:
    return root / ".circle" / "private" / "devices.json"


def local_inventory(root: Path) -> dict:
    path = inventory_path(root)
    if not path.exists():
        return {"schema_version": 1, "artifacts": []}
    data = read_json(path)
    if data.get("schema_version") != 1 or not isinstance(data.get("artifacts"), list):
        raise ValueError("Unsupported local device inventory schema")
    names, serials = set(), set()
    for item in data["artifacts"]:
        if (
            not isinstance(item, dict)
            or set(item) != {"inventory_id", "model_id", "usb_serial"}
            or any(not isinstance(value, str) or not value for value in item.values())
            or not DEVICE_NAME.fullmatch(item["inventory_id"])
            or not DEVICE_NAME.fullmatch(item["model_id"])
            or not USB_SERIAL.fullmatch(item["usb_serial"])
            or item["inventory_id"] in names
            or item["usb_serial"] in serials
        ):
            raise ValueError("Invalid or duplicate entry in local device inventory")
        names.add(item["inventory_id"])
        serials.add(item["usb_serial"])
    return data


def build_board(root: Path, name: str) -> dict:
    config = board_config(root)
    if name in config["aliases"] or name in config["models"]:
        return model_profile(root, name)
    return model_profile(root, hardware_model(board(root, name)))


def hardware_model(profile: dict) -> str:
    """Separate an individual asset's identity from its reusable board support profile."""
    return profile.get("model_id", profile["inventory_id"])


def hardware_chip(profile: dict) -> str:
    return profile.get("chip", "esp32s3")


def connected_port(profile: dict) -> str:
    from circle.discovery import discover

    matches = [
        device
        for device in discover()
        if device.serial and device.serial.upper() == profile["usb_serial"]
    ]
    if len(matches) != 1:
        raise RuntimeError(
            f"Expected one connected {profile['inventory_id']} with serial "
            f"{profile['usb_serial']}; found {len(matches)}."
        )
    return matches[0].port
