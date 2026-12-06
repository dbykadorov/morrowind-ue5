"""Reader for Morrowind (TES3) BSA archives. Standard library only."""
from __future__ import annotations

import struct
from pathlib import Path
from typing import Optional

BSA_VERSION = 0x100


def normalize_name(name: str) -> str:
    return name.replace("/", "\\").lower()


class BsaArchive:
    def __init__(self, path: Path):
        self.path = Path(path)
        self._entries: dict[str, tuple[int, int]] = {}
        with open(self.path, "rb") as f:
            header = f.read(12)
            if len(header) < 12:
                raise ValueError(f"{self.path}: file too short for a BSA header")
            version, hash_offset, count = struct.unpack("<III", header)
            if version != BSA_VERSION:
                raise ValueError(f"{self.path}: not a TES3 BSA (version {version:#x})")
            names_size = hash_offset - 12 * count
            tables = f.read(12 * count)
            names_block = f.read(names_size) if names_size >= 0 else b""
            if names_size < 0 or len(tables) < 12 * count or len(names_block) < names_size:
                raise ValueError(f"{self.path}: corrupt or truncated BSA header")
            sizes_offsets = struct.unpack(f"<{count * 2}I", tables[: 8 * count])
            name_offsets = struct.unpack(f"<{count}I", tables[8 * count :])
            data_start = 12 + hash_offset + 8 * count
        for i in range(count):
            start = name_offsets[i]
            end = names_block.index(b"\x00", start)
            name = names_block[start:end].decode("latin-1").lower()
            self._entries[name] = (data_start + sizes_offsets[2 * i + 1], sizes_offsets[2 * i])

    def names(self) -> list[str]:
        return sorted(self._entries)

    def entry(self, name: str) -> Optional[tuple]:
        """(offset, size) of an entry as stored in the archive, or None."""
        return self._entries.get(normalize_name(name))

    def read(self, name: str) -> Optional[bytes]:
        entry = self.entry(name)
        if entry is None:
            return None
        offset, size = entry
        with open(self.path, "rb") as f:
            f.seek(offset)
            return f.read(size)

    def read_range(self, name: str, length: int) -> Optional[bytes]:
        """The first `length` bytes of an entry: enough for a texture header."""
        entry = self.entry(name)
        if entry is None:
            return None
        offset, size = entry
        with open(self.path, "rb") as f:
            f.seek(offset)
            return f.read(min(length, size))
