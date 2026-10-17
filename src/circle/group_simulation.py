"""A bounded group reference: one broadcast snapshot per sender, many receivers."""

import heapq
import json
import math
import random
from pathlib import Path

from circle.garden import APP_ID, Garden, Mode
from circle.protocol import Frame, Kind, ReplayWindow, newer
from circle.workspace import new_run, write_json


def simulate_group(
    root: Path,
    *,
    nodes: int = 16,
    seconds: float = 12,
    seed: int = 1,
    loss: float = 0.1,
    mode: str = "duet",
) -> Path:
    if not 2 <= nodes <= 16 or not 3 <= seconds <= 300 or not 0 <= loss <= 1:
        raise ValueError("Use 2–16 nodes, 3–300 seconds and loss between zero and one")
    if not 0 <= seed <= 0xFFFFFFFF - nodes or mode.upper() not in Mode.__members__:
        raise ValueError("Invalid seed or mode")
    artifact = new_run(root, "group-simulation")
    rng = random.Random(seed)
    gardens = [
        Garden(seed + i, i / nodes, 0.7 + i * 0.15 / (nodes - 1), mode=Mode[mode.upper()])
        for i in range(nodes)
    ]
    receivers = [ReplayWindow() for _ in gardens]
    peers: list[dict[int, tuple[Garden, int, float]]] = [{} for _ in gardens]
    sequences = [0] * nodes
    pending = []
    serial = transmissions = dropped = received = duplicates = 0
    dt = 1 / 120
    with (artifact / "trace.jsonl").open("w") as trace:
        for step in range(round(seconds / dt)):
            now = step * dt
            while pending and pending[0][0] <= now:
                _, _, target, source, wire = heapq.heappop(pending)
                frame = Frame.decode(wire)
                if not receivers[target].accept(frame):
                    duplicates += 1
                    continue
                old = peers[target].get(source)
                if old is None or newer(frame.sequence, old[1]):
                    peers[target][source] = (
                        Garden.from_payload(frame.payload),
                        frame.sequence,
                        now,
                    )
                    received += 1
            for index, garden in enumerate(gardens):
                phases = [
                    (p.phase + p.frequency_hz * (now - at)) % 1
                    for p, _, at in peers[index].values()
                    if now - at < 0.5
                ]
                influence = (
                    sum(math.sin(math.tau * (phase - garden.phase)) for phase in phases)
                    / len(phases)
                    if phases
                    else 0
                )
                garden.step_influence(dt, influence)
            if step % 6:
                continue
            partition = seconds / 3 <= now < seconds * 2 / 3
            for source, garden in enumerate(gardens):
                frame = Frame(
                    Kind.STATE,
                    APP_ID,
                    source + 1,
                    seed + source + 1,
                    sequences[source],
                    round(now * 1000),
                    garden.payload(),
                )
                sequences[source] = (sequences[source] + 1) % 65536
                wire = frame.encode()
                transmissions += 1
                for target in range(nodes):
                    if source == target:
                        continue
                    if partition or rng.random() < loss:
                        dropped += 1
                        continue
                    serial += 1
                    heapq.heappush(
                        pending, (now + rng.uniform(0.005, 0.04), serial, target, source, wire)
                    )
                    if rng.random() < 0.1:
                        serial += 1
                        heapq.heappush(pending, (now + 0.08, serial, target, source, wire))
            trace.write(
                json.dumps(
                    {
                        "elapsed_s": now,
                        "partition": partition,
                        "phases": [g.phase for g in gardens],
                        "fresh_peers": [
                            sum(now - at < 0.5 for _, _, at in group.values()) for group in peers
                        ],
                    }
                )
                + "\n"
            )
    coherence = (
        abs(
            sum(
                complex(math.cos(g.phase * math.tau), math.sin(g.phase * math.tau)) for g in gardens
            )
        )
        / nodes
    )
    write_json(
        artifact / "simulation.json",
        {
            "status": "completed",
            "scope": "Host group reference; actual radio load is separately qualified",
            "nodes": nodes,
            "mode": mode,
            "seconds": seconds,
            "loss": loss,
            "frame_bytes": 48,
            "radio_transmissions": transmissions,
            "expected_transmissions": nodes * round(seconds * 20),
            "delivered": received,
            "dropped_receiver_deliveries": dropped,
            "duplicates_rejected": duplicates,
            "final_coherence": coherence,
            "max_peer_slots_per_node": max(map(len, peers)),
            "trace": "trace.jsonl",
        },
    )
    return artifact
