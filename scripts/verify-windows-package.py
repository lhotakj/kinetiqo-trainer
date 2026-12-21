#!/usr/bin/env python3
"""Verify staged Windows x64 cross-build runtime directory, ZIP archive, and manifest."""
from __future__ import annotations

import argparse
import hashlib
import json
import sys
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from pe_inspect import IMAGE_SUBSYSTEM_WINDOWS_GUI, PEFormatError, inspect_pe  # noqa: E402

FORBIDDEN_EXTENSIONS = {".h", ".hpp", ".lib", ".pdb", ".so", ".a", ".o"}


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def is_debug_dll(name: str) -> bool:
    lower = name.lower()
    if not lower.endswith(".dll"):
        return False
    stem = lower[:-4]
    if stem.startswith("qt6") and stem.endswith("d"):
        return True
    return stem in {
        "qwindowsd", "qsqlited", "qtexttospeech_sapid", "qtexttospeech_winrtd",
        "qtexttospeech_mockd", "qopensslbackendd", "qschannelbackendd",
    }


def verify_package(package_dir: Path, zip_path: Path | None, manifest_path: Path | None) -> list[str]:
    errors: list[str] = []
    if not package_dir.is_dir():
        return [f"Missing runtime package directory: {package_dir}"]

    required_files = [
        "kinetiqo-trainer.exe",
        "antplus-bridge.bin",
        "platforms/qwindows.dll",
        "sqldrivers/qsqlite.dll",
    ]
    for rel in required_files:
        if not (package_dir / rel).is_file():
            errors.append(f"Missing required runtime file: {rel}")

    speech_dir = package_dir / "texttospeech"
    if not speech_dir.is_dir():
        errors.append("Missing texttospeech plugin directory")
    else:
        speech_dlls = [p for p in speech_dir.iterdir() if p.is_file() and p.suffix.lower() == ".dll"]
        if any("mock" in p.name.lower() for p in speech_dlls):
            errors.append("Runtime package contains forbidden mock speech plugin")
        if not any(("sapi" in p.name.lower() or "winrt" in p.name.lower()) and not is_debug_dll(p.name) for p in speech_dlls):
            errors.append("Runtime package missing production SAPI/WinRT speech plugin")

    for file_path in sorted(package_dir.rglob("*")):
        if not file_path.is_file():
            continue
        rel = file_path.relative_to(package_dir).as_posix()
        if file_path.suffix.lower() in FORBIDDEN_EXTENSIONS:
            errors.append(f"Forbidden non-runtime file in package: {rel}")
            continue
        if is_debug_dll(file_path.name):
            errors.append(f"Forbidden Debug DLL in release package: {rel}")
        if file_path.suffix.lower() in {".exe", ".dll", ".bin"}:
            try:
                info = inspect_pe(file_path)
                if not info.is_amd64:
                    errors.append(f"Non-AMD64 PE binary: {rel} (machine=0x{info.machine:x})")
                if rel == "kinetiqo-trainer.exe" and info.subsystem != IMAGE_SUBSYSTEM_WINDOWS_GUI:
                    errors.append(f"kinetiqo-trainer.exe must use WINDOWS_GUI subsystem (got {info.subsystem})")
            except PEFormatError as exc:
                errors.append(str(exc))

    if manifest_path is not None:
        if not manifest_path.is_file():
            errors.append(f"Missing package manifest: {manifest_path}")
        else:
            manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
            recorded = manifest.get("runtime_files", {})
            actual_files = {
                p.relative_to(package_dir).as_posix(): sha256_file(p)
                for p in sorted(package_dir.rglob("*"))
                if p.is_file()
            }
            if set(recorded.keys()) != set(actual_files.keys()):
                errors.append("Manifest runtime_files set does not match runtime directory")
            else:
                for rel, digest in actual_files.items():
                    if recorded.get(rel) != digest:
                        errors.append(f"Manifest checksum mismatch for {rel}")
            if zip_path is not None and zip_path.is_file():
                if manifest.get("zip_sha256") != sha256_file(zip_path):
                    errors.append("Manifest zip_sha256 does not match ZIP archive")

    if zip_path is not None:
        if not zip_path.is_file():
            errors.append(f"Missing runtime ZIP archive: {zip_path}")
        else:
            with zipfile.ZipFile(zip_path, "r") as zf:
                names = zf.namelist()
                if names != sorted(names):
                    errors.append("ZIP entries are not sorted deterministically")
                for name in names:
                    if name.startswith("/") or ".." in Path(name).parts:
                        errors.append(f"Unsafe path in ZIP archive: {name}")
                if "kinetiqo-trainer.exe" not in names or "antplus-bridge.bin" not in names:
                    errors.append("ZIP archive missing kinetiqo-trainer.exe or antplus-bridge.bin")

    return errors


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--package-dir", required=True, type=Path)
    parser.add_argument("--zip-path", type=Path)
    parser.add_argument("--manifest", type=Path)
    args = parser.parse_args()

    errors = verify_package(args.package_dir, args.zip_path, args.manifest)
    if errors:
        for err in errors:
            print(f"[ERROR] {err}", file=sys.stderr)
        return 1
    print(f"[OK] Verified Windows cross package: {args.package_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
