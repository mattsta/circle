"""Immutable upstream pins and disposable, unmodified local checkouts."""

import re
from pathlib import Path
from tempfile import TemporaryDirectory

from circle.workspace import read_json, run, write_json


def sources(root: Path) -> list[dict]:
    return read_json(root / "vendor-sources.json")["sources"]


def pin_sources(root: Path, *, update: bool = False) -> list[dict]:
    """Resolve initial pins; update existing ones only on an explicit --update."""
    path = root / "vendor-sources.json"
    manifest = read_json(path)
    for source in manifest["sources"]:
        if source["revision"] and not update:
            continue
        output = run(root, ["git", "ls-remote", source["url"], source["ref"]], timeout=60)
        entries = [line.split() for line in output.splitlines() if line.strip()]
        if len(entries) != 1 or not re.fullmatch(r"[0-9a-f]{40}", entries[0][0]):
            raise RuntimeError(f"Cannot resolve a unique commit for {source['id']}")
        source["revision"] = entries[0][0]
        source["revision_note"] = (
            "Resolved using git ls-remote; checkout must match this exact commit"
        )
    write_json(path, manifest)
    return manifest["sources"]


def verified_checkout(root: Path, source: dict) -> Path:
    revision = source.get("revision")
    if not isinstance(revision, str) or not re.fullmatch(r"[0-9a-f]{40}", revision):
        raise RuntimeError(f"{source['id']} is not pinned. Run circle vendor lock first.")
    path = root / ".circle" / "vendor" / source["id"]
    if not (path / ".git").is_dir():
        raise RuntimeError(f"Missing checkout for {source['id']}. Run circle vendor sync.")
    head = run(root, ["git", "rev-parse", "HEAD"], cwd=path).strip()
    dirty = run(root, ["git", "status", "--porcelain", "--untracked-files=all"], cwd=path)
    if head != revision or dirty.strip():
        raise RuntimeError(f"Vendor checkout {path} differs from its pin or contains local edits.")
    return path


def sync_sources(root: Path) -> list[str]:
    # Validate all pins before creating any checkout.
    manifest = sources(root)
    for source in manifest:
        if not re.fullmatch(r"[0-9a-f]{40}", source.get("revision") or ""):
            raise RuntimeError(f"{source['id']} is not pinned. Run circle vendor lock first.")
    paths = []
    for source in manifest:
        path = root / ".circle" / "vendor" / source["id"]
        path.parent.mkdir(parents=True, exist_ok=True)
        if path.exists():
            dirty = run(root, ["git", "status", "--porcelain", "--untracked-files=all"], cwd=path)
            origin = run(root, ["git", "remote", "get-url", "origin"], cwd=path).strip()
            if dirty.strip() or origin != source["url"]:
                raise RuntimeError(f"Refusing to change edited or unexpected checkout: {path}")
            if run(root, ["git", "rev-parse", "HEAD"], cwd=path).strip() == source["revision"]:
                paths.append(str(path))
                continue
            run(root, ["git", "fetch", "--depth", "1", "origin", source["revision"]], cwd=path)
            run(root, ["git", "checkout", "--detach", source["revision"]], cwd=path)
        else:
            # Publish only complete checkouts, so interrupted downloads are retryable.
            with TemporaryDirectory(prefix=f".{source['id']}-", dir=path.parent) as temporary:
                staging = Path(temporary) / "checkout"
                run(root, ["git", "init", str(staging)])
                run(root, ["git", "remote", "add", "origin", source["url"]], cwd=staging)
                run(
                    root,
                    ["git", "fetch", "--depth", "1", "origin", source["revision"]],
                    cwd=staging,
                )
                run(root, ["git", "checkout", "--detach", source["revision"]], cwd=staging)
                staging.rename(path)
        verified_checkout(root, source)
        paths.append(str(path))
    return paths


def inspect_sources(root: Path) -> dict:
    """Inventory the actual pinned library versions and license evidence."""
    bundles = []
    for source in sources(root):
        path = verified_checkout(root, source)
        libraries = path / source["library_path"]
        if not libraries.is_dir():
            raise RuntimeError(f"Missing bundled libraries: {libraries}")
        components = []
        for properties in sorted(libraries.glob("*/library.properties")):
            fields = {}
            for line in properties.read_text(errors="replace").splitlines():
                if "=" in line and not line.lstrip().startswith("#"):
                    key, value = line.split("=", 1)
                    fields[key.strip()] = value.strip()
            notices = [
                str(item.relative_to(path))
                for item in properties.parent.iterdir()
                if item.is_file() and item.name.lower().startswith(("license", "copying"))
            ]
            components.append(
                {
                    "name": fields.get("name", properties.parent.name),
                    "version": fields.get("version"),
                    "url": fields.get("url"),
                    "license_declared": fields.get("license"),
                    "license_files": sorted(notices),
                    "path": str(properties.parent.relative_to(path)),
                }
            )
        bundles.append(
            {
                "board": source["id"],
                "upstream": source["url"],
                "revision": source["revision"],
                "library_path": source["library_path"],
                "components": components,
                "root_license_files": sorted(
                    item.name
                    for item in path.iterdir()
                    if item.is_file() and item.name.lower().startswith(("license", "copying"))
                ),
                "redistribution_review": "License evidence inventoried; review of bundled assets remains pending",
            }
        )
    return {"schema_version": 1, "bundles": bundles}
