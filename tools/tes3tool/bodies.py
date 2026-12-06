"""Which body parts an NPC wears: the rule of OpenMW apps/openmw/mwrender/npcanimation.cpp for the third person
view of a mortal NPC, over the BODY records of the ESM files.

An NPC is built from part references (Head, Cuirass, LWrist, ...). A BODY record covers one part of the body
(BYDT byte 0) and fills the part references of that part; the head and the hair come from the NPC record.
The skeleton it is skinned to, the scale its race gives it and the model of an NPC that has one of its own are
here too (npcanimation.cpp updateNpcBase and npc.cpp adjustScale).
Run from repo root for the parts of Fargoth:
  python tools/tes3tool/bodies.py
"""
from __future__ import annotations

import json
import sys
from pathlib import Path

from actor_survey import MODEL_PREFIX, parse_body_part, parse_npc
from anim import kf_file_of
from esm_reader import iter_subrecords, read_record

# Bit 0x01 of the BYDT flags marks a female part, bit 0x02 a part the player cannot use (armour of a NPC only).
BODY_FLAG_FEMALE = 0x01
BODY_FLAG_NOT_PLAYABLE = 0x02
# The part of the body a BODY record covers (BYDT byte 0). Head and hair are not chosen from a BODY record.
BODY_PART_HEAD = 0
BODY_PART_HAIR = 1
BODY_PART_NECK = 2
BODY_PART_CHEST = 3
BODY_PART_GROIN = 4
BODY_PART_HAND = 5
BODY_PART_WRIST = 6
BODY_PART_FOREARM = 7
BODY_PART_UPPERARM = 8
BODY_PART_FOOT = 9
BODY_PART_ANKLE = 10
BODY_PART_KNEE = 11
BODY_PART_UPPERLEG = 12
BODY_PART_TAIL = 14
# BYDT byte 3: 0 skin, 1 clothing, 2 armour. Only skin parts dress an NPC.
BODY_TYPE_SKIN = 0
# A part whose id ends with this is the first person version of it, never used for the third person view.
FIRST_PERSON_SUFFIX = "1st"

# The skeletons an NPC is skinned to (OpenMW SceneUtil::getActorSkeleton, the [Models] section of its settings).
# A beast race (Argonian, Khajiit) takes the beast skeleton for both sexes; a humanoid race the one of its sex.
BASE_ANIM_MODEL = "meshes/base_anim.nif"
BASE_ANIM_FEMALE_MODEL = "meshes/base_anim_female.nif"
BASE_ANIM_KNA_MODEL = "meshes/base_animkna.nif"

# The [Models] section of the settings of OpenMW (settings-default.cfg): the model every actor is animated
# against first, and the extra model an Argonian is animated against. npcanimation.cpp:516 reads the first with
# Settings::Manager::getString("xbaseanim", "Models") and :522 adds the second by name.
BASE_ANIM_SETTING = "meshes/xbase_anim.nif"
ARGONIAN_SWIM_MODEL = "meshes/xargonian_swimkna.nif"
# The race id npcanimation.cpp:522 looks for (as a part of the race of the record).
ARGONIAN_RACE = "argonian"

# Every part reference type, the bone it attaches to and the filter of the part (the shapes of a skinned NIF it
# takes: its attach bone, except the hair). No function below modifies this list or the dicts it holds.
PARTS = [
    {"type": "Head", "bone": "Head", "filter": "Head"},
    {"type": "Hair", "bone": "Head", "filter": "hair"},
    {"type": "Neck", "bone": "Neck", "filter": "Neck"},
    {"type": "Cuirass", "bone": "Chest", "filter": "Chest"},
    {"type": "Groin", "bone": "Groin", "filter": "Groin"},
    {"type": "Skirt", "bone": "Groin", "filter": "Groin"},
    {"type": "RHand", "bone": "Right Hand", "filter": "Right Hand"},
    {"type": "LHand", "bone": "Left Hand", "filter": "Left Hand"},
    {"type": "RWrist", "bone": "Right Wrist", "filter": "Right Wrist"},
    {"type": "LWrist", "bone": "Left Wrist", "filter": "Left Wrist"},
    {"type": "Shield", "bone": "Shield Bone", "filter": "Shield Bone"},
    {"type": "RForearm", "bone": "Right Forearm", "filter": "Right Forearm"},
    {"type": "LForearm", "bone": "Left Forearm", "filter": "Left Forearm"},
    {"type": "RUpperarm", "bone": "Right Upper Arm", "filter": "Right Upper Arm"},
    {"type": "LUpperarm", "bone": "Left Upper Arm", "filter": "Left Upper Arm"},
    {"type": "RFoot", "bone": "Right Foot", "filter": "Right Foot"},
    {"type": "LFoot", "bone": "Left Foot", "filter": "Left Foot"},
    {"type": "RAnkle", "bone": "Right Ankle", "filter": "Right Ankle"},
    {"type": "LAnkle", "bone": "Left Ankle", "filter": "Left Ankle"},
    {"type": "RKnee", "bone": "Right Knee", "filter": "Right Knee"},
    {"type": "LKnee", "bone": "Left Knee", "filter": "Left Knee"},
    {"type": "RLeg", "bone": "Right Upper Leg", "filter": "Right Upper Leg"},
    {"type": "LLeg", "bone": "Left Upper Leg", "filter": "Left Upper Leg"},
    {"type": "RPauldron", "bone": "Right Clavicle", "filter": "Right Clavicle"},
    {"type": "LPauldron", "bone": "Left Clavicle", "filter": "Left Clavicle"},
    {"type": "Weapon", "bone": "Weapon Bone", "filter": "Weapon Bone"},
    {"type": "Tail", "bone": "Tail", "filter": "Tail"},
]

# The part reference types a BODY record of a part of the body fills. Head and hair are missing: they come from
# the NPC record; the skirt, the shield, the pauldrons and the weapon come from worn items.
PART_TYPES_BY_BODY_PART = {
    BODY_PART_NECK: ["Neck"],
    BODY_PART_CHEST: ["Cuirass"],
    BODY_PART_GROIN: ["Groin"],
    BODY_PART_HAND: ["RHand", "LHand"],
    BODY_PART_WRIST: ["RWrist", "LWrist"],
    BODY_PART_FOREARM: ["RForearm", "LForearm"],
    BODY_PART_UPPERARM: ["RUpperarm", "LUpperarm"],
    BODY_PART_FOOT: ["RFoot", "LFoot"],
    BODY_PART_ANKLE: ["RAnkle", "LAnkle"],
    BODY_PART_KNEE: ["RKnee", "LKnee"],
    BODY_PART_UPPERLEG: ["RLeg", "LLeg"],
    BODY_PART_TAIL: ["Tail"],
}


def parse_body_flags(data: bytes) -> dict:
    """The two flags of the BYDT of a BODY record: female and not playable. A BYDT shorter than its four bytes
    leaves both false."""
    flags = {"female": False, "not_playable": False}
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "BYDT" and len(payload) >= 4:
            flags["female"] = bool(payload[2] & BODY_FLAG_FEMALE)
            flags["not_playable"] = bool(payload[2] & BODY_FLAG_NOT_PLAYABLE)
    return flags


def body_record(data: bytes) -> dict:
    """A BODY record as actor_survey.parse_body_part gives it, plus its not playable flag."""
    rec = parse_body_part(data)
    rec.update(parse_body_flags(data))
    return rec


def _body_id(body: dict) -> str:
    """The id of a BODY record; a record without one sorts first and is never chosen."""
    return str(body.get("id") or "")


def _is_first_person(body: dict) -> bool:
    """A part whose id ends with "1st" is the first person version of it."""
    return _body_id(body).lower().endswith(FIRST_PERSON_SUFFIX)


def _usable(body: dict, race: str) -> bool:
    """Whether a BODY record can dress an NPC of this race: playable skin of that race, not a first person part."""
    return (not body.get("not_playable") and body.get("type") == BODY_TYPE_SKIN
            and str(body.get("race") or "").lower() == str(race or "").lower()
            and not _is_first_person(body))


def choose_parts(bodies: list, race: str, female: bool) -> dict:
    """Part reference type -> id of the BODY record, for an NPC of this race and sex.

    The records go in the order of their lower-cased ids. A record of the sex of the NPC fills every part
    reference type it covers, replacing what was there; a male record for a female NPC only fills the slots that
    are still empty; a record of any other sex is skipped.
    """
    chosen: dict = {}
    for body in sorted(bodies, key=lambda b: _body_id(b).lower()):
        if not _usable(body, race):
            continue
        types = PART_TYPES_BY_BODY_PART.get(body.get("part"))
        if not types:
            continue
        if bool(body.get("female")) == bool(female):
            for name in types:
                chosen[name] = _body_id(body)
        elif female:
            # A male part on a female NPC: the fallback OpenMW uses when no female part covers the slot.
            for name in types:
                chosen.setdefault(name, _body_id(body))
    return chosen


def _model_path(model: str) -> str:
    """A record MODL as a mesh path: lower case, forward slashes and under meshes/."""
    return (MODEL_PREFIX + str(model or "").replace("\\", "/")).lower()


def npc_parts(npc: dict, bodies: list) -> list:
    """The body parts of an NPC: [{"type", "body", "model", "bone", "filter"}] in the order of PARTS.

    The head and the hair come from the NPC record; an id without a BODY record is left out, as is a part
    reference type no BODY record filled.
    """
    chosen = choose_parts(bodies, npc.get("race", ""), bool(npc.get("female")))
    head = str(npc.get("head") or "").strip()
    if head:
        chosen["Head"] = head
    hair = str(npc.get("hair") or "").strip()
    if hair:
        chosen["Hair"] = hair
    by_id = {}
    for body in bodies:
        key = _body_id(body).lower()
        if key:
            by_id[key] = body
    parts = []
    for part in PARTS:
        body = by_id.get(str(chosen.get(part["type"], "")).lower())
        if body is None:
            continue
        parts.append({"type": part["type"], "body": _body_id(body), "model": _model_path(body.get("model", "")),
                      "bone": part["bone"], "filter": part["filter"]})
    return parts


def find_race(races: dict, race_id: str) -> dict:
    """The RACE record of an id by lower-cased key, or {} when there is none (an empty scale and no beast)."""
    return (races or {}).get(str(race_id or "").lower(), {})


def race_skeleton(race: dict, female: bool) -> str:
    """The skeleton an NPC of this race and sex is skinned to (OpenMW SceneUtil::getActorSkeleton).

    A beast race - Argonian and Khajiit, bit 0x0002 of the RACE flags - takes the beast skeleton whatever its
    sex; a humanoid race takes the base skeleton of its sex.
    """
    if (race or {}).get("beast"):
        return BASE_ANIM_KNA_MODEL
    return BASE_ANIM_FEMALE_MODEL if female else BASE_ANIM_MODEL


def npc_skeleton(npc: dict, race: dict) -> str:
    """The skeleton an NPC is skinned to in the third person view (npcanimation.cpp updateNpcBase).

    A record with a model of its own (MODL not empty: Vivec, and every beast race NPC of Morrowind.esm, whose
    model is base_animKnA.nif) is skinned to that model; any other NPC to the skeleton of its race and sex.

    OpenMW also lets the files correct the name of a skeleton they do not have
    (Misc::ResourceHelpers::correctActorModelPath); the game takes the path of the record as it stands. Every
    MODL of Morrowind.esm is in the archives, so the two agree there.
    """
    model = str(npc.get("model") or "").strip()
    if model:
        return _model_path(model)
    return race_skeleton(race, bool(npc.get("female")))


def anim_source_files(skeleton: str, race_skel: str, race_id: str, exists=None) -> list:
    """The KF files an actor is animated by, in the order npcanimation.cpp adds its sources (updateNpcBase:515-524).

    addAnimSource is called with the xbaseanim setting, then with the skeleton of the race and sex when that is
    not the model the actor is drawn with, then with that model, and once more for an Argonian with
    xargonian_swimkna.nif. The last source wins a group (anim.resolve_group): a female NPC, whose
    xbase_anim_female.kf holds only idle4, idle5 and walkforward, takes idle from xbase_anim.kf. A file the
    archives do not have is no source at all (animation.cpp:628 addSingleAnimSource returns when the VFS has no
    KF), so `exists(path)` - None meaning every file is there - decides which of them the actor really gets.
    """
    files = []
    for model in (BASE_ANIM_SETTING, race_skel, skeleton):
        path = kf_file_of(model)
        if not path:
            continue
        if path in files:  # the last mention of a file is the source that counts, as the last source is
            files.remove(path)
        files.append(path)
    if ARGONIAN_RACE in str(race_id or "").lower():
        path = kf_file_of(ARGONIAN_SWIM_MODEL)
        if path not in files:
            files.append(path)
    if exists is not None:
        files = [path for path in files if exists(path)]
    return files


def npc_anim_sources(npc: dict, race: dict, exists=None) -> list:
    """The animation sources of a NPC_ record, in the order of anim_source_files: the model of the record when it
    has one, the skeleton of its race and sex, and the swim KF of an Argonian."""
    return anim_source_files(npc_skeleton(npc, race), race_skeleton(race, bool(npc.get("female"))),
                             str(npc.get("race") or ""), exists)


def creature_anim_sources(model: str, exists=None) -> list:
    """The animation sources of a CREA record: the KF of its own model (creatureanimation.cpp:39). The model is
    given as Data Files names it, the way npc_skeleton returns one: "meshes/r/cavemudcrab.nif".

    OpenMW puts the xbaseanim source before it as well when the record is Bipedal (creatureanimation.cpp:38); the
    KF of the creature is the last source either way, so its groups win and the base skeleton would only add the
    groups the creature's own KF does not have. Step 18 keeps the one source of the model itself.
    """
    path = kf_file_of(model)
    if not path or (exists is not None and not exists(path)):
        return []
    return [path]


def npc_scale(race: dict, female: bool, ref_scale: float = 1.0) -> dict:
    """The scale an NPC of this race and sex is drawn at (npc.cpp adjustScale).

    The height of the race scales z and its weight scales x and y; the scale of the reference multiplies all
    three. A race with no record of its own, or a record with no RADT, scales by 1.0.
    """
    sex = "female" if female else "male"
    height = float((race or {}).get("height", {}).get(sex, 1.0))
    weight = float((race or {}).get("weight", {}).get(sex, 1.0))
    return {"x": ref_scale * weight, "y": ref_scale * weight, "z": ref_scale * height}


def load_bodies(data_dir, esm_names) -> list:
    """Every BODY record of the files in load order, by lower-cased id (a later file replaces)."""
    bodies = {}
    for name in esm_names:
        path = Path(data_dir) / name
        with open(path, "rb") as f:
            while True:
                rec = read_record(f)
                if not rec:
                    break
                rec_type, _, data = rec
                if rec_type == "BODY":
                    parsed = body_record(data)
                    key = _body_id(parsed).lower()
                    if key:
                        bodies[key] = parsed
    return [bodies[key] for key in sorted(bodies)]


def load_npc(data_dir, esm_names, npc_id: str):
    """The NPC_ record of an id, or None: the last file that has it wins."""
    found = None
    for name in esm_names:
        path = Path(data_dir) / name
        with open(path, "rb") as f:
            while True:
                rec = read_record(f)
                if not rec:
                    break
                rec_type, _, data = rec
                if rec_type == "NPC_":
                    parsed = parse_npc(data)
                    if parsed["id"].lower() == npc_id.lower():
                        found = parsed
    return found


def main() -> int:
    config = Path("config/paths.json")
    if not config.is_file():
        print(f"ERROR: {config} not found. Run from repo root.", file=sys.stderr)
        return 1
    with open(config, encoding="utf-8") as f:
        paths = json.load(f)
    data_dir = Path(paths.get("morrowind_data_path", ""))
    esm_names = paths.get("source_esms", [])
    npc = load_npc(data_dir, esm_names, "fargoth")
    if npc is None:
        print(f"ERROR: NPC_ fargoth not found in {data_dir}.", file=sys.stderr)
        return 1
    bodies = load_bodies(data_dir, esm_names)
    print(json.dumps(npc_parts(npc, bodies), indent=1))
    return 0


if __name__ == "__main__":
    sys.exit(main())
