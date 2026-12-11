import struct
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
ANDROID = "{http://schemas.android.com/apk/res/android}"


def png_size(path):
    with path.open("rb") as image:
        header = image.read(24)
    if header[:8] != b"\x89PNG\r\n\x1a\n" or header[12:16] != b"IHDR":
        raise ValueError(f"{path} is not a PNG image")
    return struct.unpack(">II", header[16:24])


class AndroidBrandingTests(unittest.TestCase):
    def test_launcher_icons_use_project_logo(self):
        logo = (ROOT / "packaging" / "kinetiqo-trainer.png").read_bytes()
        for flavor in ("phone", "tv"):
            with self.subTest(flavor=flavor):
                package = ROOT / "packaging" / "android" / flavor
                app = ET.parse(package / "AndroidManifest.xml").getroot().find("application")
                self.assertEqual(app.get(ANDROID + "icon"), "@drawable/kinetiqo_icon")
                icon = package / "res" / "drawable-nodpi" / "kinetiqo_icon.png"
                self.assertEqual(icon.read_bytes(), logo)
                self.assertEqual(png_size(icon), (96, 96))

    def test_tv_banner_is_declared_and_sized_for_xhdpi(self):
        package = ROOT / "packaging" / "android" / "tv"
        app = ET.parse(package / "AndroidManifest.xml").getroot().find("application")
        self.assertEqual(app.get(ANDROID + "banner"), "@drawable/leanback_banner")
        banner = package / "res" / "drawable-xhdpi" / "leanback_banner.png"
        self.assertEqual(png_size(banner), (320, 180))


if __name__ == "__main__":
    unittest.main()
