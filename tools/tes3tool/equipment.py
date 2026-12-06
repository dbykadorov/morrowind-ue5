"""What an NPC puts on by itself, and which body parts the things it wears draw.

Stage 1 of the runtime dresses nobody: an NPC is only its race skin (bodies.py). This is stage 2, the two rules
of OpenMW 0.48 that turn the inventory of a NPC_ record into a body:

1. inventorystore.cpp autoEquip / autoEquipArmor walks the inventory of the NPC and chooses what it wears: an
   item goes to the slot of its type, and an item that is already in a slot is swapped only under the rules of
   that file (armour replaces clothing, clothing never replaces armour, the better of two armours of the same
   type wins, a ring stays on its hand while the other hand is still free).
2. npcanimation.cpp updateParts then draws the body: every worn item replaces the part references its CLOT or
   ARMO record names, at a priority that depends on the slot it is worn in and on the item being clothing or
   armour; a robe and a skirt also reserve the parts they hide; what is left at priority 0 takes the skin of
   the race. A part reference of an item with no BODY record behind it reserves its part too: the part is
   hidden, not bare.

The records themselves: loadclot.hpp and loadarmo.hpp give the type, the weight, the value, the enchantment and
the list of part references (a part reference type and the male and female BODY id of it).

Before the first rule the inventory is rolled open: an NPCO line whose id names a LEVI record is a leveled item
list, and leveled.py (the item branch of getLevelledItem of levelledlist.hpp, with the flags of ItemLevList and
a generator seeded per NPC reference) turns it into the items the NPC really carries. That is runtime step 19;
the report of the survey says what the rule dresses with the lists and what it dresses without them.

Run from repo root for the report over every NPC_ of Morrowind.esm:
  python tools/tes3tool/equipment.py [out.md]
"""
from __future__ import annotations

import json
import struct
import sys
from pathlib import Path

from actor_survey import MODEL_PREFIX, parse_body_part, parse_npc, parse_race
from bodies import PARTS, choose_parts
from esm_reader import iter_subrecords, read_record
import leveled as leveled_mod

# The two record types an NPC can wear (ESM::Clothing::sRecordId and ESM::Armor::sRecordId).
REC_CLOTHING = "CLOT"
REC_ARMOR = "ARMO"

# ESM::Clothing::Type of loadclot.hpp and ESM::Armor::Type of loadarmo.hpp, by their value.
CLOTHING_TYPES = ["Pants", "Shoes", "Shirt", "Belt", "Robe", "RGlove", "LGlove", "Skirt", "Ring", "Amulet"]
ARMOR_TYPES = ["Helmet", "Cuirass", "LPauldron", "RPauldron", "Greaves", "Boots", "LGauntlet", "RGauntlet",
               "Shield", "LBracer", "RBracer"]

# The 27 part reference types of loadarmo.hpp (PRT_Head .. PRT_Tail). bodies.PARTS is in the same order, so the
# index of a name here is the value of a part reference INDX and the index of the bone and the filter there.
PART_TYPES = [part["type"] for part in PARTS]
PRT_HEAD = PART_TYPES.index("Head")
PRT_HAIR = PART_TYPES.index("Hair")
PRT_NECK = PART_TYPES.index("Neck")
PRT_COUNT = len(PART_TYPES)

# The slots of MWWorld::InventoryStore an item of a type goes to (mwclass/clothing.cpp and mwclass/armor.cpp,
# which are not in vendor/OpenMW-src; the names are the ones npcanimation.cpp and inventorystore.cpp use).
SLOT_HELMET = "Helmet"
SLOT_CUIRASS = "Cuirass"
SLOT_LEFT_PAULDRON = "LeftPauldron"
SLOT_RIGHT_PAULDRON = "RightPauldron"
SLOT_GREAVES = "Greaves"
SLOT_BOOTS = "Boots"
SLOT_LEFT_GAUNTLET = "LeftGauntlet"
SLOT_RIGHT_GAUNTLET = "RightGauntlet"
SLOT_CARRIED_LEFT = "CarriedLeft"
SLOT_CARRIED_RIGHT = "CarriedRight"
SLOT_PANTS = "Pants"
SLOT_ROBE = "Robe"
SLOT_SHIRT = "Shirt"
SLOT_BELT = "Belt"
SLOT_SKIRT = "Skirt"
SLOT_LEFT_RING = "LeftRing"
SLOT_RIGHT_RING = "RightRing"
SLOT_AMULET = "Amulet"

CLOTHING_SLOTS = {
    0: [SLOT_PANTS], 1: [SLOT_BOOTS], 2: [SLOT_SHIRT], 3: [SLOT_BELT], 4: [SLOT_ROBE],
    5: [SLOT_RIGHT_GAUNTLET], 6: [SLOT_LEFT_GAUNTLET], 7: [SLOT_SKIRT],
    8: [SLOT_LEFT_RING, SLOT_RIGHT_RING], 9: [SLOT_AMULET],
}
ARMOR_SLOTS = {
    0: [SLOT_HELMET], 1: [SLOT_CUIRASS], 2: [SLOT_LEFT_PAULDRON], 3: [SLOT_RIGHT_PAULDRON], 4: [SLOT_GREAVES],
    5: [SLOT_BOOTS], 6: [SLOT_LEFT_GAUNTLET], 7: [SLOT_RIGHT_GAUNTLET], 8: [SLOT_CARRIED_LEFT],
    9: [SLOT_LEFT_GAUNTLET], 10: [SLOT_RIGHT_GAUNTLET],
}

# The slots updateParts walks, with the base priority of each (the slotlist of npcanimation.cpp). The order is
# the order of the file: a robe is drawn before the shirt that hides under it.
SLOT_PRIORITY_BASE = {
    SLOT_ROBE: 11, SLOT_SKIRT: 3, SLOT_HELMET: 0, SLOT_CUIRASS: 0, SLOT_GREAVES: 0,
    SLOT_LEFT_PAULDRON: 0, SLOT_RIGHT_PAULDRON: 0, SLOT_BOOTS: 0, SLOT_LEFT_GAUNTLET: 0,
    SLOT_RIGHT_GAUNTLET: 0, SLOT_SHIRT: 0, SLOT_PANTS: 0, SLOT_CARRIED_LEFT: 0, SLOT_CARRIED_RIGHT: 0,
}
SLOT_ORDER = [SLOT_ROBE, SLOT_SKIRT, SLOT_HELMET, SLOT_CUIRASS, SLOT_GREAVES, SLOT_LEFT_PAULDRON,
              SLOT_RIGHT_PAULDRON, SLOT_BOOTS, SLOT_LEFT_GAUNTLET, SLOT_RIGHT_GAUNTLET, SLOT_SHIRT, SLOT_PANTS,
              SLOT_CARRIED_LEFT, SLOT_CARRIED_RIGHT]

# The parts a robe and a skirt reserve for themselves (updateParts, after the parts of the item itself).
ROBE_RESERVED = ["Groin", "Skirt", "RLeg", "LLeg", "RUpperarm", "LUpperarm", "RKnee", "LKnee",
                 "RForearm", "LForearm", "Cuirass"]
SKIRT_RESERVED = ["Groin", "RLeg", "LLeg"]

# The priority of the head, the hair, the skin and the light in the shield bone: everything updateParts adds
# itself, and everything the race skin fills, sits at 1.
BASE_PRIORITY = 1
# No slot: the group of a part the NPC wears by itself (its head, its hair, its skin).
GROUP_NONE = -1


def _string(payload: bytes) -> str:
    """Subrecord payload as a NUL-terminated latin-1 string."""
    return payload.split(b"\x00")[0].decode("latin-1", errors="replace").strip()


def parse_part_references(subrecords: list) -> list:
    """The part references of a CLOT or ARMO record: [{"part", "male", "female"}].

    A part reference is an INDX byte (the part reference type of loadarmo.hpp) followed by the BODY id it uses.
    Morrowind.esm, Tribunal.esm and Bloodmoon.esm name them BNAM for the male id and CNAM for the female one,
    and never write TNAM; an ESP writes TNAM and BNAM. A part reference with no id at all is kept: it reserves
    its part (boots have no ankle mesh, gauntlets no wrist mesh).
    """
    parts = []
    index = 0
    while index < len(subrecords):
        sub_type, payload = subrecords[index]
        if sub_type != "INDX":
            index += 1
            continue
        ref = {"part": payload[0] if payload else -1, "male": "", "female": ""}
        index += 1
        while index < len(subrecords) and subrecords[index][0] in ("TNAM", "BNAM", "CNAM"):
            name, value = subrecords[index]
            if name == "TNAM":
                ref["male"] = _string(value)
            elif name == "CNAM":
                ref["female"] = _string(value)
            else:
                # BNAM is the male id of an ESM and the female one of an ESP; the ESP has TNAM, the ESM has not.
                if ref["male"]:
                    ref["female"] = _string(value)
                else:
                    ref["male"] = _string(value)
            index += 1
        parts.append(ref)
    return parts


def parse_clothing(data: bytes) -> dict:
    """A CLOT record: id, name, model, icon, the CTDT fields, the enchantment and its part references.

    CTDT of loadclot.hpp: int32 type, float weight, uint16 value, uint16 enchantment charge. The id of the
    enchantment is the ENCH subrecord of an ESP and ENAM in the original ESM files.
    """
    rec = {"record": REC_CLOTHING, "kind": "clothing", "id": "", "name": "", "model": "", "icon": "",
           "type": -1, "type_name": "", "weight": 0.0, "value": 0, "health": None, "armor": None,
           "enchant": "", "script": "", "parts": []}
    subs = list(iter_subrecords(data))
    for sub_type, payload in subs:
        if sub_type == "NAME":
            rec["id"] = _string(payload)
        elif sub_type == "FNAM":
            rec["name"] = _string(payload)
        elif sub_type == "MODL":
            rec["model"] = _string(payload)
        elif sub_type == "ITEX":
            rec["icon"] = _string(payload)
        elif sub_type in ("ENAM", "ENCH"):
            rec["enchant"] = _string(payload)
        elif sub_type == "SCRI":
            rec["script"] = _string(payload)
        elif sub_type == "CTDT" and len(payload) >= 12:
            item_type, weight, value, _charge = struct.unpack("<IfHH", payload[:12])
            rec["type"] = item_type
            rec["weight"] = weight
            rec["value"] = value
    rec["type_name"] = CLOTHING_TYPES[rec["type"]] if 0 <= rec["type"] < len(CLOTHING_TYPES) else ""
    rec["parts"] = parse_part_references(subs)
    return rec


def parse_armor(data: bytes) -> dict:
    """An ARMO record: id, name, model, icon, the AODT fields, the enchantment and its part references.

    AODT of loadarmo.hpp: int32 type, float weight, int32 value, int32 health, int32 enchantment charge,
    int32 armor rating.
    """
    rec = {"record": REC_ARMOR, "kind": "armor", "id": "", "name": "", "model": "", "icon": "",
           "type": -1, "type_name": "", "weight": 0.0, "value": 0, "health": 0, "armor": 0,
           "enchant": "", "script": "", "parts": []}
    subs = list(iter_subrecords(data))
    for sub_type, payload in subs:
        if sub_type == "NAME":
            rec["id"] = _string(payload)
        elif sub_type == "FNAM":
            rec["name"] = _string(payload)
        elif sub_type == "MODL":
            rec["model"] = _string(payload)
        elif sub_type == "ITEX":
            rec["icon"] = _string(payload)
        elif sub_type in ("ENAM", "ENCH"):
            rec["enchant"] = _string(payload)
        elif sub_type == "SCRI":
            rec["script"] = _string(payload)
        elif sub_type == "AODT" and len(payload) >= 24:
            # AODTstruct of loadarmo.hpp: int mType, float mWeight, int mValue, mHealth, mEnchant, mArmor.
            item_type, weight, value, health, _charge, armor = struct.unpack("<Ifiiii", payload[:24])
            rec["type"] = item_type
            rec["weight"] = weight
            rec["value"] = value
            rec["health"] = health
            rec["armor"] = armor
    rec["type_name"] = ARMOR_TYPES[rec["type"]] if 0 <= rec["type"] < len(ARMOR_TYPES) else ""
    rec["parts"] = parse_part_references(subs)
    return rec


def parse_npc_inventory(data: bytes) -> list:
    """The NPCO subrecords of a NPC_ record: [{"count", "id"}] in the order of the file.

    actor_survey.parse_npc keeps the ids and drops the count; autoEquip needs the count to know whether it has
    to unstack an item, and the report needs it to tell an item from a leveled list.
    """
    items = []
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NPCO" and len(payload) >= 8:
            count = struct.unpack("<i", payload[:4])[0]
            items.append({"count": count, "id": _string(payload[4:])})
    return items


def model_path(model: str) -> str:
    """A record MODL or BODY MODL as a mesh path: lower case, forward slashes and under meshes/."""
    return (MODEL_PREFIX + str(model or "").replace("\\", "/")).lower()


def item_slots(item: dict) -> list:
    """The slots an item can be worn in, in the order autoEquip tries them."""
    table = CLOTHING_SLOTS if item.get("kind") == "clothing" else ARMOR_SLOTS
    return list(table.get(item.get("type", -1), []))


def armor_rating(item: dict) -> float:
    """The armor rating autoEquip compares: the base rating of the record.

    OpenMW calls getEffectiveArmorRating, which is the rating of the record scaled by the armor skill of the
    NPC and by the weight its strength carries. We read no skill and no attribute, so the base rating stands
    in for it; only the sign of the comparison matters, and a record with rating 0 is never worn as armour.
    """
    return float(item.get("armor") or 0)


def item_value(item: dict) -> float:
    """The value autoEquip compares two pieces of clothing by (getClass().getValue)."""
    return float(item.get("value") or 0)


def merge_inventory(inventory: list) -> list:
    """The inventory of a NPC_ as OpenMW sees it: one entry per item id, in the order of the first NPCO.

    A ContainerStore stacks the items of the same id, so the three NPCO lines of the same shirt are one entry
    of three; autoEquip walks the entries once.
    """
    merged = []
    by_id = {}
    for entry in inventory:
        item_id = str(entry.get("id") or "")
        if not item_id:
            continue
        key = item_id.lower()
        if key in by_id:
            by_id[key]["count"] += int(entry.get("count") or 0)
            continue
        merged.append({"id": item_id, "count": int(entry.get("count") or 0)})
        by_id[key] = merged[-1]
    return merged


def auto_equip(inventory: list, items: dict, *, unarmored_rating: float = 0.0, can_be_equipped=None) -> dict:
    can_equip = can_be_equipped or (lambda item: True)

    def accepts(item):
        kind = item.get('kind')
        if kind not in ('clothing', 'armor'):
            return False
        if not can_equip(item):
            return False
        if kind == 'armor' and armor_rating(item) <= max(unarmored_rating, 0.0):
            return False
        return True

    equipped = {}
    for entry in merge_inventory(inventory):
        item = items.get(entry['id'].lower())
        if item is None:
            continue
        if not accepts(item):
            continue

        slot = None
        for candidate in item_slots(item):
            if equipped.get(candidate) is None or not _keeps_slot(
                candidate, equipped[candidate]['item'], item, equipped
            ):
                slot = candidate
                break
        if slot is None:
            continue

        equipped[slot] = {
            'id': entry['id'],
            'count': entry['count'],
            'item': item,
        }
    return equipped


def _keeps_slot(slot: str, old: dict, test: dict, slots: dict) -> bool:
    test_kind = test.get('kind')

    if test_kind == 'armor':
        if old.get('kind') == 'clothing':
            return False
        if old['type'] != test['type']:
            return old['type'] < test['type']
        return armor_rating(old) >= armor_rating(test)

    if old.get('kind') == 'armor':
        return True

    if slot == SLOT_LEFT_RING:
        right_state = slots.get(SLOT_RIGHT_RING)
        if right_state is None or item_value(old) >= item_value(right_state['item']):
            return True

    return item_value(old) >= item_value(test)


def _part_body(ref: dict, female: bool, bodies_by_id: dict):
    """The BODY record a part reference of a worn item asks for, as addPartGroup of npcanimation.cpp finds it.

    A female NPC takes the female id when the reference has one, and the male id when that record is missing;
    a male NPC only ever looks at the male id. Returns (record or None, the ids it looked for).
    """
    tried = []
    body = None
    if female and ref.get("female"):
        tried.append(ref["female"])
        body = bodies_by_id.get(ref["female"].lower())
    if body is None and ref.get("male"):
        tried.append(ref["male"])
        body = bodies_by_id.get(ref["male"].lower())
    return body, tried


def update_parts(npc: dict, equipped: dict, bodies_by_id: dict, bodies_list: list, *,
                 race_parts: dict | None = None, carried_light: dict | None = None) -> dict:
    """The body of an NPC that wears `equipped`: the parts it draws, their priority and where they came from.

    updateParts of npcanimation.cpp for the third person view. `equipped` is the answer of auto_equip (or of
    the player dressing the NPC); `bodies_by_id` and `bodies_list` are the BODY records of the load order, and
    `race_parts` may hold the skin of the race instead of the one choose_parts of bodies.py picks.
    `carried_light` is the light an engine has put in the shield bone, which autoEquip never does.
    """
    female = bool(npc.get("female"))
    priorities = [0] * PRT_COUNT
    groups = [GROUP_NONE] * PRT_COUNT
    drawn = [None] * PRT_COUNT
    warnings = []
    missing = []

    def remove(index: int) -> None:
        priorities[index] = 0
        groups[index] = GROUP_NONE
        drawn[index] = None

    def reserve(index: int, group, priority: int, item_id: str, source: str = "item") -> None:
        if priority > priorities[index]:
            remove(index)
            priorities[index] = priority
            groups[index] = group
            drawn[index] = {"reserved": True, "source": source, "item": item_id, "body": "", "model": "",
                            "enchanted": False}

    def add(index: int, group, priority: int, part: dict) -> bool:
        if priority <= priorities[index]:
            return False
        remove(index)
        priorities[index] = priority
        groups[index] = group
        drawn[index] = part
        return True

    def remove_group(group) -> None:
        for index in range(PRT_COUNT):
            if groups[index] == group:
                remove(index)

    for slot in SLOT_ORDER:
        worn = equipped.get(slot)
        remove_group(slot)
        if worn is None:
            continue
        item = worn["item"]
        if slot == SLOT_HELMET:
            remove(PRT_HAIR)
        base = SLOT_PRIORITY_BASE.get(slot, 0)
        priority = ((base + 1) << 1) + (1 if item["kind"] == "armor" else 0)
        enchanted = bool(item.get("enchant"))
        for ref in item.get("parts", []):
            index = ref.get("part", -1)
            if not 0 <= index < PRT_COUNT:
                continue
            body, tried = _part_body(ref, female, bodies_by_id)
            if body is not None:
                add(index, slot, priority, {"reserved": False, "source": "item", "item": item["id"],
                                            "body": body["id"], "model": model_path(body.get("model", "")),
                                            "enchanted": enchanted})
            else:
                if tried:
                    warnings.append(f"no body part {tried[-1]} for {item['id']}")
                    missing.append({"item": item["id"], "part": PART_TYPES[index], "body": tried[-1]})
                reserve(index, slot, priority, item["id"], item["id"])
        if slot == SLOT_ROBE:
            for name in ROBE_RESERVED:
                reserve(PART_TYPES.index(name), slot, priority, "", "reserve " + item["id"])
        elif slot == SLOT_SKIRT:
            for name in SKIRT_RESERVED:
                reserve(PART_TYPES.index(name), slot, priority, "", "reserve " + item["id"])

    head = str(npc.get("head") or "").strip()
    if priorities[PRT_HEAD] < BASE_PRIORITY and head:
        body = bodies_by_id.get(head.lower())
        if body is None:
            warnings.append(f"no body part {head} for the head of {npc.get('id', '')}")
        else:
            add(PRT_HEAD, GROUP_NONE, BASE_PRIORITY, {"reserved": False, "source": "head", "item": "",
                                                      "body": body["id"],
                                                      "model": model_path(body.get("model", "")),
                                                      "enchanted": False})
    hair = str(npc.get("hair") or "").strip()
    if priorities[PRT_HAIR] < BASE_PRIORITY and priorities[PRT_HEAD] <= BASE_PRIORITY and hair:
        body = bodies_by_id.get(hair.lower())
        if body is None:
            warnings.append(f"no body part {hair} for the hair of {npc.get('id', '')}")
        else:
            add(PRT_HAIR, GROUP_NONE, BASE_PRIORITY, {"reserved": False, "source": "hair", "item": "",
                                                      "body": body["id"],
                                                      "model": model_path(body.get("model", "")),
                                                      "enchanted": False})

    if priorities[PART_TYPES.index("Shield")] < BASE_PRIORITY and carried_light:
        add(PART_TYPES.index("Shield"), SLOT_CARRIED_LEFT, BASE_PRIORITY,
            {"reserved": False, "source": "light", "item": carried_light.get("id", ""), "body": "",
             "model": model_path(carried_light.get("model", "")), "enchanted": False})

    skin = race_parts if race_parts is not None else choose_parts(bodies_list, npc.get("race", ""), female)
    for index in range(PRT_NECK, PRT_COUNT):
        if priorities[index] < BASE_PRIORITY:
            body = bodies_by_id.get(str(skin.get(PART_TYPES[index], "")).lower())
            if body is not None:
                add(index, GROUP_NONE, BASE_PRIORITY, {"reserved": False, "source": "skin", "item": "",
                                                       "body": body["id"],
                                                       "model": model_path(body.get("model", "")),
                                                       "enchanted": False})

    parts = []
    for index, name in enumerate(PART_TYPES):
        part = drawn[index]
        if part is None:
            continue
        parts.append({"index": index, "type": name, "bone": PARTS[index]["bone"], "filter": PARTS[index]["filter"],
                      "priority": priorities[index], "group": groups[index], **part})
    return {"parts": parts, "warnings": warnings, "missing": missing,
            "reserved": [part["type"] for part in parts if part["reserved"]]}


def npc_equipment(npc: dict, inventory: list, items: dict, bodies_by_id: dict, bodies_list: list) -> dict:
    """One NPC through both rules: what it puts on by itself, and the body those items draw."""
    equipped = auto_equip(inventory, items)
    worn = {slot: entry for slot, entry in equipped.items()}
    result = update_parts(npc, worn, bodies_by_id, bodies_list)
    result["equipped"] = [{"slot": slot, "id": entry["id"], "count": entry["count"],
                           "kind": entry["item"]["kind"], "type": entry["item"]["type_name"],
                           "value": entry["item"]["value"], "armor": entry["item"]["armor"]}
                          for slot, entry in sorted(worn.items())]
    return result


def load_records(esm_paths: list) -> dict:
    """The NPC_, BODY, RACE, CLOT, ARMO and LEVI records of the files in load order, by lower-cased id."""
    npcs, bodies, races, items, other_items, inventories, leveled, leveled_items = {}, {}, {}, {}, {}, {}, set(), {}
    for path in map(Path, esm_paths):
        with open(path, "rb") as f:
            while True:
                rec = read_record(f)
                if not rec:
                    break
                rec_type, _, data = rec
                if rec_type == "NPC_":
                    parsed = parse_npc(data)
                    key = parsed["id"].lower()
                    npcs[key] = parsed
                    inventories[key] = parse_npc_inventory(data)
                elif rec_type == "BODY":
                    parsed = parse_body_part(data)
                    if parsed["id"]:
                        bodies[parsed["id"].lower()] = parsed
                elif rec_type == "RACE":
                    parsed = parse_race(data)
                    if parsed["id"]:
                        races[parsed["id"].lower()] = parsed
                elif rec_type in (REC_CLOTHING, REC_ARMOR):
                    parsed = parse_clothing(data) if rec_type == REC_CLOTHING else parse_armor(data)
                    if parsed["id"]:
                        items[parsed["id"].lower()] = parsed
                elif rec_type in leveled_mod.ITEM_RECORD_TYPES:
                    # The other items a leveled list can name (WEAP, BOOK, ALCH, MISC, gold, ...): the rule of
                    # a list only asks whether an id names an item at all, so the record is kept by its id.
                    for sub_type, payload in iter_subrecords(data):
                        if sub_type == "NAME":
                            rec_id = _string(payload)
                            if rec_id:
                                other_items[rec_id.lower()] = {"id": rec_id, "record": rec_type}
                            break
                elif rec_type in ("LEVI", "LVLI"):
                    parsed = leveled_mod.parse_leveled_item(data)
                    if parsed["id"]:
                        # An ESP writes its leveled item list as LVLI; only LEVI of an ESM carries the
                        # subrecord names parse_leveled_item reads, so the id of an LVLI record is kept as a
                        # name and its entries are not.
                        leveled.add(parsed["id"].lower())
                        if rec_type == "LEVI":
                            leveled_items[parsed["id"].lower()] = parsed
                    else:
                        for sub_type, payload in iter_subrecords(data):
                            if sub_type == "NAME":
                                leveled.add(_string(payload).lower())
                                break
    return {"npcs": npcs, "bodies": bodies, "races": races, "items": items, "inventories": inventories,
            "item_records": other_items, "leveled": leveled, "leveled_items": leveled_items}


def survey(records: dict, exists=None, example: str = "fargoth") -> dict:
    """The two rules over every NPC_ of the load order, and what the files do not have.

    exists(path) tells whether Data Files has that mesh; None skips the check of the models.

    The leveled lines of an inventory (an NPCO id naming a LEVI record) are rolled into real items first, with
    the rule of leveled.py and a generator seeded by the id of the NPC record: `wearers` counts what the NPC
    wears with those items, `wearers_plain` what it would wear with the lines left in the bag.
    """
    body_list = list(records["bodies"].values())
    items = records["items"]
    npcs = records["npcs"]
    store_items = dict(items)
    store_items.update(records.get("item_records", {}))
    store = leveled_mod.ItemStore(items=store_items, lists=records.get("leveled_items", {}))
    wearers = 0
    wearers_plain = 0
    armor_wearers = 0
    clothing_wearers = 0
    shield_wearers = 0
    equipped_items = {}
    equipped_items_plain = 0
    slot_counts = {}
    reserved_by_type = {}
    no_part_by_type = {}
    enchanted_worn = 0
    unresolved = {}
    unresolved_entries = 0
    leveled_entries = 0
    npcs_with_lists = 0
    leveled_rolls = 0
    leveled_picks = {leveled_mod.KIND_ITEM: 0, leveled_mod.KIND_NONE: 0, leveled_mod.KIND_FAIL: 0}
    leveled_whys = {}
    leveled_depth = 0
    leveled_worn = {}
    missing_body = {}
    missing_models = {}
    parts_total = 0
    reserved_total = 0
    worn_without_parts = 0
    example_npc = None
    example_result = None
    example_picks = []
    for npc_id in sorted(npcs):
        npc = npcs[npc_id]
        inventory = records["inventories"].get(npc_id, [])
        merged = merge_inventory(inventory)
        for entry in merged:
            unresolved_entries += 1
            if entry["id"].lower() not in items:
                unresolved[entry["id"].lower()] = unresolved.get(entry["id"].lower(), 0) + 1
                if entry["id"].lower() in records.get("leveled", ()):
                    leveled_entries += 1
        # The lists of this NPC become items: a line of a list with Each and a count of more than one unit is
        # spread over one roll per unit of the count, every other line of a list is one roll for its whole
        # count, and a line of count 0 is no line at all (leveled.expand_entry, addInitialItemImp of
        # containerstore.cpp).
        resolved, picks = leveled_mod.expand_npc_inventory(npc_id, merged, store)
        rolls = [pick for pick in picks if pick["list"]]
        if rolls:
            npcs_with_lists += 1
        from_lists = set()
        for pick in rolls:
            leveled_rolls += 1
            leveled_picks[pick["kind"]] = leveled_picks.get(pick["kind"], 0) + 1
            if pick["why"]:
                leveled_whys[pick["why"]] = leveled_whys.get(pick["why"], 0) + 1
            if pick["depth"]:
                leveled_depth += 1
            elif pick["kind"] == leveled_mod.KIND_ITEM:
                from_lists.add(pick["id"].lower())
        result = npc_equipment(npc, resolved, items, records["bodies"], body_list)
        plain_slots = auto_equip(inventory, items)
        if plain_slots:
            wearers_plain += 1
            equipped_items_plain += len(plain_slots)
        worn = [entry for entry in result["equipped"]]
        if worn:
            wearers += 1
            kinds = {entry["kind"] for entry in worn}
            armor_wearers += "armor" in kinds
            clothing_wearers += "clothing" in kinds
            shield_wearers += any(entry["slot"] == SLOT_CARRIED_LEFT for entry in worn)
        for entry in worn:
            key = entry["id"].lower()
            equipped_items[key] = equipped_items.get(key, 0) + 1
            if key in from_lists:
                leveled_worn[key] = leveled_worn.get(key, 0) + 1
            slot_counts[entry["slot"]] = slot_counts.get(entry["slot"], 0) + 1
            if items[key]["enchant"]:
                enchanted_worn += 1
            if not items[key]["parts"]:
                name = f"{entry['kind']} {entry['type']}"
                no_part_by_type[name] = no_part_by_type.get(name, 0) + 1
                worn_without_parts += 1
        parts_total += len(result["parts"])
        reserved_total += len(result["reserved"])
        for part in result["parts"]:
            if part["reserved"]:
                reserved_by_type[part["type"]] = reserved_by_type.get(part["type"], 0) + 1
        for miss in result["missing"]:
            key = miss["body"]
            missing_body[key] = missing_body.get(key, 0) + 1
        if exists is not None:
            for part in result["parts"]:
                if part["reserved"] or not part["model"]:
                    continue
                if not exists(part["model"]):
                    missing_models[part["model"]] = missing_models.get(part["model"], 0) + 1
        if npc_id == example.lower() and example_npc is None:
            example_npc = npc
            example_result = result
            example_picks = picks
    top = sorted(equipped_items.items(), key=lambda kv: (-kv[1], kv[0]))
    return {
        "npcs": len(npcs), "body_records": len(records["bodies"]), "races": len(records["races"]),
        "clothing": sum(1 for item in items.values() if item["kind"] == "clothing"),
        "armor": sum(1 for item in items.values() if item["kind"] == "armor"),
        "items": len(items),
        "items_with_parts": sum(1 for item in items.values() if item["parts"]),
        "items_without_parts": sum(1 for item in items.values() if not item["parts"]),
        "armor_without_rating": sum(1 for item in items.values()
                                    if item["kind"] == "armor" and armor_rating(item) <= 0),
        "enchanted_items": sum(1 for item in items.values() if item["enchant"]),
        "wearers": wearers, "armor_wearers": armor_wearers, "clothing_wearers": clothing_wearers,
        "shield_wearers": shield_wearers, "bare": len(npcs) - wearers,
        "wearers_plain": wearers_plain, "bare_plain": len(npcs) - wearers_plain,
        "new_wearers": wearers - wearers_plain,
        "equipped_total": sum(equipped_items.values()), "equipped_distinct": len(equipped_items),
        "equipped_total_plain": equipped_items_plain,
        "worn_without_parts": worn_without_parts, "enchanted_worn": enchanted_worn,
        "slots": sorted(slot_counts.items(), key=lambda kv: (-kv[1], kv[0])),
        "reserved_by_type": sorted(reserved_by_type.items(), key=lambda kv: (-kv[1], kv[0])),
        "no_part_by_type": sorted(no_part_by_type.items(), key=lambda kv: (-kv[1], kv[0])),
        "parts_total": parts_total, "reserved_total": reserved_total,
        "top_items": top[:20],
        "unresolved": sorted(unresolved.items(), key=lambda kv: (-kv[1], kv[0]))[:20],
        "unresolved_total": len(unresolved), "unresolved_entries": unresolved_entries,
        "leveled_entries": leveled_entries,
        "leveled_lists": len(records.get("leveled_items", ())),
        "leveled_npcs": npcs_with_lists, "leveled_rolls": leveled_rolls,
        "leveled_picks": leveled_picks,
        "leveled_whys": sorted(leveled_whys.items(), key=lambda kv: (-kv[1], kv[0])),
        "leveled_nested": leveled_depth,
        "leveled_worn": sorted(leveled_worn.items(), key=lambda kv: (-kv[1], kv[0]))[:20],
        "leveled_worn_total": sum(leveled_worn.values()),
        "missing_body": sorted(missing_body.items(), key=lambda kv: (-kv[1], kv[0]))[:20],
        "missing_body_total": len(missing_body),
        "missing_models": sorted(missing_models.items(), key=lambda kv: (-kv[1], kv[0]))[:20],
        "missing_models_total": len(missing_models),
        "example": {"id": example_npc["id"], "race": example_npc.get("race", ""),
                    "female": bool(example_npc.get("female")),
                    "inventory": merge_inventory(records["inventories"].get(example.lower(), [])),
                    "leveled": [{"list": pick["list"], "id": pick["id"], "count": pick["count"],
                                 "kind": pick["kind"], "why": pick["why"], "depth": pick["depth"]}
                                for pick in example_picks if pick["list"]],
                    "equipped": example_result["equipped"] if example_result else [],
                    "parts": [{"type": part["type"], "priority": part["priority"], "group": part["group"],
                               "source": part["source"], "item": part["item"], "body": part["body"],
                               "model": part["model"], "reserved": part["reserved"],
                               "enchanted": part["enchanted"]}
                              for part in example_result["parts"]] if example_result else [],
                    "warnings": example_result["warnings"] if example_result else []}
                    if example_npc is not None else None,
    }


RULE_LINES = [
    "## The rule, and what is simplified",
    "",
    "`auto_equip` is `autoEquipArmor` of `inventorystore.cpp`: the CLOT and ARMO entries of the inventory, in",
    "the order of the NPCO subrecords and stacked by id as a ContainerStore does, each going to the first slot",
    "of its type. A slot that is already filled keeps its item when the armour already worn is of a lower type",
    "(the order of `ESM::Armor::Type`), when two armour of the same type have a rating that is not worse, when",
    "the clothing already worn is not cheaper, or when the newcomer is clothing and the slot holds armour.",
    "Left out, because it needs the skills, the attributes or the AI of the NPC:",
    "",
    "- `canBeEquipped`, which for armour asks for a non-zero skill in that armour: every armour is taken as",
    "  wearable (the hook `can_be_equipped` of `auto_equip` is where a skill would come in);",
    "- `getEffectiveArmorRating` and the unarmored rating of the NPC: the base `AODT` armor rating stands in",
    "  for the effective one and the unarmored rating is 0, so an armour of rating 0 is never worn;",
    "- the health of the item: `autoEquipShield` of the file compares two shields by their health, but that is",
    "  the rule of a creature; an NPC puts its shield through the loop of `autoEquipArmor`;",
    "- `autoEquipWeapon`, the ammunition and the lights: only what is worn is of interest here, and a light is",
    "  put in the shield bone by the engine according to the light of the environment, not by autoEquip.",
    "",
    "Before that loop the inventory is rolled open: an NPCO line whose id names a LEVI record is not an item,",
    "it is a list the game resolves at load time (`leveled.py`, the item branch of `getLevelledItem` of",
    "`levelledlist.hpp` read with creature=false). The candidates are the entries of the list the level of the",
    "player reaches, all of them when the list carries `ItemLevList::AllLevels` (DATA bit 0x02) and only the",
    "highest of those levels when it does not; one of them is picked, and when it names another list that list",
    "is resolved the same way with the same generator. `addInitialItemImp` of `containerstore.cpp` spreads the",
    "count of the line over the rolls: with `ItemLevList::Each` (0x01, \"select a new item each time this list",
    "is instantiated, instead of giving several identical items\") and a count of more than one unit in",
    "absolute value the line is `abs(count)` rolls of one item each, of the sign of the count; every other line",
    "of a list is one roll that takes the whole count, and a line of count 0 adds nothing (\"Don't restock with",
    "nothing\"). A count below 0 is a real count: OpenMW takes that many of the item out of the container. The",
    "generator is seeded per NPC reference (`leveled.record_seed`), so the same NPC carries the same things",
    "every time it loads.",
    "",
    "`update_parts` is `updateParts` of `npcanimation.cpp` for the third person view: the slots in the order of",
    "that file, a clothing at `((base + 1) << 1)` and an armour at that plus one, the robe reserving eleven parts",
    "and the skirt three, then the head and the hair of the NPC record at priority 1, then the skin of the race",
    "(bodies.py) wherever the priority is still 0. A part reference of a worn item whose BODY record is missing",
    "reserves its part as OpenMW does: the part is hidden, not bare.",
    "",
]


def report_lines(summary: dict) -> list:
    """The survey as markdown."""
    lines = ["# Clothes and armour of the NPCs", ""]
    lines += [f"- NPC_ records: {summary['npcs']}; CLOT {summary['clothing']}, ARMO {summary['armor']}, "
              f"BODY {summary['body_records']}, RACE {summary['races']}.",
              f"- NPCs that wear something: {summary['wearers']} (armour {summary['armor_wearers']}, "
              f"clothing {summary['clothing_wearers']}, a shield {summary['shield_wearers']}); "
              f"bare: {summary['bare']}.",
              f"- with the leveled lists left in the bag the same rule dresses {summary['wearers_plain']} of "
              f"them and leaves {summary['bare_plain']} bare: rolling the lists dresses "
              f"{summary['new_wearers']} more of them and puts "
              f"{summary['equipped_total'] - summary['equipped_total_plain']} more items on them.",
              f"- items worn: {summary['equipped_total']} over {summary['equipped_distinct']} distinct records; "
              f"{summary['enchanted_worn']} of them enchanted, {summary['worn_without_parts']} naming no part at "
              f"all.",
              f"- body parts drawn: {summary['parts_total']}, of which {summary['reserved_total']} are "
              f"reserved by an item and draw nothing.", ""]
    lines += RULE_LINES
    lines += ["", "## What is worn where", "", "| slot | NPCs |", "| --- | --- |"]
    lines += [f"| {slot} | {count} |" for slot, count in summary["slots"]]
    lines += ["", "## Top items worn", "", "| item | NPCs wearing it |", "| --- | --- |"]
    lines += [f"| {item} | {count} |" for item, count in summary["top_items"]]
    lines += ["", "## Parts an item hides", "", "A part reference with no BODY id, and the robe and the skirt,",
              "hide a part: the skin under it is not drawn either.", "", "| part | NPCs |", "| --- | --- |"]
    lines += [f"| {name} | {count} |" for name, count in summary["reserved_by_type"]]
    lines += ["", "## Worn items that draw nothing", "", "| item type | times worn |", "| --- | --- |"]
    lines += [f"| {name} | {count} |" for name, count in summary["no_part_by_type"]]
    lines += ["", "## Missing BODY records", "",
              f"{summary['missing_body_total']} part references of worn items name no BODY record."]
    lines += [f"- {body}: {count}" for body, count in summary["missing_body"]]
    lines += ["", "## Missing models", "",
              f"{summary['missing_models_total']} part models of a dressed NPC are not in Data Files."]
    lines += [f"- {model}: {count}" for model, count in summary["missing_models"]]
    lines += ["", "## The leveled item lists", "",
              f"{summary['leveled_lists']} LEVI records; {summary['leveled_entries']} inventory lines of "
              f"{summary['leveled_npcs']} NPCs name one of them. The rule rolls {summary['leveled_rolls']} "
              f"units: {summary['leveled_picks'].get('item', 0)} name an item, "
              f"{summary['leveled_picks'].get('none', 0)} nothing and "
              f"{summary['leveled_picks'].get('fail', 0)} an id the file does not have; "
              f"{summary['leveled_nested']} of the picks came out of a list inside a list.", "",
              "| why | rolls |", "| --- | --- |"]
    lines += [f"| {why} | {count} |" for why, count in summary["leveled_whys"]]
    lines += ["", "Worn items that came out of a list:", "", "| item | NPCs wearing it |", "| --- | --- |"]
    lines += [f"| {item} | {count} |" for item, count in summary["leveled_worn"]]
    lines += ["", "## Inventory ids that are not a CLOT or ARMO record", "",
              f"{summary['unresolved_total']} ids over {summary['unresolved_entries']} inventory lines, "
              f"{summary['leveled_entries']} of them a leveled item list (LEVI, LVLI in an ESP) that the game "
              f"resolves by a roll of the dice at load time and this rule leaves in the bag. The top ones:"]
    lines += [f"- {name}: {count}" for name, count in summary["unresolved"]]
    example = summary["example"]
    if example:
        lines += ["", f"## {example['id']}", "", f"race {example['race']}, "
                  f"{'female' if example['female'] else 'male'}.", "",
                  "inventory: " + ", ".join(f"{entry['id']} x{entry['count']}" for entry in example["inventory"]),
                  "", "the lists of that inventory rolled:", ""]
        lines += [f"- {pick['list']} x{pick['count']} -> {pick['id'] or 'nothing'} "
                  f"({pick['kind']}{', ' + pick['why'] if pick['why'] else ''}"
                  f"{', depth ' + str(pick['depth']) if pick['depth'] else ''})"
                  for pick in example.get("leveled", [])]
        lines += ["", "wears:", ""]
        lines += [f"- {entry['slot']}: {entry['id']} ({entry['kind']} {entry['type']})"
                  for entry in example["equipped"]]
        lines += ["", "parts:", "", "| part | priority | from | slot | BODY | model |",
                  "| --- | --- | --- | --- | --- | --- |"]
        for part in example["parts"]:
            group = part["group"] if part["group"] != -1 else "-"
            lines.append(f"| {part['type']} | {part['priority']} | {part['source']} | {group} "
                         f"| {part['body']} | {part['model']}{' (reserved)' if part['reserved'] else ''} |")
        if example["warnings"]:
            lines += ["", "warnings:", ""] + [f"- {warning}" for warning in example["warnings"]]
    return lines


def main() -> int:
    config = Path("config/paths.json")
    if not config.is_file():
        print(f"ERROR: {config} not found. Run from repo root.", file=sys.stderr)
        return 1
    with open(config, encoding="utf-8") as f:
        paths = json.load(f)
    data_dir = Path(paths.get("morrowind_data_path", ""))
    esms = paths.get("content_files", ["Morrowind.esm"])
    records = load_records([data_dir / name for name in esms])
    from datafiles import DataFiles

    files = DataFiles(data_dir)

    def exists(rel_path: str) -> bool:
        return files.read(str(rel_path).replace("/", "\\")) is not None

    summary = survey(records, exists)
    lines = report_lines(summary)
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("runtime/cache/reports/equipment_survey.md")
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(("\n".join(lines) + "\n").encode("utf-8"))
    print(f"npcs={summary['npcs']} wearers={summary['wearers']} bare={summary['bare']} "
          f"items={summary['equipped_total']} missing_body={summary['missing_body_total']} "
          f"missing_models={summary['missing_models_total']}")
    print(f"equipment out={out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
