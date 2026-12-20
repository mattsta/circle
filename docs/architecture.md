# Circle architecture

Circle keeps animation and direct interaction on each display. The Python host handles
USB discovery, firmware builds, deployment, operator commands, recordings and metrics.
The six local gallery instruments continue running when the host disconnects.

## Applications and navigation

The gallery shell owns the board adapter, input routing, navigation, radio discovery,
sensor acquisition and clock. Each application owns its model, renderer, controls,
settings namespace and state codec. Application IDs and firmware targets are defined in
[the catalog](../projects/catalog.json).

A double click opens the gallery. A single click waits briefly to distinguish it from
a double click, and holding while turning suppresses a click on release. Menu and help
gestures belong to navigation rather than the obscured application. The clock and radio
continue while a menu is open.

Switching applications clears held input ownership and announces a new active visit.
Inactive applications retain bounded state but do not render or transmit application
snapshots. Visit and session checks reject delayed packets from an earlier activation.
Returning to an app resumes its in-memory model. Reboot restores the selected app and
explicitly saved settings, while transient touches and history start empty.

The shell and each app use separate persistence namespaces. Standalone Phase Garden
presets are separate from gallery presets. Node and group identities are shared through
`circle-node-v1`; see [device identities](development.md#device-identities).

## Board adapters and rendering

The small board uses a GC9A01 SPI panel, LovyanGFX and a CST816D touch controller. GPIO 1
and GPIO 2 must be high to enable its display rails. Its encoder uses channel order
[45, 42]. The large board uses an ST7701 RGB panel through Arduino GFX, with encoder
order [4, 42]. Both adapters normalize inputs before application logic uses them.

Artwork uses a 240-pixel logical canvas, scaled to 480 pixels on the large display.
Animation advances in elapsed time independently of drawing and serial reporting, with
bounded integration after stalls. Rendering targets 25 frames per second. Radio callbacks
copy packets into fixed queues; application code consumes them outside the callbacks.

Phase Garden keeps oscillator phase, presentation rotation and Gravity particles in
separate state. Its 64 particles use softened attraction, bounded speed and circular
boundaries. Field Loom keeps 48 particles with short trails and transmits attractor
controls rather than particle arrays. The [animation design](animation-design.md)
explains continuous rotation, closed contours and parameter easing.

## Radio state and group clock

[Circle Wire](../protocol/wire-v1.json) carries an application ID, sender, boot session,
sequence, message kind and monotonic timestamp. Frames have a 22-byte header, a two-byte
CRC and at most 226 payload bytes, keeping the complete frame within 250 bytes.
The Python and C++ codecs are checked together by `uv run circle protocol check`.

The generic Python serial adapter uses binary COBS framing. The device console instead
uses JSON telemetry and correlated text commands; use the gallery and installation
commands for that console rather than connecting the binary adapter to it.

Gallery discovery advertises the group, node, boot session, active app, visit and display
extent. The runtime holds at most 16 participants, including the local board. Compatible
applications exchange snapshots directly over ESP-NOW. Application state expires after
500 ms and gallery membership after five seconds. Stale peers stop influencing the
local simulation; animation continues with local state.

State snapshots replace older state. Commands use correlated replies, bounded retries
and duplicate suppression. A retry keeps its request ID and expected boot session.
ESP-NOW send completion is separate from application acknowledgement. CRC detects
corruption; group discovery does not authenticate participants or carry service secrets.

Both boards must use the same channel and PHY profile. Radio settings support channels
1, 6 and 11 with standard or long-range operation. Radio Weave and Field mode consume
filtered received signal strength, including its age and availability. RSSI represents
relative signal strength, not distance or direction.

The group clock chooses the lowest present node ID as leader, regardless of its active
app. Followers estimate arrival error and correct gradually without rewinding. A local
clock continues during disconnection. Polyrhythm uses this clock for visual sixteenth-note
steps and independent track lengths; it does not generate audio.

## Measurement history

Sensor acquisition runs at 10 Hz independently of the selected application. A fixed
600-sample ring holds approximately one minute of local readings for Time Microscope
and Sensor Observatory. Channels include radio strength, dial activity, normalized touch
radius, peer count and follower clock error. Missing measurements remain gaps.

View state is separate from acquisition. Holding anchors a sample while new readings
arrive. When the ring overwrites that sample, the view reports expiry and clamps to the
oldest retained reading. Bookmarks expire with their samples. History and bookmarks
live in RAM; saved settings retain channel and window preferences.

## Bike Computer

The standalone bike firmware runs its own ride model on the small display. Wired
mode reads closures from the local reed switch. Remote mode receives cumulative turn
counts and timing over ESP-NOW from a second display or a screenless ESP32. Cumulative
counts let the display recover turns after a dropped snapshot. The first reading
after a sender reboot establishes a new baseline.

```mermaid
flowchart LR
  Reed[Local reed switch] --> Ride[Ride model]
  Sender[Remote reed sender] -->|ESP-NOW snapshots| Ride
  Ride --> Display[Pages and base lights]
  Ride -->|Live measurements| BLE[Bluetooth fitness collector]
```

The ride model uses turn timing for cadence and the configured meters per turn for
virtual speed and distance. The display also renders a separate simulated ride in
Demo. Bluetooth publishes live sensor data through Cycling Speed and Cadence and
Fitness Machine services. The [Bike Computer guide](bike-computer-guide.md) covers
setup and operation. The [Bluetooth contract](../protocol/bike-bluetooth.json)
defines the measurements and delivery rules.

## Host metrics

```mermaid
flowchart LR
  OS[System collector] --> Store[SQLite observations]
  Producer[Metric producer] --> API[Authenticated localhost API]
  API --> Store
  Store --> Query[Freshness and window queries]
  Query --> Bridge[USB presentation bridge]
  Bridge --> Lens[Metrics Lens]
  Lens -->|view settings| Bridge
```

Metric definitions identify the source, unit, precision, bounds and TTL. Values arrive
as decimal strings or integers and are stored exactly at the declared scale. Definitions
are immutable; changing their meaning requires a new ID. Samples carry measurement time
and quality. Repeated delivery does not make an old observation fresh, and conflicting
or out-of-order batches are rejected atomically.

The store supports 32 metrics, up to 4096 raw readings per metric, one day of minute
min/max envelopes and a 64 MiB database cap. Queries return 32 bins for a minute, hour
or rolling day, preserving extrema and empty intervals. A cumulative gauge such as P&L
must not be summed across consecutive readings. Rolling-day envelopes are not trading
sessions or OHLC bars.

Each board binds up to eight metrics. SYSTEM pages group CPU, memory and optional disk;
NETWORK pages group receive/transmit rates and optional host Wi-Fi RSSI. Network plots
share a scale. Firmware stages complete matching chart presentations before replacing
the view, and hold freezes values and charts together. Freshness still advances while
held. Display numbers are approximations; host values retain their exact precision.

The API binds to `127.0.0.1:8844` and requires a bearer token. Tokens, history and service
credentials stay on the host. Metrics travel over USB rather than the art radio.
A USB disconnect or board reboot stops the gateway; reconnect and restart the process.
See the [metrics guide](metrics-guide.md) for layouts, producer commands and API routes.
