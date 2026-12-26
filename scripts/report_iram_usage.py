#!/usr/bin/env python3
"""Report ESP32-S3 IRAM and shared DIRAM instruction placement from an ELF."""

from __future__ import annotations

import argparse
import re
import subprocess
from pathlib import Path


def run(*args: str) -> str:
    return subprocess.check_output(args, text=True, errors="replace")


def linker_symbols(elf: Path) -> dict[str, int]:
    symbols: dict[str, int] = {}
    for line in run("nm", "-n", str(elf)).splitlines():
        match = re.match(r"^([0-9a-fA-F]+)\s+\w\s+(\S+)$", line.strip())
        if match:
            symbols[match.group(2)] = int(match.group(1), 16)
    return symbols


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--elf", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()

    if not args.elf.is_file():
        raise SystemExit(f"ELF not found: {args.elf}")

    symbols = linker_symbols(args.elf)
    required = ("_iram_start", "_diram_i_start", "_iram_end")
    missing = [name for name in required if name not in symbols]
    if missing:
        raise SystemExit("Missing linker symbols: " + ", ".join(missing))

    iram_start = symbols["_iram_start"]
    diram_i_start = symbols["_diram_i_start"]
    iram_end = symbols["_iram_end"]
    dedicated_capacity = diram_i_start - iram_start
    total_iram_segment = iram_end - iram_start
    dedicated_used = min(iram_end, diram_i_start) - iram_start
    shared_diram_code = max(0, iram_end - diram_i_start)

    # nm -S reports symbol address and size in hexadecimal. Restrict the
    # ranking to symbols located in the linker-defined IRAM text segment.
    rows: list[tuple[int, int, str]] = []
    for line in run("nm", "-S", "--size-sort", str(args.elf)).splitlines():
        fields = line.split(maxsplit=3)
        if len(fields) != 4:
            continue
        try:
            address, size = int(fields[0], 16), int(fields[1], 16)
        except ValueError:
            continue
        if size and iram_start <= address < iram_end:
            rows.append((size, address, fields[3]))

    dedicated_rows = [(size, address, name) for size, address, name in rows
                      if iram_start <= address < diram_i_start]
    shared_rows = [(size, address, name) for size, address, name in rows
                   if diram_i_start <= address < iram_end]

    lines = [
        "ESP32-S3 IRAM placement report",
        f"ELF: {args.elf}",
        "",
        f"_iram_start:     0x{iram_start:08x}",
        f"_diram_i_start:  0x{diram_i_start:08x}",
        f"_iram_end:       0x{iram_end:08x}",
        "",
        f"Dedicated IRAM window: {dedicated_capacity:,} bytes",
        f"Used in dedicated IRAM window: {dedicated_used:,} bytes",
        f"Remaining in dedicated IRAM window: {max(0, dedicated_capacity - dedicated_used):,} bytes",
        f"Total linker IRAM segment: {total_iram_segment:,} bytes",
        f"IRAM-segment bytes extending into shared DIRAM: {shared_diram_code:,} bytes",
        "",
        "Interpretation:",
        "- The PlatformIO IRAM line reports the dedicated IRAM window.",
        "- Shared DIRAM instruction placement is reported separately below.",
        "- A full dedicated window does not prove all instruction-capable memory is exhausted.",
        "- Do not move ISR/IRAM_ATTR functions to flash without checking call graphs and cache-disabled requirements.",
        "",
        "Largest symbols in dedicated IRAM (nm size order):",
    ]
    for size, address, name in sorted(dedicated_rows, reverse=True)[:40]:
        lines.append(f"0x{address:08x}  {size:7,} bytes  {name}")

    lines.extend(["", "Largest symbols in shared DIRAM instruction region:"])
    for size, address, name in sorted(shared_rows, reverse=True)[:40]:
        lines.append(f"0x{address:08x}  {size:7,} bytes  {name}")

    report = "\n".join(lines) + "\n"
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(report, encoding="utf-8")
    print(report)


if __name__ == "__main__":
    main()
