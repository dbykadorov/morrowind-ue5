"""Character statistics per OpenMW 0.48 rules (step 41).

Pure Python. Reads Morrowind ESM records: races, classes, skills, spells, birthsigns, NPCs,
creatures and GMST magicka multipliers. Later files in the load order replace records of the
same id (case-insensitive).

NPC auto-calculation (flag 0x10) is implemented for such records.

Record layouts (TASK1.md, little-endian; NAME/FNAM/NPCS are NUL-terminated strings):
  CLAS  NAME, FNAM, CLDT 60 B: int32 Attribute[2]; int32 Specialization; int32 Skills[5][2]
                       ([i][0] secondary, [i][1] primary); int32 IsPlayable; int32 Calc.
  BSGN  NAME, FNAM, NPCS (32 B each).
  SKIL  INDX int32; SKDT 24 B: int32 Attribute; int32 Specialization; float UseValue[4].
  SPEL  NAME, FNAM, SPDT 12 B: int32 Type; int32 Cost; int32 Flags. ENAM 24 B repeated:
                       int16 EffectId; int8 Skill; int8 Attribute;
                       int32 Range, Area, Duration, MagMin, MagMax.
  RACE  RADT 140 B: 7 pairs int32 (Skill, Bonus) = 56 B; 8 pairs int32 (Male, Female) = 64 B;
                       float Height[2]; float Weight[2]; int32 Flags. NPCS = abilities.
  NPC_  FLAG int32 (0x01 female, 0x10 auto-calculate); NPDT 52 B (full) or 12 B (auto-calculate);
                       NPCS = spells. RNAM = race id. CNAM = class id.
  CREA  NPDT 96 B: int32 Type; int32 Level; int32 Attributes[8]; int32 Health, Magicka, Fatigue;
                       int32 Soul (the rest ignored). NPCS = spells.
"""
from __future__ import annotations

import json
import math
import struct
from dataclasses import dataclass, field
from pathlib import Path

from esm_reader import read_record, iter_subrecords, read_gmsts

# attributes
STR, INT, WP, AGI, SPD, END, PER, LCK = range(8)

# magic effects we know how to apply (all other effects are skipped)
EFFECT_FORTIFY_ATTRIBUTE = 79
EFFECT_FORTIFY_SKILL = 83
EFFECT_FORTIFY_MAX_MAGICKA = 84

# record flags
FLAG_DELETED = 0x800
NPC_FLAG_FEMALE = 0x01
NPC_FLAG_AUTO_CALCULATE = 0x10


def _str(payload: bytes) -> str:
    return payload.split(b"\x00", 1)[0].decode("latin-1", errors="replace").strip()


def _record_name(subs) -> str:
    for st, pl in subs:
        if st == "NAME":
            return _str(pl).lower()
    return ""


def _skill_index(subs):
    for st, pl in subs:
        if st == "INDX" and len(pl) >= 4:
            return struct.unpack("<i", pl[:4])[0]
    return None


def _parse_race(key: str, subs) -> dict:
    rec = {"id": key, "name": key, "flags": 0, "skill_bonuses": [],
           "attrs_male": [], "attrs_female": [], "spells": []}
    for st, pl in subs:
        if st == "FNAM":
            rec["name"] = _str(pl)
        elif st == "RADT" and len(pl) >= 140:
            for i in range(7):
                skill, bonus = struct.unpack("<ii", pl[i * 8:(i + 1) * 8])
                if skill >= 0:
                    rec["skill_bonuses"].append((skill, bonus))
            for i in range(8):
                male, female = struct.unpack("<ii", pl[56 + i * 8:56 + (i + 1) * 8])
                rec["attrs_male"].append(male)
                rec["attrs_female"].append(female)
            rec["flags"] = struct.unpack("<i", pl[136:140])[0]
        elif st == "NPCS":
            sp = _str(pl)
            if sp:
                rec["spells"].append(sp)
    return rec


def _parse_class(key: str, subs) -> dict:
    rec = {"id": key, "name": key, "attributes": [-1, -1], "specialization": 0,
           "skills": [[-1, -1] for _ in range(5)], "playable": 0, "calc": 0}
    for st, pl in subs:
        if st == "FNAM":
            rec["name"] = _str(pl)
        elif st == "CLDT" and len(pl) >= 60:
            attr0, attr1 = struct.unpack("<2i", pl[0:8])
            rec["attributes"] = [attr0, attr1]
            rec["specialization"] = struct.unpack("<i", pl[8:12])[0]
            rec["skills"] = [list(struct.unpack("<2i", pl[12 + i * 8:12 + (i + 1) * 8])) for i in range(5)]
            rec["playable"] = struct.unpack("<i", pl[52:56])[0]
            rec["calc"] = struct.unpack("<i", pl[56:60])[0]
    return rec


def _parse_skill(subs) -> dict | None:
    index = _skill_index(subs)
    rec = None
    for st, pl in subs:
        if st == "SKDT" and len(pl) >= 24:
            attribute, specialization = struct.unpack("<2i", pl[0:8])
            use_values = list(struct.unpack("<4f", pl[8:24]))
            rec = {"index": index, "attribute": attribute,
                   "specialization": specialization, "use_values": use_values}
    if index is None or rec is None:
        return None
    return rec


def _parse_spell(key: str, subs) -> dict:
    rec = {"id": key, "name": key, "type": 0, "cost": 0, "flags": 0, "effects": []}
    for st, pl in subs:
        if st == "FNAM":
            rec["name"] = _str(pl)
        elif st == "SPDT" and len(pl) >= 12:
            rec["type"] = struct.unpack("<i", pl[0:4])[0]
            rec["cost"] = struct.unpack("<i", pl[4:8])[0]
            rec["flags"] = struct.unpack("<i", pl[8:12])[0]
        elif st == "ENAM" and len(pl) >= 24:
            effect_id, skill, attribute = struct.unpack("<hbb", pl[0:4])
            rng, area, dur, mag_min, mag_max = struct.unpack("<5i", pl[4:24])
            rec["effects"].append({"effect_id": effect_id, "skill": skill, "attribute": attribute,
                                   "range": rng, "area": area, "duration": dur,
                                   "mag_min": mag_min, "mag_max": mag_max})
    return rec


def _parse_birthsign(key: str, subs) -> dict:
    name = key
    spells = []
    for st, pl in subs:
        if st == "FNAM":
            name = _str(pl)
        elif st == "NPCS":
            sp = _str(pl)
            if sp:
                spells.append(sp)
    return {"id": key, "name": name, "spells": spells}


def _parse_npc(key: str, subs) -> dict:
    rec = {"id": key, "name": key, "flag": 0, "female": False, "auto_calc": False,
           "level": 0, "attributes": [0] * 8, "skills": [0] * 27, "health": 0, "magicka": 0,
           "fatigue": 0, "disposition": 0, "reputation": 0, "rank": 0, "gold": 0,
           "race": None, "class": None, "spells": []}
    npdt = None
    for st, pl in subs:
        if st == "FNAM":
            rec["name"] = _str(pl)
        elif st == "FLAG" and len(pl) >= 4:
            rec["flag"] = struct.unpack("<i", pl[:4])[0]
        elif st == "NPDT":
            npdt = pl
        elif st == "NPCS":
            sp = _str(pl)
            if sp:
                rec["spells"].append(sp)
        elif st == "RNAM":
            race = _str(pl).lower()
            if race:
                rec["race"] = race
        elif st == "CNAM":
            class_ = _str(pl).lower()
            if class_:
                rec["class"] = class_
    rec["female"] = bool(rec["flag"] & NPC_FLAG_FEMALE)
    rec["auto_calc"] = bool(rec["flag"] & NPC_FLAG_AUTO_CALCULATE)
    if npdt is not None and len(npdt) >= 52:
        rec["level"] = struct.unpack("<h", npdt[0:2])[0]
        rec["attributes"] = list(npdt[2:10])
        rec["skills"] = list(npdt[10:37])
        rec["health"], rec["magicka"], rec["fatigue"] = struct.unpack("<HHH", npdt[38:44])
        rec["disposition"], rec["reputation"], rec["rank"] = npdt[44], npdt[45], npdt[46]
        rec["gold"] = struct.unpack("<i", npdt[48:52])[0]
    elif npdt is not None and len(npdt) >= 12:
        rec["level"] = struct.unpack("<h", npdt[0:2])[0]
        rec["disposition"], rec["reputation"], rec["rank"] = npdt[2], npdt[3], npdt[4]
        rec["gold"] = struct.unpack("<i", npdt[8:12])[0]
    return rec


def _parse_creature(key: str, subs) -> dict:
    rec = {"id": key, "name": key, "flag": 0, "type": 0, "level": 0,
           "attributes": [0] * 8, "health": 0, "magicka": 0, "fatigue": 0, "soul": 0,
           "spells": []}
    npdt = None
    for st, pl in subs:
        if st == "FNAM":
            rec["name"] = _str(pl)
        elif st == "FLAG" and len(pl) >= 4:
            rec["flag"] = struct.unpack("<i", pl[:4])[0]
        elif st == "NPDT":
            npdt = pl
        elif st == "NPCS":
            sp = _str(pl)
            if sp:
                rec["spells"].append(sp)
    if npdt is not None and len(npdt) >= 56:
        rec["type"] = struct.unpack("<i", npdt[0:4])[0]
        rec["level"] = struct.unpack("<i", npdt[4:8])[0]
        rec["attributes"] = list(struct.unpack("<8i", npdt[8:40]))
        rec["health"], rec["magicka"], rec["fatigue"] = struct.unpack("<3i", npdt[40:52])
        rec["soul"] = struct.unpack("<i", npdt[52:56])[0]
    return rec


@dataclass
class Store:
    races: dict = field(default_factory=dict)
    classes: dict = field(default_factory=dict)
    birthsigns: dict = field(default_factory=dict)
    skills: dict = field(default_factory=dict)     # index -> record
    spells: dict = field(default_factory=dict)     # id -> record
    npcs: dict = field(default_factory=dict)       # id -> record
    creatures: dict = field(default_factory=dict)  # id -> record
    gmsts: dict = field(default_factory=dict)      # name -> value

    def race_or_none(self, race_id):
        if not race_id:
            return None
        return self.races.get(race_id.lower())

    def spell(self, spell_id):
        if not spell_id:
            return None
        return self.spells.get(spell_id.lower())


def _drop(store: Store, rtype: str, name: str) -> None:
    if rtype == "NPC_":
        store.npcs.pop(name, None)
    elif rtype == "CREA":
        store.creatures.pop(name, None)
    elif rtype == "RACE":
        store.races.pop(name, None)
    elif rtype == "CLAS":
        store.classes.pop(name, None)
    elif rtype == "BSGN":
        store.birthsigns.pop(name, None)
    elif rtype == "SPEL":
        store.spells.pop(name, None)


def load_store(paths) -> Store:
    """Load records from the ESM files in load order (Morrowind.esm, Tribunal.esm, Bloodmoon.esm).

    A record of a later file replaces a record of the same id (case-insensitive); a record flagged
    deleted (0x800) drops the id. GMST values come from the ESM (later file wins per name).
    """
    store = Store()
    for path in [Path(p) for p in paths]:
        for gmst_name, value in read_gmsts(path).items():
            store.gmsts[gmst_name] = value
        with open(path, "rb") as f:
            while True:
                rec = read_record(f)
                if not rec:
                    break
                rtype, flags, data = rec
                subs = iter_subrecords(data)
                if rtype == "GMST":
                    continue  # already read by read_gmsts
                name = _record_name(subs)
                if flags & FLAG_DELETED:
                    _drop(store, rtype, name)
                    if rtype == "SKIL":
                        idx = _skill_index(subs)
                        if idx is not None:
                            store.skills.pop(idx, None)
                    continue
                if rtype == "SKIL":
                    skill = _parse_skill(subs)
                    if skill:
                        store.skills[skill["index"]] = skill
                    continue
                if not name:
                    continue
                if rtype == "RACE":
                    store.races[name] = _parse_race(name, subs)
                elif rtype == "CLAS":
                    store.classes[name] = _parse_class(name, subs)
                elif rtype == "BSGN":
                    store.birthsigns[name] = _parse_birthsign(name, subs)
                elif rtype == "SPEL":
                    store.spells[name] = _parse_spell(name, subs)
                elif rtype == "NPC_":
                    store.npcs[name] = _parse_npc(name, subs)
                elif rtype == "CREA":
                    store.creatures[name] = _parse_creature(name, subs)
    return store


@dataclass
class Stats:
    """An actor. attributes/skills: [base, modifier]; health/magicka/fatigue: [base, current]."""
    store: object = None
    is_player: bool = False
    level: int = 0
    attributes: list = field(default_factory=lambda: [[0, 0] for _ in range(8)])
    skills: list = field(default_factory=lambda: [[0, 0] for _ in range(27)])
    health: list = field(default_factory=lambda: [0, 0])
    magicka: list = field(default_factory=lambda: [0, 0])
    fatigue: list = field(default_factory=lambda: [0, 0])
    fortify_max_magicka: float = 0.0
    notes: list = field(default_factory=list)

    def _magicka_mult(self) -> float:
        if self.store is None:
            return 0.0
        key = "fPCbaseMagickaMult" if self.is_player else "fNPCbaseMagickaMult"
        try:
            return float(self.store.gmsts.get(key, 0.0))
        except (TypeError, ValueError):
            return 0.0

    def set_attribute(self, index, base, modifier=0):
        if not (0 <= index < 8):
            raise ValueError(f"attribute index out of range: {index}")
        base = int(base)
        modifier = int(modifier)
        current = self.attributes[index]
        if current[0] == base and current[1] == modifier:
            return
        self.attributes[index] = [base, modifier]
        if index == INT:
            self.recalculate_magicka()
        elif index in (STR, WP, AGI, END):
            self._recalc_fatigue()

    def set_skill(self, index, base, modifier=0):
        if not (0 <= index < 27):
            raise ValueError(f"skill index out of range: {index}")
        base = int(base)
        modifier = int(modifier)
        current = self.skills[index]
        if current[0] == base and current[1] == modifier:
            return
        self.skills[index] = [base, modifier]

    def set_health(self, value):
        value = int(value)
        self.health = [value, value]

    def set_magicka(self, value):
        value = float(value)
        self.magicka = [value, value]

    def set_fatigue(self, value):
        value = float(value)
        self.fatigue = [value, value]

    def _recalc_fatigue(self):
        strength = self.attributes[STR][0] + self.attributes[STR][1]
        willpower = self.attributes[WP][0] + self.attributes[WP][1]
        agility = self.attributes[AGI][0] + self.attributes[AGI][1]
        endurance = self.attributes[END][0] + self.attributes[END][1]
        base = max(0, strength + willpower + agility + endurance)
        old_base, old_current = self.fatigue
        ratio = (old_current / old_base) if old_base > 0 else 0.0
        self.fatigue = [base, base * ratio]

    def recalculate_magicka(self):
        intelligence = self.attributes[INT][0] + self.attributes[INT][1]
        base = (self._magicka_mult() + self.fortify_max_magicka * 0.1) * intelligence
        old_base, old_current = self.magicka
        ratio = (old_current / old_base) if old_base > 0 else 0.0
        self.magicka = [base, base * ratio]

    def update_health(self):
        endurance = self.attributes[END][0]
        strength = self.attributes[STR][0]
        health = math.floor(0.5 * (strength + endurance))
        self.health = [health, health]

    def current_from_modified(self):
        for dyn in ("health", "magicka", "fatigue"):
            base = getattr(self, dyn)[0]
            setattr(self, dyn, [base, base])

    def _apply_spell_ability(self, spell_id):
        if self.store is None:
            return
        spell = self.store.spells.get(spell_id.lower()) if spell_id else None
        if spell is None:
            return
        if spell["type"] != 1:
            return
        for fx in spell["effects"]:
            applied = False
            if fx["effect_id"] == EFFECT_FORTIFY_ATTRIBUTE:
                attribute = fx["attribute"]
                if 0 <= attribute < 8:
                    self.set_attribute(attribute, self.attributes[attribute][0], self.attributes[attribute][1] + fx["mag_min"])
                    applied = True
            elif fx["effect_id"] == EFFECT_FORTIFY_SKILL:
                skill = fx["skill"]
                if 0 <= skill < 27:
                    self.set_skill(skill, self.skills[skill][0], self.skills[skill][1] + fx["mag_min"])
                    applied = True
            elif fx["effect_id"] == EFFECT_FORTIFY_MAX_MAGICKA:
                self.fortify_max_magicka += fx["mag_min"]
                self.recalculate_magicka()
                applied = True
            if applied and fx["mag_min"] != fx["mag_max"]:
                self.notes.append(spell["id"])

    def apply_abilities(self, spell_ids):
        for spell_id in spell_ids:
            self._apply_spell_ability(spell_id)


def build_player(store: Store, race_id: str, female: bool, class_id: str, birthsign_id: str) -> Stats:
    race = store.race_or_none(race_id)
    if race is None:
        raise ValueError(f"race not found: {race_id}")
    class_ = store.classes.get(class_id.lower())
    if class_ is None:
        raise ValueError(f"class not found: {class_id}")
    sign = store.birthsigns.get(birthsign_id.lower()) if birthsign_id else None

    stats = Stats(store=store, is_player=True, level=1)

    # race attributes
    for i in range(8):
        value = race["attrs_female"][i] if female else race["attrs_male"][i]
        stats.set_attribute(i, value, 0)

    # race skills: 5 + race bonus
    for i in range(27):
        bonus = 0
        for skill_idx, b in race["skill_bonuses"]:
            if skill_idx == i:
                bonus = b
                break
        stats.set_skill(i, 5 + bonus, 0)

    # class: +10 to two attributes, +25 primary skills, +10 secondary skills,
    # +5 to skills of the class's specialization (by SKIL)
    for i in range(2):
        attr = class_["attributes"][i]
        if 0 <= attr < 8:
            stats.set_attribute(attr, stats.attributes[attr][0] + 10, stats.attributes[attr][1])
    for i in range(2):
        bonus = 10 if i == 0 else 25
        for j in range(5):
            index = class_["skills"][j][i]
            if 0 <= index < 27:
                stats.set_skill(index, stats.skills[index][0] + bonus, stats.skills[index][1])
    specialization = class_["specialization"]
    for index, skill in store.skills.items():
        if skill["specialization"] == specialization and 0 <= index < 27:
            stats.set_skill(index, stats.skills[index][0] + 5, stats.skills[index][1])

    # health = floor(0.5 * (strength + endurance)) by base
    stats.update_health()

    # abilities: race + birthsign (player)
    ability_ids = list(race["spells"])
    if sign:
        ability_ids += list(sign["spells"])
    stats.apply_abilities(ability_ids)

    # current of all three dynamics = modified
    stats.current_from_modified()

    return stats


# class specializations (OpenMW 0.48 ESM::Class::Combat / Magic / Stealth)
CLASS_SPEC_COMBAT = 0
CLASS_SPEC_MAGIC = 1
CLASS_SPEC_STEALTH = 2


def _f32(x):
    """Round to IEEE 754 float32 (OpenMW works in float here)."""
    return struct.unpack("<f", struct.pack("<f", x))[0]


def round_ieee_754(d):
    # Python's built-in round() implements IEEE 754 round-half-to-even
    return round(d)


def _npc_bases(store, race, class_, level, female):
    skill_defs = store.skills

    minor_count = [0] * 27
    major_count = [0] * 27
    for minor, major in class_['skills']:
        if 0 <= minor < 27:
            minor_count[minor] += 1
        if 0 <= major < 27:
            major_count[major] += 1

    race_bonus = {}
    for entry in race['skill_bonuses']:
        idx, bonus = entry
        race_bonus.setdefault(idx, bonus)

    slopes = [0.0] * 8
    for idx in range(27):
        rec = skill_defs.get(idx)
        if rec is None:
            continue
        attr = rec.get('attribute')
        if attr is None or not (0 <= attr < 8):
            continue
        if major_count[idx]:
            coef = _f32(1.0)
        elif minor_count[idx]:
            coef = _f32(0.5)
        else:
            coef = _f32(0.2)
        slopes[attr] = _f32(slopes[attr] + coef)

    race_attrs = race['attrs_female'] if female else race['attrs_male']
    class_attrs = class_['attributes']
    attributes = []
    for i in range(8):
        base = int(race_attrs[i]) + 10 * class_attrs.count(i)
        increment = _f32(_f32(int(level) - 1) * slopes[i])
        value = _f32(base + increment)
        value = round_ieee_754(value)
        if value > 100:
            value = 100
        attributes.append(int(value))

    spec = class_['specialization']
    skills = []
    for idx in range(27):
        invest = 10 * minor_count[idx] + 25 * major_count[idx] + 5
        value = _f32(invest)
        bonus = race_bonus.get(idx)
        if bonus is not None:
            value = _f32(value + bonus)
        rec = skill_defs.get(idx)
        if rec is not None and rec.get('specialization') == spec:
            value = _f32(value + _f32(5.0))
            slope_sum = _f32(_f32(1.0 if (minor_count[idx] or major_count[idx])
                                 else 0.1) + _f32(0.5))
        else:
            slope_sum = _f32(1.0 if (minor_count[idx] or major_count[idx])
                             else 0.1)
        value = _f32(value + _f32(slope_sum * _f32(int(level) - 1)))
        value = round_ieee_754(value)
        if value > 100:
            value = 100
        skills.append(int(value))

    growth = 3
    if spec == CLASS_SPEC_COMBAT:
        growth += 2
    elif spec == CLASS_SPEC_STEALTH:
        growth += 1
    if END in class_attrs:
        growth += 1
    health = math.floor(_f32(0.5 * _f32(attributes[STR] + attributes[END])))
    health += (int(level) - 1) * growth
    return (attributes, skills, int(health))


def _autocalc_npc(store: Store, record: dict, notes: list | None):
    """Auto-calculate stats for an NPC with flag 0x10 (OpenMW 0.48 rules).

    Returns Stats, or None (with a note) when the race or class is missing from the store.
    """
    npc_id = record["id"]
    if not record.get("class"):
        if notes is not None:
            notes.append(f"{npc_id}: no class")
        return None
    class_ = store.classes.get(record["class"].lower())
    if class_ is None:
        if notes is not None:
            notes.append(f"{npc_id}: no class")
        return None
    race = store.race_or_none(record["race"])
    if race is None:
        if notes is not None:
            notes.append(f"{npc_id}: no race")
        return None

    stats = Stats(store=store, level=record["level"])
    level = record["level"]
    stats.set_health(10)
    stats.set_magicka(10)
    stats.set_fatigue(10)

    # Initialize dynamic stat ratios before applying the calculated bases.
    for i in range(8):
        value = race["attrs_female"][i] if record["female"] else race["attrs_male"][i]
        stats.set_attribute(i, value, 0)
    for i in range(2):
        attr = class_["attributes"][i]
        if 0 <= attr < 8:
            current = stats.attributes[attr]
            stats.set_attribute(attr, current[0] + 10, current[1])

    attributes, skills, health = _npc_bases(store, race, class_, level, record["female"])
    for index, value in enumerate(attributes):
        stats.set_attribute(index, value, 0)
    stats.set_health(health)
    for index, value in enumerate(skills):
        stats.set_skill(index, value, 0)

    stats.recalculate_magicka()

    # abilities: race, then the NPC itself
    ability_ids = list(race["spells"]) + list(record["spells"])
    stats.apply_abilities(ability_ids)

    return stats


def npc(store: Store, id: str, notes=None):
    record = store.npcs.get(id.lower())
    if record is None:
        return None
    if record["auto_calc"]:
        return _autocalc_npc(store, record, notes)

    stats = Stats(store=store, level=record["level"])

    # attributes from NPDT (side effects of setAttribute apply as usual)
    for i in range(8):
        stats.set_attribute(i, record["attributes"][i], 0)
    for i in range(27):
        stats.set_skill(i, record["skills"][i], 0)
    stats.set_health(record["health"])
    stats.set_magicka(record["magicka"])
    stats.set_fatigue(record["fatigue"])

    # abilities: race, then the NPC itself
    ability_ids = []
    race = store.race_or_none(record["race"])
    if race:
        ability_ids += list(race["spells"])
    ability_ids += list(record["spells"])
    stats.apply_abilities(ability_ids)

    return stats


def creature(store: Store, id: str):
    record = store.creatures.get(id.lower())
    if record is None:
        return None

    stats = Stats(store=store, level=record["level"])
    for i in range(8):
        stats.set_attribute(i, record["attributes"][i], 0)
    stats.set_health(record["health"])
    stats.set_magicka(record["magicka"])
    stats.set_fatigue(record["fatigue"])

    # abilities of the creature itself (creatures have no race)
    stats.apply_abilities(list(record["spells"]))

    return stats


def build_fixture(store: Store, player_args: tuple) -> dict:
    """Build the fixture: the player (Dark Elf, male, Battlemage, Fay), every NPC (including
    auto-calculated ones), every creature, and the notes collected during ability application."""
    race_id, female, class_id, birthsign_id = player_args
    player = build_player(store, race_id, female, class_id, birthsign_id)
    player_entry = {
        "id": "player",
        "level": player.level,
        "female": bool(female),
        "race": race_id.lower(),
        "class": class_id.lower(),
        "birthsign": birthsign_id.lower(),
        "attributes": player.attributes,
        "skills": player.skills,
        "health": player.health,
        "magicka": player.magicka,
        "fatigue": player.fatigue,
    }
    notes = list(player.notes)
    npcs = {}
    for npc_id, record in store.npcs.items():
        note_buf: list = []
        st = npc(store, npc_id, notes=note_buf)
        notes.extend(note_buf)
        if st is None:
            continue
        npcs[npc_id] = {
            "id": npc_id,
            "level": st.level,
            "female": bool(record["female"]),
            "race": record["race"],
            "attributes": st.attributes,
            "skills": st.skills,
            "health": st.health,
            "magicka": st.magicka,
            "fatigue": st.fatigue,
        }
        notes.extend(st.notes)
    creatures = {}
    for creature_id, record in store.creatures.items():
        st = creature(store, creature_id)
        if st is None:
            continue
        creatures[creature_id] = {
            "id": creature_id,
            "level": st.level,
            "attributes": st.attributes,
            "skills": [],  # creatures carry no skills
            "health": st.health,
            "magicka": st.magicka,
            "fatigue": st.fatigue,
        }
        notes.extend(st.notes)

    notes = list(dict.fromkeys(notes))
    return {"player": player_entry, "npcs": npcs, "creatures": creatures, "notes": notes}


def dump_fixture(fixture: dict) -> str:
    """The fixture as JSON with one line per actor, so a change of one actor is one line of a diff."""
    def line(value) -> str:
        return json.dumps(value, ensure_ascii=False, separators=(",", ":"))

    parts = ['{\n"player":' + line(fixture["player"])]
    for group in ("npcs", "creatures"):
        rows = [f"{line(key)}:{line(value)}" for key, value in sorted(fixture[group].items())]
        parts.append(f'"{group}":{{\n' + ",\n".join(rows) + "\n}")
    parts.append('"notes":' + line(fixture["notes"]))
    return ",\n".join(parts) + "\n}\n"


def main():
    root = Path(__file__).resolve().parents[2]
    if (root / "config" / "paths.json").is_file():
        from paths import load_paths
        data_dir = load_paths(root).data_dir
    else:
        data_dir = root / "runtime" / "mw"
    paths = [data_dir / "Morrowind.esm",
             data_dir / "Tribunal.esm",
             data_dir / "Bloodmoon.esm"]
    store = load_store(paths)
    fixture = build_fixture(store, ("Dark Elf", False, "Battlemage", "Fay"))
    out = root / "tests" / "fixtures" / "stats_reference.json"
    out.write_text(dump_fixture(fixture), encoding="utf-8", newline="\n")
    print(f"written: {out}")
    print(f"npcs: {len(fixture['npcs'])}, creatures: {len(fixture['creatures'])}, notes: {fixture['notes']}")


if __name__ == "__main__":
    main()
