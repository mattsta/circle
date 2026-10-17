"""Hardware acceptance and a separate, reversible radio-sensing experiment."""

import json
from pathlib import Path

from circle.installation import MODES, RANGES, Session, command_text, targets
from circle.workspace import write_json


def evaluate(
    rows: list[dict],
    names: list[str],
    *,
    mode: str | None = None,
    paired: bool | None = True,
    peer_counts: dict[str, int] | None = None,
) -> dict:
    checks = {}
    for name in names:
        values = [r["telemetry"] for r in rows if r["board"] == name]
        tail = values[-10:]
        checks[name] = {
            "samples": len(values),
            "rendering": len(values) >= 3 and values[-1]["frames"] > values[0]["frames"],
            "stable_boot": bool(values) and len({v["session"] for v in values}) == 1,
            "mode": bool(tail)
            and (mode is None or all(v.get("mode", "").lower() == mode for v in tail)),
            "peer_state": bool(tail)
            and all(
                (paired is None or v.get("paired") is paired)
                and (peer_counts is None or v.get("peers") == peer_counts[name])
                for v in tail
            ),
            "radio_samples": bool(tail) and all(v.get("rssi_samples", 0) > 0 for v in tail),
            "render_budget": bool(tail)
            and max(v.get("render_p95_us", 10**9) for v in tail) <= 40000,
            "input_budget": bool(tail) and max(v.get("input_p95_us", 10**9) for v in tail) <= 60000,
            "frame_rate": bool(tail) and sum(v["fps"] for v in tail) / len(tail) >= 23.5,
            "identity_unique": bool(tail) and all(v.get("conflicts", 0) == 0 for v in tail),
        }
    return {
        "passed": all(
            value is True
            for check in checks.values()
            for key, value in check.items()
            if key != "samples"
        ),
        "devices": checks,
    }


def restore(session: Session, initial: dict) -> None:
    for name, state in initial.items():
        session.command(name, command_text("mode", state["mode"].lower()))
        for field in RANGES:
            value = state["frequency_hz" if field == "frequency" else field]
            session.command(name, command_text(field, value))
        session.command(name, command_text("network", "on" if state["enabled"] else "off"))


def qualify(root: Path, seconds: float = 60) -> Path:
    if not 15 <= seconds <= 300:
        raise ValueError("Soak for 15–300 seconds")
    with Session(root, targets(root, "all"), "installation-qualification") as session:
        if len(session.streams) < 2:
            raise ValueError("Group acceptance needs at least two connected devices")
        initial = {name: dict(state) for name, state in session.latest.items()}
        results = {}
        try:
            session.broadcast("record on")
            session.broadcast("network on")
            session.capture(3)
            for mode in MODES:
                print(f"Checking {mode} scene...", flush=True)
                session.broadcast(command_text("mode", mode))
                results[mode] = evaluate(session.capture(2.2), list(session.streams), mode=mode)
                write_json(session.artifact / "progress.json", results)
            print("Checking explicit preset persistence...", flush=True)
            session.broadcast("save")
            before = {name: dict(value) for name, value in session.latest.items()}
            session.broadcast("preset quiet")
            session.broadcast("load")
            session.capture(1.2)
            results["settings"] = {
                "passed": all(
                    abs(session.latest[name]["frequency_hz"] - state["frequency_hz"]) < 0.002
                    and abs(session.latest[name]["brightness"] - state["brightness"]) < 0.005
                    and session.latest[name]["mode"] == state["mode"]
                    for name, state in before.items()
                )
            }
            print("Checking five-second message outage...", flush=True)
            paused = next(iter(session.streams))
            peer_counts = {name: value["peers"] for name, value in session.latest.items()}
            session.command(paused, "offline 5000")
            session.capture(1)
            during = session.capture(3)
            session.capture(4)
            recovered = session.capture(2)
            outage_peers = {
                name: 0 if name == paused else max(0, count - 1)
                for name, count in peer_counts.items()
            }
            results["outage"] = evaluate(
                during, list(session.streams), paired=None, peer_counts=outage_peers
            )
            results["recovery"] = evaluate(recovered, list(session.streams))
            print(f"Soaking Gravity for {seconds:g} seconds...", flush=True)
            session.broadcast("mode gravity")
            rows = session.capture(seconds)
            results["soak"] = evaluate(rows, list(session.streams), mode="gravity")
            results["memory"] = {
                "passed": all(
                    max(r["telemetry"]["heap"] for r in rows if r["board"] == name)
                    - min(r["telemetry"]["heap"] for r in rows if r["board"] == name)
                    < 8192
                    for name in session.streams
                )
            }
        finally:
            restore(session, initial)
            session.broadcast("save")
            session.broadcast("record off")
        report = {
            "status": "passed" if all(r["passed"] for r in results.values()) else "failed",
            "checks": results,
            "final": session.latest,
            "scope": "Software-visible hardware behavior; appearance and tactile acceptance are recorded separately",
            "trace": "telemetry.jsonl",
        }
        write_json(session.artifact / "qualification.json", report)
        print(json.dumps(report, indent=2))
        return session.artifact


def research_csi(root: Path, seconds: float = 15) -> Path:
    if not 5 <= seconds <= 60:
        raise ValueError("Experiment duration must be 5–60 seconds")
    with Session(root, targets(root, "all"), "csi-feasibility") as session:
        initial = {name: dict(state) for name, state in session.latest.items()}
        before = {name: state["csi_samples"] for name, state in initial.items()}
        try:
            session.broadcast("record on")
            session.broadcast("csi on")
            session.capture(3)
            negative = {
                name: value["csi_samples"] - before[name] for name, value in session.latest.items()
            }
            session.broadcast("radio 1 csi")
            received_before = {name: value["received"] for name, value in session.latest.items()}
            session.capture(seconds)
            result = {
                name: {
                    "samples_in_baseline": negative[name],
                    "samples_after_ofdm": value["csi_samples"] - before[name] - negative[name],
                    "variation": value["csi_variation"],
                    "rssi_dbm": value["rssi_dbm"],
                    "peer_frames_in_ofdm": value["received"] - received_before[name],
                }
                for name, value in session.latest.items()
            }
        finally:
            session.broadcast("csi off")
            for name, state in initial.items():
                profile = f"{state['channel']}-{'lr' if state['long_range'] else 'standard'}"
                session.command(name, command_text("radio", profile))
            session.capture(6)
            session.broadcast("record off")
        restored = all(
            value["radio_ready"]
            and value["paired"]
            and value["long_range"] == initial[name]["long_range"]
            and value["channel"] == initial[name]["channel"]
            and not value["csi_enabled"]
            for name, value in session.latest.items()
        )
        report = {
            "status": "passed" if restored else "failed",
            "experiment": result,
            "sample_feasibility": "observed"
            if all(v["samples_after_ofdm"] > 0 for v in result.values())
            else "no samples despite peer reception"
            if all(v["peer_frames_in_ofdm"] > 0 for v in result.values())
            else "inconclusive: experimental profile lacked peer reception",
            "stable_profile_restored": restored,
            "scope": "Bounded peer CSI sample feasibility only; no localization or gesture-recognition qualification",
            "trace": "telemetry.jsonl",
        }
        write_json(session.artifact / "qualification.json", report)
        print(json.dumps(report, indent=2))
        return session.artifact
