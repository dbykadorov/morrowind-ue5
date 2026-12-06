#!/usr/bin/env python3
"""Leveled lists - the creature lists (LEVC) of runtime step 15 and the item lists (LEVI) of step 19 - and
the rules that pick one entry out of them.

# The creature rule

The rule is `getLevelledItem` of OpenMW 0.48 (vendor/OpenMW-src/levelledlist.hpp), read with creature=true:
with the chance of the list (NNAM) nothing is picked at all; else the candidates are the entries whose level
does not reach the level of the player, and unless the list carries the "all levels" flag (DATA bit 0x01,
`CreatureLevList::AllLevels` of vendor/OpenMW-src/loadlevlist.hpp) only the entries of the highest such level
are candidates; one candidate is picked at random; when the picked id names another list, that list is
resolved the same way with the same generator; when it names no record at all, OpenMW warns and picks nothing.

The generator here is our own (a splitmix64 stream, `Rng`), seeded by the cell and the id of the reference
(`reference_seed`), so the same cell gives the same creatures every time it loads. OpenMW takes its numbers
from the engine-wide generator of `components/misc/rng.hpp`; the shape of the stream is not the point, the
same seed giving the same creature is. `Data/MwLeveled.h` implements the same rule and the same stream, and
tests/fixtures/runtime/leveled_creatures.json checks the two against each other.

# The item rule (step 19)

The same `getLevelledItem` read with creature=false picks one entry out of a LEVI list: the all levels flag is
bit 0x02 there instead of 0x01 (`ItemLevList::AllLevels` of loadlevlist.hpp, "For levelled creatures, the flags
are swapped"), and the entries name items instead of actors. `expand_inventory` puts that pick into an NPC
inventory. `ContainerStore::fill` of vendor/OpenMW-src/containerstore.cpp hands every NPCO line of an NPC to
`addInitialItem` and that to `addInitialItemImp`, which spreads the count of the line over rolls:

- a line of count 0 adds nothing at all (`addInitialItem` returns on "Don't restock with nothing");
- a line that names no list is the line itself, with its count;
- a line that names a LEVI list, carries `ItemLevList::Each` (0x01, "select a new item each time this list is
  instantiated, instead of giving several identical items") and names more than one unit of it - in absolute
  value - is spread over `abs(count)` rolls of one item each, of the sign of the count;
- every other line of a list is one roll, and the whole count goes to the item it names. The count keeps its
  sign: OpenMW hands a negative count to `addImp`, which takes that many of the item out of the container.

The spread only happens for the list the line itself names (`topLevel`): a nested list is resolved inside the
one roll of `getLevelledItem`, so `Each` never spreads a count below the line that named the list. The
generator is seeded per NPC reference, so the same NPC carries the same things every time it loads.

`Data/MwLeveled.h` holds the same item rule, and tests/fixtures/runtime/leveled_items.json (made by
`leveled_item_cases` of tests/runtime_fixtures.py) is what Tests/MwLeveledItemsTest.cpp checks it against.

Usage (from repo root): the report of every creature reference of an ESM is tools/tes3tool/leveled_creatures.py;
tools/tes3tool/equipment.py resolves the leveled lines of every NPC inventory with this rule.
"""
from __future__ import annotations

import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from esm_reader import iter_subrecords  # noqa: E402

# The DATA int32 of a LEVC record. vendor/OpenMW-src/loadlevlist.hpp gives a creature list one flag:
# CreatureLevList::AllLevels = 0x01, "Calculate from all levels <= player level, not just the closest below
# player". An item list (LEVI) of the same header carries Each = 0x01 and AllLevels = 0x02, and the rule of
# levelledlist.hpp reads the flag of the list type it is given ("For levelled creatures, the flags are
# swapped"), so for a creature reference 0x01 is the all levels bit and 0x02 means nothing. Over
# Morrowind.esm the DATA value of a LEVC record is 1 (101 of the 116 lists, AllLevels set) or 0 (15 lists).
LEVC_FLAG_ALL_LEVELS = 0x01
# The two flags of an item list (LEVI) of the same header (ItemLevList::Flags of loadlevlist.hpp). Each: "Select
# a new item each time this list is instantiated, instead of giving several identical items (used when a
# container has more than one instance of one levelled list.)". AllLevels: "Calculate from all levels <= player
# level, not just the closest below player". Over Morrowind.esm the DATA value of a LEVI record is 1 (136 of
# the 227 lists, Each), 3 (67, Each and AllLevels), 0 (13) or 2 (11, AllLevels alone).
LEVI_FLAG_EACH = 0x01
LEVI_FLAG_ALL_LEVELS = 0x02

# The level of the player of a new game (the owner's answer to question 1 of the step 15 spec).
PLAYER_LEVEL_NEW_GAME = 1
# OpenMW recurses into a nested list without a limit; a cycle of lists would take the stack with it.
MAX_LIST_DEPTH = 16

# What a reference ended up naming.
KIND_CREATURE = "creature"  # a CREA record
KIND_NPC = "npc"            # a NPC_ record: cattle hide in the creature lists of Morrowind.esm
KIND_NONE = "none"          # the list picked nothing: its chance, or no entry reaches the level
KIND_FAIL = "fail"          # the picked id names no record, or the lists form a cycle
KIND_ITEM = "item"          # an item record: what a leveled item list (LEVI) picks

# The record types a creature reference or a list entry can name.
TYPE_CREATURE = "CREA"
TYPE_LIST = "LEVC"
TYPE_NPC = "NPC_"
# What a leveled item list can name besides another list: an item record (CLOT, ARMO, WEAP, ...). The store
# below decides which ids are items; the rule only asks what an id names.
TYPE_ITEM = "item"
# The record type of a leveled item list. TYPE_LIST ("LEVC") is the creature list of the same header; the
# entries of an item list are INAM id / INTV level pairs where a creature list writes CNAM.
TYPE_ITEM_LIST = "LEVI"


class LeveledError(Exception):
    """A rule this module could not apply."""


# --------------------------------------------------------------------------- records


def _string(payload: bytes) -> str:
    """Subrecord payload as a NUL terminated latin-1 string."""
    return payload.split(b"\x00")[0].decode("latin-1", errors="replace").strip()


def leveled_flags(value: int) -> dict:
    """The DATA int32 of a LEVC record as named booleans; the bits loadlevlist.hpp does not name stay in "other".

    For a creature list only bit 0x01 has a meaning (CreatureLevList::AllLevels). Bit 0x02 is the AllLevels of
    an item list and lands in "other" here: reading it for a creature list is the mistake this module used to
    make, and it is what makes 101 of the 116 creature lists of Morrowind.esm lose all but their highest entry.
    """
    flags = {"all_levels": bool(value & LEVC_FLAG_ALL_LEVELS)}
    flags["other"] = [f"0x{bit:04x}" for bit in (0x02, 0x04, 0x10, 0x20, 0x40, 0x80) if value & bit]
    return flags


def parse_leveled_creature(data: bytes) -> dict:
    """Parse a LEVC record: id, the DATA flags, the NNAM chance to spawn nothing, and the entries.

    A LEVC record is a NAME id, a DATA int32 of flags, a NNAM byte with the chance to spawn nothing, an INDX
    count and then that many CNAM id / INTV level pairs (tools/tes3tool/creature_survey.py reads the same
    shape). The entry id names a CREA record, another LEVC list, or - for the cattle of Morrowind.esm - a
    NPC_ record.
    """
    rec = {"id": "", "flags": 0, "chance_none": 0, "entries": []}
    pending_id = None
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME" and not rec["id"]:
            rec["id"] = _string(payload)
        elif sub_type == "DATA" and len(payload) >= 4:
            rec["flags"] = struct.unpack("<I", payload[:4])[0]
        elif sub_type == "NNAM" and payload:
            rec["chance_none"] = payload[0]
        elif sub_type == "CNAM":
            pending_id = _string(payload)
        elif sub_type == "INTV" and len(payload) >= 2 and pending_id is not None:
            rec["entries"].append({"id": pending_id, "level": struct.unpack("<h", payload[:2])[0]})
            pending_id = None
    return rec


# --------------------------------------------------------------------------- the generator


MASK64 = (1 << 64) - 1
SPLITMIX_GOLDEN = 0x9E3779B97F4A7C15
SPLITMIX_MIX_A = 0xBF58476D1CE4E5B9
SPLITMIX_MIX_B = 0x94D049BB133111EB
FNV_OFFSET = 0xCBF29CE484222325
FNV_PRIME = 0x100000001B3


class Rng:
    """A splitmix64 stream: the generator one reference picks its creatures with.

    `Data/MwLeveled.h` holds the same three steps on a uint64, so the two languages read the same numbers out
    of the same seed. The rolls are the two questions the rule asks: does the list spawn nothing (0..99), and
    which candidate is it (0..count-1). Both take the high 32 bits of a stream value and multiply them down,
    which keeps the bias under 2^-32 and needs no division.
    """

    def __init__(self, seed: int):
        self.state = seed & MASK64

    def next_u64(self) -> int:
        self.state = (self.state + SPLITMIX_GOLDEN) & MASK64
        value = self.state
        value = ((value ^ (value >> 30)) * SPLITMIX_MIX_A) & MASK64
        value = ((value ^ (value >> 27)) * SPLITMIX_MIX_B) & MASK64
        return value ^ (value >> 31)

    def roll_dice(self, count: int) -> int:
        """0..count-1 of the same shape in both languages."""
        if count <= 0:
            raise LeveledError(f"roll_dice of {count}")
        return ((self.next_u64() >> 32) * count) >> 32

    def roll0to99(self) -> int:
        return self.roll_dice(100)


def fnv1a64(text: str) -> int:
    """FNV-1a 64 of the utf-8 bytes of a string: the same loop in C++."""
    value = FNV_OFFSET
    for byte in text.encode("utf-8"):
        value = ((value ^ byte) * FNV_PRIME) & MASK64
    return value


def cell_key(grid, interior_name: str = "") -> str:
    """The key of a cell in the seed of a reference: "x,y" outside, the name inside (creature_survey.all_cells
    keys its cells the same way)."""
    if grid is None:
        return interior_name
    return f"{grid[0]},{grid[1]}"


def reference_seed(cell: str, ref_id: str) -> int:
    """The seed of the generator of one reference: FNV-1a 64 of "cell/ref", so a cell keeps its creatures."""
    return fnv1a64(f"{cell}/{ref_id}")


# --------------------------------------------------------------------------- the store


class Store:
    """The records a creature reference or a list entry can name: CREA, LEVC and NPC_ (the cattle)."""

    def __init__(self, creatures: dict | None = None, lists: dict | None = None, npcs: dict | None = None):
        # Every map is keyed by the lower-cased id, as the content maps of the runtime are.
        self.creatures = creatures or {}
        self.lists = lists or {}
        self.npcs = npcs or {}

    @classmethod
    def from_esm(cls, esm_path: Path, rec_types=(TYPE_CREATURE, TYPE_LIST, TYPE_NPC)) -> "Store":
        """Every CREA, LEVC and NPC_ record of one ESM, by lower-cased id."""
        from esm_reader import read_record

        import creature_survey

        store = cls()
        with open(esm_path, "rb") as f:
            while True:
                rec = read_record(f)
                if not rec:
                    break
                rec_type, _, data = rec
                if rec_type == TYPE_CREATURE:
                    parsed = creature_survey.parse_creature_record(data)
                    if parsed["id"]:
                        store.creatures[parsed["id"].lower()] = parsed
                elif rec_type == TYPE_LIST:
                    parsed = parse_leveled_creature(data)
                    if parsed["id"]:
                        store.lists[parsed["id"].lower()] = parsed
                elif rec_type == TYPE_NPC:
                    rec_id = ""
                    for sub_type, payload in iter_subrecords(data):
                        if sub_type == "NAME":
                            rec_id = _string(payload)
                            break
                    if rec_id:
                        store.npcs[rec_id.lower()] = {"id": rec_id}
        return store

    def kind_of(self, rec_id: str) -> str:
        """What an id names: CREA, LEVC, NPC_, or "" when the store has no such record."""
        key = rec_id.lower()
        if key in self.creatures:
            return TYPE_CREATURE
        if key in self.lists:
            return TYPE_LIST
        if key in self.npcs:
            return TYPE_NPC
        return ""

    def list(self, rec_id: str) -> dict | None:
        return self.lists.get(rec_id.lower())


# --------------------------------------------------------------------------- the rule


def _pick_levelled(list_rec: dict, store: 'Store | ItemStore', level: int, rng: Rng, item_mode: bool, depth: int) -> dict:
    list_kind = TYPE_ITEM_LIST if item_mode else TYPE_LIST
    while True:
        if rng.roll0to99() < list_rec['chance_none']:
            return {'kind': KIND_NONE, 'id': '', 'why': 'chance_none', 'depth': depth}
        flag = LEVI_FLAG_ALL_LEVELS if item_mode else LEVC_FLAG_ALL_LEVELS
        all_levels = bool(list_rec['flags'] & flag)
        candidates = []
        best_level = 0
        for entry in list_rec['entries']:
            entry_level = entry['level']
            if all_levels:
                if entry_level <= level:
                    candidates.append(entry['id'])
            elif entry_level >= 0 and entry_level <= level:
                if entry_level > best_level:
                    best_level = entry_level
                    candidates = [entry['id']]
                elif entry_level == best_level:
                    candidates.append(entry['id'])
        if not candidates:
            return {'kind': KIND_NONE, 'id': '', 'why': 'no_entry_for_level', 'depth': depth}
        chosen_id = candidates[rng.roll_dice(len(candidates))]
        kind = store.kind_of(chosen_id)
        if not kind:
            return {'kind': KIND_FAIL, 'id': chosen_id, 'why': 'missing_record', 'depth': depth}
        if kind == list_kind:
            if depth + 1 >= MAX_LIST_DEPTH:
                return {'kind': KIND_FAIL, 'id': chosen_id, 'why': 'list_cycle', 'depth': depth}
            depth += 1
            list_rec = store.list(chosen_id)
            continue
        if item_mode:
            out_kind = KIND_ITEM
        elif kind == TYPE_CREATURE:
            out_kind = KIND_CREATURE
        else:
            out_kind = KIND_NPC
        return {'kind': out_kind, 'id': chosen_id, 'why': '', 'depth': depth}


def pick_from_list(list_rec: dict, store: Store, level: int, rng: Rng, depth: int = 0) -> dict:
    return _pick_levelled(list_rec, store, level, rng, False, depth)


def resolve_reference(base_id: str, store: Store, level: int, rng: Rng) -> dict:
    """What a cell reference naming a CREA or a LEVC id stands for.

    A reference to a CREA record is that creature; a reference to a LEVC list is one pick out of it. An id the
    store does not know is a fail, the way a reference with no record behind it is in the cell document.
    """
    rec_type = store.kind_of(base_id)
    if rec_type == TYPE_CREATURE:
        return {"kind": KIND_CREATURE, "id": base_id, "why": "", "depth": 0}
    if rec_type == TYPE_NPC:
        return {"kind": KIND_NPC, "id": base_id, "why": "", "depth": 0}
    if rec_type == TYPE_LIST:
        return pick_from_list(store.list(base_id), store, level, rng)
    return {"kind": KIND_FAIL, "id": base_id, "why": "no_record", "depth": 0}


def resolve_cell_reference(cell: str, ref_id: str, base_id: str, store: Store,
                           level: int = PLAYER_LEVEL_NEW_GAME) -> dict:
    """resolve_reference with the generator of one reference: seeded by the cell and the reference id."""
    rng = Rng(reference_seed(cell, ref_id))
    pick = resolve_reference(base_id, store, level, rng)
    # The state of the generator afterwards: the fingerprint the C++ rule is checked against.
    pick["state"] = rng.state
    return pick


# --------------------------------------------------------------------------- leveled item lists (LEVI)

# The record types whose records an item list entry can name and that a container or an inventory can hold.
# Morrowind.esm uses WEAP (688 entries), CLOT (352), BOOK (350), ALCH (347), ARMO (323), INGR (215),
# MISC (173), APPA (17), LOCK/PROB/REPA (4 each) and BODY (1) out of its 2676 entries; the other 198 name
# another LEVI list.
ITEM_RECORD_TYPES = ("CLOT", "ARMO", "WEAP", "AMMO", "ENCH", "REPT", "ALCH", "BOOK", "INGR", "MISC",
                     "APPA", "LOCK", "PROB", "REPA")


def item_flags(value: int) -> dict:
    """The DATA int32 of a LEVI record as named booleans; the bits loadlevlist.hpp does not name stay in "other".

    ItemLevList::Flags of vendor/OpenMW-src/loadlevlist.hpp: Each 0x01 and AllLevels 0x02. Over Morrowind.esm
    the DATA value of a LEVI record is 1 (136 of the 227 lists), 3 (67), 0 (13) or 2 (11), so "other" is empty
    for every list of the file.
    """
    flags = {"each": bool(value & LEVI_FLAG_EACH), "all_levels": bool(value & LEVI_FLAG_ALL_LEVELS)}
    flags["other"] = [f"0x{bit:04x}" for bit in (0x04, 0x08, 0x10, 0x20, 0x40, 0x80) if value & bit]
    return flags


def parse_leveled_item(data: bytes) -> dict:
    """Parse a LEVI record: id, the DATA flags, the NNAM chance to name nothing, and the entries.

    The header of a LEVC record (parse_leveled_creature) with the entries written as INAM id / INTV level
    pairs: ItemLevList::sRecName is "INAM" of vendor/OpenMW-src/loadlevlist.hpp, where a creature list writes
    CNAM. The entry id names an item record or another LEVI list (198 of the 2676 entries of Morrowind.esm).
    """
    rec = {"id": "", "flags": 0, "chance_none": 0, "entries": []}
    pending_id = None
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME" and not rec["id"]:
            rec["id"] = _string(payload)
        elif sub_type == "DATA" and len(payload) >= 4:
            rec["flags"] = struct.unpack("<I", payload[:4])[0]
        elif sub_type == "NNAM" and payload:
            rec["chance_none"] = payload[0]
        elif sub_type == "INAM":
            pending_id = _string(payload)
        elif sub_type == "INTV" and len(payload) >= 2 and pending_id is not None:
            rec["entries"].append({"id": pending_id, "level": struct.unpack("<h", payload[:2])[0]})
            pending_id = None
    return rec


class ItemStore:
    """The records a leveled item list can name: the items themselves and the other LEVI lists."""

    def __init__(self, items: dict | None = None, lists: dict | None = None):
        # Every map is keyed by the lower-cased id, as the content maps of the runtime are.
        self.items = items or {}
        self.lists = lists or {}

    @classmethod
    def from_esm(cls, esm_path: Path, item_types: tuple = ITEM_RECORD_TYPES) -> "ItemStore":
        """Every LEVI list and every item record of one ESM, by lower-cased id.

        The item records are kept by their id only: the rule of a list asks what an id names, not what the
        item is. tools/tes3tool/equipment.py builds a store from the CLOT and ARMO records it has parsed.
        """
        from esm_reader import read_record

        store = cls()
        with open(esm_path, "rb") as f:
            while True:
                rec = read_record(f)
                if not rec:
                    break
                rec_type, _, data = rec
                if rec_type == TYPE_ITEM_LIST:
                    parsed = parse_leveled_item(data)
                    if parsed["id"]:
                        store.lists[parsed["id"].lower()] = parsed
                elif rec_type in item_types:
                    for sub_type, payload in iter_subrecords(data):
                        if sub_type == "NAME":
                            rec_id = _string(payload)
                            if rec_id:
                                store.items[rec_id.lower()] = {"id": rec_id, "type": rec_type}
                            break
        return store

    def kind_of(self, rec_id: str) -> str:
        """What an id names: LEVI, item, or "" when the store has no such record."""
        key = rec_id.lower()
        if key in self.lists:
            return TYPE_ITEM_LIST
        if key in self.items:
            return TYPE_ITEM
        return ""

    def list(self, rec_id: str) -> dict | None:
        return self.lists.get(rec_id.lower())


# --------------------------------------------------------------------------- the item rule


def pick_item_from_list(list_rec: dict, store: ItemStore, level: int, rng: Rng, depth: int = 0) -> dict:
    return _pick_levelled(list_rec, store, level, rng, True, depth)


def expand_entry(entry: dict, store: ItemStore, level: int, rng: Rng) -> list:
    rolls = []
    item_id = str(entry.get("id") or "")
    count = int(entry.get("count") or 0)
    if count == 0:
        return rolls

    item_list = None
    if store.kind_of(item_id) == TYPE_ITEM_LIST:
        item_list = store.list(item_id)

    if item_list is None:
        rolls.append({
            "id": item_id,
            "count": count,
            "kind": KIND_ITEM,
            "why": "",
            "depth": 0,
            "list": "",
        })
        return rolls

    flags = item_list["flags"]
    magnitude = abs(count)
    if (flags & LEVI_FLAG_EACH) and magnitude > 1:
        quantity = 1 if count > 0 else -1
        draw_count = magnitude
    else:
        quantity = count
        draw_count = 1

    for _ in range(draw_count):
        pick = pick_item_from_list(item_list, store, level, rng)
        rolls.append({
            "id": pick["id"] if pick["kind"] == KIND_ITEM else "",
            "count": quantity,
            "kind": pick["kind"],
            "why": pick["why"],
            "depth": pick["depth"],
            "list": item_list["id"],
        })

    return rolls


def expand_inventory(inventory: list, store: ItemStore, level: int = PLAYER_LEVEL_NEW_GAME,
                     rng: Rng | None = None) -> tuple:
    """Every line of an inventory through expand_entry: (the lines with the lists rolled into items, the picks).

    The items of one id are stacked the way a ContainerStore stacks them, in the order of the first line that
    named them. `picks` keeps one row per roll, including the rolls that named nothing: that is what the
    survey counts.
    """
    rng = rng or Rng(0)
    merged = []
    by_id = {}
    picks = []
    for entry in inventory:
        for picked in expand_entry(entry, store, level, rng):
            picks.append(picked)
            if picked["kind"] != KIND_ITEM or not picked["id"]:
                continue
            key = picked["id"].lower()
            if key in by_id:
                by_id[key]["count"] += picked["count"]
                continue
            merged.append({"id": picked["id"], "count": picked["count"]})
            by_id[key] = merged[-1]
    return merged, picks


def record_seed(rec_id: str) -> int:
    """The seed of the inventory of a NPC_ record that is not placed in a cell (the equipment survey walks
    records, not references): the id of the record in a namespace no cell key can reach, so a record keeps its
    items from one run to the next exactly as a placed reference keeps them from one load to the next."""
    return fnv1a64(f"record/{rec_id.lower()}")


def expand_npc_inventory(npc_id: str, inventory: list, store: ItemStore,
                         level: int = PLAYER_LEVEL_NEW_GAME) -> tuple:
    """expand_inventory with the generator of one NPC record: seeded by the id of the record."""
    return expand_inventory(inventory, store, level, Rng(record_seed(npc_id)))
