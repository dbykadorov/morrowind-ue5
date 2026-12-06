"""Decides which material instance every mesh slot needs.

Input: the material descriptions written by the converter and the alpha statistics
of the converted textures. Output: a plan that the material stage turns into assets.
"""
from __future__ import annotations

from paths import ProjectPaths
from textures import texture_info, texture_key

# A blended material whose texture has at least this share of fully clear pixels is a
# cut-out (foliage, fences): it becomes masked. Blended foliage sorts badly and casts
# no shadows in Unreal.
CUTOUT_CLEAR_FRACTION = 0.05


def alpha_mode(record: dict, info: dict) -> str:
    if record["alpha"] == "test":
        return "mask"
    if record["alpha"] == "blend":
        alpha = info["alpha"]
        if alpha["clear"] >= CUTOUT_CLEAR_FRACTION:
            return "mask"
        if alpha["opaque"] >= 1.0:
            return "opaque"
        return "blend"
    return "opaque"


def instance_name(key: str, mode: str, vertex_colors: bool) -> str:
    return f"MI_{key.replace('/', '__')}_{mode}" + ("_vc" if vertex_colors else "")


def texture_names(sidecars: dict[str, dict]) -> list[str]:
    """Every texture the scene references, as named in the descriptions."""
    names = {record["texture"] for sidecar in sidecars.values() for record in sidecar["slots"].values()}
    names.discard("")
    return sorted(names)


def plan_materials(sidecars: dict[str, dict], paths: ProjectPaths) -> dict:
    instances: dict[str, dict] = {}
    assignments: dict[str, dict] = {}
    missing: set[str] = set()
    untextured = 0
    for mesh_key in sorted(sidecars):
        slots: dict[str, str | None] = {}
        for slot, record in sidecars[mesh_key]["slots"].items():
            if not record["texture"]:
                slots[slot] = None
                untextured += 1
                continue
            key = texture_key(record["texture"])
            info = texture_info(paths, key)
            if info is None:
                slots[slot] = None
                missing.add(key)
                continue
            mode = alpha_mode(record, info)
            name = instance_name(key, mode, record["vertex_colors"])
            instances[name] = {"texture": key, "mode": mode, "vertex_colors": record["vertex_colors"]}
            slots[slot] = name
        assignments[mesh_key] = slots
    return {
        "instances": instances,
        "assignments": assignments,
        "missing_textures": sorted(missing),
        "untextured_slots": untextured,
    }
