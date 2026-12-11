"""Versioned project identities, board targets, and independent build artifacts."""

import re
from pathlib import Path

from circle.toolchain import build
from circle.workspace import build_board, hardware_model, read_json, write_json


def projects(root: Path) -> list[dict]:
    entries = read_json(root / "projects" / "catalog.json")["projects"]
    identifiers, applications = set(), set()
    for item in entries:
        if not re.fullmatch(r"[a-z][a-z0-9-]*", item["id"]):
            raise ValueError("Invalid project identifier")
        if item["id"] in identifiers or item["app_id"] in applications:
            raise ValueError("Project IDs and wire application IDs must be unique")
        if not 1 <= item["app_id"] <= 65535:
            raise ValueError("Application ID is outside the wire range")
        identifiers.add(item["id"])
        applications.add(item["app_id"])
        for sketch in item["sketches"].values():
            if not (root / sketch).resolve().is_relative_to(root.resolve()):
                raise ValueError("Project sketch escapes the workspace")
    return sorted(entries, key=lambda item: item["priority"])


def project(root: Path, name: str) -> dict:
    for item in projects(root):
        if item["id"] == name:
            return item
    raise ValueError(f"Unknown project: {name}")


def build_project(root: Path, name: str, target: str) -> Path:
    item = project(root, name)
    profile = build_board(root, target)
    model = hardware_model(profile)
    kind = {"crowpanel-small": "small", "crowpanel-large": "large"}.get(model, model)
    if kind not in item["sketches"]:
        raise ValueError(f"{name} has no {target} firmware implementation yet ({item['status']}).")
    artifact = build(root, profile, root / item["sketches"][kind])
    record = read_json(artifact / "build.json")
    record["project"] = item
    write_json(artifact / "build.json", record)
    return artifact
