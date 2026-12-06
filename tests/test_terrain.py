import json
import math
from pathlib import Path

import pytest

import convert_meshes
import coords
import glb_info
import terrain
from paths import ProjectPaths


def make_paths(tmp_path):
    return ProjectPaths(tmp_path, tmp_path / "data", tmp_path / "cache", Path("b"), Path("u"))


def land(height=100.0, textures=None):
    return {
        "heights": [[height] * 65 for _ in range(65)],
        "colors": [[1.0, 0.5, 0.0]] * (65 * 65),
        "normals": [[[0, 0, 127] for _ in range(65)] for _ in range(65)],
        "textures": textures or [["Tx_BC_mud.tga"] * 16 for _ in range(16)],
    }


def cell(**kwargs):
    return {"grid": {"x": -2, "y": -9}, "land": land(**kwargs)}


def test_key_path_and_slot_names(tmp_path):
    paths = make_paths(tmp_path)
    assert terrain.terrain_key(-2, -9) == "terrain/terrain_-2_-9.glb"
    assert terrain.terrain_glb_path(paths, -2, -9) == tmp_path / "cache" / "meshes" / "terrain" / "terrain_-2_-9.glb"
    assert terrain.land_slot_name("Tx_BC_mud.tga") == "land_tx_bc_mud"
    assert terrain.land_slot_name("textures\\sub\\Rock 1.tga") == "land_sub__rock_1"


def test_quads_alternate_their_diagonal():
    # OpenMW terrain/buffercache.cpp: the diagonal flips in a checkerboard ("diamond pattern")
    assert terrain.quad_triangles(0, 0) == [((0, 0), (1, 1), (0, 1)), ((0, 0), (1, 0), (1, 1))]
    assert terrain.quad_triangles(0, 1) == [((1, 1), (1, 2), (0, 2)), ((0, 1), (1, 1), (0, 2))]
    assert terrain.quad_triangles(1, 0) == [((2, 0), (2, 1), (1, 1)), ((1, 0), (2, 0), (1, 1))]
    assert terrain.quad_triangles(1, 1) == [((1, 1), (2, 2), (1, 2)), ((1, 1), (2, 1), (2, 2))]


def test_one_primitive_per_texture():
    textures = [["Tx_BC_mud.tga"] * 16 for _ in range(16)]
    textures[0][0] = "Tx_BC_moss.tga"
    textures[15][15] = "Tx_BC_moss.tga"
    primitives = terrain.build_terrain_primitives(land(textures=textures))
    assert [p["material"] for p in primitives] == ["land_tx_bc_moss", "land_tx_bc_mud"]
    moss, mud = primitives
    # two texture cells of 4x4 quads, two triangles per quad
    assert len(moss["indices"]) == 2 * 16 * 2 * 3
    assert len(moss["indices"]) + len(mud["indices"]) == 64 * 64 * 2 * 3
    assert all(len(p[k]) == len(p["positions"]) for p in primitives for k in ("normals", "uvs", "colors"))


def test_vertex_attributes_follow_the_cell_data():
    data = land()
    data["heights"][1][2] = 300.0
    data["normals"][1][2] = [0, 127, 0]
    data["colors"][1 * 65 + 2] = [0.25, 0.5, 0.75]
    (primitive,) = terrain.build_terrain_primitives(data)
    index = primitive["positions"].index(pytest.approx((2.56, 3.0, -1.28)))
    # Morrowind normal (0, 1, 0) -> GLB (0, 0, -1)
    assert primitive["normals"][index] == pytest.approx((0.0, 0.0, -1.0))
    assert primitive["colors"][index] == pytest.approx((0.25, 0.5, 0.75, 1.0))
    # a land texture repeats once per 4 quads
    assert primitive["uvs"][index] == pytest.approx((0.5, 0.25))
    assert all(math.isclose(sum(c * c for c in n), 1.0, abs_tol=1e-6) for n in primitive["normals"])


def test_written_terrain(tmp_path):
    paths = make_paths(tmp_path)
    textures = [["Tx_BC_mud.tga"] * 16 for _ in range(16)]
    textures[3][4] = "Tx_BC_moss.tga"
    assert terrain.write_terrain(cell(textures=textures), paths) is True
    glb = terrain.terrain_glb_path(paths, -2, -9)
    assert glb_info.mesh_count(glb) == 1
    assert glb_info.triangle_count(glb) == 64 * 64 * 2
    lo, hi = glb_info.glb_world_bounds(glb)
    assert lo == pytest.approx([0.0, 1.0, -81.92], abs=1e-4)
    assert hi == pytest.approx([81.92, 1.0, 0.0], abs=1e-4)
    ue_lo, ue_hi = coords.glb_to_ue(tuple(lo)), coords.glb_to_ue(tuple(hi))
    assert min(ue_lo[1], ue_hi[1]) == pytest.approx(-11704.32, abs=0.01)
    slots = convert_meshes.load_sidecar(glb)["slots"]
    assert slots == {
        name: {
            "texture": texture, "alpha": "opaque", "alpha_threshold": None,
            "vertex_colors": True, "two_sided": False,
        }
        for name, texture in (("land_tx_bc_moss", "textures/tx_bc_moss.tga"), ("land_tx_bc_mud", "textures/tx_bc_mud.tga"))
    }
    assert sorted(m["name"] for m in glb_info.read_glb_json(glb)["materials"]) == sorted(slots)


def test_unchanged_terrain_is_not_rewritten(tmp_path):
    paths = make_paths(tmp_path)
    terrain.write_terrain(cell(), paths)
    glb = terrain.terrain_glb_path(paths, -2, -9)
    stamp = glb.stat().st_mtime_ns
    assert terrain.write_terrain(cell(), paths) is False
    assert glb.stat().st_mtime_ns == stamp
    assert terrain.write_terrain(cell(height=200.0), paths) is True


def test_cell_without_land_is_an_error(tmp_path):
    with pytest.raises(ValueError, match="no land"):
        terrain.write_terrain({"grid": {"x": 0, "y": 0}, "land": None}, make_paths(tmp_path))


def test_land_texture_keeps_its_file_name_in_the_description(tmp_path):
    """The description names the file to look up; only the slot name is sanitized."""
    paths = make_paths(tmp_path)
    terrain.write_terrain(cell(textures=[["Tx Rock-1.TGA"] * 16 for _ in range(16)]), paths)
    slots = convert_meshes.load_sidecar(terrain.terrain_glb_path(paths, -2, -9))["slots"]
    assert list(slots) == ["land_tx_rock_1"]
    assert slots["land_tx_rock_1"]["texture"] == "textures/tx rock-1.tga"


def triangles(primitive):
    indices = primitive["indices"]
    return [tuple(primitive["positions"][i] for i in indices[n : n + 3]) for n in range(0, len(indices), 3)]


def faces_up(triangle):
    """GLB is Y-up: the Y component of the geometric normal of a counter-clockwise triangle."""
    (ax, ay, az), (bx, by, bz), (cx, cy, cz) = triangle
    ux, uz = bx - ax, bz - az
    vx, vz = cx - ax, cz - az
    return uz * vx - ux * vz > 0.0


def test_open_sides_are_the_sides_without_a_neighbour_cell():
    assert terrain.open_sides([[-2, -9]], -2, -9) == frozenset("nesw")
    cells = [[-2, -9], [-1, -9], [-2, -8]]
    assert terrain.open_sides(cells, -2, -9) == frozenset("sw")
    assert terrain.open_sides(cells, -1, -9) == frozenset("nes")


def test_no_skirt_without_open_sides():
    (primitive,) = terrain.build_terrain_primitives(land())
    assert len(primitive["indices"]) == 64 * 64 * 2 * 3


def test_skirt_slopes_from_an_open_side_down_into_the_deep():
    (primitive,) = terrain.build_terrain_primitives(land(height=100.0), frozenset("s"))
    # one more row of 64 quads along the southern side
    assert len(primitive["indices"]) == (64 * 64 + 64) * 2 * 3
    zs = [p[2] for p in primitive["positions"]]
    ys = [p[1] for p in primitive["positions"]]
    xs = [p[0] for p in primitive["positions"]]
    # south is -Y in Morrowind, which is +Z in the GLB convention
    assert max(zs) == pytest.approx(terrain.SKIRT_WIDTH * 0.01)
    assert min(zs) == pytest.approx(-81.92)
    assert min(ys) == pytest.approx(-terrain.SKIRT_DEPTH * 0.01)
    assert (min(xs), max(xs)) == pytest.approx((0.0, 81.92))
    assert all(faces_up(t) for t in triangles(primitive))
    assert all(len(primitive[k]) == len(primitive["positions"]) for k in ("normals", "uvs", "colors"))
    assert all(math.isclose(sum(c * c for c in n), 1.0, abs_tol=1e-6) for n in primitive["normals"])


def test_skirt_on_all_sides_closes_the_corners():
    (primitive,) = terrain.build_terrain_primitives(land(), frozenset("nesw"))
    assert len(primitive["indices"]) == (64 * 64 + 4 * 64) * 2 * 3
    xs = [p[0] for p in primitive["positions"]]
    zs = [p[2] for p in primitive["positions"]]
    width = terrain.SKIRT_WIDTH * 0.01
    assert (min(xs), max(xs)) == pytest.approx((-width, 81.92 + width))
    assert (min(zs), max(zs)) == pytest.approx((-81.92 - width, width))
    # the corner vertex of the skirt is pushed out along both open sides
    assert (pytest.approx(-width), pytest.approx(-terrain.SKIRT_DEPTH * 0.01), pytest.approx(width)) in [
        tuple(p) for p in primitive["positions"]
    ]
    assert all(faces_up(t) for t in triangles(primitive))


def test_skirt_never_rises_above_a_deep_border():
    (primitive,) = terrain.build_terrain_primitives(land(height=-5000.0), frozenset("s"))
    assert max(p[1] for p in primitive["positions"]) == pytest.approx(-50.0)


def test_skirt_continues_the_texture_and_colour_of_the_border():
    textures = [["Tx_BC_mud.tga"] * 16 for _ in range(16)]
    textures[0][0] = "Tx_BC_moss.tga"
    data = land(textures=textures)
    data["colors"][0] = [0.25, 0.5, 0.75]
    moss, mud = terrain.build_terrain_primitives(data, frozenset("s"))
    # the moss cell is 4 quads wide: 16 quads of land and 4 quads of skirt
    assert len(moss["indices"]) == (16 + 4) * 2 * 3
    outer = [i for i, p in enumerate(moss["positions"]) if p[2] > 0.0]
    assert outer and all(moss["colors"][i][3] == 1.0 for i in outer)
    assert moss["colors"][moss["positions"].index(pytest.approx((0.0, -terrain.SKIRT_DEPTH * 0.01, terrain.SKIRT_WIDTH * 0.01)))] == pytest.approx((0.25, 0.5, 0.75, 1.0))
    # texture coordinates keep the scale of the land: one repeat per 512 units
    index = moss["positions"].index(pytest.approx((0.0, -terrain.SKIRT_DEPTH * 0.01, terrain.SKIRT_WIDTH * 0.01)))
    assert moss["uvs"][index] == pytest.approx((0.0, -terrain.SKIRT_WIDTH / 512.0))


def test_terrain_is_rewritten_when_its_open_sides_change(tmp_path):
    paths = make_paths(tmp_path)
    assert terrain.write_terrain(cell(), paths, frozenset("s")) is True
    assert terrain.write_terrain(cell(), paths, frozenset("s")) is False
    assert terrain.write_terrain(cell(), paths, frozenset("sw")) is True
    glb = terrain.terrain_glb_path(paths, -2, -9)
    assert glb_info.triangle_count(glb) == (64 * 64 + 2 * 64) * 2
