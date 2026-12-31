#!/usr/bin/env python3
"""Pack the game data/ tree into a single assets.pak (MCPK container).

Same layout as OptiCraft Heritage's scripts/make_pak.py, so the runtime
reader (src/platform/assets_pak.cpp) and Heritage's PakArchive agree on
the format:

    header   32 bytes: 'MCPK', version 1, entryCount, tableOffset,
                       namesOffset, namesBytes, dataAlign, reserved
    table    entryCount x 16 bytes: hash, nameOffset, dataOffset, size,
             sorted by (hash, name) so the reader can bisect on the hash
    names    NUL-terminated keys, referenced by nameOffset
    data     each file at a dataAlign boundary (64: the PS2 DMA / Wii cache
             line), uncompressed -- PNG and OGG do not shrink

All integers are big-endian u32. The hash is 32-bit FNV-1a over the
lowercase key. Keys are paths relative to the game root (the folder that
contains data/), forward slashes, no leading slash: "data/images/gui/x.png".
The runtime matches them case-insensitively, so two files that differ only
by case are rejected here rather than silently shadowing each other.

User content is NOT packed: data/texturepacks/ and data/skinpacks/ stay
loose next to the pak and keep overriding base assets at load time.

Usage:
    tools/make_assets_pak.py [game-root] [output.pak]

game-root defaults to the repository root (the folder containing this
script's parent folder); output defaults to <game-root>/assets.pak.
Put the resulting assets.pak next to the data/ folder (e.g. MCOLDGEN/
on the USB stick, next to MCOLDGEN/data/) and the game will read its
PNG/texture assets from it, falling back to loose files for anything
the pak does not contain.
"""

import os
import struct
import sys

MAGIC = b"MCPK"
VERSION = 1
HEADER_BYTES = 32
ENTRY_BYTES = 16
DATA_ALIGN = 64

# User-installed content: stays loose and overrides the pak at load time.
EXCLUDED_PREFIXES = (
    "data/texturepacks/",
    "data/skinpacks/",
)


def fnv1a32(text):
    value = 0x811C9DC5
    for byte in text.encode("utf-8"):
        value ^= byte
        value = (value * 0x01000193) & 0xFFFFFFFF
    return value


def collect_files(root):
    data_dir = os.path.join(root, "data")
    if not os.path.isdir(data_dir):
        raise SystemExit("no data/ folder under %s" % root)
    entries = []
    seen = {}
    for directory, _, names in os.walk(data_dir):
        for name in names:
            full = os.path.join(directory, name)
            key = os.path.relpath(full, root).replace(os.sep, "/")
            if key.startswith(EXCLUDED_PREFIXES):
                continue
            lowered = key.lower()
            if lowered in seen:
                raise SystemExit(
                    "case collision: %s and %s would be the same entry" % (seen[lowered], key))
            seen[lowered] = key
            entries.append((key, full, os.path.getsize(full)))
    return entries


def align(value, alignment):
    return (value + alignment - 1) // alignment * alignment


def build(root, output):
    files = collect_files(root)
    if not files:
        raise SystemExit("no files under %s/data" % root)

    names = bytearray()
    records = []
    for key, full, size in files:
        name_offset = len(names)
        names += key.encode("utf-8") + b"\0"
        records.append([fnv1a32(key.lower()), name_offset, 0, size, key, full])
    records.sort(key=lambda r: (r[0], r[4]))

    table_offset = HEADER_BYTES
    names_offset = table_offset + len(records) * ENTRY_BYTES
    data_offset = align(names_offset + len(names), DATA_ALIGN)

    cursor = data_offset
    for record in records:
        record[2] = cursor
        cursor = align(cursor + record[3], DATA_ALIGN)

    with open(output, "wb") as out:
        out.write(struct.pack(">4sIIIIIII", MAGIC, VERSION, len(records), table_offset,
                              names_offset, len(names), DATA_ALIGN, 0))
        for hash_value, name_offset, offset, size, _, _ in records:
            out.write(struct.pack(">IIII", hash_value, name_offset, offset, size))
        out.write(bytes(names))
        out.write(b"\0" * (data_offset - out.tell()))
        for _, _, offset, size, key, full in records:
            out.write(b"\0" * (offset - out.tell()))
            with open(full, "rb") as src:
                copied = 0
                while True:
                    chunk = src.read(1 << 20)
                    if not chunk:
                        break
                    out.write(chunk)
                    copied += len(chunk)
            if copied != size:
                raise SystemExit("%s changed size while packing" % key)
        out.write(b"\0" * (align(out.tell(), DATA_ALIGN) - out.tell()))
        total = out.tell()
    return len(records), total


def main(argv):
    if len(argv) >= 2:
        root = argv[1]
    else:
        root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    root = os.path.abspath(root)
    if not os.path.isdir(root):
        raise SystemExit("not a directory: %s" % root)

    if len(argv) >= 3:
        output = argv[2]
    else:
        output = os.path.join(root, "assets.pak")

    count, total = build(root, output)
    print("%s: %d entries, %d bytes" % (output, count, total))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
