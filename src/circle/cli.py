"""Project-local tooling for Elecrow circular touch and rotary devices."""

import argparse
import json
import subprocess
import sys
from dataclasses import asdict
from pathlib import Path

from circle.discovery import discover
from circle.workspace import board, build_board, project_root


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--project", type=Path, help="Project root (default: search from current directory)"
    )
    commands = parser.add_subparsers(dest="command", required=True)
    from circle.installation import add_commands

    add_commands(commands)
    from circle.gallery import add_commands as add_gallery

    add_gallery(commands)
    from circle.metrics.cli import add_commands as add_metrics

    add_metrics(commands)
    inventory = commands.add_parser("inventory", help="Register additional physical devices")
    inventory_sub = inventory.add_subparsers(dest="inventory_command", required=True)
    inventory_sub.add_parser("list")
    register = inventory_sub.add_parser("add")
    register.add_argument("--name", required=True)
    register.add_argument("--serial", required=True)
    register.add_argument(
        "--model", choices=("small", "large", "esp32-s3-n8", "esp32-c3-supermini"), required=True
    )
    commands.add_parser(
        "setup", help="Prepare pinned vendor bundles and the local firmware toolchain"
    )
    commands.add_parser("test", help="Run the project's hardware-independent tests")
    commands.add_parser("check", help="Run Ruff, formatting checks, and tests through uv")
    project_commands = commands.add_parser(
        "project", help="Catalog and build isolated project artifacts"
    )
    project_sub = project_commands.add_subparsers(dest="project_command", required=True)
    project_sub.add_parser("list")
    show = project_sub.add_parser("show")
    show.add_argument("name")
    project_build = project_sub.add_parser("build")
    project_build.add_argument("name")
    project_build.add_argument("--board", required=True)
    simulate = project_sub.add_parser("simulate")
    simulate.add_argument("name", choices=("phase-garden",))
    simulate.add_argument("--seconds", type=float, default=12)
    simulate.add_argument("--seed", type=int, default=1)
    simulate.add_argument("--loss", type=float, default=0.05)
    observe = project_sub.add_parser("observe", help="Record both live garden nodes")
    observe.add_argument("name", choices=("phase-garden",))
    observe.add_argument("--seconds", type=float, default=24)
    observe.add_argument("--exercise", action="store_true", help="Test a five-second radio pause")
    observe.add_argument(
        "--radio-profile",
        choices=("1-standard", "6-standard", "11-standard", "1-lr", "6-lr", "11-lr"),
        help="Configure and persist this radio profile on both nodes before observation",
    )
    protocol = commands.add_parser(
        "protocol", help="Check portable host/firmware wire compatibility"
    )
    protocol.add_subparsers(dest="protocol_command", required=True).add_parser("check")
    bike = commands.add_parser("bike", help="Check the bike computer")
    bike_sub = bike.add_subparsers(dest="bike_command", required=True)
    bluetooth_check = bike_sub.add_parser(
        "bluetooth-check", help="Verify CSC and FTMS over BLE on macOS"
    )
    bluetooth_check.add_argument("--seconds", type=float, default=15)
    bluetooth_check.add_argument(
        "--build-only", action="store_true", help="Build without using Bluetooth"
    )
    release = commands.add_parser(
        "release", help="Package, plan, deploy, or roll back immutable releases"
    )
    release_sub = release.add_subparsers(dest="release_command", required=True)
    release_sub.add_parser("list")
    for name in ("create", "plan", "deploy", "rollback"):
        action = release_sub.add_parser(name)
        action.add_argument("--board", required=True)
        if name == "create":
            action.add_argument("--build", type=Path, required=True)
        elif name != "rollback":
            action.add_argument("--release", type=Path, required=True)
    devices = commands.add_parser("devices", help="List connected Espressif serial devices")
    devices.add_argument("--all", action="store_true", help="Include other USB serial devices")
    devices.add_argument("--json", action="store_true", help="Print machine-readable metadata")
    doctor = commands.add_parser(
        "doctor", help="Report dependency, toolchain, vendor, and device readiness"
    )
    doctor.add_argument("--json", action="store_true")
    vendor = commands.add_parser("vendor", help="Pin and fetch official manufacturer bundles")
    vendor_commands = vendor.add_subparsers(dest="vendor_command", required=True)
    vendor_commands.add_parser("list")
    inspect = vendor_commands.add_parser(
        "inspect", help="Inventory pinned library versions and license evidence"
    )
    inspect.add_argument(
        "--output", type=Path, help="Save the component inventory to this JSON path"
    )
    lock = vendor_commands.add_parser("lock", help="Resolve missing commit pins")
    lock.add_argument("--update", action="store_true", help="Explicitly update existing pins too")
    vendor_commands.add_parser("sync", help="Fetch the exact pinned commits")
    toolchain = commands.add_parser(
        "toolchain", help="Install a local Arduino CLI and pinned ESP32 core"
    )
    toolchain.add_subparsers(dest="toolchain_command", required=True).add_parser("install")
    build = commands.add_parser(
        "build", help="Compile a working sketch using one board's vendor libraries"
    )
    build.add_argument("--board", required=True)
    build.add_argument("--sketch", required=True, type=Path)
    backup = commands.add_parser("backup", help="Read all device flash; resets the selected device")
    backup.add_argument("--board", required=True)
    monitor = commands.add_parser("monitor", help="Capture serial output to a local artifact")
    monitor.add_argument("--board", required=True)
    monitor.add_argument("--seconds", type=float, default=10)
    flash = commands.add_parser(
        "flash", help="Back up a selected device, then upload a matching build"
    )
    flash.add_argument("--board", required=True)
    flash.add_argument("--build", required=True, type=Path)
    args = parser.parse_args()
    try:
        if args.command != "devices":
            return dispatch(args, project_root(args.project))
        found = [device for device in discover() if args.all or device.is_espressif]
    except (OSError, ValueError, KeyError, RuntimeError, subprocess.SubprocessError) as exc:
        print(f"circle: {exc}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print("circle: interrupted", file=sys.stderr)
        return 130
    if args.json:
        print(json.dumps([asdict(device) for device in found], indent=2))
    elif not found:
        print("No matching USB serial devices found.")
    else:
        for device in found:
            print(
                f"{device.port}  {device.vendor_id:04x}:{device.product_id:04x}"
                f"  serial={device.serial or 'unknown'}  {device.product}"
            )
    return 0


def dispatch(args: argparse.Namespace, root: Path) -> int:
    if args.command == "bike":
        from circle.bike_bluetooth import check

        print(check(root, args.seconds, build_only=args.build_only))
        return 0
    if args.command == "metrics":
        from circle.metrics.cli import dispatch as operate_metrics

        return operate_metrics(root, args)
    if args.command == "gallery":
        from circle.gallery import dispatch as operate_gallery

        return operate_gallery(root, args)
    if args.command == "installation":
        from circle.installation import dispatch as operate

        return operate(root, args)
    if args.command == "inventory":
        from circle.inventory import register
        from circle.workspace import legacy_inventory_path, read_json

        result = (
            register(root, args.name, args.serial, args.model)
            if args.inventory_command == "add"
            else read_json(legacy_inventory_path(root))
        )
        print(json.dumps(result, indent=2))
        return 0
    if args.command == "project":
        from circle.catalog import build_project, project, projects

        if args.project_command == "list":
            print(json.dumps(projects(root), indent=2))
        elif args.project_command == "show":
            print(json.dumps(project(root, args.name), indent=2))
        elif args.project_command == "build":
            print(build_project(root, args.name, args.board))
        elif args.project_command == "observe":
            from circle.observation import observe
            from circle.workspace import legacy_inventory_path, read_json

            artifact = observe(root, args.seconds, args.exercise, args.radio_profile)
            print(artifact)
            return 0 if read_json(artifact / "observation.json")["status"] == "passed" else 1
        else:
            from circle.garden import simulate

            print(simulate(root, seconds=args.seconds, seed=args.seed, loss=args.loss))
        return 0
    if args.command == "protocol":
        from circle.conformance import check

        print(check(root))
        return 0
    if args.command == "release":
        from circle import releases
        from circle.workspace import legacy_inventory_path, read_json

        if args.release_command == "list":
            print(
                json.dumps(
                    [
                        read_json(path)
                        for path in sorted((root / ".circle" / "releases").glob("*/release.json"))
                    ],
                    indent=2,
                )
            )
            return 0
        if args.release_command == "create":
            print(releases.create(root, args.build, build_board(root, args.board)))
            return 0
        profile = board(root, args.board)
        if args.release_command == "plan":
            print(json.dumps(releases.plan(root, args.release, profile), indent=2))
        elif args.release_command == "deploy":
            print(releases.deploy(root, args.release, profile))
        else:
            print(releases.rollback(root, profile))
        return 0
    if args.command in ("setup", "test", "check"):
        from circle import development

        if args.command == "setup":
            development.setup(root)
            print("Project setup complete. Run uv run circle doctor to inspect readiness.")
            return 0
        if args.command == "test":
            return development.test(root)
        return development.check(root)
    if args.command == "doctor":
        from circle.doctor import report

        result = report(root)
        if args.json:
            print(json.dumps(result, indent=2))
        else:
            for item in result["checks"]:
                print(f"{'OK' if item['ok'] else 'MISSING'} {item['name']}: {item['detail']}")
            for item in result["devices"]:
                print(
                    f"{item['board']}: {', '.join(item['ports']) or 'disconnected'} ({item['serial']})"
                )
            if result["discovery_error"]:
                print(f"USB discovery: {result['discovery_error']}")
        return 0 if result["ready"] else 1
    if args.command == "vendor":
        from circle.vendor import inspect_sources, pin_sources, sources, sync_sources

        if args.vendor_command == "lock":
            result = pin_sources(root, update=args.update)
        elif args.vendor_command == "sync":
            result = sync_sources(root)
        elif args.vendor_command == "inspect":
            result = inspect_sources(root)
            if args.output:
                from circle.workspace import write_json

                write_json(args.output, result)
                print(f"Saved component inventory: {args.output}")
                return 0
        else:
            result = sources(root)
        print(json.dumps(result, indent=2))
    elif args.command == "toolchain":
        from circle.toolchain import install

        install(root)
        print("Local Arduino CLI and ESP32 core installed.")
    elif args.command == "build":
        from circle.toolchain import build

        print(build(root, build_board(root, args.board), args.sketch))
    else:
        from circle.operations import backup, flash, monitor

        profile = board(root, args.board)
        if args.command == "backup":
            print(backup(root, profile))
        elif args.command == "monitor":
            print(monitor(root, profile, args.seconds))
        elif args.command == "flash":
            print(flash(root, profile, args.build))
    return 0
