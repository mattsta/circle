"""Named project setup, tests, and checks, entered through uv run circle."""

import unittest
from pathlib import Path

from circle.privacy import check as check_privacy
from circle.toolchain import install, require_core
from circle.vendor import pin_sources, sync_sources
from circle.workspace import run


def setup(root: Path) -> None:
    # uv run has already resolved and installed the declared Python dependencies.
    pin_sources(root)
    sync_sources(root)
    try:
        require_core(root)
    except OSError, RuntimeError:
        install(root)


def test(root: Path) -> int:
    suite = unittest.defaultTestLoader.discover(str(root / "tests"))
    if not suite.countTestCases():
        raise RuntimeError("No tests were discovered.")
    result = unittest.TextTestRunner(verbosity=2).run(suite)
    return 0 if result.wasSuccessful() else 1


def check(root: Path) -> int:
    check_privacy(root)
    for arguments in (["check", "src", "tests"], ["format", "--check", "src", "tests"]):
        output = run(root, ["uv", "run", "ruff", *arguments])
        print(output, end="")
    result = test(root)
    if result == 0:
        from circle.conformance import check as check_protocol

        print(f"Protocol conformance: {check_protocol(root)}")
    return result
