"""The look label and the item tooltip: the text the game shows when the crosshair rests on an object.

Stage 3 of ai/plans/160-roadmap-first-playable.md has to show the player what it is looking at and what it is
holding. This module is the Python reference the C++ HUD and inventory are checked against, the way
equipment.py was for step 19 and items.py for step 20: it takes one cell reference plus its base record and
returns the lines of the tooltip, and whether there is a tooltip at all.

# The tooltip

MWGui::ToolTips of vendor/OpenMW-src/tooltips.cpp builds the box in two steps. `getToolTipViaPtr` asks the
class of the focused reference `hasToolTip(ptr)`; when that answers true it calls
`object.getToolTipInfo(ptr, count)` and hands the result to `createToolTip`. The answer of MWWorld::Class
(vendor/OpenMW-src/mwworld_class.cpp) throws - "class does not have a tool tip" - so a class that shows
something overrides it, and `Static::hasToolTip` of vendor/OpenMW-src/mwclass_static.cpp answers false: a
static has no label at all. `createToolTip` draws `info.caption` in the caption line and `info.text` under it,
so a tooltip is one caption line plus the lines of `info.text`, and every class builds that text out of the
same helpers of tooltips.cpp:

    getWeightString(weight, prefix)   "" when weight == 0, else "\n<prefix>: " + toString(weight)
    getValueString(value, prefix)     "" when value == 0, else "\n<prefix>: " + toString(value)
    getPercentString(value, prefix)   "" when value == 0, else "\n<prefix>: " + toString(value*100) + "%"
    getMiscString(text, prefix)       "" when text is empty, else "\n<prefix>: " + text
    getCountString(count)             "" when count == 1, else " (" + count + ")"
    getSoulString(cellref)            " (<name of the creature of the soul>)", "" with no soul
    getDurationString(seconds, ...)   the two biggest units, "0 s" below one second
    toString(float)                   std::setprecision(3) only when the value is not a whole number

`createToolTip` then "remove[s] the first newline (easier this way)", so the first text line is the one after
the leading "\n" the classes append. Every prefix is a GMST name written as `#{sWeight}`: MyGUI's
`setCaptionWithReplacing` replaces it with the string of the GMST record of that name, so this module reads
the GMST records with esm_reader.read_gmsts and resolves the tokens the way the OpenMW store looks an id up,
without case (sfeet really is spelled with a lower case f in Morrowind.esm).

# The classes

One tooltip per class of vendor/OpenMW-src/mwclass, the file named in the docstring of the function:

- misc.cpp Miscellaneous: caption is the name (FNAM, else the id), the count and the soul of the reference.
  Gold - the five ids gold_001, gold_005, gold_010, gold_025, gold_100 - multiplies its count by its value and
  always shows the count; a key (MCDT isKey) shows no value. The value of a reference is the record value,
  unless the reference carries a NAM9 gold value above 1 and a count of 1, and a soul gem multiplies it by the
  soul value of the creature.
- weapon.cpp Weapon: "Type: <skill of the weapon type>[, One/Two Handed]" for anything but ammo (ammo only
  with the "show projectile damage" setting, false by default), then the damage - chop/slash/thrust for melee,
  one "Attack" line for ranged, double chop for thrown - then "Condition: <current>/<max>" for the types that
  have health, then reach and speed only with "show melee info" (false by default), then weight and value.
  The type table is sWeaponTypeList of vendor/OpenMW-src/weapontype.hpp and the skill names are
  sSkillNameIds of vendor/OpenMW-src/loadskil.cpp.
- armor.cpp Armor: "Armor Rating: <rating>" always, "Condition: <current>/<max>" always, the weight with the
  armour type in brackets - and no weight line at all when the record weighs nothing - then value. The rating
  is mArmor * <the wearer's armour skill> / iBaseArmorSkill (30 in Morrowind.esm) and mArmor alone when the
  record weighs nothing; with no actor given this module reports the rating of the record itself.
- clothing.cpp, book.cpp: weight and value. A BOOK also carries its enchantment, but Book::getToolTipInfo
  never sets remainingEnchantCharge, so its charge bar shows the full charge of the enchantment.
- ingredient.cpp, potion.cpp: weight and value - a potion always shows its weight, even 0 - and the effects,
  which this module reports by id (with skill, attribute, range, area, duration and magnitudes) because the
  effect name table of ESM::MagicEffect is not vendored. An ingredient hides its weight behind the usual
  helper, a potion does not.
- light.cpp Light: the duration when "show effect duration" is on (it is off by default) and the light is not
  infinite, then weight and value. `hasToolTip` is `showsInInventory`, which is false without the Carry flag:
  the lamps of a cell have no label.
- apparatus.cpp, lockpick.cpp, probe.cpp, repair.cpp: "Quality: <q>" for the apparatus; the three tools show
  "Uses: <remaining>" (the INTV charge of the reference, else the uses of the record) and "Quality: <q>", then
  weight and value.
- container.cpp Container: the caption is the name or the id - a container without a name is labelled by its
  id, it is not silent - and the text is "Lock Level: <n>" for a lock above 0 (an UnbreakableLock of
  cellref.cpp, 2^31-1, shows nothing), "Unlocked" for a negative lock level, and "Trapped" when the reference
  has a TNAM trap. OpenMW 0.48 does show the trap; see the note in RESULT.md.
- door.cpp Door: "To" and the destination cell for a teleporting door (DODT/DNAM of the reference), then the
  same lock and trap lines as a container.
- activator.cpp Activator: the caption is the name of the record and nothing else - and
  `hasToolTip` is "the name is not empty", so an unnamed activator has no label.
- npc.cpp, creature.cpp: the caption is the name or the id and the text is empty outside the full help mode.
  An NPC whose stats say werewolf is called by the GMST sWerewolfPopup instead (that string is in Tribunal.esm,
  not in Morrowind.esm).
- static.cpp Static: no tooltip.

Full help (the Ctrl+T of the HUD, `getFullHelp`) adds `getCellRefString` - "Owner: ...", "Owner Faction: ...",
"Rank: ...", "Stolen <n> from ...", "Global: ..." - and "Script: <the SCRI of the record>". Those four prefixes
are plain English in tooltips.cpp, not GMST names.

The look label and the tooltip of an inventory slot are the same text: `update` calls `getToolTipViaPtr`
with image=true for the crosshair of the world and with image=false for a widget of the inventory, which
clears `info.icon` - the icon of the record (ITEX) is the only difference, and the box of the world is drawn
under the crosshair instead of next to the mouse.

An enchanted item adds the type of its ENCH record at the end of the text - "Cast Once", "Cast When Strikes",
"Cast When Used" or "Constant Effect" - and, for the two that wear out, a charge bar rather than a line; the
bar is reported as info["charge"], not as a text line.

Run from repo root for the survey over the ESMs of config/paths.json:
  venv/Scripts/python.exe tools/tes3tool/tooltips.py [out_prefix]
It writes <prefix>.json and <prefix>.txt, by default runtime/cache/reports/tooltips_survey.
"""
from __future__ import annotations

import json
import re
import struct
import sys
from collections import Counter
from pathlib import Path

from esm_reader import get_cell_data_subrecord, get_cell_name, iter_subrecords, read_gmsts, read_record
import items as items_mod
from equipment import parse_armor, parse_clothing

DEFAULT_ESMS = ("Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm")

# Constants::UnitsPerFoot, the divisor of the reach line of weapon.cpp.
UNITS_PER_FOOT = 16.0
# ESM::UnbreakableLock, the value cellref.cpp gives a reference that has a key and no lock level.
UNBREAKABLE_LOCK = items_mod.UNBREAKABLE_LOCK
# ESM::Enchantment::Type of vendor/OpenMW-src/loadench.hpp.
ENCHANTMENT_TYPES = ["CastOnce", "WhenStrikes", "WhenUsed", "ConstantEffect"]
ENCHANTMENT_TYPE_GMST = {0: "sItemCastOnce", 1: "sItemCastWhenStrikes", 2: "sItemCastWhenUsed",
                         3: "sItemCastConstant"}
ENCHANTMENT_CHARGED_TYPES = (1, 2)
# ESM::WeaponType::Flags and ::Class of vendor/OpenMW-src/loadweap.hpp.
WEAPON_TYPE_TWO_HANDED = 0x01
WEAPON_TYPE_HAS_HEALTH = 0x02
# ESM::Skill::sSkillNameIds of vendor/OpenMW-src/loadskil.cpp: the GMST name of the skill of a weapon type.
SKILL_NAME_IDS = ["sSkillBlock", "sSkillArmorer", "sSkillMediumarmor", "sSkillHeavyarmor",
                  "sSkillBluntweapon", "sSkillLongblade", "sSkillAxe", "sSkillSpear", "sSkillAthletics",
                  "sSkillEnchant", "sSkillDestruction", "sSkillAlteration", "sSkillIllusion",
                  "sSkillConjuration", "sSkillMysticism", "sSkillRestoration", "sSkillAlchemy",
                  "sSkillUnarmored", "sSkillSecurity", "sSkillSneak", "sSkillAcrobatics",
                  "sSkillLightarmor", "sSkillShortblade", "sSkillMarksman", "sSkillMercantile",
                  "sSkillSpeechcraft", "sSkillHandtohand"]
# sWeaponTypeList of vendor/OpenMW-src/weapontype.hpp: type id -> (usage skill, weapon class, flags).
WEAPON_TYPE_TABLE = {
    -1: (26, "Melee", 0),                      # None -> HandToHand
    -4: (18, "Melee", 0),                      # PickProbe -> Security
    -3: (26, "Melee", WEAPON_TYPE_TWO_HANDED),  # Spell
    -2: (26, "Melee", WEAPON_TYPE_TWO_HANDED),  # HandToHand
    0: (22, "Melee", WEAPON_TYPE_HAS_HEALTH),   # ShortBladeOneHand
    1: (5, "Melee", WEAPON_TYPE_HAS_HEALTH),    # LongBladeOneHand
    2: (5, "Melee", WEAPON_TYPE_HAS_HEALTH | WEAPON_TYPE_TWO_HANDED),   # LongBladeTwoHand
    3: (4, "Melee", WEAPON_TYPE_HAS_HEALTH),    # BluntOneHand
    4: (4, "Melee", WEAPON_TYPE_HAS_HEALTH | WEAPON_TYPE_TWO_HANDED),   # BluntTwoClose
    5: (4, "Melee", WEAPON_TYPE_HAS_HEALTH | WEAPON_TYPE_TWO_HANDED),   # BluntTwoWide
    6: (7, "Melee", WEAPON_TYPE_HAS_HEALTH | WEAPON_TYPE_TWO_HANDED),   # SpearTwoWide
    7: (6, "Melee", WEAPON_TYPE_HAS_HEALTH),    # AxeOneHand
    8: (6, "Melee", WEAPON_TYPE_HAS_HEALTH | WEAPON_TYPE_TWO_HANDED),   # AxeTwoHand
    9: (23, "Ranged", WEAPON_TYPE_HAS_HEALTH | WEAPON_TYPE_TWO_HANDED),  # MarksmanBow
    10: (23, "Ranged", WEAPON_TYPE_HAS_HEALTH | WEAPON_TYPE_TWO_HANDED),  # MarksmanCrossbow
    11: (23, "Thrown", 0),                     # MarksmanThrown
    12: (23, "Ammo", 0),                       # Arrow
    13: (23, "Ammo", 0),                       # Bolt
}
# ESM::Armor::Type of loadarmo.hpp (equipment.ARMOR_TYPES is the same list): the slot of a piece of armour
# decides which i*Weight GMST of armor.cpp::getEquipmentSkill the light/medium/heavy cut is made against.
ARMOR_SLOT_WEIGHT_GMST = {0: "iHelmWeight", 1: "iCuirassWeight", 2: "iPauldronWeight",
                          3: "iPauldronWeight", 4: "iGreavesWeight", 5: "iBootsWeight",
                          6: "iGauntletWeight", 7: "iGauntletWeight", 8: "iShieldWeight",
                          9: "iGauntletWeight", 10: "iGauntletWeight"}
# The three armour skills, in the order getEquipmentSkill decides between them.
ARMOR_SKILLS = ["LightArmor", "MediumArmor", "HeavyArmor"]
ARMOR_SKILL_GMST = ["#{sLight}", "#{sMedium}", "#{sHeavy}"]
# Miscellaneous::isGold of misc.cpp: the five coin ids, compared without case.
GOLD_IDS = ("gold_001", "gold_005", "gold_010", "gold_025", "gold_100")
# The record types that have a tooltip at all, and the kind name the survey uses for them.
TOOLTIP_RECORD_TYPES = ("MISC", "WEAP", "ARMO", "CLOT", "BOOK", "INGR", "ALCH", "LIGH", "APPA", "LOCK",
                        "PROB", "REPA", "CONT", "DOOR", "ACTI", "NPC_", "CREA", "STAT")

# The settings of files/settings-default.cfg that change a tooltip, and the two of this module.
DEFAULT_SETTINGS = {
    "show_projectile_damage": False,   # [Game] show projectile damage = false
    "show_melee_info": False,          # [Game] show melee info = false
    "show_effect_duration": False,     # [Game] show effect duration = false
    "rebalance_soul_gem_values": False,  # [Game] rebalance soul gem values = false
    "full_help": False,                # ToolTips::getFullHelp, the Ctrl+T of the HUD
    "show_trapped": True,              # OpenMW 0.48 shows "#{sTrapped}"; vanilla may not
}


class TooltipError(Exception):
    """A record or reference this module could not read."""


# --------------------------------------------------------------------------- the GMST strings


def gmst_map(gmsts: dict) -> dict:
    """The GMST records keyed without case, the way the OpenMW store looks an id up."""
    return {str(key).lower(): value for key, value in gmsts.items()}


def gmst_text(gmsts: dict, name: str, default: str = "") -> str:
    """The string of one GMST record; numbers are written the way toString would."""
    value = gmsts.get(str(name).lower(), None)
    if value is None:
        return default
    if isinstance(value, float):
        return to_string(value)
    return str(value)


GMST_TOKEN = re.compile(r"#\{([^}]*)\}")


def resolve(text: str, gmsts: dict) -> str:
    """MyGUI::setCaptionWithReplacing: every #{name} becomes the string of that GMST record.

    A name the store does not have is left as it is, so a survey row shows what is missing instead of
    silently dropping it.
    """
    def replace(match):
        name = match.group(1)
        if name.lower() not in gmsts:
            return match.group(0)
        return gmst_text(gmsts, name)

    return GMST_TOKEN.sub(replace, text or "")


def missing_gmsts(text: str, gmsts: dict) -> list:
    """The #{name} tokens of a tooltip that Morrowind.esm does not define."""
    seen = []
    for match in GMST_TOKEN.finditer(text or ""):
        name = match.group(1)
        if name.lower() not in gmsts and name not in seen:
            seen.append(name)
    return seen


# --------------------------------------------------------------------------- the helpers of tooltips.cpp


def to_string(value) -> str:
    """ToolTips::toString for an int and for a float.

    The float version sets std::setprecision(3) only when the value is not a whole number, and otherwise
    writes the default six significant digits - which is what Python's "g" format does too.
    """
    if isinstance(value, bool):
        return str(int(value))
    if isinstance(value, int):
        return str(value)
    if value == int(value):
        return f"{value:g}"
    return f"{value:.3g}"


def get_weight_string(weight: float, prefix: str) -> str:
    """ToolTips::getWeightString: nothing at all when the weight is 0."""
    if weight == 0:
        return ""
    return "\n" + prefix + ": " + to_string(weight)


def get_value_string(value: int, prefix: str) -> str:
    """ToolTips::getValueString: nothing at all when the value is 0."""
    if value == 0:
        return ""
    return "\n" + prefix + ": " + to_string(value)


def get_percent_string(value: float, prefix: str) -> str:
    """ToolTips::getPercentString: the value times hundred, with a per cent sign."""
    if value == 0:
        return ""
    return "\n" + prefix + ": " + to_string(value * 100.0) + "%"


def get_misc_string(text: str, prefix: str) -> str:
    """ToolTips::getMiscString: nothing at all when the text is empty."""
    if not text:
        return ""
    return "\n" + prefix + ": " + text


def get_count_string(count: int) -> str:
    """ToolTips::getCountString: " (n)" for anything but a single one."""
    if count == 1:
        return ""
    return " (" + str(count) + ")"


def get_duration_string(duration: float, prefix: str) -> str:
    """ToolTips::getDurationString: at most two units, and "0 s" for less than a second.

    The prefix of light.cpp already carries its own newline, so the caller passes "\n#{sDuration}".
    """
    ret = prefix + ": "
    if duration < 1.0:
        return ret + "0 s"
    per_minute, per_hour, per_day = 60, 3600, 86400
    per_month, per_year = per_day * 30, per_day * 365
    total = int(duration)
    units = 0
    years = total // per_year
    months = total % per_year // per_month
    days = total % per_year % per_month // per_day
    hours = total % per_day // per_hour
    minutes = total % per_hour // per_minute
    seconds = total % per_minute
    if years:
        units += 1
        ret += to_string(years) + " y "
    if months:
        units += 1
        ret += to_string(months) + " mo "
    if units < 2 and days:
        units += 1
        ret += to_string(days) + " d "
    if units < 2 and hours:
        units += 1
        ret += to_string(hours) + " h "
    if units >= 2:
        return ret
    if minutes:
        ret += to_string(minutes) + " min "
    if seconds:
        ret += to_string(seconds) + " s "
    return ret


# --------------------------------------------------------------------------- the base records


def _string(payload: bytes) -> str:
    return payload.split(b"\x00")[0].decode("latin-1", errors="replace").strip()


def parse_door(data: bytes) -> dict:
    """A DOOR record: id, name, model, script (loadacti.hpp reads the same four)."""
    rec = {"record": "DOOR", "kind": "door", "id": "", "name": "", "model": "", "script": ""}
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


def parse_actor(data: bytes, rec_type: str) -> dict:
    """A NPC_ or CREA record, only as far as a tooltip reads it: name, script, and the soul value of a
    creature (misc.cpp multiplies the value of a soul gem by it).

    NPDT of loadcrea.hpp is 24 ints and mSoul is the fourteenth; NPDT of loadnpc.hpp starts with the flags,
    whose bits are Female 0x01, Essential 0x02, Respawn 0x04, Base 0x08 and Autocalc 0x10 (loadnpc.hpp).
    """
    rec = {"record": rec_type, "kind": "npc" if rec_type == "NPC_" else "creature", "id": "", "name": "",
           "script": "", "soul": 0, "flags": 0}
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME":
            rec["id"] = _string(payload)
        elif sub_type == "FNAM":
            rec["name"] = _string(payload)
        elif sub_type == "SCRI":
            rec["script"] = _string(payload)
        elif sub_type == "NPDT" and len(payload) >= 4:
            rec["flags"] = struct.unpack("<i", payload[:4])[0]
            if rec_type == "CREA" and len(payload) >= 56:
                rec["soul"] = struct.unpack("<24i", payload[:96])[13]
    return rec


def parse_static(data: bytes) -> dict:
    """A STAT record: only its id. Static::getName of static.cpp returns "" and hasToolTip false."""
    rec = {"record": "STAT", "kind": "static", "id": "", "name": "", "model": "", "script": ""}
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME":
            rec["id"] = _string(payload)
            break
    return rec


def parse_enchantment(data: bytes) -> dict:
    """An ENCH record: its id (NAME in the original ESM files, EDID in the later formats) and ENDT of
    loadench.hpp (type, cost, charge, flags) plus the ENAM effects."""
    rec = {"record": "ENCH", "kind": "enchantment", "id": "", "type": 0, "type_name": "", "cost": 0,
           "charge": 0, "flags": 0, "effects": []}
    effects = []
    for sub_type, payload in iter_subrecords(data):
        if sub_type in ("EDID", "NAME") and not rec["id"]:
            rec["id"] = _string(payload)
        elif sub_type == "ENDT" and len(payload) >= 16:
            rec["type"], rec["cost"], rec["charge"], rec["flags"] = struct.unpack("<iiii", payload[:16])
        elif sub_type == "ENAM":
            effects.append(payload)
    rec["effects"] = items_mod.parse_effects(effects)
    rec["type_name"] = ENCHANTMENT_TYPES[rec["type"]] if 0 <= rec["type"] < len(ENCHANTMENT_TYPES) else ""
    return rec


PARSERS = {
    "MISC": items_mod.parse_misc, "WEAP": items_mod.parse_weapon, "BOOK": items_mod.parse_book,
    "INGR": items_mod.parse_ingredient, "ALCH": items_mod.parse_potion, "LIGH": items_mod.parse_light,
    "APPA": items_mod.parse_apparatus, "LOCK": items_mod.parse_lockpick, "PROB": items_mod.parse_probe,
    "REPA": items_mod.parse_repair, "ARMO": parse_armor, "CLOT": parse_clothing,
    "CONT": items_mod.parse_container, "ACTI": items_mod.parse_activator, "DOOR": parse_door,
    "NPC_": parse_actor, "CREA": parse_actor, "STAT": parse_static,
}


def parse_record(data: bytes, rec_type: str) -> dict:
    """One record of a class that can be looked at."""
    parser = PARSERS.get(rec_type)
    if parser is None:
        raise TooltipError(f"no tooltip class for a {rec_type} record")
    if rec_type in ("NPC_", "CREA"):
        return parser(data, rec_type)
    return parser(data)


def scan_records(esm_path: Path) -> dict:
    """The records of one file that a tooltip can be built from, keyed by the lower-cased id."""
    found = {"records": {}, "counts": Counter()}
    with open(esm_path, "rb") as f:
        while True:
            rec = read_record(f)
            if not rec:
                break
            rec_type, _, data = rec
            if rec_type not in TOOLTIP_RECORD_TYPES and rec_type != "ENCH":
                continue
            found["counts"][rec_type] += 1
            try:
                parsed = parse_record(data, rec_type) if rec_type in PARSERS \
                    else parse_enchantment(data)
            except TooltipError:
                continue
            if parsed["id"]:
                found["records"][parsed["id"].lower()] = parsed
    return found


def merge_records(scans: list) -> dict:
    """The records of the load order in one map: a later file replaces a record of the same id."""
    merged = {}
    for scan in scans:
        merged.update(scan["records"])
    return merged


# --------------------------------------------------------------------------- the reference side


def get_soul_string(ref: dict, records: dict) -> str:
    """ToolTips::getSoulString: the soul of the reference, named by its creature record."""
    soul = (ref or {}).get("soul") or ""
    if not soul:
        return ""
    creature = (records or {}).get(soul.lower())
    if creature is None or creature.get("record") != "CREA":
        return ""
    return " (" + (creature.get("name") or soul) + ")"


def misc_value(record: dict, ref: dict, count: int, records: dict, settings: dict) -> int:
    """Miscellaneous::getValue of misc.cpp: the record value, the NAM9 of the reference, the soul multiplier."""
    value = int(record.get("value", 0))
    gold_value = int((ref or {}).get("gold_value") or 0)
    if gold_value > 1 and count == 1:
        value = gold_value
    soul = (ref or {}).get("soul") or ""
    creature = (records or {}).get(soul.lower()) if soul else None
    if creature is not None and creature.get("record") == "CREA":
        soul_value = int(creature.get("soul", 0))
        if settings.get("rebalance_soul_gem_values"):
            # the Morrowind Code Patch formula of misc.cpp: 0.0001*soul^3 + 2*soul
            soul_float = 0.0001 * soul_value ** 3 + 2 * soul_value
            if (ref or {}).get("base_id", "").lower() == "misc_soulgem_azura":
                value += soul_float
            else:
                value = soul_float
        else:
            value *= soul_value
    return int(value)


def get_cell_ref_string(ref: dict, records: dict, faction_names: dict = None, ranks: dict = None,
                        stolen: list = None) -> str:
    """ToolTips::getCellRefString, the full-help block: owner, faction, rank, thefts, global.

    The four prefixes are plain English in tooltips.cpp. A faction rank with a name in the faction record
    shows the name, otherwise the number; the stolen list is the runtime bookkeeping of
    MechanicsManager::getStolenItemOwners and is empty for a record read from the ESM.
    """
    ref = ref or {}
    ret = get_misc_string(ref.get("owner", ""), "Owner")
    faction = ref.get("faction", "")
    if faction:
        ret += get_misc_string((faction_names or {}).get(faction.lower(), "") or faction,
                               "Owner Faction")
        rank = int(ref.get("faction_rank", -1))
        if rank >= 0:
            names = (ranks or {}).get(faction.lower()) or []
            rank_name = names[rank] if rank < len(names) else ""
            ret += get_misc_string(rank_name, "Rank") if rank_name else get_value_string(rank, "Rank")
    for owner, count in stolen or []:
        if count == UNBREAKABLE_LOCK:
            ret += "\nStolen from " + owner
        else:
            ret += "\nStolen " + str(count) + " from " + owner
    ret += get_misc_string(ref.get("global_variable", ""), "Global")
    return ret


def lock_and_trap_lines(ref: dict, gmsts: dict, settings: dict) -> str:
    """The lock and trap text container.cpp and door.cpp build from the same three lines."""
    text = ""
    lock_level = int((ref or {}).get("lock_level") or 0)
    if lock_level > 0 and lock_level != UNBREAKABLE_LOCK:
        text += "\n#{sLockLevel}: " + to_string(lock_level)
    elif lock_level < 0:
        text += "\n#{sUnlocked}"
    if settings.get("show_trapped", True) and (ref or {}).get("trap"):
        text += "\n#{sTrapped}"
    return text


def item_health(record: dict, ref: dict) -> tuple:
    """Class::getItemHealth and the maximum: the INTV charge of the reference, else the record's own."""
    charge = (ref or {}).get("charge")
    current = record.get("health", 0) if charge is None else charge
    return int(current), int(record.get("health", 0))


def tool_uses(record: dict, ref: dict) -> int:
    """The remaining uses of a lockpick, probe or repair: getItemHealth, whose maximum is the uses."""
    charge = (ref or {}).get("charge")
    return int(record.get("uses", 0) if charge is None else charge)


def light_duration(record: dict, ref: dict) -> float:
    """Light::getRemainingUsageTime: the record time until the reference spent some of it."""
    charge = (ref or {}).get("charge")
    return float(record.get("time", 0)) if charge is None else float(charge)


def armor_equipment_skill(record: dict, gmsts: dict) -> int:
    """Armor::getEquipmentSkill of mwclass_armor.cpp: the weight of the piece against its slot weight.

    "floor(i*Weight) * fLightMaxMod (+0.0005)" is the top of light armour and "* fMedMaxMod" the top of
    medium; the answer indexes ARMOR_SKILLS, or -1 for a slot the switch does not name.
    """
    key = ARMOR_SLOT_WEIGHT_GMST.get(record.get("type", -1), "")
    if not key:
        return -1
    slot = float(int(gmsts.get(key.lower(), 0)))
    weight = float(record.get("weight", 0.0))
    if weight <= slot * float(gmsts.get("flightmaxmod", 0.6)) + 0.0005:
        return 0
    if weight <= slot * float(gmsts.get("fmedmaxmod", 0.9)) + 0.0005:
        return 1
    return 2


def armor_rating(record: dict, actor_skills: dict, gmsts: dict) -> float:
    """Armor::getEffectiveArmorRating: mArmor scaled by the skill of the armour type over iBaseArmorSkill.

    With no actor the rating of the record itself is reported, which is what a wearer whose skill equals
    iBaseArmorSkill (30 in Morrowind.esm) sees.
    """
    base = float(record.get("armor", 0))
    if record.get("weight", 0.0) == 0:
        return base
    if actor_skills is None:
        return base
    index = armor_equipment_skill(record, gmsts)
    if index < 0:
        return base
    skill = float(actor_skills.get(ARMOR_SKILLS[index], 0))
    divisor = float(gmsts.get("ibasearmorskill", 30)) or 30.0
    return base * skill / divisor


# --------------------------------------------------------------------------- the tooltips


def _info(kind: str, record: dict) -> dict:
    return {"kind": kind, "record": record.get("record", ""), "id": record.get("id", ""),
            "has_tool_tip": True, "caption": "", "text": "", "lines": [], "icon": record.get("icon", ""),
            "enchant": "", "enchant_type": "", "effects": [], "is_potion": False, "is_ingredient": False,
            "remaining_enchant_charge": None, "charge": None, "notes": []}


def _finish(info: dict, record: dict, ref: dict, gmsts: dict, settings: dict, enchant_id: str = "",
            with_charge: bool = True) -> dict:
    """The part createToolTip adds: the enchantment type line after the text, and the charge bar."""
    if enchant_id:
        info["enchant"] = enchant_id
        # the class builders hand the ENCH record through info["enchant_record"]
        enchant = info.pop("enchant_record", None)
        if enchant is not None:
            info["enchant_type"] = enchant.get("type_name", "")
            info["text"] += "\n" + "#{sItemCast" + _cast_word(enchant["type"]) + "}"
            if with_charge and enchant.get("type") in ENCHANTMENT_CHARGED_TYPES:
                maximum = int(enchant.get("charge", 0))
                remaining = info["remaining_enchant_charge"]
                info["charge"] = {"label": "Charge:", "value": maximum if remaining is None else remaining,
                                  "max": maximum}
    info["caption_resolved"] = resolve(info["caption"], gmsts)
    info["text_resolved"] = resolve(info["text"], gmsts)
    info["lines"] = tooltip_lines(info)
    info["missing_gmst"] = missing_gmsts(info["caption"] + info["text"], gmsts)
    return info


def _cast_word(enchant_type: int) -> str:
    return {0: "Once", 1: "WhenStrikes", 2: "WhenUsed", 3: "Constant"}[enchant_type]


def tooltip_lines(info: dict) -> list:
    """The lines of a tooltip as the box shows them: the caption, then the text without its first newline.

    createToolTip only removes the leading "\n"; an empty line of the text - the empty destination of an exit
    door - is dropped here rather than kept as a blank row, so a caller compares the words and not the layout.
    """
    text = info.get("text_resolved", info.get("text", ""))
    if text.startswith("\n"):
        text = text[1:]
    lines = [info.get("caption_resolved", info.get("caption", ""))]
    lines += [line for line in text.split("\n")]
    return [line for line in lines if line != ""]


def name_of(record: dict, ref: dict = None, actor_state: dict = None, gmsts: dict = None) -> str:
    """The getName of the class: the FNAM of the record, else its id - except for the two classes that
    return the name alone (activator.cpp) or nothing at all (static.cpp)."""
    rec_type = record.get("record", "")
    if rec_type == "STAT":
        return ""
    if rec_type == "ACTI":
        return record.get("name", "")
    if rec_type == "NPC_" and (actor_state or {}).get("werewolf"):
        return gmst_text(gmsts or {}, "sWerewolfPopup", "Werewolf")
    return record.get("name") or record.get("id", "")


def has_tool_tip(record: dict, ref: dict = None, records: dict = None, settings: dict = None) -> bool:
    """The hasToolTip of the class: static.cpp false, light.cpp without the Carry flag false,
    activator.cpp without a name false, everything else true for a reference read from the ESM."""
    rec_type = record.get("record", "")
    if rec_type == "STAT":
        return False
    if rec_type == "LIGH":
        return bool(record.get("carryable"))
    if rec_type == "ACTI":
        return bool(record.get("name"))
    if rec_type == "CONT":
        # container.cpp: a harvested container with nothing left in it is silent; a fresh reference from the
        # file has no custom data, so it answers true.
        return True
    return rec_type in TOOLTIP_RECORD_TYPES


def misc_tool_tip(record, ref, count, records, gmsts, settings, **_rest) -> dict:
    """Miscellaneous::getToolTipInfo of mwclass_misc.cpp."""
    info = _info("misc", record)
    gold = (ref or {}).get("base_id", "").lower() in GOLD_IDS
    value = misc_value(record, ref, count, records, settings)
    if gold:
        count = int(count) * int(value)
    soul = get_soul_string(ref, records)
    if gold:
        info["caption"] = name_of(record) + " (" + str(count) + ")" + soul
    else:
        info["caption"] = name_of(record) + get_count_string(count) + soul
    text = get_weight_string(record.get("weight", 0.0), "#{sWeight}")
    if not gold and not record.get("is_key"):
        text += get_value_string(value, "#{sValue}")
    if settings.get("full_help"):
        text += get_cell_ref_string(ref, records)
        text += get_misc_string(record.get("script", ""), "Script")
    info["text"] = text
    info["gold"] = gold
    info["value"] = value
    return _finish(info, record, ref, gmsts, settings)


def weapon_tool_tip(record, ref, count, records, gmsts, settings, **_rest) -> dict:
    info = _info("weapon", record)
    info["caption"] = name_of(record) + get_count_string(count)

    skill, weapon_class, flags = WEAPON_TYPE_TABLE.get(record.get("type", -1), (26, "Melee", 0))
    info["weapon_class"] = weapon_class
    info["skill"] = SKILL_NAME_IDS[skill]

    show_projectile_damage = settings.get("show_projectile_damage")
    show_melee_info = settings.get("show_melee_info", False)
    full_help = settings.get("full_help", False)

    parts = []

    if weapon_class != "Ammo" or show_projectile_damage:
        parts.append("\n#{sType} " + gmst_text(gmsts, SKILL_NAME_IDS[skill]))
        if weapon_class == "Melee":
            parts.append(", " + gmst_text(gmsts, "sTwoHanded" if flags & WEAPON_TYPE_TWO_HANDED else "sOneHanded"))

        damage = record["damage"]
        if weapon_class == "Melee":
            damage_rows = (("#{sChop}", "chop"), ("#{sSlash}", "slash"), ("#{sThrust}", "thrust"))
        else:
            damage_rows = (("#{sAttack}", "chop"),)
        doubled = weapon_class == "Thrown"
        for label, key in damage_rows:
            low, high = damage[key]
            if doubled:
                low *= 2
                high *= 2
            parts.append("\n" + label + ": " + to_string(int(low)) + " - " + to_string(int(high)))

    if flags & WEAPON_TYPE_HAS_HEALTH:
        current, maximum = item_health(record, ref)
        parts.append("\n#{sCondition}: " + to_string(current) + "/" + to_string(maximum))

    if show_melee_info:
        if weapon_class == "Melee":
            parts.append(get_weight_string(float(gmsts.get("fcombatdistance", 128)) * float(record.get("reach", 0)) / UNITS_PER_FOOT, "#{sRange}") + " #{sfeet}")
        if weapon_class != "Ammo":
            parts.append(get_percent_string(record.get("speed", 0), "#{sAttributeSpeed}"))

    parts.append(get_weight_string(record.get("weight", 0), "#{sWeight}"))
    parts.append(get_value_string(record.get("value", 0), "#{sValue}"))

    enchant = record.get("enchant", "")
    if enchant:
        info["remaining_enchant_charge"] = _enchant_charge(ref)
        info["enchant_record"] = (records or {}).get(enchant.lower())
    if full_help:
        parts.append(get_cell_ref_string(ref, records))
        parts.append(get_misc_string(record.get("script", ""), "Script"))

    info["text"] = "".join(parts)
    return _finish(info, record, ref, gmsts, settings, record.get("enchant", ""))


def _enchant_charge(ref: dict):
    charge = (ref or {}).get("enchant_charge")
    return None if charge is None else int(charge)


def armor_tool_tip(record, ref, count, records, gmsts, settings, actor_skills=None, **_rest) -> dict:
    """Armor::getToolTipInfo of mwclass_armor.cpp."""
    info = _info("armor", record)
    info["caption"] = name_of(record) + get_count_string(count)
    rating = armor_rating(record, actor_skills, gmsts)
    text = "\n#{sArmorRating}: " + to_string(int(rating))
    current, maximum = item_health(record, ref)
    text += "\n#{sCondition}: " + to_string(current) + "/" + to_string(maximum)
    if record.get("weight", 0.0) != 0:
        index = armor_equipment_skill(record, gmsts)
        type_gmst = ARMOR_SKILL_GMST[index if index >= 0 else 0]
        text += "\n#{sWeight}: " + to_string(record["weight"]) + " (" + resolve(type_gmst, gmsts) + ")"
    text += get_value_string(record.get("value", 0), "#{sValue}")
    info["text"] = text
    info["armor_rating"] = int(rating)
    if record.get("enchant"):
        info["remaining_enchant_charge"] = _enchant_charge(ref)
        info["enchant_record"] = (records or {}).get(record["enchant"].lower())
    if settings.get("full_help"):
        info["text"] += get_cell_ref_string(ref, records) + get_misc_string(record.get("script", ""),
                                                                            "Script")
    return _finish(info, record, ref, gmsts, settings, record.get("enchant", ""))


def clothing_tool_tip(record, ref, count, records, gmsts, settings, **_rest) -> dict:
    """Clothing::getToolTipInfo of mwclass_clothing.cpp: weight, value, and the enchantment."""
    info = _info("clothing", record)
    info["caption"] = name_of(record) + get_count_string(count)
    text = get_weight_string(record.get("weight", 0.0), "#{sWeight}")
    text += get_value_string(record.get("value", 0), "#{sValue}")
    info["text"] = text
    if record.get("enchant"):
        info["remaining_enchant_charge"] = _enchant_charge(ref)
        info["enchant_record"] = (records or {}).get(record["enchant"].lower())
    if settings.get("full_help"):
        info["text"] += get_cell_ref_string(ref, records) + get_misc_string(record.get("script", ""),
                                                                            "Script")
    return _finish(info, record, ref, gmsts, settings, record.get("enchant", ""))


def book_tool_tip(record, ref, count, records, gmsts, settings, **_rest) -> dict:
    """Book::getToolTipInfo of mwclass_book.cpp: weight, value, enchantment without a remaining charge."""
    info = _info("book", record)
    info["caption"] = name_of(record) + get_count_string(count)
    text = get_weight_string(record.get("weight", 0.0), "#{sWeight}")
    text += get_value_string(record.get("value", 0), "#{sValue}")
    info["text"] = text
    if record.get("enchant"):
        info["enchant_record"] = (records or {}).get(record["enchant"].lower())
    if settings.get("full_help"):
        info["text"] += get_cell_ref_string(ref, records) + get_misc_string(record.get("script", ""),
                                                                            "Script")
    return _finish(info, record, ref, gmsts, settings, record.get("enchant", ""))


def ingredient_tool_tip(record, ref, count, records, gmsts, settings, **_rest) -> dict:
    """Ingredient::getToolTipInfo of mwclass_ingredient.cpp: weight, value and the four effects by id."""
    info = _info("ingredient", record)
    info["caption"] = name_of(record) + get_count_string(count)
    text = get_weight_string(record.get("weight", 0.0), "#{sWeight}")
    text += get_value_string(record.get("value", 0), "#{sValue}")
    if settings.get("full_help"):
        text += get_cell_ref_string(ref, records) + get_misc_string(record.get("script", ""), "Script")
    info["text"] = text
    info["effects"] = [effect for effect in record.get("fixed", record.get("effects", []))
                       if effect["effect"] >= 0]
    info["effect_ids"] = [effect["effect"] for effect in info["effects"]]
    info["is_ingredient"] = True
    return _finish(info, record, ref, gmsts, settings)


def potion_tool_tip(record, ref, count, records, gmsts, settings, **_rest) -> dict:
    """Potion::getToolTipInfo of mwclass_potion.cpp: the weight even when it is 0, the value, the effects."""
    info = _info("potion", record)
    info["caption"] = name_of(record) + get_count_string(count)
    text = "\n#{sWeight}: " + to_string(record.get("weight", 0.0))
    text += get_value_string(record.get("value", 0), "#{sValue}")
    if settings.get("full_help"):
        text += get_cell_ref_string(ref, records) + get_misc_string(record.get("script", ""), "Script")
    info["text"] = text
    info["effects"] = record.get("effects", [])
    info["effect_ids"] = [effect["effect"] for effect in info["effects"]]
    info["is_potion"] = True
    return _finish(info, record, ref, gmsts, settings)


def light_tool_tip(record, ref, count, records, gmsts, settings, **_rest) -> dict:
    """Light::getToolTipInfo of mwclass_light.cpp: the duration when the setting asks, weight, value."""
    info = _info("light", record)
    info["caption"] = name_of(record) + get_count_string(count)
    duration = light_duration(record, ref)
    text = ""
    if settings.get("show_effect_duration") and duration != -1:
        text += get_duration_string(duration, "\n#{sDuration}")
    text += get_weight_string(record.get("weight", 0.0), "#{sWeight}")
    text += get_value_string(record.get("value", 0), "#{sValue}")
    if settings.get("full_help"):
        text += get_cell_ref_string(ref, records) + get_misc_string(record.get("script", ""), "Script")
    info["text"] = text
    info["duration"] = duration
    return _finish(info, record, ref, gmsts, settings)


def apparatus_tool_tip(record, ref, count, records, gmsts, settings, **_rest) -> dict:
    """Apparatus::getToolTipInfo of mwclass_apparatus.cpp: quality, weight, value."""
    info = _info("apparatus", record)
    info["caption"] = name_of(record) + get_count_string(count)
    text = "\n#{sQuality}: " + to_string(record.get("quality", 0.0))
    text += get_weight_string(record.get("weight", 0.0), "#{sWeight}")
    text += get_value_string(record.get("value", 0), "#{sValue}")
    if settings.get("full_help"):
        text += get_cell_ref_string(ref, records) + get_misc_string(record.get("script", ""), "Script")
    info["text"] = text
    return _finish(info, record, ref, gmsts, settings)


def _tool_kind(rec_type: str) -> str:
    return {"LOCK": "lockpick", "PROB": "probe", "REPA": "repair"}[rec_type]


def tool_tool_tip(record, ref, count, records, gmsts, settings, **_rest) -> dict:
    """Lockpick, Probe and Repair::getToolTipInfo: uses, quality, weight, value."""
    info = _info(_tool_kind(record["record"]), record)
    info["caption"] = name_of(record) + get_count_string(count)
    text = "\n#{sUses}: " + to_string(tool_uses(record, ref))
    text += "\n#{sQuality}: " + to_string(record.get("quality", 0.0))
    text += get_weight_string(record.get("weight", 0.0), "#{sWeight}")
    text += get_value_string(record.get("value", 0), "#{sValue}")
    if settings.get("full_help"):
        text += get_cell_ref_string(ref, records) + get_misc_string(record.get("script", ""), "Script")
    info["text"] = text
    return _finish(info, record, ref, gmsts, settings)


def container_tool_tip(record, ref, count, records, gmsts, settings, **_rest) -> dict:
    """Container::getToolTipInfo of mwclass_container.cpp: the name, the lock, the trap."""
    info = _info("container", record)
    info["caption"] = name_of(record)
    info["text"] = lock_and_trap_lines(ref, gmsts, settings)
    if settings.get("full_help"):
        info["text"] += get_cell_ref_string(ref, records) + get_misc_string(record.get("script", ""),
                                                                            "Script")
    return _finish(info, record, ref, gmsts, settings)


def door_tool_tip(record, ref, count, records, gmsts, settings, **_rest) -> dict:
    """Door::getToolTipInfo of mwclass_door.cpp: "To" and the cell for a teleporting door, lock, trap."""
    info = _info("door", record)
    info["caption"] = name_of(record)
    text = ""
    if (ref or {}).get("teleport"):
        text += "\n#{sTo}"
        text += "\n" + ((ref or {}).get("dest_cell") or "")
    text += lock_and_trap_lines(ref, gmsts, settings)
    if settings.get("full_help"):
        text += get_cell_ref_string(ref, records) + get_misc_string(record.get("script", ""), "Script")
    info["text"] = text
    return _finish(info, record, ref, gmsts, settings)


def activator_tool_tip(record, ref, count, records, gmsts, settings, **_rest) -> dict:
    """Activator::getToolTipInfo of mwclass_activator.cpp: the name and nothing else."""
    info = _info("activator", record)
    info["caption"] = name_of(record) + get_count_string(count)
    if settings.get("full_help"):
        info["text"] = get_cell_ref_string(ref, records) + get_misc_string(record.get("script", ""),
                                                                           "Script")
    return _finish(info, record, ref, gmsts, settings)


def actor_tool_tip(record, ref, count, records, gmsts, settings, actor_state=None, **_rest) -> dict:
    """Npc::getToolTipInfo of mwclass_npc.cpp and Creature::getToolTipInfo of mwclass_creature.cpp."""
    kind = "npc" if record["record"] == "NPC_" else "creature"
    info = _info(kind, record)
    info["caption"] = name_of(record, ref, actor_state, gmsts)
    if settings.get("full_help"):
        if kind == "npc" and (actor_state or {}).get("werewolf") and record.get("name"):
            info["caption"] += " (" + record["name"] + ")"
        info["text"] = get_misc_string(record.get("script", ""), "Script")
    return _finish(info, record, ref, gmsts, settings)


def static_tool_tip(record, ref, count, records, gmsts, settings, **_rest) -> dict:
    """Static of mwclass_static.cpp: no label at all."""
    info = _info("static", record)
    info["has_tool_tip"] = False
    return info


TOOLTIPS = {
    "MISC": misc_tool_tip, "WEAP": weapon_tool_tip, "ARMO": armor_tool_tip, "CLOT": clothing_tool_tip,
    "BOOK": book_tool_tip, "INGR": ingredient_tool_tip, "ALCH": potion_tool_tip, "LIGH": light_tool_tip,
    "APPA": apparatus_tool_tip, "LOCK": tool_tool_tip, "PROB": tool_tool_tip, "REPA": tool_tool_tip,
    "CONT": container_tool_tip, "DOOR": door_tool_tip, "ACTI": activator_tool_tip,
    "NPC_": actor_tool_tip, "CREA": actor_tool_tip, "STAT": static_tool_tip,
}


def settings_with(**overrides) -> dict:
    """The defaults of settings-default.cfg with the flags of one call changed."""
    merged = dict(DEFAULT_SETTINGS)
    merged.update(overrides)
    return merged


def tool_tip_info(record: dict, ref: dict = None, count: int = 1, records: dict = None,
                  gmsts: dict = None, settings: dict = None, **kwargs) -> dict:
    """The tooltip of one reference of one base record, as the class of OpenMW 0.48 builds it.

    record is the parsed base record (parse_record, or the readers of items.py and equipment.py), ref is a
    reference of items.parse_cell_references or None for an item that is only in the inventory, count is the
    stack size, records is the record map (for the soul of a gem and the ENCH of an item) and gmsts the
    GMST map of gmst_map.
    """
    gmsts = gmsts if gmsts is not None else {}
    settings = settings if settings is not None else settings_with()
    records = records if records is not None else {}
    builder = TOOLTIPS.get(record.get("record", ""))
    if builder is None:
        raise TooltipError(f"no tooltip class for a {record.get('record', '')} record")
    info = builder(record, ref, count, records, gmsts, settings, **kwargs)
    info["has_tool_tip"] = has_tool_tip(record, ref, records, settings) and info["has_tool_tip"]
    if not info["has_tool_tip"]:
        info["caption"] = info["caption_resolved"] = ""
        info["text"] = info["text_resolved"] = ""
        info["lines"] = []
    return info


def tooltip_text(info: dict) -> str:
    """The whole tooltip as one string: the caption, then the text of the box."""
    return "\n".join(tooltip_lines(info))


# --------------------------------------------------------------------------- one reference of a cell


def describe_reference(ref: dict, records: dict, gmsts: dict, settings: dict = None,
                       count: int = 1, **kwargs) -> dict:
    """One cell reference and its tooltip: what it is, whether it is labelled, and the lines."""
    record = records.get((ref or {}).get("base_id", "").lower())
    settings = settings if settings is not None else settings_with()
    if record is None:
        return {"refnum": (ref or {}).get("refnum"), "base_id": (ref or {}).get("base_id"),
                "record": "", "kind": "unknown", "has_tool_tip": False, "lines": [],
                "reason": "no record for the base id"}
    info = tool_tip_info(record, ref, count, records, gmsts, settings, **kwargs)
    out = {"refnum": ref.get("refnum"), "base_id": ref.get("base_id"), "record": record["record"],
           "kind": info["kind"], "has_tool_tip": info["has_tool_tip"], "caption": info["caption_resolved"],
           "lines": info["lines"], "text": info["text_resolved"]}
    for key in ("icon", "enchant", "enchant_type", "effect_ids", "charge", "armor_rating", "duration",
                "weapon_class", "gold", "value", "missing_gmst"):
        if info.get(key) not in (None, [], ""):
            out[key] = info[key]
    if ref.get("pos") is not None:
        out["pos"] = ref["pos"]
    out["lock_level"] = ref.get("lock_level", 0)
    out["key"] = ref.get("key", "")
    out["owner"] = ref.get("owner", "")
    return out


# --------------------------------------------------------------------------- the survey


def load_gmsts(esm_paths: list) -> dict:
    """The GMST records of the load order, keyed without case: a later file replaces an earlier string."""
    merged = {}
    for path in esm_paths:
        merged.update(gmst_map(read_gmsts(Path(path))))
    return merged


def load_records(esm_paths: list) -> dict:
    """The tooltip records of the load order in one map."""
    return merge_records([scan_records(Path(path)) for path in esm_paths])


def tooltip_cells(esm_path: Path, records: dict, gmsts: dict, settings: dict, detail=None) -> dict:
    """Every CELL reference of one file that a class gives a tooltip to, with its lines.

    detail(cell_name, grid) decides which cells are kept (items.seyda_neen_detail is the Seyda Neen
    answer); the answer is {cell key: {"name", "grid", "refs": [...]}}.
    """
    cells = {}
    with open(esm_path, "rb") as f:
        while True:
            rec = read_record(f)
            if not rec:
                break
            rec_type, _, data = rec
            if rec_type != "CELL":
                continue
            sub = get_cell_data_subrecord(data)
            if not sub:
                continue
            name = get_cell_name(data)
            grid = None if sub[0] & 1 else (sub[1], sub[2])
            key = items_mod.cell_key(name, grid)
            if detail is not None and not detail(name, grid):
                continue
            rows = []
            for ref in items_mod.parse_cell_references(data):
                record = records.get(ref["base_id"].lower())
                if record is None or record["record"] not in TOOLTIP_RECORD_TYPES:
                    continue
                row = describe_reference(ref, records, gmsts, settings)
                row["record_kind"] = record["record"]
                rows.append(row)
            cells[key] = {"name": name, "grid": list(grid) if grid else None, "refs": rows}
    return cells


def survey(data_dir, esms=DEFAULT_ESMS, detail=None) -> dict:
    """The tooltips of the references of the cells the survey walks, over the ESMs of the load order."""
    esm_paths = [Path(data_dir) / name for name in esms]
    esm_paths = [path for path in esm_paths if path.is_file()]
    gmsts = load_gmsts(esm_paths)
    records = load_records(esm_paths)
    detail = detail if detail is not None else items_mod.seyda_neen_detail
    settings = settings_with()
    cells = {}
    for path in esm_paths:
        for key, cell in tooltip_cells(path, records, gmsts, settings, detail).items():
            cell["file"] = path.name
            cells.setdefault(key, cell)

    counts = Counter()
    kinds = Counter()
    for cell in cells.values():
        for row in cell["refs"]:
            counts["refs"] += 1
            kinds[row["kind"]] += 1
            if row["has_tool_tip"]:
                counts["with_tool_tip"] += 1
            else:
                counts["without_tool_tip"] += 1
            if row.get("lock_level"):
                counts["locked"] += 1
            if row.get("enchant"):
                counts["enchanted"] += 1
            if row.get("effect_ids"):
                counts["with_effects"] += 1
    record_counts = {rec_type: sum(1 for rec in records.values() if rec["record"] == rec_type)
                     for rec_type in TOOLTIP_RECORD_TYPES + ("ENCH",)}
    return {"esms": [path.name for path in esm_paths], "settings": settings,
            "gmst_count": len(gmsts), "records": len(records),
            "record_counts": {name: count for name, count in record_counts.items() if count},
            "counts": dict(counts), "kinds": dict(kinds),
            "cells": {key: cell for key, cell in sorted(cells.items())}}


def report_lines(summary: dict) -> list:
    """The survey as a readable report: one block per cell, one block of lines per reference."""
    lines = ["# The tooltips of the references", "",
             f"Files: {', '.join(summary['esms'])}. {summary['records']} records with a tooltip class, "
             f"{summary['gmst_count']} GMST strings.",
             f"{summary['counts'].get('refs', 0)} references, "
             f"{summary['counts'].get('with_tool_tip', 0)} with a label, "
             f"{summary['counts'].get('without_tool_tip', 0)} without.",
             "Kinds: " + ", ".join(f"{name} {count}" for name, count in
                                   sorted(summary["kinds"].items())),
             "Settings: " + ", ".join(f"{name}={value}" for name, value in
                                      sorted(summary["settings"].items()))]
    for key, cell in summary["cells"].items():
        grid = "" if cell["grid"] is None else f" ({cell['grid'][0]},{cell['grid'][1]})"
        lines += ["", "## " + cell["name"] + grid + f" - {len(cell['refs'])} references", ""]
        for row in cell["refs"]:
            head = f"- 0x{row['refnum']:06x} {row['record']} {row['base_id']}"
            if not row["has_tool_tip"]:
                lines.append(head + ": no tooltip")
                continue
            lines.append(head)
            for line in row["lines"]:
                lines.append("    " + line)
    return lines


def main(argv: list) -> int:
    config = Path("config/paths.json")
    if not config.is_file():
        print(f"ERROR: {config} not found. Run from repo root.", file=sys.stderr)
        return 1
    from paths import load_paths
    paths = load_paths(Path.cwd())
    prefix = Path(argv[1]) if len(argv) > 1 else paths.reports_dir / "tooltips_survey"
    summary = survey(paths.data_dir)
    prefix.parent.mkdir(parents=True, exist_ok=True)
    prefix.with_suffix(".json").write_text(json.dumps(summary, indent=1, ensure_ascii=False),
                                           encoding="utf-8")
    prefix.with_suffix(".txt").write_text("\n".join(report_lines(summary)) + "\n", encoding="utf-8")
    print(f"cells={len(summary['cells'])} refs={summary['counts'].get('refs', 0)} "
          f"labelled={summary['counts'].get('with_tool_tip', 0)} "
          f"silent={summary['counts'].get('without_tool_tip', 0)} records={summary['records']}")
    print(f"tooltips out={prefix.with_suffix('.json')} {prefix.with_suffix('.txt')}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
