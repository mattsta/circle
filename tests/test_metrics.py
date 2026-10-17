import json
import os
import queue
import tempfile
import threading
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock, patch
from urllib.error import HTTPError
from urllib.request import Request, urlopen

from circle.metrics.api import server
from circle.metrics.client import Client
from circle.metrics.codec import CHART, META, packets
from circle.metrics.layout import PAGE, parse_layout
from circle.metrics.model import MetricSpec, Store


class MetricsTests(unittest.TestCase):
    def test_host_disk_capacity_does_not_treat_apfs_root_as_whole_disk(self):
        from circle.metrics.host import disk_capacity

        with patch(
            "circle.metrics.host.psutil.disk_usage",
            return_value=SimpleNamespace(total=4_000_000, free=1_200_000, used=17_000, percent=1.4),
        ):
            result = disk_capacity()
        self.assertEqual(result["used_percent"], 70.0)
        self.assertEqual(result["unavailable_bytes"], 2_800_000)
        self.assertEqual(result["root_volume_percent"], 1.4)

    def test_host_wifi_never_uses_peer_radio_or_zero_as_a_signal(self):
        from circle.metrics.host import Wifi

        wifi = Wifi.__new__(Wifi)
        interface = Mock()
        interface.interfaceName.return_value = "en0"
        interface.powerOn.return_value = True
        wifi.client = Mock()
        wifi.client.interface.return_value = interface
        for value in (0, 1, -128):
            interface.rssiValue.return_value = value
            self.assertIsNone(wifi.sample()["rssi_dbm"])
        interface.rssiValue.return_value = -38
        self.assertEqual(wifi.sample()["rssi_dbm"], -38)
        interface.powerOn.return_value = False
        self.assertEqual(wifi.sample()["status"], "wifi-off")
        interface.powerOn.return_value = True
        interface.rssiValue.side_effect = RuntimeError("unavailable")
        self.assertIsNone(wifi.sample()["rssi_dbm"])

    def test_system_collector_publishes_corrected_disk_and_host_wifi_sources(self):
        from circle.metrics.collectors import SystemCollector

        with (
            patch("circle.metrics.collectors.Wifi") as wifi,
            patch("circle.metrics.collectors.disk_capacity", return_value={"used_percent": 68.8}),
            patch("circle.metrics.collectors.psutil.cpu_percent", return_value=24.5),
            patch(
                "circle.metrics.collectors.psutil.virtual_memory",
                return_value=SimpleNamespace(percent=70),
            ),
            patch(
                "circle.metrics.collectors.psutil.net_io_counters",
                side_effect=[
                    SimpleNamespace(bytes_recv=100, bytes_sent=200),
                    SimpleNamespace(bytes_recv=1100, bytes_sent=700),
                ],
            ),
            patch("circle.metrics.collectors.time.monotonic", side_effect=[1, 3]),
        ):
            wifi.return_value.sample.return_value = {"rssi_dbm": -38}
            samples = {s["id"]: s for s in SystemCollector().sample()}
        self.assertEqual(samples["system.disk_capacity_used"]["value"], "68.8")
        self.assertNotIn("system.disk", samples)
        self.assertEqual(samples["system.wifi_rssi"]["value"], "-38")
        self.assertEqual(samples["system.net_rx"]["value"], "500")
        self.assertEqual(samples["system.net_tx"]["value"], "250")

    def test_dashboard_layout_validates_groups_and_retains_legacy_lists(self):
        from circle.metrics.layout import Page

        root = Path(__file__).resolve().parents[1]
        layout = parse_layout(
            json.loads((root / "examples/metrics/system-layout.json").read_text())
        )
        self.assertEqual(len(layout["crowpanel-small"].pages), 2)
        self.assertEqual(layout["crowpanel-large"].initial_page, 1)
        packet = layout["crowpanel-small"].pages[0].packet(123, 0, 2)
        self.assertEqual(len(packet), PAGE.size)
        self.assertLessEqual(len("mpage " + packet.hex()), 90)
        self.assertEqual(parse_layout({"dial": ["cpu"]})["dial"].pages, ())
        for args in (
            ("LONG TITLE HERE", "system", (0, 1)),
            ("SYS", "bad", (0, 1)),
            ("SYS", "system", (0, 0)),
            ("NET", "network", (0, 1, 2, 3)),
            ("SYS", "system", (0, True)),
        ):
            with self.subTest(args=args), self.assertRaises(ValueError):
                Page(*args)
        with self.assertRaises(ValueError):
            parse_layout(
                {
                    "dial": {
                        "metrics": ["cpu"],
                        "pages": [{"title": "SYS", "kind": "system", "slots": [0, 1]}],
                    }
                }
            )

    def test_bridge_feeds_both_network_series_with_a_shared_scale(self):
        from circle.metrics.collectors import SYSTEM
        from circle.metrics.service import Bridge

        root = Path(__file__).resolve().parents[1]
        for spec in SYSTEM:
            self.store.define(spec)
        self.store.push(
            [
                {"id": spec.id, "timestamp_ms": self.now, "value": value}
                for spec, value in zip(
                    SYSTEM, ("10.0", "20.0", "30.0", "1000", "250", "-38"), strict=True
                )
            ],
            now=self.now,
        )

        class Live:
            selected = {"large": {"inventory_id": "crowpanel-large"}}
            latest = {
                "large": {
                    "session": 1,
                    "metric_slot": 3,
                    "metric_page": 1,
                    "metric_config_epoch": 123,
                    "metric_window": 0,
                }
            }
            commands = []

            def command(self, name, text):
                self.commands.append(text)

        live = Live()
        bridge = Bridge(
            live,
            self.store,
            parse_layout(json.loads((root / "examples/metrics/system-layout.json").read_text())),
        )
        bridge.epoch = 123
        with patch("circle.metrics.service.now_ms", return_value=self.now):
            bridge.publish()
        meta = {
            p[1]: p
            for p in (
                META.unpack(bytes.fromhex(c.split()[1]))
                for c in live.commands
                if c.startswith("metric ")
            )
        }
        chart = [
            CHART.unpack(bytes.fromhex(c.split()[1]))
            for c in live.commands
            if c.startswith("mplot ")
        ]
        self.assertEqual({p[1] for p in chart}, {3, 4})
        self.assertEqual(len(chart), 8)
        self.assertEqual(meta[3][9:11], meta[4][9:11])
        self.assertEqual(meta[3][9:11], (0, 1050))
        self.assertTrue(all(p[7:9] == (0, 1050) for p in chart))
        self.assertEqual(len([c for c in live.commands if c.startswith("mpage ")]), 2)
        default = Bridge(live, self.store, {}, system=True).board_layout("large")
        self.assertEqual([p.kind for p in default.pages], ["system", "network"])
        self.assertEqual(default.metrics, tuple(spec.id for spec in SYSTEM))

    def test_production_journal_rotates_bounded_complete_segments(self):
        from circle.metrics.service import BoundedJournal

        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "trace.jsonl"
            journal = BoundedJournal(path.open("w"), limit=32)
            for index in range(100):
                journal.write(f"{index:02d} sample\n")
                journal.flush()
            journal.close()
            self.assertTrue(path.read_text().endswith("99 sample\n"))
            for segment in (path, path.with_suffix(".previous.jsonl")):
                self.assertLessEqual(segment.stat().st_size, 32)
                self.assertTrue(segment.read_text().endswith("\n"))

    def test_gateway_bootstrap_creates_a_private_reusable_token(self):
        from circle.metrics.service import get_token, token_path

        with tempfile.TemporaryDirectory() as directory, patch.dict(os.environ, {}, clear=True):
            root = Path(directory)
            first = get_token(root, create=True)
            self.assertGreaterEqual(len(first), 32)
            self.assertEqual(first, get_token(root, create=True))
            self.assertEqual(token_path(root).stat().st_mode & 0o777, 0o600)

    def setUp(self):
        self.store = Store(":memory:")
        self.addCleanup(self.store.close)
        self.spec = MetricSpec("account.demo.pnl.usd", "demo", "DEMO PNL", "USD", 2)
        self.store.define(self.spec)
        self.now = 100_000_000

    def push(self, value="12.34", ts=None, **kwargs):
        return self.store.push(
            [
                dict(
                    id=self.spec.id,
                    timestamp_ms=self.now if ts is None else ts,
                    value=value,
                    **kwargs,
                )
            ],
            now=self.now,
        )

    def test_exact_signed_values_ttl_and_idempotent_conflict_handling(self):
        self.push("-1234567.89")
        latest = self.store.latest(self.spec.id, now=self.now + 4999)
        self.assertEqual(latest["value"], "-1234567.89")
        self.assertFalse(latest["stale"])
        self.assertTrue(self.store.latest(self.spec.id, now=self.now + 5000)["stale"])
        self.assertEqual(self.push("-1234567.89"), {"accepted": 0, "duplicates": 1})
        for value, ts in (
            ("12.34", self.now),
            ("12.34", self.now - 1),
            ("nan", self.now + 1),
            ("1.001", self.now + 1),
            (1.1, self.now + 1),
            ("1.000000000000000000000000000001", self.now + 1),
            ("1e999999999", self.now + 1),
        ):
            with self.subTest(value=value, ts=ts), self.assertRaises(ValueError):
                self.push(value, ts)
        self.assertEqual(self.store.latest(self.spec.id, now=self.now)["value"], "-1234567.89")

    def test_atomic_batch_rolls_back_good_sample_before_invalid_one(self):
        with self.assertRaises(ValueError):
            self.store.push(
                [
                    {"id": self.spec.id, "timestamp_ms": self.now, "value": "10"},
                    {"id": self.spec.id, "timestamp_ms": self.now + 1, "value": "oops"},
                ],
                now=self.now,
            )
        self.assertIsNone(self.store.latest(self.spec.id, now=self.now)["value"])

    def test_registry_conflicts_limits_and_missing_is_not_zero(self):
        self.store.define(self.spec)
        with self.assertRaises(ValueError):
            self.store.define(MetricSpec(self.spec.id, "other", "DEMO PNL", "USD"))
        for i in range(31):
            self.store.define(MetricSpec(f"test.{i}", "test", "TEST", "%"))
        with self.assertRaises(ValueError):
            self.store.define(MetricSpec("test.full", "test", "TEST", "%"))
        self.push(None, quality="missing")
        self.assertIsNone(self.store.latest(self.spec.id, now=self.now)["value"])
        self.assertEqual(
            self.store.envelope(self.spec.id, 60000, now=self.now)["bins"], [None] * 32
        )

    def test_envelope_preserves_extrema_gaps_and_raw_retention_is_bounded(self):
        for offset, value in ((-30000, "-100"), (-29999, "999"), (-29998, "3")):
            self.push(value, self.now + offset)
        bins = self.store.envelope(self.spec.id, 60000, now=self.now)["bins"]
        populated = [b for b in bins if b is not None]
        self.assertEqual(populated, [["-100.00", "999.00"]])
        self.store.db.executemany(
            "INSERT INTO samples VALUES (?,?,?,?)",
            ((self.spec.id, self.now - 10000 + i, i, "ok") for i in range(4097)),
        )
        self.store.db.commit()
        self.push("5")
        self.assertEqual(self.store.db.execute("SELECT count(*) FROM samples").fetchone()[0], 4096)

    def test_persistent_reopen_and_compact_packets_have_bounded_console_size(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "metrics.sqlite3"
            store = Store(path)
            store.define(self.spec)
            store.push([dict(id=self.spec.id, timestamp_ms=self.now, value="-12.34")], now=self.now)
            store.close()
            store = Store(path)
            try:
                latest = store.latest(self.spec.id, now=self.now + 6000)
                self.assertTrue(latest["stale"])
                meta, charts = packets(
                    7, 42, 1, latest, store.envelope(self.spec.id, 60000, now=self.now + 6000), 0
                )
                self.assertEqual(len(meta), 41)
                self.assertEqual(META.unpack(meta)[0:2], (1, 7))
                self.assertLessEqual(len("metric " + meta.hex()), 90)
                self.assertEqual(len(charts), 4)
                self.assertTrue(
                    all(
                        len(c) == CHART.size == 37 and len("mplot " + c.hex()) <= 90 for c in charts
                    )
                )
            finally:
                store.close()

    def test_http_auth_validation_and_sdk_push(self):
        with self.assertRaises(ValueError):
            Client("test-token", "http://external.example")
        ready = queue.Queue()
        stop = threading.Event()

        def run():
            store = Store(":memory:")
            try:
                http = server(store, "test-token", 0)
            except OSError as error:
                ready.put(error)
                store.close()
                return
            ready.put(http.server_port)
            try:
                while not stop.is_set():
                    http.handle_request()
            finally:
                http.server_close()
                store.close()

        thread = threading.Thread(target=run)
        thread.start()
        self.addCleanup(lambda: (stop.set(), thread.join(3)))
        port = ready.get(timeout=3)
        if isinstance(port, Exception):
            raise port
        url = f"http://127.0.0.1:{port}"
        with self.assertRaises(HTTPError) as error:
            urlopen(url + "/v1/health", timeout=3)
        self.assertEqual(error.exception.code, 401)
        client = Client("test-token", url)
        client.define(self.spec)
        self.assertEqual(client.push(self.spec.id, "-1.23")["accepted"], 1)
        response = client.request("/v1/metrics")
        self.assertEqual(response["metrics"][0]["value"], "-1.23")
        self.assertFalse(response["metrics"][0]["stale"])
        malformed = Request(
            url + "/v1/samples",
            json.dumps({"samples": []}).encode(),
            headers={"Authorization": "Bearer test-token", "Content-Type": "application/json"},
        )
        with self.assertRaises(HTTPError) as error:
            urlopen(malformed, timeout=3)
        self.assertEqual(error.exception.code, 400)
        origin = Request(
            url + "/v1/health",
            headers={"Authorization": "Bearer test-token", "Origin": "https://other.example"},
        )
        with self.assertRaises(HTTPError) as error:
            urlopen(origin, timeout=3)
        self.assertEqual(error.exception.code, 403)
