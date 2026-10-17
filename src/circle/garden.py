"""A small host reference application exercising Circle Wire under link faults."""

import json
import math
import random
import struct
from dataclasses import dataclass
from enum import IntEnum
from pathlib import Path

from circle.protocol import Frame, Kind, ReplayWindow, newer
from circle.workspace import new_run, write_json

APP_ID = 256
STATE_V1 = struct.Struct("<BIHHHH")
STATE = struct.Struct("<BIHHHHBHHHhBB")


class Mode(IntEnum):
    RACE = 0
    DUET = 1
    REPEL = 2
    FIELD = 3
    GRAVITY = 4


@dataclass
class Garden:
    seed: int
    phase: float = 0.0
    frequency_hz: float = 0.7
    coupling_hz: float = 0.35
    pulse: float = 0.0
    mode: Mode = Mode.DUET
    angle: float = 0.25
    spread: float = 0.5
    hue: float = 0.58
    momentum: float = 0.0
    field: float = 0.5
    touching: bool = False
    pressed: bool = False

    def rotate(self, detents: int) -> None:
        self.frequency_hz = min(4.0, max(0.05, self.frequency_hz + detents * 0.025))

    def touch(self, x: float = 0.5, y: float = 0.5, down: bool = True) -> None:
        if not 0 <= x <= 1 or not 0 <= y <= 1:
            raise ValueError("Touch coordinates must be normalized")
        if down:
            dx, dy = 2 * x - 1, 2 * y - 1
            radius = min(1, math.hypot(dx, dy))
            if radius > 0.04:
                self.angle = math.atan2(dy, dx) / math.tau % 1
            self.spread = self.spread * 0.65 + radius * 0.35
            if not self.touching:
                self.pulse = 1
        self.touching = down

    def step(self, dt: float, peer_phase: float | None = None) -> None:
        influence = 0 if peer_phase is None else math.sin(math.tau * (peer_phase - self.phase))
        self.step_influence(dt, influence)

    def step_influence(self, dt: float, influence: float) -> None:
        if not 0 <= dt <= 0.1:
            raise ValueError("Simulation steps must be between zero and 100 ms")
        gain = {
            Mode.RACE: 0,
            Mode.DUET: self.coupling_hz,
            Mode.REPEL: -self.coupling_hz,
            Mode.FIELD: self.coupling_hz * (0.1 + self.field * 0.9),
            Mode.GRAVITY: self.coupling_hz,
        }[self.mode]
        coupling = gain * influence
        self.phase = (self.phase + (self.frequency_hz + self.momentum * 0.15 + coupling) * dt) % 1.0
        self.pulse *= math.exp(-dt * 2.5)
        self.momentum *= math.exp(-dt * 3)

    def payload(self) -> bytes:
        return STATE.pack(
            2,
            self.seed,
            round(self.phase * 65535),
            round(self.frequency_hz * 1000),
            round(self.coupling_hz * 1000),
            round(self.pulse * 65535),
            self.mode,
            round(self.angle * 65535),
            round(self.spread * 65535),
            round(self.hue * 65535),
            round(self.momentum * 1000),
            round(self.field * 255),
            int(self.touching) | (int(self.pressed) << 1),
        )

    def legacy_payload(self) -> bytes:
        return bytes([1]) + self.payload()[1:13]

    @classmethod
    def from_payload(cls, payload: bytes) -> "Garden":
        if len(payload) not in (STATE.size, STATE_V1.size):
            raise ValueError("Invalid phase-garden state size")
        schema, seed, phase, frequency, coupling, pulse = STATE_V1.unpack(payload[:13])
        if (len(payload), schema) not in ((13, 1), (24, 2)) or not 50 <= frequency <= 4000:
            raise ValueError("Unsupported phase-garden state")
        if coupling > (4000 if schema == 1 else 1000):
            raise ValueError("Invalid coupling")
        result = cls(seed, phase / 65535, frequency / 1000, coupling / 1000, pulse / 65535)
        if schema == 2:
            *_, mode, angle, spread, hue, momentum, field, flags = STATE.unpack(payload)
            if mode > 4 or abs(momentum) > 2000 or flags & ~3:
                raise ValueError("Invalid phase-garden parameters")
            result.mode = Mode(mode)
            result.angle, result.spread, result.hue = angle / 65535, spread / 65535, hue / 65535
            result.momentum, result.field = momentum / 1000, field / 255
            result.touching, result.pressed = bool(flags & 1), bool(flags & 2)
        return result


def simulate(root: Path, *, seconds: float = 12, seed: int = 1, loss: float = 0.05) -> Path:
    if not 3 <= seconds <= 300 or not 0 <= loss <= 1 or not 0 <= seed < 0xFFFFFFFF:
        raise ValueError("Use 3–300 seconds and a loss probability between zero and one")
    artifact = new_run(root, "phase-garden-simulation")
    rng = random.Random(seed)
    gardens = [Garden(seed, 0.0, 0.7), Garden(seed + 1, 0.45, 0.85)]
    receivers = [ReplayWindow(), ReplayWindow()]
    sequences = [0, 0]
    peers: list[tuple[Garden, int, float] | None] = [None, None]
    pending: list[tuple[float, int, bytes]] = []
    sent = dropped = received = duplicate = 0
    disconnect_start, reconnect = seconds / 3, seconds * 2 / 3
    dt = 1 / 120
    with (artifact / "trace.jsonl").open("w") as trace:
        for step in range(round(seconds / dt)):
            now = step * dt
            disconnected = disconnect_start <= now < reconnect
            for delivery, target, wire in list(pending):
                if delivery > now:
                    continue
                pending.remove((delivery, target, wire))
                frame = Frame.decode(wire)
                if not receivers[target].accept(frame):
                    duplicate += 1
                    continue
                received += 1
                previous = peers[target]
                if previous is None or newer(frame.sequence, previous[1]):
                    peers[target] = (Garden.from_payload(frame.payload), frame.sequence, now)
            for index, garden in enumerate(gardens):
                peer = peers[index]
                peer_phase = None
                if peer and now - peer[2] <= 0.5:
                    peer_phase = (peer[0].phase + peer[0].frequency_hz * (now - peer[2])) % 1
                garden.step(dt, peer_phase)
            if step == round(seconds * 0.2 / dt):
                gardens[0].touch()
                gardens[1].rotate(2)
            if step % 6 == 0:  # Local integration at 120 Hz; network snapshots at 20 Hz.
                for index, garden in enumerate(gardens):
                    frame = Frame(
                        Kind.STATE,
                        APP_ID,
                        index + 1,
                        seed & 0xFFFFFFFF,
                        sequences[index],
                        round(now * 1000),
                        garden.payload(),
                    )
                    sequences[index] = (sequences[index] + 1) % 65536
                    wire = frame.encode()
                    sent += 1
                    if disconnected or rng.random() < loss:
                        dropped += 1
                    else:
                        pending.append((now + rng.uniform(0.005, 0.04), 1 - index, wire))
                        if rng.random() < 0.1:
                            pending.append((now + 0.08, 1 - index, wire))
                trace.write(
                    json.dumps(
                        {
                            "time_s": round(now, 4),
                            "link_available": not disconnected,
                            "phases": [garden.phase for garden in gardens],
                            "pulses": [garden.pulse for garden in gardens],
                            "peer_fresh": [bool(peer and now - peer[2] <= 0.5) for peer in peers],
                        }
                    )
                    + "\n"
                )
    distance = abs(gardens[0].phase - gardens[1].phase)
    write_json(
        artifact / "simulation.json",
        {
            "project": "phase-garden",
            "implementation": "host reference; no radio or display involved",
            "seconds": seconds,
            "seed": seed,
            "random_loss": loss,
            "partition_interval_s": [disconnect_start, reconnect],
            "snapshot_frame_bytes": len(
                Frame(Kind.STATE, APP_ID, 1, 1, 0, 0, gardens[0].payload()).encode()
            ),
            "snapshot_rate_hz_per_node": 20,
            "sent": sent,
            "dropped": dropped,
            "received": received,
            "duplicates_rejected": duplicate,
            "final_phase_distance_turns": min(distance, 1 - distance),
            "trace": "trace.jsonl",
            "status": "completed",
        },
    )
    return artifact
