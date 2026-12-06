import struct
from collections import Counter

import pytest

import esm_reader as er


def sub(kind, payload):
    return kind.encode("ascii") + struct.pack("<I", len(payload)) + payload


def ref(frmr, name, pos=(1.0, 2.0, 3.0), rot=(0.0, 0.0, 0.5), extra=b""):
    return (
        sub("FRMR", struct.pack("<I", frmr))
        + sub("NAME", name.encode("latin-1") + b"\x00")
        + extra
        + sub("DATA", struct.pack("<6f", *pos, *rot))
    )


def test_parse_cell_refs_skips_deleted():
    cell = (
        sub("NAME", b"Test\x00")
        + sub("DATA", struct.pack("<Iii", 0, 1, 2))
        + ref(1, "alive")
        + ref(2, "gone", extra=sub("DELE", struct.pack("<I", 0)))
    )
    refs = er.parse_cell_refs(cell)
    assert [r["base_id"] for r in refs] == ["alive"]
    assert "deleted" not in refs[0]


def test_parse_cell_refs_reads_scale_and_transform():
    cell = sub("NAME", b"Test\x00") + ref(7, "thing", extra=sub("XSCL", struct.pack("<f", 0.5)))
    parsed = er.parse_cell_refs(cell)[0]
    assert parsed["id"] == "7"
    assert parsed["scale"] == pytest.approx(0.5)
    assert parsed["pos"] == {"x": 1.0, "y": 2.0, "z": 3.0}
    assert parsed["rot"]["z"] == pytest.approx(0.5)


def test_zero_size_subrecord_does_not_shift_the_next_one():
    data = sub("ZERO", b"") + sub("NAME", b"abc")
    assert er.iter_subrecords(data) == [("ZERO", b""), ("NAME", b"abc")]


def test_decode_vhgt_uses_signed_deltas_and_row_offsets():
    deltas = [0] * (65 * 65)
    for y in range(65):
        deltas[y * 65] = 1
    deltas[1] = -3
    payload = struct.pack("<f", 2.0) + struct.pack("<4225b", *deltas) + b"\x00\x00\x00"
    heights = er.decode_vhgt(payload)
    assert heights[0][0] == 24.0
    assert heights[0][1] == 0.0
    assert heights[0][64] == 0.0
    assert heights[1][0] == 32.0
    assert heights[1][1] == 32.0
    assert heights[64][0] == 536.0
    assert heights[64][64] == 536.0


def test_decode_vtex_untangles_the_4x4_blocks():
    payload = struct.pack("<256H", *range(256))
    grid = er.decode_vtex(payload)
    assert grid[0][:5] == [0, 1, 2, 3, 16]
    assert grid[1][0] == 4
    assert grid[4][0] == 64
    assert grid[15][15] == 255
    assert sorted(v for row in grid for v in row) == list(range(256))


def test_decode_vnml_keeps_signed_triples():
    raw = [0] * (65 * 65 * 3)
    raw[0:3] = [-36, -4, 121]
    raw[(1 * 65 + 2) * 3 : (1 * 65 + 2) * 3 + 3] = [1, 2, 3]
    normals = er.decode_vnml(struct.pack("<12675b", *raw))
    assert normals[0][0] == [-36, -4, 121]
    assert normals[1][2] == [1, 2, 3]


@pytest.fixture(scope="module")
def esm(data_dir):
    return data_dir / "Morrowind.esm"


@pytest.fixture(scope="module")
def object_index(esm):
    return er.build_object_index(esm)


@pytest.mark.data
def test_object_index_knows_siltstrider(object_index):
    assert object_index["a_siltstrider"] == ("ACTI", "r/Siltstrider.NIF")
    assert object_index["fargoth"][0] == "NPC_"


@pytest.mark.data
def test_seyda_neen_cell(esm, object_index):
    name, refs = er.find_exterior_cell(esm, -2, -9)
    assert name == "Seyda Neen"
    assert len(refs) == 316
    types = Counter(object_index.get(r["base_id"].lower(), ("", ""))[0] for r in refs)
    assert types["STAT"] == 237
    assert types["ACTI"] == 28
    assert types["DOOR"] == 21
    assert types["CONT"] == 10
    assert types["LIGH"] == 7
    assert types[""] == 0


@pytest.mark.data
def test_missing_cell_returns_none(esm):
    assert er.find_exterior_cell(esm, 900, 900) is None


@pytest.mark.data
def test_seyda_neen_land_heights(esm):
    land = er.find_land_for_grid(esm, -2, -9)
    heights = land["heights"]
    flat = [h for row in heights for h in row]
    assert min(flat) == -872.0
    assert max(flat) == 1480.0
    assert heights[0][0] == -296.0
    assert heights[32][32] == 72.0
    assert max(abs(heights[y][x] - heights[y][x - 1]) for y in range(65) for x in range(1, 65)) == 216.0
    assert len(land["colors"]) == 65 * 65


@pytest.mark.data
def test_land_texture_index(esm):
    index = er.build_land_texture_index(esm)
    assert len(index) == 107
    assert index[0] == "Tx_sand_01.tga"


@pytest.mark.data
def test_seyda_neen_land_textures_and_normals(esm):
    land = er.find_land_for_grid(esm, -2, -9)
    counts = Counter(v for row in land["texture_indices"] for v in row)
    assert counts == {16: 1, 90: 28, 91: 3, 92: 103, 94: 105, 98: 8, 99: 6, 103: 2}
    assert land["normals"][0][0] == [-36, -4, 121]
    assert land["normals"][32][32] == [-21, 58, 110]


@pytest.mark.data
def test_scan_exterior_finds_every_exterior_cell_in_one_pass(data_dir):
    scan = er.scan_exterior(data_dir / "Morrowind.esm", None)
    assert len(scan.cells) == 1404
    # raw LAND records: 98 of them have no VHGT and decode to None later
    assert len(scan.lands) == 1390
    assert (-2, -9) in scan.cells and (-2, -9) in scan.lands
    assert scan.cells[(-2, -9)][0] == "Seyda Neen"


@pytest.mark.data
def test_scan_exterior_keeps_only_the_requested_cells(data_dir):
    scan = er.scan_exterior(data_dir / "Morrowind.esm", {(-2, -9), (99, 99)})
    assert set(scan.cells) == {(-2, -9)}
    assert set(scan.lands) == {(-2, -9)}
    assert isinstance(scan.lands[(-2, -9)], bytes)


@pytest.mark.data
def test_lights_are_indexed_with_radius_colour_and_flags(data_dir):
    lights = er.build_light_index(data_dir / "Morrowind.esm")
    assert len(lights) > 500
    sample = next(iter(lights.values()))
    assert set(sample) == {"radius", "color", "flags"}
    assert all(0 <= c <= 255 for c in sample["color"])


@pytest.mark.data
def test_vassamsi_grotto_has_water_and_ambient(data_dir):
    scan = er.scan_interiors(data_dir / "Morrowind.esm", {"Vassamsi Grotto"})
    env = er.parse_interior_environment(scan.cells["Vassamsi Grotto"])
    assert env["water_height"] == pytest.approx(48.0)
    assert env["ambient"] == pytest.approx([17 / 255, 17 / 255, 27 / 255], abs=0.01)
    assert env["fog_density"] == pytest.approx(1.09, abs=0.01)


@pytest.mark.data
def test_census_office_doors_lead_outside(data_dir):
    name = "Seyda Neen, Census and Excise Office"
    scan = er.scan_interiors(data_dir / "Morrowind.esm", {name})
    _, refs = er.get_cell_name_and_refs(scan.cells[name])
    doors = [r for r in refs if "door_dest" in r]
    assert doors, "the office has a door with a destination"
    assert any("door_cell" not in r for r in doors), "at least one door leads to the exterior"


@pytest.mark.data
def test_all_interiors_in_one_pass(data_dir):
    scan = er.scan_interiors(data_dir / "Morrowind.esm", None)
    assert len(scan.cells) == 1134


def test_door_destination_and_ref_inside_header_are_parsed():
    data = (sub("NAME", b"Cell\0") + sub("DATA", struct.pack("<Iii", 1, 0, 0))
            + sub("INTV", struct.pack("<i", 99))
            + sub("FRMR", struct.pack("<I", 1)) + sub("NAME", b"door\0")
            + sub("DODT", struct.pack("<6f", 1, 2, 3, 0.1, 0.2, 0.3)) + sub("DNAM", b"Elsewhere\0"))
    (ref,) = er.parse_cell_refs(data)
    assert ref["door_dest"] == {"pos": {"x": 1.0, "y": 2.0, "z": 3.0},
                                "rot": {"x": pytest.approx(0.1), "y": pytest.approx(0.2), "z": pytest.approx(0.3)}}
    assert ref["door_cell"] == "Elsewhere"


def test_water_height_ignores_ref_intv_and_needs_water_flag():
    body = sub("NAME", b"Cell\0") + sub("DATA", struct.pack("<Iii", 0x01, 0, 0))
    tail = sub("FRMR", struct.pack("<I", 1)) + sub("INTV", struct.pack("<i", 77))
    assert er.parse_interior_environment(body + tail)["water_height"] is None
    wet = sub("NAME", b"Cell\0") + sub("DATA", struct.pack("<Iii", 0x03, 0, 0))
    assert er.parse_interior_environment(wet + tail)["water_height"] == 0.0
    assert er.parse_interior_environment(wet + sub("WHGT", struct.pack("<f", 5.5)) + tail)["water_height"] == 5.5


def test_get_cell_name_returns_name():
    cell = sub("NAME", b"TestRoom\x00") + sub("DATA", struct.pack("<Iii", 0, 0, 0))
    assert er.get_cell_name(cell) == "TestRoom"


def test_get_cell_name_empty_when_no_name():
    cell = sub("DATA", struct.pack("<Iii", 0, 0, 0))
    assert er.get_cell_name(cell) == ""


@pytest.mark.data
def test_get_cell_name_matches_name_and_refs(data_dir):
    scan = er.scan_interiors(data_dir / "Morrowind.esm", None)
    for name, raw in scan.cells.items():
        assert er.get_cell_name(raw) == name
        assert er.get_cell_name(raw) == er.get_cell_name_and_refs(raw)[0]
