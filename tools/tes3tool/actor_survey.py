"""
Survey of the people and creatures of Seyda Neen: the NPC_, CREA and BODY records, the references of the
town cells and the models those actors need.

Strings are cut at the first NUL and decoded as latin-1. Run from repo root:
  python tools/tes3tool/actor_survey.py
"""
from __future__ import annotations

import json
import struct
import sys
from pathlib import Path

from content import load_content
from esm_reader import iter_subrecords, read_record

# The town and the sea around it: exterior grids and the interiors named after the town.
SEYDA_NEEN_MIN_X = -3
SEYDA_NEEN_MAX_X = -1
SEYDA_NEEN_MIN_Y = -10
SEYDA_NEEN_MAX_Y = -8
SEYDA_NEEN_PREFIX = "seyda neen"
# Bit 0x0001 of the NPC_ FLAG int32 marks a female NPC; bit 0x01 of the BODY BYDT flags the same part.
NPC_FLAG_FEMALE = 0x0001
BODY_FLAG_FEMALE = 0x01
# Bits of the flags of a RACE record (OpenMW ESM::Race::Playable and ESM::Race::Beast).
RACE_FLAG_PLAYABLE = 0x0001
RACE_FLAG_BEAST = 0x0002
# The RADT subrecord of a RACE record: 7 (skill, bonus) int32 pairs, the 8 attributes of each sex as int32
# pairs (male, female), then the height and the weight of the male and of the female as floats, then the flags.
RACE_RADT_SIZE = 140
RACE_RADT_MEASURES_OFFSET = 120  # male height, female height, male weight, female weight (four floats)
RACE_RADT_FLAGS_OFFSET = 136
# Every MODL path of a record is relative to Meshes/, so the game path needs the folder in front.
MODEL_PREFIX = "meshes/"


def _string(payload: bytes) -> str:
    """Subrecord payload as a NUL-terminated latin-1 string."""
    return payload.split(b"\x00")[0].decode("latin-1", errors="replace").strip()


def _item_id(payload: bytes) -> str:
    """An NPCO subrecord: an int32 count and the 32 byte id of the item."""
    return _string(payload[4:])


def parse_npc(data: bytes) -> dict:
    """Parse a NPC_ record: id, displayed name, race, class, head, hair, model, sex and carried items."""
    rec = {"id": "", "name": "", "race": "", "class": "", "head": "", "hair": "", "model": "",
           "female": False, "items": []}
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME":
            rec["id"] = _string(payload)
        elif sub_type == "FNAM":
            rec["name"] = _string(payload)
        elif sub_type == "RNAM":
            rec["race"] = _string(payload)
        elif sub_type == "CNAM":
            rec["class"] = _string(payload)
        elif sub_type == "BNAM":
            rec["head"] = _string(payload)
        elif sub_type == "KNAM":
            rec["hair"] = _string(payload)
        elif sub_type == "MODL":
            rec["model"] = _string(payload)
        elif sub_type == "FLAG" and len(payload) >= 4:
            rec["female"] = bool(struct.unpack("<I", payload[:4])[0] & NPC_FLAG_FEMALE)
        elif sub_type == "NPCO":
            rec["items"].append(_item_id(payload))
    return rec


def parse_race(data: bytes) -> dict:
    """Parse a RACE record: id, displayed name, the playable and beast flags, height and weight by sex.

    A record without a complete RADT keeps no flags and the neutral height and weight of 1.0, which is the
    scale that changes nothing. Morrowind's RACE records carry no list of body parts: the parts of a race are
    its BODY records, so "parts" stays empty (a later record format may fill it).
    """
    rec = {"id": "", "name": "", "playable": False, "beast": False,
           "height": {"male": 1.0, "female": 1.0}, "weight": {"male": 1.0, "female": 1.0}, "parts": []}
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME":
            rec["id"] = _string(payload)
        elif sub_type == "FNAM":
            rec["name"] = _string(payload)
        elif sub_type == "RADT" and len(payload) >= RACE_RADT_SIZE:
            male_height, female_height, male_weight, female_weight = struct.unpack_from(
                "<4f", payload, RACE_RADT_MEASURES_OFFSET)
            rec["height"] = {"male": male_height, "female": female_height}
            rec["weight"] = {"male": male_weight, "female": female_weight}
            flags = struct.unpack_from("<I", payload, RACE_RADT_FLAGS_OFFSET)[0]
            rec["playable"] = bool(flags & RACE_FLAG_PLAYABLE)
            rec["beast"] = bool(flags & RACE_FLAG_BEAST)
    return rec


def parse_creature(data: bytes) -> dict:
    """Parse a CREA record: id, displayed name and model."""
    rec = {"id": "", "name": "", "model": ""}
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME":
            rec["id"] = _string(payload)
        elif sub_type == "FNAM":
            rec["name"] = _string(payload)
        elif sub_type == "MODL":
            rec["model"] = _string(payload)
    return rec


def parse_body_part(data: bytes) -> dict:
    """Parse a BODY record: id, model, race, and the four BYDT bytes of a part of a body."""
    rec = {"id": "", "model": "", "race": "", "part": -1, "vampire": False, "female": False, "type": -1}
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME":
            rec["id"] = _string(payload)
        elif sub_type == "MODL":
            rec["model"] = _string(payload)
        elif sub_type == "FNAM":
            rec["race"] = _string(payload)
        elif sub_type == "BYDT" and len(payload) >= 4:
            # A BYDT that is missing or shorter than its four bytes leaves every default in place.
            rec["part"] = payload[0]
            rec["vampire"] = payload[1] != 0
            rec["female"] = bool(payload[2] & BODY_FLAG_FEMALE)
            rec["type"] = payload[3]
    return rec


def seyda_neen_cells(content) -> list:
    """Cell keys of the town: its exterior grids by grid, then its interiors by name."""
    grids = sorted(grid for grid in content.exteriors
                   if SEYDA_NEEN_MIN_X <= grid[0] <= SEYDA_NEEN_MAX_X
                   and SEYDA_NEEN_MIN_Y <= grid[1] <= SEYDA_NEEN_MAX_Y)
    cells = [f"{x},{y}" for x, y in grids]
    names = sorted(name for name in content.interiors if name.lower().startswith(SEYDA_NEEN_PREFIX))
    return cells + names


def _cell(content, key: str):
    """The merged cell of a key made by seyda_neen_cells; an interior name may itself contain a comma."""
    if key in content.interiors:
        return content.interiors[key]
    x, y = key.split(",")
    return content.exteriors[(int(x), int(y))]


def _model_path(model: str) -> str:
    """A record MODL as a mesh path: lower case, forward slashes and under meshes/."""
    return (MODEL_PREFIX + model.replace("\\", "/")).lower()


def survey(data_dir, esm_names) -> dict:
    """Read the files in load order; a later file replaces a record with the same lower-cased id."""
    paths = [Path(data_dir) / name for name in esm_names]
    content = load_content(paths)

    npcs = {}
    creatures = {}
    bodies = {}
    for path in paths:
        with open(path, "rb") as f:
            while True:
                rec = read_record(f)
                if not rec:
                    break
                rec_type, _, data = rec
                if rec_type == "NPC_":
                    parsed = parse_npc(data)
                    npcs[parsed["id"].lower()] = parsed
                elif rec_type == "CREA":
                    parsed = parse_creature(data)
                    creatures[parsed["id"].lower()] = parsed
                elif rec_type == "BODY":
                    parsed = parse_body_part(data)
                    bodies[parsed["id"].lower()] = parsed

    cells = seyda_neen_cells(content)
    actors = []
    models = set()
    missing_body_parts = set()
    for key in cells:
        for ref in _cell(content, key).refs:
            base = ref["base_id"].lower()
            if base in npcs:
                rec = npcs[base]
                kind = "NPC_"
            elif base in creatures:
                rec = creatures[base]
                kind = "CREA"
            else:
                continue
            actors.append({
                "cell": key,
                "base_id": ref["base_id"],
                "type": kind,
                "name": rec["name"],
                "race": rec["race"] if kind == "NPC_" else "",
                "female": rec["female"] if kind == "NPC_" else False,
                "head": rec["head"] if kind == "NPC_" else "",
                "hair": rec["hair"] if kind == "NPC_" else "",
                "model": rec["model"],
                "items": rec["items"] if kind == "NPC_" else [],
            })
            if kind == "CREA":
                if rec["model"]:
                    models.add(_model_path(rec["model"]))
                continue
            # An NPC is made of its body model plus the head and the hair, which are BODY records.
            if rec["model"]:
                models.add(_model_path(rec["model"]))
            for part_id in (rec["head"], rec["hair"]):
                if not part_id:
                    continue
                part = bodies.get(part_id.lower())
                if part is None:
                    missing_body_parts.add(part_id)
                elif part["model"]:
                    models.add(_model_path(part["model"]))

    return {
        "npc_records": len(npcs),
        "creature_records": len(creatures),
        "body_records": len(bodies),
        "cells": cells,
        "actors": actors,
        # Creatures have no race, they add no empty race to the list.
        "races": sorted({actor["race"] for actor in actors if actor["race"]}),
        "models": sorted(models),
        "missing_body_parts": sorted(missing_body_parts),
    }


def main() -> int:
    config = Path("config/paths.json")
    if not config.is_file():
        print(f"ERROR: {config} not found. Run from repo root.", file=sys.stderr)
        return 1
    with open(config, encoding="utf-8") as f:
        paths = json.load(f)
    data_dir = Path(paths.get("morrowind_data_path", ""))
    print(json.dumps(survey(data_dir, paths.get("source_esms", [])), indent=1, sort_keys=True))
    return 0


if __name__ == "__main__":
    sys.exit(main())
