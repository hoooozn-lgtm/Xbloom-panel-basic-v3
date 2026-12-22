#!/usr/bin/env python3
"""Generate compact Arabic LVGL fonts; Latin glyphs fall back to Inter."""
from pathlib import Path
import subprocess
import tempfile
import urllib.request

from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont

ROOT = Path(__file__).resolve().parents[1]
SOURCE = (
    "https://raw.githubusercontent.com/google/fonts/ba5b6e57f9ba58c967fbe54dafb5eaa12fcc77c9/"
    "ofl/notokufiarabic/NotoKufiArabic%5Bwght%5D.ttf"
)

# Keep Arabic core letters (including hamzas), Arabic-Indic digits, punctuation,
# and letter presentation forms. FE70-FE7F are vowel/diacritic forms and omitted.
# Latin glyphs are supplied by the matching Inter fallback instead.
RANGES = (
    "0x60C,0x61B,0x61F,"
    "0x621-0x64A,0x660-0x669,"
    "0xFE80-0xFEFC"
)
SIZES = (16, 20, 26, 34)
FALLBACKS = {
    "noto_ar_16": "inter_16",
    "noto_ar_20": "inter_20",
    "noto_ar_26": "inter_26b",
    "noto_ar_34": "inter_34b",
    "noto_ar_16b": "inter_16",
    "noto_ar_20b": "inter_20b",
    "noto_ar_26b": "inter_26b",
    "noto_ar_34b": "inter_34b",
}
REQUIRED = {
    0x0621, 0x0622, 0x0623, 0x0624, 0x0625, 0x0626, 0x0627,
    0x0629, 0x0649, 0x064A, 0xFEFB, 0xFEFC,
}

with tempfile.TemporaryDirectory(prefix="noto-ar-lvgl-") as tmp:
    tmp = Path(tmp)
    variable = tmp / "NotoKufiArabic-variable.ttf"
    urllib.request.urlretrieve(SOURCE, variable)

    for weight, suffix in ((400, ""), (700, "b")):
        instance = tmp / f"NotoKufiArabic-{weight}.ttf"
        font = TTFont(variable)
        instantiateVariableFont(font, {"wght": weight}, inplace=True)
        cmap = set().union(*(table.cmap.keys() for table in font["cmap"].tables))

        missing = sorted(REQUIRED - cmap)
        if missing:
            raise SystemExit("Noto Kufi Arabic is missing required Arabic glyphs: " +
                             ", ".join(f"U+{cp:04X}" for cp in missing))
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
                "--lv-include", "lvgl.h",
                "--lv-font-name", name,
                "--range", RANGES,
                "--output", str(output),
            ], check=True)

            generated = output.read_text(encoding="utf-8")
            fallback = FALLBACKS[name]
            if ".fallback = NULL" not in generated:
                raise SystemExit(f"{name}: generated LVGL font has no expected fallback field")
            include = '#include "lvgl.h"'
            declarations = (
                include + "\nextern const lv_font_t inter_16;\n"
                "extern const lv_font_t inter_20;\n"
                "extern const lv_font_t inter_20b;\n"
                "extern const lv_font_t inter_26b;\n"
                "extern const lv_font_t inter_34b;\n"
            )
            if include not in generated:
                raise SystemExit(f"{name}: generated font is missing lvgl.h include")
            generated = generated.replace(include, declarations, 1)
            generated = generated.replace(
                ".fallback = NULL", f".fallback = &{fallback}", 1
            )
            output.write_text(generated, encoding="utf-8")
            print(f"Generated {output.relative_to(ROOT)} with fallback {fallback}")
