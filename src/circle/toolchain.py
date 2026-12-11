"""Pinned Arduino CLI and core, installed inside the project."""

import hashlib
import io
import json
import platform
import runpy
import shutil
import subprocess
import sys
import tarfile
from pathlib import Path
from urllib.request import urlopen

from circle.vendor import sources, verified_checkout
from circle.workspace import (
    board_profiles,
    hardware_model,
    new_run,
    project_root,
    read_json,
    run,
    write_json,
)


def executable(root: Path) -> Path:
    return root / ".circle" / "bin" / "arduino-cli"


def config_file(root: Path) -> Path:
    path = root / ".circle" / "arduino-cli.yaml"
    spec = read_json(root / "toolchain.json")
    # JSON is a YAML subset and avoids another Python dependency.
    write_json(
        path,
        {
            "board_manager": {"additional_urls": [spec["arduino_index_url"]]},
            "directories": {
                "data": str(root / ".circle" / "arduino" / "data"),
                "downloads": str(root / ".circle" / "arduino" / "downloads"),
                "user": str(root / ".circle" / "arduino" / "sketchbook"),
            },
            "metrics": {"enabled": False},
            "updater": {"enable_notification": False},
        },
    )
    return path


def arduino(root: Path, *args: str) -> list[str]:
    binary = executable(root)
    expected = read_json(root / "toolchain.json")["arduino_cli_version"]
    if not binary.is_file():
        raise RuntimeError("Missing local Arduino CLI. Run circle toolchain install.")
    config = config_file(root)
    version = json.loads(
        run(root, [str(binary), "--config-file", str(config), "version", "--json"])
    )
    if version.get("VersionString") != expected:
        raise RuntimeError(f"Arduino CLI version mismatch; expected {expected}.")
    return [str(binary), "--config-file", str(config), *args]


def download(url: str) -> bytes:
    with urlopen(url, timeout=60) as response:
        return response.read()


def install(root: Path) -> None:
    spec = read_json(root / "toolchain.json")
    version = spec["arduino_cli_version"]
    target = {
        ("Darwin", "arm64"): "macOS_ARM64",
        ("Darwin", "x86_64"): "macOS_64bit",
        ("Linux", "x86_64"): "Linux_64bit",
        ("Linux", "aarch64"): "Linux_ARM64",
    }.get((platform.system(), platform.machine()))
    if target is None:
        raise RuntimeError("Automatic Arduino CLI installation supports macOS and Linux only.")
    binary = executable(root)
    if not binary.exists():
        filename = f"arduino-cli_{version}_{target}.tar.gz"
        base = f"https://github.com/arduino/arduino-cli/releases/download/v{version}"
        expected = spec["arduino_cli_archive_sha256"][target]
        archive = download(f"{base}/{filename}")
        digest = hashlib.sha256(archive).hexdigest()
        if digest != expected:
            raise RuntimeError("Arduino CLI archive checksum mismatch.")
        with tarfile.open(fileobj=io.BytesIO(archive), mode="r:gz") as bundle:
            member = bundle.getmember("arduino-cli")
            if not member.isfile():
                raise RuntimeError("Arduino CLI archive does not contain a regular executable.")
            stream = bundle.extractfile(member)
            if stream is None:
                raise RuntimeError("Cannot read Arduino CLI executable.")
            content = stream.read()
        binary.parent.mkdir(parents=True, exist_ok=True)
        temporary = binary.with_suffix(".download")
        temporary.write_bytes(content)
        temporary.chmod(0o755)
        temporary.replace(binary)
        write_json(
            binary.with_suffix(".provenance.json"),
            {
                "version": version,
                "url": f"{base}/{filename}",
                "archive_sha256": digest,
                "binary_sha256": hashlib.sha256(content).hexdigest(),
                "checksum_source": "toolchain.json (pinned from official GitHub release assets)",
            },
        )
    run(root, arduino(root, "core", "update-index"), timeout=600)
    run(root, arduino(root, "core", "install", spec["arduino_core"]), timeout=1800)


def require_core(root: Path) -> None:
    expected_id, expected_version = read_json(root / "toolchain.json")["arduino_core"].split("@")
    installed = json.loads(run(root, arduino(root, "core", "list", "--json")))
    platforms = installed.get("platforms", []) if isinstance(installed, dict) else installed
    for item in platforms:
        version = item.get("installed_version", item.get("installed"))
        if item.get("id") == expected_id and version == expected_version:
            return
    raise RuntimeError(f"Missing {expected_id}@{expected_version}. Run circle toolchain install.")


def core_directory(root: Path) -> Path:
    core, version = read_json(root / "toolchain.json")["arduino_core"].split("@")
    vendor, architecture = core.split(":")
    return (
        root
        / ".circle"
        / "arduino"
        / "data"
        / "packages"
        / vendor
        / "hardware"
        / architecture
        / version
    )


def partition_main() -> int:
    """Named uv entry point for the partition generator shipped with the pinned core."""
    script = core_directory(project_root()) / "tools" / "gen_esp32part.py"
    runpy.run_path(str(script), run_name="__main__")
    return 0


def ctags_main() -> int:
    """Expose the host's native Universal Ctags through a named uv command."""
    native = shutil.which("ctags")
    if native is None:
        raise RuntimeError("Native Universal Ctags is required for Arduino sketch preprocessing.")
    expected = read_json(project_root() / "toolchain.json")["native_ctags_version"]
    version = subprocess.check_output([native, "--version"], text=True).splitlines()[0]
    if not version.startswith(f"Universal Ctags {expected},"):
        raise RuntimeError(f"Need native Universal Ctags {expected}; found {version}")
    return subprocess.run([native, *sys.argv[1:]], check=False).returncode


def recipe_properties(root: Path) -> list[str]:
    """Use declared Python tools instead of the core's Intel-only esptool executable."""
    platform_file = core_directory(root) / "platform.txt"
    properties = dict(
        line.split("=", 1)
        for line in platform_file.read_text().splitlines()
        if "=" in line and not line.startswith("#")
    )
    legacy = '"{tools.esptool_py.path}"/{tools.esptool_py.cmd}'
    prebuild = properties["recipe.hooks.prebuild.4.pattern"]
    if legacy not in prebuild:
        raise RuntimeError("Pinned Arduino prebuild recipe changed; cannot apply uv tool bridge.")
    return [
        "recipe.hooks.prebuild.4.pattern=" + prebuild.replace(legacy, "uv run esptool"),
        "recipe.hooks.prebuild.4.pattern.linux=" + prebuild.replace(legacy, "uv run esptool"),
        "recipe.objcopy.bin.pattern=uv run esptool {recipe.objcopy.bin.pattern_args}",
        "recipe.objcopy.bin.pattern.linux=uv run esptool {recipe.objcopy.bin.pattern_args}",
        "tools.gen_esp32part.cmd=uv run circle-partition",
        'tools.ctags.pattern=uv run circle-ctags -u --language-force=c++ -f - --c++-kinds=svpf --fields=KSTtzns --line-directives "{source_file}"',
        *[
            key
            + "="
            + properties[key]
            .replace("--flash_mode", "--flash-mode")
            .replace("--flash_freq", "--flash-freq")
            .replace("--flash_size", "--flash-size")
            for key in ("recipe.hooks.prebuild.4.pattern_args", "recipe.objcopy.bin.pattern_args")
        ],
    ]


def build_settings(root: Path, profile: dict) -> dict:
    spec = read_json(root / "toolchain.json")
    model = spec.pop("board_profiles", {}).get(hardware_model(profile))
    if model:
        spec["fqbn"] = model["fqbn"]
    return spec


def build(root: Path, profile: dict, sketch: Path) -> Path:
    """Compile a working copy with the libraries and options for its board."""
    sketch = sketch.resolve()
    if not sketch.is_dir() or not list(sketch.glob("*.ino")):
        raise ValueError("--sketch must name a directory containing an Arduino .ino file.")
    if sketch.is_relative_to(root / ".circle" / "vendor"):
        raise ValueError(
            "Copy the sketch into firmware/ before building; keep vendor checkouts pristine."
        )
    model = hardware_model(profile)
    vendor_revision = None
    vendor_libraries = []
    if model not in board_profiles(root):
        source = next(item for item in sources(root) if item["id"] == model)
        checkout = verified_checkout(root, source)
        libraries = checkout / source["library_path"]
        if not libraries.is_dir():
            raise RuntimeError(f"Pinned vendor libraries not found: {libraries}")
        vendor_revision = source["revision"]
        vendor_libraries = ["--libraries", str(libraries)]
    require_core(root)
    artifact = new_run(root, f"build-{profile['inventory_id']}")
    spec = build_settings(root, profile)
    overrides = recipe_properties(root)
    snapshot = artifact / "source" / sketch.name
    shutil.copytree(sketch, snapshot)
    source_hashes = {
        str(path.relative_to(snapshot)): hashlib.sha256(path.read_bytes()).hexdigest()
        for path in snapshot.rglob("*")
        if path.is_file()
    }
    runtime = root / "firmware" / "libraries"
    runtime_snapshot = artifact / "runtime_libraries"
    runtime_hashes = {}
    extra_libraries = []
    if runtime.is_dir():
        shutil.copytree(runtime, runtime_snapshot)
        runtime_hashes = {
            str(path.relative_to(runtime_snapshot)): hashlib.sha256(path.read_bytes()).hexdigest()
            for path in runtime_snapshot.rglob("*")
            if path.is_file()
        }
        extra_libraries = ["--libraries", str(runtime_snapshot)]
    run(
        root,
        arduino(
            root,
            "compile",
            "--fqbn",
            spec["fqbn"],
            *vendor_libraries,
            *extra_libraries,
            "--build-path",
            str(artifact / "build"),
            "--output-dir",
            str(artifact / "output"),
            *[argument for value in overrides for argument in ("--build-property", value)],
            str(snapshot),
        ),
        timeout=1800,
    )
    binaries = {
        str(path.relative_to(artifact)): hashlib.sha256(path.read_bytes()).hexdigest()
        for path in artifact.rglob("*.bin")
    }
    write_json(
        artifact / "build.json",
        {
            "board": hardware_model(profile),
            "sketch": str(sketch),
            "toolchain": spec,
            "recipe_overrides": overrides,
            "source_snapshot": str(snapshot.relative_to(artifact)),
            "source_sha256": source_hashes,
            "runtime_sha256": runtime_hashes,
            "vendor_revision": vendor_revision,
            "binaries_sha256": binaries,
            "status": "compiled; device upload not performed",
        },
    )
    return artifact
