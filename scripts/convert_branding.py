#!/usr/bin/env python3
"""Deterministically convert the vector brand SVGs to PNG build assets.

Source of truth: assets/branding/*.svg. Never uses raster sources or remote URLs.
Requires rsvg-convert (librsvg2-bin) or resvg on PATH.
"""
from __future__ import annotations

import argparse
import json
import os
import shutil
import struct
import subprocess
from pathlib import Path

APPICON_SIZES = [
    ("icon-20@2x.png", 40),
    ("icon-20@3x.png", 60),
    ("icon-29@1x.png", 29),
    ("icon-29@2x.png", 58),
    ("icon-29@3x.png", 87),
    ("icon-40@2x.png", 80),
    ("icon-40@3x.png", 120),
    ("icon-60@2x.png", 120),
    ("icon-60@3x.png", 180),
    ("icon-76@2x.png", 152),
    ("icon-83.5@2x.png", 167),
    ("icon-1024.png", 1024),
]

CONTENTS = {
    "images": [
        {"filename": "icon-20@2x.png", "idiom": "iphone", "size": "20x20", "scale": "2x"},
        {"filename": "icon-20@3x.png", "idiom": "iphone", "size": "20x20", "scale": "3x"},
        {"filename": "icon-29@1x.png", "idiom": "iphone", "size": "29x29", "scale": "1x"},
        {"filename": "icon-29@2x.png", "idiom": "iphone", "size": "29x29", "scale": "2x"},
        {"filename": "icon-29@3x.png", "idiom": "iphone", "size": "29x29", "scale": "3x"},
        {"filename": "icon-40@2x.png", "idiom": "iphone", "size": "40x40", "scale": "2x"},
        {"filename": "icon-40@3x.png", "idiom": "iphone", "size": "40x40", "scale": "3x"},
        {"filename": "icon-60@2x.png", "idiom": "iphone", "size": "60x60", "scale": "2x"},
        {"filename": "icon-60@3x.png", "idiom": "iphone", "size": "60x60", "scale": "3x"},
        {"filename": "icon-76@2x.png", "idiom": "ipad", "size": "76x76", "scale": "2x"},
        {"filename": "icon-83.5@2x.png", "idiom": "ipad", "size": "83.5x83.5", "scale": "2x"},
        {"filename": "icon-1024.png", "idiom": "ios-marketing", "size": "1024x1024", "scale": "1x"},
    ],
    "info": {"author": "xcode", "version": 1},
}


def converter_command(svg: Path, png: Path, size: int) -> list[str]:
    if shutil.which("rsvg-convert"):
        return ["rsvg-convert", "-w", str(size), "-h", str(size), "-o", str(png), str(svg)]
    if shutil.which("resvg"):
        return ["resvg", "--width", str(size), "--height", str(size), str(svg), str(png)]
    raise SystemExit("install rsvg-convert (librsvg2-bin) or resvg to convert SVG branding")


def convert(svg: Path, png: Path, size: int) -> None:
    png.parent.mkdir(parents=True, exist_ok=True)
    env = os.environ.copy()
    env["SOURCE_DATE_EPOCH"] = "0"
    subprocess.run(converter_command(svg, png, size), check=True, env=env)
    data = png.read_bytes()
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise SystemExit(f"converter did not produce a valid PNG: {png}")
    width, height = struct.unpack(">II", data[16:24])
    if (width, height) != (size, size):
        raise SystemExit(f"unexpected PNG dimensions {width}x{height} for {png}")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--branding", type=Path, default=Path("assets/branding"))
    parser.add_argument("--out", type=Path, default=Path("build/generated"))
    parser.add_argument("--appiconset", type=Path,
                        default=Path("ios_app/Jailpanion/Assets.xcassets/AppIcon.appiconset"))
    args = parser.parse_args()

    fg = args.branding / "jailpanion-appicon-fg.svg"
    for filename, size in APPICON_SIZES:
        convert(fg, args.appiconset / filename, size)
    (args.appiconset / "Contents.json").write_text(
        json.dumps(CONTENTS, indent=2) + "\n", encoding="utf-8"
    )
    convert(fg, args.out / "icon0.png", 512)
    convert(args.branding / "jailpanion-mark.svg", args.out / "jailpanion-mark-1024.png", 1024)
    convert(args.branding / "jailpanion-monochrome.svg",
            args.out / "jailpanion-monochrome-1024.png", 1024)
    print("SVG vector branding converted to deterministic PNG assets")


if __name__ == "__main__":
    main()
