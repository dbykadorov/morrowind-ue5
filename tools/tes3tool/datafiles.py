"""Access to game files: a loose file on disk first, then the BSA archives in a fixed order.

The first archive that has the file wins; mod load order is out of scope for now.
"""
from __future__ import annotations

from pathlib import Path
from typing import Optional

from bsa_reader import BsaArchive


class DataFiles:
    ARCHIVES = ("Morrowind.bsa", "Tribunal.bsa", "Bloodmoon.bsa")

    def __init__(self, data_dir: Path):
        self.data_dir = Path(data_dir)
        self._archives = [
            BsaArchive(self.data_dir / name) for name in self.ARCHIVES if (self.data_dir / name).is_file()
        ]

    def read(self, rel_path: str) -> Optional[bytes]:
        loose = self.data_dir / rel_path.replace("\\", "/")
        if loose.is_file():
            return loose.read_bytes()
        for archive in self._archives:
            data = archive.read(rel_path)
            if data is not None:
                return data
        return None
