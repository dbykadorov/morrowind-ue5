import struct

from actor_models import BASE_ANIM_MODELS, actor_models, actor_records
from esm_write import write_esm


def text(value: str) -> bytes:
    """A subrecord payload: the bytes of the string with its terminating NUL."""
    return value.encode("latin-1") + b"\x00"


def crea(name: str, model: str) -> tuple:
    return ("CREA", 0, [("NAME", text(name)), ("FNAM", text(name)), ("MODL", text(model))])


def body(name: str, model: str, race: str = "Dark Seducer") -> tuple:
    return ("BODY", 0, [("NAME", text(name)), ("MODL", text(model)), ("FNAM", text(race)),
                        ("BYDT", struct.pack("<4B", 1, 0, 0, 3))])


def test_actor_models_lists_creatures_and_body_parts(tmp_path):
    """Every MODL of a CREA or a BODY record, as a meshes/ path; the base skeletons are always there."""
    first = tmp_path / "Morrowind.esm"
    write_esm(first, [crea("Guar", "r\\Guar.NIF"),
                      crea("Empty Creature", ""),
                      body("b_c_s_01", "B\\b_c_s_01_clothes.NIF"),
                      body("b_c_h_01", "B\\b_c_h_01_hair.nif"),
                      # An NPC_ is not a creature and not a body part: its model is not listed.
                      ("NPC_", 0, [("NAME", text("nord01")), ("MODL", text("N\\N0\\nord.nif"))])])
    assert actor_models([first]) == sorted([
        "meshes/r/guar.nif",
        "meshes/b/b_c_s_01_clothes.nif",
        "meshes/b/b_c_h_01_hair.nif",
        *BASE_ANIM_MODELS,
    ])


def test_actor_models_merges_records_in_load_order(tmp_path):
    """A later esm replaces the record of the same id: its MODL wins and the old one drops out."""
    base = tmp_path / "Morrowind.esm"
    mod = tmp_path / "Tribunal.esm"
    write_esm(base, [crea("Golden Saint", "r\\golden_saint.nif"),
                     body("b_c_s_01", "B\\b_c_s_01_clothes.nif")])
    write_esm(mod, [crea("golden saint", "T\\golden_saint_t.nif"),
                    crea("Dwarven Spectre", "T\\dwarven_spectre.nif")])
    models = actor_models([base, mod])
    assert "meshes/r/golden_saint.nif" not in models
    assert models == sorted([
        "meshes/t/golden_saint_t.nif",
        "meshes/t/dwarven_spectre.nif",
        "meshes/b/b_c_s_01_clothes.nif",
        *BASE_ANIM_MODELS,
    ])
    records = actor_records([base, mod])
    assert len(records["creatures"]) == 2 and len(records["bodies"]) == 1
    assert records["creatures"]["golden saint"]["model"] == "T\\golden_saint_t.nif"
