# Metrics gateway and tactile dashboard architecture

Deliver a host-backed Metrics Lens that reuses one observation/presentation contract for
localhost system health, service measurements, broker status and read-only P&L. Keep the
existing gallery and offline art independent of the host. Progress and evidence are recorded
in `projects/metrics-progress.json`.

## Boundaries

```mermaid
flowchart LR
  OS[Local system collector] --> Store[Typed SQLite observation store]
  Services[Service or broker adapter] --> API[Authenticated loopback push API]
  API --> Store
  Store --> Query[Freshness and min/max window queries]
  Query --> Bridge[USB presentation adapter]
  Bridge --> Lens[Metrics Lens on each dial]
  Lens -->|metric selection and window telemetry| Bridge
  Store --> Consumers[JSON clients and future graphics adapters]
```

The metric library owns identity, source, unit, exact scaled integer values, event time,
quality and TTL. The store owns history/retention. Collectors and API clients never render
or open a device. Presentation produces approximate float/byte values for small screens;
those values never become the accounting record. The bridge owns one exclusive serial
session and feeds each board independently. Firmware owns input, rendering and local expiry.

Metric definitions are immutable once registered: change the ID for a new unit, account,
currency, realized/unrealized meaning, reset convention or source. Labels are short display
names, not identity. Register no more than 32 host series and bind up to eight per dial.
Different layouts may show system health on one board and business/service data on another.

## First delivery and acceptance

1. Implement strict metric definitions and atomic sample batches. Values are decimal strings
   or integers at a declared scale, never silently rounded binary JSON floats. Reject NaN,
   unknown metrics, semantic drift, conflicting timestamps, out-of-order observations,
   excessive skew and malformed quality. An identical latest observation is idempotent.
2. Persist up to 4096 raw samples and one day of minute min/max envelopes per series in
   SQLite, with a 64 MiB database cap. Preserve extrema and leave empty bins empty. Return
   bounded 32-bin envelopes for 1 minute, 1 hour and rolling 24 hours. Minute aggregation
   is approximate in time; it does not invent a complete history for a newly started feed.
3. Add a token-authenticated HTTP JSON API bound to 127.0.0.1, bounded request size and
   socket deadlines. Definitions, sample pushes, latest values, envelopes and health have
   versioned routes. The main loop alone owns SQLite and serial; no concurrent serial
   consumers, unbounded event queue, or one animation frame per incoming sample.
4. Add the real psutil localhost collector (CPU, RAM, disk capacity used, aggregate
   network byte rates). Prime CPU counters, use elapsed monotonic time for rates and
   mark unavailable/reset counters missing. Add an SDK and example service/P&L pushes;
   synthetic data is labeled DEMO and never presented as live broker data.
5. Register Metrics Lens as app 267, separate settings `cg-metrics-v1`. Turn selects metric,
   click toggles gauge/trend, hold freezes the presentation, hold-turn/touch changes window.
   Show label, value, unit, scale, window and LIVE/WARNING/CRITICAL/STALE/MISSING/HELD.
   Source age advances even if the host repeats a snapshot or the user freezes the view.
6. Send bounded USB presentation packets through the existing correlated console. Numeric
   values and financial/service history do not enter unauthenticated ESP-NOW broadcasts.
   Gallery peers announce only Metrics Lens view settings. Four chart chunks stage a full
   min/max envelope and commit atomically; incomplete charts retain the prior full view.
7. Test transactional rollback, replay/conflict behavior, TTL, exact negative P&L, gaps,
   bounds, persistent reopen, HTTP authentication/body limits, packet conformance, chunk
   reordering/partial delivery, host epoch changes, wraparound and held-view expiration.
8. Build/deploy both identified boards with full backups. Verify all gallery pairings,
   real system updates, push ingestion, chart completion/window changes and stale-on-stop.
   Record software-visible evidence separately from human appearance/gesture review.

## Grouped dashboard revision: Gallery 0.3.1

Replace the system feed's individual metric cards with two explicit, reusable page kinds:
SYSTEM (CPU, memory, optional disk) and NETWORK (RX, TX, optional host Wi-Fi RSSI). Keep inline units
and font size 2 on the 240-pixel logical canvas. Both boards can navigate either page;
their initial pages differ. Preserve individual cards for generic API/service layouts.

The host validates typed page roles and sends an atomic bounded layout configuration.
Network series share a range. Firmware stages paired charts until both series match in
epoch, revision and window, and captures both values/charts on hold. Missing and stale
data remain explicit. Host Wi-Fi RSSI uses the same timestamped, expiring observation
contract, independent of the boards' ESP-NOW measurements.

Gallery 0.3.2 corrects the APFS disk denominator and labels CPU BUSY / MEM USED / DISK
USED. A new disk metric ID preserves the previous sealed-root-volume history without
mixing meanings. The host diagnostic command exposes byte counts and Wi-Fi status.
CoreWLAN is a pinned macOS dependency; unavailable signals remain missing. Network's
optional third slot is typed dBm and freezes/expires with other held observations.

Acceptance: portable packet/renderer tests, visible text inside the circular canvas,
both board builds, backed-up deployments, and both pages × all three windows on each
physical board with two fresh values and two complete plots. Human readability remains
a separate review; the previous release's 49 app-pairing qualification is prior evidence.

## Time-series and market semantics

Daily cumulative P&L is a gauge, not a counter to sum. Keep realized/unrealized P&L and
currencies in separate IDs. The first chart's 24H ROLL is explicitly a rolling UTC interval;
a trading-session daily chart needs an adapter-supplied exchange calendar/session boundary,
timezone, account scope and reset convention. A line crossing midnight must not silently
join different trading sessions. Min/max envelopes preserve spikes but are not OHLC bars.

An alert is a source's quality annotation on an observation. Reading or freezing an alert
does not acknowledge it at a broker. A durable alert/event inbox, acknowledgements and any
remote side effects need a separate idempotent action protocol and audit trail. This
delivery is read-only; broker credentials and private integrations stay on the host.

## Further transport and adapter stages

After the USB baseline: add a single authenticated Wi-Fi gateway transport carrying the
same presentations, then qualify Wi-Fi/ESP-NOW coexistence, reconnection and sustained
load. Do not stream raw time series through the shared art radio or join Wi-Fi networks
without installation configuration. MQTT, Prometheus/OpenTelemetry adapters, SSE, exchange
calendars, historical backfill/corrections and authenticated remote hosting are separate
extensions. They reuse definitions and query interfaces rather than changing renderers.

Metrics/data-source availability must never stop gallery navigation or offline artworks.
The first USB adapter deliberately fails the gateway on a serial/session failure and
retains evidence; it does not yet supervise each dial independently. Before unattended
operation, separate device connection lifecycles from ingestion, add bounded reconnect by
USB serial, reset per-boot presentation caches, and physically qualify unplug/reboot while
HTTP ingestion and the other dial continue. Do not hide reconnect loops behind freshness.
No host-autostart agent or background service is installed by this delivery; the named
`uv run circle metrics serve` process has a bounded-duration option and clean shutdown.
