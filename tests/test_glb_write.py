import pytest

import glb_info
import glb_write


def triangle(material, offset):
    return {
        "material": material,
        "positions": [(offset, 0.0, 0.0), (offset + 1.0, 0.0, 0.0), (offset, 2.0, -3.0)],
        "normals": [(0.0, 1.0, 0.0)] * 3,
        "uvs": [(0.0, 0.0), (1.0, 0.0), (0.0, 1.0)],
        "colors": [(1.0, 0.5, 0.25, 1.0)] * 3,
        "indices": [0, 1, 2],
    }


def test_written_file_is_readable_and_bounded(tmp_path):
    path = glb_write.write_glb(tmp_path / "sub" / "t.glb", [triangle("land_a", 0.0), triangle("land_b", 10.0)])
    doc = glb_info.read_glb_json(path)
    assert [m["name"] for m in doc["materials"]] == ["land_a", "land_b"]
    assert glb_info.mesh_count(path) == 1
    assert glb_info.triangle_count(path) == 2
    lo, hi = glb_info.glb_world_bounds(path)
    assert lo == pytest.approx([0.0, 0.0, -3.0])
    assert hi == pytest.approx([11.0, 2.0, 0.0])
    first = doc["meshes"][0]["primitives"][0]
    assert sorted(first["attributes"]) == ["COLOR_0", "NORMAL", "POSITION", "TEXCOORD_0"]
    assert doc["accessors"][first["attributes"]["COLOR_0"]]["type"] == "VEC4"


def test_binary_layout_is_consistent(tmp_path):
    path = glb_write.write_glb(tmp_path / "t.glb", [triangle("m", 0.0)])
    raw = path.read_bytes()
    doc = glb_info.read_glb_json(path)
    assert int.from_bytes(raw[8:12], "little") == len(raw)
    assert len(raw) % 4 == 0
    for view in doc["bufferViews"]:
        assert view["byteOffset"] % 4 == 0
        assert view["byteOffset"] + view["byteLength"] <= doc["buffers"][0]["byteLength"]


def test_empty_input_is_rejected(tmp_path):
    with pytest.raises(ValueError, match="no primitives"):
        glb_write.write_glb(tmp_path / "t.glb", [])
