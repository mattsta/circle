"""Named metrics service and producer commands, always entered through uv run circle."""

import json
import time
from pathlib import Path
from urllib.error import HTTPError
from urllib.parse import urlencode

from circle.metrics.client import Client
from circle.metrics.collectors import SYSTEM, SystemCollector
from circle.metrics.host import diagnostics
from circle.metrics.model import MetricSpec, now_ms
from circle.metrics.service import get_token, serve
from circle.workspace import read_json


def add_commands(commands):
    parser = commands.add_parser(
        "metrics", help="Local metrics gateway, system collector and push client"
    )
    actions = parser.add_subparsers(dest="metrics_command", required=True)
    run = actions.add_parser("serve")
    run.add_argument("--board", default="none")
    run.add_argument("--port", type=int, default=8844)
    run.add_argument("--seconds", type=float, default=0)
    run.add_argument("--system", action="store_true")
    run.add_argument("--select", action="store_true")
    run.add_argument(
        "--verify",
        "--stale-check",
        dest="stale_check",
        action="store_true",
        help="Exercise all chart windows and check expiry after stopping delivery",
    )
    run.add_argument("--layout", type=Path)
    actions.add_parser("sample-system")
    actions.add_parser(
        "diagnose-system", help="Inspect measurement sources and percentage denominators"
    )
    demo = actions.add_parser(
        "demo", help="Push explicitly synthetic service/P&L/alert examples to the local API"
    )
    demo.add_argument("--seconds", type=float, default=30)
    demo.add_argument("--url", default="http://127.0.0.1:8844")
    for name in ("health", "list", "define", "push", "series", "stop", "devices"):
        action = actions.add_parser(name)
        action.add_argument("--url", default="http://127.0.0.1:8844")
        if name == "define":
            action.add_argument("file", type=Path)
        if name in ("push", "series"):
            action.add_argument("metric")
        if name == "push":
            action.add_argument(
                "value", help="Exact decimal string, or null with --quality missing"
            )
            action.add_argument("--timestamp-ms", type=int)
            action.add_argument(
                "--quality", choices=("ok", "warning", "critical", "missing"), default="ok"
            )
        if name == "series":
            action.add_argument(
                "--window-ms", type=int, choices=(60000, 3600000, 86400000), default=60000
            )


def dispatch(root, args):
    action = args.metrics_command
    if action == "diagnose-system":
        print(json.dumps(diagnostics(), indent=2))
        return 0
    if action == "serve":
        print(
            serve(
                root,
                selector=args.board,
                port=args.port,
                seconds=args.seconds,
                system=args.system,
                select=args.select,
                layout_path=args.layout,
                stale_check=args.stale_check,
            )
        )
        return 0
    if action == "sample-system":
        collector = SystemCollector()
        time.sleep(1)
        print(
            json.dumps(
                {"definitions": [spec.__dict__ for spec in SYSTEM], "samples": collector.sample()},
                indent=2,
            )
        )
        return 0
    client = Client(get_token(root), args.url)
    try:
        if action == "demo":
            if not 1 <= args.seconds <= 3600:
                raise ValueError("Run the synthetic example for 1–3600 seconds")
            for name in ("service-latency", "pnl", "alerts"):
                client.define(MetricSpec(**read_json(root / f"examples/metrics/{name}.json")))
            print("Synthetic example only: DEMO PNL / DEMO LAT / DEMO ALERT", flush=True)
            start = time.monotonic()
            index = 0
            while time.monotonic() - start < args.seconds:
                at = now_ms()
                batch = [
                    {
                        "id": "demo.pnl.usd",
                        "timestamp_ms": at,
                        "value": f"{(index % 20 - 10) * 12.5:.2f}",
                    },
                    {
                        "id": "demo.service.latency",
                        "timestamp_ms": at,
                        "value": f"{50 + index * 17 % 400:.1f}",
                        "quality": "warning" if index % 4 == 0 else "ok",
                    },
                    {
                        "id": "demo.alerts",
                        "timestamp_ms": at,
                        "value": str(index % 3),
                        "quality": "critical" if index % 3 == 2 else "ok",
                    },
                ]
                print(json.dumps(client.request("/v1/samples", {"samples": batch})), flush=True)
                index += 1
                time.sleep(1)
            return 0
        elif action == "stop":
            result = client.request("/v1/shutdown", {})
        elif action == "devices":
            result = client.request("/v1/devices")
        elif action == "define":
            result = client.define(MetricSpec(**read_json(args.file)))
        elif action == "push":
            result = client.push(
                args.metric,
                None if args.value == "null" else args.value,
                timestamp_ms=args.timestamp_ms,
                quality=args.quality,
            )
        elif action == "series":
            result = client.request(
                "/v1/series?" + urlencode({"id": args.metric, "window_ms": args.window_ms})
            )
        else:
            result = client.request("/v1/health" if action == "health" else "/v1/metrics")
    except HTTPError as error:
        raise ValueError(error.read().decode()) from error
    print(json.dumps(result, indent=2))
    return 0
