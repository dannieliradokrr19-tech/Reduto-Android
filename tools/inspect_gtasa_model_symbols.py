#!/usr/bin/env python3
"""Inspect a GTA Android libGTASA.so for RenderWare model-loading exports.

This is a read-only diagnostic. It never loads or calls a game function and
never patches the binary. Its report is used to verify the exact ABI/export
surface before implementing the custom DFF/TXD loader.
"""
from __future__ import annotations

import argparse
import shutil
import subprocess
import sys
from pathlib import Path

NEEDLES = (
    "RpClumpGtaStreamRead",
    "RpClumpStreamRead",
    "RwTexDictionaryGtaStreamRead",
    "RwTexDictionaryStreamRead",
    "RwStreamOpen",
    "RwStreamRead",
    "RwStreamClose",
    "RwStreamFindChunk",
    "CTxdStore",
    "CClumpModelInfo",
    "CModelInfo",
    "CStreaming",
)


def run(command: list[str]) -> str:
    result = subprocess.run(command, text=True, stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE, check=False)
    if result.returncode != 0:
        detail = result.stderr.strip() or result.stdout.strip()
        raise RuntimeError(f"{' '.join(command)} failed: {detail}")
    return result.stdout


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("library", type=Path, help="path to libGTASA.so")
    parser.add_argument("--output", type=Path, help="optional report file")
    args = parser.parse_args()

    if not args.library.is_file():
        parser.error(f"file not found: {args.library}")
    readelf = shutil.which("readelf")
    if not readelf:
        parser.error("readelf is required (Android NDK or binutils)")

    header = run([readelf, "-h", str(args.library)])
    notes = run([readelf, "-n", str(args.library)])
    symbols = run([readelf, "-Ws", str(args.library)])

    matching = []
    for line in symbols.splitlines():
        if any(needle in line for needle in NEEDLES):
            matching.append(line.strip())

    machine = next((line.split(":", 1)[1].strip()
                    for line in header.splitlines()
                    if "Machine:" in line), "unknown")
    build_id = next((line.strip() for line in notes.splitlines()
                     if "Build ID:" in line), "Build ID: unavailable")

    report = [
        f"Library: {args.library.resolve()}",
        f"ELF machine: {machine}",
        build_id,
        "",
        "Matching dynamic/static symbol-table entries:",
        *(matching or ["(no matching entries found)"]),
        "",
        "IMPORTANT: symbol presence does not establish function ABI, calling "
        "convention, stream format, or safe model-slot ownership. Do not call "
        "any candidate until those details are independently verified.",
    ]
    output = "\n".join(report) + "\n"
    if args.output:
        args.output.write_text(output, encoding="utf-8")
    print(output, end="")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, RuntimeError) as error:
        print(f"error: {error}", file=sys.stderr)
        raise SystemExit(2)
