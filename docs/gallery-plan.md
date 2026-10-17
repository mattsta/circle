# Circle interactive gallery project plan

Build a collection of tactile, sensor-driven instruments that run without a computer,
switch applications without flashing, and retain a reproducible Python operator workflow.
The first release contains Phase Garden, Polyrhythm and Radio Weave on both physical boards.
The next release adds Time Microscope, Field Loom and Sensor Observatory, as requested.
Status and evidence live in `projects/gallery-progress.json`.
The metrics expansion adds a seventh host-backed app without changing those apps' data
ownership. Its separate [persistent plan](metrics-plan.md) covers typed observations,
ingestion, graphics, retention, private USB forwarding and further transport adapters.

## Experience and interaction design

Clockwise always increases the selected parameter. The large-board adapter uses encoder
channel order [4, 42]; the small uses [45, 42]. Identity is conveyed by a value or marker's
stable color, with amber on the large board and cyan on the small. Art remains free of
floating text labels. All essential menu/help text uses a readable size on the 240-pixel
logical canvas, scaled to 480 pixels on the larger screen.

A double click opens or closes the gallery. A short click is deferred briefly to
distinguish that gesture; holding and turning never causes a click on release. The gallery
uses one large card at a time: turn to choose, click to open. Help, sensor status, explicit
save and return are adjacent cards. Help describes the active application's actual controls.
Application selection is local. Group controls are labeled explicitly; no silent remote
scene changes. Returning to an app resumes its in-memory model. Power-up restores explicitly
saved parameters and the last selected app. A short startup hint makes navigation discoverable.

## Delivery sequence

| Priority | Deliverable                                                                                           | Completion evidence                                                                                                                                          |
| -------- | ----------------------------------------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------ |
| P0       | Persistent plan, catalog identities, interaction contract, capability map and operator commands       | Plan and machine-readable tracker; all IDs unique; controls documented                                                                                       |
| P1       | Gallery host, app lifecycle, input routing, menu/help, bounded sensor context and per-app persistence | Native tests cover double-click suppression, transition input ownership, state isolation and invalid settings; both boards compile                           |
| P1       | Phase Garden adapter                                                                                  | Five scenes retain continuous animation, touch and correct dial orientation; old standalone releases remain recoverable                                      |
| P1       | Polyrhythm instrument                                                                                 | Circular step editing, pattern rotation, mute, tempo controls, group timing, cached patterns; independent tracks survive peer loss                           |
| P1       | Radio Weave                                                                                           | Artwork responds to real peer RSSI, touch, encoder energy and contact; unknown/stale signal returns to a defined neutral state                               |
| P1       | Operator and release qualification                                                                    | Named uv commands select apps, inspect, configure, save and record; retry-safe replies; switching and outage tests on two boards; human visual/control check |
| P2       | Time Microscope                                                                                       | Local live/held telemetry history, scrub, zoom, bookmarks and validity; host recording import and linked views remain a later extension                      |
| P2       | Field Loom                                                                                            | Bounded particle trails; local and fresh peer touch attractors; flow, palette, reversal and pause; independent local artwork during loss                     |
| P2       | Sensor Observatory                                                                                    | Real history plots with units, fixed amplitude ranges, validity gaps, hold/live and adjustable window                                                        |
| P3       | Orbital Relay                                                                                         | Cooperative catch/launch game; authoritative ownership, acknowledged transfers, duplicate rejection and recovery under loss                                  |
| P4       | Rule Garden                                                                                           | Seeded generative organisms, bounded mutation, explicit rule exchange, repeatable compositions and gallery export                                            |
| P5       | Optional audio and external sensor adapters                                                           | Host-scheduled audio first; external IMU, ToF or microphone only after actual hardware identification and qualification                                      |

P0/P1 define the first deployable gallery release. P2–P5 remain explicitly queued projects
with their own implementation and evidence; finishing P1 does not mark those projects built.
Before adding physical nodes, add gallery-native identity/group commissioning. The two
current nodes already have unique identities; new units can be precommissioned through
standalone Phase Garden today, but should not require that extra deployment in the future.

## Application boundaries

Each application has a unique catalog/wire ID, model, renderer, controls, settings namespace,
state codec and guide. The shell owns hardware, navigation, common identity, transport,
sensor freshness, telemetry and application activation. Apps do not open serial, alter panel
drivers, allocate in the animation loop, or directly consume the shared radio queue.

Lifecycle operations are activate, deactivate, tick, render, input, encode/decode and
save/load. Inactive apps retain bounded state but do not render or transmit application
snapshots. A switch clears held/touch gesture ownership, announces a new active visit,
and prevents queued packets from an earlier visit being interpreted as current input.
The shell's group discovery is distinct from the standalone Phase Garden protocol;
both attached boards receive the gallery firmware together. Standalone firmware remains
available through immutable USB releases; cross-firmware interoperability is not implied.

Common discovery advertises group, node, boot session, active app, visit start and display
extent. Application states retain their own schemas. Frames remain at most 250 bytes.
Fresh application state expires after 500 ms; membership after five seconds. State is
replaceable. Shared tempo and future ownership transfers use correlated, idempotent actions
with bounded retries and boot-session guards. Discovery is for a trusted art group, not
production authorization. No credentials or secrets are sent through it.

## Sensor and timing services

The sensor context exposes real touch coordinates/contact, signed encoder changes/energy,
button state, peer RSSI, sample age, membership and radio delivery counters. Every source
includes units and availability. Missing RSSI eases toward neutral rather than masquerading
as a position; there is no invented touch pressure, distance, direction, IMU or microphone.
Apps opt into named modulation sources and own their binding settings. Sensor acquisition
remains independent so new sources do not require changes to panel or navigation code.

Polyrhythm uses a group clock with a deterministic leader, bounded correction and holdover
during loss. Changing leader must not rewind the artwork. Timing quality is measured and
reported; a working visual clock is not proof of audio-grade timing. Optional host audio
will schedule future events rather than play them on packet arrival. The visual instrument
must remain useful without audio or a laptop.

## Animation and usability acceptance

Use elapsed time, bounded integration and continuous presentation angles. Blend closed
shapes across parameter changes. Keep visual easing separate from simulation and immediate
numeric feedback. Opening help/menu must not stop the network clock; navigation gestures
must not edit an obscured artwork. Avoid tiny status dashboards over the art.

Target 25 fps with render p95 at most 40 ms and input-service p95 at most 60 ms on both
boards. Fixed queues, particle limits and peer limits prevent memory growth. Record app
switches, clock quality, sensor freshness, heap and queue drops. Qualify all app pairings,
repeated activation, save/load, five-second loss/recovery and a steady soak. Additional
physical nodes require load testing beyond the two-board qualification and host simulation.
Two-board qualification also requires at least four valid application snapshots per second
in each direction and a final steady clock-arrival error within 75 ms. These are visual
installation acceptance floors; they do not establish audio-grade timing or 16-board load.
Compare supported channels, PHYs and bounded transmit-power caps when radio delivery is
uneven, retain the trace, and qualify the selected configuration before claiming success.

## Operator and recovery workflow

All commands use `uv run circle ...`; dependencies and toolchains remain pinned and local.
Gallery commands list apps, inspect devices, select an app locally or on a chosen group,
apply validated settings, save and record evidence. Commands include request ID and expected
boot session; retries keep the same ID and cannot duplicate effects. Failures retain receipts.
Builds, source snapshots, full-flash backups and content-addressed releases remain separate
from mutable presets. Every deployment backs up first. The current huge-app partition has
no OTA slots; gallery selection does not change that USB recovery constraint.

## Detailed application design queue

Time Microscope separates data acquisition from view state. The initial data source is our
own bounded telemetry history; the UI distinguishes live, held and replayed time. Shared
view updates need origin IDs and revision suppression to avoid scrub/zoom feedback loops.

### Gallery 0.2 delivery checklist

1. Register all six apps, preserving existing IDs and settings; assign Loom 265 and
   Observatory 266. Add fixed history acquisition independent of selected app.
2. Ship local Time Microscope first: 600 samples at 10 Hz, scrub, zoom, tap-to-select
   measurement, live/hold, volatile bookmarks, explicit overwritten-history indication.
   Keep shared linked views and host-recording imports as a later expansion; neither
   is needed for the initial local history instrument.
3. Add Loom: 48 particles, six-point trails, softened local/fresh-peer attraction,
   speed/radius limits, energy, palette, reverse and pause. Transmit controls rather
   than particle arrays. No particle-transfer or deterministic cross-screen claim.
4. Add Observatory over the same acquisition service: RSSI dBm, dial energy, touch
   radius, membership count and follower clock arrival error. Missing data stays
   missing. Touch pressure, direction, range and absent sensors remain unavailable.
5. Extend host controls and independent CRC settings. Persist view channel/window,
   never historical cursor, bookmark or held input. Reboot starts views live.
6. Native acceptance: ring/counter wrap, pinned sample and bookmark expiry, repeated
   touch selection, malformed codecs, all-six state admission, pause invariance and
   15-attractor particle bounds. Compile and exercise new renderer templates.
7. Build both adapters, create immutable releases, back up and deploy by USB serial.
   Qualify all 36 app pairings, save/load, history capacity, anchored cursor, each new
   app's 15-second soak, group timing and outage/recovery. Preserve current channel 11
   standard PHY and configured 8 dBm cap unless evidence calls for retuning.
8. Finish with physical review of readability, dial direction, touch targeting and
   perceived continuity. Software evidence and a successful upload cannot replace it.

Audio is explicitly deferred. Gallery-native commissioning remains queued before adding
uncommissioned physical nodes. Further datasets, external sensors, linked views and longer
history must use independent adapters and measurable memory/render budgets.

Orbital Relay gives every transferable particle a stable ID, owner and transfer generation.
The old owner retains recovery state until a correlated transfer completes. Duplicate and
late messages cannot create two owners. Fault injection is required before physical play.

Rule Garden versions its generator and seed independently of its app release. Peers exchange
compact rules and explicit adoption events, not framebuffers. Saved compositions include
all generator inputs and a bounded evolution history. Rendering continues locally offline.
