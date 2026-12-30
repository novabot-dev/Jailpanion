#!/usr/bin/env python3
"""Single entry point for repository unit, schema, branding and privacy validation."""
from __future__ import annotations

import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def run(cmd: list[str]) -> int:
    print("+", " ".join(cmd))
    return subprocess.call(cmd, cwd=ROOT)


def main() -> int:
    steps = [
        [sys.executable, "-m", "unittest", "discover", "-s", "tests", "-v"],
        ["make", "-C", "prx_plugin", "test"],
        ["make", "-C", "pkg_bootstrap", "test"],
        ["make", "-C", "daemon", "test"],
    ]
    for cmd in steps:
        rc = run(cmd)
        if rc != 0:
            return rc
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
