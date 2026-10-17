# Circle interactive installation plan

Build a self-contained, responsive two-screen artwork that is enjoyable without a
computer, while retaining reusable inputs, sensors, rendering, communication, recordings,
and release tools for the next installations. Phase Garden is the first complete scene.
The existing verified demo and recovery images remain available throughout development.

## Experience and controls

Each screen carries a persistent device ID and identity color. The larger frequency or
mass value matches the local marker's color, without a separate identity line or floating
text on the artwork. Peer markers carry their own colors; ownership never
depends on changing speed to discover which marker reacts. Each screen is a living world
with its own rhythm. Turning changes its natural frequency;
touching plants a visible focus; dragging sculpts the surrounding filaments. The peer is
visible as a second orbiting marker, with a distinct color and connection indicator.

| Gesture            | Behavior                                                           | Feedback                                                  |
| ------------------ | ------------------------------------------------------------------ | --------------------------------------------------------- |
| Slow turn          | Precise 0.025 Hz frequency steps                                   | Numeric Hz label and orbit speed                          |
| Fast turn          | Bounded acceleration and temporary momentum                        | Swirl and pulse, with a gentle decay                      |
| Touch down         | Plant focus and inject a pulse                                     | Ring centered on the touch focus                          |
| Drag               | Touch angle moves focus; radius changes spread                     | Focus marker and immediate deformation                    |
| Short dial press   | Cycle Race, Duet, Repel, Field and Gravity                         | Mode name stays visible                                   |
| Hold dial and turn | Adjust interaction strength instead of frequency                   | Strength value while adjusting; no accidental mode change |
| Long dial press    | Toggle participation in phase scenes; retain mass boost in Gravity | Separate SOLO, SEEK, LINK status                          |

Race exchanges snapshots but applies no phase attraction, so faster worlds overtake.
Duet attracts phases. Repel pushes them toward opposite phases. Field uses measured radio
strength to modulate attraction and morphology. Missing or stale measurements fade to a
neutral artistic value; they never freeze the scene or masquerade as a distance reading.
Mode and local controls belong to each world; a peer cannot overwrite them.

Gravity uses a separate bounded particle model. Touch positions become attractor locations,
the dial adjusts mass, and holding the button supplies a temporary mass multiplier. Holding
and turning adjusts drag without changing mode on release. Forces use softening, fixed
substeps, velocity limits and circular boundaries. Each fresh peer contributes its own
colored mass to the shared normalized arena; RSSI never supplies an invented physical
direction. The phase scene and particle scene share inputs, measurements and deployment
but retain distinct simulation/rendering code.

Support a group of up to 16 devices, including the local controller, using one broadcast
snapshot per sender rather than one stream per pair. A configured installation group and
HELLO bind node IDs, source MACs and boot sessions. Reject colliding identities and wrong
groups; evict only expired peers. Influence is normalized over fresh members so adding
devices does not multiply the oscillator coupling uncontrollably. Actual verification
uses the two attached boards; host tests exercise a full group. More physical devices
require their own load and radio qualification.

## Sequential delivery

| Stage                           | Deliverables                                                                                                   | Acceptance                                                                                                                                                   |
| ------------------------------- | -------------------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| 1 Contracts and baseline        | Versioned state schema, capability inventory, performance telemetry, archived known working release references | Host and C++ encode the same bytes; current releases and physical pin requirements recorded                                                                  |
| 2 Tactile interaction           | Normalized touch coordinates, gesture state, encoder acceleration, press gestures, five scenes                 | Tests cover coordinate boundaries, mode behavior, wraparound, clamped controls, stale input and gesture suppression; both firmware targets compile           |
| 3 Radio as material             | Peer-scoped RSSI capture, timestamped quality, smoothing, explicit calibration, delivery stress                | Actual RSSI samples on both devices; calibration rejects insufficient variation; unknown/stale data has a defined fallback                                   |
| 4 Rendering and ambient output  | Shared logical canvas, scalable board adapters, bounded particles, contextual UI, board-specific LEDs          | Target 25 fps on both displays; measure render and input gaps; no allocation in the animation loop or radio callbacks; user verifies controls and appearance |
| 5 Installation operation        | Presets, app-scoped settings, acknowledged operator commands, recordings and replay analysis, sensor manifest  | Reboot retains explicit settings; malformed commands rejected; retries cannot duplicate effects; unattended mode needs no host or AP                         |
| 6 Qualification and experiments | Soak, controlled outage/recovery, mode checks, profile retention, bounded CSI feasibility experiment           | Qualification report gives explicit pass/fail and measured limits; stable radio profile restored after experiments; user accepts both screens                |

Implement and validate the stages in order. Compile after the input/model stage, then
integrate radio/rendering/operator stages before the next paired deployment so each flash
has a useful reviewable result. Every deployment resolves USB serial, takes a full backup,
verifies immutable images, and records the exact per-board release. Revisions follow
measured failures rather than repeated unstructured flashing.

## Architecture

The portable model owns oscillator state, morphology, modes, quantization, calibration,
and bounded input semantics. Arduino adapters own pins, I2C, SPI/RGB transfer, and LEDs.
The radio adapter copies bounded packets and measurements into queues; the application
consumes them outside callbacks. Renderer code consumes model state and quality; it never
opens network or serial connections. Python owns discovery, builds, releases, operator
commands, configuration validation, recording, replay, and qualification.

Keep app ID 256 and Circle Wire v1. Add Phase Garden state schema 2, with explicit
little-endian fields for mode, focus angle, spread, hue, momentum, field strength and touch
state. Preserve a schema-1 decoder and narrow compatibility path. Snapshots remain below
250 bytes and replaceable; no artwork event requires a growing transmission queue.
Radio metadata is separate from application snapshots and includes source, age, validity,
and sample counts. RSSI is relative radio strength, not distance or direction.

Each future scene gets its own catalog identity, state schema, settings namespace and
release. Shared input, radio, measurement and recording components stay independent of
scene-specific parameters. External service adapters remain explicit boundaries; the
installation does not need cloud credentials, a router, or a laptop to animate.

## Runtime budgets

| Concern          | Budget or criterion                                                                                            |
| ---------------- | -------------------------------------------------------------------------------------------------------------- |
| Rendering        | 25 fps target; measured p95 render time below 40 ms                                                            |
| Physical input   | Interrupt capture for encoder; bounded touch polls; p95 input service gap below 60 ms                          |
| Local simulation | Time-based integration, clamped to 100 ms after a stall; continuous during link loss                           |
| State exchange   | Up to 20 snapshots/s per device; no per-frame ACK storm                                                        |
| Peer freshness   | Stop using stale phase after 500 ms; fade quality rather than jump                                             |
| RSSI             | Only configured peer ESP-NOW frames; bounded queue; low-pass filter; stale after 1 second                      |
| Calibration      | Explicit bounded collection; require enough samples and meaningful span; keep last good calibration on failure |
| LEDs             | Capped brightness and update rate; separate backlight and artwork output                                       |
| Memory           | Fixed queues and particles; record heap and queue drops during soak                                            |
| Serial           | Bounded records and parser; drop telemetry if host is not reading; commands receive correlated replies         |
| Persistence      | App/schema namespace; persist explicit presets/settings, never every frame                                     |

The starting baseline was approximately 25 fps on the small SPI screen and 17.4 fps on the
large RGB screen. Use a shared 240-pixel logical scene with scaled output on the large
panel to reduce drawing cost, then measure transfer and render time separately. If a
budget is missed, retain the measurement and optimize the responsible stage.

## Sensors and expansion

Confirmed inputs are the rotary encoder, button and capacitive touch on both boards.
Available built-in outputs differ: the small board has five addressable RGB LEDs on GPIO
48; the large demo exposes a breathing-light output on GPIO 43. Both have I2C expansion.
The pinned schematics do not establish an onboard IMU, microphone or ranging sensor.
Do not synthesize values for absent sensors. A capability manifest identifies available,
unavailable and experimental sources, including their units and freshness policy.

CSI is a research stage, separate from installation acceptance. Collect bounded samples
from the configured peer and measure whether they exist and vary under a compatible
standard Wi-Fi PHY profile. The proven long-range radio profile is restored afterward.
CSI is not promised to provide localization or reliable gesture recognition. A negative
feasibility result is a completed experiment with evidence, not a finished gesture sensor.
External IMU, ToF, microphone and BLE-presence adapters remain expansion options requiring
their own hardware or coexistence qualification; they are not installed by this plan.

## Operator workflow and evidence

All operations use named `uv run circle` commands. The installation operator should be
able to select a target by inventory identity, inspect capabilities, apply a preset,
calibrate radio strength, collect a recording, replay its measurements without hardware,
check health and deploy or restore a recorded release without reconstructing a compiler.
Settings and operator commands have validated ranges and acknowledgements. User controls
remain available when the operator console disconnects.

Each milestone records status and evidence in `projects/installation-progress.json`.
Qualification combines software checks, actual firmware builds, device telemetry and
human display/control acceptance. Telemetry alone cannot confirm physical pixels, as the
small board's required GPIO 1/2 display rails demonstrated. Record that distinction in
every release report. Backups, firmware and raw recordings remain private under `.circle`.

## Completion

Release 0.3.2 adds continuous presentation rotation, closed-contour shape morphing and
time-based parameter easing. Native geometry regressions and both boards' five-scene,
settings, outage/recovery and 60-second Gravity checks passed. The player-facing controls
and mixed-mode behavior are in `docs/phase-garden-guide.md`; the animation architecture
and regressions are in `docs/animation-design.md`. Current evidence lives in
`projects/animation-evidence.json`, including the remaining human motion-quality check.

Release 0.3.1 is deployed to both boards. The user confirmed the revised, larger colored
value display is readable on both. Automated scene, settings, outage/recovery and steady
Gravity checks passed at approximately 25 fps; the first interactive soak's failed scene
assertions remain recorded separately. CSI samples were observed with a temporary 6 Mbps
OFDM profile, with strong asymmetry; the stable long-range profile was restored. Physical
ambient-light appearance remains an open human check. Exact releases, evidence and limits
are in `projects/installation-evidence.json`.

The first installation release is complete when both boards run the five scenes, touch
sculpting and ergonomic dial controls; radio measurements influence Field mode with
defined stale behavior; ambient output works within its brightness cap; named operator
tools configure, record and inspect it; both performance and outage checks pass on actual
hardware; and the user confirms the visible experience. CSI and absent external hardware
remain explicitly experimental or unavailable in the capability manifest.
