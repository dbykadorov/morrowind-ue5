"""Minimal GLB writer: one mesh, one primitive per material. Standard library only."""
from __future__ import annotations

import json
import struct
from pathlib import Path

FLOAT = 5126
UNSIGNED_INT = 5125
ARRAY_BUFFER = 34962
ELEMENT_ARRAY_BUFFER = 34963
TRIANGLES = 4


def _as_float32(value: float) -> float:
    return struct.unpack("<f", struct.pack("<f", value))[0]


def write_glb(path: Path, primitives: list[dict]) -> Path:
    """Each primitive: material name, positions, normals, uvs, colors (RGBA floats) and indices."""
    if not primitives:
        raise ValueError("no primitives to write")
    binary = bytearray()
    views: list[dict] = []
    accessors: list[dict] = []

    def add(data: bytes, target: int, component: int, kind: str, count: int, bounds=None) -> int:
        while len(binary) % 4:
            binary.append(0)
        views.append({"buffer": 0, "byteOffset": len(binary), "byteLength": len(data), "target": target})
        binary.extend(data)
        accessor = {"bufferView": len(views) - 1, "componentType": component, "count": count, "type": kind}
        if bounds is not None:
            accessor["min"], accessor["max"] = bounds
        accessors.append(accessor)
        return len(accessors) - 1

    def floats(rows, width: int) -> bytes:
        flat = [component for row in rows for component in row]
        assert len(flat) == len(rows) * width
        return struct.pack(f"<{len(flat)}f", *flat)

    gl_primitives = []
    materials = []
    for primitive in primitives:
        positions = primitive["positions"]
        count = len(positions)
        bounds = (
            [_as_float32(min(p[i] for p in positions)) for i in range(3)],
            [_as_float32(max(p[i] for p in positions)) for i in range(3)],
        )
        attributes = {
            "POSITION": add(floats(positions, 3), ARRAY_BUFFER, FLOAT, "VEC3", count, bounds),
            "NORMAL": add(floats(primitive["normals"], 3), ARRAY_BUFFER, FLOAT, "VEC3", count),
            "TEXCOORD_0": add(floats(primitive["uvs"], 2), ARRAY_BUFFER, FLOAT, "VEC2", count),
            "COLOR_0": add(floats(primitive["colors"], 4), ARRAY_BUFFER, FLOAT, "VEC4", count),
        }
        indices = primitive["indices"]
        index_accessor = add(
            struct.pack(f"<{len(indices)}I", *indices), ELEMENT_ARRAY_BUFFER, UNSIGNED_INT, "SCALAR", len(indices)
        )
        materials.append({"name": primitive["material"]})
        gl_primitives.append(
            {"attributes": attributes, "indices": index_accessor, "material": len(materials) - 1, "mode": TRIANGLES}
        )
    while len(binary) % 4:
        binary.append(0)
    document = {
        "asset": {"version": "2.0", "generator": "morrowind-ue5 glb_write"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [{"mesh": 0, "name": "mesh"}],
        "meshes": [{"primitives": gl_primitives}],
        "materials": materials,
        "accessors": accessors,
        "bufferViews": views,
        "buffers": [{"byteLength": len(binary)}],
    }
    text = json.dumps(document, separators=(",", ":")).encode("utf-8")
    text += b" " * (-len(text) % 4)
    total = 12 + 8 + len(text) + 8 + len(binary)
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    with open(path, "wb") as f:
        f.write(struct.pack("<4sII", b"glTF", 2, total))
        f.write(struct.pack("<I4s", len(text), b"JSON"))
        f.write(text)
        f.write(struct.pack("<I4s", len(binary), b"BIN\x00"))
        f.write(binary)
    return path
