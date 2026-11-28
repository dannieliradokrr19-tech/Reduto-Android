#!/usr/bin/env python3
"""Safely repair only the outer RenderWare chunk length of a DFF/TXD copy.

The source file is never modified. The output is written to a separate path.
This does not validate inner RenderWare structures or guarantee in-game loading.
"""
from __future__ import annotations

import argparse
import pathlib
import struct
import sys
import zlib

EXPECTED_TYPES = {".dff": 0x10, ".txd": 0x16}


def repair(source: pathlib.Path, destination: pathlib.Path) -> None:
    data = source.read_bytes()
    if len(data) < 12:
        raise ValueError("file is shorter than a RenderWare chunk header")

    chunk_type, declared_length, library_id = struct.unpack_from("<III", data)
    expected_type = EXPECTED_TYPES.get(source.suffix.lower())
    if expected_type is None:
        raise ValueError("source extension must be .dff or .txd")
    if chunk_type != expected_type:
        raise ValueError(
            f"unexpected chunk type 0x{chunk_type:08X}; "
            f"expected 0x{expected_type:02X}"
        )

    actual_length = len(data) - 12
    if declared_length == actual_length:
        raise ValueError("outer chunk length is already correct; no repair needed")

    if destination.resolve() == source.resolve():
        raise ValueError("destination must differ from source; original is never overwritten")
    if destination.exists():
        raise FileExistsError(f"refusing to overwrite existing destination: {destination}")

    repaired = bytearray(data)
    struct.pack_into("<I", repaired, 4, actual_length)
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_bytes(repaired)

    print(f"source:      {source}")
    print(f"destination: {destination}")
    print(f"chunk type:  0x{chunk_type:08X}")
    print(f"old length:  {declared_length}")
    print(f"new length:  {actual_length}")
    print(f"library id:  0x{library_id:08X}")
    print(f"source CRC32:      {zlib.crc32(data) & 0xFFFFFFFF:08X}")
    print(f"destination CRC32: {zlib.crc32(repaired) & 0xFFFFFFFF:08X}")
    print("NOTE: only the outer length field changed; inner TXD/DFF validity is not proven.")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=pathlib.Path)
    parser.add_argument("destination", type=pathlib.Path)
    args = parser.parse_args()
    try:
        repair(args.source, args.destination)
    except (OSError, ValueError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
