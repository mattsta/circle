# Project commands

## Documentation

Write README and docs for people using or changing Circle: explain behavior, controls,
setup, commands, troubleshooting and architecture. Keep prose about the current software.
Do not add release audits, milestone tables, completion reports, evidence summaries,
recovered-history narratives or future-work queues to reader documentation. Describe a
limitation where it changes a user's next action, with a concrete workaround when available.
Keep development records in the existing machine-readable project files. Do not add
licensing commentary or license files unless the user requests them.

## Git discipline

Commit every completed, logically atomic change before starting the next change or
handing work back. Include its relevant tests, configuration and documentation. Do
not leave completed work untracked or accumulate unrelated changes in one commit.

Use an imperative, scoped subject and a body with explicit `What:`, `Why:` and `How:`
paragraphs. Record the validation actually performed and distinguish hardware evidence
from compilation or automated checks. Run relevant checks before committing; inspect
the staged diff and final Git status. Git operations can use `uv run git <command>`.
The versioned `.gitmessage` template supplies these fields for interactive commits.

Never commit `.circle/`, virtual environments, tokens, credentials, device flash backups,
generated firmware binaries or downloaded vendor trees. Preserve vendor commit pins
and reference private local evidence paths without adding the underlying artifacts.
Do not invent past commit dates, rewrite existing history or publish changes unless
the task authorizes those actions. Recovery commits describe recovered current work.

## Execution

Use `uv run <name>` for every project operation. The primary entry point is `circle`.

- Setup: `uv run circle setup`
- Readiness: `uv run circle doctor`
- Tests: `uv run circle test`
- All checks: `uv run circle check`
- Formatting: `uv run ruff format src tests`
- Project catalog: `uv run circle project list`
- Host simulation: `uv run circle project simulate phase-garden`
- Portable wire checks: `uv run circle protocol check`
- Firmware builds: `uv run circle project build diagnostic --board small`
- Release planning: `uv run circle release plan --board small --release RELEASE_DIRECTORY`

Declare tools as project dependencies before using them. Add a package entry point or
Circle subcommand when an operation needs a name. Do not execute interpreters or tools
from virtual-environment directories, external cache paths, or with PYTHONPATH overrides.
Native firmware tools are managed through the Circle toolchain wrapper.

Keep vendor checkouts unchanged and pinned. Resolve connected boards by USB serial;
never select a flashing target by an assumed port name.

Project identities and priorities live in `projects/catalog.json`; preserve unique wire
application IDs. Register a project before creating deployable releases. Keep app state
schemas separate from protocol versions and firmware content IDs. Avoid shared mutable
state between projects. Frame changes must keep Python and C++ codecs conformant and
the portable ESP-NOW profile at or below 250 bytes. State snapshots are replaceable;
commands require application ACK/idempotency semantics. Do not label a planned project,
compiled adapter, or uploader success as hardware-qualified behavior.
