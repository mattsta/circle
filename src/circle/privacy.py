"""Check tracked source and configuration for local device data."""

import re
import subprocess
from pathlib import Path

_ADDRESS = re.compile(rb"(?i)\b(?:[0-9a-f]{2}[:-]){5}[0-9a-f]{2}\b")
_EXAMPLE_ADDRESS = re.compile(rb"(?i)aa[:-]bb[:-]cc[:-]dd[:-]ee[:-][0-9a-f]{2}")
_HOME_PATH = re.compile(rb"/(?:Users|home)/[^/\s`'\"]+")
_USB_PORT = re.compile(rb"/dev/(?:cu|tty)\.[\w.-]+")
_USB_PREFIX = b"/dev/cu"
_FIXTURE_PORTS = {
    "tests/test_discovery.py": {
        _USB_PREFIX + b".first",
        _USB_PREFIX + b".second",
        _USB_PREFIX + b".Bluetooth-Incoming-Port",
    },
    "tests/test_workflow.py": {_USB_PREFIX + b".new-port"},
}
_PRIVATE_NAMES = {
    "devices.json",
    "hardware-inventory.json",
    "hardware-observations.json",
    "host-metrics-observation.json",
    "secrets.yaml",
    "secrets.yml",
}
_PRIVATE_SUFFIXES = {".bin", ".elf", ".log", ".sqlite3"}


def finding(path: str, contents: bytes) -> str | None:
    file = Path(path)
    if (
        file.parts[0] in {".circle", ".venv"}
        or file.name in _PRIVATE_NAMES
        or file.suffix in _PRIVATE_SUFFIXES
        or (file.name.startswith(".env") and file.name not in {".env.example", ".env.template"})
    ):
        return "local state or generated artifact"
    for address in _ADDRESS.findall(contents):
        if not _EXAMPLE_ADDRESS.fullmatch(address) and address.lower() != b"ff:ff:ff:ff:ff:ff":
            return "literal device address or USB serial"
    if _HOME_PATH.search(contents):
        return "absolute home-directory path"
    if set(_USB_PORT.findall(contents)) - _FIXTURE_PORTS.get(path, set()):
        return "USB port path"
    return None


def check(root: Path) -> None:
    if not (root / ".git").exists():
        return
    tracked = subprocess.check_output(["git", "ls-files", "-z"], cwd=root).split(b"\0")
    violations = []
    for entry in filter(None, tracked):
        relative = entry.decode(errors="surrogateescape")
        path = root / relative
        if path.is_file() and (reason := finding(relative, path.read_bytes())):
            violations.append(f"{relative}: {reason}")
    if violations:
        raise RuntimeError("Private data check failed:\n" + "\n".join(violations))
