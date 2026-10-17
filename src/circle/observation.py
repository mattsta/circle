"""Capture both garden nodes and preserve explicit hardware health evidence."""

import json
import time
from contextlib import ExitStack
from pathlib import Path

from circle.operations import device_lock, require_package
from circle.workspace import board, connected_port, new_run, read_json, write_json


def summarize(records: list[dict], exercise: bool, exercise_at: float | None = 6) -> dict:
    checks = {}
    for name, node, width in (("large", 1, 480), ("small", 2, 240)):
        rows = [r for r in records if r["board"] == name]
        values = [r["telemetry"] for r in rows]
        checks[name] = {
            "samples": len(values),
            "correct_identity": bool(values)
            and all(v.get("node") == node and v.get("width") == width for v in values),
            "radio_ready": bool(values) and all(v.get("radio_ready") is True for v in values),
            "touch_controller_found": bool(values)
            and all(v.get("touch_ready") is True for v in values),
            "stable_session": bool(values) and len({v.get("session") for v in values}) == 1,
            "rendering_advances": len(values) >= 3
            and values[-1].get("frames", 0) > values[0].get("frames", 0),
            "receiving_snapshots": len(values) >= 3
            and values[-1].get("received", 0) > values[0].get("received", 0),
            "paired": any(v.get("paired") is True for v in values)
            if exercise
            else len(values) >= 3 and all(v.get("paired") is True for v in values[-3:]),
        }
        if exercise:
            at = exercise_at if exercise_at is not None else float("inf")
            before = [r["telemetry"] for r in rows if r["elapsed_s"] < at][-2:]
            during = [r["telemetry"] for r in rows if at + 1 <= r["elapsed_s"] < at + 4]
            after = [r["telemetry"] for r in rows if r["elapsed_s"] >= at + 7]
            checks[name].update(
                paired_before=len(before) >= 2 and all(v.get("paired") is True for v in before),
                stale_peer_detected=len(during) >= 2
                and all(v.get("paired") is False for v in during),
                autonomous_rendering=len(during) >= 2
                and during[-1].get("frames", 0) > during[0].get("frames", 0),
                paired_after=len(after) >= 2 and all(v.get("paired") is True for v in after),
            )
    passed = all(
        value is True
        for node_checks in checks.values()
        for key, value in node_checks.items()
        if key != "samples"
    )
    return {
        "status": "passed" if passed else "incomplete or failed",
        "checks": checks,
        "scope": "Serial telemetry only; physical appearance and tactile inputs need human observation",
        "exercise": "Small node suppresses radio messages for five seconds, then resumes automatically"
        if exercise
        else "Passive observation",
    }


def observe(
    root: Path, seconds: float = 24, exercise: bool = False, radio_profile: str | None = None
) -> Path:
    if not 16 <= seconds <= 300:
        raise ValueError("Observe for 16–300 seconds to cover startup, outage, and recovery")
    if radio_profile not in (
        None,
        "1-standard",
        "6-standard",
        "11-standard",
        "1-lr",
        "6-lr",
        "11-lr",
    ):
        raise ValueError("Unsupported garden radio profile")
    require_package("pyserial", "3.5")
    import serial

    artifact = new_run(root, "phase-garden-observation")
    records = []
    targets = {}
    with ExitStack() as stack:
        streams = {}
        buffers = {"small": bytearray(), "large": bytearray()}
        for name in buffers:
            profile = board(root, name)
            stack.enter_context(device_lock(root, profile))
            stream = serial.Serial(port=None, baudrate=115200, timeout=0, exclusive=True)
            stream.dtr = False
            stream.rts = False
            stream.port = connected_port(profile)
            stream.open()
            stack.callback(stream.close)
            streams[name] = stream
            ledger = root / ".circle/devices" / (profile["usb_serial"].replace(":", "-") + ".json")
            history = read_json(ledger).get("history", []) if ledger.exists() else []
            targets[name] = {
                "usb_serial": profile["usb_serial"],
                "port": stream.port,
                "expected_release_from_deployment_history": history[-1]["release_id"]
                if history
                else None,
                "identity_scope": "Deployment history is provenance, not runtime firmware attestation",
            }
        write_json(artifact / "targets.json", targets)
        start = time.monotonic()
        exercise_at = None
        profile_applied = radio_profile is None
        with (artifact / "telemetry.jsonl").open("w") as trace:
            while (elapsed := time.monotonic() - start) < seconds:
                latest = {
                    name: [r["telemetry"] for r in records if r["board"] == name][-2:]
                    for name in streams
                }
                if not profile_applied and all(latest.values()):
                    channel, mode = radio_profile.split("-")
                    command = f"\nradio {channel} {mode}\n".encode()
                    for stream in streams.values():
                        stream.write(command)
                    write_json(
                        artifact / "radio-profile.json",
                        {
                            "requested": radio_profile,
                            "at_s": elapsed,
                            "persistence": "pg-radio-v1 NVS",
                        },
                    )
                    profile_applied = True
                ready = all(
                    len(values) == 2 and all(v.get("paired") is True for v in values)
                    for values in latest.values()
                )
                if radio_profile:
                    channel, mode = radio_profile.split("-")
                    ready = ready and all(
                        values[-1].get("channel") == int(channel)
                        and values[-1].get("long_range") is (mode == "lr")
                        for values in latest.values()
                    )
                if exercise and exercise_at is None and ready and 3 <= elapsed < seconds - 9:
                    streams["small"].write(b"\noffline 5000\n")
                    exercise_at = elapsed
                    write_json(artifact / "exercise.json", {"at_s": elapsed, "pause_ms": 5000})
                for name, stream in streams.items():
                    buffer = buffers[name]
                    buffer.extend(stream.read(4096))
                    while b"\n" in buffer:
                        line, _, rest = buffer.partition(b"\n")
                        buffer[:] = rest
                        try:
                            value = json.loads(line)
                        except ValueError, UnicodeError:
                            continue
                        if not isinstance(value, dict) or value.get("project") != "phase-garden":
                            continue
                        row = {"board": name, "elapsed_s": round(elapsed, 3), "telemetry": value}
                        records.append(row)
                        trace.write(json.dumps(row) + "\n")
                        trace.flush()
                    if len(buffer) > 8192:
                        buffer.clear()
                time.sleep(0.01)
    result = summarize(records, exercise, exercise_at)
    result["metrics"] = {}
    for name in streams:
        rows = [r["telemetry"] for r in records if r["board"] == name]
        if len(rows) >= 2:
            result["metrics"][name] = {
                "received_delta": rows[-1]["received"] - rows[0]["received"],
                "link_failures_delta": rows[-1]["link_failures"] - rows[0]["link_failures"],
                "final_fps": rows[-1]["fps"],
                "final_channel": rows[-1].get("channel"),
                "final_long_range": rows[-1].get("long_range"),
            }
    if radio_profile:
        channel, mode = radio_profile.split("-")
        applied = all(
            any(
                r["board"] == name
                and r["telemetry"].get("channel") == int(channel)
                and r["telemetry"].get("long_range") is (mode == "lr")
                for r in records
            )
            for name in streams
        )
        result["requested_radio_profile_verified"] = applied
        if not applied:
            result["status"] = "incomplete or failed"
    write_json(artifact / "observation.json", result)
    print(json.dumps(result, indent=2))
    return artifact
