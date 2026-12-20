# Circle development guide

Start with the [README](../README.md) for setup, device registration, and gallery
installation. This guide covers the tooling and runtime conventions used when changing
Circle or maintaining an installation.

## Checks and project commands

Run project operations through `uv run` from the repository root:

```sh
uv run circle check
uv run circle project list
uv run circle project show phase-garden
uv run circle protocol check
uv run circle installation simulate --nodes 16 --seconds 12 --loss 0.3
```

`check` checks tracked files for local hardware data, runs Ruff lint and format checks
and the hardware-independent unittest suite, and verifies native C++ protocol conformance.
It needs a host C++ compiler and permission for localhost API tests.

## Toolchain and vendor sources

[pyproject.toml](../pyproject.toml), [uv.lock](../uv.lock), and
[.python-version](../.python-version) define the Python environment.
[toolchain.json](../toolchain.json) records Arduino CLI 1.5.1, ESP32 Arduino core 2.0.14,
native Universal Ctags 6.2.1, build defaults, and Arduino CLI archive hashes.
Setup verifies the CLI download against those recorded hashes. Ctags is a separately
installed host dependency exposed through `uv run circle-ctags`.

The core's legacy Intel-only helper binaries are replaced at invocation time by recipe
overrides using `uv run esptool`, `uv run circle-partition`, and `uv run circle-ctags`.
Downloaded core files remain unchanged; build artifacts record the overrides.

Each board uses its own pinned vendor libraries. The small bundle has LVGL 9.1.0 and the
large bundle has LVGL 8.3.6. Keep the bundles isolated. SquareLine Studio is optional for
editing upstream UI projects and is not needed for the Circle gallery workflow.

```sh
uv run circle vendor list
uv run circle vendor sync
uv run circle vendor inspect --output vendor-components.json
```

`sync` checks out the exact commits in [vendor-sources.json](../vendor-sources.json) and
refuses to overwrite local edits. `vendor lock` fills missing pins;
`uv run circle vendor lock --update` deliberately changes them. Review such updates as
dependency changes.

## Builds and device operations

Project-aware builds snapshot the catalog entry, application source, shared runtime,
toolchain settings, and hashes. Use your registered inventory name for `my-dial`:

```sh
uv run circle project build diagnostic --board my-dial
uv run circle backup --board my-dial
uv run circle monitor --board my-dial --seconds 10
```

Diagnostic firmware exercises the display and encoder with an orbiting marker and JSON
telemetry; it does not implement touch interaction or Wi-Fi. For custom sketches, copy
source into `firmware/` and use `uv run circle build --board my-dial --sketch firmware/my_demo`.
Keep upstream checkouts unchanged. Check demo-specific partition requirements: the pinned
default uses the huge-app layout.

Backup resets the chip into its bootloader, reads the full detected flash, checks the
expected 16 MiB size, and records a SHA-256.
Monitor requests inactive DTR/RTS before opening, but serial drivers can still cause
transient line changes. A per-device lock prevents concurrent Circle operations; it
cannot exclude unrelated serial applications.

The [README deployment sequence](../README.md#build-and-review-the-deployment) packages
bootloader, partition table, boot-app, and application segments into an immutable release.
The content ID includes project/version, model, source/runtime hashes, and toolchain
provenance. Deployment verifies image hashes and board model, resolves the target by USB
serial, backs up flash, then uploads the recorded segments. The packaged release can be
deployed without its original compiler or vendor checkout.

Failed uploads retain the recovery backup and do not advance deployment history.
Rollback selects the previous distinct successful release; it does not restore a factory
image or migrate application state. The huge-app layout has no OTA rollback slots.
Application health must be checked after upload.

## Local files

| Location                       | Contents                                                                                                       |
| ------------------------------ | -------------------------------------------------------------------------------------------------------------- |
| `.circle/runs/`                | Tool logs, build snapshots, binary hashes, flash backups, receipts, serial recordings, and simulation results. |
| `.circle/releases/`            | Immutable firmware release packages.                                                                           |
| `.circle/vendor/`              | Detached vendor checkouts at the recorded pins.                                                                |
| `.circle/metrics/`             | Private API token and persistent metric history.                                                               |
| `.circle/private/devices.json` | Registered device names, model bindings, and USB serials.                                                      |
| Other `.circle/` directories   | Downloaded toolchain, packages, caches, and device locks.                                                      |

All of `.circle/` is ignored. Flash backups and source snapshots may contain credentials;
keep recovery artifacts private and preserve them before removing local state. Releases,
backups, and run directories are not automatically deleted.

## Board configuration

[Board profiles](../config/boards.json) describe supported hardware, including build
options, flash size, and vendor library selection. Use a model name or its alias to
compile and package firmware on a checkout with an empty inventory.

Local registration binds a device name to a public model and its USB serial. Every
checkout has its own registrations. Use the registered name for direct USB operations.
To use `small` or `large` for USB operations as well, register the device with the
canonical name `crowpanel-small` or `crowpanel-large`.

### Device identities

USB registration tells the host which physical board to open. The logical node ID tells
other boards which participant sent a radio message. Defaults are 1 on the large model
and 2 on the small; two boards of the same model therefore need different node IDs.

The gallery reads node and group IDs from the same `circle-node-v1` settings as standalone
Phase Garden. To assign an ID, deploy standalone Phase Garden using the README's
build/create/plan/deploy sequence, replacing `gallery` with `phase-garden`. Then run:

```sh
uv run circle installation commission --board my-dial --node-id 3
```

Choose an unused ID from 1 through 65534. To set a different group, use
`uv run circle installation commission --board my-dial --group 42` on each member.
Deploy gallery firmware afterward; it retains these settings. Commissioning commands
target standalone Phase Garden, so they must run before switching back to the gallery.

Use matching radio profiles across the group. The runtime holds at most 16 participants,
including the local board. A two-board setup is the supported physical configuration;
the larger group model can be exercised with `circle installation simulate`.

See [architecture](architecture.md) for application boundaries and the
[animation design](animation-design.md) for contour geometry and motion.
