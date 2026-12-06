"""Read-only inspection of GLB files. Standard library only."""
from __future__ import annotations

import json
import struct
from pathlib import Path

Mat4 = list[list[float]]

IDENTITY: Mat4 = [[1.0, 0.0, 0.0, 0.0], [0.0, 1.0, 0.0, 0.0], [0.0, 0.0, 1.0, 0.0], [0.0, 0.0, 0.0, 1.0]]


def read_glb_json(path: Path) -> dict:
    with open(path, "rb") as f:
        magic, _version, _length = struct.unpack("<4sII", f.read(12))
        if magic != b"glTF":
            raise ValueError(f"{path}: not a GLB file")
        chunk_length, chunk_type = struct.unpack("<I4s", f.read(8))
        if chunk_type != b"JSON":
            raise ValueError(f"{path}: first chunk is not JSON")
        return json.loads(f.read(chunk_length))


def _mat_mul(a: Mat4, b: Mat4) -> Mat4:
    return [[sum(a[i][k] * b[k][j] for k in range(4)) for j in range(4)] for i in range(4)]


def node_local_matrix(node: dict) -> Mat4:
    if "matrix" in node:
        m = node["matrix"]  # column-major
        return [[m[col * 4 + row] for col in range(4)] for row in range(4)]
    tx, ty, tz = node.get("translation", (0.0, 0.0, 0.0))
    x, y, z, w = node.get("rotation", (0.0, 0.0, 0.0, 1.0))
    sx, sy, sz = node.get("scale", (1.0, 1.0, 1.0))
    r = [
        [1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
        [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
        [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)],
    ]
    return [
        [r[0][0] * sx, r[0][1] * sy, r[0][2] * sz, tx],
        [r[1][0] * sx, r[1][1] * sy, r[1][2] * sz, ty],
        [r[2][0] * sx, r[2][1] * sy, r[2][2] * sz, tz],
        [0.0, 0.0, 0.0, 1.0],
    ]


def mesh_instances(doc: dict) -> list[tuple[int, Mat4]]:
    """(mesh index, world matrix) for every node that carries a mesh."""
    out: list[tuple[int, Mat4]] = []

    def walk(index: int, parent: Mat4) -> None:
        node = doc["nodes"][index]
        world = _mat_mul(parent, node_local_matrix(node))
        if "mesh" in node:
            out.append((node["mesh"], world))
        for child in node.get("children", []):
            walk(child, world)

    scene = doc["scenes"][doc.get("scene", 0)]
    for root in scene["nodes"]:
        walk(root, IDENTITY)
    return out


def glb_world_bounds(path: Path) -> tuple[list[float], list[float]]:
    """Axis-aligned bounds in GLB world space, from accessor min/max boxes.

    Exact when the node chain has no rotation; a conservative box otherwise.
    """
    doc = read_glb_json(path)
    lo = [float("inf")] * 3
    hi = [float("-inf")] * 3
    for mesh_index, world in mesh_instances(doc):
        for primitive in doc["meshes"][mesh_index]["primitives"]:
            accessor = doc["accessors"][primitive["attributes"]["POSITION"]]
            amin, amax = accessor["min"], accessor["max"]
            for cx in (amin[0], amax[0]):
                for cy in (amin[1], amax[1]):
                    for cz in (amin[2], amax[2]):
                        for axis in range(3):
                            v = world[axis][0] * cx + world[axis][1] * cy + world[axis][2] * cz + world[axis][3]
                            lo[axis] = min(lo[axis], v)
                            hi[axis] = max(hi[axis], v)
    return lo, hi


def has_rotated_mesh_node(path: Path) -> bool:
    doc = read_glb_json(path)
    for _mesh, world in mesh_instances(doc):
        for i in range(3):
            for j in range(3):
                if i != j and abs(world[i][j]) > 1e-6:
                    return True
    return False


def node_names(path: Path) -> list[str]:
    return [node.get("name", "") for node in read_glb_json(path)["nodes"]]


def mesh_count(path: Path) -> int:
    return len(read_glb_json(path).get("meshes", []))


def triangle_count(path: Path) -> int:
    doc = read_glb_json(path)
    total = 0
    for mesh_index, _world in mesh_instances(doc):
        for primitive in doc["meshes"][mesh_index]["primitives"]:
            accessor = primitive["indices"] if "indices" in primitive else primitive["attributes"]["POSITION"]
            total += doc["accessors"][accessor]["count"] // 3
    return total
