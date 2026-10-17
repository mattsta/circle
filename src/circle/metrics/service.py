"""Single-owner metrics gateway with coalesced USB presentations and durable receipts."""

import fcntl
import json
import os
import secrets
import time
from contextlib import ExitStack
from dataclasses import asdict
from pathlib import Path

from circle.gallery import session
from circle.metrics.api import server
from circle.metrics.codec import WINDOWS, packets
from circle.metrics.collectors import SYSTEM, SystemCollector
from circle.metrics.layout import PAGE, BoardLayout, Page, parse_layout
from circle.metrics.model import MetricSpec, Store, now_ms
from circle.workspace import legacy_inventory_path, new_run, read_json, write_json


def token_path(root: Path) -> Path:
    return root / ".circle/metrics/api-token"


def get_token(root: Path, create: bool = False) -> str:
    if value := os.environ.get("CIRCLE_METRICS_TOKEN"):
        return value
    path = token_path(root)
    if create and not path.exists():
        path.parent.mkdir(parents=True, exist_ok=True)
        with open(path, "x", opener=lambda p, flags: os.open(p, flags, 0o600)) as target:
            target.write(secrets.token_urlsafe(32))
    return path.read_text().strip()


def unbound(slot: int) -> dict:
    return {
        "spec": asdict(MetricSpec(f"unbound.{slot}", "gateway", "UNBOUND", "-")),
        "value": None,
        "quality": "missing",
        "age_ms": None,
        "timestamp_ms": None,
    }


class BoundedJournal:
    """Keep current and previous trace segments; never grow production logs indefinitely."""

    def __init__(self, stream, limit: int = 8 * 1024 * 1024):
        self.stream, self.limit = stream, limit
        self.path = Path(stream.name)

    def write(self, value: str):
        size = len(value.encode())
        if size > self.limit:
            raise ValueError("Journal entry exceeds its segment capacity")
        if self.stream.tell() + size > self.limit:
            self.stream.close()
            self.path.replace(self.path.with_suffix(".previous.jsonl"))
            self.stream = self.path.open("w")
        return self.stream.write(value)

    def close(self):
        self.stream.close()

    def flush(self):
        self.stream.flush()


class Bridge:
    def __init__(self, live, store: Store, layout: dict, *, system: bool = False):
        self.live, self.store, self.layout = live, store, layout
        self.epoch = secrets.randbelow(0xFFFFFFFF) + 1
        self.revision = 0
        self.sent = {}
        self.bundles = 0
        self.boots = {}
        self.system = system

    def board_layout(self, name):
        canonical = self.live.selected[name]["inventory_id"]
        if canonical in self.layout:
            return self.layout[canonical]
        if self.system:
            return BoardLayout(
                tuple(s.id for s in SYSTEM),
                (Page("SYSTEM", "system", (0, 1, 2)), Page("NETWORK", "network", (3, 4, 5))),
                1 if self.live.latest[name].get("width", 240) > 240 else 0,
            )
        return BoardLayout(tuple(spec.id for spec in self.store.specs())[:8])

    def bindings(self, name):
        return self.board_layout(name).metrics

    def visible(self, name, telemetry):
        layout = self.board_layout(name)
        if not layout.pages:
            return (telemetry["metric_slot"],), None
        if telemetry.get("metric_config_epoch") == self.epoch:
            index = telemetry["metric_page"]
        else:
            index = (
                layout.initial_page
                if layout.initial_page is not None
                else next(
                    (
                        i
                        for i, page in enumerate(layout.pages)
                        if page.slots[0] == telemetry["metric_slot"]
                    ),
                    0,
                )
            )
        page = layout.pages[min(index, len(layout.pages) - 1)]
        return page.slots[:2], page

    def configure(self, name, telemetry):
        if self.boots.get(name) == telemetry["session"]:
            return
        layout = self.board_layout(name)
        pages = [p.packet(self.epoch, i, len(layout.pages)) for i, p in enumerate(layout.pages)]
        if not pages:
            pages = [PAGE.pack(1, self.epoch, 0, 0, 0, 0, 0, 0, 0, bytes(10))]
        for page in pages:
            self.live.command(name, "mpage " + page.hex())
        if layout.initial_page is not None:
            self.live.command(name, f"metric-page {layout.initial_page}")
        self.sent = {key: value for key, value in self.sent.items() if key[0] != name}
        self.boots[name] = telemetry["session"]

    def publish(self):
        self.revision = self.revision % 0xFFFFFFFF + 1
        for name, telemetry in list(self.live.latest.items()):
            self.configure(name, telemetry)
            metrics = self.bindings(name)
            visible, page = self.visible(name, telemetry)
            window = telemetry["metric_window"]
            at = now_ms()
            latest_values = [
                self.store.latest(metrics[slot], now=at) if slot < len(metrics) else unbound(slot)
                for slot in range(8)
            ]
            envelopes = {
                slot: self.store.envelope(metrics[slot], WINDOWS[window], now=at)
                if slot < len(metrics)
                else {"bins": [None] * 32}
                for slot in visible
            }
            bounds = None
            if page and page.kind == "network":
                first = latest_values[visible[0]]["spec"]
                if first["low"] is not None:
                    bounds = (float(first["low"]), float(first["high"]))
                else:
                    maximum = max(
                        [float(latest_values[s]["value"] or 0) for s in visible]
                        + [float(v) for s in visible for b in envelopes[s]["bins"] if b for v in b]
                        + [1]
                    )
                    bounds = (0, maximum * 1.05)
            for slot in range(8):
                latest = latest_values[slot]
                envelope = envelopes.get(slot, {"bins": [None] * 32})
                signature = (
                    metrics[slot] if slot < len(metrics) else None,
                    latest["timestamp_ms"],
                    latest["quality"],
                )
                if slot not in visible and self.sent.get((name, slot)) == signature:
                    continue
                meta, charts = packets(
                    slot,
                    self.epoch,
                    self.revision,
                    latest,
                    envelope,
                    window,
                    bounds=bounds if slot in visible else None,
                )
                self.live.command(name, "metric " + meta.hex())
                self.sent[name, slot] = signature
                if slot in visible:
                    for chunk in charts:
                        self.live.command(name, "mplot " + chunk.hex())
                    self.bundles += 1


def serve(
    root: Path,
    *,
    selector: str = "none",
    port: int = 8844,
    seconds: float = 0,
    system: bool = False,
    select: bool = False,
    layout_path: Path | None = None,
    stale_check: bool = False,
) -> Path:
    if not 0 <= seconds <= 86400 or (stale_check and (seconds < 10 or selector == "none")):
        raise ValueError(
            "Duration must be 0 (until interrupted) or <=86400 seconds; stale check needs boards and >=10 seconds"
        )
    artifact = new_run(root, "metrics-gateway")
    artifact.chmod(0o700)
    directory = root / ".circle/metrics"
    directory.mkdir(parents=True, exist_ok=True)
    directory.chmod(0o700)
    token = get_token(root, create=True)
    layout = parse_layout(read_json(layout_path) if layout_path else {})
    known_boards = {
        p["inventory_id"] for p in read_json(legacy_inventory_path(root))["artifacts"]
    }
    if set(layout) - known_boards:
        raise ValueError("Layout contains an unknown inventory ID")
    receipt = {
        "status": "starting",
        "source": "real localhost" if system else "push API",
        "transport": "USB" if selector != "none" else "host only",
        "port": port,
    }
    write_json(artifact / "gateway.json", receipt)
    with ExitStack() as stack:
        ownership = stack.enter_context((directory / "gateway.lock").open("a+"))
        try:
            fcntl.flock(ownership, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError as error:
            raise RuntimeError("A metrics gateway already owns this workspace") from error
        store = Store(directory / "history.sqlite3")
        (directory / "history.sqlite3").chmod(0o600)
        stack.callback(store.close)
        collector = SystemCollector() if system else None
        if system:
            for spec in SYSTEM:
                store.define(spec)
        for config in layout.values():
            for metric in config.metrics:
                store.spec(metric)
            for page in config.pages:
                specs = [store.spec(config.metrics[s]) for s in page.slots]
                if any(s.unit != ("B/s" if page.kind == "network" else "%") for s in specs[:2]):
                    raise ValueError(
                        "System pages require percent metrics; network pages require byte rates"
                    )
                if page.kind == "system" and any(
                    s.low is None or float(s.low) != 0 or float(s.high) != 100 for s in specs
                ):
                    raise ValueError("System utilization metrics must use a 0–100 percent range")
                if page.kind == "network" and len(specs) == 3 and specs[2].unit != "dBm":
                    raise ValueError("Network auxiliary measurement must be host Wi-Fi RSSI in dBm")
                if page.kind == "network" and (specs[0].low, specs[0].high) != (
                    specs[1].low,
                    specs[1].high,
                ):
                    raise ValueError(
                        "RX and TX must use the same explicit range, or both be automatic"
                    )
        live = (
            stack.enter_context(session(root, selector, "metrics-device-session"))
            if selector != "none"
            else None
        )
        if live:
            live.artifact.chmod(0o700)
            if any(not value.get("metric_host_wifi") for value in live.latest.values()):
                raise ValueError("Metrics gateway requires gallery 0.3.2 firmware")
            if not stale_check:
                live.trace, live.commands = (
                    BoundedJournal(live.trace),
                    BoundedJournal(live.commands),
                )
                live.stack.callback(live.trace.close)
                live.stack.callback(live.commands.close)
            live.broadcast("record on" if stale_check else "record off")
            if select:
                live.broadcast("app metrics-lens")
        bridge = Bridge(live, store, layout, system=system) if live else None
        if bridge:
            for name, value in list(live.latest.items()):
                bridge.configure(name, value)

        def device_snapshot():
            return (
                {
                    name: {
                        "bindings": bridge.bindings(name),
                        "pages": [asdict(p) for p in bridge.board_layout(name).pages],
                        "telemetry": value,
                    }
                    for name, value in live.latest.items()
                }
                if live
                else {}
            )

        http = server(store, token, port, device_snapshot)
        stack.callback(http.server_close)
        print(
            f"Metrics gateway: http://127.0.0.1:{http.server_port}; evidence: {artifact}",
            flush=True,
        )
        receipt.update(
            status="running",
            port=http.server_port,
            device_artifact=str(live.artifact) if live else None,
        )
        write_json(artifact / "gateway.json", receipt)
        start = time.monotonic()
        collect_at = start + 1
        publish_at = start + 1
        observed = {name: set() for name in live.streams} if live else {}
        observed_pages = {name: set() for name in live.streams} if live else {}
        view_stage = -1
        try:
            while not seconds or time.monotonic() - start < seconds:
                http.handle_request()
                if http.stop_requested:
                    receipt["stop_reason"] = "authenticated API request"
                    break
                tick = time.monotonic()
                if collector and tick >= collect_at:
                    store.push(collector.sample())
                    collect_at = tick + 1
                if live:
                    live.pump()
                    for name, value in live.latest.items():
                        if (
                            bridge
                            and value.get("metric_epoch") == bridge.epoch
                            and value.get("metric_plot_revision", 0) > 0
                            and value.get("metric_plot_window") == value.get("metric_window")
                            and not value.get("metric_stale", True)
                            and value.get("fps", 0) >= 23.5
                            and not value.get("radio_drops")
                            and not value.get("signal_drops")
                            and value.get("metric_visible", 1)
                            == value.get("metric_visible_fresh", 0)
                            and value.get("metric_visible", 1)
                            == value.get("metric_visible_charts", 0)
                        ):
                            observed[name].add(value["metric_window"])
                            observed_pages[name].add((value["metric_page"], value["metric_window"]))
                    if stale_check:
                        maximum_pages = max(
                            [len(bridge.board_layout(n).pages) for n in live.streams] + [1]
                        )
                        stages = 3 * maximum_pages
                        stage = min(stages - 1, int((tick - start) / max(2, seconds / stages)))
                        if stage != view_stage:
                            live.broadcast(f"metric-window {stage % 3}")
                            for name in live.streams:
                                pages = bridge.board_layout(name).pages
                                if pages:
                                    live.command(
                                        name, f"metric-page {min(len(pages) - 1, stage // 3)}"
                                    )
                            view_stage = stage
                if bridge and tick >= publish_at:
                    bridge.publish()
                    publish_at = time.monotonic() + 1
            if live and stale_check and not http.stop_requested:
                receipt["fresh_complete_windows"] = {
                    name: sorted(windows) for name, windows in observed.items()
                }
                if any(windows != {0, 1, 2} for windows in observed.values()):
                    raise RuntimeError(
                        "Not all requested metric windows rendered fresh complete charts"
                    )
                receipt["fresh_complete_pages"] = {
                    name: sorted(combinations) for name, combinations in observed_pages.items()
                }
                for name, combinations in observed_pages.items():
                    expected = {
                        (p, w)
                        for p in range(max(1, len(bridge.board_layout(name).pages)))
                        for w in range(3)
                    }
                    if not expected.issubset(combinations):
                        raise RuntimeError(
                            "Not every dashboard page/window rendered both fresh complete series"
                        )
                required_wait = 6.2
                for name, value in live.latest.items():
                    ids = bridge.bindings(name)
                    if value["metric_slot"] >= len(ids):
                        raise RuntimeError("Selected metric slot is unbound")
                    required_wait = max(
                        required_wait, store.spec(ids[value["metric_slot"]]).ttl_ms / 1000 + 0.2
                    )
                live.capture(required_wait)
                receipt["stale_after_stop"] = all(
                    value["metric_stale"] for value in live.latest.values()
                )
                if not receipt["stale_after_stop"]:
                    raise RuntimeError("A metric failed to become stale after its source TTL")
            receipt.update(
                status="stopped-by-api"
                if http.stop_requested
                else "passed"
                if stale_check
                else "stopped",
                metrics=len(store.specs()),
                bundles=bridge.bundles if bridge else 0,
                elapsed_s=round(time.monotonic() - start, 3),
                final=live.latest if live else None,
            )
        except KeyboardInterrupt:
            receipt.update(status="stopped-by-operator")
        except BaseException as error:
            receipt.update(status="failed", error=str(error))
            raise
        finally:
            if live:
                live.broadcast("record off")
            write_json(artifact / "gateway.json", receipt)
        print(json.dumps(receipt, indent=2))
    return artifact
