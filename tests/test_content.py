"""Merge rules of a load order (spec 3.2 of runtime step 6): the reference the C++ MwContent is checked against.

The contract of tools/tes3tool/content.py:

    load_content(paths: list[Path]) -> Content       # in load order; raises ContentError
    Content.files: list[str]                          # file names in load order
    Content.objects: dict[str, tuple[str, str]]       # as esm_reader.build_object_index, merged
    Content.lights: dict[str, dict]                   # as esm_reader.build_light_index, merged
    Content.land_texture(file_index, index) -> str | None   # LTEX of that file by its INTV index
    Content.lands: dict[(x, y), tuple[int, bytes]]    # (file index of the winning LAND, raw record data)
    Content.exteriors: dict[(x, y), MergedCell]
    Content.interiors: dict[str, MergedCell]          # key: lower-case name
    MergedCell.name, MergedCell.header_file (file index of the last CELL record), MergedCell.header (its raw data),
    MergedCell.refs: list[dict]                       # as esm_reader.parse_cell_refs, plus "key": (file, refnum)

A reference is identified by (index of the file that created it, FRMR & 0xFFFFFF). In a plugin, the high byte of
FRMR is the 1-based index into that plugin's MAST list (0: a new reference of the plugin itself).
"""
import struct
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT / "tools" / "tes3tool")]

from esm_reader import build_light_index, build_object_index, scan_exterior  # noqa: E402
from esm_write import write_esm  # noqa: E402

content = pytest.importorskip("content")


def z(text: str) -> bytes:
    return text.encode("latin-1") + b"\x00"


def tes3(masters=()) -> tuple:
    subs = [("HEDR", b"\x00" * 300)]
    for master in masters:
        subs += [("MAST", z(master)), ("DATA", struct.pack("<Q", 0))]
    return ("TES3", 0, subs)


def obj(rec_type: str, name: str, model: str, deleted=False) -> tuple:
    subs = [("NAME", z(name)), ("MODL", z(model))]
    if deleted:
        subs.append(("DELE", struct.pack("<I", 0)))
    return (rec_type, 0, subs)


def light(name: str, radius: int) -> tuple:
    lhdt = struct.pack("<fiii", 1.0, 0, -1, radius) + bytes([255, 128, 0, 0]) + struct.pack("<i", 0)
    return ("LIGH", 0, [("NAME", z(name)), ("MODL", z("l/lamp.nif")), ("LHDT", lhdt)])


def ltex(index: int, texture: str) -> tuple:
    return ("LTEX", 0, [("NAME", z(f"tex{index}")), ("INTV", struct.pack("<i", index)), ("DATA", z(texture))])


def land(x: int, y: int, marker: int) -> tuple:
    return ("LAND", 0, [("INTV", struct.pack("<ii", x, y)), ("DATA", struct.pack("<I", marker))])


def ref(frmr: int, base: str, pos=(0.0, 0.0, 0.0), deleted=False) -> list:
    subs = [("FRMR", struct.pack("<I", frmr)), ("NAME", z(base)), ("DATA", struct.pack("<6f", *pos, 0.0, 0.0, 0.0))]
    if deleted:
        subs.append(("DELE", struct.pack("<I", 0)))
    return subs


def exterior(x: int, y: int, subs: list, name: str = "") -> tuple:
    return ("CELL", 0, [("NAME", z(name)), ("DATA", struct.pack("<Iii", 0, x, y))] + subs)


def interior(name: str, subs: list, ambient=(1, 2, 3)) -> tuple:
    ambi = bytes([*ambient, 0]) * 3 + struct.pack("<f", 0.5)
    return ("CELL", 0, [("NAME", z(name)), ("DATA", struct.pack("<Iii", 1, 0, 0)), ("AMBI", ambi)] + subs)


MASTER = [
    tes3(),
    obj("STAT", "rock", "x\\rock.nif"),
    obj("STAT", "Tree", "x\\tree.nif"),
    light("lamp", 128),
    ltex(0, "a.tga"),
    land(0, 0, 1),
    exterior(0, 0, ref(1, "rock", (1, 1, 1)) + ref(2, "tree") + ref(3, "rock", (3, 3, 3)), name="Town"),
    exterior(1, 0, ref(4, "rock", (4, 4, 4))),
    interior("Room", ref(5, "lamp")),
]

PLUGIN = [
    tes3(["M.esm"]),
    obj("STAT", "ROCK", "x\\rock2.nif"),
    obj("STAT", "tree", "x\\tree.nif", deleted=True),
    light("Lamp", 256),
    ltex(0, "b.tga"),
    land(0, 0, 2),
    exterior(0, 0,
             ref((1 << 24) | 1, "rock", (10, 10, 10))      # changes the master's reference 1
             + ref((1 << 24) | 2, "tree", deleted=True)    # deletes the master's reference 2
             + [("MVRF", struct.pack("<I", (1 << 24) | 3)), ("CNDT", struct.pack("<ii", 1, 0))]
             + ref((1 << 24) | 3, "rock", (30, 30, 30))    # moves the master's reference 3 to cell 1,0
             + ref(1, "rock", (7, 7, 7)),                  # a new reference of the plugin
             name="Town Plugin"),
    interior("room", ref(2, "lamp"), ambient=(9, 9, 9)),
]


@pytest.fixture()
def files(tmp_path):
    master, plugin = tmp_path / "M.esm", tmp_path / "P.esp"
    write_esm(master, MASTER)
    write_esm(plugin, PLUGIN)
    return master, plugin


def keys(cell) -> list:
    return [r["key"] for r in cell.refs]


def test_objects_later_file_wins_and_delete_removes(files):
    c = content.load_content(list(files))
    assert c.files == ["M.esm", "P.esp"]
    assert c.objects["rock"] == ("STAT", "x/rock2.nif")
    assert "tree" not in c.objects
    assert c.lights["lamp"]["radius"] == 256


def test_land_and_its_textures_come_from_the_winning_file(files):
    c = content.load_content(list(files))
    file_index, data = c.lands[(0, 0)]
    assert file_index == 1
    assert data.endswith(struct.pack("<I", 2))
    assert c.land_texture(0, 0) == "a.tga"
    assert c.land_texture(1, 0) == "b.tga"
    assert c.land_texture(1, 5) is None


def test_cell_refs_change_delete_move_add(files):
    c = content.load_content(list(files))
    town = c.exteriors[(0, 0)]
    assert town.name == "Town Plugin"
    assert town.header_file == 1
    # master's references in master order, then the plugin's new ones
    assert keys(town) == [(0, 1), (1, 1)]
    assert town.refs[0]["pos"] == {"x": 10.0, "y": 10.0, "z": 10.0}
    assert town.refs[1]["pos"] == {"x": 7.0, "y": 7.0, "z": 7.0}
    moved_to = c.exteriors[(1, 0)]
    assert keys(moved_to) == [(0, 4), (0, 3)]
    assert moved_to.refs[1]["pos"] == {"x": 30.0, "y": 30.0, "z": 30.0}


def test_interiors_merge_by_name_case_insensitively(files):
    c = content.load_content(list(files))
    assert list(c.interiors) == ["room"]
    room = c.interiors["room"]
    assert room.name == "room"
    assert room.header_file == 1
    assert keys(room) == [(0, 5), (1, 2)]


def test_master_must_come_first(files):
    master, plugin = files
    with pytest.raises(content.ContentError, match="M.esm"):
        content.load_content([plugin, master])
    with pytest.raises(content.ContentError, match="M.esm"):
        content.load_content([plugin])


def test_missing_and_not_tes3(tmp_path, files):
    with pytest.raises(content.ContentError, match="nope.esm"):
        content.load_content([tmp_path / "nope.esm"])
    bad = tmp_path / "bad.esm"
    write_esm(bad, [obj("STAT", "rock", "x.nif")])
    with pytest.raises(content.ContentError, match="bad.esm"):
        content.load_content([bad])


def test_single_file_equals_the_extraction_reference(files):
    master, _ = files
    c = content.load_content([master])
    assert c.objects == build_object_index(master)
    assert c.lights == build_light_index(master)
    scan = scan_exterior(master)
    for grid, (name, refs) in scan.cells.items():
        merged = c.exteriors[grid]
        assert merged.name == name
        assert [{k: v for k, v in r.items() if k != "key"} for r in merged.refs] == refs


MORROWIND = ROOT / "runtime" / "mw" / "Morrowind.esm"


@pytest.mark.skipif(not MORROWIND.exists(), reason="no Morrowind.esm")
def test_morrowind_equals_the_extraction_reference():
    c = content.load_content([MORROWIND])
    assert c.objects == build_object_index(MORROWIND)
    scan = scan_exterior(MORROWIND)
    assert set(c.exteriors) >= set(scan.cells)
    for grid, (name, refs) in scan.cells.items():
        assert [{k: v for k, v in r.items() if k != "key"} for r in c.exteriors[grid].refs] == refs, grid
