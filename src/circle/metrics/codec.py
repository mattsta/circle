"""Compact presentation packets. Exact accounting values stay in the host store."""

import math
import struct

from circle.metrics.model import QUALITY

META = struct.Struct("<BBBBIIHHfff10s3s")  # 41 bytes; 89-char console command
CHART = struct.Struct("<BBIIBBBff16B")  # 37 bytes; four eight-bin chunks
WINDOWS = (60_000, 3_600_000, 86_400_000)


def packets(
    slot: int,
    epoch: int,
    revision: int,
    latest: dict,
    envelope: dict,
    window: int,
    bounds: tuple[float, float] | None = None,
) -> tuple[bytes, list[bytes]]:
    spec = latest["spec"]
    values = [float(v) for b in envelope["bins"] if b is not None for v in b]
    value = float(latest["value"] or 0)
    if bounds is not None:
        low, high = bounds
    elif spec["low"] is not None:
        low, high = float(spec["low"]), float(spec["high"])
    else:
        low, high = min([0, value, *values]), max([0, value, *values])
        pad = max((high - low) * 0.05, 10 ** -spec["scale"])
        low, high = low - pad, high + pad
    if not all(math.isfinite(v) for v in (low, high, value)) or not low < high:
        raise ValueError("Invalid display range")
    flags = QUALITY[latest["quality"]]
    meta = META.pack(
        1,
        slot,
        flags,
        min(spec["scale"], 3),
        epoch,
        revision,
        spec["ttl_ms"],
        min(65535, latest["age_ms"] if latest["age_ms"] is not None else 65535),
        value,
        low,
        high,
        spec["label"].encode().ljust(10, b"\0"),
        spec["unit"].encode().ljust(3, b"\0"),
    )
    chunks = []
    for chunk in range(4):
        mask, points = 0, []
        for index, bucket in enumerate(envelope["bins"][chunk * 8 : chunk * 8 + 8]):
            if bucket is None:
                points.extend((0, 0))
                continue
            mask |= 1 << index
            points.extend(
                max(0, min(255, math.floor((float(v) - low) / (high - low) * 255 + 0.5)))
                for v in bucket
            )
        chunks.append(CHART.pack(1, slot, epoch, revision, window, chunk, mask, low, high, *points))
    return meta, chunks
