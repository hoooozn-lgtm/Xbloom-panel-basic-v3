#!/usr/bin/env python3
"""Generate compact Noto Sans Arabic LVGL fonts; Latin glyphs fall back to Inter."""
from pathlib import Path
import subprocess
import tempfile
import urllib.request

from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont

ROOT = Path(__file__).resolve().parents[1]
SOURCE = (
    "https://raw.githubusercontent.com/google/fonts/e5ee31305efa101c2cae65f44d9642df2c8f0b4d/"
    "ofl/notosansarabic/NotoSansArabic%5Bwdth%2Cwght%5D.ttf"
)

# Keep Arabic core letters, Arabic-Indic digits, punctuation, vowel marks,
# and Arabic presentation forms used by LVGL contextual shaping. Latin glyphs
# are supplied by the matching Inter fallback instead.
RANGES = (
    "0x60C,0x61B,0x61F,"
    "0x621-0x63A,0x640-0x652,0x660-0x669,"
    "0xFE70-0xFEFC"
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
# Exact Arabic presentation-form codepoints emitted by LVGL 9.1.0's
# src/misc/lv_text_ap.c for standard Arabic letters and lam-alef forms.
# Explicit coverage prevents a successful build with missing contextual glyphs.
PRESENTATION_FORM_RANGES = (
    (0xFE84, 0xFE84), (0xFE86, 0xFE86), (0xFE88, 0xFE88),
    (0xFE8A, 0xFE8C), (0xFE8E, 0xFE8E), (0xFE90, 0xFE92),
    (0xFE94, 0xFE98), (0xFE9A, 0xFE9C), (0xFE9E, 0xFEA0),
    (0xFEA2, 0xFEA4), (0xFEA6, 0xFEA8), (0xFEAA, 0xFEAA),
    (0xFEAC, 0xFEAC), (0xFEAE, 0xFEAE), (0xFEB0, 0xFEB0),
    (0xFEB2, 0xFEB4), (0xFEB6, 0xFEB8), (0xFEBA, 0xFEBC),
    (0xFEBE, 0xFEC0), (0xFEC2, 0xFEC4), (0xFEC6, 0xFEC8),
    (0xFECA, 0xFECC), (0xFECE, 0xFED0), (0xFED2, 0xFED4),
    (0xFED6, 0xFED8), (0xFEDA, 0xFEDC), (0xFEDE, 0xFEE0),
    (0xFEE2, 0xFEE4), (0xFEE6, 0xFEE8), (0xFEEA, 0xFEEC),
    (0xFEEE, 0xFEEE), (0xFEF0, 0xFEF0), (0xFEF2, 0xFEF4),
    (0xFEF5, 0xFEFC),
)
PRESENTATION_FORMS = {
    cp for start, end in PRESENTATION_FORM_RANGES
    for cp in range(start, end + 1)
}
REQUIRED = (
    (set(range(0x0621, 0x063B)) | set(range(0x0640, 0x064B)))
    | set(range(0x064B, 0x0653))  # Arabic vowel marks kept unchanged by LVGL
    | set(range(0x0660, 0x066A))
    | {0x060C, 0x061B, 0x061F, 0x0640}
    | PRESENTATION_FORMS
)

with tempfile.TemporaryDirectory(prefix="noto-ar-lvgl-") as tmp:
    tmp = Path(tmp)
    variable = tmp / "NotoSansArabic-variable.ttf"
    with urllib.request.urlopen(SOURCE, timeout=30) as response:\n        variable.write_bytes(response.read())

    for weight, suffix in ((400, ""), (700, "b")):
        instance = tmp / f"NotoSansArabic-{weight}.ttf"
        font = TTFont(variable)
        instantiateVariableFont(font, {"wght": weight, "wdth": 100}, inplace=True)
        cmap = set().union(*(table.cmap.keys() for table in font["cmap"].tables))

        missing = sorted(REQUIRED - cmap)
        if missing:
            raise SystemExit("Noto Sans Arabic is missing LVGL-required Arabic glyphs: " +
                             ", ".join(f"U+{cp:04X}" for cp in missing))
        font.save(instance)

        for size in SIZES:
            name = f"noto_ar_{size}{suffix}"
            output = ROOT / "src" / "fonts" / f"{name}.c"
            subprocess.run([
                "npx", "--yes", "lv_font_conv@1.5.3",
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
