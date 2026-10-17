"""Host codecs for the gallery's compact view and flow control snapshots."""

import math
import struct
from dataclasses import dataclass


@dataclass(frozen=True)
class TraceView:
    channel: int = 0
    scale: int = 3
    held: bool = False

    def encode(self) -> bytes:
        if type(self.channel) is not int or not 0 <= self.channel <= 4:
            raise ValueError("Trace channel must be an integer 0–4")
        if type(self.scale) is not int or not 0 <= self.scale <= 5:
            raise ValueError("Trace scale must be an integer 0–5")
        if type(self.held) is not bool:
            raise ValueError("Held must be boolean")
        return bytes((1, self.channel, self.scale, self.held))

    @classmethod
    def decode(cls, data: bytes) -> "TraceView":
        if len(data) != 4 or data[0] != 1 or data[3] > 1:
            raise ValueError("Invalid trace snapshot")
        value = cls(data[1], data[2], bool(data[3]))
        value.encode()
        return value


@dataclass(frozen=True)
class LoomControl:
    energy: float = 0.5
    hue: float = 0.25
    x: float = 0.0
    y: float = 0.0
    touching: bool = False
    reverse: bool = False
    frozen: bool = False

    def encode(self) -> bytes:
        for value, low, high in (
            (self.energy, 0, 1),
            (self.hue, 0, 1),
            (self.x, -1, 1),
            (self.y, -1, 1),
        ):
            if not math.isfinite(value) or not low <= value <= high:
                raise ValueError("Loom parameter is outside its normalized range")
        if any(type(v) is not bool for v in (self.touching, self.reverse, self.frozen)):
            raise ValueError("Loom flags must be boolean")
        flags = self.touching | self.reverse << 1 | self.frozen << 2
        values = (self.energy, self.hue, self.x * 0.5 + 0.5, self.y * 0.5 + 0.5)
        return struct.pack("<BB4H", 1, flags, *(math.floor(v * 65535 + 0.5) for v in values))

    @classmethod
    def decode(cls, data: bytes) -> "LoomControl":
        if len(data) != 10:
            raise ValueError("Invalid Loom snapshot size")
        schema, flags, energy, hue, x, y = struct.unpack("<BB4H", data)
        if schema != 1 or flags > 7:
            raise ValueError("Invalid Loom schema or flags")
        return cls(
            energy / 65535,
            hue / 65535,
            x / 32767.5 - 1,
            y / 32767.5 - 1,
            bool(flags & 1),
            bool(flags & 2),
            bool(flags & 4),
        )
