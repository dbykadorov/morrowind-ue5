#!/usr/bin/env python3
"""Stage extract: one exterior cell from Morrowind.esm to a cell cache v3 document.

Usage (from repo root):
  venv/Scripts/python.exe tools/tes3tool/extract_cell.py --grid -2 -9
"""
from __future__ import annotations

import argparse
import json
import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from esm_reader import (  # noqa: E402
    DEFAULT_LAND_TEXTURE,
    LIGHT_FLAGS,
    build_light_index,
    build_land_texture_index,
    build_object_index,
    find_exterior_cell,
    find_land_for_grid,
    get_cell_name_and_refs,
    parse_interior_environment,
    parse_land_record,
    scan_exterior,
    scan_interiors,
)
from paths import load_paths, require_data_dir  # noqa: E402
from scene import cell_file_name, interior_file_name  # noqa: E402

FORMAT_VERSION = 3


class ExtractError(LookupError):
    pass


def _land_document(land: dict, land_textures: dict[int, str]) -> dict:
    names = [
        [land_textures.get(number - 1, DEFAULT_LAND_TEXTURE) if number else DEFAULT_LAND_TEXTURE for number in row]
        for row in land["texture_indices"]
    ]
    return {
        "heights": land["heights"],
        "colors": [list(color) for color in land["colors"]],
        "normals": land["normals"],
        "textures": names,
    }


def light_document(entry: dict) -> dict:
    return {
        "radius": float(entry["radius"]),
        "color": [c / 255.0 for c in entry["color"]],
        "flags": {name: bool(entry["flags"] & bit) for name, bit in LIGHT_FLAGS.items()},
    }


def door_document(raw: dict) -> dict | None:
    dest = raw.get("door_dest")
    if dest is None:
        return None
    return {
        "pos": dest["pos"],
        "rot": {axis: math.degrees(dest["rot"][axis]) for axis in ("x", "y", "z")},
        "cell": raw.get("door_cell") or None,
    }


def npc_document(raw: dict) -> dict:
    """A reference to a NPC_ record: the person stands in the cell, so it needs its own list (runtime step 14)."""
    return {
        "id": raw["id"],
        "base_id": raw["base_id"],
        "pos": raw["pos"],
        "rot": {axis: math.degrees(raw["rot"][axis]) for axis in ("x", "y", "z")},
        "scale": raw["scale"],
    }


# The records a creature reference names: a creature of its own, or a leveled creature list whose entry the rule
# of leveled.py picks (runtime step 15).
CREATURE_RECORD_TYPES = ("CREA", "LEVC")


def creature_document(raw: dict) -> dict:
    """A reference to a CREA or a LEVC record: one of the creatures of the cell (runtime step 15).

    Like a person an actor is not geometry, so it stands in a list of its own next to the placed references.
    The list carries no model: a CREA record holds its own, and a LEVC reference names a list whose entry the
    rule of leveled.py turns into one creature (and into that creature's model)."""
    return npc_document(raw)


def extract_cell(
    esm_path: Path,
    grid_x: int,
    grid_y: int,
    object_index: dict | None = None,
    land_textures: dict[int, str] | None = None,
) -> dict:
    esm_path = Path(esm_path)
    index = object_index if object_index is not None else build_object_index(esm_path)
    if land_textures is None:
        land_textures = build_land_texture_index(esm_path)
    found = find_exterior_cell(esm_path, grid_x, grid_y)
    if found is None:
        raise ExtractError(f"exterior cell ({grid_x}, {grid_y}) not found in {esm_path.name}")
    land = find_land_for_grid(esm_path, grid_x, grid_y)
    lights = build_light_index(esm_path)
    return cell_document(esm_path.name, (grid_x, grid_y), found, land, index, land_textures, lights)


def cell_document(esm_name: str, grid, found, land, index: dict, land_textures: dict, lights: dict,
                  interior: dict | None = None) -> dict:
    """grid is a pair, or None for an interior; interior is the environment of an interior cell."""
    cell_name, raw_refs = found
    refs = []
    for raw in raw_refs:
        record_type, model = index.get(raw["base_id"].lower(), ("", ""))
        ref = {
            "id": raw["id"],
            "base_id": raw["base_id"],
            "record_type": record_type,
            "model_path": model,
            "pos": raw["pos"],
            "rot": {axis: math.degrees(raw["rot"][axis]) for axis in ("x", "y", "z")},
            "scale": raw["scale"],
        }
        light = lights.get(raw["base_id"].lower()) if record_type == "LIGH" else None
        if light is not None:
            ref["light"] = light_document(light)
        door = door_document(raw)
        if door is not None:
            ref["door"] = door
        refs.append(ref)
    # The people of the cell, next to the placed references: a NPC_ reference is an actor, not geometry. The
    # creatures of the cell come the same way (runtime step 15): a CREA reference names a creature and a LEVC
    # reference a leveled list of them.
    npcs = [npc_document(raw) for raw in raw_refs if index.get(raw["base_id"].lower(), ("", ""))[0] == "NPC_"]
    creatures = [creature_document(raw) for raw in raw_refs
                 if index.get(raw["base_id"].lower(), ("", ""))[0] in CREATURE_RECORD_TYPES]
    return {
        "format_version": FORMAT_VERSION,
        "source_esms": [esm_name],
        "cell_name": cell_name,
        "grid": None if grid is None else {"x": grid[0], "y": grid[1]},
        "interior": interior,
        "refs": refs,
        "npcs": npcs,
        "creatures": creatures,
        "land": None if land is None else _land_document(land, land_textures),
    }


def extract_exterior(esm_path: Path, grids=None):
    """Cell documents of the exterior in one pass over the ESM, sorted by grid; grids=None is every cell."""
    esm_path = Path(esm_path)
    scan = scan_exterior(esm_path, None if grids is None else {tuple(g) for g in grids})
    for grid in sorted(scan.cells):
        raw_land = scan.lands.get(grid)
        land = None if raw_land is None else parse_land_record(raw_land)
        yield cell_document(esm_path.name, grid, scan.cells[grid], land,
                            scan.index, scan.land_textures, scan.lights)


def extract_interiors(esm_path: Path, names=None):
    """Interior cell documents in one pass over the ESM, sorted by name; names=None is every interior."""
    esm_path = Path(esm_path)
    scan = scan_interiors(esm_path, None if names is None else set(names))
    for name in sorted(scan.cells):
        raw = scan.cells[name]
        found = get_cell_name_and_refs(raw)
        environment = dict(name=found[0], **parse_interior_environment(raw))
        yield cell_document(esm_path.name, None, found, None, scan.index, {}, scan.lights, environment)


def write_cell(doc: dict, cells_dir: Path) -> Path:
    cells_dir = Path(cells_dir)
    cells_dir.mkdir(parents=True, exist_ok=True)
    if doc["interior"] is not None:
        out = cells_dir / interior_file_name(doc["interior"]["name"])
        out.parent.mkdir(parents=True, exist_ok=True)
    else:
        out = cells_dir / cell_file_name(doc["grid"]["x"], doc["grid"]["y"])
    with open(out, "w", encoding="utf-8") as f:
        json.dump(doc, f, ensure_ascii=False)
    return out


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Extract one exterior cell to cell cache v3")
    parser.add_argument("--grid", nargs=2, type=int, required=True, metavar=("X", "Y"))
    args = parser.parse_args(argv)
    paths = load_paths()
    esm = require_data_dir(paths) / "Morrowind.esm"
    doc = extract_cell(esm, args.grid[0], args.grid[1])
    out = write_cell(doc, paths.cells_dir)
    print(f"Wrote {len(doc['refs'])} refs to {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
