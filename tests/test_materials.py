import json
from pathlib import Path

import materials
import textures
from paths import ProjectPaths


def make_paths(tmp_path):
    return ProjectPaths(tmp_path, tmp_path / "data", tmp_path / "cache", Path("b"), Path("u"))


def record(texture, alpha="opaque", vertex_colors=True):
    return {
        "texture": texture, "alpha": alpha, "alpha_threshold": 0.5 if alpha == "test" else None,
        "vertex_colors": vertex_colors, "two_sided": False,
    }


def add_texture(paths, key, opaque=1.0, clear=0.0):
    png = textures.png_path(paths, key)
    png.parent.mkdir(parents=True, exist_ok=True)
    png.write_bytes(b"PNG")
    info = {
        "src_sha1": "s", "version": textures.TEXTURE_VERSION, "source": key, "width": 4, "height": 4,
        "alpha": {"opaque": opaque, "clear": clear, "partial": round(1.0 - opaque - clear, 6)},
    }
    png.with_suffix(".json").write_text(json.dumps(info), encoding="utf-8")


def info(opaque, clear):
    return {"alpha": {"opaque": opaque, "clear": clear, "partial": round(1.0 - opaque - clear, 6)}}


def test_alpha_mode_rules():
    assert materials.alpha_mode(record("t", "opaque"), info(0.2, 0.5)) == "opaque"
    assert materials.alpha_mode(record("t", "test"), info(1.0, 0.0)) == "mask"
    # foliage: blended in the NIF, but the texture is a cut-out
    assert materials.alpha_mode(record("t", "blend"), info(0.27, 0.42)) == "mask"
    # glass: partial alpha everywhere
    assert materials.alpha_mode(record("t", "blend"), info(0.0, 0.0)) == "blend"
    # blended in the NIF, but the texture has no transparency at all
    assert materials.alpha_mode(record("t", "blend"), info(1.0, 0.0)) == "opaque"
    assert materials.alpha_mode(record("t", "blend"), info(0.93, 0.04)) == "blend"


def test_instance_names():
    assert materials.instance_name("tx_bc_bark_02", "opaque", True) == "MI_tx_bc_bark_02_opaque_vc"
    assert materials.instance_name("sub/tex", "mask", False) == "MI_sub__tex_mask"


def test_texture_names_are_unique_and_sorted():
    sidecars = {
        "a": {"slots": {"s1": record("textures/b.tga"), "s2": record("")}},
        "b": {"slots": {"s1": record("textures/b.tga"), "s3": record("textures/a.tga")}},
    }
    assert materials.texture_names(sidecars) == ["textures/a.tga", "textures/b.tga"]


def test_plan_shares_instances_between_meshes(tmp_path):
    paths = make_paths(tmp_path)
    add_texture(paths, "tx_wood")
    add_texture(paths, "tx_leaves", opaque=0.3, clear=0.4)
    sidecars = {
        "x/house.nif": {"slots": {"mw_1": record("textures/tx_wood.tga")}},
        "f/tree.nif": {
            "slots": {
                "mw_1": record("textures/Tx_Wood.tga"),
                "mw_2": record("textures/tx_leaves.tga", alpha="blend", vertex_colors=False),
            }
        },
    }
    plan = materials.plan_materials(sidecars, paths)
    assert plan["instances"] == {
        "MI_tx_wood_opaque_vc": {"texture": "tx_wood", "mode": "opaque", "vertex_colors": True},
        "MI_tx_leaves_mask": {"texture": "tx_leaves", "mode": "mask", "vertex_colors": False},
    }
    assert plan["assignments"] == {
        "f/tree.nif": {"mw_1": "MI_tx_wood_opaque_vc", "mw_2": "MI_tx_leaves_mask"},
        "x/house.nif": {"mw_1": "MI_tx_wood_opaque_vc"},
    }
    assert plan["missing_textures"] == [] and plan["untextured_slots"] == 0


def test_untextured_slot_is_neutral(tmp_path):
    plan = materials.plan_materials({"m": {"slots": {"mw_0": record("")}}}, make_paths(tmp_path))
    assert plan["assignments"] == {"m": {"mw_0": None}}
    assert plan["instances"] == {} and plan["untextured_slots"] == 1


def test_missing_texture_leaves_slot_neutral(tmp_path):
    plan = materials.plan_materials({"m": {"slots": {"mw_0": record("textures/gone.tga")}}}, make_paths(tmp_path))
    assert plan["assignments"] == {"m": {"mw_0": None}}
    assert plan["missing_textures"] == ["gone"]
