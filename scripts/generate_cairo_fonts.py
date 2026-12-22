#!/usr/bin/env python3
"""Build size-matched LVGL Cairo Arabic fonts from the OFL-licensed upstream source."""
from pathlib import Path
import subprocess
import tempfile
import urllib.request

from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont

ROOT = Path(__file__).resolve().parents[1]
SOURCE = (
    "https://raw.githubusercontent.com/Gue3bara/Cairo/"
    "73d16933c6a0f341c27a69e401da83dcb0d53114/"
    "fonts/Cairo/variable/Cairo%5Bslnt%2Cwght%5D.ttf"
)
RANGES = (
    "0x20-0x7E,0xA0-0xFF,0x600-0x6FF,0x750-0x77F,"
    "0x8A0-0x8FF,0xFB50-0xFDFF,0xFE70-0xFEFF,0x200C-0x200F,"
    "0x2010-0x2026,0x2030-0x203A,0x20AC"
)
SIZES = (16, 20, 26, 34)

with tempfile.TemporaryDirectory(prefix="cairo-lvgl-") as tmp:
    tmp = Path(tmp)
    variable = tmp / "Cairo-variable.ttf"
    urllib.request.urlretrieve(SOURCE, variable)
    for weight, suffix in ((400, ""), (700, "b")):
        instance = tmp / f"Cairo-{weight}.ttf"
        font = TTFont(variable)
        instantiateVariableFont(font, {"wght": weight, "slnt": 0}, inplace=True)
        font.save(instance)
        for size in SIZES:
            name = f"cairo_{size}{suffix}"
            output = ROOT / "src" / "fonts" / f"{name}.c"
            subprocess.run([
                "npx", "--yes", "lv_font_conv",
                "--font", str(instance),
                "--size", str(size),
                "--bpp", "4",
                "--format", "lvgl",
                "--no-compress",
                "--lv-include", "lvgl.h",
                "--lv-font-name", name,
                "--range", RANGES,
                "--output", str(output),
            ], check=True)
            print(f"Generated {output.relative_to(ROOT)}")
