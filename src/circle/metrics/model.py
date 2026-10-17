"""Exact host values and bounded, gap-aware histories independent of transport/UI."""

import json
import math
import re
import sqlite3
import time
from dataclasses import asdict, dataclass
from decimal import Decimal, DecimalException, localcontext
from pathlib import Path

ID = re.compile(r"[a-zA-Z0-9][a-zA-Z0-9_.:/-]{0,95}\Z")
QUALITY = {"ok": 1, "warning": 3, "critical": 5, "missing": 0}


def now_ms() -> int:
    return time.time_ns() // 1_000_000


def text(value: str, limit: int) -> bool:
    return (
        isinstance(value, str)
        and 0 < len(value) <= limit
        and all(32 <= ord(c) < 127 for c in value)
    )


@dataclass(frozen=True)
class MetricSpec:
    id: str
    source: str
    label: str
    unit: str
    scale: int = 2
    ttl_ms: int = 5000
    low: str | None = None
    high: str | None = None
    description: str = ""

    def __post_init__(self):
        if not isinstance(self.id, str) or not ID.fullmatch(self.id):
            raise ValueError("Invalid metric ID")
        if not isinstance(self.source, str) or not ID.fullmatch(self.source):
            raise ValueError("Invalid source ID")
        if not text(self.label, 10) or not text(self.unit, 3):
            raise ValueError("Display label/unit must be printable ASCII, at most 10/3 characters")
        if type(self.scale) is not int or not 0 <= self.scale <= 6:
            raise ValueError("Scale must be an integer 0–6")
        if type(self.ttl_ms) is not int or not 1000 <= self.ttl_ms <= 60000:
            raise ValueError("TTL must be 1000–60000 ms")
        if not isinstance(self.description, str) or len(self.description) > 512:
            raise ValueError("Description exceeds 512 characters")
        if (self.low is None) != (self.high is None):
            raise ValueError("Supply both display bounds or neither")
        if self.low is not None and self.integer(self.low) >= self.integer(self.high):
            raise ValueError("Display bounds must increase")

    def integer(self, value) -> int:
        if not isinstance(value, (str, int)) or isinstance(value, bool):
            raise ValueError(
                "Values must be decimal strings or integers; JSON floats are not exact"
            )
        if len(str(value)) > 128:
            raise ValueError("Decimal representation exceeds 128 characters")
        try:
            with localcontext() as context:
                context.prec = 160  # preserve every supplied digit before the scale check
                number = Decimal(value)
                scaled = number * (10**self.scale)
                if (
                    not scaled.is_finite()
                    or scaled != scaled.to_integral_value()
                    or abs(scaled) > 9_000_000_000_000_000
                ):
                    raise ValueError(
                        "Value is non-finite, exceeds its scale or is outside its range"
                    )
                return int(scaled)
        except (DecimalException, OverflowError) as exc:
            raise ValueError("Invalid decimal value") from exc

    def decimal(self, value: int | None) -> str | None:
        return None if value is None else f"{Decimal(value).scaleb(-self.scale):.{self.scale}f}"


class Store:
    """32 series; 4096 raw samples and ~1441 minute envelopes per series; 64 MiB DB cap."""

    def __init__(self, path: Path | str):
        self.db = sqlite3.connect(path)
        self.db.row_factory = sqlite3.Row
        self.db.execute("PRAGMA max_page_count=16384")
        self.db.executescript("""
          CREATE TABLE IF NOT EXISTS specs (id TEXT PRIMARY KEY, body TEXT NOT NULL);
          CREATE TABLE IF NOT EXISTS samples (
            id TEXT, ts INTEGER, value INTEGER, quality TEXT,
            PRIMARY KEY(id,ts));
          CREATE TABLE IF NOT EXISTS minutes (
            id TEXT, bucket INTEGER, low INTEGER, high INTEGER, last INTEGER,
            PRIMARY KEY(id,bucket));
        """)

    def close(self):
        self.db.close()

    def specs(self) -> list[MetricSpec]:
        return [
            MetricSpec(**json.loads(row[0]))
            for row in self.db.execute("SELECT body FROM specs ORDER BY rowid")
        ]

    def spec(self, metric: str) -> MetricSpec:
        row = self.db.execute("SELECT body FROM specs WHERE id=?", (metric,)).fetchone()
        if row is None:
            raise ValueError(f"Undefined metric: {metric}")
        return MetricSpec(**json.loads(row[0]))

    def define(self, spec: MetricSpec):
        body = json.dumps(asdict(spec), sort_keys=True)
        row = self.db.execute("SELECT body FROM specs WHERE id=?", (spec.id,)).fetchone()
        if row:
            if row[0] != body:
                raise ValueError(
                    "Metric definition conflict; use a new versioned ID for changed semantics"
                )
            return
        if len(self.specs()) >= 32:
            raise ValueError("Metric registry is full (32)")
        with self.db:
            self.db.execute("INSERT INTO specs VALUES (?,?)", (spec.id, body))

    def push(self, samples: list[dict], *, now: int | None = None) -> dict:
        now = now_ms() if now is None else now
        if not isinstance(samples, list) or not 1 <= len(samples) <= 32:
            raise ValueError("Push 1–32 samples per atomic batch")
        accepted = duplicates = 0
        with self.db:
            for sample in samples:
                if not isinstance(sample, dict) or set(sample) - {
                    "id",
                    "timestamp_ms",
                    "value",
                    "quality",
                }:
                    raise ValueError("Unknown sample fields")
                spec = self.spec(sample["id"])
                ts, quality = sample["timestamp_ms"], sample.get("quality", "ok")
                if type(ts) is not int or not now - 86_400_000 <= ts <= now + 5000:
                    raise ValueError("Sample time is outside the retained day/future-skew limit")
                if quality not in QUALITY:
                    raise ValueError("Unknown quality")
                value = None if quality == "missing" else spec.integer(sample["value"])
                if quality == "missing" and sample.get("value") is not None:
                    raise ValueError("Missing samples must have null value")
                previous = self.db.execute(
                    "SELECT ts,value,quality FROM samples WHERE id=? ORDER BY ts DESC LIMIT 1",
                    (spec.id,),
                ).fetchone()
                if previous and ts <= previous["ts"]:
                    if (ts, value, quality) == tuple(previous):
                        duplicates += 1
                        continue
                    raise ValueError(
                        "Out-of-order or conflicting sample; old data cannot renew freshness"
                    )
                self.db.execute(
                    "INSERT INTO samples VALUES (?,?,?,?)", (spec.id, ts, value, quality)
                )
                # Missing observations do not become numeric zero or extend an envelope.
                if value is not None:
                    self.db.execute(
                        """INSERT INTO minutes VALUES (?,?,?,?,?)
                      ON CONFLICT(id,bucket) DO UPDATE SET low=min(low,excluded.low),
                      high=max(high,excluded.high),last=excluded.last""",
                        (spec.id, ts // 60000, value, value, value),
                    )
                self.db.execute(
                    "DELETE FROM samples WHERE id=? AND ts NOT IN (SELECT ts FROM samples WHERE id=? ORDER BY ts DESC LIMIT 4096)",
                    (spec.id, spec.id),
                )
                self.db.execute(
                    "DELETE FROM minutes WHERE id=? AND bucket<?",
                    (spec.id, (now - 86_400_000) // 60000),
                )
                accepted += 1
        return {"accepted": accepted, "duplicates": duplicates}

    def latest(self, metric: str, *, now: int | None = None) -> dict:
        now = now_ms() if now is None else now
        spec = self.spec(metric)
        row = self.db.execute(
            "SELECT ts,value,quality FROM samples WHERE id=? ORDER BY ts DESC LIMIT 1", (metric,)
        ).fetchone()
        age = max(0, now - row["ts"]) if row else None
        return {
            "spec": asdict(spec),
            "timestamp_ms": row["ts"] if row else None,
            "value": spec.decimal(row["value"]) if row else None,
            "quality": row["quality"] if row else "missing",
            "age_ms": age,
            "stale": age is None or age >= spec.ttl_ms,
        }

    def envelope(self, metric: str, window_ms: int, *, now: int | None = None) -> dict:
        now = now_ms() if now is None else now
        if window_ms not in (60_000, 3_600_000, 86_400_000):
            raise ValueError("Supported windows: 1 minute, 1 hour, rolling 24 hours")
        spec = self.spec(metric)
        start = now - window_ms
        if window_ms == 60_000:
            rows = [
                (r[0], r[1], r[1])
                for r in self.db.execute(
                    "SELECT ts,value FROM samples WHERE id=? AND ts>=? AND ts<=? AND value IS NOT NULL",
                    (metric, start, now),
                )
            ]
        else:
            rows = [
                (max(start, r[0] * 60000), r[1], r[2])
                for r in self.db.execute(
                    "SELECT bucket,low,high FROM minutes WHERE id=? AND bucket>=? AND bucket<=?",
                    (metric, math.ceil(start / 60000), now // 60000),
                )
            ]
        bins: list[list[int] | None] = [None] * 32
        for ts, low, high in rows:
            index = min(31, max(0, (ts - start) * 32 // window_ms))
            previous = bins[index]
            bins[index] = (
                [low, high] if previous is None else [min(previous[0], low), max(previous[1], high)]
            )
        return {
            "start_ms": start,
            "end_ms": now,
            "window_ms": window_ms,
            "bins": [None if b is None else [spec.decimal(b[0]), spec.decimal(b[1])] for b in bins],
            "aggregation": "min/max envelope; empty bins are gaps; rolling window, not a trading-session boundary",
        }
