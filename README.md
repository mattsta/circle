# Circle

Turn a circular touch display into an interactive artwork, a visual rhythm instrument,
or a small dashboard for your computer. Circle runs on Elecrow's ESP32-S3 rotary displays:
turn the dial, press it, or touch the screen to play. Two displays can interact directly
over ESP-NOW without a router.

The repository includes the display firmware and a Python command-line tool for discovering
devices, building firmware, backing up flash, deploying releases, and feeding live metrics.

## What you can do

The **gallery firmware** includes seven applications. Double-click the dial to open the
gallery, turn to choose an app, and click to enter. Each display can choose its own app.

| Application        | Experience                                                                                               |
| ------------------ | -------------------------------------------------------------------------------------------------------- |
| Phase Garden       | Shape moving patterns with rhythm, touch, attraction, and gravity. Nearby gardens influence one another. |
| Polyrhythm         | Build visual beat patterns with different loop lengths and a shared tempo. Audio is not implemented.     |
| Radio Weave        | Animate flowing artwork from radio signal changes, touch, or dial activity.                              |
| Time Microscope    | Scrub through roughly a minute of the device's recent measurements.                                      |
| Field Loom         | Steer a particle field; another Loom display can contribute a touch attractor.                           |
| Sensor Observatory | Explore signal strength, touch, dial activity, peer count, and clock estimates.                          |
| Metrics Lens       | View host CPU, memory, disk, and network metrics, or push your own measurements through a local API.     |

The first six run without a computer once installed. Metrics Lens needs the host gateway
for fresh data. One display works on its own; a second adds shared interactions. The
[gallery guide](docs/gallery-guide.md) explains controls, settings, and each app's limits.

The small display can also run the standalone [exercise bike computer](docs/bike-computer-guide.md).
It tracks time, cadence, virtual speed and distance, and estimated active calories.
Connect a reed switch directly or receive pedal turns over ESP-NOW from a second
display or screenless sender. The bike computer can share cadence with compatible
Bluetooth fitness trackers.

## Try it without hardware

Install `uv` and Git, clone this repository, and open a terminal in its root directory.
Run all commands below from there. `uv` uses the Python 3.14.5 pin in
[.python-version](.python-version) and installs the locked Python dependencies.
The first run may need internet access to obtain Python and packages.

```sh
uv run circle --help
uv run circle project simulate phase-garden --seconds 12 --loss 0.05
```

The simulation prints a directory under `.circle/runs/` containing `simulation.json`
and `trace.jsonl`. It models two gardens, packet loss, duplicates, and a temporary
disconnection. This is a numerical simulation; it does not open a graphical preview or
use a display, radio, Arduino installation, or vendor checkout.

To run the software checks:

```sh
uv run circle check
```

This runs Ruff, formatting checks, hardware-independent tests, and Python/C++ protocol
conformance. Conformance also requires a host C++ compiler (`clang++` or `c++`); on macOS,
install the Command Line Tools. The API tests need permission to bind a localhost socket.

## Install on a display

### Supported hardware and prerequisites

| Board profile | Elecrow model                               | Display               |
| ------------- | ------------------------------------------- | --------------------- |
| `small`       | CrowPanel 1.28inch-HMI ESP32 Rotary Display | 240 × 240, GC9A01 SPI |
| `large`       | CrowPanel 2.1inch-HMI ESP32 Rotary Display  | 480 × 480, ST7701 RGB |

Use a USB data cable and macOS for discovery and deployment. Linux and Windows device
workflows are not supported. Firmware builds also require native **Universal Ctags 6.2.1**
on `PATH`; macOS's bundled Ctags is a different implementation. `circle setup` does not
install this host prerequisite. Exact toolchain pins are in [toolchain.json](toolchain.json).

```sh
uv run circle setup
uv run circle doctor
```

Setup downloads pinned vendor sources, Arduino CLI, and the ESP32 Arduino core into
`.circle/`. It does not flash or reset a board. Doctor reports missing dependencies and
vendor files; unplugged boards do not prevent offline build readiness. The separate
[development guide](docs/development.md) covers toolchain details and vendor maintenance.

### Register your device

```sh
uv run circle devices --json
```

Confirm the physical board model. When exactly one unregistered ESP32 board is
connected, Circle can detect its USB serial during registration.

```sh
uv run circle inventory add --name my-dial --model small
```

Use `--model large` for the 2.1-inch board. If several unregistered boards are attached,
pass `--serial USB_SERIAL` using the serial from `circle devices --json`. Registration
stores the binding in the ignored `.circle/private/devices.json`. Circle resolves the
current port by serial when a command targets **`my-dial`**.

The default logical IDs are 1 for the large model and 2 for the small. Each board in a
group needs a unique logical ID, separate from its USB registration. See
[device identities](docs/development.md#board-configuration) when adding another board
of the same model.

### Build and review the deployment

```sh
uv run circle project build gallery --board my-dial
```

The command prints a build directory. Substitute that path for `BUILD_DIRECTORY` below.
Release creation then prints a release directory; substitute it for `RELEASE_DIRECTORY`:

```sh
uv run circle release create --board my-dial --build BUILD_DIRECTORY
uv run circle release plan --board my-dial --release RELEASE_DIRECTORY
```

For an offline build and package, use the model alias `small` or `large`. Use a
registered device name for planning and deploying to a specific board.

Build, create, and plan do not flash the device. Review the plan's model and image segments
before continuing. Close other serial terminals using the board.

**The next command replaces the running firmware.** Deploy verifies the images and makes
a fresh full-flash backup before uploading; backup failure blocks the upload. Backups
remain private under `.circle/runs/`. Keep the backup if you want to preserve the board's
original firmware and settings.

```sh
uv run circle release deploy --board my-dial --release RELEASE_DIRECTORY
uv run circle gallery inspect --board my-dial
```

After startup, double-click the dial, choose an application, and try its controls.
Use the gallery's **Help** card for controls and **Save Settings** to retain
the active app's parameters.

`uv run circle release rollback --board my-dial` redeploys the previous distinct recorded
release. It requires two successfully deployed releases and is separate from restoring
the factory flash backup. Deployment uses USB.

## Show your computer's metrics

With gallery firmware running on your registered board:

```sh
uv run circle metrics serve --system --board my-dial --select
```

Keep the process running. Metrics Lens shows SYSTEM and NETWORK pages; turn to switch
pages and click to switch gauges and trends. In another terminal, stop the gateway with:

```sh
uv run circle metrics stop
```

The gateway uses an authenticated API on `127.0.0.1:8844` and keeps its token and history
under `.circle/metrics/`. It reports real host measurements; unavailable Wi-Fi readings
show as unavailable. Stopping the feed leaves old readings marked stale. USB disconnection
or reboot currently stops the gateway; reconnect the board and rerun `metrics serve`.

See the [metrics guide](docs/metrics-guide.md) for custom measurements, grouped layouts,
the Python producer API, and synthetic service examples. Layout files use inventory names;
adapt the example files to your own registered devices.

## Troubleshooting

| Symptom                                      | Next step                                                                                                                                       |
| -------------------------------------------- | ----------------------------------------------------------------------------------------------------------------------------------------------- |
| Doctor reports missing tools or vendor files | Run `uv run circle setup`, then doctor again. Install the pinned native Universal Ctags separately if that check fails.                         |
| No matching USB device                       | Check the data cable and compare `uv run circle devices --json` with `uv run circle inventory list`. Target the device by its registered name.  |
| Port busy                                    | Stop the metrics gateway or other Circle operation, and close external serial terminals before retrying.                                        |
| Upload succeeds but the display is blank     | Inspect application telemetry and verify the exact physical model. Upload success alone does not establish display health.                      |
| Displays do not interact                     | Use gallery firmware on both, check their radio profiles match, and inspect identity conflicts. Only compatible applications share their state. |
| Metrics become stale                         | Check that the gateway is running and USB remains connected. Restart the gateway after reconnecting.                                            |

## Documentation and development

- [Gallery guide](docs/gallery-guide.md): applications, gestures, settings, and radio controls.
- [Bike Computer guide](docs/bike-computer-guide.md): setup, sensors, trainer display, and Bluetooth.
- [Phase Garden guide](docs/phase-garden-guide.md): scenes and standalone garden behavior.
- [Metrics guide](docs/metrics-guide.md): host feeds, layouts, history, and API usage.
- [Development guide](docs/development.md): checks, toolchain, protocol, releases, and local artifacts.
- [Architecture](docs/architecture.md): application state, radio messages, rendering, and metrics.

[projects/catalog.json](projects/catalog.json) defines application IDs and firmware targets.
The seven gallery instruments are built together with `project build gallery`.

For contributions, run `uv run circle check`. Keep vendor checkouts pinned and unchanged.
Do not commit `.circle/`, backups, credentials, downloaded tools, or generated firmware.
