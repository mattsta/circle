"""Build and run the macOS Bike Computer Bluetooth check."""

import json
import plistlib
import shutil
import sys
from pathlib import Path

from circle.workspace import new_run, run, write_json


def check(root: Path, seconds: float, *, build_only: bool) -> Path:
    compiler = shutil.which("swiftc")
    if sys.platform != "darwin" or not compiler:
        raise RuntimeError(
            "The Bike Computer Bluetooth check needs macOS and Swift Command Line Tools."
        )
    if not 5 <= seconds <= 60:
        raise ValueError("Use 5 to 60 seconds for the Bluetooth check.")
    artifact = new_run(root, "bike-bluetooth")
    plist = artifact / "Info.plist"
    plist.write_bytes(
        plistlib.dumps(
            {
                "CFBundleIdentifier": "circle.bike.bluetooth-check",
                "CFBundleName": "Circle Bike Bluetooth Check",
                "NSBluetoothAlwaysUsageDescription": "Verify notifications from the local Circle Bike.",
            }
        )
    )
    binary = artifact / "bike-bluetooth-check"
    run(
        root,
        [
            compiler,
            "-module-cache-path",
            str(artifact / "swift-cache"),
            str(root / "tests" / "bike_bluetooth_probe.swift"),
            "-Xlinker",
            "-sectcreate",
            "-Xlinker",
            "__TEXT",
            "-Xlinker",
            "__info_plist",
            "-Xlinker",
            str(plist),
            "-o",
            str(binary),
        ],
    )
    if not build_only:
        result = json.loads(run(root, [str(binary), str(seconds)], timeout=seconds + 5))
        write_json(artifact / "bluetooth.json", result)
    return artifact
