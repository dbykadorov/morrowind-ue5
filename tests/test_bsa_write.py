"""Test BSA writer against reader."""
import pytest
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parent.parent
sys.path[:0] = [str(ROOT / "tools" / "tes3tool")]

from bsa_write import write_bsa
from bsa_reader import BsaArchive


def test_write_and_read_back(tmp_path: Path):
    files = {
        "meshes\\x\\box.nif": b"BOX",
        "textures\\Tx_A.dds": b"TXA",
        "Meshes\\Upper.NIF": b"UPPER",
    }
    path = tmp_path / "a.bsa"
    write_bsa(path, files)
    archive = BsaArchive(path)
    # Names are normalized
    expected_names = ["meshes\\x\\box.nif", "textures\\tx_a.dds", "meshes\\upper.nif"]
    assert archive.names() == sorted(expected_names)
    for name, data in files.items():
        norm = name.lower().replace("/", "\\")
        read = archive.read(norm)
        assert read == data
    # Case insensitive read
    assert archive.read("MESHES\\X\\BOX.NIF") == b"BOX"
