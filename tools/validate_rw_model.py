#!/usr/bin/env python3
"""Inspect GTA San Andreas RenderWare DFF/TXD top-level chunks.

This tool is read-only. It reports the file CRC-32 and checks whether the
top-level RenderWare chunk length matches the physical file length.
"""
from __future__ import annotations

import argparse
import pathlib
import struct
import sys
import zlib

EXPECTED_TYPES = {
    ".dff": (0x10, "Clump"),
    ".txd": (0x16, "Texture Dictionary"),
}


def inspect(path: pathlib.Path) -> bool:
    data = path.read_bytes()
    print(f"{path}:")
    print(f"  bytes: {len(data)}")
    print(f"  crc32: {zlib.crc32(data) & 0xFFFFFFFF:08X}")

    if len(data) < 12:
        print("  ERROR: shorter than a RenderWare chunk header (12 bytes)")
        return False

    chunk_type, declared_length, library_id = struct.unpack_from("<III", data)
    print(f"  chunk type: 0x{chunk_type:08X}")
    print(f"  library id: 0x{library_id:08X}")

    expected = EXPECTED_TYPES.get(path.suffix.lower())
    if expected:
        expected_type, label = expected
        print(f"  expected: {label} (0x{expected_type:02X})")
        if chunk_type != expected_type:
            print("  ERROR: unexpected top-level chunk type")
            return False

    actual_length = len(data) - 12
    print(f"  declared payload: {declared_length}")
    print(f"  actual payload:   {actual_length}")
    if declared_length != actual_length:
        print(f"  ERROR: top-level length differs by {declared_length - actual_length} bytes")
        return False

    print("  OK: top-level chunk length matches")
    return True


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("files", nargs="+", type=pathlib.Path, help="DFF/TXD files")
    args = parser.parse_args()

    ok = True
    for path in args.files:
        try:
            ok = inspect(path) and ok
        except OSError as exc:
            print(f"{path}: ERROR: {exc}")
            ok = False
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
