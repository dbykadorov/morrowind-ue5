"""The collision box of an actor (runtime step 15): the box OpenMW gives a creature or a NPC to collide with.

Reference: OpenMW 0.48 `apps/openmw/mwphysics/actor.cpp` and `components/nifbullet/bulletnifloader.cpp`, both
vendored in the main checkout at `../02-morrowind-ue5/vendor/OpenMW-src/` (this worktree's `vendor/` holds only
an empty `libs/`, so the path is written out here rather than assumed).

What the vendored sources say:

* `bulletnifloader.cpp:199-213` - `BulletNifLoader::load` walks the root nodes and asks `findBoundingBox` for
  each of them. At the first root that answers yes it makes `mCollisionShape` a `btCompoundShape` holding one
  `btBoxShape` of `mShape->mCollisionBox.mExtents` at `mShape->mCollisionBox.mCenter`, and returns: a mesh with
  such a box gets no triangle-mesh collision at all.
* `bulletnifloader.cpp:262-286` - `findBoundingBox(node)` walks the tree depth first (a node, then the children
  of an NiNode in link order). For a node with `hasBounds` it switches over the type of its `NiBoundingVolume`
  and for `BOX_BV` stores

      mShape->mCollisionBox.mExtents = node.bounds.box.extents;
      mShape->mCollisionBox.mCenter  = node.bounds.box.center;

  - the centre and the half sizes the file stores, with no transform applied: neither the translation nor the
  scale of the node, and none of its parents (`getWorldTransform` at line 26 is used for the triangle meshes of
  `handleNode`, never here), and the three axes of the box are not used either. A later `BOX_BV` node overwrites
  what an earlier one stored. Then, still inside `if (node.hasBounds)`, `if (node.hasBBoxCollision()) return
  true;` - the walk stops at a node that carries that flag, and the box it stops with is the last `BOX_BV` it
  read, which need not be the flagged node's own (a flagged node with a `NiSphereBV` stops the walk with the box
  of an earlier node, after logging "Unsupported NiBoundingVolume type").
* When no root answers yes the loader builds the collision shape from the meshes (lines 216-253), but
  `mCollisionBox` keeps whatever the walk stored, and `actor.cpp` reads it all the same.
* `actor.cpp:26` - the collider of an actor is that box: `mMeshTranslation` is `mCollisionBox.mCenter` and
  `mOriginalHalfExtents` its `mExtents`; when those half extents are all zero and the actor is not a NPC they
  are read from the bounds of the mesh's collision shape and the centre moves to (0, 0, half z) (lines 34-48);
  when the centre has no x and no y offset and the half extents x and y differ by less than 2.2 the shape
  follows the `CollisionShapeType` setting, otherwise the actor gets a rotating box (lines 61-88).

What is still an assumption:

* the bit `hasBBoxCollision()` tests. Its definition is in `components/nif/node.hpp`, which is not vendored;
  the vendored `bulletnifloader.cpp` only calls it. Taken here as 0x0100, the "has BBox collision" bit of the
  NiAVObject flags in the NetImmerse format the rest of that flag word follows (0x0200 bounding sphere, 0x0400
  bounding box). Measured over the 51 creature models and the NPC skeletons of Morrowind.esm it makes no
  difference to the box: every one of them stores exactly one NiBoxBV, on a node whose flags are 0x0002 or
  0x0004, so the walk never stops and the box it leaves in `mCollisionBox` is that one box either way. What the
  flag does decide, in OpenMW, is whether the mesh also gets a triangle-mesh collision shape - with the bit
  clear none of those meshes does.
* the default of `CollisionShapeType`: the vendored `settings-default.cfg` has
  `actor collision shape type = 0`, i.e. `Aabb`, the first value of the order `actor.cpp` switches over them.

Morrowind units and axes throughout (a NIF unit is a centimetre of Morrowind, 1/1.42875 of a UE cm). The box is
in the space of the shape, as the file stores it: since no node transform is applied, a mesh that hangs its box
node somewhere else still gets the box the NiBoxBV carries.
"""
from __future__ import annotations

import argparse
import json
import statistics
import struct
import sys
from pathlib import Path

import coords
import creature_survey as cs
from datafiles import DataFiles

REPORT_JSON = Path("runtime/cache/reports/actor_boxes.json")
REPORT_MD = Path("runtime/cache/reports/actor_boxes.md")
DEFAULT_ESM = "Morrowind.esm"

# actor.cpp:62 - how close the half extents x and y must be for the shape to follow the setting.
SHAPE_XY_TOLERANCE = 2.2
# DetourNavigator::CollisionShapeType, in the order actor.cpp switches over them.
SHAPE_AABB = "aabb"
SHAPE_ROTATING_BOX = "rotating_box"
SHAPE_CYLINDER = "cylinder"
COLLISION_SHAPES = (SHAPE_AABB, SHAPE_ROTATING_BOX, SHAPE_CYLINDER)
# settings-default.cfg: "actor collision shape type = 0".
DEFAULT_COLLISION_SHAPE_TYPE = SHAPE_AABB
# The NiAVObject flag bulletnifloader.cpp:282 reads as node.hasBBoxCollision(); see the docstring.
BBOX_COLLISION_FLAG = 0x0100
# How close to the actor's feet the bottom of the box has to sit to count as "on the ground" (Morrowind units).
MIN_Z_TOLERANCE = 0.1

# Where the box came from: the NiBoxBV of a node that stopped the walk, the NiBoxBV the walk left behind
# without stopping, the bounds of the mesh (the fallback of actor.cpp:34-48), or nothing at all.
SOURCE_BOX = "nibv"
SOURCE_BOX_UNFLAGGED = "nibv_unflagged"
SOURCE_MESH = "mesh_bounds"
SOURCE_NONE = "none"


class BoxError(Exception):
    """A fact actor_box could not read."""


# --------------------------------------------------------------------------- the box of a NIF


def box_bound(blocks: list, index: int, record: dict, volume: dict, roots=()) -> dict:
    """One NiBoxBV as bulletnifloader.cpp stores it: the numbers of the file, no transform applied."""
    parent = -1
    for other, block in enumerate(blocks):
        if other != index and block["record"] and index in (block["record"].get("children") or ()):
            parent = other
            break
    return {
        "block": index,
        "node": record["name"],
        "flags": int(record.get("flags", 0)),
        "bbox_collision": bool(int(record.get("flags", 0)) & BBOX_COLLISION_FLAG),
        "parent": blocks[parent]["record"]["name"] if parent >= 0 and blocks[parent]["record"] else "",
        "parent_is_root": parent in set(roots),
        # The centre and the half sizes of the collider: exactly what the file stores.
        "center": [float(c) for c in volume["center"]],
        "half": [float(e) for e in volume["extents"]],
        "axes": [float(a) for a in volume["axes"]],
        # Where the node hangs and how big it is: bulletnifloader.cpp ignores both here; kept to report it.
        "node_translation": [float(c) for c in record["translation"]],
        "node_scale": float(record["scale"]),
    }


def box_bounds(scan: dict) -> list:
    """Every NiBoxBV of a NIF, in file order."""
    blocks = scan["blocks"]
    found = []
    for index, block in enumerate(blocks):
        record = block["record"]
        if record is None:
            continue
        volume = record.get("bounding_volume")
        if volume and volume["type"] == "box":
            found.append(box_bound(blocks, index, record, volume, scan["roots"]))
    return found


def find_bounding_box(scan: dict) -> dict:
    """bulletnifloader.cpp:199-213 and 262-286: the walk that fills `mCollisionBox`.

    Roots in the order of the root table, each walked depth first over the children links. A `BOX_BV` stores
    its centre and extents into the running box; a node that has a bounding volume and carries the BBox
    collision flag ends the whole search. Returns the box the walk ended with (the last one it saw when it
    never stopped, which is still what `actor.cpp` reads), and whether it stopped.
    """
    blocks = scan["blocks"]
    seen = set()
    last = None
    stopped = None
    for root in scan["roots"]:
        if not 0 <= root < len(blocks):
            continue
        stack = [root]
        while stack:
            index = stack.pop()
            if index in seen:
                continue
            seen.add(index)
            block = blocks[index]
            record = block["record"]
            if record is not None:
                volume = record.get("bounding_volume")
                if volume is not None:  # node.hasBounds
                    if volume["type"] == "box":
                        last = box_bound(blocks, index, record, volume, scan["roots"])
                    # else: OpenMW logs "Unsupported NiBoundingVolume type" and keeps the box it has.
                    if int(record.get("flags", 0)) & BBOX_COLLISION_FLAG:
                        stopped = last
                        break
            children = record.get("children") if record is not None else None
            if children:
                stack.extend(child for child in reversed(children) if child >= 0)
        if stopped is not None:
            break
    return {"box": stopped if stopped is not None else last,
            "walk_stopped": stopped is not None,
            "node": (stopped or last)["node"] if (stopped or last) else ""}


def mesh_bounds(scan: dict) -> dict:
    """The bounds of the mesh itself: the stand-in for the collision shape of actor.cpp:34-48.

    OpenMW takes the axis aligned box of `shape->mCollisionShape`, the shape it builds from the RootCollisionNode
    subgraphs of the mesh. No creature mesh has one, so OpenMW would leave the half extents at zero and log
    "Failed to calculate bounding box for actor"; the bind pose bounds of the drawn shapes are what this project
    can use instead, and `openmw_would` says what OpenMW itself does.

    The C++ side (MwActorBox.cpp through MwNifSkinnedPoints) takes the shapes a renderer would draw - visible,
    not named "Tri Shadow", reachable from a root - while this walk takes every geometry block of the file. No
    model of Morrowind.esm falls back here (all 51 creature meshes and the three skeletons carry a NiBoxBV), so
    the two never differ in practice.
    """
    blocks = scan["blocks"]
    nodes = cs._node_list(blocks)
    low = [None, None, None]
    high = [None, None, None]
    vertices = 0
    for index, block in enumerate(blocks):
        record = block["record"]
        if record is None or "skin" not in record:
            continue
        points = cs._shape_points(blocks, nodes, index, record)
        if points is None:
            continue
        vertices += len(points)
        for point in points:
            for axis in range(3):
                value = point[axis]
                if low[axis] is None or value < low[axis]:
                    low[axis] = value
                if high[axis] is None or value > high[axis]:
                    high[axis] = value
    if low[0] is None:
        return {"center": [0.0, 0.0, 0.0], "half": [0.0, 0.0, 0.0], "low": None, "high": None, "vertices": 0}
    half = [(high[axis] - low[axis]) / 2.0 for axis in range(3)]
    # actor.cpp:47 puts the fallback box at (0, 0, half z): it stands on the actor, not around its middle.
    return {"center": [0.0, 0.0, half[2]], "half": half,
            "low": [float(c) for c in low], "high": [float(c) for c in high], "vertices": vertices}


def pick_shape(center: list, half: list, configured: str = DEFAULT_COLLISION_SHAPE_TYPE) -> dict:
    """actor.cpp:61-88: which collider shape an actor gets, and whether it turns with the actor."""
    if configured not in COLLISION_SHAPES:
        raise BoxError(f"unknown collision shape {configured!r}")
    invariant_case = (center[0] == 0.0 and center[1] == 0.0
                      and abs(half[0] - half[1]) < SHAPE_XY_TOLERANCE)
    if invariant_case:
        return {"shape": configured, "rotationally_invariant": configured != SHAPE_ROTATING_BOX,
                "shape_rule": "setting"}
    return {"shape": SHAPE_ROTATING_BOX, "rotationally_invariant": False, "shape_rule": "forced"}


def to_ue(center: list, half: list) -> dict:
    """The box in Unreal: cm, and the axes of MwCoords (x, -y, z).

    A box aligned to the Morrowind axes stays aligned under that mirror, so its half sizes only change unit.
    """
    return {"center": [float(c) for c in coords.mw_to_ue_position(tuple(center))],
            "half": [abs(float(e)) * coords.UNITS_TO_CM for e in half]}


def actor_box(scan: dict, is_npc: bool = False, configured: str = DEFAULT_COLLISION_SHAPE_TYPE) -> dict:
    """The collision box of one model, as OpenMW would build it from it.

    `is_npc` is `Ptr::getClass().isNpc()`: only an actor that is not a NPC falls back to the mesh bounds.
    """
    found = find_bounding_box(scan)
    chosen = found["box"]
    boxes = box_bounds(scan)
    spheres = sum(1 for block in scan["blocks"]
                  if block["record"] and (block["record"].get("bounding_volume") or {}).get("type") == "sphere")
    collision_nodes = sum(1 for block in scan["blocks"] if block["type"] == "RootCollisionNode")
    bounds = mesh_bounds(scan)
    if chosen is None:
        # actor.cpp:34: the fallback is for a non NPC only, and it reads the collision shape, which these
        # meshes do not have.
        if is_npc or not bounds["vertices"]:
            center, half = [0.0, 0.0, 0.0], [0.0, 0.0, 0.0]
            source = SOURCE_NONE
            openmw_would = ("npc: no fallback, a zero box" if is_npc
                            else "no collision shape: a zero box and an error in the log")
        else:
            center, half = bounds["center"], bounds["half"]
            source = SOURCE_MESH
            openmw_would = "the bounds of its collision shape"
    else:
        center, half = chosen["center"], chosen["half"]
        source = SOURCE_BOX if found["walk_stopped"] else SOURCE_BOX_UNFLAGGED
        openmw_would = ("the NiBoxBV of the node that stopped the walk" if found["walk_stopped"]
                        else "the last NiBoxBV the walk saw, left in mCollisionBox")
    shape = pick_shape(center, half, configured)
    out = {
        "source": source,
        "node": chosen["node"] if chosen is not None else "",
        "center": center,
        "half": half,
        "size": [2.0 * abs(e) for e in half],
        # The bottom of the box: 0.0 is the ground the actor stands on.
        "min_z": center[2] - abs(half[2]),
        "stands_on_the_ground": abs(center[2] - abs(half[2])) <= MIN_Z_TOLERANCE,
        "box_nodes": len(boxes),
        "sphere_nodes": spheres,
        "root_collision_nodes": collision_nodes,
        "walk_stopped": found["walk_stopped"],
        "flags": chosen["flags"] if chosen is not None else None,
        "bbox_collision": chosen["bbox_collision"] if chosen is not None else None,
        "axes_identity": chosen is not None and all(
            abs(chosen["axes"][i] - (1.0 if i % 4 == 0 else 0.0)) < 1e-6 for i in range(9)),
        "node_translation": chosen["node_translation"] if chosen is not None else None,
        "node_scale": chosen["node_scale"] if chosen is not None else None,
        "parent": chosen["parent"] if chosen is not None else None,
        "parent_is_root": chosen["parent_is_root"] if chosen is not None else None,
        "mesh_bounds": bounds,
        "openmw_would": openmw_would,
        "is_npc": is_npc,
        "configured_shape": configured,
        "ue": to_ue(center, half),
    }
    out.update(shape)
    return out


def scaled_box(box: dict, scale) -> dict:
    """The box of a scaled actor: actor.cpp updateScale multiplies the half extents and the box offset by the
    actor scale (the reference XSCL, then the race scale), component by component."""
    factors = [float(scale)] * 3 if not isinstance(scale, (list, tuple)) else [float(c) for c in scale]
    center = [box["center"][axis] * factors[axis] for axis in range(3)]
    half = [box["half"][axis] * factors[axis] for axis in range(3)]
    return {"center": center, "half": half, "ue": to_ue(center, half)}


# --------------------------------------------------------------------------- over the game's models


def creature_models(data_dir: Path, esm_name: str = DEFAULT_ESM) -> list:
    """The mesh paths of every creature a cell reference of one ESM can reach (creature_survey)."""
    result = cs.survey(Path(data_dir), esm_name)
    return sorted(result["models"])


def model_box(files: DataFiles, model: str, is_npc: bool = False,
              configured: str = DEFAULT_COLLISION_SHAPE_TYPE) -> dict:
    """The collision box of one model path of the game files."""
    blob = files.read(model)
    if blob is None:
        return {"model": model, "error": "not found"}
    try:
        box = actor_box(cs.scan_nif(blob), is_npc, configured)
    except (cs.NifError, struct.error, IndexError, ValueError, KeyError) as error:
        # a mesh that will not be read is a fact, not a crash
        return {"model": model, "error": str(error)}
    box["model"] = model
    return box


def ground_counts(boxes: list) -> dict:
    """How many of a list of boxes stand on the actor's feet (min z within MIN_Z_TOLERANCE of 0)."""
    with_box = [box for box in boxes if "error" not in box
                and box["source"] in (SOURCE_BOX, SOURCE_BOX_UNFLAGGED)]
    return {
        "with_a_box": len(with_box),
        "on_the_ground": sum(1 for box in with_box if box["stands_on_the_ground"]),
        "in_the_ground": sum(1 for box in with_box if box["min_z"] < -MIN_Z_TOLERANCE),
        "above_the_ground": sum(1 for box in with_box if box["min_z"] > MIN_Z_TOLERANCE),
    }


def survey_boxes(data_dir: Path, models: list, is_npc: bool = False,
                 configured: str = DEFAULT_COLLISION_SHAPE_TYPE) -> dict:
    """The collision box of every model of a list."""
    files = DataFiles(Path(data_dir))
    boxes = [model_box(files, model, is_npc, configured) for model in models]
    ok = [box for box in boxes if "error" not in box]
    shapes = {}
    for box in ok:
        shapes[box["shape"]] = shapes.get(box["shape"], 0) + 1
    sources = {}
    for box in ok:
        sources[box["source"]] = sources.get(box["source"], 0) + 1
    with_box = [box for box in ok if box["source"] in (SOURCE_BOX, SOURCE_BOX_UNFLAGGED)]
    return {
        "esm": DEFAULT_ESM,
        "configured_shape": configured,
        "default_shape": DEFAULT_COLLISION_SHAPE_TYPE,
        "tolerance": SHAPE_XY_TOLERANCE,
        "bbox_collision_flag": BBOX_COLLISION_FLAG,
        "min_z_tolerance": MIN_Z_TOLERANCE,
        "models": boxes,
        "counts": {
            "models": len(boxes),
            "failed": sum(1 for box in boxes if "error" in box),
            "with_a_box_bound": sum(1 for box in ok if box["box_nodes"]),
            "with_exactly_one_box_bound": sum(1 for box in ok if box["box_nodes"] == 1),
            "with_a_sphere_bound": sum(1 for box in ok if box["sphere_nodes"]),
            "with_a_root_collision_node": sum(1 for box in ok if box["root_collision_nodes"]),
            "walk_stopped_at_the_flag": sources.get(SOURCE_BOX, 0),
            "walk_never_stopped": sources.get(SOURCE_BOX_UNFLAGGED, 0),
            "from_the_mesh_bounds": sources.get(SOURCE_MESH, 0),
            "with_no_box": sources.get(SOURCE_NONE, 0),
            "box_axes_identity": sum(1 for box in ok if box["axes_identity"]),
            "box_node_under_the_root": sum(1 for box in ok if box["parent_is_root"]),
            "box_node_scaled": sum(1 for box in ok if box["node_scale"] not in (None, 1.0)),
            "ground": ground_counts(boxes),
            "centre_off_x_or_y": sum(1 for box in ok if box["center"][0] != 0.0 or box["center"][1] != 0.0),
            "half_extents_x_y_within_tolerance": sum(
                1 for box in ok if abs(box["half"][0] - box["half"][1]) < SHAPE_XY_TOLERANCE),
            "shapes": shapes,
            "rotationally_invariant": sum(1 for box in ok if box["rotationally_invariant"]),
            "half_x_min": round(min((box["half"][0] for box in ok), default=0.0), 3),
            "half_x_max": round(max((box["half"][0] for box in ok), default=0.0), 3),
            "half_y_min": round(min((box["half"][1] for box in ok), default=0.0), 3),
            "half_y_max": round(max((box["half"][1] for box in ok), default=0.0), 3),
            "half_z_min": round(min((box["half"][2] for box in ok), default=0.0), 3),
            "half_z_median": round(statistics.median([box["half"][2] for box in ok]), 3) if ok else 0.0,
            "half_z_max": round(max((box["half"][2] for box in ok), default=0.0), 3),
            "min_z_min": round(min((box["min_z"] for box in with_box), default=0.0), 3),
            "min_z_max": round(max((box["min_z"] for box in with_box), default=0.0), 3),
        },
    }


# --------------------------------------------------------------------------- report


def _table(header: list, rows: list) -> list:
    lines = ["| " + " | ".join(header) + " |", "|" + "---|" * len(header)]
    lines += ["| " + " | ".join(str(cell) for cell in row) + " |" for row in rows]
    return lines


def render_markdown(result: dict) -> str:
    counts = result["counts"]
    ok = [box for box in result["models"] if "error" not in box]
    all_boxes = ok + [box for box in result.get("npc_models", []) if "error" not in box]
    all_ground = counts.get("ground_all") or ground_counts(all_boxes)
    with_box = [box for box in all_boxes if box["source"] in (SOURCE_BOX, SOURCE_BOX_UNFLAGGED)]
    tolerance = result["min_z_tolerance"]
    lines = [f"# The collision box of every actor model of {result['esm']} (runtime step 15)", "",
             "Made by `tools/tes3tool/actor_box.py` from `mwphysics/actor.cpp` and",
             "`components/nifbullet/bulletnifloader.cpp` of OpenMW 0.48 (vendored). Morrowind units (a NIF unit",
             "is a cm of Morrowind) and axes, in the space of the shape: the centre and the half sizes are the",
             f"numbers of the NiBoxBV, no node transform applied. `CollisionShapeType` is `{result['configured_shape']}`",
             f"(settings-default.cfg: `actor collision shape type = 0`), half extents x and y count as equal",
             f"within {result['tolerance']}, and the bottom of the box counts as on the ground within",
             f"{tolerance} units.", "",
             "## 1. Counts", ""]
    lines += _table(["fact", "value"], [
        ["models read", counts["models"]],
        ["models that failed to read", counts["failed"]],
        ["models with a NiBoxBV", counts["with_a_box_bound"]],
        ["models with exactly one NiBoxBV", counts["with_exactly_one_box_bound"]],
        ["models with a NiSphereBV", counts["with_a_sphere_bound"]],
        ["models with a RootCollisionNode", counts["with_a_root_collision_node"]],
        [f"walks stopped by the BBox collision flag ({result['bbox_collision_flag']:#06x})",
         counts["walk_stopped_at_the_flag"]],
        ["walks that never stopped (the box is the last NiBoxBV seen)", counts["walk_never_stopped"]],
        ["box from the mesh bounds (the fallback of actor.cpp:34-48)", counts["from_the_mesh_bounds"]],
        ["models with no box at all", counts["with_no_box"]],
        ["boxes whose stored axes are the identity", counts["box_axes_identity"]],
        ["box nodes hanging straight under the root", counts["box_node_under_the_root"]],
        ["box nodes with a scale of their own", counts["box_node_scaled"]],
        [f"boxes standing on the ground (min z within {tolerance} of 0): creatures / with the skeletons",
         f'{counts["ground"]["on_the_ground"]} / {all_ground["on_the_ground"]} of {all_ground["with_a_box"]}'],
        ["boxes whose bottom sits in the ground (min z < -tolerance): creatures / with the skeletons",
         f'{counts["ground"]["in_the_ground"]} / {all_ground["in_the_ground"]}'],
        ["boxes floating above the ground (min z > tolerance): creatures / with the skeletons",
         f'{counts["ground"]["above_the_ground"]} / {all_ground["above_the_ground"]}'],
        ["boxes whose centre is off x or y (a rotating box either way)", counts["centre_off_x_or_y"]],
        ["boxes whose half extents x and y agree within the tolerance", counts["half_extents_x_y_within_tolerance"]],
        ["collider shapes (with the setting above)", ", ".join(f"{k} {v}" for k, v in sorted(counts["shapes"].items()))],
        ["actors that do not turn their collider", counts["rotationally_invariant"]],
        ["half extent x (min / max)", f'{counts["half_x_min"]} / {counts["half_x_max"]}'],
        ["half extent y (min / max)", f'{counts["half_y_min"]} / {counts["half_y_max"]}'],
        ["half extent z (min / median / max)",
         f'{counts["half_z_min"]} / {counts["half_z_median"]} / {counts["half_z_max"]}'],
        ["bottom of the box, min z (min / max)", f'{counts["min_z_min"]} / {counts["min_z_max"]}'],
    ])
    off = [box for box in with_box if not box["stands_on_the_ground"]]
    lines += ["", f"## 2. The {len(off)} boxes that do not stand on the ground (min z outside +/-{tolerance})", ""]
    if off:
        lines += _table(["model", "source", "node", "centre z", "half z", "min z", "flags"],
                        [[box["model"], box["source"], box["node"],
                          f'{box["center"][2]:.3f}', f'{box["half"][2]:.3f}', f'{box["min_z"]:.3f}',
                          f'{box["flags"]:#06x}'] for box in off])
    else:
        lines += ["Every box of the models above has its bottom at the actor's feet."]
    lines += ["", "## 3. The box of every model", "",
              "`centre` and `half` are the numbers of the NiBoxBV `findBoundingBox` stores; `node` is the node it",
              "hangs on and `flags` the flags of that node; `node z` is where that node hangs, which the loader",
              "does not use for the box.", ""]
    lines += _table(["model", "source", "node", "centre x y z", "half x y z", "min z", "shape", "turns",
                     "UE half x y z (cm)", "node z", "flags"],
                    [[box["model"], box["source"], box["node"],
                      " ".join(f'{c:.1f}' for c in box["center"]),
                      " ".join(f'{h:.1f}' for h in box["half"]),
                      f'{box["min_z"]:.1f}',
                      box["shape"], "yes" if box["rotationally_invariant"] else "no",
                      " ".join(f'{h:.1f}' for h in box["ue"]["half"]),
                      "" if box["node_translation"] is None else f'{box["node_translation"][2]:.1f}',
                      "" if box["flags"] is None else f'{box["flags"]:#06x}']
                     for box in result["models"] + result.get("npc_models", []) if "error" not in box])
    failed = [box for box in result["models"] + result.get("npc_models", []) if "error" in box]
    if failed:
        lines += ["", "Models that could not be read:", ""]
        lines += _table(["model", "why"], [[box["model"], box["error"]] for box in failed])
    lines += ["", "## 4. What OpenMW does, and what was assumed", "",
              "- `bulletnifloader.cpp:262-286`: the first `BOX_BV` node of the walk stores its centre and its",
              "  extents into `mCollisionBox` as they are in the file; a later one overwrites them; the walk",
              "  returns at a node that has a bounding volume and `hasBBoxCollision()`. No transform is applied:",
              "  neither the node's own translation and scale nor its parents' (the `getWorldTransform` of line 26",
              "  is only used for the triangle meshes), and the three axes the box stores are not used either.",
              "- `bulletnifloader.cpp:199-213`: with such a box the mesh gets a `btCompoundShape` of one",
              "  `btBoxShape` and nothing else; without it the loader walks the meshes instead, but `mCollisionBox`",
              "  keeps the last box the search stored and `actor.cpp:26` reads it all the same.",
              f"- Assumed here: `hasBBoxCollision()` tests bit {result['bbox_collision_flag']:#06x} of the node flags",
              "  (`components/nif/node.hpp` is not vendored, only its caller is). Measured: every box node of",
              "  these 54 models carries 0x0002 or 0x0004, so the walk never stops and the box is the single",
              "  NiBoxBV of the file either way. What the bit decides in OpenMW is whether the mesh also gets a",
              "  triangle-mesh collision shape.",
              f"- `settings-default.cfg`: `actor collision shape type = 0`, i.e. `{DEFAULT_COLLISION_SHAPE_TYPE}`.",
              "- `actor.cpp:34-48`: only an actor that is not a NPC falls back to the bounds of the mesh's",
              "  collision shape, and that shape comes from RootCollisionNode subgraphs. No creature mesh has",
              "  one, so OpenMW would leave a zero box and log an error; the mesh bounds of the tool are what",
              "  this project can build instead.",
              "- `actor.cpp:61-88`: a box centred on x and y whose half extents x and y agree within 2.2 takes",
              "  the shape of the setting (and does not turn with the actor unless that shape is a rotating",
              "  box); every other box is a rotating box.",
              ""]
    return "\n".join(lines) + "\n"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--data", default=None, help="the Data Files folder (default config/paths.json)")
    parser.add_argument("--esm", default=DEFAULT_ESM, help="the ESM the creature models come from")
    parser.add_argument("--model", action="append", default=None, help="only these model paths")
    parser.add_argument("--npc", action="append", default=None,
                        help="model paths of a NPC skeleton instead of the three of bodies.py "
                             "(the fallback rule of actor.cpp differs)")
    parser.add_argument("--shape", default=DEFAULT_COLLISION_SHAPE_TYPE, choices=COLLISION_SHAPES,
                        help="the CollisionShapeType setting to assume")
    parser.add_argument("--out", default=str(REPORT_JSON))
    parser.add_argument("--markdown", default=str(REPORT_MD))
    parser.add_argument("--no-survey", action="store_true", help="do not read the ESM: only --model paths")
    args = parser.parse_args()

    if args.data:
        data_dir = Path(args.data)
    else:
        from paths import load_paths

        data_dir = load_paths().data_dir

    models = list(args.model or [])
    if not args.no_survey and not models:
        models = creature_models(data_dir, args.esm)
    from bodies import BASE_ANIM_FEMALE_MODEL, BASE_ANIM_KNA_MODEL, BASE_ANIM_MODEL

    npc_models = list(args.npc) if args.npc is not None else [
        BASE_ANIM_MODEL, BASE_ANIM_FEMALE_MODEL, BASE_ANIM_KNA_MODEL]
    result = survey_boxes(data_dir, models, False, args.shape)
    result["esm"] = args.esm
    result["npc_models"] = [model_box(DataFiles(data_dir), model, True, args.shape) for model in npc_models]
    result["counts"]["npc_models"] = len(result["npc_models"])
    result["counts"]["ground_all"] = ground_counts(result["models"] + result["npc_models"])

    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    with open(out, "w", encoding="utf-8") as f:
        json.dump(result, f, indent=1, sort_keys=True)
    markdown = render_markdown(result)
    md_path = Path(args.markdown)
    md_path.parent.mkdir(parents=True, exist_ok=True)
    md_path.write_text(markdown, encoding="utf-8")
    counts = result["counts"]
    print(f"actor_box esm={result['esm']} models={counts['models']} failed={counts['failed']} "
          f"boxes={counts['with_a_box_bound']} mesh_fallback={counts['from_the_mesh_bounds']} "
          f"none={counts['with_no_box']} "
          f"grounded={counts['ground_all']['on_the_ground']}/{counts['ground_all']['with_a_box']} "
          f"shapes={counts['shapes']} npc_models={counts['npc_models']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
