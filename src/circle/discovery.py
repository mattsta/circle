"""Read USB serial metadata without opening ports or changing device state."""

import json
import re
import subprocess
import sys
from dataclasses import dataclass


@dataclass(frozen=True)
class Device:
    port: str
    product: str
    vendor_id: int
    product_id: int
    serial: str | None

    @property
    def is_espressif(self) -> bool:
        return self.vendor_id == 0x303A


_NODE = re.compile(r"\+-o .*?<class ([^,>]+)")
_PROPERTY = re.compile(r'"([^"\n]+)" = (.*)$')


def parse_registry(output: str) -> list[Device]:
    """Associate serial clients with their nearest USB ancestor in ioreg text.

    USB hub subtrees can appear repeatedly when querying IOUSBHostDevice;
    deduplicate by serial port, never by the shared vendor/product identifier.
    """
    stack: list[tuple[int, str, dict[str, str | int]]] = []
    devices: dict[str, Device] = {}
    for line in output.splitlines():
        if node := _NODE.search(line):
            depth = node.start()
            while stack and stack[-1][0] >= depth:
                stack.pop()
            stack.append((depth, node.group(1), {}))
            continue
        prop = _PROPERTY.search(line)
        if not prop or not stack:
            continue
        key, raw = prop.groups()
        if raw.startswith('"'):
            try:
                value = json.loads(raw)
            except ValueError:
                continue
        elif raw.isdecimal():
            value = int(raw)
        else:
            continue
        stack[-1][2][key] = value
        if key != "IOCalloutDevice" or not isinstance(value, str):
            continue
        for _, kind, props in reversed(stack[:-1]):
            if kind != "IOUSBHostDevice":
                continue
            vendor, product = props.get("idVendor"), props.get("idProduct")
            if isinstance(vendor, int) and isinstance(product, int):
                serial = props.get("USB Serial Number")
                devices[value] = Device(
                    port=value,
                    product=str(props.get("USB Product Name", "Unknown USB device")),
                    vendor_id=vendor,
                    product_id=product,
                    serial=serial if isinstance(serial, str) else None,
                )
            break
    return sorted(devices.values(), key=lambda device: device.port)


def discover() -> list[Device]:
    """Enumerate USB serial devices on macOS using its built-in registry tool."""
    if sys.platform != "darwin":
        raise RuntimeError("USB discovery currently supports macOS only.")
    result = subprocess.run(
        ["ioreg", "-r", "-c", "IOUSBHostDevice", "-l", "-w", "0"],
        check=True,
        capture_output=True,
        text=True,
        timeout=15,
    )
    return parse_registry(result.stdout)
