"""Register physical assets separately from reusable board support profiles."""

import copy
import re
from pathlib import Path

from circle.workspace import legacy_inventory_path, board_profiles, build_board, read_json, write_json


def register(root: Path, name: str, serial: str, model: str) -> dict:
    reserved = {"all", "small", "large", *board_profiles(root)}
    if not re.fullmatch(r"[a-z][a-z0-9-]*", name) or name in reserved:
        raise ValueError("Use a distinct lowercase inventory name, such as dial-c")
    serial = serial.upper()
    if not re.fullmatch(r"(?:[0-9A-F]{2}:){5}[0-9A-F]{2}", serial):
        raise ValueError("USB serial must have six colon-separated hexadecimal pairs")
    template = build_board(root, model)
    inventory = read_json(legacy_inventory_path(root))
    if any(
        p["inventory_id"] == name or p["usb_serial"].upper() == serial
        for p in inventory["artifacts"]
    ):
        raise ValueError("Inventory name or serial is already registered")
    asset = copy.deepcopy(template)
    for key in (
        "usb_port",
        "wifi_sta_mac",
        "wifi_sta_mac_basis",
        "reported_marking",
        "usb_mapping_basis",
    ):
        asset.pop(key, None)
    asset.update(
        inventory_id=name,
        model_id=template.get("model_id", template["inventory_id"]),
        usb_serial=serial,
        identification_basis="Operator-specified board model; device qualification pending",
    )
    inventory["artifacts"].append(asset)
    write_json(root / ".circle" / "private" / "legacy-devices.json", inventory)
    return asset
