"""Host-side measurement sources and inspectable utilization denominators."""

import sys

import psutil


def disk_capacity() -> dict:
    usage = psutil.disk_usage("/")
    # On APFS, root's used blocks describe the sealed System volume, while free
    # blocks reflect the shared container. Use capacity minus available capacity.
    return {
        "path": "/",
        "total_bytes": usage.total,
        "available_bytes": usage.free,
        "unavailable_bytes": usage.total - usage.free,
        "used_percent": round(100 * (usage.total - usage.free) / usage.total, 1),
        "root_volume_used_bytes": usage.used,
        "root_volume_percent": usage.percent,
        "meaning": "Capacity unavailable to this user, including other APFS volumes and reservations; not purgeable-space estimates",
    }


class Wifi:
    def __init__(self):
        self.client = None
        if sys.platform == "darwin":
            from CoreWLAN import CWWiFiClient

            self.client = CWWiFiClient.sharedWiFiClient()

    def sample(self) -> dict:
        result = {"interface": None, "rssi_dbm": None, "status": "unsupported-platform"}
        if self.client is None:
            return result
        try:
            interface = self.client.interface()
            if interface is None:
                return {**result, "status": "no-wifi-interface"}
            result["interface"] = str(interface.interfaceName())
            if not interface.powerOn():
                return {**result, "status": "wifi-off"}
            # The BSSID/SSID can be privacy-redacted. Do not require or record them.
            # CoreWLAN returns zero RSSI when unavailable, never use it as a signal.
            value = int(interface.rssiValue())
            if not -127 <= value < 0:
                return {**result, "status": "not-associated-or-unavailable"}
            return {**result, "rssi_dbm": value, "status": "ok"}
        except Exception as error:
            return {**result, "status": "unavailable", "reason": type(error).__name__}


def diagnostics() -> dict:
    memory = psutil.virtual_memory()
    return {
        "disk": disk_capacity(),
        "memory": {
            "total_bytes": memory.total,
            "available_bytes": memory.available,
            "used_percent": memory.percent,
            "meaning": "100 * (total - available) / total; excludes readily available cache",
        },
        "cpu": "Busy percent across all logical CPUs over the sampling interval, not free percent",
        "wifi": Wifi().sample(),
        "network": "RX/TX aggregate byte rates over all host interfaces; Wi-Fi RSSI is separately scoped to the host Wi-Fi interface",
    }
