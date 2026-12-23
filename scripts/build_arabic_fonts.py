#!/usr/bin/env python3
"""Validate Arabic glyph coverage and generate merged LVGL fonts.

Cairo supplies the Arabic and Latin glyphs. Noto Sans Arabic is used only for
Arabic presentation-form codepoints absent from Cairo, as required by LVGL 9.1.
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
ARABIC_RANGES = ("0x0620-0x064A", "0x0660-0x066D", "0x066E-0x06D3", "0xFE80-0xFEFC")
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
        raise SystemExit("Noto Sans Arabic fallback was not found; install fonts-noto-core")
    NOTO_SOURCE = next((p for p in NOTO_CANDIDATES if "Regular" in p.name), NOTO_CANDIDATES[0])

    variable = TTFont(CAIRO_SOURCE)
    axes = {axis.axisTag for axis in variable["fvar"].axes}
    if not {"wght", "slnt"}.issubset(axes):
        raise SystemExit(f"Unexpected Cairo variable axes: {sorted(axes)}")

    cairo_cmap = cmap_of(variable)
    fallback = TTFont(NOTO_SOURCE)
    fallback_cmap = cmap_of(fallback)

    # LVGL 9.1 Arabic shaping emits contextual presentation-form codepoints.
    # Checking only a handful of required forms is insufficient: a word can
    # still contain an unsupported medial/final glyph and render as a box.
    required_missing = sorted(REQUIRED_ARABIC - cairo_cmap - fallback_cmap)
    if required_missing:
        formatted = ", ".join(f"U+{cp:04X}" for cp in required_missing)
        raise SystemExit(f"Arabic fonts are missing required glyphs: {formatted}")

    presentation_forms = set(range(0xFE80, 0xFEFD))
    missing = sorted((presentation_forms & fallback_cmap) - cairo_cmap)
    print("Noto fallback presentation forms merged: " +
          (", ".join(f"U+{cp:04X}" for cp in missing) if missing else "none"))

    with tempfile.TemporaryDirectory() as tmp:
        static_path = Path(tmp) / "Cairo-Arabic-Regular.ttf"
        static = instantiateVariableFont(variable, {"wght": 400, "slnt": 0}, inplace=False)
        static.save(static_path)

        for size in SIZES:
            output = OUT / f"font_cairo_arabic_{size}.c"
            command = [
                "npx", "--yes", "lv_font_conv",
                "--font", str(static_path),
            ]
            for glyph_range in LATIN_RANGES:
                command.extend(["-r", glyph_range])
            for glyph_range in ARABIC_RANGES:
                command.extend(["-r", glyph_range])
            if missing:
                command.extend(["--font", str(NOTO_SOURCE)])
                for cp in missing:
                    command.extend(["-r", f"0x{cp:X}"])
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
