#!/usr/bin/env python3
"""Guard the custom Arabic keyboard against missing/duplicated keys and bad controls."""
from pathlib import Path
import re
import sys

root = Path(__file__).resolve().parents[1]
text = (root / "src" / "ui.cpp").read_text(encoding="utf-8")

map_match = re.search(
    r"static const char \*arabic_keyboard_map\[\] = \{(.*?)\n\};",
    text,
    re.DOTALL,
)
ctrl_match = re.search(
    r"static const lv_buttonmatrix_ctrl_t arabic_keyboard_ctrl_map\[\] = \{(.*?)\n\};",
    text,
    re.DOTALL,
)
if not map_match or not ctrl_match:
    raise SystemExit("Arabic keyboard map/control map was not found")

tokens = re.findall(r'"((?:\\.|[^"\\])*)"|(LV_SYMBOL_[A-Z_]+)', map_match.group(1))
items = [literal if literal else symbol for literal, symbol in tokens]
keys = [item for item in items if any("\u0600" <= char <= "\u06FF" for char in item)]
required = set("ضصثقفعهخحجشسيبلاتنمكطذءؤرىةوزظدأإئ")
missing = sorted(required - set(keys))
duplicates = sorted({key for key in keys if keys.count(key) > 1})

button_count = sum(item not in (r"\n", "") for item in items)
control_items = [item.strip() for item in ctrl_match.group(1).split(",") if item.strip()]
row_breaks = items.count(r"\n")
errors = []
if missing:
    errors.append("missing Arabic keys: " + " ".join(missing))
if duplicates:
    errors.append("duplicated Arabic keys: " + " ".join(duplicates))
if button_count != len(control_items):
    errors.append(f"map/control count mismatch: {button_count} buttons vs {len(control_items)} controls")
if row_breaks != 3:
    errors.append(f"expected 4 keyboard rows, found {row_breaks + 1}")

if errors:
    raise SystemExit("\n".join(errors))

print(f"Arabic keyboard OK: {len(keys)} unique Arabic keys, {button_count} buttons, 4 rows")
