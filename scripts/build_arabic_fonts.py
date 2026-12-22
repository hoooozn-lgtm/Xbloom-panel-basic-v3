#!/usr/bin/env python3
"""Validate Arabic glyph coverage and generate merged LVGL fonts.

Cairo supplies the Latin glyphs; Noto Sans Arabic supplies Arabic base and
presentation-form glyphs because LVGL 9.1 Arabic shaping emits presentation
forms which Cairo's cmap does not contain.
Requires fonttools, Node.js, lv_font_conv (via npx), and fonts-noto-core.
"""
from pathlib import Path
import subprocess
import tempfile

from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont

ROOT = Path(__file__).resolve().parents[1]
CAIRO_SOURCE = ROOT / "assets/fonts/Cairo[slnt,wght].ttf"
NOTO_ROOT = Path("/usr/share/fonts")
NOTO_CANDIDATES = sorted(NOTO_ROOT.rglob("NotoSansArabic*.ttf"))
OUT = ROOT / "src"
SIZES = (16, 20, 26)
LATIN_RANGES = ("0x20-0x7F",)
ARABIC_RANGES = ("0x600-0x6FF", "0xFB50-0xFDFF", "0xFE70-0xFEFF")
REQUIRED_ARABIC = {
    0x0621, 0x0622, 0x0623, 0x0625, 0x0624, 0x0626, 0x0627,
    0x0648, 0x0649, 0x064A,
    *range(0xFE80, 0xFE90),
    *range(0xFEF5, 0xFEFD),
}

def cmap_of(font):
    cmap = set()
    for table in font["cmap"].tables:
        cmap.update(table.cmap.keys())
    return cmap

def main():
    if not CAIRO_SOURCE.is_file():
        raise SystemExit(f"Missing Cairo source font: {CAIRO_SOURCE}")
    if not NOTO_CANDIDATES:
        raise SystemExit("Noto Sans Arabic was not found; install fonts-noto-core")
    NOTO_SOURCE = next((p for p in NOTO_CANDIDATES if "Regular" in p.name), NOTO_CANDIDATES[0])

    variable = TTFont(CAIRO_SOURCE)
    axes = {axis.axisTag for axis in variable["fvar"].axes}
    if not {"wght", "slnt"}.issubset(axes):
        raise SystemExit(f"Unexpected Cairo variable axes: {sorted(axes)}")

    noto = TTFont(NOTO_SOURCE)
    missing = sorted(REQUIRED_ARABIC - cmap_of(noto))
    if missing:
        formatted = ", ".join(f"U+{cp:04X}" for cp in missing)
        raise SystemExit(f"Noto Sans Arabic is missing required Arabic glyphs: {formatted}")

    with tempfile.TemporaryDirectory() as tmp:
        static_path = Path(tmp) / "Cairo-Regular.ttf"
        static = instantiateVariableFont(variable, {"wght": 400, "slnt": 0}, inplace=False)
        static.save(static_path)

        for size in SIZES:
            output = OUT / f"font_cairo_notoarabic_{size}.c"
            command = [
                "npx", "--yes", "lv_font_conv",
                "--font", str(static_path),
            ]
            for glyph_range in LATIN_RANGES:
                command.extend(["-r", glyph_range])
            command.extend(["--font", str(NOTO_SOURCE)])
            for glyph_range in ARABIC_RANGES:
                command.extend(["-r", glyph_range])
            command.extend([
                "--size", str(size),
                "--format", "lvgl",
                "--bpp", "4",
                "--no-compress",
                "--force-fast-kern-format",
                "-o", str(output),
            ])
            subprocess.run(command, cwd=ROOT, check=True)
            if not output.is_file() or output.stat().st_size < 1024:
                raise SystemExit(f"Font conversion produced an invalid file: {output}")
            print(f"Generated {output.name}: {output.stat().st_size} bytes")

if __name__ == "__main__":
    main()
