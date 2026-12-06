#!/usr/bin/env python3
"""Scene pipeline: Data Files -> cell cache -> GLB and PNG (the runtime builds the world from the cache).

Usage (from repo root):
  venv/Scripts/python.exe tools/pipeline.py build --scene seyda_neen
  venv/Scripts/python.exe tools/pipeline.py <extract|convert|verify>
"""
from __future__ import annotations

import argparse
import json
import os
import subprocess
from collections import Counter
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / "tes3tool"))

from convert_meshes import convert_models, converted_glb, load_sidecar, sidecar_path  # noqa: E402
from datafiles import DataFiles  # noqa: E402
from extract_cell import (  # noqa: E402
    FORMAT_VERSION,
    ExtractError,
    extract_exterior,
    extract_interiors,
    write_cell,
)
from paths import ConfigError, ProjectPaths, load_paths, require_blender, require_data_dir  # noqa: E402
from materials import texture_names  # noqa: E402
from scene import (  # noqa: E402
    ALL_EXTERIOR,
    SCENE_FORMAT_VERSION,
    SceneError,
    allowed_textures,
    cell_file_name,
    interior_file_name,
    load_scene,
    model_key,
    scene_models,
    skip_reason,
    skip_set,
    write_scene_description,
)
from terrain import open_sides, terrain_glb_path, terrain_key, write_terrain  # noqa: E402
from textures import convert_textures  # noqa: E402


class PipelineError(Exception):
    pass


def door_targets(doc: dict) -> list[tuple[str, dict]]:
    """(target interior name, door) of the doors of a cell document that lead into an interior, in file order.
    Markers (Marker_*.nif: the prison, divine and temple markers) are DOOR records the player never walks through:
    their destination may lie outside the rooms, so they are no entry."""
    return [(ref["door"]["cell"], ref["door"]) for ref in doc.get("refs", [])
            if ref.get("door") and ref["door"].get("cell") and not _is_marker(ref.get("model_path", ""))]


def _is_marker(model_path: str) -> bool:
    return model_path.replace("\\", "/").rsplit("/", 1)[-1].lower().startswith("marker_")


def interior_entries(doors: list[tuple[str, dict]], interior_names: list[str]) -> dict[str, dict | None]:
    """Entry point of each interior: pos and rot of the first door leading into it, or None (spec 3.2 of step 5)."""
    entries: dict[str, dict | None] = {name.lower(): None for name in interior_names}
    for cell, door in doors:
        key = cell.lower()
        if key in entries and entries[key] is None:
            entries[key] = {"pos": door["pos"], "rot": door["rot"]}
    return entries


def _write_json(path: Path, data) -> Path:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data, indent=1), encoding="utf-8")
    return path


def scene_cells(scene: dict, paths: ProjectPaths) -> list[list[int]]:
    if scene["cells"] != ALL_EXTERIOR:
        return [list(cell) for cell in scene["cells"]]
    return scene_description_of(scene, paths)["cells"]


def scene_description_of(scene: dict, paths: ProjectPaths) -> dict:
    described = paths.cache_dir / "scenes" / f"{scene['name']}.json"
    if not described.is_file():
        raise PipelineError(f"scene description {described} not found: run extract first")
    doc = json.loads(described.read_text(encoding="utf-8"))
    if doc.get("format_version") != SCENE_FORMAT_VERSION:
        raise PipelineError(f"scene description {described} has an old format: run pipeline.py extract")
    return doc


def _read_cell(path: Path) -> dict:
    if not path.is_file():
        raise PipelineError(f"cell cache {path} not found: run extract first")
    doc = json.loads(path.read_text(encoding="utf-8"))
    if doc.get("format_version") != FORMAT_VERSION:
        raise PipelineError(f"cell cache {path} has an old format: run extract")
    return doc


def iter_cells(scene: dict, paths: ProjectPaths):
    """Cell documents of the island, then of the interiors listed in the scene description."""
    for grid_x, grid_y in scene_cells(scene, paths):
        yield _read_cell(paths.cells_dir / cell_file_name(grid_x, grid_y))
    if scene.get("interiors"):
        for entry in scene_description_of(scene, paths)["index"]["interiors"]:
            yield _read_cell(paths.cells_dir / entry["file"])


def load_cells(scene: dict, paths: ProjectPaths) -> list[dict]:
    return list(iter_cells(scene, paths))


def load_sidecars(scene: dict, paths: ProjectPaths, keys, land_cells) -> dict[str, dict]:
    """Material descriptions of every converted model and terrain of the scene, by mesh key."""
    sidecars = {}
    for key in keys:
        glb = converted_glb(paths, key)
        if glb is not None:
            sidecars[key] = load_sidecar(glb)
    for grid_x, grid_y in land_cells:
        glb = terrain_glb_path(paths, grid_x, grid_y)
        if glb.is_file() and sidecar_path(glb).is_file():
            sidecars[terrain_key(grid_x, grid_y)] = load_sidecar(glb)
    return sidecars


def stage_extract(scene: dict, paths: ProjectPaths) -> dict:
    esm = require_data_dir(paths) / "Morrowind.esm"
    grids = None if scene["cells"] == ALL_EXTERIOR else [tuple(c) for c in scene["cells"]]
    skip = skip_set(scene)
    reasons: Counter = Counter()
    models: set[str] = set()
    written: list[list[int]] = []
    refs = lights = doors = 0
    exterior_names: dict[str, list[int]] = {}

    def account(doc: dict) -> None:
        nonlocal refs, lights, doors
        write_cell(doc, paths.cells_dir)
        refs += len(doc["refs"])
        lights += sum("light" in ref for ref in doc["refs"])
        doors += sum("door" in ref for ref in doc["refs"])
        reasons.update(skip_reason(ref, skip) for ref in doc["refs"])
        models.update(scene_models([doc], skip))

    entry_doors: list[tuple[str, dict]] = []  # island cells by grid, then interiors by name
    for doc in extract_exterior(esm, grids):
        account(doc)
        entry_doors.extend(door_targets(doc))
        grid = [doc["grid"]["x"], doc["grid"]["y"]]
        written.append(grid)
        name = doc["cell_name"]
        if name and (name not in exterior_names or grid < exterior_names[name]):
            exterior_names[name] = grid  # the first grid by sort order
    if grids is not None:
        missing = sorted(set(grids) - {tuple(g) for g in written})
        if missing:
            raise ExtractError(f"exterior cells not found in {esm.name}: {missing}")
    wanted = scene.get("interiors", [])
    names = None if wanted == "all" else set(wanted)
    interiors = []
    for doc in extract_interiors(esm, names):
        account(doc)
        entry_doors.extend(door_targets(doc))
        name = doc["interior"]["name"]
        interiors.append({"name": name, "file": interior_file_name(name), "entry": None})
    if names is not None:
        missing_interiors = sorted(names - {entry["name"] for entry in interiors})
        if missing_interiors:
            raise ExtractError(f"interior cells not found in {esm.name}: {missing_interiors}")
    entries = interior_entries(entry_doors, [i["name"] for i in interiors])
    for i in interiors:
        i["entry"] = entries[i["name"].lower()]
    index = {
        "interiors": interiors,
        "exterior_names": [{"name": name, "grid": grid} for name, grid in sorted(exterior_names.items())],
    }
    scene_file = write_scene_description(dict(scene, cells=written), paths.cache_dir, index)
    placed = reasons.pop(None, 0)
    report = {
        "cells": written,
        "interiors": len(interiors),
        "refs": refs,
        "lights": lights,
        "doors": doors,
        "models": len(models),
        "placed": placed,
        "scene_description": str(scene_file),
        # why references are left out of the scene, by reason
        "skipped": dict(reasons),
    }
    _write_json(paths.reports_dir / "extract.json", report)
    return report


def stage_convert(scene: dict, paths: ProjectPaths, runner=subprocess.run) -> dict:
    require_data_dir(paths)
    require_blender(paths)
    skip = skip_set(scene)
    model_keys: set[str] = set()
    land_cells: list[list[int]] = []
    for doc in iter_cells(scene, paths):
        model_keys.update(scene_models([doc], skip))
        if doc.get("land"):
            land_cells.append([doc["grid"]["x"], doc["grid"]["y"]])
    keys = sorted(model_keys)
    datafiles = DataFiles(paths.data_dir)
    report = convert_models(keys, datafiles, paths, runner)
    report["terrain"] = []
    report["terrain_written"] = 0
    for doc in iter_cells(scene, paths):
        if doc.get("land"):
            grid_x, grid_y = doc["grid"]["x"], doc["grid"]["y"]
            # where no land continues the cell, it slopes down into the sea
            sides = open_sides(land_cells, grid_x, grid_y)
            report["terrain_written"] += int(write_terrain(doc, paths, sides))
            report["terrain"].append(terrain_key(grid_x, grid_y))
    sidecars = load_sidecars(scene, paths, keys, land_cells)
    report["textures"] = convert_textures(texture_names(sidecars), datafiles, paths)
    report_file = _write_json(paths.reports_dir / "convert.json", report)
    allowed = {model_key(model) for model in scene["allowed_missing_models"]}
    bad = sorted(key for key in report["missing"] + list(report["failed"]) if key not in allowed)
    if bad:
        raise PipelineError("models not converted: " + ", ".join(bad) + f"; see {report_file}")
    tolerated = allowed_textures(scene)
    bad_textures = sorted(
        key for key in report["textures"]["missing"] + list(report["textures"]["failed"]) if key not in tolerated
    )
    if bad_textures:
        raise PipelineError("textures not converted: " + ", ".join(bad_textures) + f"; see {report_file}")
    return report


def stage_verify(paths: ProjectPaths, runner=subprocess.run) -> None:
    # A missing cell cache, scene description or converted model is a failure here, not a skipped check.
    env = dict(os.environ, MW_ARTIFACTS_REQUIRED="1")
    completed = runner([sys.executable, "-m", "pytest", "-m", "artifacts", "-q"], cwd=str(paths.repo), env=env)
    if completed.returncode != 0:
        raise PipelineError("artifact checks failed")


def _summary(value):
    """Counts instead of long lists; a report inside a report is summarised the same way."""
    if isinstance(value, dict) and value and all(isinstance(v, (list, dict)) for v in value.values()):
        return {k: len(v) for k, v in value.items()}
    if isinstance(value, (list, dict)):
        return len(value)
    return value


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Morrowind scene pipeline")
    parser.add_argument("command", choices=["extract", "convert", "verify", "build"])
    parser.add_argument("--scene", default="seyda_neen")
    args = parser.parse_args(argv)
    try:
        paths = load_paths()
        scene = load_scene(paths.repo, args.scene)
        stages = {
            "extract": lambda: stage_extract(scene, paths),
            "convert": lambda: stage_convert(scene, paths),
            "verify": lambda: stage_verify(paths),
        }
        full = ["extract", "convert", "verify"]
        order = full if args.command == "build" else [args.command]
        for name in order:
            print(f"[{name}] started", flush=True)
            result = stages[name]()
            if result is not None:
                summary = {k: _summary(v) for k, v in result.items() if k != "errors"}
                print(f"[{name}] {summary}", flush=True)
        return 0
    except (PipelineError, SceneError, ConfigError, ExtractError) as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
