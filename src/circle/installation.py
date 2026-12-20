"""Installation operation with bounded streams, correlated replies and durable recordings."""

import argparse
import json
import math
import secrets
import time
from collections import deque
from contextlib import ExitStack
from pathlib import Path

from circle.discovery import discover
from circle.operations import device_lock, require_package
from circle.workspace import board, connected_port, local_inventory, new_run, read_json, write_json

MODES = ("race", "duet", "repel", "field", "gravity")
PRESETS = (*MODES, "garden", "quiet")
RANGES = {"frequency": (0.05, 4), "coupling": (0, 1), "hue": (0, 1), "brightness": (0, 0.3)}


def command_text(action: str, value: str | float | int | None = None) -> str:
    if action in RANGES:
        number = float(value)
        low, high = RANGES[action]
        if not math.isfinite(number) or not low <= number <= high:
            raise ValueError(f"{action} must be between {low} and {high}")
        return f"{action} {number:.6g}"
    choices = {
        "mode": MODES,
        "preset": PRESETS,
        "network": ("on", "off"),
        "record": ("on", "off"),
        "csi": ("on", "off"),
    }
    if action in choices and value in choices[action]:
        return f"{action} {value}"
    if action in ("identity", "group"):
        number = int(str(value))
        if not (1 <= number <= 65534 if action == "identity" else 0 <= number <= 0xFFFFFFFF):
            raise ValueError("Identity or group is outside its unsigned integer range")
        return f"{action} {number}"
    if action in ("save", "load", "calibrate", "pulse", "state", "restart") and value is None:
        return action
    if action == "radio" and value in (
        "1-lr",
        "6-lr",
        "11-lr",
        "1-standard",
        "6-standard",
        "11-standard",
        "1-csi",
    ):
        return "radio " + str(value).replace("-", " ")
    if action == "outage" and value is None:
        return "offline 5000"
    raise ValueError(f"Unsupported {action} value: {value}")


def targets(root: Path, selector: str) -> dict[str, dict]:
    if selector == "all":
        serials = {device.serial.upper() for device in discover() if device.serial}
        selected = {
            p["inventory_id"]: board(root, p["inventory_id"])
            for p in local_inventory(root)["artifacts"]
            if p["usb_serial"] in serials
        }
    else:
        selected = {name: board(root, name) for name in selector.split(",")}
    if not selected or len({p["usb_serial"] for p in selected.values()}) != len(selected):
        raise ValueError("Select at least one connected, distinct inventory device")
    return selected


class Session:
    def __init__(
        self,
        root: Path,
        selected: dict[str, dict],
        purpose: str,
        *,
        expected_schema: int = 2,
        expected_project: str | None = None,
    ):
        self.root, self.selected = root, selected
        self.artifact = new_run(root, purpose)
        self.latest: dict[str, dict] = {}
        self.replies = deque(maxlen=64)
        self.streams = {}
        self.buffers = {name: bytearray() for name in selected}
        self.stack = ExitStack()
        self.start = time.monotonic()
        self.bad_lines = 0
        self.expected_schema, self.expected_project = expected_schema, expected_project

    def __enter__(self):
        require_package("pyserial", "3.5")
        import serial

        try:
            self.trace = self.stack.enter_context((self.artifact / "telemetry.jsonl").open("w"))
            self.commands = self.stack.enter_context((self.artifact / "commands.jsonl").open("w"))
            metadata = {}
            for name, profile in self.selected.items():
                self.stack.enter_context(device_lock(self.root, profile))
                stream = serial.Serial(port=None, baudrate=115200, timeout=0, exclusive=True)
                stream.dtr = False
                stream.rts = False
                stream.port = connected_port(profile)
                stream.open()
                self.stack.callback(stream.close)
                self.streams[name] = stream
                ledger = (
                    self.root
                    / ".circle/devices"
                    / (profile["usb_serial"].replace(":", "-") + ".json")
                )
                history = read_json(ledger).get("history", []) if ledger.exists() else []
                metadata[name] = {
                    "usb_serial": profile["usb_serial"],
                    "port": stream.port,
                    "expected_release_from_history": history[-1]["release_id"] if history else None,
                }
            write_json(self.artifact / "targets.json", metadata)
            self.await_startup()
            if any(
                v.get("state_schema") != self.expected_schema
                or (self.expected_project and v.get("project") != self.expected_project)
                for v in self.latest.values()
            ):
                raise RuntimeError(
                    "Connected firmware does not match this operator's project/schema"
                )
            return self
        except BaseException as error:
            write_json(
                self.artifact / "failure.json",
                {
                    "status": "startup failed",
                    "error_type": type(error).__name__,
                    "message": str(error),
                    "trace": "telemetry.jsonl",
                },
            )
            print(f"Startup evidence retained: {self.artifact}", flush=True)
            self.stack.close()
            raise

    def await_startup(self):
        for attempt in range(2):
            deadline = time.monotonic() + 8
            while len(self.latest) < len(self.streams) and time.monotonic() < deadline:
                self.pump()
            missing = [name for name in self.streams if name not in self.latest]
            if not missing:
                return
            if attempt == 0:
                write_json(
                    self.artifact / "startup-recovery.json",
                    {
                        "reopened": missing,
                        "reason": "No complete telemetry during initial handshake; one bounded retry",
                    },
                )
                for name in missing:
                    stream = self.streams[name]
                    stream.close()
                    stream.port = connected_port(self.selected[name])
                    self.buffers[name].clear()
                    stream.open()
        raise RuntimeError("Timed out waiting for telemetry after one startup-port recovery")

    def __exit__(self, *args):
        if args[0] is not None:
            write_json(
                self.artifact / "failure.json",
                {
                    "status": "failed or interrupted",
                    "error_type": args[0].__name__,
                    "message": str(args[1]),
                    "trace": "telemetry.jsonl",
                },
            )
            print(f"Operation evidence retained: {self.artifact}", flush=True)
        self.stack.close()

    def pump(self) -> list[dict]:
        rows = []
        for name, stream in self.streams.items():
            buffer = self.buffers[name]
            buffer.extend(stream.read(4096))
            while b"\n" in buffer:
                line, _, rest = buffer.partition(b"\n")
                buffer[:] = rest
                try:
                    value = json.loads(line)
                except ValueError, UnicodeError:
                    self.bad_lines += 1
                    continue
                if not isinstance(value, dict):
                    continue
                if value.get("type") == "reply":
                    self.replies.append((name, value))
                    self.commands.write(json.dumps({"board": name, "reply": value}) + "\n")
                elif value.get("project") == (self.expected_project or "phase-garden"):
                    row = {
                        "board": name,
                        "elapsed_s": round(time.monotonic() - self.start, 4),
                        "telemetry": value,
                    }
                    self.latest[name] = value
                    rows.append(row)
                    self.trace.write(json.dumps(row) + "\n")
            if len(buffer) > 8192:
                self.bad_lines += 1
                buffer.clear()
        self.trace.flush()
        self.commands.flush()
        time.sleep(0.005)
        return rows

    def command(self, name: str, text: str) -> dict:
        if "\n" in text or not text.isascii() or len(text) > 90:
            raise ValueError("Invalid console command")
        session = self.latest[name]["session"]
        request = secrets.randbelow(0xFFFFFFFF) + 1
        wire = f"@{request}:{session} {text}\n".encode()
        self.commands.write(
            json.dumps({"board": name, "request_id": request, "session": session, "command": text})
            + "\n"
        )
        for attempt in range(3):
            self.streams[name].write(wire)
            deadline = time.monotonic() + 1
            while time.monotonic() < deadline:
                self.pump()
                for source, reply in self.replies:
                    if source != name or reply.get("request_id") != request:
                        continue
                    if reply.get("session") != session or not reply.get("ok"):
                        raise RuntimeError(f"{name} rejected {text}: {reply}")
                    return reply
                if self.latest[name]["session"] != session:
                    raise RuntimeError(
                        "Device rebooted; command outcome requires inspection, not replay in a new session"
                    )
        raise RuntimeError(f"No application acknowledgement from {name} for {text}")

    def broadcast(self, text: str) -> None:
        for name in self.streams:
            self.command(name, text)

    def capture(self, seconds: float) -> list[dict]:
        rows = deque(maxlen=12000)
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            rows.extend(self.pump())
        return list(rows)


def control(root: Path, selector: str, commands: list[str], save: bool = False) -> Path:
    with Session(root, targets(root, selector), "installation-control") as session:
        for text in commands:
            session.broadcast(text)
        if save:
            session.broadcast("save")
        if not any(
            text.startswith(("identity ", "group ")) or text == "restart" for text in commands
        ):
            session.capture(1.2)
        write_json(
            session.artifact / "result.json",
            {"status": "applied", "commands": commands, "saved": save, "devices": session.latest},
        )
        print(json.dumps(session.latest, indent=2))
        return session.artifact


def record(root: Path, selector: str, seconds: float, rate: int) -> Path:
    if not 1 <= seconds <= 3600 or rate not in (1, 20):
        raise ValueError("Record for 1–3600 seconds at 1 or 20 Hz")
    with Session(root, targets(root, selector), "installation-recording") as session:
        try:
            if rate == 20:
                session.broadcast("record on")
            session.capture(seconds)
        finally:
            if rate == 20:
                session.broadcast("record off")
        write_json(
            session.artifact / "recording.json",
            {
                "status": "completed",
                "seconds": seconds,
                "requested_rate_hz": rate,
                "bad_lines": session.bad_lines,
                "trace": "telemetry.jsonl",
            },
        )
        return session.artifact


def replay(root: Path, directory: Path) -> Path:
    path = directory / "telemetry.jsonl"
    stats = {}
    with path.open() as stream:
        for line in stream:
            if len(line) > 16384:
                raise ValueError("Oversized telemetry record")
            row = json.loads(line)
            value, name = row["telemetry"], row["board"]
            entry = stats.setdefault(
                name,
                {
                    "samples": 0,
                    "modes": set(),
                    "sessions": set(),
                    "fps": [],
                    "rssi": [],
                    "first": value,
                    "last": value,
                },
            )
            entry["samples"] += 1
            entry["modes"].add(value.get("mode"))
            entry["sessions"].add(value["session"])
            entry["last"] = value
            entry["fps"].append(float(value["fps"]))
            if value.get("rssi_valid"):
                entry["rssi"].append(float(value["rssi_dbm"]))
    summary = {}
    for name, entry in stats.items():
        summary[name] = {
            "samples": entry["samples"],
            "modes": sorted(m for m in entry["modes"] if m),
            "boot_sessions": len(entry["sessions"]),
            "fps_range": [min(entry["fps"]), max(entry["fps"])],
            "rssi_range_dbm": [min(entry["rssi"]), max(entry["rssi"])] if entry["rssi"] else None,
            "render_p95_us": entry["last"].get("render_p95_us"),
            "received_delta": entry["last"]["received"] - entry["first"]["received"]
            if len(entry["sessions"]) == 1
            else None,
        }
    artifact = new_run(root, "installation-replay")
    write_json(
        artifact / "replay.json",
        {
            "source": str(directory.resolve()),
            "scope": "Offline replay analysis of recorded telemetry; no physical device or reconstructed input events",
            "devices": summary,
        },
    )
    print(json.dumps(summary, indent=2))
    return artifact


def add_commands(commands) -> None:
    installation = commands.add_parser(
        "installation", help="Operate, record and qualify the installation"
    )
    actions = installation.add_subparsers(dest="installation_command", required=True)
    for action, choices in (("mode", MODES), ("preset", PRESETS)):
        parser = actions.add_parser(action)
        parser.add_argument("value", choices=choices)
        parser.add_argument("--board", default="all")
        parser.add_argument("--save", action="store_true")
    inspect = actions.add_parser("inspect")
    inspect.add_argument("--board", default="all")
    configure = actions.add_parser("configure")
    configure.add_argument("--board", default="all")
    for name in RANGES:
        configure.add_argument("--" + name, type=float)
    configure.add_argument("--network", choices=("on", "off"))
    configure.add_argument("--save", action="store_true")
    commission = actions.add_parser("commission")
    commission.add_argument("--board", required=True)
    identity = commission.add_mutually_exclusive_group(required=True)
    identity.add_argument("--node-id", type=int)
    identity.add_argument("--group", type=int)
    calibration = actions.add_parser("calibrate")
    calibration.add_argument("--board", default="all")
    calibration.add_argument("--seconds", type=float, default=12)
    recording = actions.add_parser("record")
    recording.add_argument("--board", default="all")
    recording.add_argument("--seconds", type=float, default=60)
    recording.add_argument("--rate", type=int, choices=(1, 20), default=20)
    playback = actions.add_parser("replay")
    playback.add_argument("recording", type=Path)
    simulation = actions.add_parser("simulate")
    simulation.add_argument("--nodes", type=int, default=16)
    simulation.add_argument("--seconds", type=float, default=12)
    simulation.add_argument("--loss", type=float, default=0.1)
    simulation.add_argument("--seed", type=int, default=1)
    simulation.add_argument("--mode", choices=MODES, default="duet")
    qualification = actions.add_parser("qualify")
    qualification.add_argument("--seconds", type=float, default=60)
    research = actions.add_parser("research-csi")
    research.add_argument("--seconds", type=float, default=15)


def dispatch(root: Path, args: argparse.Namespace) -> int:
    action = args.installation_command
    if action == "simulate":
        from circle.group_simulation import simulate_group

        artifact = simulate_group(
            root,
            nodes=args.nodes,
            seconds=args.seconds,
            loss=args.loss,
            seed=args.seed,
            mode=args.mode,
        )
    elif action == "replay":
        artifact = replay(root, args.recording)
    elif action in ("qualify", "research-csi"):
        from circle.qualification import qualify, research_csi

        artifact = (
            qualify(root, args.seconds) if action == "qualify" else research_csi(root, args.seconds)
        )
        print(artifact)
        return 0 if read_json(artifact / "qualification.json")["status"] == "passed" else 1
    elif action == "record":
        artifact = record(root, args.board, args.seconds, args.rate)
    elif action == "calibrate":
        if not 11 <= args.seconds <= 60:
            raise ValueError("Allow 11–60 seconds for calibration")
        with Session(root, targets(root, args.board), "installation-calibration") as session:
            session.broadcast("calibrate")
            session.capture(args.seconds)
            write_json(
                session.artifact / "calibration.json",
                {
                    "devices": session.latest,
                    "status": "accepted"
                    if all(v.get("calibration_accepted") for v in session.latest.values())
                    else "insufficient signal variation; previous calibration retained",
                },
            )
            artifact = session.artifact
            print(json.dumps(session.latest, indent=2))
    else:
        if action in ("mode", "preset"):
            texts = [command_text(action, args.value)]
        elif action == "configure":
            texts = [
                command_text(name, getattr(args, name))
                for name in (*RANGES, "network")
                if getattr(args, name) is not None
            ]
            if not texts and not args.save:
                raise ValueError("Configure at least one setting or request --save")
        elif action == "commission":
            if args.board == "all" or "," in args.board:
                raise ValueError("Commission one physical device at a time")
            texts = (
                [command_text("identity", args.node_id)]
                if args.node_id is not None
                else [command_text("group", args.group)]
            )
        else:
            texts = ["state"]
        artifact = control(root, args.board, texts, getattr(args, "save", False))
    print(artifact)
    return 0
