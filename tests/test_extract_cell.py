import json
import math
from collections import Counter

import pytest

import extract_cell
import scene


@pytest.fixture(scope="module")
def seyda_neen(data_dir):
    return extract_cell.extract_cell(data_dir / "Morrowind.esm", -2, -9)


@pytest.fixture(scope="module")
def seyda_neen_v3(data_dir):
    return next(extract_cell.extract_exterior(data_dir / "Morrowind.esm", {(-2, -9)}))


@pytest.fixture(scope="module")
def office(data_dir):
    (doc,) = list(extract_cell.extract_interiors(data_dir / "Morrowind.esm", {"Seyda Neen, Census and Excise Office"}))
    return doc


@pytest.mark.data
def test_document_shape(seyda_neen):
    assert seyda_neen["format_version"] == 3
    assert seyda_neen["source_esms"] == ["Morrowind.esm"]
    assert seyda_neen["cell_name"] == "Seyda Neen"
    assert seyda_neen["grid"] == {"x": -2, "y": -9}
    assert len(seyda_neen["refs"]) == 316
    assert len(seyda_neen["land"]["heights"]) == 65
    assert len(seyda_neen["land"]["colors"]) == 4225
    base = {"id", "base_id", "record_type", "model_path", "pos", "rot", "scale"}
    assert all(base <= set(ref) <= base | {"light", "door"} for ref in seyda_neen["refs"])
    land = seyda_neen["land"]
    assert set(land) == {"heights", "colors", "normals", "textures"}
    names = Counter(name for row in land["textures"] for name in row)
    assert names["Tx_BC_mud.tga"] == 105
    assert names["Tx_BC_moss.tga"] == 103
    assert len(names) == 8


@pytest.mark.data
def test_siltstrider_reference(seyda_neen):
    strider = [r for r in seyda_neen["refs"] if r["base_id"] == "a_siltstrider"]
    assert len(strider) == 1
    ref = strider[0]
    assert ref["record_type"] == "ACTI"
    assert ref["model_path"] == "r/Siltstrider.NIF"
    assert ref["pos"]["x"] == pytest.approx(-8799.990234375)
    assert ref["pos"]["y"] == pytest.approx(-70530.578125)
    assert ref["rot"]["z"] == pytest.approx(108.8619, abs=1e-3)
    assert ref["scale"] == pytest.approx(0.89)


@pytest.mark.data
def test_scene_selection_counts(seyda_neen, project_paths):
    skip = scene.skip_set(scene.load_scene(project_paths.repo, "seyda_neen"))
    spawnable = [r for r in seyda_neen["refs"] if scene.is_spawnable(r, skip)]
    assert len(spawnable) == 285  # 284 with a mesh plus a light without one
    assert len(scene.scene_models([seyda_neen], skip)) == 79


@pytest.mark.data
def test_write_cell_uses_grid_file_name(seyda_neen, tmp_path):
    written = extract_cell.write_cell(seyda_neen, tmp_path)
    assert written.name == "-2_-9.cell.json"
    assert json.loads(written.read_text(encoding="utf-8"))["cell_name"] == "Seyda Neen"


@pytest.mark.data
def test_unknown_cell_is_an_error(data_dir):
    with pytest.raises(LookupError, match=r"\(900, 900\)"):
        extract_cell.extract_cell(data_dir / "Morrowind.esm", 900, 900)


@pytest.mark.data
@pytest.mark.parametrize("grid", [(-2, -9), (-2, -10), (3, -10), (2, 4), (-18, 10)])
def test_one_pass_gives_the_same_documents_as_one_cell_at_a_time(data_dir, grid):
    esm = data_dir / "Morrowind.esm"
    try:
        single = extract_cell.extract_cell(esm, *grid)
    except extract_cell.ExtractError:
        pytest.skip(f"no exterior cell {grid}")
    (bulk,) = list(extract_cell.extract_exterior(esm, {grid}))
    assert bulk == single


@pytest.mark.data
def test_interior_document_v3(office):
    assert office["format_version"] == 3
    assert office["grid"] is None and office["land"] is None
    assert office["interior"]["name"] == "Seyda Neen, Census and Excise Office"
    assert set(office["interior"]) == {"name", "ambient", "sunlight", "fog_color", "fog_density", "water_height"}


@pytest.mark.data
def test_interior_lights_and_doors(office):
    lights = [r for r in office["refs"] if "light" in r]
    doors = [r for r in office["refs"] if "door" in r]
    assert lights and doors
    light = lights[0]["light"]
    assert light["radius"] > 0 and all(0.0 <= c <= 1.0 for c in light["color"])
    assert set(light["flags"]) == {"negative", "flicker", "flicker_slow", "pulse", "pulse_slow", "off_by_default"}
    assert any(r["door"]["cell"] is None for r in doors)


@pytest.mark.data
def test_exterior_document_v3_keeps_v2_fields(seyda_neen_v3):
    assert seyda_neen_v3["format_version"] == 3
    assert seyda_neen_v3["interior"] is None
    assert seyda_neen_v3["grid"] == {"x": -2, "y": -9}
    doors = [r for r in seyda_neen_v3["refs"] if "door" in r]
    assert any(r["door"]["cell"] == "Seyda Neen, Census and Excise Office" for r in doors)


@pytest.mark.data
def test_write_interior_uses_the_interior_key(office, tmp_path):
    written = extract_cell.write_cell(office, tmp_path)
    assert written == tmp_path / scene.interior_file_name(office["interior"]["name"])
    assert written.is_file()


def test_light_document_translates_entry():
    doc = extract_cell.light_document({"radius": 300, "color": [255, 0, 51], "flags": 0x08 | 0x04})
    assert doc["radius"] == 300.0
    assert doc["color"] == [1.0, 0.0, pytest.approx(0.2)]
    assert doc["flags"] == {"negative": True, "flicker": True, "flicker_slow": False, "pulse": False,
                            "pulse_slow": False, "off_by_default": False}


def test_door_document():
    assert extract_cell.door_document({}) is None
    doc = extract_cell.door_document({"door_dest": {"pos": {"x": 1, "y": 2, "z": 3}, "rot": {"x": 0, "y": 0, "z": 3.141592653589793}},
                                      "door_cell": ""})
    assert doc["rot"]["z"] == pytest.approx(180.0) and doc["cell"] is None


def _raw(ref_id, base, pos=(0.0, 0.0, 0.0), rot=(0.0, 0.0, 0.0), scale=1.0):
    return {"id": ref_id, "base_id": base, "pos": dict(zip("xyz", pos)),
            "rot": dict(zip("xyz", rot)), "scale": scale}


def test_npc_references_go_into_their_own_list():
    """Runtime step 14: the people of a cell come with it, next to the placed references."""
    raw = [_raw("1", "fargoth", (1.0, 2.0, 3.0), (0.0, 0.0, 1.0), 1.25),
           _raw("2", "crab", (4.0, 5.0, 6.0)),
           _raw("3", "unknown")]
    index = {"fargoth": ("NPC_", ""), "crab": ("CREA", r"r\crab.nif")}
    doc = extract_cell.cell_document("M.esm", (0, 0), ("Cell", raw), None, index, {}, {})
    assert [npc["base_id"] for npc in doc["npcs"]] == ["fargoth"]
    npc = doc["npcs"][0]
    assert npc["id"] == "1"
    assert npc["pos"] == {"x": 1.0, "y": 2.0, "z": 3.0}
    assert npc["rot"]["z"] == pytest.approx(math.degrees(1.0))
    assert npc["scale"] == 1.25
    # A creature is not a person, and an unknown id is neither.
    assert [c["base_id"] for c in doc["creatures"]] == ["crab"]
    assert len(doc["refs"]) == 3


def test_creature_references_go_into_their_own_list():
    """Runtime step 15: a CREA reference names a creature and a LEVC reference a leveled list of them."""
    raw = [_raw("1", "fargoth", (1.0, 2.0, 3.0), (0.0, 0.0, 1.0), 1.25),
           _raw("2", "crab", (4.0, 5.0, 6.0), (0.0, 0.0, 2.0), 1.5),
           _raw("3", "ex_shore_all_lev+0", (7.0, 8.0, 9.0), (0.0, 1.0, 0.0), 0.8),
           _raw("4", "cow", (0.0, 0.0, 0.0))]
    index = {"fargoth": ("NPC_", ""), "crab": ("CREA", r"r\crab.nif"), "ex_shore_all_lev+0": ("LEVC", ""),
             "cow": ("NPC_", "")}
    doc = extract_cell.cell_document("M.esm", (0, 0), ("Cell", raw), None, index, {}, {})
    assert [c["base_id"] for c in doc["creatures"]] == ["crab", "ex_shore_all_lev+0"]
    crab, leveled = doc["creatures"]
    assert (crab["id"], crab["scale"]) == ("2", 1.5)
    assert crab["pos"] == {"x": 4.0, "y": 5.0, "z": 6.0}
    assert crab["rot"]["z"] == pytest.approx(math.degrees(2.0))
    assert leveled["pos"] == {"x": 7.0, "y": 8.0, "z": 9.0}
    assert leveled["rot"]["y"] == pytest.approx(math.degrees(1.0))
    assert leveled["scale"] == 0.8
    # The lists do not overlap, and every one of them keeps the order of the references.
    assert [ref["id"] for ref in doc["refs"]] == ["1", "2", "3", "4"]
    assert not {npc["id"] for npc in doc["npcs"]} & {c["id"] for c in doc["creatures"]}


@pytest.mark.data
def test_seyda_neen_lists_its_people(seyda_neen):
    people = [ref for ref in seyda_neen["refs"] if ref["record_type"] == "NPC_"]
    assert len(seyda_neen["npcs"]) == len(people) == 12
    assert [npc["id"] for npc in seyda_neen["npcs"]] == [ref["id"] for ref in people]
    assert all(npc["base_id"] and npc["scale"] for npc in seyda_neen["npcs"])
    # The creature of the cell is not a person: it stands in the creature list of the cell (runtime step 15).
    creatures = [ref for ref in seyda_neen["refs"] if ref["record_type"] in extract_cell.CREATURE_RECORD_TYPES]
    assert [c["id"] for c in seyda_neen["creatures"]] == [ref["id"] for ref in creatures]
    assert [c["base_id"] for c in seyda_neen["creatures"]] == ["mudcrab"]
    assert not any(npc["id"] == ref["id"] for npc in seyda_neen["npcs"] for ref in creatures)


@pytest.mark.data
def test_a_cell_of_leveled_creatures_lists_its_lists(data_dir):
    """The grid with the most creature references of Morrowind.esm: all of them name a LEVC list."""
    doc = extract_cell.extract_cell(data_dir / "Morrowind.esm", -3, -9)
    assert len(doc["creatures"]) == 20
    assert all(c["base_id"].lower().startswith("ex_") or c["base_id"].lower().startswith("h2o_")
               for c in doc["creatures"])
    assert {c["base_id"] for c in doc["creatures"]} == {"ex_shore_all_lev+2", "h2o_all_lev+2", "ex_shore_all_lev+0",
                                                        "h2o_all_lev+0", "ex_bittercoast_lev+0",
                                                        "ex_shore_cliffracer_lev+2"}
    assert all(c["pos"] and c["rot"] and c["scale"] for c in doc["creatures"])
