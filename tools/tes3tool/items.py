"""Items and containers: the records the inventory screen of stage 3 reads, and what lies in the cells.

Stage 3 of ai/plans/160-roadmap-first-playable.md is "open the barrel, take the ring, see it in the inventory".
This module is the Python reference the C++ side is checked against, the way equipment.py was for step 19: it
reads the carryable item records and the containers, and it reads what a cell puts where.

# The records

One loader per record type of OpenMW 0.48, all in vendor/OpenMW-src (the subrecord names and the layout of the
data subrecord come from the .cpp, the enums and the flags from the .hpp):

- MISC  loadmisc.hpp/.cpp   MCDT: float weight, int value, int isKey ("There are many keys in Morrowind.esm
  that has this set to 0"), plus FNAM name, MODL, ITEX icon, SCRI script. "Misc inventory items, basically
  things that have no use but can be carried, bought and sold. It also includes keys."
- WEAP  loadweap.hpp/.cpp   WPDT (32 bytes): weight, value, type, health, speed, reach, enchantment points
  ("The real value is mEnchant/10.f"), the chop/slash/thrust min-max pairs and the flags Magical 0x01,
  Silver 0x02. ENAM is the enchantment id.
- ARMO  loadarmo.hpp/.cpp   AODT, and CLOT loadclot.hpp/.cpp CTDT: equipment.py already parses both, with the
  part references; they are reused here so the inventory and the dressing rule read one record.
- BOOK  loadbook.hpp/.cpp   BKDT: weight, value, isScroll, skillId (the SkillEnum of loadskil.hpp), enchant.
  The book text is TEXT, the icon is ITEX and the enchantment id ENAM.
- INGR  loadingr.hpp/.cpp   IRDT (56 bytes): weight, value, four effect ids, four skill ids, four attribute
  ids. loadingr.cpp ends with a "horrible hack to fix broken data in record": an effect that is not one of
  five listed ids loses its attribute, one that is not another five loses its skill. The record keeps the raw
  ints and the fixed ones.
- ALCH  loadalch.hpp/.cpp   ALDT: weight, value, autoCalc; the icon is TEXT, not ITEX ("not ITEX here for
  some reason"), and every ENAM is one effect of effectlist.hpp (24 bytes: short effect, signed char skill
  and attribute, int range, area, duration, magnitude min and max).
- LIGH  loadligh.hpp/.cpp   LHDT (24 bytes): weight, value, time, radius, colour RGBA, flags. Only the lights
  with the Carry flag (0x002, "Can be carried") are items; the rest are the lamps of a cell and are counted
  separately. SNAM is the sound.
- APPA  loadappa.hpp/.cpp   AADT: type (MortarPestle..Retort), quality, weight, value.
- LOCK  loadlock.hpp/.cpp   LKDT: weight, value, quality, uses.
- PROB  loadprob.hpp/.cpp   PBDT: weight, value, quality, uses.
- REPA  loadrepa.hpp/.cpp   RIDT: weight, value, uses, quality (uses before quality, the other way round).
- CONT  loadcont.hpp/.cpp   CNDT float (the header asks "Not sure, might be max total weight allowed?"), FLAG
  with Organic 1, Respawn 2 and Unknown 8 ("Flag 8 not set" makes the loader fail), SCRI, and the contents as
  NPCO subrecords - int32 count plus a 32 byte item id. The contents of a container are NOT written as CNTO;
  the Construction Set reuses the inventory subrecord of a NPC_, and loadcont.cpp reads "NPCO".

# The references

Cell references are read the way cellref.hpp/.cpp of the same vendor directory reads them: FRMR gives the
reference number, NAME the base id, then XSCL scale (clamped to 0.5..2.0), ANAM owner, BNAM global variable,
XSOL soul, CNAM faction, INDX faction rank, XCHG enchantment charge, INTV charge/count, NAM9 gold value
("This is 5 for Gold_005 references, 100 for Gold_100 and so on"), DODT door destination, DNAM destination
cell, FLTV lock level, KNAM key, TNAM trap, UNAM reference blocked, DELE deleted. cellref.cpp closes with a
rule of its own: "if (cellRef.mLockLevel == 0 && !cellRef.mKey.empty())" the lock becomes UnbreakableLock and
the trap is dropped.

# The contents of a container

ContainerStore::fill of vendor/OpenMW-src/containerstore.cpp walks the NPCO lines of the CONT record and hands
each to addInitialItem, which is what leveled.expand_entry does (a line naming a LEVI list is rolled, a line of
count 0 adds nothing, a line of a list with Each and more than one unit is spread over that many rolls). The
generator is seeded per reference the way leveled.reference_seed does for the creatures of a cell, so the same
barrel holds the same things every time the cell loads.

Run from repo root for the survey over the ESMs of config/paths.json:
  venv/Scripts/python.exe tools/tes3tool/items.py
It writes runtime/cache/reports/items_survey.json and runtime/cache/reports/items_survey.txt.
"""
from __future__ import annotations

import json
import re
import struct
import sys
from collections import Counter
from pathlib import Path

from esm_reader import (
    CELL_FLAG_INTERIOR,
    get_cell_data_subrecord,
    get_cell_name,
    iter_subrecords,
    read_record,
)
from equipment import parse_armor, parse_clothing
import leveled as leveled_mod

REPORT_JSON = Path("runtime/cache/reports/items_survey.json")
REPORT_TXT = Path("runtime/cache/reports/items_survey.txt")
DEFAULT_ESMS = ("Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm")

# The carryable record types of stage 3. AMMO, ENCH and REPT exist in the format but Morrowind.esm has no
# records of them, and the roadmap stage 3 list does not name them.
ITEM_RECORD_TYPES = ("MISC", "WEAP", "ARMO", "CLOT", "BOOK", "INGR", "ALCH", "LIGH", "APPA", "LOCK", "PROB",
                     "REPA")
# The one data subrecord of every item record, by the loaders named in the module docstring.
DATA_SUBRECORDS = {"MISC": "MCDT", "WEAP": "WPDT", "ARMO": "AODT", "CLOT": "CTDT", "BOOK": "BKDT",
                   "INGR": "IRDT", "ALCH": "ALDT", "LIGH": "LHDT", "APPA": "AADT", "LOCK": "LKDT",
                   "PROB": "PBDT", "REPA": "RIDT"}
# The kind name the runtime and the report use for a record type.
RECORD_KINDS = {"MISC": "misc", "WEAP": "weapon", "ARMO": "armor", "CLOT": "clothing", "BOOK": "book",
                "INGR": "ingredient", "ALCH": "potion", "LIGH": "light", "APPA": "apparatus",
                "LOCK": "lockpick", "PROB": "probe", "REPA": "repair", "CONT": "container"}

# ESM::Weapon::Type of loadweap.hpp. The four negative values are the weapon types an actor can have without
# a weapon record; a WEAP record itself carries 0..13.
WEAPON_TYPES = {
    -4: "PickProbe", -3: "HandToHand", -2: "Spell", -1: "None",
    0: "ShortBladeOneHand", 1: "LongBladeOneHand", 2: "LongBladeTwoHand", 3: "BluntOneHand",
    4: "BluntTwoClose", 5: "BluntTwoWide", 6: "SpearTwoWide", 7: "AxeOneHand", 8: "AxeTwoHand",
    9: "MarksmanBow", 10: "MarksmanCrossbow", 11: "MarksmanThrown", 12: "Arrow", 13: "Bolt",
}
WEAPON_FLAGS = {"magical": 0x01, "silver": 0x02}
# ESM::Apparatus::AppaType of loadappa.hpp.
APPARATUS_TYPES = ["MortarPestle", "Alembic", "Calcinator", "Retort"]
# ESM::Light::Flags of loadligh.hpp. Carry is the one that makes a light an item at all.
LIGHT_FLAGS = {"dynamic": 0x001, "carry": 0x002, "negative": 0x004, "flicker": 0x008, "fire": 0x010,
               "off_by_default": 0x020, "flicker_slow": 0x040, "pulse": 0x080, "pulse_slow": 0x100}
LIGHT_FLAG_CARRY = LIGHT_FLAGS["carry"]
# ESM::Container::Flags of loadcont.hpp. Bit 0x8 is "Unknown" and the loader fails without it.
CONTAINER_FLAGS = {"organic": 0x01, "respawns": 0x02, "unknown": 0x08}
CONTAINER_FLAG_UNKNOWN = 0x08
# ESM::Book::BKDTstruct mSkillId is a Skill::SkillEnum of loadskil.hpp.
SKILL_NAMES = ["Block", "Armorer", "MediumArmor", "HeavyArmor", "BluntWeapon", "LongBlade", "Axe", "Spear",
               "Athletics", "Enchant", "Destruction", "Alteration", "Illusion", "Conjuration", "Mysticism",
               "Restoration", "Alchemy", "Unarmored", "Security", "Sneak", "Acrobatics", "LightArmor",
               "ShortBlade", "Marksman", "Mercantile", "Speechcraft", "HandToHand"]
# ESM::ENAMstruct of effectlist.hpp: short effect, signed char skill and attribute, four ints.
EFFECT_SIZE = 24
# cellref.hpp: "const int UnbreakableLock = std::numeric_limits<int>::max();"
UNBREAKABLE_LOCK = 2**31 - 1
# cellref.cpp clamps a reference scale: "cellRef.mScale = std::clamp(cellRef.mScale, 0.5f, 2.0f)".
SCALE_MIN, SCALE_MAX = 0.5, 2.0

# The nine exterior grids of the Seyda Neen island (the same range actor_survey.py and creature_survey.py use).
SEYDA_NEEN_MIN_X, SEYDA_NEEN_MAX_X = -3, -1
SEYDA_NEEN_MIN_Y, SEYDA_NEEN_MAX_Y = -10, -8
SEYDA_NEEN_PREFIX = "Seyda Neen"


class ItemError(Exception):
    """A record this module could not read."""


# --------------------------------------------------------------------------- helpers


def _string(payload: bytes) -> str:
    """Subrecord payload as a NUL terminated latin-1 string."""
    return payload.split(b"\x00")[0].decode("latin-1", errors="replace").strip()


def _text(payload: bytes) -> str:
    """A long text subrecord (a book page, a script): latin-1 up to the first NUL, newlines kept."""
    return payload.split(b"\x00")[0].decode("latin-1", errors="replace").strip()


def flags_named(value: int, table: dict) -> dict:
    """An int32 of flags as named booleans; the bits the header does not name stay in "other"."""
    named = {name: bool(value & bit) for name, bit in table.items()}
    named["value"] = value
    named["other"] = [f"0x{bit:08x}" for bit in _unnamed_bits(value, table.values())]
    return named


def _unnamed_bits(value: int, known) -> list:
    bits, other, bit = value, [], 1
    while bits:
        if bits & 1 and not any(known_bit & bit for known_bit in known):
            other.append(bit)
        bits >>= 1
        bit <<= 1
    return other


def model_path(model: str) -> str:
    """A record MODL as a mesh path: lower case, forward slashes and under meshes/."""
    return ("meshes/" + str(model or "").replace("\\", "/")).lower()


def icon_path(icon: str) -> str:
    """A record ITEX as an icon path: lower case, forward slashes and under textures/."""
    return ("textures/" + str(icon or "").replace("\\", "/")).lower()


# --------------------------------------------------------------------------- item records


def _item_base(rec_type: str) -> dict:
    return {"record": rec_type, "kind": RECORD_KINDS.get(rec_type, rec_type.lower()), "id": "", "name": "",
            "model": "", "icon": "", "script": "", "weight": 0.0, "value": 0}


def parse_misc(data: bytes) -> dict:
    """A MISC record: MCDT is float weight, int value, int isKey (loadmisc.hpp)."""
    rec = _item_base("MISC")
    rec["is_key"] = 0
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME":
            rec["id"] = _string(payload)
        elif sub_type == "FNAM":
            rec["name"] = _string(payload)
        elif sub_type == "MODL":
            rec["model"] = _string(payload)
        elif sub_type == "ITEX":
            rec["icon"] = _string(payload)
        elif sub_type == "SCRI":
            rec["script"] = _string(payload)
        elif sub_type == "MCDT" and len(payload) >= 12:
            weight, value, is_key = struct.unpack("<fii", payload[:12])
            rec["weight"], rec["value"], rec["is_key"] = weight, value, is_key
    return rec


def parse_weapon(data: bytes) -> dict:
    """A WEAP record: WPDT of loadweap.hpp, 32 bytes, and the ENAM enchantment id."""
    rec = _item_base("WEAP")
    rec.update({"type": -1, "type_name": "", "health": 0, "speed": 0.0, "reach": 0.0, "enchant": "",
                "enchant_points": 0, "damage": {"chop": [0, 0], "slash": [0, 0], "thrust": [0, 0]},
                "flags": {}})
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME":
            rec["id"] = _string(payload)
        elif sub_type == "FNAM":
            rec["name"] = _string(payload)
        elif sub_type == "MODL":
            rec["model"] = _string(payload)
        elif sub_type == "ITEX":
            rec["icon"] = _string(payload)
        elif sub_type == "SCRI":
            rec["script"] = _string(payload)
        elif sub_type == "ENAM":
            rec["enchant"] = _string(payload)
        elif sub_type == "WPDT" and len(payload) >= 32:
            # float mWeight, int mValue, short mType, unsigned short mHealth, float mSpeed, mReach,
            # unsigned short mEnchant, uchar chop[2], slash[2], thrust[2], int mFlags.
            (weight, value, item_type, health, speed, reach, enchant, c0, c1, s0, s1, t0, t1,
             flags) = struct.unpack("<fihhffHBBBBBBi", payload[:32])
            rec["weight"], rec["value"], rec["type"] = weight, value, item_type
            rec["health"], rec["speed"], rec["reach"] = health, speed, reach
            rec["enchant_points"] = enchant
            rec["damage"] = {"chop": [c0, c1], "slash": [s0, s1], "thrust": [t0, t1]}
            rec["flags"] = flags_named(flags, WEAPON_FLAGS)
    rec["type_name"] = WEAPON_TYPES.get(rec["type"], "")
    return rec


def parse_book(data: bytes) -> dict:
    """A BOOK record: BKDT of loadbook.hpp is weight, value, isScroll, skillId, enchant; TEXT is the page."""
    rec = _item_base("BOOK")
    rec.update({"is_scroll": 0, "skill": -1, "skill_name": "", "enchant": "", "enchant_points": 0,
                "text": ""})
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME":
            rec["id"] = _string(payload)
        elif sub_type == "FNAM":
            rec["name"] = _string(payload)
        elif sub_type == "MODL":
            rec["model"] = _string(payload)
        elif sub_type == "ITEX":
            rec["icon"] = _string(payload)
        elif sub_type == "SCRI":
            rec["script"] = _string(payload)
        elif sub_type == "ENAM":
            rec["enchant"] = _string(payload)
        elif sub_type == "TEXT":
            rec["text"] = _text(payload)
        elif sub_type == "BKDT" and len(payload) >= 20:
            weight, value, is_scroll, skill, enchant = struct.unpack("<fiiii", payload[:20])
            rec["weight"], rec["value"], rec["is_scroll"] = weight, value, is_scroll
            rec["skill"], rec["enchant_points"] = skill, enchant
    rec["skill_name"] = SKILL_NAMES[rec["skill"]] if 0 <= rec["skill"] < len(SKILL_NAMES) else ""
    return rec


def parse_ingredient(data: bytes) -> dict:
    """An INGR record: IRDT of loadingr.hpp is weight, value, four effects, four skills, four attributes.

    loadingr.cpp then fixes the record: an effect id that is not one of 85, 22, 17, 79, 74 loses its
    attribute, one that is not 89, 26, 21, 83, 78 loses its skill. "effects" keeps the raw ints, "fixed" the
    ones the game sees.
    """
    rec = _item_base("INGR")
    rec.update({"effects": [], "fixed": []})
    effects = skills = attributes = None
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME":
            rec["id"] = _string(payload)
        elif sub_type == "FNAM":
            rec["name"] = _string(payload)
        elif sub_type == "MODL":
            rec["model"] = _string(payload)
        elif sub_type == "ITEX":
            rec["icon"] = _string(payload)
        elif sub_type == "SCRI":
            rec["script"] = _string(payload)
        elif sub_type == "IRDT" and len(payload) >= 56:
            values = struct.unpack("<f" + "i" * 13, payload[:56])
            rec["weight"], rec["value"] = values[0], values[1]
            effects, skills, attributes = values[2:6], values[6:10], values[10:14]
    if effects is not None:
        rec["effects"] = [{"effect": effects[i], "skill": skills[i], "attribute": attributes[i]}
                          for i in range(4)]
        rec["fixed"] = [{"effect": effects[i],
                         "skill": skills[i] if effects[i] in (89, 26, 21, 83, 78) else -1,
                         "attribute": attributes[i] if effects[i] in (85, 22, 17, 79, 74) else -1}
                        for i in range(4)]
    return rec


def parse_effects(payloads: list) -> list:
    """The ENAM subrecords of an ALCH (or ENCH, SPEL) record as ESM::ENAMstruct of effectlist.hpp."""
    effects = []
    for payload in payloads:
        if len(payload) < EFFECT_SIZE:
            continue
        effect, skill, attribute, range_, area, duration, minimum, maximum = struct.unpack(
            "<hbbiiiii", payload[:EFFECT_SIZE])
        effects.append({"effect": effect, "skill": skill, "attribute": attribute, "range": range_,
                        "area": area, "duration": duration, "magnitude": [minimum, maximum]})
    return effects


def parse_potion(data: bytes) -> dict:
    """An ALCH record: ALDT of loadalch.hpp is weight, value, autoCalc; the icon hides in TEXT."""
    rec = _item_base("ALCH")
    rec.update({"auto_calc": 0, "effects": []})
    icon = ""
    effects = []
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME":
            rec["id"] = _string(payload)
        elif sub_type == "FNAM":
            rec["name"] = _string(payload)
        elif sub_type == "MODL":
            rec["model"] = _string(payload)
        elif sub_type == "TEXT":  # "not ITEX here for some reason" (loadalch.cpp)
            icon = _string(payload)
        elif sub_type == "ITEX":  # the Construction Set also writes ITEX; the loader reads TEXT
            icon = icon or _string(payload)
        elif sub_type == "SCRI":
            rec["script"] = _string(payload)
        elif sub_type == "ENAM":
            effects.append(payload)
        elif sub_type == "ALDT" and len(payload) >= 12:
            weight, value, auto_calc = struct.unpack("<fii", payload[:12])
            rec["weight"], rec["value"], rec["auto_calc"] = weight, value, auto_calc
    rec["icon"] = icon
    rec["effects"] = parse_effects(effects)
    return rec


def parse_light(data: bytes) -> dict:
    """A LIGH record: LHDT of loadligh.hpp is weight, value, time, radius, colour RGBA, flags.

    Only a light with the Carry flag (0x002, "Can be carried") is an item; the others are the lamps a cell
    places and the runtime draws as statics. "carryable" says which one it is.
    """
    rec = _item_base("LIGH")
    rec.update({"time": 0, "radius": 0, "color": [0, 0, 0], "flags": {}, "carryable": False, "sound": ""})
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME":
            rec["id"] = _string(payload)
        elif sub_type == "FNAM":
            rec["name"] = _string(payload)
        elif sub_type == "MODL":
            rec["model"] = _string(payload)
        elif sub_type == "ITEX":
            rec["icon"] = _string(payload)
        elif sub_type == "SCRI":
            rec["script"] = _string(payload)
        elif sub_type == "SNAM":
            rec["sound"] = _string(payload)
        elif sub_type == "LHDT" and len(payload) >= 24:
            # float mWeight, int mValue, int mTime, int mRadius, unsigned int mColor (RGBA), int mFlags.
            weight, value, time, radius = struct.unpack("<fiii", payload[:16])
            flags = struct.unpack("<i", payload[20:24])[0]
            rec["weight"], rec["value"], rec["time"], rec["radius"] = weight, value, time, radius
            rec["color"] = [payload[16], payload[17], payload[18]]
            rec["flags"] = flags_named(flags, LIGHT_FLAGS)
            rec["carryable"] = bool(flags & LIGHT_FLAG_CARRY)
    return rec


def parse_apparatus(data: bytes) -> dict:
    """An APPA record: AADT of loadappa.hpp is type, quality, weight, value."""
    rec = _item_base("APPA")
    rec.update({"type": -1, "type_name": "", "quality": 0.0})
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME":
            rec["id"] = _string(payload)
        elif sub_type == "FNAM":
            rec["name"] = _string(payload)
        elif sub_type == "MODL":
            rec["model"] = _string(payload)
        elif sub_type == "ITEX":
            rec["icon"] = _string(payload)
        elif sub_type == "SCRI":
            rec["script"] = _string(payload)
        elif sub_type == "AADT" and len(payload) >= 16:
            # int mType, float mQuality, float mWeight, int mValue.
            item_type, quality, weight, value = struct.unpack("<iffi", payload[:16])
            rec["type"], rec["quality"], rec["weight"], rec["value"] = item_type, quality, weight, value
    rec["type_name"] = APPARATUS_TYPES[rec["type"]] if 0 <= rec["type"] < len(APPARATUS_TYPES) else ""
    return rec


def _parse_tool(data: bytes, rec_type: str, sub: str, uses_first: bool) -> dict:
    """LOCK, PROB and REPA: weight, value and a quality/uses pair, in either order (loadlock.hpp,
    loadprob.hpp, loadrepa.hpp)."""
    rec = _item_base(rec_type)
    rec.update({"quality": 0.0, "uses": 0})
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME":
            rec["id"] = _string(payload)
        elif sub_type == "FNAM":
            rec["name"] = _string(payload)
        elif sub_type == "MODL":
            rec["model"] = _string(payload)
        elif sub_type == "ITEX":
            rec["icon"] = _string(payload)
        elif sub_type == "SCRI":
            rec["script"] = _string(payload)
        elif sub_type == sub and len(payload) >= 16:
            weight, value = struct.unpack("<fi", payload[:8])
            rec["weight"], rec["value"] = weight, value
            if uses_first:  # RIDT: "int mUses; float mQuality;"
                uses, quality = struct.unpack("if", payload[8:16])
                rec["uses"], rec["quality"] = uses, quality
            else:  # LKDT and PBDT: "float mQuality; int mUses;"
                quality, uses = struct.unpack("fi", payload[8:16])
                rec["quality"], rec["uses"] = quality, uses
    return rec


def parse_lockpick(data: bytes) -> dict:
    return _parse_tool(data, "LOCK", "LKDT", uses_first=False)


def parse_probe(data: bytes) -> dict:
    return _parse_tool(data, "PROB", "PBDT", uses_first=False)


def parse_repair(data: bytes) -> dict:
    return _parse_tool(data, "REPA", "RIDT", uses_first=True)


PARSERS = {
    "MISC": parse_misc, "WEAP": parse_weapon, "BOOK": parse_book, "INGR": parse_ingredient,
    "ALCH": parse_potion, "LIGH": parse_light, "APPA": parse_apparatus, "LOCK": parse_lockpick,
    "PROB": parse_probe, "REPA": parse_repair,
    "ARMO": parse_armor, "CLOT": parse_clothing,
}


def parse_item(data: bytes, rec_type: str) -> dict:
    """An item record of one of the twelve types."""
    parser = PARSERS.get(rec_type)
    if parser is None:
        raise ItemError(f"not an item record: {rec_type}")
    return parser(data)


def parse_container(data: bytes) -> dict:
    """A CONT record: name, model, script, the CNDT capacity, the FLAG flags and the NPCO contents.

    loadcont.hpp keeps CNDT as a float and asks "Not sure, might be max total weight allowed?"; the survey
    calls it capacity and keeps the number as it is. The contents are NPCO lines, not CNTO: see the module
    docstring.
    """
    rec = {"record": "CONT", "kind": "container", "id": "", "name": "", "model": "", "icon": "",
           "script": "", "capacity": 0.0, "flags": {}, "organic": False, "respawns": False, "contents": []}
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME":
            rec["id"] = _string(payload)
        elif sub_type == "FNAM":
            rec["name"] = _string(payload)
        elif sub_type == "MODL":
            rec["model"] = _string(payload)
        elif sub_type == "SCRI":
            rec["script"] = _string(payload)
        elif sub_type == "CNDT" and len(payload) >= 4:
            rec["capacity"] = struct.unpack("<f", payload[:4])[0]
        elif sub_type == "FLAG" and len(payload) >= 4:
            value = struct.unpack("<i", payload[:4])[0]
            rec["flags"] = flags_named(value, CONTAINER_FLAGS)
            rec["organic"] = bool(value & CONTAINER_FLAGS["organic"])
            rec["respawns"] = bool(value & CONTAINER_FLAGS["respawns"])
        elif sub_type == "NPCO" and len(payload) >= 8:
            count = struct.unpack("<i", payload[:4])[0]
            rec["contents"].append({"count": count, "id": _string(payload[4:])})
    return rec


def parse_activator(data: bytes) -> dict:
    """An ACTI record: id, name, model, script (loadacti.hpp). Not an item, but the other thing a cell makes
    activatable, so the survey counts it."""
    rec = {"record": "ACTI", "kind": "activator", "id": "", "name": "", "model": "", "script": ""}
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME":
            rec["id"] = _string(payload)
        elif sub_type == "FNAM":
            rec["name"] = _string(payload)
        elif sub_type == "MODL":
            rec["model"] = _string(payload)
        elif sub_type == "SCRI":
            rec["script"] = _string(payload)
    return rec


# --------------------------------------------------------------------------- cell references


def parse_cell_references(cell_data: bytes) -> list:
    """The FRMR references of a CELL record, with every field cellref.cpp reads.

    Deleted references are dropped, as the runtime does. A reference that starts with a NAM0 subrecord is a
    "temp refs" marker (the comment of cellref.cpp) and the marker is not part of the reference.
    """
    subs = list(iter_subrecords(cell_data))
    refs = []
    index = 0
    while index < len(subs):
        sub_type, payload = subs[index]
        if sub_type != "FRMR":
            index += 1
            continue
        ref = {"refnum": struct.unpack("<I", payload[:4])[0] if len(payload) >= 4 else 0, "base_id": "",
               "pos": [0.0, 0.0, 0.0], "rot": [0.0, 0.0, 0.0], "scale": 1.0, "owner": "",
               "global_variable": "", "soul": "", "faction": "", "faction_rank": 0, "charge": None,
               "enchant_charge": None, "gold_value": 0, "teleport": False, "door_dest": None,
               "dest_cell": "", "lock_level": 0, "key": "", "trap": "", "reference_blocked": -1,
               "deleted": False}
        index += 1
        while index < len(subs) and subs[index][0] != "FRMR":
            name, value = subs[index]
            if name == "NAME":
                ref["base_id"] = _string(value)
            elif name == "DATA" and len(value) >= 24:
                ref["pos"] = list(struct.unpack("<3f", value[:12]))
                ref["rot"] = list(struct.unpack("<3f", value[12:24]))
            elif name == "XSCL" and len(value) >= 4:
                scale = struct.unpack("<f", value[:4])[0]
                ref["scale"] = min(max(scale, SCALE_MIN), SCALE_MAX)
                ref["scale_stored"] = scale
            elif name == "ANAM":
                ref["owner"] = _string(value)
            elif name == "BNAM":
                ref["global_variable"] = _string(value)
            elif name == "XSOL":
                ref["soul"] = _string(value)
            elif name == "CNAM":
                ref["faction"] = _string(value)
            elif name == "INDX" and len(value) >= 4:
                ref["faction_rank"] = struct.unpack("<i", value[:4])[0]
            elif name == "XCHG" and len(value) >= 4:
                ref["enchant_charge"] = struct.unpack("<f", value[:4])[0]
            elif name == "INTV" and len(value) >= 4:
                ref["charge"] = struct.unpack("<i", value[:4])[0]
            elif name == "NAM9" and len(value) >= 4:
                ref["gold_value"] = struct.unpack("<i", value[:4])[0]
            elif name == "DODT" and len(value) >= 24:
                ref["door_dest"] = {"pos": list(struct.unpack("<3f", value[:12])),
                                    "rot": list(struct.unpack("<3f", value[12:24]))}
                ref["teleport"] = True
            elif name == "DNAM":
                ref["dest_cell"] = _string(value)
            elif name == "FLTV" and len(value) >= 4:
                # cellref.cpp reads the subrecord named FLTV into an int: the lock level of the file is an int.
                ref["lock_level"] = struct.unpack("<i", value[:4])[0]
            elif name == "KNAM":
                ref["key"] = _string(value)
            elif name == "TNAM":
                ref["trap"] = _string(value)
            elif name == "UNAM" and value:
                ref["reference_blocked"] = value[0]
            elif name == "DELE":
                ref["deleted"] = True
            index += 1
        if ref["deleted"] or not ref["base_id"]:
            continue
        # cellref.cpp: a reference with a key but no lock level is locked for good, and loses its trap.
        if ref["lock_level"] == 0 and ref["key"]:
            ref["lock_level"] = UNBREAKABLE_LOCK
            ref["trap"] = ""
        refs.append(ref)
    return refs


def classify_ref(base_id: str, records: dict) -> str:
    """What a reference names: item, container, activator, light (a LIGH without Carry), leveled-item,
    leveled-creature, actor, static, door, flora, or other."""
    key = base_id.lower()
    if key in records["items"]:
        return "item"
    if key in records["containers"]:
        return "container"
    if key in records["activators"]:
        return "activator"
    if key in records["lights_static"]:
        return "light"
    if key in records["leveled_items"]:
        return "leveled-item"
    if key in records["leveled_creatures"]:
        return "leveled-creature"
    if key in records["actors"]:
        return "actor"
    if key in records["statics"]:
        return "static"
    if key in records["doors"]:
        return "door"
    if key in records["flora"]:
        return "flora"
    return "other"


# --------------------------------------------------------------------------- container contents


def container_contents(container: dict, store, level: int = leveled_mod.PLAYER_LEVEL_NEW_GAME,
                       rng=None) -> tuple:
    """What a container really holds: (the items stacked by id, one row per roll).

    ContainerStore::fill of containerstore.cpp over the NPCO lines of the CONT record; leveled.expand_inventory
    does the rolling (a line naming a LEVI list is resolved with the rule of levelledlist.hpp, a line of count
    0 adds nothing, a line of a list with Each and more than one unit is spread over that many rolls).
    """
    rng = rng or leveled_mod.Rng(0)
    picks = []
    merged = []
    for entry in container["contents"]:
        for picked in leveled_mod.expand_entry(entry, store, level, rng):
            picks.append(picked)
            if picked["kind"] != leveled_mod.KIND_ITEM or not picked["id"]:
                continue
            for existing in merged:
                if existing["id"].lower() == picked["id"].lower():
                    existing["count"] += picked["count"]
                    break
            else:
                merged.append({"id": picked["id"], "count": picked["count"]})
    return merged, picks


def container_weight(container: dict, items: dict, store, level: int = leveled_mod.PLAYER_LEVEL_NEW_GAME,
                     rng=None) -> float:
    """The weight of a resolved container (ContainerStore::getWeight sums the weight of every item)."""
    merged, _ = container_contents(container, store, level, rng)
    total = 0.0
    for entry in merged:
        item = items.get(entry["id"].lower())
        if item is not None:
            total += float(item.get("weight") or 0.0) * entry["count"]
    return total


# --------------------------------------------------------------------------- the load order


def _record_id(data: bytes) -> str:
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME":
            return _string(payload)
    return ""


def scan_records(esm_path: Path) -> dict:
    """Every item, container, activator and leveled record of one file, plus the record counts.

    A LIGH record only joins "items" when it carries the Carry flag; without it the record is a lamp and lands
    in "lights_static" instead.
    """
    found = {"items": {}, "containers": {}, "activators": {}, "lights_static": {}, "leveled_items": {},
             "leveled_creatures": {}, "actors": {}, "statics": {}, "doors": {}, "flora": {},
             "counts": Counter(), "lights_total": 0, "lights_carryable": 0}
    with open(esm_path, "rb") as f:
        while True:
            rec = read_record(f)
            if not rec:
                break
            rec_type, _, data = rec
            found["counts"][rec_type] += 1
            if rec_type in PARSERS:
                parsed = parse_item(data, rec_type)
                if not parsed["id"]:
                    continue
                if rec_type == "LIGH":
                    found["lights_total"] += 1
                    if not parsed["carryable"]:
                        found["lights_static"][parsed["id"].lower()] = parsed
                        continue
                    found["lights_carryable"] += 1
                found["items"][parsed["id"].lower()] = parsed
            elif rec_type == "CONT":
                parsed = parse_container(data)
                if parsed["id"]:
                    found["containers"][parsed["id"].lower()] = parsed
            elif rec_type == "ACTI":
                parsed = parse_activator(data)
                if parsed["id"]:
                    found["activators"][parsed["id"].lower()] = parsed
            elif rec_type == "LEVI":
                parsed = leveled_mod.parse_leveled_item(data)
                if parsed["id"]:
                    found["leveled_items"][parsed["id"].lower()] = parsed
            elif rec_type == "LEVC":
                parsed = leveled_mod.parse_leveled_creature(data)
                if parsed["id"]:
                    found["leveled_creatures"][parsed["id"].lower()] = parsed
            elif rec_type in ("NPC_", "CREA"):
                rec_id = _record_id(data)
                if rec_id:
                    found["actors"][rec_id.lower()] = rec_type
            elif rec_type == "STAT":
                rec_id = _record_id(data)
                if rec_id:
                    found["statics"][rec_id.lower()] = "STAT"
            elif rec_type == "DOOR":
                rec_id = _record_id(data)
                if rec_id:
                    found["doors"][rec_id.lower()] = "DOOR"
            elif rec_type == "FLOR":
                rec_id = _record_id(data)
                if rec_id:
                    found["flora"][rec_id.lower()] = "FLOR"
    return found


def merge_records(scans: list) -> dict:
    """The records of the load order in one set of maps: a later file replaces a record of the same id."""
    merged = {"items": {}, "containers": {}, "activators": {}, "lights_static": {}, "leveled_items": {},
              "leveled_creatures": {}, "actors": {}, "statics": {}, "doors": {}, "flora": {}}
    for scan in scans:
        for name, table in merged.items():
            table.update(scan[name])
    return merged


def item_store(records: dict) -> leveled_mod.ItemStore:
    """The store a leveled item list resolves against: the items and the LEVI lists of the load order."""
    return leveled_mod.ItemStore(items=records["items"], lists=records["leveled_items"])


def cell_key(name: str, grid) -> str:
    """The key of a cell in the seed of its references: "x,y" outside, the name inside (leveled.cell_key)."""
    return leveled_mod.cell_key(grid, name)


def scan_cells(esm_path: Path, records: dict, detail=None, wanted=None) -> dict:
    """Every CELL reference of one file, classified with the records of the load order.

    detail(cell_key, name, grid) decides which cells are kept in full (the Seyda Neen list of the survey);
    wanted is a set of lower-cased base ids to look for in every cell (the containers of Fargoth's ring).
    """
    store = item_store(records)
    stats = {"cells_exterior": 0, "cells_interior": 0, "refs": 0, "kinds": Counter(),
             "refs_by_record": Counter(), "locked": 0, "owned": 0, "with_key": 0, "with_trap": 0,
             "with_charge": 0, "with_enchant_charge": 0, "gold_refs": 0, "scaled": 0, "faction_owned": 0,
             "containers": 0, "items": 0, "activators": 0, "detail": {}, "wanted": {}}
    with open(esm_path, "rb") as f:
        while True:
            rec = read_record(f)
            if not rec:
                break
            rec_type, _, data = rec
            if rec_type != "CELL":
                continue
            header = get_cell_data_subrecord(data) or (0, 0, 0)
            interior = bool(header[0] & CELL_FLAG_INTERIOR)
            name = get_cell_name(data)
            grid = None if interior else (header[1], header[2])
            stats["cells_interior" if interior else "cells_exterior"] += 1
            key = cell_key(name, grid)
            keep = detail is not None and detail(name, grid)
            for ref in parse_cell_references(data):
                stats["refs"] += 1
                kind = classify_ref(ref["base_id"], records)
                stats["kinds"][kind] += 1
                record_type = records["items"].get(ref["base_id"].lower(), {}).get("record") or \
                    records["containers"].get(ref["base_id"].lower(), {}).get("record") or "none"
                stats["refs_by_record"][record_type] += 1
                if ref["lock_level"]:
                    stats["locked"] += 1
                if ref["owner"]:
                    stats["owned"] += 1
                if ref["faction"]:
                    stats["faction_owned"] += 1
                if ref["key"]:
                    stats["with_key"] += 1
                if ref["trap"]:
                    stats["with_trap"] += 1
                if ref["charge"] is not None:
                    stats["with_charge"] += 1
                if ref["enchant_charge"] is not None:
                    stats["with_enchant_charge"] += 1
                if ref["gold_value"]:
                    stats["gold_refs"] += 1
                if ref["scale"] != 1.0:
                    stats["scaled"] += 1
                if ref["base_id"].lower() in (wanted or ()):
                    stats["wanted"].setdefault(ref["base_id"].lower(), []).append(
                        {"file": esm_path.name, "cell": name or f"{grid[0]},{grid[1]}", "refnum": ref["refnum"],
                         "lock_level": ref["lock_level"], "key": ref["key"], "trap": ref["trap"],
                         "owner": ref["owner"], "pos": ref["pos"]})
                if not keep:
                    continue
                entry = describe_ref(ref, records)
                if kind == "container":
                    stats["containers"] += 1
                    rng = leveled_mod.Rng(leveled_mod.reference_seed(key, str(ref["refnum"])))
                    container = records["containers"][ref["base_id"].lower()]
                    merged, picks = container_contents(container, store, rng=rng)
                    entry["contents"] = merged
                    entry["raw"] = container["contents"]
                    entry["leveled"] = [pick for pick in picks if pick["list"]]
                    entry["capacity"] = container["capacity"]
                    entry["organic"] = container["organic"]
                    entry["respawns"] = container["respawns"]
                    entry["script"] = container["script"]
                    entry["model"] = model_path(container["model"])
                    entry["display"] = container["name"] or container["id"]
                elif kind == "item":
                    stats["items"] += 1
                cell_entry = stats["detail"].setdefault(key, {"cell": name, "grid": list(grid) if grid else None,
                                                              "interior": interior, "containers": [],
                                                              "items": [], "activators": [], "other": 0})
                if kind == "container":
                    cell_entry["containers"].append(entry)
                elif kind == "item":
                    cell_entry["items"].append(entry)
                elif kind == "activator":
                    cell_entry["activators"].append(entry)
                else:
                    cell_entry["other"] += 1
    return stats


def describe_ref(ref: dict, records: dict) -> dict:
    """One reference as the survey reports it: what it is, and the fields of stage 3."""
    key = ref["base_id"].lower()
    record = records["items"].get(key) or records["containers"].get(key) or records["activators"].get(key)
    out = {"refnum": ref["refnum"], "base_id": ref["base_id"],
           "record": (record or {}).get("record", ""), "display": (record or {}).get("name")
           or ref["base_id"], "model": model_path((record or {}).get("model", "")),
           "pos": ref["pos"], "scale": ref["scale"], "owner": ref["owner"], "key": ref["key"],
           "trap": ref["trap"], "lock_level": ref["lock_level"], "charge": ref["charge"],
           "enchant_charge": ref["enchant_charge"], "gold_value": ref["gold_value"],
           "faction": ref["faction"], "faction_rank": ref["faction_rank"], "soul": ref["soul"],
           "global_variable": ref["global_variable"]}
    if record is not None and record.get("record") == "LIGH":
        out["light"] = {"radius": record["radius"], "color": record["color"], "time": record["time"]}
    if record is not None and record.get("enchant"):
        out["enchant"] = record["enchant"]
    return out


# --------------------------------------------------------------------------- the ring: a quest item by name

# The result script of a dialogue INFO names the item it takes or gives: the reply that finishes the ring of
# Fargoth (topic "ring") reads 'Journal MS_FargothRing 100 | additem "ring_keley" 1 | player->removeitem
# "ring_keley" 1 | ...'.
ITEM_IN_SCRIPT = re.compile(r'\b(?:additem|removeitem)\s+"([^"]+)"', re.IGNORECASE)


def quest_clues(esm_path: Path, needle: str) -> dict:
    """How the item of a quest is found in the dialogue, and which ids its scripts name.

    Three routes, in this order:

    1. the item records themselves: a MISC or CLOT whose id or name holds `needle`. For "Fargoth" there is
       none - the ring of the quest is the CLOT "ring_keley", named "Engraved Ring of Healing";
    2. the topics: DIAL records whose id holds `needle` ("MS_FargothRing", "Fargoth's hiding place");
    3. the lines of the quest: every INFO whose result script (BNAM) writes one of those topics to the journal
       - "Journal MS_FargothRing 100" - plus the INFOs that sit under one of those topics (loadinfo.hpp: "A
       series of these follow after DIAL records"). The item ids those scripts add or remove are the items of
       the quest, whether or not the topic of the line carries the name of the quest.
    """
    needle_lower = needle.lower()
    topics = []
    item_records = []
    current = ""
    hits = []
    for pass_number in (1, 2):
        with open(esm_path, "rb") as f:
            while True:
                rec = read_record(f)
                if not rec:
                    break
                rec_type, _, data = rec
                if rec_type == "DIAL":
                    current = _record_id(data)
                    if pass_number == 1 and needle_lower in current.lower() and current not in topics:
                        topics.append(current)
                elif rec_type in PARSERS and pass_number == 1:
                    rec_id = _record_id(data)
                    name = ""
                    for sub_type, payload in iter_subrecords(data):
                        if sub_type == "FNAM":
                            name = _string(payload)
                    if needle_lower in rec_id.lower() or needle_lower in name.lower():
                        item_records.append({"record": rec_type, "id": rec_id, "name": name})
                elif rec_type == "INFO" and pass_number == 2 and topics:
                    script = ""
                    for sub_type, payload in iter_subrecords(data):
                        if sub_type == "BNAM":
                            script = _text(payload)
                    if not script:
                        continue
                    script_lower = script.lower()
                    mentioned = [topic for topic in topics if topic.lower() in script_lower]
                    if current.lower() not in [topic.lower() for topic in topics] and not mentioned:
                        continue
                    ids = [match.group(1) for match in ITEM_IN_SCRIPT.finditer(script)]
                    hits.append({"topic": current, "mentioned": mentioned, "script": script,
                                 "item_ids": ids})
    ids = Counter()
    for hit in hits:
        for rec_id in hit["item_ids"]:
            ids[rec_id] += 1
    return {"needle": needle, "topics": topics, "item_records_matching_needle": item_records,
            "dialogue_lines": [{"topic": hit["topic"], "mentioned": hit["mentioned"],
                                "item_ids": hit["item_ids"], "script": hit["script"]} for hit in hits],
            "script_item_ids": sorted(ids.items())}


def find_item_places(item_id: str, records: dict, cell_scans: dict) -> dict:
    """Where an item is: the containers whose contents name it, and the cells that reference those containers.

    `cell_scans` is the answer of scan_cells for each file, with wanted set to the containers of the item.
    """
    key = item_id.lower()
    holders = []
    for container in records["containers"].values():
        for entry in container["contents"]:
            if entry["id"].lower() == key:
                holders.append({"container": container["id"], "count": entry["count"],
                                "name": container["name"] or container["id"]})
    places = []
    for stats in cell_scans.values():
        for holder in holders:
            places.extend(stats["wanted"].get(holder["container"].lower(), []))
    return {"id": item_id, "holders": holders, "places": places}


# --------------------------------------------------------------------------- the survey


def seyda_neen_detail(name: str, grid) -> bool:
    """Whether a cell belongs to Seyda Neen: the thirteen interiors of the town or one of the nine grids of
    its island (the same range creature_survey.py counts)."""
    if grid is None:
        return name.lower().startswith(SEYDA_NEEN_PREFIX.lower())
    return (SEYDA_NEEN_MIN_X <= grid[0] <= SEYDA_NEEN_MAX_X
            and SEYDA_NEEN_MIN_Y <= grid[1] <= SEYDA_NEEN_MAX_Y)


def survey(data_dir: Path, esms=DEFAULT_ESMS, quest_needle: str = "Fargoth") -> dict:
    """The item records, the containers and the references of the ESMs of the load order."""
    esm_paths = [Path(data_dir) / name for name in esms]
    scans = [scan_records(path) for path in esm_paths]
    records = merge_records(scans)

    # First the records, so the ring's containers are known before the cells are walked. The quest item is the
    # id named by a dialogue line that writes the journal of the quest itself (the line of the topic "ring"
    # reads 'Journal MS_FargothRing 100 | additem "ring_keley" 1 | ...'): the other ids the quest's lines hand
    # out - Gold_001 - are pay, not the item of the quest.
    clues = quest_clues(esm_paths[0], quest_needle)
    named = [rec_id for hit in clues["dialogue_lines"] if hit["mentioned"] for rec_id in hit["item_ids"]]
    if not named:
        named = [rec_id for rec_id, _ in clues["script_item_ids"]]
    ring_ids = []
    for rec_id in named:
        if rec_id.lower() in records["items"] and rec_id not in ring_ids:
            ring_ids.append(rec_id)
    wanted = set()
    for rec_id in ring_ids:
        for container_id, container in records["containers"].items():
            if any(entry["id"].lower() == rec_id.lower() for entry in container["contents"]):
                wanted.add(container_id)

    cell_scans = {}
    for path in esm_paths:
        cell_scans[path.name] = scan_cells(path, records, detail=seyda_neen_detail, wanted=wanted)

    per_file = {}
    for path, scan in zip(esm_paths, scans):
        stats = cell_scans[path.name]
        per_file[path.name] = {
            "records": {rec_type: scan["counts"].get(rec_type, 0) for rec_type in ITEM_RECORD_TYPES},
            "containers": scan["counts"].get("CONT", 0),
            "activators": scan["counts"].get("ACTI", 0),
            "leveled_item_lists": scan["counts"].get("LEVI", 0),
            "lights_total": scan["lights_total"], "lights_carryable": scan["lights_carryable"],
            "lights_static_records": len(scan["lights_static"]),
            "cells_exterior": stats["cells_exterior"], "cells_interior": stats["cells_interior"],
            "refs": stats["refs"], "kinds": dict(stats["kinds"]),
            "refs_by_record": {rec_type: count for rec_type, count in stats["refs_by_record"].items()},
            "locked": stats["locked"], "owned": stats["owned"], "faction_owned": stats["faction_owned"],
            "with_key": stats["with_key"], "with_trap": stats["with_trap"],
            "with_charge": stats["with_charge"], "with_enchant_charge": stats["with_enchant_charge"],
            "gold_refs": stats["gold_refs"], "scaled": stats["scaled"],
            "detail_containers": sum(len(cell["containers"]) for cell in stats["detail"].values()),
            "detail_items": sum(len(cell["items"]) for cell in stats["detail"].values()),
            "detail_activators": sum(len(cell["activators"]) for cell in stats["detail"].values()),
            "detail_cells": len(stats["detail"]),
        }

    merged_items = records["items"]
    contents = Counter()
    empty_containers = 0
    leveled_lines = 0
    organic = 0
    respawning = 0
    scripted = 0
    for container in records["containers"].values():
        if not container["contents"]:
            empty_containers += 1
        if container["organic"]:
            organic += 1
        if container["respawns"]:
            respawning += 1
        if container["script"]:
            scripted += 1
        for entry in container["contents"]:
            contents[entry["id"].lower()] += entry["count"]
            if entry["id"].lower() in records["leveled_items"]:
                leveled_lines += 1
    ring = {}
    for rec_id in ring_ids:
        record = records["items"].get(rec_id.lower())
        if record is None:
            continue
        ring[rec_id] = {"record": record["record"], "name": record["name"], "kind": record["kind"],
                        "weight": record["weight"], "value": record["value"],
                        "script": record.get("script", ""), "enchant": record.get("enchant", ""),
                        "model": model_path(record["model"]), "icon": icon_path(record.get("icon", "")),
                        "places": find_item_places(rec_id, records, cell_scans)}

    summary = {
        "esms": [path.name for path in esm_paths],
        "per_file": per_file,
        "merged": {
            "items": len(merged_items),
            "by_type": {rec_type: sum(1 for item in merged_items.values() if item["record"] == rec_type)
                        for rec_type in ITEM_RECORD_TYPES},
            "by_kind": dict(sorted(Counter(item["kind"] for item in merged_items.values()).items())),
            "named": sum(1 for item in merged_items.values() if item["name"] and item["name"] != item["id"]),
            "with_script": sum(1 for item in merged_items.values() if item.get("script")),
            "with_icon": sum(1 for item in merged_items.values() if item.get("icon")),
            "with_model": sum(1 for item in merged_items.values() if item.get("model")),
            "keys": sum(1 for item in merged_items.values()
                        if item["record"] == "MISC" and item.get("is_key")),
            "misc_not_key": sum(1 for item in merged_items.values()
                                if item["record"] == "MISC" and not item.get("is_key")),
            "containers": len(records["containers"]), "containers_empty": empty_containers,
            "containers_organic": organic, "containers_respawning": respawning,
            "containers_scripted": scripted,
            "container_lines": sum(len(c["contents"]) for c in records["containers"].values()),
            "container_lines_leveled": leveled_lines,
            "container_lines_negative": sum(1 for c in records["containers"].values()
                                            for e in c["contents"] if e["count"] < 0),
            "container_lines_zero": sum(1 for c in records["containers"].values()
                                        for e in c["contents"] if e["count"] == 0),
            "activators": len(records["activators"]),
            "activators_scripted": sum(1 for a in records["activators"].values() if a["script"]),
            "leveled_item_lists": len(records["leveled_items"]),
            "lights_static_records": len(records["lights_static"]),
            "top_container_items": contents.most_common(20),
        },
        "seyda_neen": _seyda_neen(cell_scans[esm_paths[0].name]),
        "quest": {"needle": quest_needle, "clues": clues, "items": ring},
    }
    return summary


def _seyda_neen(stats: dict) -> dict:
    """The Seyda Neen cells of the first ESM: containers with their contents, items lying around."""
    cells = []
    for key in sorted(stats["detail"]):
        cell = stats["detail"][key]
        cells.append({
            "key": key, "name": cell["cell"], "grid": cell["grid"], "interior": cell["interior"],
            "containers": cell["containers"], "items": cell["items"], "activators": cell["activators"],
            "other_refs": cell["other"],
        })
    return {"cells": len(cells),
            "containers": sum(len(cell["containers"]) for cell in cells),
            "items": sum(len(cell["items"]) for cell in cells),
            "activators": sum(len(cell["activators"]) for cell in cells),
            "locked_refs": sum(1 for cell in cells for entry in cell["containers"] + cell["items"]
                               if entry["lock_level"]),
            "owned_refs": sum(1 for cell in cells for entry in cell["containers"] + cell["items"]
                              if entry["owner"]),
            "cell_list": [{"key": cell["key"], "name": cell["name"], "grid": cell["grid"],
                           "interior": cell["interior"], "containers": len(cell["containers"]),
                           "items": len(cell["items"]), "activators": len(cell["activators"]),
                           "other": cell["other_refs"]} for cell in cells],
            "detail": cells}


# --------------------------------------------------------------------------- the report


def report_lines(summary: dict) -> list:
    """The survey as text: counts per type, the Seyda Neen containers, and where the ring is."""
    merged = summary["merged"]
    per_type = ", ".join(f"{type_name} {merged['by_type'][type_name]}" for type_name in ITEM_RECORD_TYPES)
    lines = ["# Items and containers (roadmap stage 3)", ""]
    lines += [f"- The load order ({', '.join(summary['esms'])}) has {merged['items']} carryable items over "
              f"{per_type}; "
              f"{merged['containers']} containers, {merged['activators']} activators, "
              f"{merged['leveled_item_lists']} leveled item lists, "
              f"{merged['lights_static_records']} non-carryable lights.",
              "- Tribunal.esm and Bloodmoon.esm are counted separately below and only add records to the maps "
              "of the load order.", ""]
    lines += ["", "## Records per file", "", "| file | " + " | ".join(ITEM_RECORD_TYPES)
              + " | CONT | ACTI | LEVI | lights (carryable/total) |", "| --- | " + " | ".join(
                  ["---"] * (len(ITEM_RECORD_TYPES) + 4)) + " |"]
    for name, stats in summary["per_file"].items():
        lines.append(f"| {name} | " + " | ".join(str(stats["records"][rec_type])
                                                 for rec_type in ITEM_RECORD_TYPES)
                     + f" | {stats['containers']} | {stats['activators']} | {stats['leveled_item_lists']} "
                     f"| {stats['lights_carryable']}/{stats['lights_total']} |")
    lines += ["", "## References per file", "", "| file | refs | items | containers | activators | lights "
              "(static) | leveled items | actors | statics | locked | owned | key | trap | charge | gold |",
              "| --- | " + " | ".join(["---"] * 14) + " |"]
    for name, stats in summary["per_file"].items():
        kinds = stats["kinds"]
        lines.append(f"| {name} | {stats['refs']} | {kinds.get('item', 0)} | {kinds.get('container', 0)} | "
                     f"{kinds.get('activator', 0)} | {kinds.get('light', 0)} | "
                     f"{kinds.get('leveled-item', 0)} | {kinds.get('actor', 0)} | {kinds.get('static', 0)} | "
                     f"{stats['locked']} | {stats['owned']} | {stats['with_key']} | {stats['with_trap']} | "
                     f"{stats['with_charge']} | {stats['gold_refs']} |")
    lines += ["", "## Containers", "",
              f"{merged['containers']} CONT records, {merged['container_lines']} NPCO lines "
              f"({merged['container_lines_leveled']} naming a leveled item list, "
              f"{merged['container_lines_zero']} of count 0, "
              f"{merged['container_lines_negative']} with a negative count); "
              f"{merged['containers_empty']} are empty, {merged['containers_organic']} are organic, "
              f"{merged['containers_respawning']} respawn, {merged['containers_scripted']} carry a script.",
              "", "| item id | total count in containers |", "| --- | --- |"]
    lines += [f"| {item_id} | {count} |" for item_id, count in merged["top_container_items"]]

    seyda = summary["seyda_neen"]
    lines += ["", "## Seyda Neen", "",
              f"{seyda['cells']} cells (the town's interiors and the nine grids of its island), "
              f"{seyda['containers']} containers, {seyda['items']} items lying around, "
              f"{seyda['activators']} activators, {seyda['locked_refs']} of them locked, "
              f"{seyda['owned_refs']} owned.", ""]
    for cell in seyda["detail"]:
        title = cell["name"] or f"{cell['grid'][0]},{cell['grid'][1]}"
        lines += [f"### {title} ({'interior' if cell['interior'] else 'exterior'})", ""]
        for entry in cell["containers"]:
            flags = []
            if entry["organic"]:
                flags.append("organic")
            if entry["respawns"]:
                flags.append("respawns")
            lock = f", locked {entry['lock_level']}" if entry["lock_level"] else ""
            key = f", key {entry['key']}" if entry["key"] else ""
            trap = f", trap {entry['trap']}" if entry["trap"] else ""
            owner = f", owner {entry['owner']}" if entry["owner"] else ""
            lines.append(f"- container {entry['base_id']} \"{entry['display']}\"{owner}{lock}{key}{trap}"
                         f"{' [' + ','.join(flags) + ']' if flags else ''}")
            if not entry["contents"]:
                lines.append("    (empty)")
            for item in entry["contents"]:
                lines.append(f"    {item['count']:>4} x {item['id']}")
            for pick in entry["leveled"]:
                lines.append(f"    list {pick['list']} x{pick['count']} -> "
                             f"{pick['id'] or 'nothing'} ({pick['kind']})")
        for entry in cell["items"]:
            extra = []
            if entry["owner"]:
                extra.append(f"owner {entry['owner']}")
            if entry["lock_level"]:
                extra.append(f"locked {entry['lock_level']}")
            if entry["key"]:
                extra.append(f"key {entry['key']}")
            if entry["charge"] is not None:
                extra.append(f"charge {entry['charge']}")
            if entry["enchant_charge"] is not None:
                extra.append(f"enchant charge {entry['enchant_charge']}")
            if entry["gold_value"]:
                extra.append(f"gold {entry['gold_value']}")
            lines.append(f"- item {entry['base_id']} ({entry['record']}) \"{entry['display']}\""
                         + (f" - {', '.join(extra)}" if extra else ""))
        for entry in cell["activators"]:
            lines.append(f"- activator {entry['base_id']} \"{entry['display']}\"")
        lines.append("")

    quest = summary["quest"]
    lines += ["", f"## The ring of {quest['needle']}", "",
              f"Three routes were tried. The item records themselves: "
              + (f"{len(quest['clues']['item_records_matching_needle'])} record(s) whose id or name holds "
                 f"\"{quest['needle']}\""
                 if quest["clues"]["item_records_matching_needle"] else
                 f"no item record has \"{quest['needle']}\" in its id or name") + ". "
              "The topics: the DIAL ids " + ", ".join(quest["clues"]["topics"]) + ". "
              "The lines: every INFO whose result script (BNAM) writes one of those topics to the journal. "
              "The item ids those scripts add or remove: " + ", ".join(f"{name} ({count})" for name, count in
                                                                       quest["clues"]["script_item_ids"]) + "."]
    for rec_id, info in quest["items"].items():
        lines += ["", f"{rec_id}: {info['record']} \"{info['name']}\", {info['kind']}, weight "
                      f"{info['weight']}, value {info['value']}, script {info['script'] or 'none'}, enchant "
                      f"{info['enchant'] or 'none'}.", "", "the dialogue line that names it:", ""]
        for hit in quest["clues"]["dialogue_lines"]:
            if rec_id in hit["item_ids"]:
                script = " | ".join(part.strip() for part in hit["script"].splitlines() if part.strip())
                lines.append(f"- topic {hit['topic']}, journal {', '.join(hit['mentioned'])}: {script}")
        lines += ["", "in the containers:", ""]
        for holder in info["places"]["holders"]:
            lines.append(f"- {holder['container']} \"{holder['name']}\" x{holder['count']}")
        lines += ["", "which the cells place at:", ""]
        for place in info["places"]["places"]:
            pos = place["pos"]
            lines.append(f"- {place['file']}, cell {place['cell']}, ref 0x{place['refnum']:06x} at "
                         f"({pos[0]:.1f}, {pos[1]:.1f}, {pos[2]:.1f})"
                         + (f", locked {place['lock_level']}" if place["lock_level"] else "")
                         + (f", key {place['key']}" if place["key"] else ""))
    return lines


def main() -> int:
    config = Path("config/paths.json")
    if not config.is_file():
        print(f"ERROR: {config} not found. Run from repo root.", file=sys.stderr)
        return 1
    with open(config, encoding="utf-8") as f:
        paths = json.load(f)
    data_dir = Path(paths.get("morrowind_data_path", ""))
    esms = tuple(paths.get("source_esms", DEFAULT_ESMS))
    summary = survey(data_dir, esms)
    REPORT_JSON.parent.mkdir(parents=True, exist_ok=True)
    REPORT_JSON.write_text(json.dumps(summary, indent=1, ensure_ascii=False), encoding="utf-8")
    lines = report_lines(summary)
    REPORT_TXT.write_text("\n".join(lines) + "\n", encoding="utf-8")
    merged = summary["merged"]
    first = summary["per_file"][esms[0]]
    print(f"items={merged['items']} containers={merged['containers']} "
          f"activators={merged['activators']} refs={first['refs']} "
          f"item_refs={first['kinds'].get('item', 0)} container_refs={first['kinds'].get('container', 0)} "
          f"seyda_neen_cells={summary['seyda_neen']['cells']} "
          f"seyda_neen_containers={summary['seyda_neen']['containers']}")
    print(f"items out={REPORT_JSON} {REPORT_TXT}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
