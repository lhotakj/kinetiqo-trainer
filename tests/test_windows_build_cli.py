import os
import shutil
import subprocess
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
POWERSHELL = shutil.which("powershell.exe") if os.name == "nt" else None


@unittest.skipUnless(POWERSHELL, "Windows PowerShell is required")
class WindowsBuildCliTests(unittest.TestCase):
    def run_build(self, *args):
        return subprocess.run(
            [POWERSHELL, "-NoProfile", "-NonInteractive", "-File", str(ROOT / "build.ps1"), *args],
            cwd=ROOT, capture_output=True, text=True, errors="replace", timeout=30,
        )

    def test_help_and_new_options(self):
        cases = [
            ("--help",),
            ("windows-x64", "--config", "Debug", "--jobs", "2", "--help"),
            ("--config=RelWithDebInfo", "--build-dir=custom build", "-g", "vs", "-v", "1.2.3", "windows", "-h"),
            ("x64", "--package-dir", "package", "--qt-root", "C:\\Qt", "--clean", "--skip-tests", "--force-deploy", "--bootstrap", "--run", "--help"),
            ("-Config", "Debug", "-BuildDir", "build", "-Generator", "VisualStudio", "-Zip", "-Help"),
        ]
        for args in cases:
            with self.subTest(args=args):
                result = self.run_build(*args)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertIn("KINETIQO TRAINER UNIFIED BUILD", result.stdout)
                self.assertIn("--skip-deploy", result.stdout)
                self.assertFalse(result.stderr, result.stderr)

    def test_invalid_options(self):
        cases = [
            (("--config",), "Missing value"),
            (("--config", "--help"), "Missing value"),
            (("--build-dir=",), "Missing value"),
            (("--config", "Invalid"), "Unsupported --config"),
            (("--generator", "Invalid"), "Unsupported --generator"),
            (("--jobs", "0"), "positive integer"),
            (("--jobs", "999999999999999999999"), "positive integer"),
            (("--clean=false",), "does not accept a value"),
            (("--zip", "--skip-deploy"), "cannot be combined"),
            (("linux-x64",), "Unknown option or target"),
        ]
        for args, message in cases:
            with self.subTest(args=args):
                result = self.run_build(*args)
                self.assertEqual(result.returncode, 2, result.stderr)
                self.assertIn(message, result.stderr)


if __name__ == "__main__":
    unittest.main()
