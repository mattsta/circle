# Metrics Lens and local ingestion guide

Metrics Lens is a host-backed gallery application. The Python gateway accepts typed
observations, persists bounded history and feeds the boards through their existing USB
connections. You can leave other boards in an artwork or navigate away at any time.
The ESP-NOW art group does not carry your metric values. No broker is connected by default.

## Run the real localhost example

```sh
uv run circle metrics sample-system
uv run circle metrics serve --system --board all --select --layout examples/metrics/system-layout.json
```

The first command prints one real sample. The second keeps the gateway running until
Ctrl-C; add `--seconds 60` for a bounded run. `--board none` runs just the host/API.
`uv run circle metrics stop` stops the gateway through its authenticated local API.
Without `--select`, the gateway leaves the selected gallery apps alone. Opening USB may
reset the boards; saved app selection/settings return and volatile artwork/history restarts.
The gateway owns the serial ports exclusively while it runs. Use its HTTP API alongside
it; stop it before flashing or using another serial operator.
`uv run circle metrics devices` inspects the gateway's cached device telemetry and bindings
without trying to open those serial ports again.

The psutil collector measures CPU busy %, RAM used %, disk capacity used %,
and aggregate network received/sent bytes per second, plus host Wi-Fi RSSI on macOS.
CPU measurement is primed first;
counter resets/unavailable network readings are marked missing. Network rate uses actual
elapsed monotonic time. The collector targets one second, while bounded device forwarding
and requests can lengthen that cadence. No temperature, pressure or other sensor is invented.
Dependency: [psutil 7.2.2](https://pypi.org/project/psutil/7.2.2/), pinned in the uv lockfile.
macOS Wi-Fi uses the pinned CoreWLAN PyObjC wrapper through Apple's native API; it does
not record SSIDs/BSSIDs or scan for nearby networks. Unsupported/unavailable Wi-Fi is
missing, never a zero-dBm signal or a substituted board-radio measurement.

The percentage meanings are explicit:

- CPU BUSY: aggregate busy time across logical CPUs over the sample interval.
- MEM USED: `100 * (total - available) / total`, excluding readily available memory/cache.
- DISK USED: `100 * (total - available disk bytes) / total`, meaning capacity unavailable
  to this user. Includes APFS sibling volumes and reservations; not Finder purgeable-space
  estimates. macOS root-volume `disk_usage('/').percent` describes the sealed System
  volume and can misleadingly show about 1% for this dashboard. The corrected metric is
  `system.disk_capacity_used`; the old `system.disk` history is preserved separately.

`uv run circle metrics diagnose-system` prints the raw denominator/available-byte counts,
the old root-volume percentage for comparison, and host Wi-Fi interface/RSSI/status.

## Device controls and display

Double-click opens the gallery; choose **METRICS LENS**. Turn selects a page.
Click switches gauge/trend. Hold freezes the currently displayed observation and chart;
hold again releases it. Hold-turn or a new touch changes the time window: 1 MIN, 1 HOUR,
24H ROLL. Changing page/window exits hold. Each board owns its view independently.

The system feed gives both boards two pages. SYSTEM combines CPU and memory, each with
its own trend or gauge, plus disk utilization. NETWORK combines received (RX) and sent
(TX) byte rates, each with its own trend or gauge, plus host WIFI RSSI. Units sit beside values;
there is no separate unit row. The small board starts on SYSTEM and the large on NETWORK.
`--system` uses these pages even without the explicit example layout.

CPU and memory use fixed 0–100% bounds. RX and TX share one scale calculated from both
series, so their chart heights can be compared. Paired charts commit together only when
both complete presentations match. WIFI measures the submitting host's Wi-Fi interface
in dBm (`system.wifi_rssi`); RX/TX remain aggregate host rates across all interfaces.
Unavailable Wi-Fi shows WIFI N/A; expired data shows WIFI STALE.
Hold freezes both metric values, their charts and the auxiliary disk/Wi-Fi observation.

The screen shows labels, values with inline units, window and data status.
Normal values use your identity color; source warnings are yellow and critical values red.
STALE/MISSING are gray; a held expired value says HELD OLD. A gauge clamps to its bounds,
while its numeric value remains visible. Trend charts show 32 min/max envelopes, preserving
observed spikes; missing bins remain gaps. The gauge and plot use the same displayed range.
Large numbers use k/M/G/T suffixes; very small nonzero values use scientific notation.
The host retains exact decimal values; the small display uses approximate float/byte values.

Save Settings retains metric slot, window and gauge/trend preference. It does not retain
data or a held observation. A disconnected or stopped host leaves the last value visible
but marked stale after its declared TTL. A newly started feed has sparse history, not
fabricated backfill. Plain metric-list layouts retain individual metric cards and leave
unused slots explicitly UNBOUND.

## Configure grouped pages

Each board's JSON layout can be a plain list of metric IDs, or an object with `metrics`,
`pages` and optional `initial_page`. For example:

```json
{
  "metrics": [
    "system.cpu",
    "system.memory",
    "system.disk_capacity_used",
    "system.net_rx",
    "system.net_tx",
    "system.wifi_rssi"
  ],
  "pages": [
    { "title": "SYSTEM", "kind": "system", "slots": [0, 1, 2] },
    { "title": "NETWORK", "kind": "network", "slots": [3, 4, 5] }
  ],
  "initial_page": 0
}
```

Page roles are explicit, never inferred from labels. A system page takes CPU and memory
percentages, with an optional disk percentage; all use 0–100 bounds. A network page takes
RX then TX in `B/s`, with matching explicit bounds or both auto-scaled, and optional host
Wi-Fi RSSI in `dBm` as the third slot. Up to four pages
can reference eight metric slots. Titles use at most ten printable ASCII characters.
Page configuration travels over USB and commits only when the complete layout arrives.

## Register and push an example service metric

While the gateway is running, use another terminal:

```sh
uv run circle metrics health
uv run circle metrics define examples/metrics/service-latency.json
uv run circle metrics push demo.service.latency 83.4
uv run circle metrics push demo.service.latency 250.0 --quality warning
uv run circle metrics list
uv run circle metrics series demo.service.latency --window-ms 60000
```

These are clearly labeled synthetic examples. For a real adapter, register a new definition
with your source/metric ID and use the original measurement timestamp. The push command
defaults to the current time for a measurement taken now; `--timestamp-ms` supplies event
time. Repeated receipt never makes an old observation fresh. Values are decimal strings
or JSON integers; binary JSON floats are rejected rather than rounded silently.

Definitions are immutable: changing source, currency, unit, precision, bounds or TTL needs
a new versioned ID. Use `--quality missing` with value `null` when the measurement is absent.
Qualities are ok, warning, critical and missing. No threshold, trade, or acknowledgement
action is inferred from a value.

## P&L and alert examples

```sh
uv run circle metrics define examples/metrics/pnl.json
uv run circle metrics define examples/metrics/alerts.json
uv run circle metrics push demo.pnl.usd -125.50
uv run circle metrics push demo.pnl.usd 342.75
uv run circle metrics push demo.alerts 2 --quality critical
uv run circle metrics series demo.pnl.usd --window-ms 86400000
```

After registering the three example definitions, restart with `--system --board all
--select --layout examples/metrics/service-layout.json` to put service examples on the
large board and system metrics on the small one. Push new example observations to renew
their TTLs. These commands do not contact a broker or supply real P&L.
`uv run circle metrics demo --seconds 30` supplies all three explicitly labeled synthetic
feeds through the HTTP API for a bounded interaction test.

P&L should be a cumulative gauge with explicit account, currency, realized/unrealized
meaning and session boundary. Do not sum consecutive cumulative readings. 24H ROLL is a
rolling interval, not the current exchange trading day; session-calendar support is a
later adapter. Minute history preserves extrema but is not an OHLC/candlestick feed.

## Python producer SDK and JSON API

```python
from pathlib import Path
from circle.metrics.client import Client
from circle.metrics.model import MetricSpec
from circle.metrics.service import get_token

client = Client(get_token(Path.cwd()))
client.define(MetricSpec("myservice.latency", "myservice", "API LAT", "ms", scale=1))
client.push("myservice.latency", "83.4", timestamp_ms=measurement_timestamp_ms)
```

The service binds `127.0.0.1:8844`. Every route requires `Authorization: Bearer TOKEN`.
The named client reads `CIRCLE_METRICS_TOKEN` or `.circle/metrics/api-token`; the generated
token and SQLite history live in a private ignored directory. The token is not printed or
sent to the boards. The API accepts service clients, with no browser-origin or CORS access.

| Route             | Body or query                                                                               | Result                                                       |
| ----------------- | ------------------------------------------------------------------------------------------- | ------------------------------------------------------------ |
| GET /v1/health    | —                                                                                           | Gateway and registry health                                  |
| GET /v1/metrics   | —                                                                                           | Definitions, exact latest values, source age and stale state |
| GET /v1/devices   | —                                                                                           | Cached board telemetry and metric bindings                   |
| POST /v1/metrics  | MetricSpec fields                                                                           | Register definition idempotently                             |
| POST /v1/samples  | `{"samples":[{"id":"myservice.latency","timestamp_ms":123,"value":"83.4","quality":"ok"}]}` | Atomic batch of 1–32 observations                            |
| GET /v1/series    | `id=...&window_ms=60000`                                                                    | 32 min/max bins, gaps, start/end and aggregation description |
| POST /v1/shutdown | `{}`                                                                                        | Stop the gateway cleanly                                     |

The example timestamp 123 illustrates the schema; real pushes must use current epoch
milliseconds (within one retained day and five seconds of future skew). An identical latest
timestamp/value/quality is idempotent. An older or conflicting observation rejects the batch.
Bodies are capped at 32 KiB. Registry capacity is 32 metrics; each board binds eight.
Raw history is capped at 4096 points per metric, with one day of minute envelopes and a
64 MiB SQLite cap. A full/unavailable store does not acknowledge a successful batch.
Normal operation records device telemetry at 1 Hz and caps each command/telemetry journal
at two 8 MiB segments. Verification uses a finite 20 Hz trace. Evidence directories remain
separate per run; immutable releases and backups are never deleted by the gateway.

## Verification and expansion

```sh
uv run circle metrics serve --system --board all --select --seconds 45 --verify
```

Verification cycles both pages through all three windows, observes both fresh values and
complete paired charts and then stops
delivery long enough to check stale indicators. It changes view windows and retains a
receipt and device trace under `.circle/runs`. Human review still covers physical controls,
readability, scale clarity and perceived animation. The [architecture plan](metrics-plan.md)
tracks future authenticated Wi-Fi, service adapters, calendars, backfill and alert actions.
No launch agent, autostart service or credential-bearing broker connector is installed.
In this first adapter, USB disconnect/reboot or an unacknowledged device command stops the
gateway with a failure receipt. Stored history survives; restart the same named serve
command after reconnecting. Independent device supervision/automatic reconnect is queued
before unattended deployment. The artwork on a still-powered board remains navigable.
