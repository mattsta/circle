"""Gallery operation through the shared bounded, correlated serial session."""

import argparse
import json
import math
import time
from pathlib import Path

from circle.installation import Session, targets
from circle.workspace import write_json

APPS = (
    "phase-garden",
    "polyrhythm",
    "radio-weave",
    "time-microscope",
    "field-loom",
    "sensor-observatory",
    "metrics-lens",
)
RANGES = {
    "tempo": (40, 240),
    "brightness": (0, 0.3),
    "frequency": (0.05, 4),
    "coupling": (0, 1),
    "intensity": (0, 1),
    "steps": (4, 32),
    "pattern": (0, 0xFFFFFFFF),
    "tx-power": (2, 19.5),
    "trace-channel": (0, 4),
    "trace-scale": (0, 5),
    "scrub": (0, 599),
    "flow": (0, 1),
    "metric-slot": (0, 7),
    "metric-window": (0, 2),
}


def command_text(action: str, value=None) -> str:
    if action in RANGES:
        low, high = RANGES[action]
        number = float(value)
        if not math.isfinite(number) or not low <= number <= high:
            raise ValueError(f"{action} must be between {low} and {high}")
        if action in (
            "steps",
            "pattern",
            "trace-channel",
            "trace-scale",
            "scrub",
            "metric-slot",
            "metric-window",
        ) and number != int(number):
            raise ValueError(f"{action} must be an integer")
        if action == "tx-power" and number * 4 != int(number * 4):
            raise ValueError("Transmit power must use quarter-dBm steps")
        return f"{action} {number:.12g}"
    choices = {
        "app": APPS,
        "source": ("signal", "touch", "motion"),
        "mode": ("race", "duet", "repel", "field", "gravity"),
        "network": ("on", "off"),
        "mute": ("on", "off"),
        "menu": ("on", "off"),
        "help": ("on",),
        "record": ("on", "off"),
        "live": ("on", "off"),
        "freeze": ("on", "off"),
    }
    if action in choices and value in choices[action]:
        return f"{action} {value}"
    if action == "radio" and value in (
        "1-lr",
        "6-lr",
        "11-lr",
        "1-standard",
        "6-standard",
        "11-standard",
    ):
        return "radio " + value.replace("-", " ")
    if action in ("state", "save", "load", "bookmark") and value is None:
        return action
    raise ValueError(f"Unsupported gallery command: {action} {value}")


def session(root: Path, selector: str, purpose: str) -> Session:
    return Session(
        root, targets(root, selector), purpose, expected_schema=1, expected_project="gallery"
    )


def control(root: Path, selector: str, commands: list[str], *, save: bool = False) -> Path:
    with session(root, selector, "gallery-control") as live:
        for command in commands:
            live.broadcast(command)
        tempo = next((float(c.split()[1]) for c in commands if c.startswith("tempo ")), None)
        deadline = time.monotonic() + 8
        live.capture(1.3)
        if tempo is not None:
            while not all(
                abs(v["bpm"] - tempo) < 0.05 and not v["tempo_pending"]
                for v in live.latest.values()
            ):
                if time.monotonic() >= deadline:
                    raise RuntimeError("Shared tempo did not converge; inspect retained telemetry")
                live.capture(0.2)
        for command in commands:
            if command.startswith(("radio ", "tx-power ")):
                wanted = command.split()
                while not all(
                    not v.get("radio_pending", True)
                    and v["radio_ready"]
                    and (
                        v["channel"] == int(wanted[1]) and v["long_range"] == (wanted[2] == "lr")
                        if wanted[0] == "radio"
                        else abs(v["tx_power_dbm"] - float(wanted[1])) < 0.01
                    )
                    for v in live.latest.values()
                ):
                    if time.monotonic() >= deadline:
                        raise RuntimeError("Radio change did not apply; inspect retained telemetry")
                    live.capture(0.2)
        if save:
            live.broadcast("save")
        write_json(
            live.artifact / "result.json",
            {
                "status": "applied",
                "commands": commands,
                "saved": save or "save" in commands,
                "devices": live.latest,
            },
        )
        print(json.dumps(live.latest, indent=2))
        return live.artifact


def record(root: Path, selector: str, seconds: float) -> Path:
    if not 1 <= seconds <= 3600:
        raise ValueError("Record for 1–3600 seconds")
    with session(root, selector, "gallery-recording") as live:
        try:
            live.broadcast("record on")
            live.capture(seconds)
        finally:
            live.broadcast("record off")
        write_json(
            live.artifact / "recording.json",
            {
                "seconds": seconds,
                "rate_hz": 20,
                "bad_lines": live.bad_lines,
                "trace": "telemetry.jsonl",
            },
        )
        return live.artifact


def evaluate(rows: list[dict], expected: dict[str, str], *, peers: bool = True) -> dict:
    results = {}
    for name, app in expected.items():
        samples = [r for r in rows if r["board"] == name]
        values = [r["telemetry"] for r in samples]
        duration = samples[-1]["elapsed_s"] - samples[0]["elapsed_s"] if len(samples) >= 2 else 0
        rate = (values[-1]["received"] - values[0]["received"]) / duration if duration > 0 else 0
        tail = values[-10:]
        results[name] = {
            "samples": len(values),
            "state_rate_hz": round(rate, 2),
            "stable": bool(values) and len({v["session"] for v in values}) == 1,
            "rendering": len(values) >= 3 and values[-1]["frames"] > values[0]["frames"],
            "app": bool(tail) and all(v["app"] == app for v in tail),
            "fps": bool(tail) and sum(v["fps"] for v in tail) / len(tail) >= 23.5,
            "render_budget": bool(tail) and all(v["render_p95_us"] <= 40000 for v in tail),
            "input_budget": bool(tail) and all(v["input_p95_us"] <= 60000 for v in tail),
            "identity": bool(tail) and all(v["conflicts"] == 0 for v in tail),
            "peers": bool(tail) and all((v["peers"] > 0) == peers for v in tail),
            "state_delivery": not peers or (len(values) >= 3 and rate >= 4),
            "bounded_queues": bool(tail)
            and all(v["radio_drops"] == 0 and v["signal_drops"] == 0 for v in tail),
        }
    return {
        "passed": all(
            v is True
            for r in results.values()
            for k, v in r.items()
            if k not in ("samples", "state_rate_hz")
        ),
        "devices": results,
    }


def qualify(root: Path, seconds: float) -> Path:
    if not 15 <= seconds <= 300:
        raise ValueError("Soak for 15–300 seconds")
    with session(root, "all", "gallery-qualification") as live:
        names = list(live.streams)
        if len(names) != 2:
            raise ValueError(
                "This pairing-matrix qualification currently requires exactly two boards"
            )
        initial = {k: dict(v) for k, v in live.latest.items()}
        results = {}
        instrument_initial = {}
        try:
            live.broadcast("record on")
            live.broadcast("network on")
            live.capture(3.5)
            for first in APPS:
                for second in APPS:
                    print(f"Checking {first} / {second}...", flush=True)
                    expected = dict(zip(names, (first, second), strict=True))
                    for name, app in expected.items():
                        live.command(name, command_text("app", app))
                    rows = live.capture(2)
                    results[f"{first}/{second}"] = evaluate(rows, expected)
                    write_json(live.artifact / "progress.json", results)
            print("Checking menu, help and state isolation...", flush=True)
            live.broadcast("menu on")
            live.capture(0.3)
            menu_ok = all(v["menu"] >= 0 for v in live.latest.values())
            live.broadcast("help on")
            live.capture(0.3)
            help_ok = all(v["help"] >= 0 for v in live.latest.values())
            live.broadcast("menu off")
            results["navigation"] = {"passed": menu_ok and help_ok}
            for app, fields, modified in (
                ("phase-garden", {"frequency": 0.95}, {"frequency": 0.2}),
                ("polyrhythm", {"steps": 20, "pattern": 21845}, {"steps": 4}),
                ("radio-weave", {"intensity": 0.75, "source": "motion"}, {"intensity": 0.1}),
            ):
                live.broadcast(command_text("app", app))
                for key, value in fields.items():
                    live.broadcast(command_text(key, value))
                live.broadcast("save")
                for key, value in modified.items():
                    live.broadcast(command_text(key, value))
                live.broadcast("load")
                live.capture(0.4)
                check_key, expected_value = (
                    ("frequency_hz", 0.95)
                    if app == APPS[0]
                    else ("length", 20)
                    if app == APPS[1]
                    else ("intensity", 0.75)
                )
                results[f"settings/{app}"] = {
                    "passed": all(
                        abs(v[check_key] - expected_value) < 0.01 for v in live.latest.values()
                    )
                }
            print("Checking follower-requested shared tempo...", flush=True)
            for app in APPS[3:6]:
                live.broadcast(command_text("app", app))
                live.capture(0.4)
                fields = (
                    ("flow", "freeze") if app == "field-loom" else ("trace-channel", "trace-scale")
                )
                keys = (
                    ("loom_energy", "loom_frozen")
                    if app == "field-loom"
                    else ("trace_channel", "trace_scale")
                )
                instrument_initial[app] = {
                    n: dict(
                        zip(
                            fields,
                            (
                                v[keys[0]],
                                ("on" if v[keys[1]] else "off")
                                if app == "field-loom"
                                else v[keys[1]],
                            ),
                            strict=True,
                        )
                    )
                    for n, v in live.latest.items()
                }
                live.broadcast(command_text(fields[0], 0.75 if app == "field-loom" else 2))
                live.broadcast("save")
                live.broadcast(command_text(fields[0], 0.1 if app == "field-loom" else 4))
                live.broadcast("load")
                rows = live.capture(0.5)
                results[f"settings/{app}"] = {
                    "passed": all(
                        abs(v[keys[0]] - (0.75 if app == "field-loom" else 2)) < 0.01
                        for v in live.latest.values()
                    )
                }
                if app != "field-loom":
                    live.broadcast("scrub 20")
                    first = live.capture(0.5)
                    pinned = {n: v["history_cursor_age"] for n, v in live.latest.items()}
                    live.capture(0.6)
                    results[f"anchored-history/{app}"] = {
                        "passed": bool(first)
                        and all(
                            not v["history_live"] and v["history_cursor_age"] > pinned[n]
                            for n, v in live.latest.items()
                        )
                    }
                    live.broadcast("live on")
                print(f"Soaking {app}...", flush=True)
                rows = live.capture(15)
                results[f"soak/{app}"] = evaluate(rows, dict.fromkeys(names, app))
                results[f"history/{app}"] = {
                    "passed": all(v["history_samples"] == 600 for v in live.latest.values())
                }
            live.broadcast("app polyrhythm")
            live.capture(1)
            follower = max(names, key=lambda n: live.latest[n]["node"])
            live.command(follower, "tempo 137")
            live.capture(3)
            results["shared-tempo"] = {
                "passed": all(
                    abs(v["bpm"] - 137) < 0.05 and not v["tempo_pending"]
                    for v in live.latest.values()
                )
            }
            live.command(names[0], "network off")
            outage = live.capture(6)
            results["outage"] = evaluate(outage, dict.fromkeys(names, "polyrhythm"), peers=False)
            live.command(names[0], "network on")
            recovery = live.capture(3)
            results["recovery"] = evaluate(recovery, dict.fromkeys(names, "polyrhythm"))
            print(f"Soaking for {seconds:g} seconds...", flush=True)
            rows = live.capture(seconds)
            results["soak"] = evaluate(rows, dict.fromkeys(names, "polyrhythm"))
            results["clock-arrival-quality"] = {
                "passed": all(
                    abs(r["telemetry"]["clock_arrival_error_ms"]) <= 75
                    for r in rows[-20:]
                    if r["telemetry"]["leader"] != r["telemetry"]["node"]
                ),
                "scope": "Last steady arrival-based clock error <=75 ms; not audio-grade timing",
            }
            results["memory"] = {
                "passed": all(
                    max(r["telemetry"]["heap"] for r in rows if r["board"] == n)
                    - min(r["telemetry"]["heap"] for r in rows if r["board"] == n)
                    < 8192
                    for n in names
                )
            }
        finally:
            for app, devices in instrument_initial.items():
                for name, fields in devices.items():
                    live.command(name, command_text("app", app))
                    for key, value in fields.items():
                        live.command(name, command_text(key, value))
                    if app != "field-loom":
                        live.command(name, "live on")
                    live.command(name, "save")
            for name, state in initial.items():
                live.command(name, "network on")
                live.command(name, "app phase-garden")
                live.command(name, command_text("frequency", state["frequency_hz"]))
                live.command(name, command_text("coupling", state["coupling"]))
                live.command(name, command_text("mode", state["mode"].lower()))
                live.command(name, "save")
                live.command(name, "app polyrhythm")
                live.command(name, command_text("steps", state["length"]))
                live.command(name, command_text("pattern", state["pattern"]))
                live.command(name, command_text("mute", "on" if state["muted"] else "off"))
                live.command(name, "save")
                live.command(name, "app radio-weave")
                live.command(name, command_text("intensity", state["intensity"]))
                live.command(
                    name, command_text("source", ("signal", "touch", "motion")[state["source"]])
                )
                live.command(name, "save")
                live.command(name, command_text("app", state["app"]))
                live.command(name, command_text("network", "on" if state["enabled"] else "off"))
            live.command(names[0], command_text("tempo", initial[names[0]]["bpm"]))
            live.capture(2)
            live.broadcast("save")
            live.broadcast("record off")
        report = {
            "status": "passed" if all(r["passed"] for r in results.values()) else "failed",
            "checks": results,
            "final": live.latest,
            "scope": "Two-board software-visible qualification; physical gesture/appearance and audio-grade timing are separate checks",
        }
        write_json(live.artifact / "qualification.json", report)
        print(json.dumps(report, indent=2))
        return live.artifact


def probe_radio(root: Path) -> Path:
    profiles = ("1-lr", "1-standard", "6-standard", "11-standard", "6-lr", "11-lr")
    with session(root, "all", "gallery-radio-probe") as live:
        if len(live.streams) < 2:
            raise ValueError("Radio comparison requires at least two boards")
        initial = {n: dict(v) for n, v in live.latest.items()}
        if any("tx_power_dbm" not in v for v in initial.values()):
            raise ValueError("Radio probing requires gallery 0.1.2 or newer on both boards")
        trials, selected = [], None
        try:
            live.broadcast("record on")
            live.broadcast("network on")
            live.broadcast("app phase-garden")
            for power in (19.5, 8):
                live.broadcast(command_text("tx-power", power))
                for profile in profiles:
                    live.broadcast(command_text("radio", profile))
                    live.capture(2.2)
                    before = {n: v["received"] for n, v in live.latest.items()}
                    rows = live.capture(3)
                    rates = {
                        n: round((v["received"] - before[n]) / 3, 2) for n, v in live.latest.items()
                    }
                    trial = {
                        "profile": profile,
                        "tx_power_dbm": power,
                        "state_rate_hz": rates,
                        "minimum_rate_hz": min(rates.values()),
                        "radio_ready": all(v["radio_ready"] for v in live.latest.values()),
                        "worst_clock_arrival_error_ms": max(
                            abs(r["telemetry"]["clock_arrival_error_ms"]) for r in rows
                        ),
                    }
                    trials.append(trial)
                    write_json(live.artifact / "progress.json", {"trials": trials})
                    print(
                        f"{profile} at {power:g} dBm: minimum {trial['minimum_rate_hz']:g} state frames/s",
                        flush=True,
                    )
            candidates = [t for t in trials if t["radio_ready"] and t["minimum_rate_hz"] >= 4]
            if candidates:
                selected = max(
                    candidates,
                    key=lambda t: (t["minimum_rate_hz"], -t["worst_clock_arrival_error_ms"]),
                )
        finally:
            for name, state in initial.items():
                profile = (
                    selected["profile"]
                    if selected
                    else f"{state['channel']}-{'lr' if state['long_range'] else 'standard'}"
                )
                power = selected["tx_power_dbm"] if selected else state["tx_power_dbm"]
                live.command(name, command_text("tx-power", power))
                live.command(name, command_text("radio", profile))
                live.command(name, command_text("app", state["app"]))
                live.command(name, command_text("network", "on" if state["enabled"] else "off"))
            live.capture(3)
            live.broadcast("record off")
        report = {
            "status": "candidate-selected" if selected else "insufficient-delivery",
            "selected": selected,
            "trials": trials,
            "final": live.latest,
            "scope": "Measured local two-board profile comparison; full app/recovery qualification follows",
        }
        write_json(live.artifact / "radio-probe.json", report)
        print(json.dumps(report, indent=2))
        return live.artifact


def replay(root: Path, directory: Path) -> Path:
    from circle.workspace import new_run

    devices = {}
    with (directory / "telemetry.jsonl").open() as trace:
        for line in trace:
            if len(line) > 16384:
                raise ValueError("Oversized telemetry record")
            row = json.loads(line)
            value = row["telemetry"]
            if value.get("project") != "gallery":
                raise ValueError("Replay requires gallery telemetry")
            entry = devices.setdefault(
                row["board"],
                {
                    "samples": 0,
                    "apps": set(),
                    "sessions": set(),
                    "first_s": row["elapsed_s"],
                    "last_s": row["elapsed_s"],
                    "peerless_samples": 0,
                    "fps_min": float("inf"),
                    "fps_max": 0,
                    "max_clock_arrival_error_ms": 0,
                    "first_received": value["received"],
                    "last_received": value["received"],
                },
            )
            entry["samples"] += 1
            entry["apps"].add(value["app"])
            entry["sessions"].add(value["session"])
            entry["last_s"] = row["elapsed_s"]
            entry["last_received"] = value["received"]
            entry["peerless_samples"] += value["peers"] == 0
            entry["fps_min"] = min(entry["fps_min"], value["fps"])
            entry["fps_max"] = max(entry["fps_max"], value["fps"])
            entry["max_clock_arrival_error_ms"] = max(
                entry["max_clock_arrival_error_ms"], abs(value["clock_arrival_error_ms"])
            )
    for entry in devices.values():
        entry["apps"] = sorted(entry["apps"])
        entry["boot_sessions"] = len(entry.pop("sessions"))
        first_received, last_received = entry.pop("first_received"), entry.pop("last_received")
        entry["received_delta"] = (
            last_received - first_received if entry["boot_sessions"] == 1 else None
        )
        elapsed = entry.pop("last_s") - entry.pop("first_s")
        entry["observed_rate_hz"] = round((entry["samples"] - 1) / elapsed, 2) if elapsed else None
    artifact = new_run(root, "gallery-replay")
    write_json(
        artifact / "replay.json",
        {
            "source": str(directory.resolve()),
            "devices": devices,
            "scope": "Offline telemetry analysis; no reconstruction of unrecorded gestures",
        },
    )
    print(json.dumps(devices, indent=2))
    return artifact


def add_commands(commands):
    parser = commands.add_parser("gallery", help="Operate the interactive application gallery")
    actions = parser.add_subparsers(dest="gallery_command", required=True)
    actions.add_parser("list")
    actions.add_parser("radio-probe")
    radio = actions.add_parser("radio")
    radio.add_argument(
        "profile", choices=("1-lr", "6-lr", "11-lr", "1-standard", "6-standard", "11-standard")
    )
    radio.add_argument("--board", default="all")
    replay = actions.add_parser("replay")
    replay.add_argument("recording", type=Path)
    for name in ("inspect", "save", "load", "menu", "help", "bookmark"):
        action = actions.add_parser(name)
        action.add_argument("--board", default="all")
    select = actions.add_parser("select")
    select.add_argument("app", choices=APPS)
    select.add_argument("--board", default="all")
    config = actions.add_parser("configure")
    config.add_argument("--board", default="all")
    config.add_argument("--save", action="store_true")
    for name in RANGES:
        config.add_argument(
            "--" + name,
            type=int
            if name
            in (
                "steps",
                "pattern",
                "trace-channel",
                "trace-scale",
                "scrub",
                "metric-slot",
                "metric-window",
            )
            else float,
        )
    for name, options in {
        "source": ("signal", "touch", "motion"),
        "mode": ("race", "duet", "repel", "field", "gravity"),
        "mute": ("on", "off"),
        "network": ("on", "off"),
        "live": ("on", "off"),
        "freeze": ("on", "off"),
    }.items():
        config.add_argument("--" + name, choices=options)
    capture = actions.add_parser("record")
    capture.add_argument("--board", default="all")
    capture.add_argument("--seconds", type=float, default=60)
    verify = actions.add_parser("qualify")
    verify.add_argument("--seconds", type=float, default=45)


def dispatch(root: Path, args: argparse.Namespace) -> int:
    action = args.gallery_command
    if action == "list":
        print(
            json.dumps(
                {
                    "apps": APPS,
                    "navigation": "double click opens gallery; turn chooses; click selects",
                },
                indent=2,
            )
        )
        return 0
    if action == "replay":
        print(replay(root, args.recording))
        return 0
    if action == "radio-probe":
        print(probe_radio(root))
        return 0
    if action == "qualify":
        artifact = qualify(root, args.seconds)
    elif action == "record":
        artifact = record(root, args.board, args.seconds)
    else:
        if action == "configure":
            commands = [
                command_text(k, getattr(args, k.replace("-", "_")))
                for k in (*RANGES, "source", "mode", "mute", "network", "live", "freeze")
                if getattr(args, k.replace("-", "_"), None) is not None
            ]
        else:
            commands = (
                [command_text("app", args.app)]
                if action == "select"
                else [command_text("radio", args.profile)]
                if action == "radio"
                else [
                    "menu on"
                    if action == "menu"
                    else "help on"
                    if action == "help"
                    else "state"
                    if action == "inspect"
                    else action
                ]
            )
        artifact = control(root, args.board, commands, save=getattr(args, "save", False))
    print(artifact)
    if action == "qualify":
        from circle.workspace import read_json

        return 0 if read_json(artifact / "qualification.json")["status"] == "passed" else 1
    return 0
