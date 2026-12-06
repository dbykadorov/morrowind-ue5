"""Tiny TES3 BSA writer for fixtures."""
from __future__ import annotations

import struct
from pathlib import Path
from typing import Dict


def write_bsa(path: Path, files: Dict[str, bytes]) -> None:
    """Write a minimal TES3 BSA archive.

    The archive is compatible with bsa_reader.BsaArchive.
    """
    names = [name for name in files]
    blobs = list(files.values())
    count = len(names)

    # Build names block with zero terminators
    names_block = b"".join(name.encode("latin-1") + b"\x00" for name in names)

    # Name offsets within names block
    name_offsets = []
    pos = 0
    for name in names:
        name_offsets.append(pos)
        pos += len(name) + 1

    # Sizes and offsets for data section
    sizes_offsets = []
    offset = 0
    for blob in blobs:
        sizes_offsets.append(len(blob))
        sizes_offsets.append(offset)
        offset += len(blob)

    hash_offset = 12 * count + len(names_block)

    with open(path, "wb") as f:
        # Header: version, hash_offset, count
        f.write(struct.pack("<III", 0x100, hash_offset, count))
        # Tables: sizes/offsets and name offsets
        f.write(struct.pack(f"<{count * 2}I", *sizes_offsets))
        f.write(struct.pack(f"<{count}I", *name_offsets))
        # Names block
        f.write(names_block)
        # Hash table (ignored by reader)
        f.write(b"\x00" * (8 * count))
        # File data
        for blob in blobs:
            f.write(blob)
