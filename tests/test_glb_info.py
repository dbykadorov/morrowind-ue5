import json
import struct

import pytest

import glb_info


def write_glb(path, doc):
    body = json.dumps(doc).encode("utf-8")
    body += b" " * (-len(body) % 4)
    with open(path, "wb") as f:
        f.write(struct.pack("<4sII", b"glTF", 2, 12 + 8 + len(body)))
        f.write(struct.pack("<I4s", len(body), b"JSON"))
        f.write(body)


def doc_with(node):
    return {
        "scene": 0,
        "scenes": [{"nodes": [1]}],
        "nodes": [dict(node, mesh=0, name="Object"), {"children": [0], "translation": [10.0, 0.0, 0.0], "name": "Root"}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "indices": 1}, {"attributes": {"POSITION": 0}}]}],
        "accessors": [{"min": [-1.0, -2.0, -3.0], "max": [1.0, 2.0, 3.0], "count": 12}, {"count": 30}],
    }


def test_bounds_follow_parent_and_node_translation(tmp_path):
    path = tmp_path / "a.glb"
    write_glb(path, doc_with({"translation": [0.5, 1.0, -1.0]}))
    lo, hi = glb_info.glb_world_bounds(path)
    assert lo == pytest.approx([9.5, -1.0, -4.0])
    assert hi == pytest.approx([11.5, 3.0, 2.0])
    assert not glb_info.has_rotated_mesh_node(path)
    assert glb_info.mesh_count(path) == 1
    assert glb_info.node_names(path) == ["Object", "Root"]


def test_scale_and_matrix_nodes(tmp_path):
    scaled = tmp_path / "s.glb"
    write_glb(scaled, doc_with({"scale": [2.0, 2.0, 2.0]}))
    lo, hi = glb_info.glb_world_bounds(scaled)
    assert lo == pytest.approx([8.0, -4.0, -6.0])
    assert hi == pytest.approx([12.0, 4.0, 6.0])
    matrix = tmp_path / "m.glb"
    write_glb(matrix, doc_with({"matrix": [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 5, 0, 1]}))
    lo, hi = glb_info.glb_world_bounds(matrix)
    assert lo == pytest.approx([9.0, 3.0, -3.0])


def test_rotation_is_detected(tmp_path):
    path = tmp_path / "r.glb"
    write_glb(path, doc_with({"rotation": [0.0, 0.0, 0.7071068, 0.7071068]}))
    assert glb_info.has_rotated_mesh_node(path)


def test_triangle_count_uses_indices_or_positions(tmp_path):
    path = tmp_path / "t.glb"
    write_glb(path, doc_with({}))
    # 30 indices -> 10 triangles, plus a non-indexed primitive of 12 vertices -> 4 triangles
    assert glb_info.triangle_count(path) == 14


def test_not_a_glb(tmp_path):
    path = tmp_path / "x.glb"
    path.write_bytes(b"NOPE" + b"\x00" * 20)
    with pytest.raises(ValueError, match="not a GLB"):
        glb_info.read_glb_json(path)
