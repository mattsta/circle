"""Real localhost observations; no system commands or invented unavailable sensors."""

import time

import psutil

from circle.metrics.host import Wifi, disk_capacity
from circle.metrics.model import MetricSpec, now_ms

SYSTEM = (
    MetricSpec("system.cpu", "localhost", "CPU", "%", 1, low="0", high="100"),
    MetricSpec("system.memory", "localhost", "MEMORY", "%", 1, low="0", high="100"),
    MetricSpec("system.disk_capacity_used", "localhost", "DISK USED", "%", 1, low="0", high="100"),
    MetricSpec("system.net_rx", "localhost", "NET RX", "B/s", 0),
    MetricSpec("system.net_tx", "localhost", "NET TX", "B/s", 0),
    MetricSpec("system.wifi_rssi", "localhost.wifi", "WIFI RSSI", "dBm", 0, low="-127", high="0"),
)


class SystemCollector:
    def __init__(self):
        psutil.cpu_percent(None)  # discard the unprimed instantaneous CPU result
        self.previous = psutil.net_io_counters()
        self.previous_at = time.monotonic()
        self.wifi = Wifi()

    def sample(self) -> list[dict]:
        tick = time.monotonic()
        network = psutil.net_io_counters()
        elapsed = tick - self.previous_at
        values = [
            psutil.cpu_percent(None),
            psutil.virtual_memory().percent,
            disk_capacity()["used_percent"],
        ]
        missing_network = self.previous is None or network is None or elapsed <= 0
        for field in ("bytes_recv", "bytes_sent"):
            change = (
                0 if missing_network else getattr(network, field) - getattr(self.previous, field)
            )
            values.append(None if missing_network or change < 0 else round(change / elapsed))
        self.previous, self.previous_at = network, tick
        values.append(self.wifi.sample()["rssi_dbm"])
        timestamp = now_ms()
        return [
            {
                "id": spec.id,
                "timestamp_ms": timestamp,
                "value": None if value is None else f"{value:.{spec.scale}f}",
                "quality": "missing" if value is None else "ok",
            }
            for spec, value in zip(SYSTEM, values, strict=True)
        ]
