"""Vector branding validation: real SVG, required geometry and palette."""
from __future__ import annotations

import unittest
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BRANDING = ROOT / "assets" / "branding"
SVG_FILES = [
    "jailpanion-mark.svg",
    "jailpanion-appicon-fg.svg",
    "jailpanion-monochrome.svg",
]
REQUIRED_TAGS = {"path", "circle", "rect", "linearGradient"}
REQUIRED_COLORS = {"#0070D1", "#53B1FF", "#0B0E14"}


class BrandingTests(unittest.TestCase):
    def test_svg_files_exist_and_are_vector(self):
        for name in SVG_FILES:
            svg = BRANDING / name
            self.assertTrue(svg.is_file(), f"missing vector asset: {svg}")
            root = ET.parse(svg).getroot()
            self.assertEqual(root.attrib.get("viewBox"), "0 0 1024 1024", name)
            self.assertIsNone(root.find(".//{http://www.w3.org/2000/svg}image"), name)
            tags = {el.tag.split("}")[-1] for el in root.iter()}
            self.assertTrue(REQUIRED_TAGS.issubset(tags), f"{name} missing tags: {REQUIRED_TAGS - tags}")
            text = svg.read_text(encoding="utf-8")
            expected_colors = REQUIRED_COLORS if name != "jailpanion-monochrome.svg" else {
                "#0B0E14", "#FFFFFF", "#E5E5E5"
            }
            for color in expected_colors:
                self.assertIn(color, text.upper(), f"{name} missing palette color {color}")
            self.assertNotIn("http://", text.replace('xmlns="http://www.w3.org/2000/svg"', ""))
            self.assertNotIn("https://", text)

    def test_no_raster_sources_in_branding_dir(self):
        rasters = [p.name for p in BRANDING.iterdir() if p.suffix.lower() in {".png", ".jpg", ".webp"}]
        self.assertEqual(rasters, [], "vector SVGs must be the only branding sources")


if __name__ == "__main__":
    unittest.main()
