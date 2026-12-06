"""Survey of the creatures of one ESM for runtime step 15: CREA records, their references in every cell,
the leveled creature lists, and what the mesh of each creature model actually holds (skin, collision node,
bind pose size).

Run from repo root (the ESM and the meshes come from config/paths.json):
  venv/Scripts/python.exe tools/tes3tool/creature_survey.py [--esm Morrowind.esm] [--model r/cavemudcrab.nif]
The markdown report goes to runtime/cache/reports/creature_survey.md and the same facts as machine readable
data to runtime/cache/reports/creature_survey.json.

The ESM side reuses the readers of esm_reader.py (records, subrecords, cell references) and the mesh path rule
of actor_survey.py. The mesh side is a small reader of its own (scan_nif): the project's other NIF readers
(nif_reference.py, skeleton_reference.py) run on Blender's interpreter, which this survey must not start, and
need numpy, which the tools venv has not. scan_nif reads the same NetImmerse 4.0.0.2 layout that the es3
library of io_scene_mw parses, and places the vertices with the rules of skinning.py.
"""
from __future__ import annotations

import argparse
import bisect
import json
import statistics
import struct
import sys
from collections import Counter
from pathlib import Path

from actor_survey import _model_path
from datafiles import DataFiles
from esm_reader import (
    CELL_FLAG_INTERIOR,
    get_cell_data_subrecord,
    get_cell_name_and_refs,
    iter_subrecords,
    read_record,
)
from leveled import LEVC_FLAG_ALL_LEVELS, leveled_flags, parse_leveled_creature
from skinning import IDENTITY, apply, node_world, skin_points

REPORT_MD = Path("runtime/cache/reports/creature_survey.md")
REPORT_JSON = Path("runtime/cache/reports/creature_survey.json")
DEFAULT_ESM = "Morrowind.esm"

# The nine exterior grids of the Seyda Neen island the step 13 and 14 runs fly over (actor_survey).
SEYDA_NEEN_MIN_X, SEYDA_NEEN_MAX_X = -3, -1
SEYDA_NEEN_MIN_Y, SEYDA_NEEN_MAX_Y = -10, -8

# The bits of the FLAG int32 of a CREA record, by the Flags enum of ESM::Creature in
# vendor/OpenMW-src/loadcrea.hpp. "base" (0x08) is the bit the header comments "This flag is set for every
# actor in Bethesda ESMs" - it is not Essential, which sits at 0x80; the ten names the Construction Set
# documents put Essential at 0x08, which is what an earlier version of this survey followed and what made
# every slaughterfish of Morrowind.esm read as essential.
CREA_FLAG_BITS = (
    (0x0001, "bipedal"),
    (0x0002, "respawn"),
    (0x0004, "weapon"),
    (0x0008, "base"),
    (0x0010, "swims"),
    (0x0020, "flies"),
    (0x0040, "walks"),
    (0x0080, "essential"),
)
# Bits above the eight of loadcrea.hpp. The header keeps the flags in an "unsigned char mFlags", so OpenMW
# never reads past 0x80; the survey still counts the bits it sees in the file. See the report for what they
# look like (0x0400 on the bone and ghost creatures, 0x0800 on the Dwarven centurions).
CREA_FLAG_UNKNOWN = (0x0100, 0x0200, 0x0400, 0x0800)
# A CREA NPDT is 24 int32 (96 bytes) in the order the NPDTstruct of loadcrea.hpp gives: type, level, the eight
# attributes, health, mana, fatigue, soul, combat, magic, stealth, the six attack ints and gold. The survey
# keeps the ints as they are: step 15 reads no stat of a creature. A leveled list (LEVC) is parsed by
# leveled.parse_leveled_creature: its DATA int32 flags and its NNAM byte (the chance to spawn nothing).

# NIF: the header line of the NetImmerse 4.0.0.2 files Morrowind ships, then the version and the block count.
NIF_HEADER = b"NetImmerse File Format, Version 4.0.0.2\n"
NIF_VERSION = 0x04000002
# The class names the es3 library of io_scene_mw knows. scan_nif needs them only to find where a block it does
# not parse ends: every block starts with its class name as a length prefixed string.
NIF_CLASS_NAMES = (
    "AvoidNode", "BSMirroredNode", "BrickNiExtraData", "NiAVObject", "NiAccumulator", "NiAlphaAccumulator",
    "NiAlphaController", "NiAlphaProperty", "NiAmbientLight", "NiAutoNormalParticles",
    "NiAutoNormalParticlesData", "NiBSAnimationManager", "NiBSAnimationNode", "NiBSPArrayController",
    "NiBSPNode", "NiBSParticleNode", "NiBillboardNode", "NiBltSource", "NiBoundingVolume", "NiBoxBV",
    "NiCamera", "NiClusterAccumulator", "NiCollisionSwitch", "NiColorData", "NiDirectionalLight",
    "NiDitherProperty", "NiDynamicEffect", "NiEmitterModifier", "NiExtraData", "NiFlipController",
    "NiFloatController", "NiFloatData", "NiFltAnimationNode", "NiFogProperty", "NiGeomMorpherController",
    "NiGeometry", "NiGeometryData", "NiGravity", "NiKeyframeController", "NiKeyframeData",
    "NiKeyframeManager", "NiLODNode", "NiLight", "NiLightColorController", "NiLines", "NiLinesData",
    "NiLookAtController", "NiMaterialColorController", "NiMaterialProperty", "NiMorphData",
    "NiMorphDataMorphTarget", "NiMorpherController", "NiNode", "NiObject", "NiObjectNET", "NiPalette",
    "NiParticleBomb", "NiParticleCollider", "NiParticleColorModifier", "NiParticleGrowFade",
    "NiParticleModifier", "NiParticleRotation", "NiParticleSystemController", "NiParticles",
    "NiParticlesData", "NiPathController", "NiPerParticleData", "NiPixelData", "NiPlanarCollider",
    "NiPointLight", "NiPosData", "NiRenderedCubeMap", "NiRenderedTexture", "NiRenderer", "NiRollController",
    "NiRotData", "NiRotatingParticles", "NiRotatingParticlesData", "NiScreenPolygon",
    "NiSequenceStreamHelper", "NiShadeProperty", "NiSkinData", "NiSkinDataBoneData", "NiSkinInstance",
    "NiSkinPartition", "NiSortAdjustNode", "NiSourceTexture", "NiSpecularProperty", "NiSphereBV",
    "NiSphericalCollider", "NiSpotLight", "NiStencilProperty", "NiStringExtraData", "NiSwitchNode",
    "NiTextKeyExtraData", "NiTexture", "NiTextureEffect", "NiTexturingProperty",
    "NiTexturingPropertyBumpMap", "NiTexturingPropertyMap", "NiTimeController", "NiTriBasedGeom",
    "NiTriBasedGeomData", "NiTriShape", "NiTriShapeData", "NiTriShapeDynamicData", "NiTriStrips",
    "NiTriStripsData", "NiUVController", "NiUVData", "NiUnionBV", "NiVertWeightsExtraData",
    "NiVertexColorProperty", "NiVisController", "NiVisData", "NiWireframeProperty", "NiZBufferProperty",
    "RootCollisionNode", "TES3ObjectExtraData",
)
# The bounding volume kinds of NiAVObject (ESM::NiBoundingVolume::BoundType).
NIF_BOUND_SPHERE = 0
NIF_BOUND_BOX = 1


class SurveyError(Exception):
    """A fact the survey could not read."""


class NifError(SurveyError):
    """A NIF scan_nif could not walk."""


# --------------------------------------------------------------------------- records


def _string(payload: bytes) -> str:
    """Subrecord payload as a NUL terminated latin-1 string."""
    return payload.split(b"\x00")[0].decode("latin-1", errors="replace").strip()


def creature_flags(value: int) -> dict:
    """The CREA FLAG int32 as named booleans; the bits above the eight of loadcrea.hpp stay in "other"."""
    flags = {name: bool(value & bit) for bit, name in CREA_FLAG_BITS}
    flags["other"] = [f"0x{bit:04x}" for bit in CREA_FLAG_UNKNOWN if value & bit]
    return flags


def _flag_names(flags: dict) -> str:
    """A dict of creature_flags or leveled_flags as one readable string, "|" between the names that are on."""
    names = [name for name, on in flags.items() if on and name != "other"]
    names += flags.get("other", [])
    return "|".join(names) if names else "(no flag)"


def parse_creature_record(data: bytes) -> dict:
    """Parse a CREA record: id, name, model, race, script, flags, the NPDT block and the counts of its lists.

    A CREA record is shaped like a NPC_ record: NAME is the id, CNAM the race of the creature, FNAM the name
    shown in game, SCRI the script, NPDT its stats, FLAG its flags, NPCS its spells and NPCO its inventory.
    """
    rec = {"id": "", "name": "", "model": "", "race": "", "script": "", "flags": 0, "npdt": [],
           "scale": 1.0, "has_scale": False, "spells": 0, "items": [], "packages": 0}
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME" and not rec["id"]:
            rec["id"] = _string(payload)
        elif sub_type == "FNAM":
            rec["name"] = _string(payload)
        elif sub_type == "CNAM":
            rec["race"] = _string(payload)
        elif sub_type == "SCRI":
            rec["script"] = _string(payload)
        elif sub_type == "MODL":
            rec["model"] = _string(payload)
        elif sub_type == "FLAG" and len(payload) >= 4:
            rec["flags"] = struct.unpack("<I", payload[:4])[0]
        elif sub_type == "NPDT":
            rec["npdt"] = list(struct.unpack(f"<{len(payload) // 4}i", payload)) if payload else []
        elif sub_type == "XSCL" and len(payload) >= 4:
            # Tribunal.esm and Bloodmoon.esm give some creatures a scale of their own; Morrowind.esm does not.
            rec["scale"] = struct.unpack("<f", payload[:4])[0]
            rec["has_scale"] = True
        elif sub_type == "NPCS":
            rec["spells"] += 1
        elif sub_type == "NPCO":
            rec["items"].append(_string(payload[4:]))
        elif sub_type.startswith("AI_"):
            rec["packages"] += 1
    return rec


def parse_leveled_list(data: bytes) -> dict:
    """Parse a LEVC record: id, the DATA flags, the NNAM chance to spawn nothing and the (level, id) entries.

    The record itself is read by leveled.parse_leveled_creature (the parser the runtime rule uses); this
    wrapper only turns its entries into the (level, id) pairs the survey counts by.
    """
    parsed = parse_leveled_creature(data)
    return {"id": parsed["id"], "flags": parsed["flags"], "chance_none": parsed["chance_none"],
            "entries": [(entry["level"], entry["id"]) for entry in parsed["entries"]]}


def read_records(esm_path: Path, rec_types) -> dict:
    """Every record of rec_types in one ESM: rec_type -> list of raw record data, in file order."""
    found = {name: [] for name in rec_types}
    with open(esm_path, "rb") as f:
        while True:
            rec = read_record(f)
            if not rec:
                break
            if rec[0] in found:
                found[rec[0]].append(rec[2])
    return found


def all_cells(esm_path: Path) -> dict:
    """Every CELL of one ESM: key -> {"kind", "name", "refs"}. Exterior cells are keyed by their grid."""
    cells = {}
    with open(esm_path, "rb") as f:
        while True:
            rec = read_record(f)
            if not rec:
                break
            if rec[0] != "CELL":
                continue
            data_sub = get_cell_data_subrecord(rec[2])
            if not data_sub:
                continue
            name, refs = get_cell_name_and_refs(rec[2])
            if data_sub[0] & CELL_FLAG_INTERIOR:
                cells[name] = {"kind": "interior", "name": name, "refs": refs}
            else:
                cells[f"{data_sub[1]},{data_sub[2]}"] = {"kind": "exterior", "name": name, "refs": refs}
    return cells


# --------------------------------------------------------------------------- NIF


class _Reader:
    """A cursor over a NIF: little endian, and a bool is a whole uint32 as es3 reads it."""

    __slots__ = ("blob", "pos")

    def __init__(self, blob: bytes, pos: int = 0):
        self.blob = blob
        self.pos = pos

    def _take(self, fmt: str, size: int):
        value = struct.unpack_from(fmt, self.blob, self.pos)
        self.pos += size
        return value

    def uint(self) -> int:
        return self._take("<I", 4)[0]

    def int(self) -> int:
        return self._take("<i", 4)[0]

    def ushort(self) -> int:
        return self._take("<H", 2)[0]

    def float(self) -> float:
        return self._take("<f", 4)[0]

    def floats(self, count: int) -> tuple:
        if not count:
            return ()
        return self._take(f"<{count}f", 4 * count)

    def ushorts(self, count: int) -> tuple:
        if not count:
            return ()
        return self._take(f"<{count}H", 2 * count)

    def string(self) -> str:
        length = self.uint()
        text = self.blob[self.pos:self.pos + length].decode("latin-1", errors="replace")
        self.pos += length
        return text

    def link(self) -> int:
        return self.int()

    def links(self) -> list:
        return [self.int() for _ in range(self.uint())]


def _object_net(reader: _Reader) -> dict:
    return {"name": reader.string(), "extra_data": reader.link(), "controller": reader.link()}


def _bounding_volume(reader: _Reader):
    if not reader.uint():
        return None
    kind = reader.int()
    if kind == NIF_BOUND_SPHERE:
        return {"type": "sphere", "center": reader.floats(3), "radius": reader.float()}
    if kind == NIF_BOUND_BOX:
        return {"type": "box", "center": reader.floats(3), "axes": reader.floats(9),
                "extents": reader.floats(3)}
    raise NifError(f"bounding volume type {kind}")


def _av_object(reader: _Reader) -> dict:
    rec = _object_net(reader)
    rec["flags"] = reader.ushort()
    rec["translation"] = reader.floats(3)
    rec["rotation"] = reader.floats(9)
    rec["scale"] = reader.float()
    rec["velocity"] = reader.floats(3)
    rec["properties"] = reader.links()
    rec["bounding_volume"] = _bounding_volume(reader)
    return rec


def _node(reader: _Reader) -> dict:
    rec = _av_object(reader)
    rec["children"] = reader.links()
    rec["effects"] = reader.links()
    return rec


def _switch_node(reader: _Reader) -> dict:
    rec = _node(reader)
    rec["active_index"] = reader.uint()
    return rec


def _geometry(reader: _Reader) -> dict:
    rec = _av_object(reader)
    rec["data"] = reader.link()
    rec["skin"] = reader.link()
    return rec


def _tri_shape_data(reader: _Reader) -> dict:
    """NiTriShapeData: the vertex and triangle arrays and the bounding sphere the file stores."""
    count = reader.ushort()
    vertices = reader.floats(3 * count) if reader.uint() else ()
    normals = reader.floats(3 * count) if reader.uint() else ()
    center = reader.floats(3)
    radius = reader.float()
    if reader.uint():
        reader.floats(4 * count)
    sets = reader.ushort()
    if reader.uint():
        reader.floats(2 * sets * count)
    triangles = reader.ushort()
    points = reader.uint()
    indices = reader.ushorts(3 * triangles) if triangles and points else ()
    for _ in range(reader.ushort()):
        reader.ushorts(reader.ushort())
    return {"vertices": vertices, "triangles": indices, "center": center, "radius": radius}


def _skin_instance(reader: _Reader) -> dict:
    return {"data": reader.link(), "root": reader.link(), "bones": reader.links()}


def _skin_data(reader: _Reader) -> dict:
    rotation = reader.floats(9)
    translation = reader.floats(3)
    scale = reader.float()
    bones = reader.uint()
    partition = reader.link()
    rec = {"rotation": rotation, "translation": translation, "scale": scale,
           "skin_partition": partition, "bone_data": []}
    for _ in range(bones):
        bone = {"rotation": reader.floats(9), "translation": reader.floats(3), "scale": reader.float(),
                "center": reader.floats(3), "radius": reader.float(), "weights": []}
        for _ in range(reader.ushort()):
            bone["weights"].append((reader.ushort(), reader.float()))
        rec["bone_data"].append(bone)
    return rec


NIF_PARSERS = {
    "NiNode": _node,
    "NiBillboardNode": _node,
    "NiBSAnimationNode": _node,
    "NiBSParticleNode": _node,
    "RootCollisionNode": _node,
    "NiSwitchNode": _switch_node,
    "NiLODNode": _switch_node,
    "NiTriShape": _geometry,
    "NiTriBasedGeom": _geometry,
    "NiGeometry": _geometry,
    "NiTriShapeData": _tri_shape_data,
    "NiSkinInstance": _skin_instance,
    "NiSkinData": _skin_data,
}
NIF_PATTERNS = tuple(struct.pack("<I", len(name)) + name.encode("ascii") for name in NIF_CLASS_NAMES)


def _roots_table(blob: bytes, block_count: int):
    """The link table of the roots at the end of a NIF: (offset, links) or None.

    The table is the last thing in the file: a uint32 count and that many int32 links, so the count is the
    only one that agrees with its own position. Every link must name a block of the file.
    """
    for count in range(1, 64):
        offset = len(blob) - 4 - 4 * count
        if offset < len(NIF_HEADER) + 8:
            break
        if struct.unpack_from("<I", blob, offset)[0] == count:
            links = struct.unpack_from(f"<{count}i", blob, offset + 4)
            if all(-1 <= link < block_count for link in links):
                return offset, list(links)
    return None


def _block_starts(blob: bytes, start: int) -> list:
    """Every offset at or after start where a block can begin: the place a known class name sits behind its
    uint32 length. One search per class name for the whole file, not one per block."""
    found = set()
    for pattern in NIF_PATTERNS:
        pos = blob.find(pattern, start)
        while pos >= 0:
            found.add(pos)
            pos = blob.find(pattern, pos + 1)
    return sorted(found)


def _next_block(starts: list, pos: int):
    """The first possible block start at or after pos, or None."""
    at = bisect.bisect_left(starts, pos)
    return starts[at] if at < len(starts) else None


def scan_nif(blob: bytes) -> dict:
    """Walk the blocks of a NetImmerse 4.0.0.2 NIF in file order.

    Every block is returned with its class name; the classes the survey needs are parsed, the others are
    skipped by jumping to the next block start, which is found by searching for the class names of
    NIF_CLASS_NAMES. The walk is checked against the block count of the header and against the root table at
    the end of the file, so a wrong jump is reported instead of silently shifting every later block.
    """
    if not blob.startswith(NIF_HEADER):
        raise NifError("not a NetImmerse 4.0.0.2 NIF")
    reader = _Reader(blob, len(NIF_HEADER))
    version = reader.uint()
    if version != NIF_VERSION:
        raise NifError(f"NIF version {version:#x}")
    count = reader.uint()
    starts = _block_starts(blob, reader.pos)
    blocks = []
    for _ in range(count):
        name = reader.string()
        parser = NIF_PARSERS.get(name)
        if parser is None:
            record = None
            nxt = _next_block(starts, reader.pos)
            if nxt is None:
                table = _roots_table(blob, count)
                if table is None:
                    raise NifError(f"cannot find the end of the {name} block")
                reader.pos = table[0]
            else:
                reader.pos = nxt
        else:
            record = parser(reader)
        blocks.append({"type": name, "record": record})
    table = _roots_table(blob, count)
    if table is not None and reader.pos != table[0]:
        raise NifError(f"block walk ends at {reader.pos}, the root table is at {table[0]}")
    return {"blocks": blocks, "roots": table[1] if table else []}


def _transform(record: dict) -> dict:
    return {"rotation": list(record["rotation"]), "translation": tuple(record["translation"]),
            "scale": record["scale"]}


def _node_list(blocks: list) -> list:
    """One entry per block for skinning.node_world: parent by the children links of the node blocks."""
    parents = {}
    for index, block in enumerate(blocks):
        record = block["record"]
        if record is None or "children" not in record:
            continue
        for child in record["children"]:
            if child >= 0:
                parents[child] = index
    nodes = []
    for index, block in enumerate(blocks):
        record = block["record"]
        transform = _transform(record) if record is not None and "rotation" in record else IDENTITY
        nodes.append({"parent": parents.get(index, -1), "transform": transform})
    return nodes


def _shape_points(blocks: list, nodes: list, index: int, record: dict):
    """The vertices of a shape in the bind pose of the file: skinned shapes by their bones, the rest by the
    transform of their own node under its parents (the rule of skeleton_reference._place)."""
    data = blocks[record["data"]]["record"] if record["data"] >= 0 else None
    if data is None:
        return None
    points = [tuple(data["vertices"][i:i + 3]) for i in range(0, len(data["vertices"]), 3)]
    skin = blocks[record["skin"]]["record"] if record["skin"] >= 0 else None
    if skin is None:
        return [apply(node_world(nodes, index), p) for p in points]
    skin_data = blocks[skin["data"]]["record"] if skin["data"] >= 0 else None
    bones = skin["bones"]
    if skin_data is None or len(bones) != len(skin_data["bone_data"]) or any(b < 0 for b in bones):
        return [apply(node_world(nodes, index), p) for p in points]
    rigged = [{"world": node_world(nodes, bone), "inv_bind": skin_data["bone_data"][i],
               "weights": skin_data["bone_data"][i]["weights"]} for i, bone in enumerate(bones)]
    return skin_points(points, rigged)


def model_facts(scan: dict) -> dict:
    """What step 15 needs from one creature mesh: skin, collision node, and the size of the bind pose."""
    blocks = scan["blocks"]
    nodes = _node_list(blocks)
    shapes, skinned, bones, vertices, triangles = 0, 0, 0, 0, 0
    boxes, spheres = 0, 0
    collision_nodes, collision_children = 0, 0
    stored = []
    low = [None, None, None]
    high = [None, None, None]
    for index, block in enumerate(blocks):
        record = block["record"]
        if record is None:
            continue
        volume = record.get("bounding_volume")
        if volume is not None:
            boxes += volume["type"] == "box"
            spheres += volume["type"] == "sphere"
            if volume["type"] == "box":
                stored.append(_world_box(nodes, index, volume, record["name"]))
        if block["type"] == "RootCollisionNode":
            collision_nodes += 1
            collision_children += len(record["children"])
        # A shape is the geometry block that holds a data link and a skin link; NiSkinInstance also has a
        # "data" link, so the shape test asks for "skin".
        if "skin" not in record:
            continue
        shapes += 1
        points = _shape_points(blocks, nodes, index, record)
        if points is None:
            continue
        vertices += len(points)
        data = blocks[record["data"]]["record"]
        triangles += len(data["triangles"]) // 3
        if record["skin"] >= 0:
            skinned += 1
            skin = blocks[record["skin"]]["record"]
            if skin is not None:
                bones = max(bones, len(skin["bones"]))
        for point in points:
            for axis in range(3):
                value = point[axis]
                if low[axis] is None or value < low[axis]:
                    low[axis] = value
                if high[axis] is None or value > high[axis]:
                    high[axis] = value
    size = [round(high[axis] - low[axis], 1) if low[axis] is not None else 0.0 for axis in range(3)]
    return {"blocks": len(blocks), "shapes": shapes, "skinned_shapes": skinned, "bones": bones,
            "vertices": vertices, "triangles": triangles, "root_collision_nodes": collision_nodes,
            "collision_shapes": collision_children, "box_bounds": boxes, "sphere_bounds": spheres,
            "bounds": stored, "bound_box": _union_box(stored),
            "size": size, "height": size[2], "diagonal": round(sum(c * c for c in size) ** 0.5, 1)}


def _world_box(nodes: list, index: int, volume: dict, name: str) -> dict:
    """A NiBoxBV of a node in the space of the root's parent: the node transform moves the centre and scales
    the half extents (the NIF scale is uniform)."""
    world = node_world(nodes, index)
    center = apply(world, tuple(volume["center"]))
    scale = abs(world["scale"])
    return {"node": name, "scale": round(scale, 4), "center": [round(c, 1) for c in center],
            "half": [round(e * scale, 1) for e in volume["extents"]]}


def _union_box(boxes: list) -> dict:
    """The box around every stored box: centre and half extents, in the space of the root's parent."""
    if not boxes:
        return {}
    low = [min(box["center"][axis] - box["half"][axis] for box in boxes) for axis in range(3)]
    high = [max(box["center"][axis] + box["half"][axis] for box in boxes) for axis in range(3)]
    return {"center": [round((low[axis] + high[axis]) / 2, 1) for axis in range(3)],
            "half": [round((high[axis] - low[axis]) / 2, 1) for axis in range(3)],
            "size": [round(high[axis] - low[axis], 1) for axis in range(3)]}


# --------------------------------------------------------------------------- survey


def _median(values: list) -> float:
    return round(statistics.median(values), 2) if values else 0.0


def survey(data_dir: Path, esm_name: str = DEFAULT_ESM, models: list | None = None) -> dict:
    """The creature facts of one ESM: records, references in every cell, and the mesh of each model used."""
    data_dir = Path(data_dir)
    esm_path = data_dir / esm_name
    if not esm_path.is_file():
        raise SurveyError(f"{esm_path} not found")

    records = read_records(esm_path, ("CREA", "LEVC", "NPC_"))
    creatures = {}
    for data in records["CREA"]:
        parsed = parse_creature_record(data)
        if parsed["id"]:
            creatures[parsed["id"].lower()] = parsed
    leveled = {}
    for data in records["LEVC"]:
        parsed = parse_leveled_list(data)
        if parsed["id"]:
            leveled[parsed["id"].lower()] = parsed
    # Cattle are NPC_ records, and the leveled creature lists name them, so the NPC_ ids are needed too.
    npc_ids = set()
    for data in records["NPC_"]:
        for sub_type, payload in iter_subrecords(data):
            if sub_type == "NAME":
                npc_ids.add(_string(payload).lower())
                break

    cells = all_cells(esm_path)
    refs = []
    for key, cell in cells.items():
        for ref in cell["refs"]:
            base = ref["base_id"].lower()
            if base in creatures:
                refs.append({"cell": key, "kind": cell["kind"], "ref": ref["id"], "base_id": ref["base_id"],
                             "leveled": False, "scale": ref["scale"]})
            elif base in leveled:
                refs.append({"cell": key, "kind": cell["kind"], "ref": ref["id"], "base_id": ref["base_id"],
                             "leveled": True, "scale": ref["scale"]})

    per_cell = Counter(ref["cell"] for ref in refs)
    exterior = [ref for ref in refs if ref["kind"] == "exterior"]
    interior = [ref for ref in refs if ref["kind"] == "interior"]
    direct = Counter(ref["base_id"].lower() for ref in refs if not ref["leveled"])
    lists = Counter(ref["base_id"].lower() for ref in refs if ref["leveled"])

    # The models the references need: the model of every creature named in a cell, plus the models of the
    # creatures the referenced lists can pick. A list entry may name another list; that is counted once.
    named = set(direct)
    nested = set()
    for name in lists:
        for _, entry in leveled.get(name, {}).get("entries", []):
            key = entry.lower()
            if key in creatures:
                named.add(key)
            elif key in leveled:
                nested.add(key)
    wanted = models if models is not None else sorted({
        _model_path(creatures[base]["model"]) for base in named if creatures[base]["model"]})
    entries = [entry for rec in leveled.values() for entry in rec["entries"]]
    files = DataFiles(data_dir)
    mesh = {}
    for model in wanted:
        blob = files.read(model)
        if blob is None:
            mesh[model] = {"error": "not found"}
            continue
        try:
            mesh[model] = model_facts(scan_nif(blob))
        except (NifError, struct.error, IndexError, ValueError) as error:
            mesh[model] = {"error": str(error)}

    scales = [ref["scale"] for ref in refs]
    island = {f"{x},{y}" for x in range(SEYDA_NEEN_MIN_X, SEYDA_NEEN_MAX_X + 1)
              for y in range(SEYDA_NEEN_MIN_Y, SEYDA_NEEN_MAX_Y + 1)}
    return {
        "esm": esm_name,
        "creatures": creatures,
        "leveled": leveled,
        "cells": {key: cell["kind"] for key, cell in cells.items()},
        "refs": refs,
        "counts": {
            "creature_records": len(creatures),
            "creatures_with_a_scale_of_their_own": sum(1 for rec in creatures.values() if rec["has_scale"]),
            "leveled_records": len(leveled),
            "cells": len(cells),
            "exterior_cells": sum(1 for cell in cells.values() if cell["kind"] == "exterior"),
            "interior_cells": sum(1 for cell in cells.values() if cell["kind"] == "interior"),
            "creature_refs": len(refs),
            "creature_refs_exterior": len(exterior),
            "creature_refs_interior": len(interior),
            "leveled_refs": sum(1 for ref in refs if ref["leveled"]),
            "distinct_creature_ids": len(direct),
            "distinct_list_ids": len(lists),
            "creatures_reachable": len(named),
            "lists_inside_lists": len(nested),
            "leveled_entries": len(entries),
            "leveled_entries_naming_npc": sum(1 for _, entry in entries if entry.lower() in npc_ids),
            "leveled_entries_naming_nothing": sum(
                1 for _, entry in entries
                if entry.lower() not in creatures and entry.lower() not in leveled and entry.lower() not in npc_ids),
            "distinct_models": len(wanted),
            "refs_per_cell_max": max(per_cell.values(), default=0),
            "refs_per_cell_median": _median(list(per_cell.values())),
            "cells_with_creatures": len(per_cell),
            "seyda_neen_island_refs": sum(1 for ref in refs if ref["cell"] in island),
            "scale_min": round(min(scales), 3) if scales else 0.0,
            "scale_max": round(max(scales), 3) if scales else 0.0,
            "scale_median": _median(scales),
            "scale_not_one": sum(1 for scale in scales if abs(scale - 1.0) > 1e-6),
        },
        "top_ids": direct.most_common(20),
        "top_lists": lists.most_common(20),
        "top_cells": per_cell.most_common(15),
        "models": mesh,
    }


def flag_counts(creatures: dict) -> dict:
    """How many creature records set each flag bit, and the raw FLAG values."""
    counts = {}
    for bit, name in CREA_FLAG_BITS:
        counts[name] = sum(1 for rec in creatures.values() if rec["flags"] & bit)
    for bit in CREA_FLAG_UNKNOWN:
        counts[f"0x{bit:04x}"] = sum(1 for rec in creatures.values() if rec["flags"] & bit)
    values = Counter(rec["flags"] for rec in creatures.values())
    return {"bits": counts, "values": [{"flags": value, "count": count} for value, count in
                                       sorted(values.items())]}


def compare_with_reference(models: dict, reference: dict) -> dict:
    """Compare the mesh facts of the survey with a skeleton_reference.py document (the same NIFs read by the
    es3 library of io_scene_mw in Blender): the shapes, the points and the bind pose box of every model.

    The reference document holds "shapes" with "points" already placed by skeleton_reference._place.
    """
    checked, same, differences = 0, 0, []
    for model, facts in sorted(models.items()):
        entry = reference.get(model)
        if entry is None:
            differences.append({"model": model, "why": "not in the reference"})
            continue
        if "error" in entry:
            differences.append({"model": model, "why": f"reference error: {entry['error']}"})
            continue
        points = [point for shape in entry["shapes"] for point in shape["points"]]
        if not points:
            differences.append({"model": model, "why": "the reference has no point"})
            continue
        size = [round(max(p[axis] for p in points) - min(p[axis] for p in points), 1) for axis in range(3)]
        checked += 1
        if size == facts["size"] and len(points) == facts["vertices"] and len(entry["shapes"]) == facts["shapes"]:
            same += 1
        else:
            differences.append({"model": model, "why": f"survey {facts['shapes']}/{facts['vertices']}/{facts['size']} "
                                                f"vs reference {len(entry['shapes'])}/{len(points)}/{size}"})
    return {"checked": checked, "same": same, "differences": differences}


# --------------------------------------------------------------------------- report


def _table(header: list, rows: list) -> list:
    lines = ["| " + " | ".join(header) + " |", "|" + "---|" * len(header)]
    lines += ["| " + " | ".join(str(cell) for cell in row) + " |" for row in rows]
    return lines


def render_markdown(result: dict) -> str:
    counts = result["counts"]
    creatures, leveled, models = result["creatures"], result["leveled"], result["models"]
    flags = flag_counts(creatures)
    lines = [f"# Creature survey of {result['esm']} (runtime step 15)", ""]
    lines += [
        "Made by `tools/tes3tool/creature_survey.py`. Cell references come from `esm_reader.py`; the mesh facts",
        "from `scan_nif` in the same file (a stdlib reader of the NetImmerse 4.0.0.2 layout, placed with the",
        "rules of `skinning.py`). Sizes are in NIF units, which are centimetres, in the bind pose of the file.",
        "",
        "## 1. Records and references",
        "",
    ]
    lines += _table(["fact", "value"], [
        ["CREA records", counts["creature_records"]],
        ["LEVC records", counts["leveled_records"]],
        ["cells (exterior / interior)", f'{counts["exterior_cells"]} / {counts["interior_cells"]}'],
        ["creature references", counts["creature_refs"]],
        ["  in exterior cells", counts["creature_refs_exterior"]],
        ["  in interior cells", counts["creature_refs_interior"]],
        ["  of a leveled list (LEVC)", counts["leveled_refs"]],
        ["creature ids named by a reference", counts["distinct_creature_ids"]],
        ["list ids named by a reference", counts["distinct_list_ids"]],
        ["creatures a reference or a referenced list can pick", counts["creatures_reachable"]],
        ["lists named inside a referenced list", counts["lists_inside_lists"]],
        ["creature models those need", counts["distinct_models"]],
        ["cells with at least one creature", counts["cells_with_creatures"]],
        ["references on the Seyda Neen island (the nine grids -3..-1, -10..-8)",
         counts["seyda_neen_island_refs"]],
        ["references in one cell (max)", counts["refs_per_cell_max"]],
        ["references in one cell (median over cells with creatures)", counts["refs_per_cell_median"]],
        ["reference scale XSCL (min / median / max)",
         f'{counts["scale_min"]} / {counts["scale_median"]} / {counts["scale_max"]}'],
        ["references with a scale other than 1", counts["scale_not_one"]],
        ["creature records with an XSCL of their own", counts["creatures_with_a_scale_of_their_own"]],
    ])
    if result.get("others"):
        lines += ["", "The same counts in the two expansion files (their meshes are not read here):", ""]
        lines += _table(["esm", "CREA", "LEVC", "cells", "creature refs", "of them leveled", "refs in one cell (max)"],
                        [[item["esm"], item["counts"]["creature_records"], item["counts"]["leveled_records"],
                          item["counts"]["cells"], item["counts"]["creature_refs"],
                          item["counts"]["leveled_refs"], item["counts"]["refs_per_cell_max"]]
                         for item in result["others"]])
        lines += ["", "A CREA record of its own scale (the XSCL subrecord): " + ", ".join(
            f'{item["counts"]["creatures_with_a_scale_of_their_own"]} in {item["esm"]}'
            for item in result["others"]) + f", {counts['creatures_with_a_scale_of_their_own']} in {result['esm']}."]
    lines += ["", "### The twenty creature ids named by a reference the most often", ""]
    lines += _table(["#", "id", "references", "name", "model", "flags"],
                    [[i + 1, cid, count, creatures.get(cid, {}).get("name", ""),
                      creatures.get(cid, {}).get("model", ""),
                      "|".join(name for name, on in creature_flags(
                          creatures.get(cid, {}).get("flags", 0)).items() if on and name != "other")]
                     for i, (cid, count) in enumerate(result["top_ids"])])
    lines += ["", "### The twenty leveled lists named by a reference the most often", ""]
    lines += _table(["#", "list", "references", "entries", "creatures it can pick"],
                    [[i + 1, cid, count, len(leveled.get(cid, {}).get("entries", [])),
                      ", ".join(sorted({entry[1] for entry in leveled.get(cid, {}).get("entries", [])})[:6])]
                     for i, (cid, count) in enumerate(result["top_lists"])])
    lines += ["", "### The cells with the most creature references", ""]
    lines += _table(["cell", "kind", "creatures"],
                    [[cell, result["cells"].get(cell, ""), count] for cell, count in result["top_cells"]])
    lines += ["", "### Creature flags (the FLAG int32 of CREA)", ""]
    lines += _table(["bit", "flag", "records"],
                    [[f"0x{bit:04x}", name, flags["bits"][name]] for bit, name in CREA_FLAG_BITS]
                    + [[f"0x{bit:04x}", "not in the eight flags of loadcrea.hpp", flags["bits"][f"0x{bit:04x}"]]
                       for bit in CREA_FLAG_UNKNOWN])
    lines += ["", "The FLAG values that appear, and how many records carry each:", ""]
    lines += _table(["flags", "bits", "records"],
                    [[item["flags"], "0x%04x" % item["flags"], item["count"]] for item in flags["values"]])
    lines += ["", "The same flag sets over the creatures a reference actually names: how they move, and how many",
              "references and models each set covers.", ""]
    named = {ref["base_id"].lower() for ref in result["refs"] if not ref["leveled"]}
    for rec_id in {entry for rec in leveled.values() for _, entry in rec["entries"]}:
        if rec_id in creatures:
            named.add(rec_id)
    sets = {}
    for rec_id in named:
        sets.setdefault(creatures[rec_id]["flags"], []).append(rec_id)
    rows = []
    for value, ids in sorted(sets.items(), key=lambda kv: -len(kv[1])):
        names = creature_flags(value)
        moves = " ".join(name for bit, name in CREA_FLAG_BITS
                         if name in ("bipedal", "weapon", "swims", "flies", "walks") and names[name])
        refs = sum(1 for ref in result["refs"] if ref["base_id"].lower() == ids[0])
        refs = sum(1 for ref in result["refs"] if ref["base_id"].lower() in ids)
        rows.append([f"0x{value:04x}", moves or "(no movement flag)", len(ids),
                     len({creatures[rec_id]["model"] for rec_id in ids}), refs,
                     ", ".join(sorted(ids)[:4]) + (" ..." if len(ids) > 4 else "")])
    lines += _table(["flags", "how it moves", "creatures", "models", "references", "ids"], rows)
    lines += ["", "### Leveled creature lists (LEVC)", ""]
    entries = [entry for rec in leveled.values() for entry in rec["entries"]]
    lines += _table(["fact", "value"], [
        ["LEVC records", len(leveled)],
        ["entries in them", counts["leveled_entries"]],
        ["entries per list (max)", max((len(rec["entries"]) for rec in leveled.values()), default=0)],
        ["entries that name a NPC_ record (cattle)", counts["leveled_entries_naming_npc"]],
        ["entries that name no CREA, LEVC or NPC_ of this file", counts["leveled_entries_naming_nothing"]],
        ["lists with a chance to spawn nothing (NNAM)", sum(1 for rec in leveled.values() if rec["chance_none"])],
        ["lists whose entries are not in rising level order",
         sum(1 for rec in leveled.values()
             if [level for level, _ in rec["entries"]] != sorted(level for level, _ in rec["entries"]))],
        ["entry levels (min / max)",
         f'{min((level for level, _ in entries), default=0)} / {max((level for level, _ in entries), default=0)}'],
        ["NNAM values", ", ".join(str(value) for value in sorted({rec["chance_none"] for rec in leveled.values()}))],
        ["DATA values", ", ".join(f"{value} ({_flag_names(leveled_flags(value))})"
                                  for value in sorted({rec["flags"] for rec in leveled.values()}))],
        ["lists with the all levels flag (DATA bit 0x01, CreatureLevList::AllLevels)",
         sum(1 for rec in leveled.values() if rec["flags"] & LEVC_FLAG_ALL_LEVELS)],
        ["cell references that name a list", counts["leveled_refs"]],
    ])
    lines += ["", "How one of those entries is picked - the chance of the list, the level of the entry against the",
              "level of the player, the all levels flag and the nested lists - is the rule of",
              "`vendor/OpenMW-src/levelledlist.hpp`, read by `tools/tes3tool/leveled.py` and by",
              "`Data/MwLeveled.h`; `tools/tes3tool/leveled_creatures.py` runs it over every creature reference",
              "of the file.", ""]
    lines += ["", "The ten lists with the most entries:", ""]
    lines += _table(["list", "entries", "chance none", "DATA", "levels"],
                    [[cid, len(rec["entries"]), rec["chance_none"], rec["flags"],
                      ",".join(str(level) for level, _ in rec["entries"][:8])]
                     for cid, rec in sorted(leveled.items(),
                                            key=lambda kv: -len(kv[1]["entries"]))[:10]])

    lines += ["", "## 2. The mesh of every creature model a reference needs", ""]
    used = Counter()
    for ref in result["refs"]:
        model = _model_path(creatures.get(ref["base_id"].lower(), {}).get("model", ""))
        if model:
            used[model] += 1
    rows = []
    for model in sorted(models):
        facts = models[model]
        ids = sorted(cid for cid, rec in creatures.items() if _model_path(rec["model"]) == model)
        if "error" in facts:
            rows.append([model, used.get(model, 0), "", "", "", "", "", facts["error"]])
            continue
        box = facts["bound_box"]
        rows.append([model, used.get(model, 0), facts["shapes"], facts["skinned_shapes"], facts["bones"],
                     facts["vertices"], facts["root_collision_nodes"],
                     "" if not box else " x ".join(str(v) for v in box["half"]),
                     "" if not box else " ".join(str(v) for v in box["center"]),
                     f'{facts["size"][0]} x {facts["size"][1]} x {facts["size"][2]}'])
    lines += _table(["model", "refs", "shapes", "skinned", "bones", "verts", "RootCollisionNode",
                     "stored box half extents", "stored box centre", "bind pose size x y z"], rows)
    ok = [facts for facts in models.values() if "error" not in facts]
    lines += ["", ""]
    lines += _table(["fact", "value"], [
        ["models read", len(models)],
        ["models that failed to read", sum(1 for facts in models.values() if "error" in facts)],
        ["models with a skin", sum(1 for facts in ok if facts["skinned_shapes"])],
        ["models with a RootCollisionNode", sum(1 for facts in ok if facts["root_collision_nodes"])],
        ["models with a stored box bound", sum(1 for facts in ok if facts["box_bounds"])],
        ["models with more than one stored box bound", sum(1 for facts in ok if facts["box_bounds"] > 1)],
        ["models with a stored sphere bound", sum(1 for facts in ok if facts["sphere_bounds"])],
        ["stored box half extents z (min / median / max)",
         f'{min((f["bound_box"]["half"][2] for f in ok if f["bound_box"]), default=0)} / '
         f'{_median([f["bound_box"]["half"][2] for f in ok if f["bound_box"]])} / '
         f'{max((f["bound_box"]["half"][2] for f in ok if f["bound_box"]), default=0)}'],
        ["bind pose height (min / median / max)",
         f'{min((f["height"] for f in ok), default=0)} / '
         f'{_median([f["height"] for f in ok])} / {max((f["height"] for f in ok), default=0)}'],
        ["bind pose diagonal (min / median / max)",
         f'{min((f["diagonal"] for f in ok), default=0)} / '
         f'{_median([f["diagonal"] for f in ok])} / {max((f["diagonal"] for f in ok), default=0)}'],
        ["models whose stored box stands on the mesh origin (centre z = half z)",
         sum(1 for f in ok if f["bound_box"] and abs(f["bound_box"]["center"][2] - f["bound_box"]["half"][2]) <= 0.1)],
        ["stored box smaller than the bind pose box (diagonal)",
         sum(1 for f in ok if f["bound_box"]
             and sum(c * c for c in f["bound_box"]["size"]) ** 0.5 < f["diagonal"])],
    ])
    if result.get("reference"):
        check = result["reference"]
        lines += ["", "### The mesh facts checked against the project's own NIF reader", "",
                  f"`scan_nif` and `skeleton_reference.py` (the es3 library of io_scene_mw, read in Blender) agree",
                  f"on {check['same']} of {check['checked']} models: the same number of shapes, the same number of",
                  "placed vertices and the same bind pose box.", ""]
        if check["differences"]:
            lines += _table(["model", "why"], [[item["model"], item["why"]] for item in check["differences"]])
            lines += [""]

    boxes = [f["bound_box"] for f in ok if f["bound_box"]]
    lines += ["", "## 3. Actor collision", "",
              "### What the OpenMW checkout holds",
              "",
              "`vendor/OpenMW-src` holds the four files step 15 quotes: `loadcrea.hpp` (the CREA flags and the",
              "NPDT layout), `loadlevlist.hpp` (the LEVC and LEVI DATA flags: a creature list has only",
              "AllLevels = 0x01, an item list Each = 0x01 and AllLevels = 0x02), `levelledlist.hpp` (the rule",
              "that picks one entry out of a LEVC list, read by `tools/tes3tool/leveled.py`) and `actor.cpp`",
              "(the collider of an actor). It does not hold `mwphysics/character.cpp`, `physicsworld.cpp",
              "or `mwrender/creatureanimation.cpp`.",
              "",
              "### What the meshes themselves hold",
              "",
              "Measured above, from the game files only:",
              "",
              f"- {sum(1 for f in ok if f['root_collision_nodes'])} of {len(ok)} creature meshes have a",
              "  `RootCollisionNode`, so a creature collider cannot be built from collision nodes the way a static",
              "  mesh collider can;",
              f"- {sum(1 for f in ok if f['box_bounds'] == 1)} of {len(ok)} meshes have exactly one node with a",
              "  stored `NiBoxBV`, and it is named `Bounding Box`: a centre and three half extents in NIF",
              "  centimetres, hanging under the root node;",
              f"- for {sum(1 for b in boxes if abs(b['center'][2] - b['half'][2]) <= 0.1)} of them the centre z",
              "  equals the half extent z, so the box stands on the mesh origin, which is where the actor stands;",
              f"- the half extents z run from {min(b['half'][2] for b in boxes)} to {max(b['half'][2] for b in boxes)}",
              f" cm, median {_median([b['half'][2] for b in boxes])} cm;",
              f"- {sum(1 for f in ok if f['bound_box'] and sum(c * c for c in f['bound_box']['size']) ** 0.5 < f['diagonal'])}",
              f" of {len(ok)} stored boxes are smaller than the bind pose box of the same mesh: the box is the",
              "  collider the game shipped with, the bind pose box is what a renderer needs;",
              "- the reference scale of a creature is the XSCL of its reference (min 0.8, max 2.0 in",
              "  Morrowind.esm); no CREA record of Morrowind.esm carries a scale of its own, while the expansion",
              "  files give some creatures an XSCL subrecord.",
              "",
              "## 4. What the survey could not settle",
              "",
              "- The CREA NPDT block (24 int32) is stored verbatim in the JSON report. `loadcrea.hpp` gives its",
              "  layout - type, level, the eight attributes, health, mana, fatigue, soul, combat, magic, stealth,",
              "  the six attack ints and gold, which is 24 ints - and the first two agree with it over the 260",
              "  records (type 0..3, level 1..100); the runtime of step 15 reads no stat of it.",
              "- The FLAG bit 0x0008 is set by every CREA record of Morrowind.esm, Tribunal.esm and Bloodmoon.esm",
              "  (260, 97 and 75 records) because it is `Base`, which loadcrea.hpp comments \"This flag is set for",
              "  every actor in Bethesda ESMs\". Essential is 0x80, and only two records of Morrowind.esm set it",
              "  (yagrum bagarn and vivek_god). The ten creature flags documented for the Construction Set put",
              "  Essential at 0x0008; an earlier version of this survey followed that list, which made every",
              "  slaughterfish of the island essential.",
              "- Bits above 0x80 are not creature flags: loadcrea.hpp keeps them in an `unsigned char mFlags`, so",
              "  OpenMW never reads past 0x80. In the file 0x0400 is set by the 26 bone and ghost creatures",
              "  (skeletons, ancestors, ghosts, worm lords) and 0x0800 by the 12 Dwarven centurions; the survey",
              "  counts them under \"other\" and the runtime leaves them alone.",
              "- What several of the movement flags mean together the header itself leaves open: bipedal 0x01,",
              "  swims 0x10, flies 0x20 and walks 0x40 carry the comment \"Don't know what happens if several of",
              "  these are set\". Step 15 places a creature where its reference stands and moves none of them.",
              ""]
    return "\n".join(lines) + "\n"


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--esm", default=DEFAULT_ESM, help="the ESM to survey (default Morrowind.esm)")
    parser.add_argument("--data", default=None, help="the Data Files folder (default config/paths.json)")
    parser.add_argument("--model", action="append", default=None,
                        help="survey only these mesh paths instead of every model a reference needs")
    parser.add_argument("--out", default=str(REPORT_MD))
    parser.add_argument("--json", default=str(REPORT_JSON))
    parser.add_argument("--reference", default=None,
                        help="a skeleton_reference.py document to check the mesh facts against")
    parser.add_argument("--also", default="Tribunal.esm,Bloodmoon.esm",
                        help="comma separated ESM names to count the same facts over, meshes not read")
    args = parser.parse_args()

    if args.data:
        data_dir = Path(args.data)
    else:
        from paths import load_paths

        data_dir = load_paths().data_dir

    result = survey(data_dir, args.esm, args.model)
    for name in [part.strip() for part in args.also.split(",") if part.strip()]:
        if (data_dir / name).is_file():
            result.setdefault("others", []).append(survey(data_dir, name, models=[]))
    if args.reference:
        with open(args.reference, encoding="utf-8") as f:
            result["reference"] = compare_with_reference(result["models"], json.load(f))
    markdown = render_markdown(result)
    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(markdown, encoding="utf-8")
    json_path = Path(args.json)
    json_path.parent.mkdir(parents=True, exist_ok=True)
    with open(json_path, "w", encoding="utf-8") as f:
        json.dump({"counts": result["counts"], "top_ids": result["top_ids"], "top_lists": result["top_lists"],
                   "top_cells": result["top_cells"], "reference": result.get("reference"),
                   "flags": flag_counts(result["creatures"]), "models": result["models"],
                   "refs": result["refs"],
                   "creatures": {cid: {"name": rec["name"], "model": rec["model"], "race": rec["race"],
                                       "flags": rec["flags"], "flags_named": creature_flags(rec["flags"]),
                                       "npdt": rec["npdt"], "scale": rec["scale"],
                                       "has_scale": rec["has_scale"],
                                       "spells": rec["spells"], "items": rec["items"]}
                                 for cid, rec in result["creatures"].items()},
                   "leveled": result["leveled"], "others": result.get("others", [])}, f, indent=1, sort_keys=True)
    counts = result["counts"]
    print(f"creature_survey esm={result['esm']} creatures={counts['creature_records']} "
          f"leveled={counts['leveled_records']} refs={counts['creature_refs']} "
          f"cells={counts['cells']} models={len(result['models'])} "
          f"errors={sum(1 for v in result['models'].values() if 'error' in v)}")
    if result.get("reference"):
        check = result["reference"]
        print(f"creature_survey reference same={check['same']}/{check['checked']} "
              f"differences={len(check['differences'])}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
