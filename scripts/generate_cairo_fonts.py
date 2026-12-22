#!/usr/bin/env python3
"""Build size-matched LVGL Noto Sans Arabic fonts with verified presentation-form coverage."""
from pathlib import Path
import subprocess
import tempfile
import urllib.request

from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont

ROOT = Path(__file__).resolve().parents[1]
SOURCE = (
    "https://raw.githubusercontent.com/google/fonts/ba5b6e57f9ba58c967fbe54dafb5eaa12fcc77c9/"
    "ofl/notosansarabic/NotoSansArabic%5Bwdth%2Cwght%5D.ttf"
)
RANGES = (
    "0x20-0x7E,0xA0-0xFF,0x600-0x6FF,"
    "0xFB50-0xFDFF,0xFE70-0xFEFF,"
    "0x2010-0x2026,0x2030-0x203A,0x20AC"
)
SIZES = (16, 20, 26, 34)

with tempfile.TemporaryDirectory(prefix="noto-ar-lvgl-") as tmp:
    tmp = Path(tmp)
    variable = tmp / "NotoSansArabic-variable.ttf"
    urllib.request.urlretrieve(SOURCE, variable)
    for weight, suffix in ((400, ""), (700, "b")):
        instance = tmp / f"NotoSansArabic-{weight}.ttf"
        font = TTFont(variable)
        instantiateVariableFont(font, {"wght": weight, "wdth": 100}, inplace=True)
        cmap = set().union(*(table.cmap.keys() for table in font["cmap"].tables))
        presentation_forms = sum(1 for cp in range(0xFE70, 0xFF00) if cp in cmap)
        if presentation_forms < 100 or 0xFEFB not in cmap or 0xFEFC not in cmap:
            raise SystemExit(
                f"Noto Sans Arabic is missing LVGL presentation forms: {presentation_forms} glyphs"
            )
        font.save(instance)
        for size in SIZES:
            name = f"noto_ar_{size}{suffix}"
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
