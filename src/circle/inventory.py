"""Bind reusable board models to privately registered physical devices."""

import fcntl
import json
from pathlib import Path
from tempfile import NamedTemporaryFile

from circle.discovery import discover
from circle.workspace import (
    DEVICE_NAME,
    USB_SERIAL,
    board_aliases,
    board_profiles,
    inventory_path,
    local_inventory,
    model_profile,
)


def register(root: Path, name: str, serial: str | None, model: str) -> dict:
    profile = model_profile(root, model)
    if not DEVICE_NAME.fullmatch(name) or name == "all" or name == "none":
        raise ValueError("Use a lowercase device name, such as my-dial")
    path = inventory_path(root)
    path.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
    with path.with_suffix(".lock").open("a") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        inventory = local_inventory(root)
        known = {item["usb_serial"] for item in inventory["artifacts"]}
        if serial is None:
            candidates = [
                device.serial.upper()
                for device in discover()
                if device.is_espressif
                and device.serial
                and USB_SERIAL.fullmatch(device.serial.upper())
                and device.serial.upper() not in known
            ]
            if len(candidates) != 1:
                raise ValueError(
                    "Connect exactly one unregistered board, or supply its --serial explicitly"
                )
            serial = candidates[0]
        serial = serial.upper()
        if not USB_SERIAL.fullmatch(serial):
            raise ValueError("USB serial must have six colon-separated hexadecimal pairs")
        if serial in known or any(item["inventory_id"] == name for item in inventory["artifacts"]):
            raise ValueError("Device name or serial is already registered")
        if name in board_aliases(root) or (
            name in board_profiles(root) and name != profile["model_id"]
        ):
            raise ValueError("Device name conflicts with a public board model or alias")
        asset = {"inventory_id": name, "model_id": profile["model_id"], "usb_serial": serial}
        inventory["artifacts"].append(asset)
        with NamedTemporaryFile(mode="w", dir=path.parent, delete_on_close=False) as output:
            json.dump(inventory, output, indent=2)
            output.write("\n")
            output.flush()
            Path(output.name).replace(path)
    return asset
