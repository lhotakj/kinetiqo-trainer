import os
import shutil
import subprocess
import tempfile
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
ANDROID = "{http://schemas.android.com/apk/res/android}"


class AndroidTtsTests(unittest.TestCase):
    def test_tts_service_visibility_in_both_flavors(self):
        for flavor in ("phone", "tv"):
            with self.subTest(flavor=flavor):
                manifest = ROOT / "packaging" / "android" / flavor / "AndroidManifest.xml"
                actions = ET.parse(manifest).getroot().findall("./queries/intent/action")
                self.assertIn(
                    "android.intent.action.TTS_SERVICE",
                    [action.get(ANDROID + "name") for action in actions],
                )

    @unittest.skipIf(os.name == "nt" or not shutil.which("bash"), "Requires Unix Bash")
    def test_artifact_selection_ignores_gradle_intermediates(self):
        helper = ROOT / "scripts" / "android-artifact-path.sh"
        with tempfile.TemporaryDirectory(prefix="android artifact ") as directory:
            build = Path(directory)
            intermediate = build / "android-build" / "build" / "intermediates" / "intermediary-bundle.aab"
            intermediate.parent.mkdir(parents=True)
            intermediate.touch()
            apk = build / "android-build" / "kinetiqo-trainer.apk"
            apk.touch()
            for config, variant in (("Release", "release"), ("RelWithDebInfo", "release"), ("Debug", "debug")):
                bundle = build / "android-build" / "build" / "outputs" / "bundle" / variant / f"android-build-{variant}.aab"
                bundle.parent.mkdir(parents=True, exist_ok=True)
                bundle.touch()
                for kind, expected in (("apk", apk), ("aab", bundle)):
                    with self.subTest(config=config, kind=kind):
                        result = subprocess.run(
                            ["bash", str(helper), kind, str(build), config],
                            capture_output=True, text=True, check=True,
                        )
                        self.assertEqual(result.stdout.strip(), str(expected))
            bundle.unlink()
            result = subprocess.run(
                ["bash", str(helper), "aab", str(build), "Debug"],
                capture_output=True, text=True,
            )
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("output missing", result.stderr)


if __name__ == "__main__":
    unittest.main()
