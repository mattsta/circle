"""Report readiness without importing optional hardware tools or opening ports."""

import shutil
import subprocess
import sys
from importlib import metadata
from pathlib import Path

from circle.discovery import discover
from circle.toolchain import executable, require_core
from circle.vendor import sources, verified_checkout
from circle.workspace import local_inventory, run


def report(root: Path) -> dict:
    checks = []

    def check(name: str, ok: bool, detail: str) -> None:
        checks.append({"name": name, "ok": ok, "detail": detail})

    expected_python = (root / ".python-version").read_text().strip()
    actual_python = ".".join(map(str, sys.version_info[:3]))
    check(
        "python",
        actual_python == expected_python,
        f"running {actual_python}; project pin {expected_python}",
    )
    packages = [("pyserial", "3.5"), ("esptool", "5.5.0"), ("psutil", "7.2.2")]
    if sys.platform == "darwin":
        packages.append(("pyobjc-framework-CoreWLAN", "12.2.2"))
    for package, expected in packages:
        try:
            actual = metadata.version(package)
        except metadata.PackageNotFoundError:
            actual = "missing"
        check(package, actual == expected, f"installed {actual}; expected {expected}")
    for command in ("uv", "git"):
        found = shutil.which(command)
        check(command, found is not None, found or "missing from PATH")
    check(
        "uv.lock",
        (root / "uv.lock").is_file(),
        "Project dependency lock exists"
        if (root / "uv.lock").is_file()
        else "Run uv run circle setup",
    )
    binary = executable(root)
    try:
        require_core(root)
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as exc:
        check("arduino", False, str(exc))
    else:
        check("arduino", True, str(binary))
    try:
        version = run(root, ["uv", "run", "circle-ctags", "--version"]).splitlines()[0]
    except (OSError, RuntimeError, subprocess.SubprocessError) as exc:
        check("ctags", False, str(exc))
    else:
        check("ctags", True, version)
    for source in sources(root):
        try:
            path = verified_checkout(root, source)
        except (OSError, RuntimeError, subprocess.SubprocessError) as exc:
            check(source["id"], False, str(exc))
        else:
            check(source["id"], True, str(path))
            libraries = path / source["library_path"]
            check(f"{source['id']}:libraries", libraries.is_dir(), str(libraries))
    devices = []
    discovery_error = None
    try:
        attached = [device.serial.upper() for device in discover() if device.serial]
        for item in local_inventory(root)["artifacts"]:
            matches = attached.count(item["usb_serial"])
            status = "connected" if matches == 1 else "ambiguous" if matches else "disconnected"
            devices.append({"board": item["inventory_id"], "status": status})
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as exc:
        discovery_error = str(exc)
    return {
        "ready": all(item["ok"] for item in checks),
        "checks": checks,
        "devices": devices,
        "discovery_error": discovery_error,
    }
