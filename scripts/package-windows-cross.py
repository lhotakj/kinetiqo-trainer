#!/usr/bin/env python3
"""Deterministic Windows x64 cross-build runtime packager and test-bundle exporter."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import subprocess
import sys
import uuid
import zipfile
from collections import deque
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from pe_inspect import PEFormatError, inspect_pe  # noqa: E402

WINDOWS_SYSTEM_DLLS = frozenset({
    "advapi32.dll",
    "authz.dll",
    "avrt.dll",
    "bcrypt.dll",
    "bcryptprimitives.dll",
    "bluetoothapis.dll",
    "bthprops.cpl",
    "cfgmgr32.dll",
    "combase.dll",
    "comdlg32.dll",
    "concrt140.dll",
    "crypt32.dll",
    "d2d1.dll",
    "d3d11.dll",
    "d3d12.dll",
    "d3d9.dll",
    "dbghelp.dll",
    "dcomp.dll",
    "dnsapi.dll",
    "dwmapi.dll",
    "dwrite.dll",
    "dxgi.dll",
    "dxva2.dll",
    "evr.dll",
    "gdi32.dll",
    "icuuc.dll",
    "imm32.dll",
    "iphlpapi.dll",
    "kernel32.dll",
    "ksuser.dll",
    "mf.dll",
    "mfplat.dll",
    "mfreadwrite.dll",
    "mmdevapi.dll",
    "mpr.dll",
    "mscms.dll",
    "msvcp140.dll",
    "msvcp140_1.dll",
    "msvcp140_2.dll",
    "msvcrt.dll",
    "ncrypt.dll",
    "netapi32.dll",
    "normaliz.dll",
    "ntdll.dll",
    "ole32.dll",
    "oleaut32.dll",
    "opengl32.dll",
    "powrprof.dll",
    "propsys.dll",
    "psapi.dll",
    "rpcrt4.dll",
    "secur32.dll",
    "setupapi.dll",
    "shell32.dll",
    "shlwapi.dll",
    "strmiids.dll",
    "ucrtbase.dll",
    "uiautomationcore.dll",
    "user32.dll",
    "userenv.dll",
    "uxtheme.dll",
    "vcruntime140.dll",
    "vcruntime140_1.dll",
    "version.dll",
    "winhttp.dll",
    "winmm.dll",
    "winspool.drv",
    "wintrust.dll",
    "ws2_32.dll",
    "wtsapi32.dll",
})


def is_windows_system_or_apiset(dll_name: str) -> bool:
    lower = dll_name.lower()
    return lower.startswith(("api-ms-win-", "ext-ms-win-")) or lower in WINDOWS_SYSTEM_DLLS


def is_debug_qt_or_plugin_dll(filename: str) -> bool:
    lower = filename.lower()
    if not lower.endswith(".dll"):
        return False
    stem = lower[:-4]
    if stem.startswith("qt6") and stem.endswith("d"):
        return True
    known_debug_plugins = {
        "qwindowsd", "qsqlited", "qtexttospeech_sapid", "qtexttospeech_winrtd",
        "qtexttospeech_mockd", "qopensslbackendd", "qschannelbackendd",
        "qcertonlybackendd", "windowsmediaplugind", "ffmpegmediaplugind",
        "qmodernwindowsstyled",
    }
    return stem in known_debug_plugins


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def build_case_insensitive_dll_index(search_dirs: list[Path]) -> dict[str, Path]:
    index: dict[str, Path] = {}
    seen_exact: dict[str, list[Path]] = {}
    for directory in search_dirs:
        if not directory.is_dir():
            continue
        for entry in sorted(directory.iterdir(), key=lambda p: p.name):
            if not entry.is_file() or not entry.name.lower().endswith(".dll"):
                continue
            key = entry.name.lower()
            seen_exact.setdefault(key, []).append(entry)
            if key not in index:
                index[key] = entry
    for key, matches in seen_exact.items():
        names = {m.name for m in matches}
        if len(names) > 1:
            raise RuntimeError(f"Case-colliding DLL candidates for {key}: {sorted(names)}")
        if len(matches) > 1:
            # Ambiguous duplicate across search directories with different contents
            hashes = {sha256_file(m) for m in matches}
            if len(hashes) > 1:
                raise RuntimeError(
                    f"Ambiguous DLL candidates for {key}: {[str(m) for m in matches]}"
                )
    return index


def resolve_runtime_closure(
    root_binaries: list[Path],
    dll_index: dict[str, Path],
) -> tuple[dict[str, Path], list[str]]:
    """Resolve transitive PE imports and delay-imports without falling into cycles."""
    queue: deque[Path] = deque(root_binaries)
    visited_files: set[Path] = set()
    staged_dlls: dict[str, Path] = {}
    system_deps: set[str] = set()

    while queue:
        current = queue.popleft()
        resolved_current = current.resolve()
        if resolved_current in visited_files:
            continue
        visited_files.add(resolved_current)

        info = inspect_pe(current)
        if not info.is_amd64:
            raise RuntimeError(f"Non-AMD64 PE binary in runtime closure: {current} (machine=0x{info.machine:x})")

        for dep in info.all_imports:
            dep_lower = dep.lower()
            if is_debug_qt_or_plugin_dll(dep):
                raise RuntimeError(f"Refusing Debug DLL dependency '{dep}' imported by {current.name}")
            if dep_lower in dll_index:
                candidate = dll_index[dep_lower]
                if dep_lower not in staged_dlls:
                    staged_dlls[dep_lower] = candidate
                    queue.append(candidate)
            elif is_windows_system_or_apiset(dep):
                system_deps.add(dep_lower)
            else:
                raise RuntimeError(f"Unresolved non-system DLL '{dep}' imported by {current.name}")

    return staged_dlls, sorted(system_deps)


def select_qt_plugins(qt_plugins_dir: Path) -> dict[str, list[Path]]:
    """Select required release Qt plugins and reject mock/debug speech plugins."""
    selected: dict[str, list[Path]] = {}

    required_single = {
        "platforms": ["qwindows.dll"],
        "sqldrivers": ["qsqlite.dll"],
    }
    for category, names in required_single.items():
        cat_dir = qt_plugins_dir / category
        for name in names:
            candidate = cat_dir / name
            if not candidate.is_file():
                raise RuntimeError(f"Missing required Qt plugin: {candidate}")
            selected.setdefault(category, []).append(candidate)

    speech_dir = qt_plugins_dir / "texttospeech"
    if not speech_dir.is_dir():
        raise RuntimeError(f"Missing Qt texttospeech plugin directory: {speech_dir}")
    speech_plugins: list[Path] = []
    for entry in sorted(speech_dir.iterdir(), key=lambda p: p.name):
        if not entry.is_file() or not entry.name.lower().endswith(".dll"):
            continue
        lower = entry.name.lower()
        if "mock" in lower or is_debug_qt_or_plugin_dll(entry.name):
            continue
        if "sapi" in lower or "winrt" in lower:
            speech_plugins.append(entry)
    if not speech_plugins:
        raise RuntimeError(f"No production SAPI/WinRT speech plugins found in {speech_dir}")
    selected["texttospeech"] = speech_plugins

    for optional_cat in ("tls", "multimedia", "styles"):
        cat_dir = qt_plugins_dir / optional_cat
        if not cat_dir.is_dir():
            continue
        for entry in sorted(cat_dir.iterdir(), key=lambda p: p.name):
            if entry.is_file() and entry.name.lower().endswith(".dll") and not is_debug_qt_or_plugin_dll(entry.name):
                selected.setdefault(optional_cat, []).append(entry)

    return selected


def create_deterministic_zip(source_dir: Path, zip_path: Path) -> None:
    fixed_dt = (2026, 1, 1, 0, 0, 0)
    files = sorted(
        (p for p in source_dir.rglob("*") if p.is_file()),
        key=lambda p: p.relative_to(source_dir).as_posix(),
    )
    with zipfile.ZipFile(zip_path, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as zf:
        for file_path in files:
            rel = file_path.relative_to(source_dir).as_posix()
            info = zipfile.ZipInfo(rel, date_time=fixed_dt)
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o100644 << 16
            zf.writestr(info, file_path.read_bytes())


def git_revision(workspace: Path) -> tuple[str, bool]:
    try:
        rev = subprocess.check_output(
            ["git", "rev-parse", "HEAD"], cwd=workspace, text=True, stderr=subprocess.DEVNULL
        ).strip()
        dirty = bool(
            subprocess.check_output(
                ["git", "status", "--porcelain"], cwd=workspace, text=True, stderr=subprocess.DEVNULL
            ).strip()
        )
        return rev, dirty
    except Exception:
        return "unknown", True


def stage_and_package(
    *,
    workspace: Path,
    build_dir: Path,
    output_dir: Path,
    qt_target: Path,
    version: str,
    bridge_exe: Path,
    rust_tests_json: Path | None = None,
    wine_results_json: Path | None = None,
    lock_file: Path | None = None,
    extra_dll_dirs: list[Path] | None = None,
) -> dict[str, object]:
    app_exe = build_dir / "kinetiqo-trainer.exe"
    if not app_exe.is_file():
        raise RuntimeError(f"Missing GUI executable: {app_exe}")
    if not bridge_exe.is_file():
        raise RuntimeError(f"Missing bridge executable: {bridge_exe}")

    qt_bin = qt_target / "bin"
    qt_plugins = qt_target / "plugins"
    dll_search_dirs = [qt_bin, *(extra_dll_dirs or [])]
    dll_index = build_case_insensitive_dll_index(dll_search_dirs)
    plugins = select_qt_plugins(qt_plugins)

    root_pe_files = [app_exe, bridge_exe]
    for plugin_list in plugins.values():
        root_pe_files.extend(plugin_list)

    staged_dlls, system_deps = resolve_runtime_closure(root_pe_files, dll_index)

    cross_out = output_dir / "windows-cross"
    cross_out.mkdir(parents=True, exist_ok=True)
    stage_root = cross_out / f".staging-{uuid.uuid4().hex}"
    runtime_stage = stage_root / "runtime"
    tests_stage = stage_root / "tests"
    reports_stage = stage_root / "reports"
    runtime_stage.mkdir(parents=True)
    tests_stage.mkdir(parents=True)
    reports_stage.mkdir(parents=True)

    try:
        shutil.copy2(app_exe, runtime_stage / "kinetiqo-trainer.exe")
        shutil.copy2(bridge_exe, runtime_stage / "antplus-bridge.bin")

        provenance: dict[str, str] = {
            "kinetiqo-trainer.exe": str(app_exe.name),
            "antplus-bridge.bin": str(bridge_exe.name),
        }
        for _, src_dll in sorted(staged_dlls.items()):
            shutil.copy2(src_dll, runtime_stage / src_dll.name)
            provenance[src_dll.name] = f"qt-target/bin/{src_dll.name}"

        for category, plugin_paths in sorted(plugins.items()):
            cat_target = runtime_stage / category
            cat_target.mkdir(parents=True, exist_ok=True)
            for plugin in plugin_paths:
                shutil.copy2(plugin, cat_target / plugin.name)
                provenance[f"{category}/{plugin.name}"] = f"qt-target/plugins/{category}/{plugin.name}"

        # Export relocatable Windows test bundle.
        exported_cpp_tests: list[dict[str, object]] = []
        cpp_tests_meta = build_dir / "kinetiqo-windows-tests.json"
        if cpp_tests_meta.is_file():
            meta = json.loads(cpp_tests_meta.read_text(encoding="utf-8"))
            for item in meta.get("tests", []):
                exe_path = build_dir / item["executable"]
                if exe_path.is_file():
                    shutil.copy2(exe_path, tests_stage / exe_path.name)
                    exported_cpp_tests.append(item)

        # Export test-only Qt plugins into tests/plugins/ (never into runtime/).
        test_only_plugins = [
            ("texttospeech", "qtexttospeech_mock.dll"),
            ("platforms", "qoffscreen.dll"),
        ]
        for category, filename in test_only_plugins:
            src_plugin = qt_plugins / category / filename
            if src_plugin.is_file():
                dest_dir = tests_stage / "plugins" / category
                dest_dir.mkdir(parents=True, exist_ok=True)
                shutil.copy2(src_plugin, dest_dir / filename)

        exported_rust_tests: list[dict[str, str]] = []
        if rust_tests_json and rust_tests_json.is_file():
            rust_meta = json.loads(rust_tests_json.read_text(encoding="utf-8"))
            for item in rust_meta.get("tests", []):
                exe_path = Path(item["executable"])
                if exe_path.is_file():
                    shutil.copy2(exe_path, tests_stage / exe_path.name)
                    exported_rust_tests.append({"name": item["name"], "executable": exe_path.name})

        (tests_stage / "windows-tests-manifest.json").write_text(
            json.dumps(
                {
                    "schema_version": 1,
                    "cpp_tests": exported_cpp_tests,
                    "rust_tests": exported_rust_tests,
                },
                indent=2,
            ),
            encoding="utf-8",
        )

        zip_name = f"kinetiqo-trainer-windows-x64-cross-{version}.zip"
        stage_zip = stage_root / zip_name
        create_deterministic_zip(runtime_stage, stage_zip)

        runtime_hashes = {
            p.relative_to(runtime_stage).as_posix(): sha256_file(p)
            for p in sorted(runtime_stage.rglob("*"))
            if p.is_file()
        }
        rev, dirty = git_revision(workspace)
        lock_data = json.loads(lock_file.read_text(encoding="utf-8")) if lock_file and lock_file.is_file() else {}
        wine_data = (
            json.loads(wine_results_json.read_text(encoding="utf-8"))
            if wine_results_json and wine_results_json.is_file()
            else {"status": "compiled-not-run", "results": []}
        )

        manifest = {
            "schema_version": 1,
            "version": version,
            "target_triple": "x86_64-pc-windows-msvc",
            "configuration": "Release",
            "git_revision": rev,
            "git_dirty": dirty,
            "image_lock": lock_data.get("image", {}),
            "zip_filename": zip_name,
            "zip_sha256": sha256_file(stage_zip),
            "system_dlls": system_deps,
            "provenance": provenance,
            "runtime_files": runtime_hashes,
            "wine_tests": wine_data,
            "windows_validation_status": "pending-windows-execution",
        }
        manifest_path = reports_stage / "package-manifest.json"
        manifest_path.write_text(json.dumps(manifest, indent=2), encoding="utf-8")
        (reports_stage / "checksums.sha256").write_text(
            f"{manifest['zip_sha256']}  {zip_name}\n", encoding="utf-8"
        )

        # Atomic replacement into final output paths.
        final_version_dir = cross_out / version
        if final_version_dir.exists():
            shutil.rmtree(final_version_dir)
        final_version_dir.mkdir(parents=True, exist_ok=True)
        shutil.move(str(runtime_stage), str(final_version_dir / "runtime"))
        shutil.move(str(tests_stage), str(final_version_dir / "tests"))
        shutil.move(str(reports_stage), str(final_version_dir / "reports"))
        os.replace(stage_zip, cross_out / zip_name)
        return manifest
    finally:
        if stage_root.exists():
            shutil.rmtree(stage_root, ignore_errors=True)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--workspace", required=True, type=Path)
    parser.add_argument("--build-dir", required=True, type=Path)
    parser.add_argument("--output-dir", required=True, type=Path)
    parser.add_argument("--qt-target", required=True, type=Path)
    parser.add_argument("--version", required=True)
    parser.add_argument("--bridge-exe", required=True, type=Path)
    parser.add_argument("--rust-tests", type=Path)
    parser.add_argument("--wine-results", type=Path)
    parser.add_argument("--lock-file", type=Path)
    args = parser.parse_args()

    stage_and_package(
        workspace=args.workspace,
        build_dir=args.build_dir,
        output_dir=args.output_dir,
        qt_target=args.qt_target,
        version=args.version,
        bridge_exe=args.bridge_exe,
        rust_tests_json=args.rust_tests,
        wine_results_json=args.wine_results,
        lock_file=args.lock_file,
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
