import struct

import pytest

from bsa_reader import BsaArchive
from datafiles import DataFiles


def make_bsa(path, files):
    names = [name.lower().replace("/", "\\") for name in files]
    blobs = list(files.values())
    count = len(names)
    names_block = b"".join(name.encode("latin-1") + b"\x00" for name in names)
    name_offsets, position = [], 0
    for name in names:
        name_offsets.append(position)
        position += len(name) + 1
    sizes_offsets, offset = [], 0
    for blob in blobs:
        sizes_offsets += [len(blob), offset]
        offset += len(blob)
    hash_offset = 12 * count + len(names_block)
    with open(path, "wb") as f:
        f.write(struct.pack("<III", 0x100, hash_offset, count))
        f.write(struct.pack(f"<{count * 2}I", *sizes_offsets))
        f.write(struct.pack(f"<{count}I", *name_offsets))
        f.write(names_block)
        f.write(b"\x00" * (8 * count))
        for blob in blobs:
            f.write(blob)


def test_read_is_case_and_slash_insensitive(tmp_path):
    archive = tmp_path / "a.bsa"
    make_bsa(archive, {"meshes/x/ex_de_ship.nif": b"SHIP", "textures/tx_wood.dds": b"WOODWOOD"})
    bsa = BsaArchive(archive)
    assert bsa.read("meshes/x/Ex_DE_ship.NIF") == b"SHIP"
    assert bsa.read("Meshes\\X\\EX_DE_SHIP.nif") == b"SHIP"
    assert bsa.read("textures\\Tx_Wood.dds") == b"WOODWOOD"
    assert bsa.names() == ["meshes\\x\\ex_de_ship.nif", "textures\\tx_wood.dds"]


def test_missing_entry_returns_none(tmp_path):
    archive = tmp_path / "a.bsa"
    make_bsa(archive, {"meshes/a.nif": b"A"})
    assert BsaArchive(archive).read("meshes/b.nif") is None


def test_wrong_version_is_rejected(tmp_path):
    archive = tmp_path / "bad.bsa"
    archive.write_bytes(struct.pack("<III", 0x67, 0, 0))
    with pytest.raises(ValueError, match="not a TES3 BSA"):
        BsaArchive(archive)


def test_corrupt_header_is_rejected(tmp_path):
    negative_names = tmp_path / "neg.bsa"
    negative_names.write_bytes(struct.pack("<III", 0x100, 4, 3) + bytes(64))
    with pytest.raises(ValueError, match="corrupt"):
        BsaArchive(negative_names)
    truncated = tmp_path / "cut.bsa"
    truncated.write_bytes(struct.pack("<III", 0x100, 100, 5) + bytes(7))
    with pytest.raises(ValueError, match="corrupt"):
        BsaArchive(truncated)


def test_datafiles_prefers_loose_file_then_archive_order(tmp_path):
    make_bsa(tmp_path / "Morrowind.bsa", {"meshes/a.nif": b"BASE", "meshes/b.nif": b"BASE-B"})
    make_bsa(tmp_path / "Tribunal.bsa", {"meshes/a.nif": b"TRIB", "meshes/c.nif": b"TRIB-C"})
    (tmp_path / "meshes").mkdir()
    (tmp_path / "meshes" / "b.nif").write_bytes(b"LOOSE-B")
    data = DataFiles(tmp_path)
    assert data.read("meshes/a.nif") == b"BASE"
    assert data.read("meshes\\B.NIF") == b"LOOSE-B"
    assert data.read("meshes/c.nif") == b"TRIB-C"
    assert data.read("meshes/none.nif") is None


@pytest.mark.data
def test_real_archive_contains_ship(data_dir):
    data = DataFiles(data_dir)
    nif = data.read("meshes/x/Ex_DE_ship.NIF")
    assert nif is not None and len(nif) == 378837
    assert nif.startswith(b"NetImmerse File Format")
