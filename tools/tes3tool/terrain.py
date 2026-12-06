"""Stage convert, terrain: LAND data of a cell -> GLB in the cache GLB convention.

One primitive per land texture (no blending between textures yet), vertex normals and
colours from the cell, quads split in the same diamond pattern as OpenMW.

A side of the cell that has no neighbour cell in the scene gets a skirt: a slope that
continues the border down into the deep. It is not game data; it keeps the edge of the
scene from showing as a square under the water or as a wall above it.
"""
from __future__ import annotations

import hashlib
import json
import math
from pathlib import Path

from convert_meshes import sidecar_path
from coords import CELL_SIZE, mw_to_glb
from glb_write import write_glb
from paths import ProjectPaths
from textures import texture_key

# Bump when the generated mesh changes for the same cell data.
TERRAIN_VERSION = 4
GRID_SIZE = 65
STEP = CELL_SIZE / (GRID_SIZE - 1)
# One land texture cell covers 4x4 quads; the texture repeats once per texture cell.
TEXTURE_CELL_QUADS = 4
TEXTURE_GRID = 16
# Skirt of an open side: how far it reaches out and how deep its outer edge lies (Morrowind units).
SKIRT_WIDTH = 4096.0
SKIRT_DEPTH = 2304.0
SIDES = "nesw"


def terrain_key(grid_x: int, grid_y: int) -> str:
    return f"terrain/terrain_{grid_x}_{grid_y}.glb"


def terrain_glb_path(paths: ProjectPaths, grid_x: int, grid_y: int) -> Path:
    return paths.meshes_dir / terrain_key(grid_x, grid_y)


def open_sides(cells, grid_x: int, grid_y: int) -> frozenset[str]:
    """Sides of a cell (n, e, s, w) beyond which the scene has no cell."""
    present = {tuple(cell) for cell in cells}
    neighbours = {"n": (grid_x, grid_y + 1), "e": (grid_x + 1, grid_y), "s": (grid_x, grid_y - 1), "w": (grid_x - 1, grid_y)}
    return frozenset(side for side, cell in neighbours.items() if cell not in present)


def land_slot_name(texture: str) -> str:
    return "land_" + texture_key(texture).replace("/", "__")


def quad_triangles(x: int, y: int) -> list[tuple]:
    """Two triangles of the quad whose lower-left vertex is (x, y), as vertex grid coordinates.

    Counter-clockwise seen from above. The diagonal alternates like in OpenMW
    components/terrain/buffercache.cpp (col is x, row is y).
    """
    a, b, c, d = (x, y), (x + 1, y), (x + 1, y + 1), (x, y + 1)
    if (y + x % 2) % 2 == 1:
        return [(b, c, d), (a, b, d)]
    return [(a, c, d), (a, b, c)]


def _vertex(land: dict, x: int, y: int) -> tuple:
    nx, ny, nz = land["normals"][y][x]
    length = math.sqrt(nx * nx + ny * ny + nz * nz) or 1.0
    normal = (nx / length, ny / length, nz / length)
    red, green, blue = land["colors"][y * GRID_SIZE + x]
    return (
        mw_to_glb((x * STEP, y * STEP, land["heights"][y][x])),
        # a direction, not a position: same axis change, no scale
        (normal[0], normal[2], -normal[1]),
        (x / TEXTURE_CELL_QUADS, y / TEXTURE_CELL_QUADS),
        (red, green, blue, 1.0),
    )


def _skirt_quads(land: dict, sides: frozenset[str]):
    """Quads of the skirt: (texture cell x, texture cell y, four corners counter-clockwise from above).

    A corner is ((x, y, z) in Morrowind units local to the cell, grid vertex it continues).
    """
    last = GRID_SIZE - 1

    def inner(x: int, y: int):
        return (x * STEP, y * STEP, land["heights"][y][x]), (x, y)

    def outer(x: int, y: int):
        # a corner vertex moves out along both of its open sides, which closes the corner
        dx = (-SKIRT_WIDTH if x == 0 and "w" in sides else 0.0) + (SKIRT_WIDTH if x == last and "e" in sides else 0.0)
        dy = (-SKIRT_WIDTH if y == 0 and "s" in sides else 0.0) + (SKIRT_WIDTH if y == last and "n" in sides else 0.0)
        return (x * STEP + dx, y * STEP + dy, min(land["heights"][y][x], -SKIRT_DEPTH)), (x, y)

    for i in range(last):
        cell = min(i // TEXTURE_CELL_QUADS, TEXTURE_GRID - 1)
        if "s" in sides:
            yield cell, 0, (outer(i, 0), outer(i + 1, 0), inner(i + 1, 0), inner(i, 0))
        if "n" in sides:
            yield cell, TEXTURE_GRID - 1, (inner(i, last), inner(i + 1, last), outer(i + 1, last), outer(i, last))
        if "w" in sides:
            yield 0, cell, (outer(0, i), inner(0, i), inner(0, i + 1), outer(0, i + 1))
        if "e" in sides:
            yield TEXTURE_GRID - 1, cell, (inner(last, i), outer(last, i), outer(last, i + 1), inner(last, i + 1))


def _triangle_normal(a, b, c) -> tuple:
    ux, uy, uz = b[0] - a[0], b[1] - a[1], b[2] - a[2]
    vx, vy, vz = c[0] - a[0], c[1] - a[1], c[2] - a[2]
    return (uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx)


def _add_skirt(land: dict, sides: frozenset[str], primitive_for) -> None:
    texture_step = STEP * TEXTURE_CELL_QUADS
    for cell_x, cell_y, corners in _skirt_quads(land, sides):
        primitive = primitive_for(land_slot_name(land["textures"][cell_y][cell_x]))
        points = [point for point, _vertex_of in corners]
        first = _triangle_normal(points[0], points[1], points[2])
        second = _triangle_normal(points[0], points[2], points[3])
        nx, ny, nz = (first[0] + second[0], first[1] + second[1], first[2] + second[2])
        length = math.sqrt(nx * nx + ny * ny + nz * nz) or 1.0
        normal = (nx / length, nz / length, -ny / length)
        base = len(primitive["positions"])
        for point, (x, y) in corners:
            red, green, blue = land["colors"][y * GRID_SIZE + x]
            primitive["positions"].append(mw_to_glb(point))
            primitive["normals"].append(normal)
            primitive["uvs"].append((point[0] / texture_step, point[1] / texture_step))
            primitive["colors"].append((red, green, blue, 1.0))
        primitive["indices"].extend((base, base + 1, base + 2, base, base + 2, base + 3))


def build_terrain_primitives(land: dict, sides: frozenset[str] = frozenset()) -> list[dict]:
    """One primitive per land texture, sorted by material name; a skirt along the given open sides."""
    by_material: dict[str, dict] = {}

    def primitive_for(name: str) -> dict:
        return by_material.setdefault(
            name,
            {"material": name, "positions": [], "normals": [], "uvs": [], "colors": [], "indices": [], "_seen": {}},
        )

    for cell_y in range(TEXTURE_GRID):
        for cell_x in range(TEXTURE_GRID):
            primitive = primitive_for(land_slot_name(land["textures"][cell_y][cell_x]))
            for quad_y in range(cell_y * TEXTURE_CELL_QUADS, (cell_y + 1) * TEXTURE_CELL_QUADS):
                for quad_x in range(cell_x * TEXTURE_CELL_QUADS, (cell_x + 1) * TEXTURE_CELL_QUADS):
                    for triangle in quad_triangles(quad_x, quad_y):
                        for corner in triangle:
                            index = primitive["_seen"].get(corner)
                            if index is None:
                                index = len(primitive["positions"])
                                primitive["_seen"][corner] = index
                                position, normal, uv, color = _vertex(land, *corner)
                                primitive["positions"].append(position)
                                primitive["normals"].append(normal)
                                primitive["uvs"].append(uv)
                                primitive["colors"].append(color)
                            primitive["indices"].append(index)
    _add_skirt(land, sides, primitive_for)
    primitives = [by_material[name] for name in sorted(by_material)]
    for primitive in primitives:
        del primitive["_seen"]
    return primitives


def _texture_file(texture: str) -> str:
    """The file to look up, as the converter names it for models; only slot names are sanitized."""
    path = texture.replace("\\", "/").strip().lower()
    return path if path.startswith("textures/") else "textures/" + path


def terrain_materials(land: dict) -> dict:
    """Material description of the terrain, in the same format as for models."""
    slots = {}
    for row in land["textures"]:
        for texture in row:
            slots[land_slot_name(texture)] = {
                "texture": _texture_file(texture),
                "alpha": "opaque",
                "alpha_threshold": None,
                "vertex_colors": True,
                "two_sided": False,
            }
    return {"slots": slots}


def write_terrain(cell_doc: dict, paths: ProjectPaths, sides: frozenset[str] = frozenset()) -> bool:
    """Writes the terrain GLB and its material description; False when nothing changed.

    sides: the open sides of the cell (see open_sides), which get a skirt.
    """
    land = cell_doc.get("land")
    if not land:
        raise ValueError(f"cell {cell_doc['grid']} has no land data")
    glb = terrain_glb_path(paths, cell_doc["grid"]["x"], cell_doc["grid"]["y"])
    meta_file = glb.with_suffix(".meta.json")
    digest = hashlib.sha1(json.dumps(land, sort_keys=True).encode("utf-8")).hexdigest()
    meta = {"land_sha1": digest, "terrain_version": TERRAIN_VERSION, "open_sides": sorted(sides)}
    try:
        current = json.loads(meta_file.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        current = None
    if current == meta and glb.is_file() and sidecar_path(glb).is_file():
        return False
    write_glb(glb, build_terrain_primitives(land, sides))
    sidecar_path(glb).write_text(json.dumps(terrain_materials(land), indent=1, sort_keys=True), encoding="utf-8")
    meta_file.write_text(json.dumps(meta), encoding="utf-8")
    return True
