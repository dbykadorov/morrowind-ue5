"""Scene description and the rules for what becomes part of a scene."""
from __future__ import annotations

import hashlib
import json
import re
from pathlib import Path

# References of these types are actors or leveled lists, not static geometry.
ACTOR_TYPES = frozenset({"NPC_", "CREA", "LEVC", "LEVI", "BODY"})
# Types that get collision when walking is added.
COLLISION_TYPES = frozenset({"STAT", "DOOR", "ACTI", "CONT"})
# Editor-only helper meshes that the game never renders.
MARKER_PREFIXES = ("editormarker", "marker_")
REQUIRED_KEYS = ("name", "level_name", "cells", "player_start", "skip_models", "allowed_missing_models")


ALL_EXTERIOR = "all_exterior"


class SceneError(Exception):
    pass


def _check_cells(cells, path) -> None:
    if cells == ALL_EXTERIOR:
        return
    ok = isinstance(cells, list) and all(
        isinstance(c, list) and len(c) == 2 and all(isinstance(v, int) and not isinstance(v, bool) for v in c)
        for c in cells
    )
    if not ok:
        raise SceneError(f'{path}: cells must be a list of [x, y] pairs or "{ALL_EXTERIOR}"')


def _check_interiors(interiors, path) -> None:
    if interiors == "all":
        return
    if not (isinstance(interiors, list) and all(isinstance(n, str) for n in interiors)):
        raise SceneError(f'{path}: interiors must be a list of cell names or "all"')


def model_key(model_path: str) -> str:
    return model_path.replace("\\", "/").strip().lower()


def is_marker_model(model_path: str) -> bool:
    return model_key(model_path).rsplit("/", 1)[-1].startswith(MARKER_PREFIXES)


def skip_set(scene: dict) -> frozenset[str]:
    return frozenset(model_key(m) for m in scene["skip_models"])


def no_collision_models(scene: dict) -> frozenset[str]:
    return frozenset(model_key(m) for m in scene.get("no_collision_models", []))


def allowed_textures(scene: dict) -> frozenset[str]:
    """Keys of textures that may be missing without failing the build (optional scene key)."""
    from textures import texture_key

    return frozenset(texture_key(name) for name in scene.get("allowed_missing_textures", []))


def skip_reason(ref: dict, skip_models: frozenset[str] = frozenset()) -> str | None:
    """Why a reference is left out of the scene, or None when it is placed."""
    record_type = ref.get("record_type", "")
    if record_type == "":
        return "unknown_object"
    if record_type in ACTOR_TYPES:
        return "actor"
    model = ref.get("model_path", "")
    if record_type == "LIGH" and not model:
        return None  # a light without a mesh still lights the cell
    if not model:
        return "no_model"
    if is_marker_model(model):
        return "marker"
    if model_key(model) in skip_models:
        return "skip_list"
    return None


def has_collision(ref: dict, no_collision_models: frozenset[str] = frozenset()) -> bool:
    """Whether a placed reference collides when walking."""
    record_type = ref.get("record_type", "")
    if record_type not in COLLISION_TYPES:
        return False
    model = ref.get("model_path", "")
    if not model:
        return False
    if model_key(model) in no_collision_models:
        return False
    return True


def is_spawnable(ref: dict, skip_models: frozenset[str] = frozenset()) -> bool:
    return skip_reason(ref, skip_models) is None


def scene_models(cell_docs: list[dict], skip_models: frozenset[str] = frozenset()) -> list[str]:
    keys = {
        model_key(ref["model_path"])
        for doc in cell_docs
        for ref in doc["refs"]
        if is_spawnable(ref, skip_models) and ref["model_path"]
    }
    return sorted(keys)


def cell_file_name(grid_x: int, grid_y: int) -> str:
    return f"{grid_x}_{grid_y}.cell.json"


def interior_key(name: str) -> str:
    """File key of an interior: readable part plus a hash of the exact name, so names never collide."""
    readable = re.sub(r"[^a-z0-9]+", "_", name.lower()).strip("_")
    digest = hashlib.sha1(name.encode("utf-8")).hexdigest()[:8]
    return f"{readable}_{digest}"


def interior_file_name(name: str) -> str:
    return f"interior/{interior_key(name)}.cell.json"


def load_scene(repo: Path, name: str) -> dict:
    path = Path(repo) / "config" / "scenes" / f"{name}.json"
    if not path.is_file():
        raise SceneError(f"scene '{name}' not found: {path}")
    with open(path, encoding="utf-8") as f:
        scene = json.load(f)
    missing = [key for key in REQUIRED_KEYS if key not in scene]
    if missing:
        raise SceneError(f"{path}: missing keys: {', '.join(missing)}")
    _check_cells(scene["cells"], path)
    _check_interiors(scene.get("interiors", []), path)
    if "no_collision_models" in scene:
        val = scene["no_collision_models"]
        if not (isinstance(val, list) and all(isinstance(x, str) for x in val)):
            raise SceneError(f"{path}: no_collision_models must be a list of strings")
    return scene


SCENE_FORMAT_VERSION = 3


def scene_description(scene: dict, index: dict | None = None) -> dict:
    """What the game reads about a scene (cache/scenes/<name>.json)."""
    return {
        "format_version": SCENE_FORMAT_VERSION,
        "name": scene["name"],
        "cells": [list(cell) for cell in scene["cells"]],
        "player_start": dict(scene["player_start"]),
        "skip_models": sorted(model_key(m) for m in scene["skip_models"]),
        "no_collision_models": sorted(no_collision_models(scene)),
        "index": index if index is not None else {"interiors": [], "exterior_names": []},
    }


def write_scene_description(scene: dict, cache_dir: Path, index: dict | None = None) -> Path:
    out = Path(cache_dir) / "scenes" / f"{scene['name']}.json"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(scene_description(scene, index), indent=1), encoding="utf-8")
    return out
