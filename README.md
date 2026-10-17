# Circle

The interactive gallery project is tracked in the [persistent plan](docs/gallery-plan.md)
and [milestone record](projects/gallery-progress.json). The [gallery guide](docs/gallery-guide.md)
covers on-device application switching, all six instruments and operator
commands. Gallery builds use `uv run circle project build gallery --board small` (or `large`).
Gallery 0.3.2 adds corrected host metrics to the seven selectable applications:
Phase Garden, Polyrhythm, Radio Weave, Time Microscope, Field Loom, Sensor Observatory
and Metrics Lens.
The new instruments add bounded local history, shared touch-driven particle fields and
real measurement plots. [Expansion evidence](projects/gallery-expansion-evidence.json)
tracks six-app qualification separately from physical usability review.
All 49 app pairings, independent settings, history anchoring/capacity, new-app soaks and
outage/recovery passed on both boards; physical readability and gesture review remain open.
The [metrics architecture](docs/metrics-plan.md) and [operator/API guide](docs/metrics-guide.md)
cover real localhost data, exact host values, bounded history and push-fed service/P&L
examples. Start with `uv run circle metrics serve --system --board all --select --layout
examples/metrics/system-layout.json`; stop with `uv run circle metrics stop`.
The system dashboard groups CPU/memory/disk on one page and RX/TX throughput plus host Wi-Fi
RSSI on another, with inline units and shared network chart scales. Turn switches pages.
The [host metrics correction](projects/host-metrics-correction-evidence.json) tracks corrected
APFS capacity and host Wi-Fi sources; [dashboard evidence](projects/metrics-dashboard-evidence.json)
tracks the preceding layout revision;
[metrics evidence](projects/metrics-evidence.json) retains the prior release's full checks.
[Prior release evidence](projects/gallery-evidence.json) retains the original nine-pair
qualification and the local channel-11 standard profile with an 8 dBm configured power cap.

Project-local tools for two Elecrow circular touch and rotary displays: USB discovery,
environment checks, vendor source pins, Arduino toolchain installation, builds, full-flash
backups, serial recordings, and uploads. Discovery alone uses the standard library and
reads registry metadata without opening a port. Device discovery currently supports macOS.

The [installation plan](docs/installation-plan.md) defines the experience, architecture,
runtime budgets and sequential acceptance checks. [Milestone evidence](projects/installation-progress.json)
tracks implementation and hardware qualification separately.

## Repository workflow

Commit each completed logical change with its relevant tests and documentation before
starting the next. Use a scoped imperative subject and explicit What/Why/How paragraphs,
including the validation actually performed. [AGENTS.md](AGENTS.md) records this rule;
`.gitmessage` provides the interactive commit template.

```sh
uv run git status --short
uv run git log --format=fuller
```

The initial history was recovered from the previously untracked working tree on
2026-10-17. Its component commits preserve the current implementation and existing
evidence; they do not recreate every past iteration or its original commit date.
Private `.circle/` artifacts remain local and ignored. Evidence JSON files reference
those artifacts without adding flash backups, credentials, caches or vendor downloads.

## Setup and dependencies

Run from this repository:

```sh
uv run circle setup
uv run circle doctor
```

uv installs the declared Python dependencies. `circle setup` resolves any missing vendor commit
pins, checks out pinned source bundles, and downloads Arduino CLI and the ESP32 core into
`.circle`. It does not flash or reset devices. Existing vendor pins stay fixed; updating
them requires `uv run circle vendor lock --update`. Native tool downloads are verified against
the release SHA-256 hashes recorded in `toolchain.json`.

| Component               | Pin    | Purpose                                                       |
| ----------------------- | ------ | ------------------------------------------------------------- |
| CPython                 | 3.14.5 | Standard, non-free-threaded project runtime                   |
| pyserial                | 3.5    | Serial capture and esptool transport                          |
| psutil                  | 7.2.2  | Real localhost CPU, memory, disk and network metrics          |
| PyObjC CoreWLAN (macOS) | 12.2.2 | Native host Wi-Fi RSSI, with explicit missing readings        |
| esptool                 | 5.5.0  | Full flash readback for device recovery                       |
| Ruff (development)      | 0.16.5 | Formatting and lint checks                                    |
| Arduino CLI             | 1.5.1  | Headless compilation and uploads                              |
| Universal Ctags (host)  | 6.2.1  | Native sketch preprocessing, exposed as `uv run circle-ctags` |
| Espressif Arduino core  | 2.0.14 | Vendor's documented legacy demo baseline                      |
| LVGL, smaller board     | 9.1.0  | Actual version in the pinned source bundle                    |
| LVGL, larger board      | 8.3.6  | Actual version in the pinned source bundle                    |

`uv`, Git, and native Universal Ctags are available on the current Mac. `doctor` checks
the required Ctags version. Arduino CLI is downloaded by `uv run circle setup`. The vendor's bundled C++ libraries
are selected separately for each board; keep their different LVGL versions isolated.
SquareLine Studio is optional for visually editing the supplied UI projects.

Arduino core 2.0.14 bundles Intel-only esptool and Ctags executables. The build recipes
invoke the project dependencies through `uv run esptool`, `uv run circle-partition`, and
`uv run circle-ctags` instead. The downloaded core files remain unchanged; the exact
recipe overrides are saved with each build.

The project dependencies, lockfile, native toolchain, and both vendor source bundles
are installed. All operator and development commands go through uv:

```sh
uv run circle devices
uv run circle devices --json
uv run circle devices --all
uv run circle test
```

Inspect environment and vendor readiness:

```sh
uv run circle doctor --json
uv run circle vendor list
uv run circle vendor inspect --output vendor-components.json
```

`doctor` exits with status 1 until the required environment is ready. Device connection
state is reported separately, so an unplugged board does not prevent offline builds.

## Operator workflow

```sh
uv run circle devices --json
uv run circle backup --board small
uv run circle monitor --board large --seconds 10
uv run circle build --board small --sketch firmware/my_demo
uv run circle flash --board small --build .circle/runs/BUILD_DIRECTORY
```

`small` and `large` are resolved using the inventory's USB serial numbers on every
operation. Recorded port names are informational. A missing or ambiguous serial match
stops the operation. A per-device lock excludes concurrent Circle monitor/backup/upload
operations; close unrelated serial terminals before using the same port.

`backup` resets the selected chip into its bootloader, reads its full detected flash,
checks the documented 16 MiB size, and records a SHA-256 alongside the image. This
preserves the running factory demo and device settings for recovery. Restore has not
been tested. `monitor` requests inactive DTR/RTS before opening, but serial drivers can
still cause transient line changes; it should not be treated as guaranteed reset-free.

Build from a working copy of a vendor sketch under `firmware/`, keeping the original
checkout clean. The build snapshots that working source, selects that board's bundled
libraries, and records source/binary hashes, the exact vendor commit, and toolchain
settings. The initial profile uses the vendor-documented huge-app partition layout;
check any demo-specific partition requirements before building it. A successful compile
does not establish that the display works on hardware.

`flash` requires a matching model and unchanged binary hashes, then makes a fresh full
flash backup before calling Arduino's uploader. Backup failure prevents the upload.
It records an upload receipt linking the build, target serial, and recovery image.
Both board-specific diagnostic sketches and Phase Garden compile with the pinned toolchain.
Full 16 MiB factory backups of both connected boards completed and were hashed. Every
managed deployment retains another full backup, upload receipt, and release history.

Tool subprocess logs, source snapshots, binary hashes, backups, and serial captures live
under `.circle/runs/`. Downloaded tools, Arduino packages, caches, vendor checkouts, and
per-device locks also stay under `.circle/`. This directory is ignored by Git. Backups
and source snapshots may include device credentials; preserve needed recovery artifacts
privately before removing local state. No cleanup command automatically removes backups.

## Vendor sources and versioning

[vendor-sources.json](vendor-sources.json) records the official upstream repositories,
exact commit pins, useful paths, and license review status:

- [Elecrow 1.28-inch source bundle](https://github.com/Elecrow-RD/CrowPanel-1.28inch-HMI-ESP32-Rotary-Display-240-240-IPS-Round-Touch-Knob-Screen)
- [Elecrow 2.1-inch source bundle](https://github.com/Elecrow-RD/CrowPanel-2.1inch-HMI-ESP32-Rotary-Display-480-480-IPS-Round-Touch-Knob-Screen)

They include factory firmware, demo source, UI projects, bundled libraries, schematics,
and datasheets. The legacy factory-source directory is actually spelled
`factory_soucecode` upstream. Local checkouts live at `.circle/vendor/<inventory-id>`;
sync fetches the pinned commit and refuses to overwrite local edits.

```sh
uv run circle vendor lock          # fill missing pins only
uv run circle vendor sync          # exact detached checkouts
uv run circle vendor lock --update # intentional upstream upgrade
```

Keep our Python code, firmware working copies, toolchain manifest, dependency lock,
vendor commit manifest, and hardware inventory versioned in this repository. The
upstream repos remain separate local checkouts. Store deliberate upstream modifications
as versioned patches or in a fork if ongoing changes become substantial. A public fork
is not required for using the upstream bundles; no remote repository has been created.
Before publishing copied vendor assets, inspect the root and individual library licenses
and retain their notices. Public availability alone is not a redistribution license;
the component inventory records available license evidence for review.

## Checks

```sh
uv run circle check
uv run circle test
uv run ruff check src tests
uv run ruff format --check src tests
```

The tests run without connected hardware. They cover device identity after reconnect,
wrong-model and changed-image rejection, backup failure blocking uploads, per-device
exclusion, and real local Git checkout/retry behavior.

## Hardware observed

Physical models are recorded in [config/boards-legacy.json](./config/boards-legacy.json),
based on the user's visual confirmation and Elecrow's documentation:

| Physical device                         | Model                                               | Resolution | Display driver     |
| --------------------------------------- | --------------------------------------------------- | ---------- | ------------------ |
| Larger, marked `ESP32 Display 2.1 V1.0` | Elecrow CrowPanel 2.1inch-HMI ESP32 Rotary Display  | 480 × 480  | ST7701 family, RGB |
| Smaller, unbranded                      | Elecrow CrowPanel 1.28inch-HMI ESP32 Rotary Display | 240 × 240  | GC9A01, SPI        |

Both have capacitive touch and rotary input, and the user reports the same-looking
factory demo on both. Specifications come from manufacturer documentation, not USB
queries. The smaller model is 1.28 inches, correcting the initial approximate size.
The inventory includes manufacturer source links.

Find the serial for your board with `uv run circle devices --json`. When using this version, add your device by serial and confirmed model.

Use serial numbers for identity; port names may change. USB descriptors do not identify
the board model, display resolution, LCD driver, touch controller, encoder pins, or
whether the reported physical screen sizes match a particular serial number.
The mapping was resolved by unplugging the smaller device: the larger device's serial
remained present, identifying the smaller one by elimination. Raw log observations and
mapping evidence are in [.circle/private/hardware-observations.json](.circle/private/hardware-observations.json).
No A/B firmware was needed or uploaded.

## Project directions

The ordered [project catalog](projects/catalog.json) is the source of project identities,
versions, roles, offline modes, implementation status, and board-specific build targets.
This is a qualitative build order balancing art, interaction, practical use, and reusable
technical capabilities. It is not a benchmark of finished applications.

| Order | Project               | Art and interaction                                                     | Practical use and capability payoff                                                                    |
| ----- | --------------------- | ----------------------------------------------------------------------- | ------------------------------------------------------------------------------------------------------ |
| 1     | Phase garden          | Turn natural frequency; touch injects pulses into two entraining worlds | Best first complete experience; compact state, local simulation, pairing and graceful disconnect       |
| 2     | Time microscope       | Scrub a timeline with one dial and change scale with the other          | Traces, replay, incident inspection and service events; establishes recordings and data provenance     |
| 3     | Polyrhythm instrument | Touch beats and turn loop lengths or phase offsets                      | A playable instrument; adds clock synchronization and scheduled events, with host audio initially      |
| 4     | Generative-art duet   | Plant seeds and tune symmetry or mutation                               | A strong visual extension of the garden; reusable generators, presets and gallery exports              |
| 5     | Orbital puzzle        | Coordinate two orbits and touch gates to pass a particle                | Cooperative play; tests command ACKs, ownership transfer and interruption recovery                     |
| 6     | Fractal lens          | Touch a focal point and rotate to zoom; partner changes a parameter     | Rendering/compute demonstration; advanced zoom and tiles benefit from a host and bulk transfer         |
| 7     | Semantic radio        | Tune through clustered notes, photos or sounds; touch bookmarks         | Useful archive/service interface after the runtime is proven; requires search and preview integrations |

The small screen should favor immediate controls and bold shapes. The large screen can
carry the denser view. Roles are application choices, not permanent primary/secondary
assignments. Most art modes can treat the two boards as equal participants.

```sh
uv run circle project list
uv run circle project show phase-garden
uv run circle project simulate phase-garden --seconds 12 --loss 0.05
uv run circle project build diagnostic --board small
```

Phase Garden includes a host reference model and board-specific firmware sharing the
same normalized scene and compact state schema. The simulation
uses real wire serialization and duplicate suppression, injects loss, delay, duplication,
and a mid-run disconnection, then records a reproducible state trace and summary under
`.circle/runs/`. Each world keeps integrating during the outage. Other art applications
remain explicitly marked planned; their commands refuse firmware builds until a target
exists.

### Phase Garden on the displays

Start with the [Phase Garden guide](docs/phase-garden-guide.md) for modes, gestures,
mixed-scene behavior, status indicators and saving settings. Mode changes are local;
`uv run circle installation mode gravity --board all` sets the connected group together.
The [animation design](docs/animation-design.md) covers continuous rotation and shape morphing.
Release 0.3.2 removes the cycle-boundary rotation snap and discrete lobe changes, using
separate transient motion state and time-based visual easing. Both board builds and the
five-scene hardware qualification passed at approximately 25 fps; see the
[animation release evidence](projects/animation-evidence.json).

The [installation evidence](projects/installation-evidence.json) records release 0.3.1:
both boards passed the five-scene, settings, outage/recovery and steady Gravity checks at
approximately 25 fps. The user confirmed the simplified layout is readable on both screens.
The [milestone tracker](projects/installation-progress.json) separates that evidence from
remaining ambient-output appearance checks and experimental sensing.

Version 0.3 has five scenes: Race, Duet, Repel, Field and Gravity. Each device has a
persistent identity and color. The frequency, pull or mass value uses the local marker's
color: amber for the large board, cyan for the small board. Larger text replaces the
separate identity line; moving markers and attractors have no text overlays.
The artistic palette can change without changing those identity colors.

- Turn slowly for precise frequency changes; turn quickly for bounded acceleration and swirl.
- Touch to plant a focus and pulse; drag to move it and change filament spread.
- Short press cycles scenes. Hold and turn adjusts attraction rather than frequency.
- Long press toggles `SOLO` participation in the phase scenes. `SEEK` means no fresh peers;
  `LINK N` shows the number of fresh peers. Race still communicates while applying no attraction.
- In Gravity, turn adjusts mass, hold supplies a temporary 3× multiplier, and hold-and-turn
  adjusts drag. A long Gravity hold stays a mass boost and does not switch the network off.

Both displays use a 240-pixel logical canvas; the RGB adapter scales it to 480 pixels.
Gravity uses 64 bounded particles, softened forces and up to 16 attractors. Fresh peers
contribute their own normalized focus and mass. RSSI modulates Field mode as relative radio
strength; it does not supply a distance or spatial direction.
By default it responds to changes around a slow signal baseline, so nearby devices do not
simply saturate the effect. Accepted explicit calibration uses the observed range instead.

Up to 16 devices share a group. Each sends one broadcast snapshot, and each receiver retains
at most 15 remote worlds. HELLO binds group, ID, source MAC and boot session. Active identity
collisions are rejected and displayed. After 500 ms without fresh state, that peer stops
influencing local simulation.
At most 20 snapshots per second are sent per device; long-range groups share a scheduling
budget of 120 state broadcasts per second (about 7.5 per device at 16 members).
The saved `1-lr` radio profile operates without an AP or host.
Group tags and MAC checks are unauthenticated art discovery; production commands and secrets
need provisioned identities and encrypted transport. Details live in [state schema 2](protocol/phase-garden-v2.json).

```sh
uv run circle project build phase-garden --board small
uv run circle project build phase-garden --board large
uv run circle installation inspect
uv run circle installation mode gravity
uv run circle installation preset quiet --save
uv run circle installation configure --board small --frequency 0.9 --coupling 0.4
uv run circle installation calibrate --seconds 12
uv run circle installation record --seconds 60 --rate 20
uv run circle installation replay .circle/runs/RECORDING_DIRECTORY
uv run circle installation simulate --nodes 16 --seconds 12 --loss 0.3
uv run circle installation qualify --seconds 60
uv run circle installation research-csi --seconds 15
```

Operator commands accept `--board all`, a named inventory asset, or a comma-separated
selection. `all` means connected registered devices. Commands carry request IDs and the
expected boot session, receive correlated application replies, and retry with the same ID.
Eight cached results suppress duplicate effects; changed sessions fail instead of replaying
an uncertain command after reboot. Explicit `--save` writes a CRC-protected app preset;
phase, pulse, momentum, touch and press are transient. Settings version 3 preserves the
calibrated-mode flag and migrates version 2 while retaining its namespace for rollback.
Raw recordings and command receipts remain
under `.circle/runs`. Replay analyzes the recorded telemetry offline; it does not reconstruct
unrecorded physical inputs. Calibration requires at least 20 samples and 6 dB of variation
within ten seconds, so move a hand or the devices during collection. Failed calibration
keeps the previous limits. Apply `configure --save` to persist accepted limits.

Qualification checks each scene, rendering/input budgets, settings save/load, a five-second
message outage and recovery, and a Gravity soak, then restores the initial configuration.
It tests application message loss, not RF power cycling. Display appearance and tactile
acceptance remain human checks. CSI runs as a separate bounded experiment with a temporary
OFDM profile and restores the stable profile; sample availability is not gesture recognition.

To add another same-model device, register its physical serial, build/deploy for that
inventory name, and assign a unique logical identity. Each asset resolves its port by serial;
model support and physical identity remain separate.

```sh
uv run circle inventory add --name dial-c --serial AA:BB:CC:DD:EE:FF --model small
uv run circle project build phase-garden --board dial-c
uv run circle installation commission --board dial-c --node-id 3
```

Deployment still uses `release create` and `release deploy` between build and commissioning.
The group model is tested with 16 simulated devices; hardware qualification currently uses
the two attached units. Additional physical nodes require radio/load qualification.

The smaller board requires GPIO 1 and GPIO 2 high to enable its display rails, in addition
to the SPI panel configuration and backlight PWM. Version 0.2.3 adds those enables after
the user reported a blank screen. A successful render-loop health report alone cannot
verify that the physical panel is powered.

[Recorded hardware evidence](projects/phase-garden-evidence.json) separates software checks,
radio telemetry, human visual reports, and the small-board power correction. Channel 1
with long-range mode passed the 36-second pairing/outage/recovery capture; the tested
channel-6 standard profile was intermittent in this setup. Both devices were left on the
saved `1-lr` profile. The earlier demo measured about 17.4 fps on the large board and 25 fps
on the small board. The installation's scaled renderer is measured separately. After the
small-board power correction, both displays and rotary/touch/press controls were confirmed
working by the user. A further 24-second live test passed pairing, outage, and recovery;
the saved radio profile survived the small-board firmware update. The evidence file records
the exact per-board releases: small 0.2.3 and large 0.2.2 share state schema 1.

Radio profiles select channel 1, 6, or 11 and either standard 1 Mbps or ESP32's 250 kbps
long-range mode. The selected profile is saved under the app-specific `pg-radio-v1` NVS
namespace on each board, and telemetry reports the applied channel and mode. Both peers
must use the same profile. Reconfiguration refuses an active AP connection or an outstanding
radio send. Observation records the requested profile and verifies it in both live streams;
it exits nonzero if health checks fail. Serial telemetry uses a bounded buffer and drops
diagnostics when the host stops reading, so it cannot hold up local animation.

## Shared runtime and communication

```mermaid
flowchart LR
  Apps[Versioned project model and input bindings] --> Runtime[Local state, renderer, bounded message handling]
  Runtime --> USB[USB serial]
  Runtime --> Radio[ESP-NOW peer link]
  Runtime --> UDP[Wi-Fi UDP]
  USB --> Host[Python gateway and artifact recorder]
  UDP --> Host
  Host --> Services[Authenticated data services and bulk assets]
```

The invariant is a local model and renderer on each board. Network callbacks enqueue
small messages; they do not draw, fetch data, or block the UI. Encoder detents are
integers and touch positions should be normalized to 0–65535 before application logic
uses them. Display backends retain their own panel drivers and LVGL versions. Applications
own their parameters; coupling another garden does not overwrite local controls.

[Circle Wire v1](protocol/wire-v1.json) is a small binary envelope with a 22-byte header,
2-byte CRC, and up to 226 payload bytes. It includes application ID, logical sender,
stream session, sequence, message kind, and a wrapping monotonic timestamp. Hot payloads
use explicit fixed-size schemas. The installation snapshot is 24 bytes, or **48 bytes
including framing**. At the reference 20 snapshots/second that is 960 application bytes
per second per node, before transport/radio overhead. Rendering does not run at the
network update rate. Performance and radio airtime still require hardware measurement.

The conservative 250-byte ceiling fits the ESP-NOW v1 API used by the pinned SDK.
Newer ESP-NOW versions support larger messages, but increasing the common frame limit
is unnecessary for these state messages. ESP-NOW send success is a MAC-layer result,
not confirmation that an application applied a command.
[Espressif ESP-NOW reference](https://docs.espressif.com/projects/esp-idf/en/v4.4.4/esp32s3/api-reference/network/esp_now.html)

The Python and portable C++ codecs are checked byte-for-byte by compiling and executing
a host C++ conformance program. Both board builds compile the shared firmware library.
The C++ ESP-NOW adapter has a 32-packet receive ring and one outstanding radio send;
it copies data in callbacks and validates it on receipt. It uses the configured station
channel and refuses a channel that conflicts with an existing AP connection. Peer keys
can be provided explicitly. This adapter is compiled against Arduino core 2.0.14;
newer SDK callback APIs need a separate adapter. A separate 64-entry metadata ring captures
ESP-NOW RSSI from management frames, and a four-entry queue bounds experimental CSI copies.
Live garden observations record whether
radio exchange actually succeeds, separately from build and upload status.

Python provides bounded memory, serial, and UDP transport adapters. Serial uses COBS
plus a zero delimiter, with bounded memory and recovery after garbage. The factory demo
and current diagnostic/garden sketches emit human-readable JSON: do not connect the binary
serial adapter to them. Device-side serial framing and the live host gateway are next
integration steps. A normal laptop needs an ESP32 USB/UDP bridge to participate in ESP-NOW.

Two delivery policies share the same envelope:

- **State and motion:** coalesce to the latest authoritative snapshot, drop old updates,
  and periodically send a full snapshot. No growing backlog or per-frame ACK storm.
- **Commands and transfers of ownership:** request an application ACK after handling,
  reuse a session/sequence identity on retries, suppress duplicates, and expose failure.
  The reference sender permits eight pending commands, a 100 ms timeout and three total
  attempts by default. Those are starting policies, not measured latency guarantees.

Receiver state is bounded: 32 streams and a 64-packet reorder window. The app-scoped
receiver requires an explicitly established peer stream session, so packets from another
project or an earlier session are rejected. Pairing/HELLO negotiation and authorization must
establish that session; the codec alone does not authenticate it. A receiver must retain
the result of handled commands to ACK retries without applying the action twice. Durable
business idempotency across reboots is additional application work. CRC is corruption
detection, not authentication.

Each project declares the same three operating patterns where appropriate:

- **Standalone:** local input and rendering continue; presets/data come from local state.
- **Group:** boards exchange broadcast snapshots directly over ESP-NOW, without a computer or AP.
- **Hosted:** a Python gateway records events or calls data services through USB/Wi-Fi.
  The ESP-NOW pair and a Wi-Fi AP must use a compatible radio channel.

On link loss, stop applying stale peer state while local simulation continues. The garden
reference uses a 500 ms freshness deadline. Group HELLO binds app/schema/group, node ID,
MAC and boot session. A stale snapshot stream establishes a new sequence baseline through
HELLO; a boot starts a new random session. Snapshot comparisons use a 16-bit half-range
rule. Command streams need their own acknowledged/idempotent policy; resetting snapshot
freshness does not authorize replaying application commands.
Live services need explicit live/cached/stale quality and freshness. The host owns service
credentials and search/compute; the dial owns direct interaction. Clock offset estimation,
service descriptors, secure gateway APIs and automatic reconnect negotiation are planned
extensions, not implemented guarantees.

Cross-project cooperation goes through explicit, versioned service adapters such as
`phase/v1`, `clock/v1`, `events/v1`, or `metrics/v1`. A phase-to-color adapter can drive
an art duet from a garden without accepting arbitrary packets from the other app ID.
Schemas and ownership remain explicit. Images, large recordings and firmware files use
a separate USB/Wi-Fi bulk path with content hashes; they are not fragmented into the
real-time 250-byte control channel. JSON stays useful for manifests and inspection;
variable schema descriptors can adopt CBOR when needed without changing hot state frames.

## Immutable releases and switching projects

Project-aware builds record the catalog entry and snapshot/hash our shared runtime as
well as the application source. A release packages the exact bootloader, partition table,
boot-app image and application image, with verified offsets and hashes. Its content ID
includes project/version, board model, source/runtime hashes and toolchain provenance.
Different projects, versions and board variants coexist under `.circle/releases/`.

```sh
uv run circle project build diagnostic --board small
uv run circle release create --board small --build BUILD_ARTIFACT_DIRECTORY
uv run circle release list
uv run circle release plan --board small --release RELEASE_DIRECTORY
uv run circle release deploy --board small --release RELEASE_DIRECTORY
uv run circle release rollback --board small
```

`plan` is read-only and works offline. `deploy` resolves the physical serial, verifies
every image, takes a fresh full-flash backup, and flashes only the recorded segments
using the uv-managed esptool. It does not need the old compiler or vendor checkout. A
successful upload creates a receipt and adds to that device's deployment history.
`rollback` redeploys the previous distinct recorded release; it requires two different
successfully deployed releases. Failed uploads retain their recovery backup and do not advance
history. Application boot health is still unconfirmed until observed; upload success
does not imply a healthy application, and automatic health-based rollback is not implemented.

This is USB deployment. The current huge-app partition layout has no OTA rollback slots;
OTA needs a separately versioned partition layout and boot-health implementation. Runtime
state must be namespaced by app/schema, with explicit migrations where needed. Firmware
packaging does not migrate or erase application state. Factory backups remain separate
recovery artifacts. Releases, recordings and backups remain local and are not automatically
garbage-collected or published.

## Suggested implementation boundary

Keep Python responsible for discovery, application state, recordings, and optional
heavy computation. Add a transport module and one isolated module per experiment
when a direction is selected. Device firmware should handle board-specific drivers,
input capture, and local animation. Start with USB for debugging, then send compact
input events and state changes over Wi-Fi rather than streaming every animation frame.

Minimal board-specific diagnostic sketches are in `firmware/identify_small` and
`firmware/identify_large`. They show B at 240×240 and A at 480×480, respectively,
plus an orbiting marker controlled by the encoder and JSON serial telemetry.
They do not implement touch interaction or Wi-Fi. Hardware display behavior still
requires observation after an upload.

```sh
uv run circle build --board small --sketch firmware/identify_small
uv run circle build --board large --sketch firmware/identify_large
```
