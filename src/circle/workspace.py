"""Workspace discovery and local process artifacts; no global tool state."""

import json
import os
import subprocess
from datetime import datetime, timezone
from pathlib import Path
from uuid import uuid4


def project_root(start: Path | None = None) -> Path:
    current = (start or Path.cwd()).resolve()
    for path in (current, *current.parents):
        if (path / "config/boards-legacy.json").is_file() and (path / "toolchain.json").is_file():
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
    aliases = {"small": "crowpanel-small", "large": "crowpanel-large"}
    board_id = aliases.get(name, name)
    for item in read_json(legacy_inventory_path(root))["artifacts"]:
        if item["inventory_id"] == board_id:
            return item
    raise ValueError(f"Unknown board: {name}. Use an inventory ID, small, or large.")


def board_profiles(root: Path) -> dict:
    toolchain = root / "toolchain.json"
    return read_json(toolchain).get("board_profiles", {}) if toolchain.is_file() else {}


def build_board(root: Path, name: str) -> dict:
    models = board_profiles(root)
    if name in models:
        return {
            "inventory_id": name,
            **{key: value for key, value in models[name].items() if key != "fqbn"},
        }
    return board(root, name)


def hardware_model(profile: dict) -> str:
    """Separate an individual asset's identity from its reusable board support profile."""
    return profile.get("model_id", profile["inventory_id"])


def hardware_chip(profile: dict) -> str:
    return profile.get("chip", "esp32s3")


def connected_port(profile: dict) -> str:
    from circle.discovery import discover

    matches = [device for device in discover() if device.serial == profile["usb_serial"]]
    if len(matches) != 1:
        raise RuntimeError(
            f"Expected one connected {profile['inventory_id']} with serial "
            f"{profile['usb_serial']}; found {len(matches)}."
        )
    return matches[0].port


def legacy_inventory_path(root: Path) -> Path:
    local = root / ".circle" / "private" / "legacy-devices.json"
    return local if local.is_file() else root / "config" / "boards-legacy.json"
