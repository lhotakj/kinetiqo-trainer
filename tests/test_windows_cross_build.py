import importlib.util
import json
import os
import shutil
import struct
import subprocess
import tempfile
import unittest
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SCRIPTS_DIR = ROOT / "scripts"
def find_bash() -> str | None:
    if os.name == "nt":
        git_bash = Path(r"C:\Program Files\Git\bin\bash.exe")
        if git_bash.is_file():
            return str(git_bash)
        found = shutil.which("bash")
        if found and "system32" not in found.lower():
            return found
        return None
    return shutil.which("bash")


BASH = find_bash()


def load_module(name: str, path: Path):
    import sys
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    assert spec and spec.loader
    sys.modules[name] = module
    spec.loader.exec_module(module)
    return module


pe_inspect = load_module("pe_inspect", SCRIPTS_DIR / "pe_inspect.py")
packager = load_module("package_windows_cross", SCRIPTS_DIR / "package-windows-cross.py")
verifier = load_module("verify_windows_package", SCRIPTS_DIR / "verify-windows-package.py")


def build_synthetic_pe(
    *,
    machine: int = 0x8664,
    subsystem: int = 2,
    imports: list[str] | None = None,
    delay_imports: list[str] | None = None,
) -> bytes:
    """Create a minimal valid PE32+ (or x86) binary with optional import/delay-import tables."""
    imports = imports or []
    delay_imports = delay_imports or []

    pe_offset = 0x80
    coff_size = 20
    num_dd = 16
    opt_size = 112 + num_dd * 8 if machine == 0x8664 else 96 + num_dd * 8
    sec_hdr_size = 40
    headers_end = pe_offset + 4 + coff_size + opt_size + sec_hdr_size
    raw_ptr = ((headers_end + 0x1FF) // 0x200) * 0x200
    vaddr = 0x1000

    sec_data = bytearray()
    imp_rva = 0
    imp_size = 0
    dimp_rva = 0
    dimp_size = 0

    def append_cstr(text: str) -> int:
        rva = vaddr + len(sec_data)
        sec_data.extend(text.encode("ascii") + b"\x00")
        return rva

    if imports:
        name_rvas = [append_cstr(name) for name in imports]
        while len(sec_data) % 4:
            sec_data.append(0)
        imp_rva = vaddr + len(sec_data)
        for nrva in name_rvas:
            sec_data.extend(struct.pack("<IIIII", 1, 0, 0, nrva, 1))
        sec_data.extend(b"\x00" * 20)
        imp_size = (len(imports) + 1) * 20

    if delay_imports:
        d_name_rvas = [append_cstr(name) for name in delay_imports]
        while len(sec_data) % 4:
            sec_data.append(0)
        dimp_rva = vaddr + len(sec_data)
        for nrva in d_name_rvas:
            sec_data.extend(struct.pack("<IIIIIIII", 1, nrva, 1, 1, 1, 0, 0, 0))
        sec_data.extend(b"\x00" * 32)
        dimp_size = (len(delay_imports) + 1) * 32

    if not sec_data:
        sec_data.extend(b"\x00" * 16)
    raw_size = ((len(sec_data) + 0x1FF) // 0x200) * 0x200
    sec_padded = bytes(sec_data).ljust(raw_size, b"\x00")

    buf = bytearray(raw_ptr)
    buf[0:2] = b"MZ"
    struct.pack_into("<I", buf, 0x3C, pe_offset)
    buf[pe_offset : pe_offset + 4] = b"PE\x00\x00"
    coff_off = pe_offset + 4
    struct.pack_into("<HHIIIHH", buf, coff_off, machine, 1, 0, 0, 0, opt_size, 0x22)

    opt_off = coff_off + coff_size
    magic = 0x20B if machine == 0x8664 else 0x10B
    struct.pack_into("<H", buf, opt_off, magic)
    struct.pack_into("<H", buf, opt_off + 68, subsystem)
    if machine == 0x8664:
        struct.pack_into("<I", buf, opt_off + 108, num_dd)
        dd_off = opt_off + 112
    else:
        struct.pack_into("<I", buf, opt_off + 92, num_dd)
        dd_off = opt_off + 96

    struct.pack_into("<II", buf, dd_off + 1 * 8, imp_rva, imp_size)
    struct.pack_into("<II", buf, dd_off + 13 * 8, dimp_rva, dimp_size)

    sec_off = opt_off + opt_size
    struct.pack_into("<8sIIII", buf, sec_off, b".rdata\x00\x00", len(sec_data), vaddr, raw_size, raw_ptr)
    return bytes(buf) + sec_padded


class WindowsCrossLockTests(unittest.TestCase):
    def test_lock_matches_rust_toolchain(self):
        lock = json.loads((ROOT / "docker" / "windows-builder.lock.json").read_text(encoding="utf-8"))
        rust_toml = (ROOT / "rust-toolchain.toml").read_text(encoding="utf-8")
        self.assertEqual(lock["image"]["repository"], "kinetiqo/trainer-windows-cross-builder")
        self.assertFalse(lock["distribution_policy"]["push_allowed"])
        self.assertTrue(lock["distribution_policy"]["requires_license_consent"])
        self.assertIn(f'channel = "{lock["toolchain"]["rust"]["channel"]}"', rust_toml)


@unittest.skipUnless(BASH, "bash is required for build.sh CLI tests")
class WindowsCrossBuildCliTests(unittest.TestCase):
    def run_build_sh(self, *args):
        env = os.environ.copy()
        env.pop("KINETIQO_BUILDER_IMAGE", None)
        env.pop("KINETIQO_WINDOWS_BUILDER_IMAGE", None)
        return subprocess.run(
            [BASH, str(ROOT / "build.sh"), *args],
            cwd=ROOT,
            env=env,
            capture_output=True,
            text=True,
            errors="replace",
            timeout=30,
        )

    def test_dry_run_windows_builder_and_cross(self):
        r1 = self.run_build_sh("windows-builder", "--accept-microsoft-sdk-license", "--dry-run")
        self.assertEqual(r1.returncode, 0, r1.stderr)
        self.assertIn("Dockerfile.windows-cross", r1.stdout)
        self.assertIn("trainer-windows-cross-builder", r1.stdout)

        r2 = self.run_build_sh("windows-x64-cross", "--dry-run", "--version", "1.2.3")
        self.assertEqual(r2.returncode, 0, r2.stderr)
        self.assertIn("/workspace/scripts/build-windows-cross.sh", r2.stdout)
        self.assertIn("--version 1.2.3", r2.stdout)

    def test_cli_rejections(self):
        cases = [
            (("windows-builder", "--dry-run"), "--accept-microsoft-sdk-license"),
            (("windows-builder", "--accept-microsoft-sdk-license", "--push", "--dry-run"), "Pushing the Windows cross-builder"),
            (("windows-x64-cross", "--config", "Debug", "--dry-run"), "--config Release"),
            (("windows-x64-cross", "--platform", "linux-arm64", "--dry-run"), "unsupported for windows-x64-cross"),
            (("windows-x64-cross", "--skip-tests", "--windows-tests", "wine", "--dry-run"), "cannot be combined"),
            (("windows-x64-cross", "linux-x64", "--image", "custom:1", "--dry-run"), "Cannot combine Windows cross targets"),
            (("windows-x64-cross", "--build-dir", "/", "--dry-run"), "unsafe --build-dir"),
        ]
        for args, expected in cases:
            with self.subTest(args=args):
                res = self.run_build_sh(*args)
                self.assertNotEqual(res.returncode, 0)
                self.assertIn(expected, res.stderr)


class WindowsCrossPackagingTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = Path(self.tmp.name)
        self.workspace = self.root / "ws"
        self.build_dir = self.root / "build"
        self.output_dir = self.root / "out"
        self.qt_target = self.root / "qt-target"
        (self.workspace).mkdir()
        (self.build_dir).mkdir()
        (self.output_dir).mkdir()
        (self.qt_target / "bin").mkdir(parents=True)
        for cat in ("platforms", "sqldrivers", "texttospeech"):
            (self.qt_target / "plugins" / cat).mkdir(parents=True)

        # Create valid AMD64 fixtures with dependency cycle + delay import + API-set
        (self.build_dir / "kinetiqo-trainer.exe").write_bytes(
            build_synthetic_pe(
                subsystem=2,
                imports=["Qt6Core.dll", "KERNEL32.dll", "api-ms-win-crt-runtime-l1-1-0.dll"],
                delay_imports=["Qt6Widgets.dll"],
            )
        )
        (self.build_dir / "antplus-bridge.exe").write_bytes(
            build_synthetic_pe(subsystem=3, imports=["KERNEL32.dll", "bcrypt.dll"])
        )
        # Cycle: Qt6Core.dll <-> Qt6Widgets.dll
        (self.qt_target / "bin" / "Qt6Core.dll").write_bytes(
            build_synthetic_pe(subsystem=2, imports=["Qt6Widgets.dll", "KERNEL32.dll"])
        )
        (self.qt_target / "bin" / "Qt6Widgets.dll").write_bytes(
            build_synthetic_pe(subsystem=2, imports=["Qt6Core.dll", "USER32.dll"])
        )
        (self.qt_target / "plugins" / "platforms" / "qwindows.dll").write_bytes(
            build_synthetic_pe(subsystem=2, imports=["Qt6Core.dll"])
        )
        (self.qt_target / "plugins" / "sqldrivers" / "qsqlite.dll").write_bytes(
            build_synthetic_pe(subsystem=2, imports=["Qt6Core.dll"])
        )
        (self.qt_target / "plugins" / "texttospeech" / "qtexttospeech_sapi.dll").write_bytes(
            build_synthetic_pe(subsystem=2, imports=["Qt6Core.dll"])
        )

    def tearDown(self):
        self.tmp.cleanup()

    def test_happy_path_packaging_and_verification(self):
        manifest = packager.stage_and_package(
            workspace=self.workspace,
            build_dir=self.build_dir,
            output_dir=self.output_dir,
            qt_target=self.qt_target,
            version="1.2.3",
            bridge_exe=self.build_dir / "antplus-bridge.exe",
        )
        runtime_dir = self.output_dir / "windows-cross" / "1.2.3" / "runtime"
        zip_path = self.output_dir / "windows-cross" / manifest["zip_filename"]
        manifest_path = self.output_dir / "windows-cross" / "1.2.3" / "reports" / "package-manifest.json"
        self.assertEqual(verifier.verify_package(runtime_dir, zip_path, manifest_path), [])
        self.assertFalse(list((self.output_dir / "windows-cross").glob(".staging-*")))

    def test_rejects_debug_dll_and_cleans_staging(self):
        (self.qt_target / "bin" / "Qt6Cored.dll").write_bytes(build_synthetic_pe())
        (self.build_dir / "kinetiqo-trainer.exe").write_bytes(
            build_synthetic_pe(imports=["Qt6Cored.dll"])
        )
        with self.assertRaises(RuntimeError):
            packager.stage_and_package(
                workspace=self.workspace,
                build_dir=self.build_dir,
                output_dir=self.output_dir,
                qt_target=self.qt_target,
                version="1.2.3",
                bridge_exe=self.build_dir / "antplus-bridge.exe",
            )
        self.assertFalse(list((self.output_dir / "windows-cross").glob(".staging-*")))

    def test_rejects_wrong_architecture_and_mock_speech(self):
        packager.stage_and_package(
            workspace=self.workspace,
            build_dir=self.build_dir,
            output_dir=self.output_dir,
            qt_target=self.qt_target,
            version="1.2.3",
            bridge_exe=self.build_dir / "antplus-bridge.exe",
        )
        runtime_dir = self.output_dir / "windows-cross" / "1.2.3" / "runtime"
        (runtime_dir / "texttospeech" / "qtexttospeech_mock.dll").write_bytes(build_synthetic_pe())
        errs = verifier.verify_package(runtime_dir, None, None)
        self.assertTrue(any("mock speech" in e for e in errs), errs)

        (runtime_dir / "Qt6Core.dll").write_bytes(build_synthetic_pe(machine=0x014C))
        errs2 = verifier.verify_package(runtime_dir, None, None)
        self.assertTrue(any("Non-AMD64" in e for e in errs2), errs2)

    def test_rejects_case_collision_and_path_traversal_zip(self):
        extra = self.root / "extra"
        extra.mkdir()
        (extra / "qt6core.dll").write_bytes(build_synthetic_pe())
        with self.assertRaises(RuntimeError):
            packager.build_case_insensitive_dll_index([self.qt_target / "bin", extra])

        bad_zip = self.root / "bad.zip"
        with zipfile.ZipFile(bad_zip, "w") as zf:
            zf.writestr("../evil.txt", "x")
        errs = verifier.verify_package(self.build_dir, bad_zip, None)
        self.assertTrue(any("Unsafe path" in e for e in errs), errs)


if __name__ == "__main__":
    unittest.main()
