#!/usr/bin/env python3
"""Validate Cairo glyph coverage and generate LVGL C fonts at 16/20/26 px.

Requires: fonttools[woff], Node.js 18+, and lv_font_conv available through npx.
The variable Cairo font is instantiated at upright regular weight before conversion.
"""
from pathlib import Path
import subprocess
import tempfile

from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "assets/fonts/Cairo[slnt,wght].ttf"
OUT = ROOT / "src"
SIZES = (16, 20, 26)
RANGES = (
    "0x20-0x7F",
    "0x600-0x6FF",
    "0xFB50-0xFDFF",
    "0xFE70-0xFEFF",
)
REQUIRED = {
    0x0621, 0x0622, 0x0623, 0x0625, 0x0624, 0x0626, 0x0627,
    0x0648, 0x0649, 0x064A,
    0xFE80, 0xFE81, 0xFE82, 0xFE83, 0xFE84, 0xFE85, 0xFE86,
    0xFE87, 0xFE88, 0xFE89, 0xFE8A, 0xFE8B, 0xFE8C, 0xFE8D,
    0xFE8E, 0xFEF5, 0xFEF6, 0xFEF7, 0xFEF8, 0xFEF9, 0xFEFA,
    0xFEFB, 0xFEFC,
}

def main():
    if not SOURCE.is_file():
        raise SystemExit(f"Missing Cairo source font: {SOURCE}")

    variable = TTFont(SOURCE)
    axes = {axis.axisTag for axis in variable["fvar"].axes}
    if not {"wght", "slnt"}.issubset(axes):
        raise SystemExit(f"Unexpected Cairo variable axes: {sorted(axes)}")

    with tempfile.TemporaryDirectory() as tmp:
        static_path = Path(tmp) / "Cairo-Regular.ttf"
        static = instantiateVariableFont(variable, {"wght": 400, "slnt": 0}, inplace=False)
        static.save(static_path)

        cmap = set()
        for table in static["cmap"].tables:
            cmap.update(table.cmap.keys())
        missing = sorted(REQUIRED - cmap)
        if missing:
            formatted = ", ".join(f"U+{cp:04X}" for cp in missing)
            raise SystemExit(f"Cairo is missing required Arabic glyphs: {formatted}")

        for size in SIZES:
            output = OUT / f"font_cairo_{size}.c"
            command = [
                "npx", "--yes", "lv_font_conv",
                "--font", str(static_path),
                "--size", str(size),
                "--format", "lvgl",
                "--bpp", "4",
                "--no-compress",
                "--force-fast-kern-format",
                "-o", str(output),
            ]
            for glyph_range in RANGES:\n                command.extend(["-r", glyph_range])\n            subprocess.run(command, cwd=ROOT, check=True)
            if not output.is_file() or output.stat().st_size < 1024:
                raise SystemExit(f"Font conversion produced an invalid file: {output}")
            print(f"Generated {output.name}: {output.stat().st_size} bytes")

if __name__ == "__main__":
    main()
