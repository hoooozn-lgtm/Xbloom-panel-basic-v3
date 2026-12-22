#!/usr/bin/env python3
"""Guard the custom Arabic keyboard against missing or duplicated letters."""
from pathlib import Path
import re
import sys

source = Path(__file__).resolve().parents[1] / "src" / "ui.cpp"
text = source.read_text(encoding="utf-8")
match = re.search(
    r"static const char \\*arabic_keyboard_map\\[\\] = \\{(.*?)\\n\\};",
    text,
    re.DOTALL,
)
if not match:
    raise SystemExit("Arabic keyboard map was not found")

keys = [
    token
    for token in re.findall(r'"((?:\\\\.|[^"\\\\])*)"', match.group(1))
    if any("\\u0600" <= char <= "\\u06FF" for char in token)
]
required = set("ضصثقфغعهخحجشسيبلاتنمكطذءؤرىةوزظدأإئ".replace("ф", "ف"))
missing = sorted(required - set(keys))
duplicates = sorted({key for key in keys if keys.count(key) > 1})
if missing or duplicates:
    if missing:
        print("Arabic keyboard missing:", " ".join(missing))
    if duplicates:
        print("Arabic keyboard duplicates:", " ".join(duplicates))
    sys.exit(1)

print(f"Arabic keyboard map OK: {len(keys)} unique Arabic keys")
