#!/usr/bin/env python3
"""Resolve Kinetiqo Trainer build version using Cmdiqo's versioning convention.

version_app.txt is the sole source of truth (major.minor baseline).
GitHub Actions: MAJOR.MINOR.GITHUB_RUN_NUMBER
Local: MAJOR.MINOR.devel+HEX_UNIX_TIMESTAMP
"""
from __future__ import annotations
import argparse
import os
import re
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
VERSION_FILE = ROOT / "version_app.txt"

def base_version() -> tuple[str, str]:
    raw = VERSION_FILE.read_text(encoding="utf-8").strip()
    match = re.fullmatch(r"(\d+)\.(\d+)(?:\.\d+)?", raw)
    if not match:
        raise SystemExit(f"Invalid version_app.txt value {raw!r}; expected MAJOR.MINOR or MAJOR.MINOR.PATCH")
    return match.group(1), match.group(2)

def resolve(override: str | None = None, timestamp: int | None = None) -> str:
    major, minor = base_version()
    if override:
        if not re.fullmatch(r"\d+\.\d+\.(?:\d+|devel\+[0-9A-Fa-f]+)", override):
            raise SystemExit("Version override must be MAJOR.MINOR.PATCH or MAJOR.MINOR.devel+HEX")
        return override
    run_number = os.environ.get("GITHUB_RUN_NUMBER", "").strip() or os.environ.get("BUILD_ID", "").strip()
    if run_number:
        if not run_number.isdigit():
            raise SystemExit(f"Invalid GitHub build number: {run_number!r}")
        return f"{major}.{minor}.{int(run_number)}"
    epoch = int(time.time()) if timestamp is None else timestamp
    return f"{major}.{minor}.devel+{epoch:X}"

def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--version", help="Explicit version override")
    parser.add_argument("--print-version", action="store_true")
    args = parser.parse_args()
    version = resolve(args.version)
    if args.print_version:
        print(version)
    else:
        print(f"Resolved Kinetiqo Trainer version: {version}")

if __name__ == "__main__":
    main()
