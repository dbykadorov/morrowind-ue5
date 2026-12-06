"""The clothes and armour an NPC puts on by itself (tools/tes3tool/equipment.py) over synthetic records.

The two rules are autoEquipArmor of OpenMW 0.48 inventorystore.cpp (what goes on) and updateParts of
npcanimation.cpp (what each worn item draws, at which priority, over the skin of the race).
"""

import struct

import actor_survey
import bodies
import datafiles
import equipment
import pytest

# The part reference types of loadarmo.hpp, as numbers, for the records the tests write.
PRT = {name: index for index, name in enumerate(equipment.PART_TYPES)}


def sub(kind, payload):
    return kind.encode("ascii") + struct.pack("<I", len(payload)) + payload


def text(value):
    return value.encode("latin-1") + b"\x00"


def part_refs(parts):
    """Part references as Morrowind.esm writes them: INDX byte, BNAM male id, CNAM female id."""
    data = b""
    for part in parts:
        part_type, male, female = (list(part) + ["", ""])[:3]
        data += sub("INDX", bytes([PRT[part_type]]))
        if male:
            data += sub("BNAM", male.encode("latin-1"))
        if female:
            data += sub("CNAM", female.encode("latin-1"))
    return data


def clot(rec_id, item_type, value, parts=(), weight=2.0, enchant=""):
    data = (sub("NAME", text(rec_id)) + sub("MODL", text(rec_id + ".nif")) + sub("FNAM", text(rec_id))
            + sub("CTDT", struct.pack("<IfHH", item_type, weight, value, 100))
            + sub("ITEX", text(rec_id + ".tga")))
    if enchant:
        data += sub("ENAM", text(enchant))
    return data + part_refs(parts)


def armo(rec_id, item_type, value, armor, parts=(), weight=6.0, health=300, enchant=""):
    data = (sub("NAME", text(rec_id)) + sub("MODL", text(rec_id + ".nif")) + sub("FNAM", text(rec_id))
            + sub("AODT", struct.pack("<Ifiiii", item_type, weight, value, health, 100, armor))
            + sub("ITEX", text(rec_id + ".tga")))
    if enchant:
        data += sub("ENAM", text(enchant))
    return data + part_refs(parts)


def body(rec_id, part, race="Dark Elf", female=False, kind=0, model=None):
    return (sub("NAME", text(rec_id)) + sub("MODL", text((rec_id if model is None else model) + ".nif"))
            + sub("FNAM", text(race)) + sub("BYDT", bytes([part, 0, 1 if female else 0, kind])))


def npc(rec_id, race="Dark Elf", items=(), female=False, head="de_m_head", hair="de_m_hair"):
    data = sub("NAME", text(rec_id)) + sub("RNAM", text(race))
    if head:
        data += sub("BNAM", text(head))
    if hair:
        data += sub("KNAM", text(hair))
    for count, item in items:
        data += sub("NPCO", struct.pack("<i", count) + item.encode("latin-1").ljust(32, b"\x00"))
    return data + sub("FLAG", struct.pack("<I", 1 if female else 0))


def record_items(records):
    """The CLOT and ARMO records of a list, by lower-cased id."""
    items = {}
    for data in records:
        parsed = equipment.parse_clothing(data) if b"CTDT" in data else equipment.parse_armor(data)
        items[parsed["id"].lower()] = parsed
    return items


def body_records(records):
    parsed = [bodies.body_record(data) for data in records]
    return parsed, {rec["id"].lower(): rec for rec in parsed}


# The skin of a race: one BODY record per part of the body, male, and female for the chest and the groin only.
SKIN = [("Neck", "de_m_ne"), ("Cuirass", "de_m_cu"), ("Groin", "de_m_gr"), ("RHand", "de_m_ha"),
        ("LHand", "de_m_ha"), ("RWrist", "de_m_wr"), ("LWrist", "de_m_wr"), ("RForearm", "de_m_fa"),
        ("LForearm", "de_m_fa"), ("RUpperarm", "de_m_ua"), ("LUpperarm", "de_m_ua"), ("RFoot", "de_m_fo"),
        ("LFoot", "de_m_fo"), ("RAnkle", "de_m_an"), ("LAnkle", "de_m_an"), ("RKnee", "de_m_kn"),
        ("LKnee", "de_m_kn"), ("RLeg", "de_m_ul"), ("LLeg", "de_m_ul")]


def skin_records():
    records = [body("de_m_head", 0), body("de_m_hair", 1)]
    for part_type, rec_id in SKIN:
        records.append(body(rec_id, _body_part(part_type)))
    records.append(body("de_f_cu", _body_part("Cuirass"), female=True))
    records.append(body("de_f_gr", _body_part("Groin"), female=True))
    return records


def worn_bodies(*specs):
    """The BODY records the part references of the items name: (part reference type, id) pairs."""
    return [body(rec_id, _body_part(part_type), kind=2) for part_type, rec_id in specs]


def _body_part(part_type):
    """The BYDT part number of bodies.py for a part reference type of loadarmo.hpp."""
    return {"Neck": 2, "Cuirass": 3, "Groin": 4, "RHand": 5, "LHand": 5, "RWrist": 6, "LWrist": 6,
            "RForearm": 7, "LForearm": 7, "RUpperarm": 8, "LUpperarm": 8, "RFoot": 9, "LFoot": 9,
            "RAnkle": 10, "LAnkle": 10, "RKnee": 11, "LKnee": 11, "RLeg": 12, "LLeg": 12,
            "Head": 0, "Hair": 1, "Tail": 14,
            # A skirt covers the groin and a shield the wrist: no BODY record of the race carries these two,
            # and the part number of the record does not matter when an item names it by id.
            "Skirt": 4, "Shield": 6}[part_type]


def parts_of(result):
    return {part["type"]: part for part in result["parts"]}


def test_parse_clothing_reads_the_ctdt_fields_the_enchantment_and_its_parts():
    data = clot("test_shirt", 2, 10, [("Cuirass", "c_m_shirt", "c_f_shirt"), ("RWrist", "c_m_wr")],
                weight=1.5, enchant="light_en")
    rec = equipment.parse_clothing(data)
    assert rec["id"] == "test_shirt" and rec["kind"] == "clothing" and rec["record"] == "CLOT"
    assert rec["type"] == 2 and rec["type_name"] == "Shirt"
    assert rec["weight"] == pytest.approx(1.5) and rec["value"] == 10
    assert rec["enchant"] == "light_en" and rec["icon"] == "test_shirt.tga"
    assert rec["parts"] == [{"part": PRT["Cuirass"], "male": "c_m_shirt", "female": "c_f_shirt"},
                            {"part": PRT["RWrist"], "male": "c_m_wr", "female": ""}]


def test_parse_armor_reads_the_aodt_fields_and_its_parts():
    data = armo("chitin_cuirass", 1, 45, 10, [("Cuirass", "a_m_chitin_chest")], weight=6.0, health=300)
    rec = equipment.parse_armor(data)
    assert rec["id"] == "chitin_cuirass" and rec["kind"] == "armor" and rec["record"] == "ARMO"
    assert rec["type"] == 1 and rec["type_name"] == "Cuirass"
    assert rec["weight"] == pytest.approx(6.0) and rec["value"] == 45
    assert rec["health"] == 300 and rec["armor"] == 10
    assert rec["parts"] == [{"part": PRT["Cuirass"], "male": "a_m_chitin_chest", "female": ""}]


def test_the_aodt_value_is_an_int32_and_not_a_float():
    """AODTstruct of loadarmo.hpp: int mType; float mWeight; int mValue, mHealth, mEnchant, mArmor.

    The value is the fourth int32 of the subrecord, not a float: read as one, the 200 of an iron shield would
    come back as the denormal 2.8e-43 and every comparison of autoEquip would call it worthless.
    """
    data = sub("NAME", text("iron_shield")) + sub("AODT", struct.pack("<Ifiiii", 8, 9.0, 200, 250, 0, 7))
    rec = equipment.parse_armor(data)
    assert rec["value"] == 200 and isinstance(rec["value"], int)
    assert rec["weight"] == pytest.approx(9.0) and rec["health"] == 250 and rec["armor"] == 7
    assert equipment.item_value(rec) == 200.0


def test_an_esp_part_reference_names_tnam_for_the_male_and_bnam_for_the_female_id():
    data = (sub("NAME", text("esp_shirt")) + sub("CTDT", struct.pack("<IfHH", 2, 2.0, 4, 0))
            + sub("INDX", bytes([PRT["Cuirass"]])) + sub("TNAM", text("m_male")) + sub("BNAM", text("m_female")))
    assert equipment.parse_clothing(data)["parts"] == [
        {"part": PRT["Cuirass"], "male": "m_male", "female": "m_female"}]


def test_a_part_reference_without_an_id_is_kept_and_reserves_its_part():
    """Boots name an ankle with no model: the ankle is hidden, not bare."""
    data = clot("test_boots", 1, 7, [("RFoot", "c_shoes"), ("RAnkle", "")])
    assert equipment.parse_clothing(data)["parts"] == [
        {"part": PRT["RFoot"], "male": "c_shoes", "female": ""},
        {"part": PRT["RAnkle"], "male": "", "female": ""}]


def test_a_short_ctdt_or_aodt_leaves_the_fields_at_their_default():
    rec = equipment.parse_clothing(sub("NAME", text("short")) + sub("CTDT", b"\x02\x00"))
    assert rec["type"] == -1 and rec["type_name"] == "" and rec["value"] == 0 and rec["weight"] == 0.0
    rec = equipment.parse_armor(sub("NAME", text("short")) + sub("AODT", b"\x01\x00\x00\x00\x00"))
    assert rec["type"] == -1 and rec["armor"] == 0 and rec["health"] == 0


def test_the_inventory_stacks_the_same_id_at_the_place_of_its_first_line():
    data = npc("someone", items=[(1, "iron_cuirass"), (2, "common_shirt"), (3, "iron_cuirass"), (1, "")])
    inventory = equipment.parse_npc_inventory(data)
    assert [entry["id"] for entry in inventory] == ["iron_cuirass", "common_shirt", "iron_cuirass", ""]
    assert inventory[0]["count"] == 1 and inventory[1]["count"] == 2
    merged = equipment.merge_inventory(inventory)
    assert [(entry["id"], entry["count"]) for entry in merged] == [("iron_cuirass", 4), ("common_shirt", 2)]


@pytest.mark.parametrize("item_type,name", list(enumerate(equipment.CLOTHING_TYPES)))
def test_every_clothing_type_has_its_slot(item_type, name):
    assert equipment.CLOTHING_TYPES[item_type] == name
    assert equipment.CLOTHING_SLOTS[item_type]


@pytest.mark.parametrize("item_type,name", list(enumerate(equipment.ARMOR_TYPES)))
def test_every_armor_type_has_its_slot(item_type, name):
    assert equipment.ARMOR_TYPES[item_type] == name
    assert equipment.ARMOR_SLOTS[item_type]


def test_a_ring_goes_to_the_left_hand_first_and_to_the_right_one_after():
    items = record_items([clot("ring", 8, 10)])
    slots = equipment.auto_equip([{"id": "ring", "count": 1}], items)
    assert list(slots) == [equipment.SLOT_LEFT_RING]


def test_the_dearer_of_two_clothing_wins_the_slot_and_the_cheaper_does_not():
    items = record_items([clot("cheap_shirt", 2, 4), clot("fine_shirt", 2, 40)])
    assert equipment.auto_equip([{"id": "cheap_shirt", "count": 1},
                                 {"id": "fine_shirt", "count": 1}], items)["Shirt"]["id"] == "fine_shirt"
    assert equipment.auto_equip([{"id": "fine_shirt", "count": 1},
                                 {"id": "cheap_shirt", "count": 1}], items)["Shirt"]["id"] == "fine_shirt"


def test_armour_takes_the_slot_from_clothing_and_clothing_never_takes_it_back():
    items = record_items([clot("shirt", 2, 400), armo("cuirass", 1, 5, 10)])
    assert equipment.auto_equip([{"id": "shirt", "count": 1}, {"id": "cuirass", "count": 1}],
                                items)["Cuirass"]["id"] == "cuirass"
    assert equipment.auto_equip([{"id": "cuirass", "count": 1}, {"id": "shirt", "count": 1}],
                                items)["Cuirass"]["id"] == "cuirass"


def test_two_armour_of_the_same_type_keep_the_better_rating_whatever_the_order():
    items = record_items([armo("iron", 1, 20, 5), armo("chitin", 1, 45, 10)])
    for order in (("iron", "chitin"), ("chitin", "iron")):
        slots = equipment.auto_equip([{"id": name, "count": 1} for name in order], items)
        assert slots["Cuirass"]["id"] == "chitin"


def test_the_slot_keeps_the_armour_of_the_lower_type_number():
    """A bracer (type 9) and a gauntlet (type 6) want the same slot: the gauntlet wins both ways."""
    items = record_items([armo("bracer", 9, 8, 20), armo("gauntlet", 6, 15, 5)])
    for order in (("bracer", "gauntlet"), ("gauntlet", "bracer")):
        slots = equipment.auto_equip([{"id": name, "count": 1} for name in order], items)
        assert slots["LeftGauntlet"]["id"] == "gauntlet"


def test_an_armour_of_no_rating_stays_in_the_bag():
    items = record_items([armo("painted_leather", 1, 1, 0)])
    assert equipment.auto_equip([{"id": "painted_leather", "count": 1}], items) == {}


def test_three_rings_fill_both_hands_and_the_third_takes_the_cheaper_of_the_two():
    items = record_items([clot("ring_a", 8, 100), clot("ring_b", 8, 50), clot("ring_c", 8, 200)])
    slots = equipment.auto_equip([{"id": name, "count": 1} for name in ("ring_a", "ring_b", "ring_c")], items)
    assert slots["LeftRing"]["id"] == "ring_a" and slots["RightRing"]["id"] == "ring_c"


def test_the_third_ring_does_not_move_the_left_one_while_the_right_hand_is_free():
    items = record_items([clot("ring_a", 8, 10), clot("ring_b", 8, 20), clot("ring_c", 8, 30)])
    slots = equipment.auto_equip([{"id": "ring_a", "count": 1}, {"id": "ring_b", "count": 1}], items)
    assert slots["LeftRing"]["id"] == "ring_a" and slots["RightRing"]["id"] == "ring_b"
    # A third ring: both hands are full, and of the two worn only the cheaper gives way.
    items["ring_d"] = equipment.parse_clothing(clot("ring_d", 8, 25))
    slots = equipment.auto_equip([{"id": name, "count": 1} for name in ("ring_a", "ring_b", "ring_d")], items)
    assert slots["LeftRing"]["id"] == "ring_d" and slots["RightRing"]["id"] == "ring_b"


def test_a_shield_is_worn_in_the_left_hand_and_a_weapon_is_left_alone():
    items = record_items([armo("shield", 8, 18, 9, [("Shield", "shield_chitin")], health=350)])
    slots = equipment.auto_equip([{"id": "shield", "count": 1}], items)
    assert list(slots) == [equipment.SLOT_CARRIED_LEFT]
    # An id that is not a CLOT or ARMO record, and one the files do not have, are not worn.
    assert equipment.auto_equip([{"id": "iron_longsword", "count": 1}, {"id": "no_such_item", "count": 1}],
                                items) == {}


def test_the_hook_of_can_be_equipped_keeps_an_armour_the_npc_has_no_skill_for():
    items = record_items([armo("chitin", 1, 45, 10), clot("shirt", 2, 4)])
    slots = equipment.auto_equip([{"id": "chitin", "count": 1}, {"id": "shirt", "count": 1}], items,
                                 can_be_equipped=lambda item: item["kind"] != "armor")
    assert list(slots) == ["Shirt"]


def test_a_bare_npc_takes_the_skin_of_its_race_everywhere():
    records, by_id = body_records(skin_records())
    result = equipment.update_parts({"id": "someone", "race": "Dark Elf", "head": "de_m_head",
                                     "hair": "de_m_hair"}, {}, by_id, records)
    parts = parts_of(result)
    assert [part["type"] for part in result["parts"]] == [name for name in equipment.PART_TYPES
                                                          if name in parts]
    assert all(part["priority"] == 1 for part in result["parts"])
    assert parts["Cuirass"]["body"] == "de_m_cu" and parts["Cuirass"]["source"] == "skin"
    assert parts["Head"]["source"] == "head" and parts["Hair"]["source"] == "hair"
    assert "Tail" not in parts and "Weapon" not in parts and "Shield" not in parts
    assert parts["RFoot"]["model"] == "meshes/de_m_fo.nif"
    assert parts["RFoot"]["bone"] == "Right Foot" and parts["RFoot"]["filter"] == "Right Foot"


def test_a_woman_takes_the_female_skin_where_the_race_has_it_and_the_male_one_elsewhere():
    records, by_id = body_records(skin_records())
    parts = parts_of(equipment.update_parts({"id": "woman", "race": "Dark Elf", "female": True,
                                             "head": "de_m_head", "hair": "de_m_hair"}, {}, by_id, records))
    assert parts["Cuirass"]["body"] == "de_f_cu"
    assert parts["Neck"]["body"] == "de_m_ne"


def test_a_shirt_replaces_the_skin_it_names_at_priority_two():
    parts_body = worn_bodies(("Cuirass", "c_shirt_cu"), ("RWrist", "c_shirt_wr"), ("RUpperarm", "c_shirt_ua"))
    records, by_id = body_records(skin_records() + parts_body)
    items = record_items([clot("shirt", 2, 10, [("Cuirass", "c_shirt_cu"), ("RWrist", "c_shirt_wr"),
                                                ("RUpperarm", "c_shirt_ua")])])
    parts = parts_of(equipment.update_parts(
        {"id": "someone", "race": "Dark Elf", "head": "de_m_head", "hair": "de_m_hair"},
        {"Shirt": {"id": "shirt", "count": 1, "item": items["shirt"]}}, by_id, records))
    assert parts["Cuirass"]["priority"] == 2 and parts["Cuirass"]["item"] == "shirt"
    assert parts["Cuirass"]["body"] == "c_shirt_cu" and parts["Cuirass"]["group"] == "Shirt"
    assert parts["RWrist"]["priority"] == 2
    assert parts["Neck"]["priority"] == 1 and parts["Neck"]["source"] == "skin"


def test_a_robe_hides_the_parts_it_reserves_and_the_shirt_under_it_keeps_only_its_wrists():
    parts_body = worn_bodies(("Cuirass", "c_robe_cu"), ("Cuirass", "c_shirt_cu"), ("RWrist", "c_shirt_wr"),
                             ("RForearm", "c_shirt_fa"), ("RUpperarm", "c_shirt_ua"))
    records, by_id = body_records(skin_records() + parts_body)
    items = record_items([clot("robe", 4, 20, [("Cuirass", "c_robe_cu"), ("RAnkle", "")]),
                          clot("shirt", 2, 10, [("Cuirass", "c_shirt_cu"), ("RWrist", "c_shirt_wr"),
                                                ("RForearm", "c_shirt_fa"), ("RUpperarm", "c_shirt_ua")])])
    equipped = {"Robe": {"id": "robe", "count": 1, "item": items["robe"]},
                "Shirt": {"id": "shirt", "count": 1, "item": items["shirt"]}}
    parts = parts_of(equipment.update_parts({"id": "someone", "race": "Dark Elf", "head": "de_m_head",
                                             "hair": "de_m_hair"}, equipped, by_id, records))
    assert parts["Cuirass"]["priority"] == 24 and parts["Cuirass"]["body"] == "c_robe_cu"
    # The robe reserves these eleven parts for itself: nothing else, and no skin, shows there. The cuirass is
    # the one of them the robe draws with a model of its own.
    for name in equipment.ROBE_RESERVED:
        if name == "Cuirass":
            continue
        assert parts[name]["reserved"] and parts[name]["priority"] == 24
    assert parts["RWrist"]["body"] == "c_shirt_wr" and parts["RWrist"]["priority"] == 2
    assert parts["RFoot"]["priority"] == 1 and parts["RFoot"]["source"] == "skin"


def test_a_skirt_reserves_the_groin_and_the_legs_at_its_own_priority():
    parts_body = worn_bodies(("Skirt", "c_skirt"), ("Groin", "c_pants_gr"), ("RKnee", "c_pants_kn"))
    records, by_id = body_records(skin_records() + parts_body)
    items = record_items([clot("skirt", 7, 5, [("Skirt", "c_skirt")]),
                          clot("pants", 0, 6, [("Groin", "c_pants_gr"), ("RKnee", "c_pants_kn")])])
    equipped = {"Skirt": {"id": "skirt", "count": 1, "item": items["skirt"]},
                "Pants": {"id": "pants", "count": 1, "item": items["pants"]}}
    parts = parts_of(equipment.update_parts({"id": "someone", "race": "Dark Elf", "head": "de_m_head",
                                             "hair": "de_m_hair"}, equipped, by_id, records))
    assert parts["Skirt"]["body"] == "c_skirt" and parts["Skirt"]["priority"] == 8
    assert parts["Groin"]["reserved"] and parts["RLeg"]["reserved"] and parts["LLeg"]["reserved"]
    assert parts["RKnee"]["body"] == "c_pants_kn"


def test_armour_outranks_the_clothing_on_the_same_part_and_a_helmet_takes_the_head():
    parts_body = worn_bodies(("Cuirass", "c_shirt_cu"), ("Cuirass", "a_cu"))
    records, by_id = body_records(skin_records() + parts_body + [body("a_helmet", 0, kind=2)])
    items = record_items([clot("shirt", 2, 10, [("Cuirass", "c_shirt_cu")]),
                          armo("cuirass", 1, 45, 10, [("Cuirass", "a_cu")]),
                          armo("helmet", 0, 20, 7, [("Head", "a_helmet")])])
    equipped = {"Shirt": {"id": "shirt", "count": 1, "item": items["shirt"]},
                "Cuirass": {"id": "cuirass", "count": 1, "item": items["cuirass"]},
                "Helmet": {"id": "helmet", "count": 1, "item": items["helmet"]}}
    parts = parts_of(equipment.update_parts({"id": "someone", "race": "Dark Elf", "head": "de_m_head",
                                             "hair": "de_m_hair"}, equipped, by_id, records))
    assert parts["Cuirass"]["priority"] == 3 and parts["Cuirass"]["body"] == "a_cu"
    assert parts["Head"]["priority"] == 3 and parts["Head"]["body"] == "a_helmet"
    # A helmet takes the hair off: updateParts removes that part before the parts of the helmet.
    assert "Hair" not in parts


def test_a_part_reference_whose_body_record_is_missing_hides_the_part_and_warns():
    records, by_id = body_records(skin_records())
    items = record_items([clot("broken_shirt", 2, 90, [("Cuirass", "c_missing")])])
    result = equipment.update_parts({"id": "someone", "race": "Dark Elf", "head": "de_m_head",
                                     "hair": "de_m_hair"},
                                    {"Shirt": {"id": "broken_shirt", "count": 1, "item":
                                               items["broken_shirt"]}}, by_id, records)
    parts = parts_of(result)
    assert parts["Cuirass"]["reserved"] and parts["Cuirass"]["priority"] == 2
    assert result["missing"] == [{"item": "broken_shirt", "part": "Cuirass", "body": "c_missing"}]
    assert result["warnings"] == ["no body part c_missing for broken_shirt"]


def test_a_woman_takes_the_female_id_of_a_part_and_the_male_one_when_it_is_missing():
    parts_body = [body("c_female_cu", 3, kind=2, female=True), body("c_male_cu", 3, kind=2),
                  body("c_male_wr", 6, kind=2)]
    records, by_id = body_records(skin_records() + parts_body)
    items = record_items([clot("shirt", 2, 10, [("Cuirass", "c_male_cu", "c_female_cu"),
                                                ("RWrist", "c_male_wr", "c_female_wr")])])
    equipped = {"Shirt": {"id": "shirt", "count": 1, "item": items["shirt"]}}
    woman = parts_of(equipment.update_parts({"id": "woman", "race": "Dark Elf", "female": True,
                                             "head": "de_m_head", "hair": "de_m_hair"}, equipped,
                                            by_id, records))
    man = parts_of(equipment.update_parts({"id": "man", "race": "Dark Elf", "head": "de_m_head",
                                           "hair": "de_m_hair"}, equipped, by_id, records))
    assert woman["Cuirass"]["body"] == "c_female_cu" and woman["RWrist"]["body"] == "c_male_wr"
    assert man["Cuirass"]["body"] == "c_male_cu"


def test_a_light_fills_the_shield_bone_only_when_nothing_else_does():
    records, by_id = body_records(skin_records() + worn_bodies(("Shield", "a_shield")))
    npc_rec = {"id": "someone", "race": "Dark Elf", "head": "de_m_head", "hair": "de_m_hair"}
    light = {"id": "torch", "model": "x\\torch.nif"}
    parts = parts_of(equipment.update_parts(npc_rec, {}, by_id, records, carried_light=light))
    assert parts["Shield"]["model"] == "meshes/x/torch.nif" and parts["Shield"]["priority"] == 1
    items = record_items([armo("shield", 8, 18, 9, [("Shield", "a_shield")])])
    equipped = {"CarriedLeft": {"id": "shield", "count": 1, "item": items["shield"]}}
    parts = parts_of(equipment.update_parts(npc_rec, equipped, by_id, records, carried_light=light))
    assert parts["Shield"]["body"] == "a_shield" and parts["Shield"]["priority"] == 3


def test_npc_equipment_dresses_one_npc_with_both_rules_at_once():
    parts_body = worn_bodies(("Cuirass", "c_shirt_cu"), ("Cuirass", "c_cheap_cu"))
    records, by_id = body_records(skin_records() + parts_body)
    items = record_items([clot("shirt", 2, 10, [("Cuirass", "c_shirt_cu")]),
                          clot("cheap_shirt", 2, 4, [("Cuirass", "c_cheap_cu")]),
                          clot("ring", 8, 10), clot("amulet", 9, 30)])
    data = npc("fargoth", items=[(1, "cheap_shirt"), (1, "shirt"), (1, "ring"), (1, "amulet"),
                                 (5, "gold_001")])
    result = equipment.npc_equipment(actor_survey.parse_npc(data), equipment.parse_npc_inventory(data), items,
                                     by_id, records)
    assert [(entry["slot"], entry["id"]) for entry in result["equipped"]] == [("Amulet", "amulet"),
                                                                              ("LeftRing", "ring"),
                                                                              ("Shirt", "shirt")]
    parts = parts_of(result)
    assert parts["Cuirass"]["body"] == "c_shirt_cu" and parts["Cuirass"]["priority"] == 2
    assert parts["Neck"]["source"] == "skin"


def test_the_survey_counts_the_wearers_the_top_items_and_the_holes():
    records = {"npcs": {}, "bodies": {}, "races": {}, "items": {}, "inventories": {}}
    body_list = skin_records() + [body("a_cu", 3, kind=2), body("c_missing", 3, kind=2)]
    parsed_bodies = [bodies.body_record(data) for data in body_list]
    for rec in parsed_bodies:
        records["bodies"][rec["id"].lower()] = rec
    item_data = [clot("shirt", 2, 10, [("Cuirass", "a_cu")]),
                 clot("broken_shirt", 2, 90, [("Cuirass", "no_such_body")]),
                 clot("ring", 8, 10), armo("cuirass", 1, 45, 10, [("Cuirass", "a_cu")])]
    for data in item_data:
        parsed = (equipment.parse_clothing(data) if b"CTDT" in data else equipment.parse_armor(data))
        records["items"][parsed["id"].lower()] = parsed
    npc_data = [npc("wearer_one", items=[(1, "shirt"), (1, "ring")]),
                npc("wearer_two", items=[(1, "cuirass"), (1, "broken_shirt")]),
                npc("bare_one", items=[(1, "gold_001")])]
    for data in npc_data:
        rec = actor_survey.parse_npc(data)
        records["npcs"][rec["id"].lower()] = rec
        records["inventories"][rec["id"].lower()] = equipment.parse_npc_inventory(data)

    have = {"meshes/de_m_ne.nif", "meshes/de_m_cu.nif", "meshes/de_m_gr.nif", "meshes/de_m_ha.nif",
            "meshes/de_m_wr.nif", "meshes/de_m_fa.nif", "meshes/de_m_ua.nif", "meshes/de_m_fo.nif",
            "meshes/de_m_an.nif", "meshes/de_m_kn.nif", "meshes/de_m_ul.nif", "meshes/de_m_head.nif",
            "meshes/de_m_hair.nif", "meshes/a_cu.nif"}
    summary = equipment.survey(records, lambda path: path in have, example="wearer_one")
    assert summary["npcs"] == 3 and summary["wearers"] == 2 and summary["bare"] == 1
    assert summary["armor_wearers"] == 1 and summary["clothing_wearers"] == 2
    assert summary["equipped_total"] == 4 and summary["equipped_distinct"] == 4
    assert summary["top_items"][0] == ("ring", 1) or summary["top_items"][0][1] == 1
    assert summary["missing_body_total"] == 1 and summary["missing_body"][0] == ("no_such_body", 1)
    assert summary["unresolved"] == [("gold_001", 1)]
    assert summary["example"]["id"] == "wearer_one"
    assert [entry["slot"] for entry in summary["example"]["equipped"]] == ["LeftRing", "Shirt"]
    lines = equipment.report_lines(summary)
    assert lines[0] == "# Clothes and armour of the NPCs"
    assert any(line.startswith("| Shirt |") for line in lines)
    assert any("no_such_body" in line for line in lines)


def test_the_part_types_are_the_part_reference_types_of_loadarmo_hpp():
    assert equipment.PART_TYPES[:4] == ["Head", "Hair", "Neck", "Cuirass"]
    assert equipment.PART_TYPES[25:] == ["Weapon", "Tail"]
    assert len(equipment.PART_TYPES) == 27
    assert equipment.SLOT_ORDER[:2] == [equipment.SLOT_ROBE, equipment.SLOT_SKIRT]
    assert equipment.SLOT_PRIORITY_BASE[equipment.SLOT_ROBE] == 11
    assert equipment.SLOT_PRIORITY_BASE[equipment.SLOT_SKIRT] == 3


# The survey over the real Morrowind.esm: the numbers of the report in
# runtime/cache/reports/equipment_survey.md.
@pytest.fixture(scope="module")
def morrowind(data_dir):
    records = equipment.load_records([data_dir / "Morrowind.esm"])
    files = datafiles.DataFiles(data_dir)
    summary = equipment.survey(records, lambda path: files.read(path.replace("/", "\\")) is not None)
    return summary


@pytest.mark.data
def test_morrowind_every_worn_item_names_a_body_record_the_file_has(morrowind):
    assert morrowind["npcs"] == 2675
    assert morrowind["clothing"] == 510 and morrowind["armor"] == 280
    assert morrowind["missing_body_total"] == 0
    assert morrowind["missing_models_total"] == 0


@pytest.mark.data
def test_morrowind_almost_every_npc_wears_something(morrowind):
    assert morrowind["wearers"] == 2655 and morrowind["bare"] == 20
    assert morrowind["armor_wearers"] == 1350 and morrowind["clothing_wearers"] == 2536
    assert morrowind["shield_wearers"] == 304
    assert morrowind["equipped_total"] == 12145 and morrowind["equipped_distinct"] == 512
    assert morrowind["top_items"][0] == ("common_pants_02", 337)
    assert dict(morrowind["slots"])["Boots"] == 2267 and dict(morrowind["slots"])["RightRing"] == 28
    # A ring, an amulet and a belt are worn but draw nothing: they name no part at all.
    assert dict(morrowind["no_part_by_type"]) == {"clothing Belt": 367, "clothing Ring": 320,
                                                  "clothing Amulet": 259}
    # The leveled item lists of the inventories are rolled before the loop of autoEquipArmor: 1493 lines of
    # 950 NPCs name one of the 227 lists - the 35 more that the rule of containerstore.cpp gained are the
    # lines of a negative count - and those lines are 17219 rolls of the rule.
    assert morrowind["leveled_entries"] == 1493 and morrowind["unresolved_total"] == 931
    assert morrowind["leveled_lists"] == 227 and morrowind["leveled_npcs"] == 950
    assert morrowind["leveled_rolls"] == 17219
    assert morrowind["leveled_picks"] == {"item": 10593, "none": 6626, "fail": 0}
    assert dict(morrowind["leveled_whys"]) == {"chance_none": 6497, "no_entry_for_level": 129}
    assert morrowind["leveled_nested"] == 99


@pytest.mark.data
def test_morrowind_the_leveled_lists_dress_three_more_npcs(morrowind):
    """The same rule with the LEVI lines rolled into items (leveled.py, runtime step 19).

    Only three NPCs of the file were bare without their lists - the rest already wore the CLOT and ARMO
    records of their inventory - but 127 more items are worn, and 82 of the worn items came out of a list.
    """
    assert morrowind["wearers_plain"] == 2652 and morrowind["bare_plain"] == 23
    assert morrowind["new_wearers"] == 3
    assert morrowind["equipped_total_plain"] == 12018
    assert morrowind["equipped_total"] - morrowind["equipped_total_plain"] == 127
    assert morrowind["leveled_worn_total"] == 82
    # The lists of the example NPC are gold with Each: nine rolls, some of them naming nothing.
    rolls = morrowind["example"]["leveled"]
    assert [roll["list"] for roll in rolls] == ["random gold"] * 9
    assert {roll["kind"] for roll in rolls} == {"item", "none"}


@pytest.mark.data
def test_morrowind_fargoth_wears_a_shirt_pants_shoes_and_a_ring(morrowind):
    example = morrowind["example"]
    assert example["id"] == "fargoth" and example["race"] == "Wood Elf" and not example["female"]
    assert [entry["slot"] for entry in example["equipped"]] == ["Boots", "LeftRing", "Pants", "Shirt"]
    parts = {part["type"]: part for part in example["parts"]}
    assert parts["Cuirass"]["item"] == "common_shirt_04" and parts["Cuirass"]["priority"] == 2
    assert parts["Cuirass"]["body"] == "c_m_shirt_c_commonl04"
    assert parts["RLeg"]["item"] == "common_pants_04" and parts["RLeg"]["priority"] == 2
    assert parts["RFoot"]["item"] == "common_shoes_04"
    assert parts["Head"]["body"] == "b_n_wood elf_m_head_02" and parts["Head"]["source"] == "head"
    assert parts["Neck"]["source"] == "skin" and parts["Neck"]["priority"] == 1
    # A Wood Elf has no tail, and nothing of his is reserved: every part of him is drawn.
    assert "Tail" not in parts
    assert not [part for part in example["parts"] if part["reserved"]]
    assert len(example["parts"]) == 21
