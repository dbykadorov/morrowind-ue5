#!/usr/bin/env python3
"""Dialogue records: the DIAL topics and the INFO responses that belong to them, and the filter that decides
which response an actor would give.

# The records

`Dialogue::load` and `Dialogue::readInfo` of vendor/OpenMW-src/loaddial.cpp give a DIAL record: a NAME id and a
one byte DATA type (Topic 0, Voice 1, Greeting 2, Persuasion 3, Journal 4; Unknown -1 for a deleted topic). The
INFO records of a topic follow it in the file, until the next record that is not an INFO.

`DialInfo::load` of vendor/OpenMW-src/loadinfo.cpp gives an INFO: an INAM id, a PNAM previous and a NNAM next
id - the INFOs of one topic form a linked list, and the order of that list is the order the filter walks them,
because `Dialogue::readInfo` inserts a record after the one its PNAM names. Then a 12 byte DATA (an unknown int,
a disposition for a response or a journal index for a journal entry - the two share a union - and the signed
bytes rank, gender, PC rank), the speaker filters ONAM actor / RNAM race / CNAM class / FNAM faction (the id
"FFFF" means factionless) / ANAM cell / DNAM PC faction, a SNAM sound, a NAME text, the SCVR conditions, a BNAM
result script, one of QSTN / QSTF / QSTR for the quest journal entries of Tribunal and later, and a DELE.

# The conditions

An SCVR subrecord carries a rule string and its value is the INTV or FLTV subrecord right behind it
(`Variant::read` with `Format_Info` of vendor/OpenMW-src/variant.cpp: only those two are allowed there). The
rule string is five characters and a name: a byte OpenMW never reads, the type character that
`SelectWrapper::getFunction` switches on, two characters that `decodeFunction` reads as a decimal function index
for type "1" and that name the value of the other types ("JX" for a journal topic, "IX" for an item, "sX" or
"fX" for a script variable), the compare character that `selectCompareImp` switches on, and the name of the
thing the condition is about (`getName` is the rest of the string).

`SelectWrapper::getFunction`, `decodeFunction`, `getArgument`, `getType` and `isNpcOnly` of
vendor/OpenMW-src/selectwrapper.cpp name the functions; this module keeps the OpenMW names ("Function_Journal",
"Function_PcLevel", ...) so a survey row can be read against filter.cpp.

# The filter

`Filter::testActor`, `testPlayer`, `testDisposition`, `testSelectStructs` and `list` of
vendor/OpenMW-src/filter.cpp decide what an actor says: the speaker of the INFO (its actor id, race, class,
faction and rank, and the gender of the INFO against the sex of the speaker), the player (its faction and rank,
and the cell it stands in - a cell filter matches by prefix), the SCVR conditions, and at the end the
disposition of the actor. The first INFO that passes wins, unless the caller asks for all of them.

The conditions this filter can answer are the ones that need no script: the journal index, the items and the
deaths of the player, the level, gender, attributes and skills of the player, the same-gender, same-race and
same-faction tests, the not-id, not-faction, not-class, not-race and not-cell tests, the choice, the rank and
reputation of the actor and of the player in its faction, and whether the actor talked to the player. The three
that need a script - Function_Global, Function_Local, Function_NotLocal - are answered when the State knows the
globals of the load order and the locals of the script of the actor (runtime step 23 portion 3, and portion 3c
for the actor with no script); a State that read no GLOB and no SCPT record leaves them unanswered, which is what
`Type_None` does in `testSelectStruct`. With
strict=True an unanswered condition decides nothing instead and the INFO is left out: that is what the survey
and the tests use when they want the answers the filter really gives.

`Store<ESM::Dialogue>::setUp` of vendor/OpenMW-src/store.cpp sorts the topics by their id with a plain string
compare, so `topics_of_type` walks them the same way and `startDialogue` tries "Greeting 0" before "Greeting 1".
`ESMStore::load` of vendor/OpenMW-src/esmstore.cpp:173-176 gives every INFO to
`Dialogue::readInfo(esm, esm.getIndex() != 0)`: the INFOs of the first file of the load order are appended in the
order of that file, and only the INFOs of a later file are placed by the chain. Within one file the INFO chain of
a topic is already in the order of the file - no topic of Morrowind.esm, Tribunal.esm or Bloodmoon.esm is moved by
`info_order` - and every topic of Morrowind.esm holds exactly one chain (2355 of its 2358 INFOs end a chain). Only
a record a later file re-links, a no-PNAM record a later file adds, and a record whose PNAM names a record of
another topic, change it.

Run from repo root for the report over the ESMs of config/paths.json:
  python tools/tes3tool/dialogue.py [out_prefix]
It writes <prefix>.json and <prefix>.txt, by default runtime/cache/reports/dialogue_survey.
"""
from __future__ import annotations

import json
import struct
import sys
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from esm_reader import iter_subrecords, read_record  # noqa: E402

# --------------------------------------------------------------------------- DIAL

REC_DIALOGUE = "DIAL"
REC_INFO = "INFO"

# ESM::Dialogue::Type of vendor/OpenMW-src/loaddial.hpp. Unknown (-1) is what a deleted topic gets.
DIAL_TYPE_NAMES = {0: "topic", 1: "voice", 2: "greeting", 3: "persuasion", 4: "journal", -1: "unknown"}
DIAL_TOPIC = 0
DIAL_VOICE = 1
DIAL_GREETING = 2
DIAL_PERSUASION = 3
DIAL_JOURNAL = 4

# The greeting topics of Morrowind: OpenMW's DialogueManager::startDialogue walks every topic of type Greeting
# in the order of the store (the ids sorted, case insensitive) and takes the first INFO that passes.
GREETING_PREFIX = "greeting"

# --------------------------------------------------------------------------- INFO

# ESM::DialInfo::Gender and ESM::DialInfo::QuestStatus of vendor/OpenMW-src/loadinfo.hpp.
GENDER_NA = -1
GENDER_NAMES = {-1: "any", 0: "male", 1: "female"}
QUEST_STATUS_NAMES = {0: "none", 1: "name", 2: "finished", 3: "restart"}
# The FNAM faction id that means "the actor must belong to no faction at all" (loadinfo.cpp compares it to
# "FFFF"; the writer never produces it, so it is a marker only).
FACTIONLESS_ID = "FFFF"
# The DATA subrecord of an INFO: int unknown, int disposition-or-journal-index, and four signed bytes.
INFO_DATA_SIZE = 12

# The compare character of an SCVR rule (selectCompareImp of vendor/OpenMW-src/selectwrapper.cpp).
COMPARE_NAMES = {"0": "==", "1": "!=", "2": ">", "3": ">=", "4": "<", "5": "<="}

# The type character of an SCVR rule (SelectWrapper::getFunction). Type "1" names a function by its index; the
# other types name the value of the condition directly.
SELECT_TYPE_FUNCTIONS = {
    "2": "Function_Global",
    "3": "Function_Local",
    "4": "Function_Journal",
    "5": "Function_Item",
    "6": "Function_Dead",
    "7": "Function_NotId",
    "8": "Function_NotFaction",
    "9": "Function_NotClass",
    "A": "Function_NotRace",
    "B": "Function_NotCell",
    "C": "Function_NotLocal",
}

# decodeFunction: the function index of a type "1" rule. The index also carries the argument of the function
# (getArgument): the dynamic stat, the attribute, the skill and the AI setting it asks about.
FUNCTION_NAMES = {
    0: "Function_RankLow",
    1: "Function_RankHigh",
    2: "Function_RankRequirement",
    3: "Function_Reputation",
    4: "Function_HealthPercent",
    5: "Function_PCReputation",
    6: "Function_PcLevel",
    7: "Function_PcHealthPercent",
    8: "Function_PcDynamicStat",
    9: "Function_PcDynamicStat",
    10: "Function_PcAttribute",
    38: "Function_PcGender",
    39: "Function_PcExpelled",
    40: "Function_PcCommonDisease",
    41: "Function_PcBlightDisease",
    42: "Function_PcClothingModifier",
    43: "Function_PcCrimeLevel",
    44: "Function_SameGender",
    45: "Function_SameRace",
    46: "Function_SameFaction",
    47: "Function_FactionRankDiff",
    48: "Function_Detected",
    49: "Function_Alarmed",
    50: "Function_Choice",
    58: "Function_PcCorprus",
    59: "Function_Weather",
    60: "Function_PcVampire",
    61: "Function_Level",
    62: "Function_Attacked",
    63: "Function_TalkedToPc",
    64: "Function_PcDynamicStat",
    65: "Function_CreatureTargetted",
    66: "Function_FriendlyHit",
    71: "Function_ShouldAttack",
    72: "Function_Werewolf",
    73: "Function_WerewolfKills",
}
# The indexes that stand for a family of functions, with the argument they select.
FUNCTION_SKILL = {index: index - 11 for index in range(11, 38)}     # 11..37: skill 0..26
FUNCTION_ATTRIBUTE = {10: 0, 51: 1, 52: 2, 53: 3, 54: 4, 55: 5, 56: 6, 57: 7}
FUNCTION_DYNAMIC_STAT = {8: 1, 9: 2, 64: 0}                          # 0 health, 1 magicka, 2 fatigue
FUNCTION_AI_SETTING = {67: 1, 68: 0, 69: 3, 70: 2}                   # 0 fight, 1 flee, 2 alarm, 3 voice

# SelectWrapper::getType: how filter.cpp reads the value of a condition.
SELECT_TYPE_INTEGER = {
    "Function_Journal", "Function_Item", "Function_Dead", "Function_Choice", "Function_AiSetting",
    "Function_PcAttribute", "Function_PcSkill", "Function_FriendlyHit", "Function_PcLevel",
    "Function_PcGender", "Function_PcClothingModifier", "Function_PcCrimeLevel", "Function_RankRequirement",
    "Function_Level", "Function_PCReputation", "Function_Weather", "Function_Reputation",
    "Function_FactionRankDiff", "Function_WerewolfKills", "Function_RankLow", "Function_RankHigh",
    "Function_CreatureTargetted",
}
SELECT_TYPE_NUMERIC = {"Function_Global", "Function_Local", "Function_NotLocal", "Function_PcDynamicStat",
                       "Function_PcHealthPercent", "Function_HealthPercent"}
SELECT_TYPE_BOOLEAN = {"Function_False", "Function_SameGender", "Function_SameRace", "Function_SameFaction",
                       "Function_PcCommonDisease", "Function_PcBlightDisease", "Function_PcCorprus",
                       "Function_PcExpelled", "Function_PcVampire", "Function_TalkedToPc", "Function_Alarmed",
                       "Function_Detected", "Function_Attacked", "Function_ShouldAttack", "Function_Werewolf"}
SELECT_TYPE_INVERTED = {"Function_NotId", "Function_NotFaction", "Function_NotClass", "Function_NotRace",
                        "Function_NotCell"}


def select_type(function: str) -> str:
    """The name SelectWrapper::getType gives the value of a function: integer, numeric, boolean, inverted, none."""
    if function in SELECT_TYPE_INTEGER:
        return "integer"
    if function in SELECT_TYPE_NUMERIC:
        return "numeric"
    if function in SELECT_TYPE_BOOLEAN:
        return "boolean"
    if function in SELECT_TYPE_INVERTED:
        return "inverted"
    return "none"


def select_argument(index: int) -> int:
    """getArgument: the dynamic stat, attribute, skill or AI setting a function index stands for."""
    if index in FUNCTION_AI_SETTING:
        return FUNCTION_AI_SETTING[index]
    if index in FUNCTION_ATTRIBUTE:
        return FUNCTION_ATTRIBUTE[index]
    if index in FUNCTION_SKILL:
        return FUNCTION_SKILL[index]
    if index in FUNCTION_DYNAMIC_STAT:
        return FUNCTION_DYNAMIC_STAT[index]
    return 0


def function_name(index: int) -> str:
    """decodeFunction: the OpenMW name of a function index; an index it does not know is Function_False."""
    if index in FUNCTION_NAMES:
        return FUNCTION_NAMES[index]
    if index in FUNCTION_SKILL:
        return "Function_PcSkill"
    if index in FUNCTION_ATTRIBUTE:
        return "Function_PcAttribute"
    if index in FUNCTION_DYNAMIC_STAT:
        return "Function_PcDynamicStat"
    if index in FUNCTION_AI_SETTING:
        return "Function_AiSetting"
    return "Function_False"


class DialogueError(Exception):
    """A record this module could not read."""


def _string(payload: bytes) -> str:
    """Subrecord payload as a NUL terminated latin-1 string."""
    return payload.split(b"\x00")[0].decode("latin-1", errors="replace").strip()


# --------------------------------------------------------------------------- the records


def parse_dialogue(data: bytes) -> dict:
    """Parse a DIAL record: id, type and whether it is deleted (loaddial.cpp loadData).

    A DIAL of a deleted topic carries a DELE and no DATA, and OpenMW sets its type to Unknown (-1).
    """
    dial = {"id": "", "type": -1, "deleted": False}
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME" and not dial["id"]:
            dial["id"] = _string(payload)
        elif sub_type == "DATA" and payload:
            dial["type"] = payload[0] if len(payload) == 1 else -1
        elif sub_type == "DELE":
            dial["deleted"] = True
            dial["type"] = -1
    dial["type_name"] = DIAL_TYPE_NAMES.get(dial["type"], "unknown")
    return dial


def parse_select_rule(rule: str) -> dict:
    """The five characters and the name of an SCVR rule string, as selectwrapper.cpp reads them.

    The first character is kept but never used: OpenMW reads the type at [1], the function index at [2:4], the
    compare at [4] and the name from [5].
    """
    out = {"rule": rule, "unknown": rule[:1], "type": rule[1:2], "tag": rule[2:4],
           "compare": COMPARE_NAMES.get(rule[4:5], rule[4:5]), "name": rule[5:]}
    if out["type"] == "1":
        try:
            index = int(rule[2:4])
        except ValueError:
            index = -1  # istringstream leaves 0; decodeFunction has no case for a name, so Function_False
            out["index"] = None
        else:
            out["index"] = index
        out["function"] = function_name(index) if out["index"] is not None else "Function_False"
    else:
        out["index"] = None
        out["function"] = SELECT_TYPE_FUNCTIONS.get(out["type"], "Function_None")
    out["argument"] = select_argument(out["index"]) if out["index"] is not None else 0
    out["select_type"] = select_type(out["function"])
    return out


def parse_info(data: bytes) -> dict:
    """Parse one INFO record (loadinfo.cpp DialInfo::load).

    Every SCVR condition is the rule string and the value of the INTV or FLTV subrecord that follows it, so the
    two are paired here the way Variant::read does. The DATA union keeps both names: "disposition" is what a
    response uses, "journal_index" what a journal entry uses.
    """
    info = {
        "id": "", "prev": "", "next": "", "deleted": False,
        "actor": "", "race": "", "class": "", "faction": "", "faction_less": False,
        "pc_faction": "", "cell": "", "sound": "", "text": "", "result_script": "",
        "unknown1": 0, "disposition": 0, "journal_index": 0,
        "rank": -1, "gender": GENDER_NA, "pc_rank": -1, "unknown2": 0,
        "quest_status": "none", "conditions": [],
    }
    pending_rule = None
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "INAM":
            info["id"] = _string(payload)
        elif sub_type == "PNAM":
            info["prev"] = _string(payload)
        elif sub_type == "NNAM":
            info["next"] = _string(payload)
        elif sub_type == "DATA" and len(payload) >= INFO_DATA_SIZE:
            (info["unknown1"], value, info["rank"], info["gender"],
             info["pc_rank"], info["unknown2"]) = struct.unpack("<ii4b", payload[:INFO_DATA_SIZE])
            info["disposition"] = value
            info["journal_index"] = value
        elif sub_type == "ONAM":
            info["actor"] = _string(payload)
        elif sub_type == "RNAM":
            info["race"] = _string(payload)
        elif sub_type == "CNAM":
            info["class"] = _string(payload)
        elif sub_type == "FNAM":
            info["faction"] = _string(payload)
            info["faction_less"] = info["faction"] == FACTIONLESS_ID
        elif sub_type == "ANAM":
            info["cell"] = _string(payload)
        elif sub_type == "DNAM":
            info["pc_faction"] = _string(payload)
        elif sub_type == "SNAM":
            info["sound"] = _string(payload)
        elif sub_type == "NAME":
            info["text"] = _string(payload)
        elif sub_type == "SCVR":
            pending_rule = parse_select_rule(_string(payload))
        elif sub_type in ("INTV", "FLTV") and pending_rule is not None:
            condition = pending_rule
            condition["value_type"] = "int" if sub_type == "INTV" else "float"
            condition["value"] = (struct.unpack("<i", payload[:4])[0] if sub_type == "INTV"
                                  else struct.unpack("<f", payload[:4])[0])
            info["conditions"].append(condition)
            pending_rule = None
        elif sub_type == "BNAM":
            info["result_script"] = _string(payload)
        elif sub_type in ("QSTN", "QSTF", "QSTR"):
            info["quest_status"] = {"QSTN": "name", "QSTF": "finished", "QSTR": "restart"}[sub_type]
        elif sub_type == "DELE":
            info["deleted"] = True
    return info


def info_order(infos: list, merge=False) -> list:
    if isinstance(merge, (list, tuple)):
        merges = merge
    else:
        merges = [bool(merge)] * len(infos)

    slots = []
    records = {}
    id_slot = {}
    next_slot = 0

    for rec, m in zip(infos, merges):
        fid = rec['id'].lower()
        raw_prev = rec['prev']

        if m:
            existing = id_slot.get(fid)
            if existing is not None:
                if records[existing]['prev'] == raw_prev:
                    records[existing] = rec
                    continue
                slots.remove(existing)
                del id_slot[fid]

        new_slot = next_slot
        next_slot += 1

        if m:
            if not raw_prev:
                pos = 0
            else:
                fprev = raw_prev.lower()
                anchor = id_slot.get(fprev)
                if anchor is not None:
                    pos = slots.index(anchor) + 1
                else:
                    pos = len(slots)
            slots.insert(pos, new_slot)
        else:
            slots.append(new_slot)

        records[new_slot] = rec
        id_slot[fid] = new_slot

    return [records[s] for s in slots]


# --------------------------------------------------------------------------- the store


class DialogueStore:
    """The DIAL topics of one ESM, each with the INFOs that follow it in the file."""

    def __init__(self):
        self.dialogues = {}          # lower-case topic id -> {"id", "type", "type_name", "infos": [...]}
        self.order = []              # topic ids in file order
        self.counts = Counter()      # record counts of the file this store read
        self.merges = {}             # lower-case topic id -> the readInfo merge flag of every INFO of it

    @classmethod
    def from_esm(cls, esm_path: Path, merge: bool = False) -> "DialogueStore":
        """Every DIAL and its INFOs of one ESM, in file order.

        `merge` is the flag `Dialogue::readInfo` gets for the INFOs of this file: false for the first file of
        the load order, true for a later one (esmstore.cpp:176 `esm.getIndex() != 0`).
        """
        store = cls()
        store.add_esm(esm_path, merge=merge)
        store.finish()
        return store

    @classmethod
    def from_esms(cls, esm_paths: list) -> "DialogueStore":
        """Several files of one load order merged into one store.

        `ESMStore::load` of vendor/OpenMW-src/esmstore.cpp reads the files one after the other and gives
        every INFO to the Dialogue object its id already has, with `readInfo(esm, esm.getIndex() != 0)`;
        the INFOs of the first file therefore keep the order of that file and those of a later file follow
        the merge rules of readInfo. This is what Data/MwDialogue.cpp AddEsms does with the same list.
        """
        store = cls()
        for index, path in enumerate(esm_paths):
            store.add_esm(path, merge=index != 0)
        store.finish()
        return store

    def add_esm(self, esm_path: Path, merge: bool) -> None:
        """Read the DIAL and INFO records of one file into this store, without ordering the topics yet."""
        current = None
        current_key = None
        with open(esm_path, "rb") as f:
            while True:
                rec = read_record(f)
                if not rec:
                    break
                rec_type, _, data = rec
                if rec_type == REC_DIALOGUE:
                    dial = parse_dialogue(data)
                    self.counts["dial"] += 1
                    self.counts["dial_" + dial["type_name"]] += 1
                    if dial["deleted"]:
                        self.counts["dial_deleted"] += 1
                    key = dial["id"].lower()
                    current = self.dialogues.get(key)
                    current_key = key
                    if current is None:
                        current = {"id": dial["id"], "type": dial["type"], "type_name": dial["type_name"],
                                   "deleted": dial["deleted"], "infos": [], "file": Path(esm_path).name}
                        self.dialogues[key] = current
                        self.order.append(key)
                        self.merges[key] = []
                    if dial["deleted"]:
                        current["infos"] = []
                        self.merges[key] = []
                elif rec_type == REC_INFO and current is not None:
                    info = parse_info(data)
                    self.counts["info"] += 1
                    if info["deleted"]:
                        self.counts["info_deleted"] += 1
                    if info["conditions"]:
                        self.counts["info_with_conditions"] += 1
                    current["infos"].append(info)
                    self.merges[current_key].append(merge)
                else:
                    current = None
                    current_key = None

    def finish(self) -> None:
        """Build the chain of every topic from the records read so far, with the flag of their file."""
        for key in self.order:
            topic = self.dialogues[key]
            topic["infos"] = info_order(topic["infos"], self.merges.get(key, []))

    def topic(self, topic_id: str) -> dict | None:
        return self.dialogues.get(topic_id.lower())

    def topics_of_type(self, type_name: str) -> list:
        """Topics of one type in the order OpenMW walks the store.

        Store<ESM::Dialogue>::setUp of vendor/OpenMW-src/store.cpp sorts the topics by their id with a plain
        string compare, so the case of the id matters: "Greeting 0" .. "Greeting 9" in that order.
        """
        return [self.dialogues[key] for key in sorted(self.dialogues, key=lambda k: self.dialogues[k]["id"])
                if self.dialogues[key]["type_name"] == type_name and not self.dialogues[key]["deleted"]]

    def infos_of(self, topic_id: str) -> list:
        topic = self.topic(topic_id)
        return topic["infos"] if topic else []

    def topics_said_by(self, actor_id: str) -> list:
        """Topics that name one actor in an INFO, either on that INFO or on no INFO at all."""
        wanted = actor_id.lower()
        out = []
        for key in self.order:
            topic = self.dialogues[key]
            if any(info["actor"].lower() == wanted for info in topic["infos"]):
                out.append(topic)
        return out


# --------------------------------------------------------------------------- the filter


def parse_npc_brief(data: bytes) -> dict:
    """What an NPC_ record says about the person: id, race, class, faction, sex and the NPDT numbers.

    loadnpc.cpp: RNAM race, CNAM class, ANAM faction (the faction field of the record; OpenMW's fallback of
    looking for a faction with the id of the NPC is not done here), SCRI script, FLAG bit 0x0001 female, and
    NPDT - 12 bytes for an NPC with auto-calculated stats (level, disposition, reputation, rank, gold) or 52
    bytes with the attributes and the skills in front.
    """
    npc = {"id": "", "name": "", "race": "", "class": "", "faction": "", "script": "",
           "female": False, "level": 1, "disposition": 0, "reputation": 0, "rank": 0, "gold": 0}
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME" and not npc["id"]:
            npc["id"] = _string(payload)
        elif sub_type == "FNAM":
            npc["name"] = _string(payload)
        elif sub_type == "RNAM":
            npc["race"] = _string(payload)
        elif sub_type == "CNAM":
            npc["class"] = _string(payload)
        elif sub_type == "ANAM":
            npc["faction"] = _string(payload)
        elif sub_type == "SCRI":
            npc["script"] = _string(payload)
        elif sub_type == "FLAG" and len(payload) >= 4:
            npc["female"] = bool(struct.unpack("<I", payload[:4])[0] & 0x0001)
        elif sub_type == "NPDT" and len(payload) in (12, 52):
            if len(payload) == 12:
                level, disposition, reputation, rank = struct.unpack("<hBBB", payload[:5])
                gold = struct.unpack("<i", payload[8:12])[0]
            else:
                level = struct.unpack_from("<h", payload, 0)[0]
                disposition, reputation, rank = struct.unpack_from("<BBB", payload, 44)
                gold = struct.unpack_from("<i", payload, 48)[0]
            npc["level"], npc["disposition"] = level, disposition
            npc["reputation"], npc["rank"], npc["gold"] = reputation, rank, gold
    return npc


def read_npc_brief(esm_paths, npc_id: str) -> dict:
    """The NPC_ record of one id, from the last file that carries it."""
    wanted = npc_id.lower()
    found = {}
    for path in esm_paths:
        with open(path, "rb") as f:
            while True:
                rec = read_record(f)
                if not rec:
                    break
                rec_type, _, data = rec
                if rec_type != "NPC_":
                    continue
                brief = parse_npc_brief(data)
                if brief["id"].lower() == wanted:
                    found = brief
    return found


class Speaker:
    """The actor a dialogue is with: what testActor and the actor-only conditions ask about."""

    def __init__(self, rec_id="", race="", class_name="", faction="", rank=-1, female=False,
                 cell="", disposition=0, level=1, reputation=0, script="", is_npc=True):
        self.rec_id = rec_id
        self.race = race
        self.class_name = class_name
        self.faction = faction
        self.rank = rank
        self.female = female
        self.cell = cell
        self.disposition = disposition
        self.level = level
        self.reputation = reputation
        self.script = script
        self.is_npc = is_npc

    @classmethod
    def from_npc(cls, npc: dict, cell: str = "", disposition: int | None = None) -> "Speaker":
        """A Speaker from the parse_npc_brief record of this module.

        disposition=None keeps the base disposition of the NPDT; the scene can hand the derived one instead.
        """
        return cls(rec_id=npc.get("id", ""), race=npc.get("race", ""), class_name=npc.get("class", ""),
                   faction=npc.get("faction", ""),
                   # NPC::getFactionRank of loadnpc.cpp: no faction, no rank.
                   rank=-1 if not npc.get("faction") else npc.get("rank", 0),
                   female=bool(npc.get("female")), cell=cell,
                   disposition=npc.get("disposition", 0) if disposition is None else disposition,
                   level=npc.get("level", 1), reputation=npc.get("reputation", 0),
                   script=npc.get("script", ""))


class Player:
    """The player testPlayer and the player conditions ask about."""

    def __init__(self, race="", class_name="", female=False, cell="", level=1, faction_ranks=None,
                 journal=None, items=None, deaths=None, reputation=0, crime_level=0,
                 attributes=None, skills=None):
        self.race = race
        self.class_name = class_name
        self.female = female
        self.cell = cell
        self.level = level
        self.faction_ranks = faction_ranks or {}   # lower-case faction id -> rank
        self.journal = journal or {}               # lower-case topic id -> journal index
        self.items = items or {}                   # lower-case item id -> count
        self.deaths = deaths or {}                 # lower-case id -> death count
        self.reputation = reputation
        self.crime_level = crime_level
        self.attributes = attributes or {}         # index 0..7 -> value
        self.skills = skills or {}                 # index 0..26 -> value

    def rank_in(self, faction: str) -> int:
        """getFactionRank: the rank of the player in a faction, -1 when it is in none."""
        return self.faction_ranks.get(faction.lower(), -1)

    def count_item(self, item_id: str) -> int:
        """ContainerStore::count of Function_Item."""
        return self.items.get(item_id.lower(), 0)


class State:
    """The parts of the world a condition can ask about that are not the speaker or the player.

    `globals` are the GLOB records of the load order with the value the world has given them (MWWorld::
    GlobalVariables: "internally all globals are float :(" in testSelectStructNumeric), keyed lower-cased; a name
    that is not there reads 0, which is what GlobalVariables::operator[] hands out. `local_types` are the names
    the script of the speaker declares (ScriptManager::getLocals over the SCPT source, 's' 'l' or 'f') and
    `locals` the values its reference has written (ESM::PagedLocals); a declared name it never wrote is 0.

    None for `globals` or `local_types` means this run does not know them at all - the state of a survey that
    read no GLOB and no SCPT record. The conditions of that kind are then left unanswered: they pass, and strict
    mode rejects the INFO, which is what the report of the step calls the honest answer.
    """

    def __init__(self, choice=-1, talked_to_pc=False, exterior=True, weather=0,
                 globals=None, local_types=None, locals=None):  # noqa: A002 - the OpenMW name
        self.choice = choice
        self.talked_to_pc = talked_to_pc
        self.exterior = exterior
        self.weather = weather
        self.globals = None if globals is None else {str(k).lower(): float(v) for k, v in globals.items()}
        self.local_types = None if local_types is None else {str(k).lower(): v for k, v in local_types.items()}
        self.locals = {} if locals is None else {str(k).lower(): float(v) for k, v in locals.items()}


def select_compare(compare: str, value, wanted) -> bool:
    """selectCompareImp: the compare character of the rule against the value the filter computed."""
    if compare == "==":
        return value == wanted
    if compare == "!=":
        return value != wanted
    if compare == ">":
        return value > wanted
    if compare == ">=":
        return value >= wanted
    if compare == "<":
        return value < wanted
    if compare == "<=":
        return value <= wanted
    raise DialogueError(f"unknown compare {compare!r}")


def _ci_equal(left: str, right: str) -> bool:
    """Misc::StringUtils::ciEqual."""
    return left.lower() == right.lower()


def _cell_matches(cell: str, wanted: str) -> bool:
    """The prefix match testPlayer and Function_NotCell use: the cell name starts with the filter."""
    return len(cell) >= len(wanted) and _ci_equal(cell[:len(wanted)], wanted)


def test_actor(info: dict, speaker: Speaker) -> bool:
    if not speaker.is_npc:
        actor = info.get('actor', '')
        return bool(actor) and _ci_equal(actor, speaker.rec_id)

    actor = info.get('actor', '')
    race = info.get('race', '')
    cls = info.get('class', '')
    faction = info.get('faction', '')
    faction_less = info.get('faction_less', False)
    rank = info.get('rank', -1)
    gender = info.get('gender', -1)

    if faction_less:
        faction_ok = not speaker.faction
        rank_ok = True
    else:
        faction_ok = (not faction) or _ci_equal(speaker.faction, faction)
        if faction or rank != -1:
            rank_ok = speaker.rank >= rank
        else:
            rank_ok = True

    if gender == 0:
        gender_ok = not speaker.female
    elif gender == 1:
        gender_ok = speaker.female
    else:
        gender_ok = True

    predicates = {
        'actor': (not actor) or _ci_equal(speaker.rec_id, actor),
        'race': (not race) or _ci_equal(speaker.race, race),
        'class': (not cls) or _ci_equal(speaker.class_name, cls),
        'faction': faction_ok,
        'rank': rank_ok,
        'gender': gender_ok,
    }
    return all(predicates.values())


def test_player(info: dict, player: Player, speaker: Speaker) -> bool:
    pc_faction = info.get('pc_faction', '')
    pc_rank = info.get('pc_rank', -1)
    cell = info.get('cell', '')

    predicates = {
        'cell': (not cell) or _cell_matches(player.cell, cell),
    }

    if pc_faction or pc_rank != -1:
        faction = pc_faction if pc_faction else speaker.faction
        rank = player.rank_in(faction) if faction else -1
        predicates['membership'] = rank >= 0 and rank >= pc_rank

    return all(predicates.values())


def test_disposition(info: dict, speaker: Speaker, invert: bool = False) -> bool:
    if not speaker.is_npc:
        return True

    threshold = info.get('disposition', 0)
    if invert:
        return threshold == 0 or speaker.disposition < threshold
    return speaker.disposition >= threshold


# The functions this filter never answers at all. The script conditions (Global, Local, NotLocal) are NOT here:
# runtime step 23 portion 3 answered them, and they stay unanswered only when the State says it read no GLOB or
# no SCPT record (State.globals / State.local_types is None). Keeping them in this set made the strict filter
# reject every INFO with a script condition before the code below could answer it.
UNSUPPORTED_FUNCTIONS = {"Function_False"}

# SelectWrapper::isNpcOnly: filter.cpp lets a creature pass every condition that only makes sense for an NPC.
NPC_ONLY_FUNCTIONS = {"Function_NotFaction", "Function_NotClass", "Function_NotRace", "Function_SameGender",
                      "Function_SameRace", "Function_SameFaction", "Function_RankRequirement",
                      "Function_Reputation", "Function_FactionRankDiff", "Function_Werewolf",
                      "Function_WerewolfKills", "Function_RankLow", "Function_RankHigh"}


def test_function_local(condition: dict, speaker: Speaker, state: State) -> bool:
    """Filter::testFunctionLocal: false without a script and without a declaration of that name, the value of the
    reference (0 while it wrote none) compared otherwise."""
    if not speaker.script:
        return False  # "no script"
    if state.local_types is None:
        return False  # the caller knows the actor has no locals declared
    key = condition["name"].lower()
    if key not in state.local_types:
        return False
    return select_compare(condition["compare"], state.locals.get(key, 0.0), condition["value"])


def test_condition(condition: dict, speaker: Speaker, player: Player, state: State,
                   strict: bool = False) -> tuple:
    """Filter::testSelectStruct for one condition: (pass, why).

    The "why" is "" when the condition was answered, and the name of the function when it was not - the script
    conditions of a State that read no GLOB or no SCPT record, and the ones of a stage this filter does not model.
    An unanswered condition passes, as Type_None does in filter.cpp; strict=True rejects it instead, which is the
    honest answer when the report wants the INFOs the filter really decides.
    """
    function = condition["function"]
    compare = condition["compare"]
    name = condition["name"]
    wanted = condition["value"]

    if function in UNSUPPORTED_FUNCTIONS:
        return (not strict), function

    if function in NPC_ONLY_FUNCTIONS and not speaker.is_npc:
        # "If the actor is a creature, we pass all conditions only applicable to NPCs."
        return True, ""

    if function == "Function_Global":
        if state.globals is None:
            return (not strict), function
        # testSelectStructNumeric: "internally all globals are float :(".
        return select_compare(compare, state.globals.get(name.lower(), 0.0), wanted), ""
    if function in ("Function_Local", "Function_NotLocal"):
        # filter.cpp testFunctionLocal answers the local conditions for every actor: an actor with NO script has
        # no locals (Local false, NotLocal true), and a script that does not declare the name is false too. The
        # locals are really "unknown" only when this run read no SCPT record of a scripted actor.
        if state.local_types is None and speaker.script:
            return (not strict), function
        answered = test_function_local(condition, speaker, state)
        # "case SelectWrapper::Function_NotLocal: return !testFunctionLocal (select);"
        return (not answered if function == "Function_NotLocal" else answered), ""
    if function == "Function_Journal":
        return select_compare(compare, player.journal.get(name.lower(), 0), wanted), ""
    if function == "Function_Item":
        return select_compare(compare, player.count_item(name), wanted), ""
    if function == "Function_Dead":
        return select_compare(compare, player.deaths.get(name.lower(), 0), wanted), ""
    if function == "Function_Choice":
        if state.choice == -1:
            # "If not currently in a choice, we reject all conditions that test against choices."
            return False, ""
        return select_compare(compare, state.choice, wanted), ""
    if function == "Function_PcLevel":
        return select_compare(compare, player.level, wanted), ""
    if function == "Function_PcGender":
        return select_compare(compare, 0 if not player.female else 1, wanted), ""
    if function == "Function_PcAttribute":
        return select_compare(compare, player.attributes.get(condition["argument"], 0), wanted), ""
    if function == "Function_PcSkill":
        return select_compare(compare, player.skills.get(condition["argument"], 0), wanted), ""
    if function == "Function_PCReputation":
        return select_compare(compare, player.reputation, wanted), ""
    if function == "Function_PcCrimeLevel":
        return select_compare(compare, player.crime_level, wanted), ""
    if function == "Function_SameGender":
        return select_compare(compare, int(player.female == speaker.female), wanted), ""
    if function == "Function_SameRace":
        return select_compare(compare, int(_ci_equal(speaker.race, player.race)), wanted), ""
    if function == "Function_SameFaction":
        return select_compare(compare, int(speaker.faction != ""
                                           and player.rank_in(speaker.faction) >= 0), wanted), ""
    if function == "Function_NotId":
        return select_compare(compare, int(not _ci_equal(speaker.rec_id, name)), wanted), ""
    if function == "Function_NotFaction":
        return select_compare(compare, int(not _ci_equal(speaker.faction, name)), wanted), ""
    if function == "Function_NotClass":
        return select_compare(compare, int(not _ci_equal(speaker.class_name, name)), wanted), ""
    if function == "Function_NotRace":
        return select_compare(compare, int(not _ci_equal(speaker.race, name)), wanted), ""
    if function == "Function_NotCell":
        return select_compare(compare, int(not _cell_matches(speaker.cell, name)), wanted), ""
    if function == "Function_TalkedToPc":
        return select_compare(compare, int(state.talked_to_pc), wanted), ""
    if function == "Function_Level":
        return select_compare(compare, speaker.level, wanted), ""
    if function == "Function_Reputation":
        return select_compare(compare, speaker.reputation, wanted), ""
    if function == "Function_FactionRankDiff":
        rank = player.rank_in(speaker.faction) if speaker.faction else -1
        value = 0 if not speaker.faction else rank - speaker.rank
        return select_compare(compare, value, wanted), ""
    if function == "Function_Weather":
        if not state.exterior:
            return False, ""
        return select_compare(compare, state.weather, wanted), ""

    # Rank, disease, AI, clothing, combat and werewolf conditions: a later stage answers them.
    return (not strict), function


def test_conditions(info: dict, speaker: Speaker, player: Player, state: State,
                    strict: bool = False) -> tuple:
    """Filter::testSelectStructs over the conditions of one INFO: (pass, the functions it could not answer)."""
    skipped = []
    for condition in info["conditions"]:
        ok, why = test_condition(condition, speaker, player, state, strict)
        if why:
            skipped.append(why)
        if not ok:
            return False, skipped
    return True, skipped


def list_infos(topic: dict, speaker: Speaker, player: Player, state: State | None = None,
               search_all: bool = True, invert_disposition: bool = False, strict: bool = False) -> tuple:
    """Filter::list over one topic: (the INFOs that pass, the functions the filter could not answer).

    search_all=False stops at the first INFO that passes, which is what Filter::search does.
    """
    state = state or State()
    infos = []
    skipped = Counter()
    for info in topic["infos"]:
        if info["deleted"]:
            continue
        if not test_actor(info, speaker) or not test_player(info, player, speaker):
            continue
        ok, why = test_conditions(info, speaker, player, state, strict)
        if not ok:
            continue
        skipped.update(why)
        if not test_disposition(info, speaker, invert_disposition):
            continue
        infos.append(info)
        if not search_all:
            break
    return infos, skipped


def search(topic: dict, speaker: Speaker, player: Player, state: State | None = None,
           strict: bool = False):
    """Filter::search: the first INFO of a topic that passes, or None."""
    infos, _ = list_infos(topic, speaker, player, state, search_all=False, strict=strict)
    return infos[0] if infos else None


def greetings(store: DialogueStore, speaker: Speaker, player: Player, state: State | None = None,
              search_all: bool = False, strict: bool = False) -> tuple:
    """What an actor says when the dialogue starts (DialogueManager::startDialogue).

    Every topic of type greeting is searched in the order of the store, and the first INFO that passes is the
    greeting. search_all=True keeps the suitable INFO of every greeting topic instead, which is what the survey
    and the test of this module want. Returns ([(topic_id, info)], the functions the filter could not answer).
    """
    state = state or State()
    found = []
    skipped = Counter()
    for topic in store.topics_of_type("greeting"):
        infos, why = list_infos(topic, speaker, player, state, search_all=search_all, strict=strict)
        skipped.update(why)
        for info in infos:
            found.append((topic["id"], info))
        if found and not search_all:
            break
    return found, skipped


# --------------------------------------------------------------------------- the first scene

# The fixed player of the first scene: a male Dark Elf with no faction and no journal, standing in the census
# office of Seyda Neen. Character creation is out of the roadmap's scope, so the survey and the test of this
# module pin one character instead of asking which the player made.
FIRST_SCENE_RACE = "Dark Elf"
FIRST_SCENE_CELL = "Seyda Neen, Census Office"
FIRST_SCENE_ACTOR = "fargoth"
FIRST_SCENE_JOURNAL_TOPIC = "MS_FargothRing"


def first_scene_player(cell: str = FIRST_SCENE_CELL, journal: dict | None = None,
                       items: dict | None = None) -> Player:
    """The fixed player: Dark Elf male Battlemage (runtime step 41), no faction, level 1, nothing in the journal and
    no items."""
    return Player(race=FIRST_SCENE_RACE, class_name="Battlemage", female=False, cell=cell, level=1,
                  faction_ranks={}, journal=journal or {}, items=items or {})


def greeting_rows(store: DialogueStore, speaker: Speaker, player: Player, state: State | None = None,
                  search_all: bool = True, strict: bool = False) -> list:
    """The greetings an actor would give, as rows: the topic, the INFO, its conditions and its text."""
    found, _ = greetings(store, speaker, player, state, search_all=search_all, strict=strict)
    return [{"topic": topic_id, **info_row(info)} for topic_id, info in found]


# --------------------------------------------------------------------------- the survey


def condition_rows(infos: list) -> dict:
    """How often each SCVR function, value type, compare and select type appears over a list of INFOs."""
    functions = Counter()
    value_types = Counter()
    compares = Counter()
    select_types = Counter()
    names = Counter()
    for info in infos:
        for condition in info["conditions"]:
            functions[condition["function"]] += 1
            value_types[condition["value_type"]] += 1
            compares[condition["compare"]] += 1
            select_types[condition["select_type"]] += 1
            if condition["name"]:
                names[condition["name"].lower()] += 1
    return {"conditions": sum(len(info["conditions"]) for info in infos),
            "infos_with_conditions": sum(1 for info in infos if info["conditions"]),
            "functions": dict(functions.most_common()),
            "value_types": dict(value_types.most_common()),
            "compares": dict(compares.most_common()),
            "select_types": dict(select_types.most_common()),
            "distinct_names": len(names)}


def info_row(info: dict) -> dict:
    """One INFO as the report prints it: the filters, the conditions and the text."""
    return {
        "id": info["id"], "prev": info["prev"], "next": info["next"],
        "actor": info["actor"], "race": info["race"], "class": info["class"],
        "faction": info["faction"], "faction_less": info["faction_less"],
        "pc_faction": info["pc_faction"], "pc_rank": info["pc_rank"], "cell": info["cell"],
        "rank": info["rank"], "gender": info["gender"], "disposition": info["disposition"],
        "journal_index": info["journal_index"], "quest_status": info["quest_status"],
        "sound": info["sound"], "text": info["text"], "result_script": info["result_script"],
        "conditions": [{"function": condition["function"], "compare": condition["compare"],
                        "name": condition["name"], "value": condition["value"],
                        "value_type": condition["value_type"], "argument": condition["argument"],
                        "select_type": condition["select_type"], "rule": condition["rule"]}
                       for condition in info["conditions"]],
    }


def fargoth_report(store: DialogueStore, actor_id: str = "fargoth") -> dict:
    """Every topic the actor can speak, its INFOs for that actor, and the conditions that choose them."""
    wanted = actor_id.lower()
    topics = []
    for topic in store.topics_said_by(actor_id):
        mine = [info for info in topic["infos"] if info["actor"].lower() == wanted]
        topics.append({
            "id": topic["id"], "type": topic["type_name"],
            "infos": len(topic["infos"]),
            "mine": len(mine),
            "any_actor": sum(1 for info in topic["infos"] if not info["actor"]),
            "rows": [info_row(info) for info in mine],
        })
    return {"actor": actor_id, "topics": topics,
            "topic_count": len(topics),
            "info_count": sum(topic["mine"] for topic in topics)}


def journal_report(store: DialogueStore, topic_id: str) -> dict:
    """A journal topic: every entry with its index, its text and the quest flags of Tribunal and later."""
    topic = store.topic(topic_id)
    if topic is None:
        return {"id": topic_id, "found": False, "entries": []}
    entries = [info_row(info) for info in topic["infos"]]
    for entry in entries:
        entry.pop("next")
        entry.pop("prev")
    return {"id": topic["id"], "found": True, "type": topic["type_name"],
            "entries": entries,
            "indexes": sorted({entry["journal_index"] for entry in entries})}


def scene_infos(store: DialogueStore, npc_ids: list) -> list:
    """The INFOs of the topics the given NPCs speak: their own and the ones that name no actor."""
    wanted = {npc_id.lower() for npc_id in npc_ids}
    infos = []
    for key in store.order:
        topic = store.dialogues[key]
        spoken = any(info["actor"].lower() in wanted for info in topic["infos"])
        if not spoken:
            continue
        for info in topic["infos"]:
            if not info["actor"] or info["actor"].lower() in wanted:
                infos.append(info)
    return infos


def own_scene_infos(store: DialogueStore, npc_ids: list) -> list:
    """The INFOs that name one of the given NPCs: what the town says about itself."""
    wanted = {npc_id.lower() for npc_id in npc_ids}
    return [info for key in store.order for info in store.dialogues[key]["infos"]
            if info["actor"].lower() in wanted]


def first_scene_infos(store: DialogueStore, actor_id: str = FIRST_SCENE_ACTOR) -> list:
    """The INFOs of the first playable scene: what the actor says, and the journal of its quest."""
    infos = []
    for topic in store.topics_said_by(actor_id):
        infos.extend(info for info in topic["infos"]
                     if not info["actor"] or info["actor"].lower() == actor_id.lower())
    return infos


def survey(data_dir, esm_names, actor_id: str = FIRST_SCENE_ACTOR,
           journal_topic: str = FIRST_SCENE_JOURNAL_TOPIC, npc_ids=None) -> dict:
    """The survey of the report: the records of every ESM, the conditions, the scene and the actor."""
    out = {"files": {}, "conditions": {}}
    stores = {}
    for name in esm_names:
        path = Path(data_dir) / name
        if not path.is_file():
            continue
        store = DialogueStore.from_esm(path)
        stores[name] = store
        out["files"][name] = dict(sorted(store.counts.items()))
        all_infos = [info for key in store.order for info in store.dialogues[key]["infos"]]
        out["conditions"][name] = condition_rows(all_infos)

    base = stores.get(esm_names[0])
    if base is None:
        return out

    if npc_ids is None:
        npc_ids = seyda_neen_npc_ids(data_dir, esm_names)
    scene = scene_infos(base, npc_ids)
    own = own_scene_infos(base, npc_ids)
    first = first_scene_infos(base, actor_id)
    out["scene"] = {"npcs": sorted(npc_ids), "npc_count": len(npc_ids),
                    "own_info_count": len(own), "own_conditions": condition_rows(own),
                    "info_count": len(scene),
                    "conditions": condition_rows(scene)}
    out["first_scene"] = {"actor": actor_id, "info_count": len(first),
                          "conditions": condition_rows(first),
                          "needs": sorted({condition["function"] for info in first
                                           for condition in info["conditions"]}),
                          "needs_unsupported": sorted(UNSUPPORTED_FUNCTIONS & {
                              condition["function"] for info in first for condition in info["conditions"]})}
    out["fargoth"] = fargoth_report(base, actor_id)
    out["journal"] = journal_report(base, journal_topic)

    paths = [Path(data_dir) / name for name in esm_names]
    brief = read_npc_brief(paths, actor_id)
    speaker = Speaker.from_npc(brief, cell=FIRST_SCENE_CELL)
    player = first_scene_player()
    all_rows = greeting_rows(base, speaker, player, State(), search_all=True)
    strict_rows = greeting_rows(base, speaker, player, State(), search_all=True, strict=True)
    first_rows = greeting_rows(base, speaker, player, State(), search_all=False)
    first_strict = greeting_rows(base, speaker, player, State(), search_all=False, strict=True)
    _, skipped = greetings(base, speaker, player, State(), search_all=True)
    out["greetings"] = {
        "actor": actor_id,
        "speaker": {"id": brief.get("id", ""), "race": brief.get("race", ""),
                    "class": brief.get("class", ""), "faction": brief.get("faction", ""),
                    "female": brief.get("female", False), "level": brief.get("level", 1),
                    "disposition": speaker.disposition, "rank": speaker.rank},
        "player": {"race": player.race, "female": player.female, "cell": player.cell,
                   "level": player.level, "factions": sorted(player.faction_ranks)},
        "suitable": all_rows,
        "first": all_rows[0] if all_rows else None,
        "suitable_strict": strict_rows,
        "first_topic": first_rows[0]["topic"] if first_rows else "",
        "first_topic_strict": first_strict[0]["topic"] if first_strict else "",
        "unsupported": dict(sorted(skipped.items())),
    }
    return out


def seyda_neen_npc_ids(data_dir, esm_names) -> list:
    """The NPC_ ids placed in the cells of Seyda Neen (actor_survey.seyda_neen_cells walks the same cells).

    The survey counts the INFOs these people can say as the size of the first town.
    """
    from actor_survey import seyda_neen_cells
    from content import load_content

    content = load_content([Path(data_dir) / name for name in esm_names])
    ids = set()
    for key in seyda_neen_cells(content):
        cell = content.interiors.get(key)
        if cell is None:
            x, y = key.split(",")
            cell = content.exteriors[(int(x), int(y))]
        for ref in cell.refs:
            base = ref["base_id"].lower()
            if content.objects.get(base, ("",))[0] == "NPC_":
                ids.add(base)
    return sorted(ids)


def main(argv: list) -> int:
    """The report of the ESMs of config/paths.json: <prefix>.json and <prefix>.txt."""
    from paths import load_paths, require_data_dir

    paths = load_paths()
    with open(paths.repo / "config" / "paths.json", encoding="utf-8") as f:
        esm_names = json.load(f).get("source_esms", [])
    data_dir = require_data_dir(paths)
    out = survey(data_dir, esm_names)
    prefix = Path(argv[1]) if len(argv) > 1 else paths.reports_dir / "dialogue_survey"
    prefix.parent.mkdir(parents=True, exist_ok=True)
    with open(prefix.with_suffix(".json"), "w", encoding="utf-8") as f:
        json.dump(out, f, indent=1, sort_keys=True)
    with open(prefix.with_suffix(".txt"), "w", encoding="utf-8") as f:
        f.write(report_text(out))
    print(f"{prefix.with_suffix('.json')} and {prefix.with_suffix('.txt')}")
    return 0


def report_text(out: dict) -> str:
    """The survey as the txt report: counts, condition tables, the actor and his journal."""
    lines = ["dialogue survey", ""]
    for name, counts in out.get("files", {}).items():
        lines.append(f"{name}: " + " ".join(f"{key}={value}" for key, value in counts.items()))
    lines.append("")
    for name, row in out.get("conditions", {}).items():
        lines.append(f"conditions over all INFOs of {name}: {row['conditions']} conditions, "
                     f"{row['infos_with_conditions']} INFOs with one")
        for key, value in row["functions"].items():
            lines.append(f"  {key}: {value}")
        lines.append(f"  value types: {row['value_types']}")
        lines.append(f"  select types: {row['select_types']}")
        lines.append(f"  compares: {row['compares']}")
        lines.append("")
    for section in ("scene", "first_scene"):
        row = out.get(section, {})
        if not row:
            continue
        conditions = row.get("conditions", {})
        lines.append(f"{section}: {row.get('info_count')} INFOs, {conditions.get('conditions')} conditions"
                     + (f"; the NPCs name {row.get('own_info_count')} of them in person"
                        if row.get("own_info_count") is not None else ""))
        for key, value in conditions.get("functions", {}).items():
            lines.append(f"  {key}: {value}")
        own = row.get("own_conditions")
        if own:
            lines.append(f"  the {row.get('own_info_count')} INFOs the NPCs name in person: "
                         + ", ".join(f"{key} {value}" for key, value in own["functions"].items()))
        if row.get("needs"):
            lines.append(f"  needs: {', '.join(row['needs'])}")
            lines.append(f"  not answered yet: {', '.join(row.get('needs_unsupported', [])) or 'none'}")
        lines.append("")
    fargoth = out.get("fargoth", {})
    lines.append(f"{fargoth.get('actor')}: {fargoth.get('topic_count')} topics, "
                 f"{fargoth.get('info_count')} INFOs")
    for topic in fargoth.get("topics", []):
        lines.append(f"  [{topic['type']}] {topic['id']}: {topic['mine']} of {topic['infos']} INFOs"
                     f" ({topic['any_actor']} name no actor)")
        for row in topic["rows"]:
            conditions = "; ".join(f"{c['function']} {c['compare']} {c['value']}"
                                   + (f" ({c['name']})" if c["name"] else "") for c in row["conditions"])
            lines.append(f"    {row['id']} disp>={row['disposition']}: {row['text'][:80]}")
            if conditions:
                lines.append(f"      when: {conditions}")
            if row["result_script"]:
                lines.append(f"      script: {row['result_script'][:120]}")
    lines.append("")
    journal = out.get("journal", {})
    lines.append(f"journal {journal.get('id')}: indexes {journal.get('indexes')}")
    for entry in journal.get("entries", []):
        conditions = "; ".join(f"{c['function']} {c['compare']} {c['value']}"
                               + (f" ({c['name']})" if c["name"] else "") for c in entry["conditions"])
        lines.append(f"  {entry['journal_index']} [{entry['quest_status']}]: {entry['text']}")
        if conditions:
            lines.append(f"    when: {conditions}")
    greetings_row = out.get("greetings", {})
    if greetings_row:
        speaker = greetings_row.get("speaker", {})
        player = greetings_row.get("player", {})
        lines.append("")
        lines.append(f"greetings of {greetings_row.get('actor')} "
                     f"(race {speaker.get('race')}, class {speaker.get('class')}, "
                     f"faction {speaker.get('faction') or 'none'}, disposition {speaker.get('disposition')}) "
                     f"for a {player.get('race')} {'female' if player.get('female') else 'male'} "
                     f"in {player.get('cell')}, journal 0, no faction")
        for row in greetings_row.get("suitable", []):
            conditions = "; ".join(f"{c['function']} {c['compare']} {c['value']}"
                                   + (f" ({c['name']})" if c["name"] else "") for c in row["conditions"])
            lines.append(f"  [{row['topic']}] {row['id']} disp>={row['disposition']}: {row['text'][:80]}")
            if conditions:
                lines.append(f"    when: {conditions}")
        lines.append("  the first suitable INFO, with the conditions this filter cannot answer left passing: "
                     f"{greetings_row.get('first_topic') or 'none'}")
        lines.append(f"  the greeting the filter decides: {greetings_row.get('first_topic_strict') or 'none'}")
        lines.append("  the INFOs whose conditions it can answer:")
        for row in greetings_row.get("suitable_strict", []):
            lines.append(f"    [{row['topic']}] {row['id']} disp>={row['disposition']}: {row['text'][:80]}")
        if greetings_row.get("unsupported"):
            lines.append(f"  conditions not answered: {greetings_row['unsupported']}")
    return "\n".join(lines) + "\n"


if __name__ == "__main__":
    sys.exit(main(sys.argv))
