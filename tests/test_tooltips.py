"""The tooltip of one reference and its base record (tools/tes3tool/tooltips.py).

The text is the answer of the class of OpenMW 0.48 named in the module docstring of tooltips.py:
mwclass_misc.cpp, mwclass_weapon.cpp, mwclass_armor.cpp, mwclass_clothing.cpp, mwclass_book.cpp,
mwclass_ingredient.cpp, mwclass_potion.cpp, mwclass_light.cpp, mwclass_apparatus.cpp,
mwclass_lockpick.cpp, mwclass_probe.cpp, mwclass_repair.cpp, mwclass_container.cpp, mwclass_door.cpp,
mwclass_activator.cpp, mwclass_npc.cpp, mwclass_creature.cpp and mwclass_static.cpp, with the helpers of
tooltips.cpp and the weapon type table of weapontype.hpp. The records themselves are read by the readers of
items.py and equipment.py; the reference side is items.parse_cell_references (cellref.cpp).
"""

import struct

import items as items_mod
import pytest
import tooltips


def sub(kind, payload):
    return kind.encode("ascii") + struct.pack("<I", len(payload)) + payload


def text(value):
    return value.encode("latin-1") + b"\x00"


# The GMST strings of Morrowind.esm a tooltip uses, read from the file and written out here so the synthetic
# tests need no Data Files.
GMST = {
    "sWeight": "Weight", "sValue": "Value", "sCondition": "Condition", "sArmorRating": "Armor Rating",
    "sLockLevel": "Lock Level", "sUnlocked": "Unlocked", "sTrapped": "Trapped", "sUses": "Uses",
    "sQuality": "Quality", "sType": "Type:", "sOneHanded": "One Handed", "sTwoHanded": "Two Handed",
    "sChop": "Chop", "sSlash": "Slash", "sThrust": "Thrust", "sAttack": "Attack", "sRange": "Range",
    "sfeet": "ft", "sAttributeSpeed": "Speed", "sDuration": "Duration", "sLight": "Light",
    "sMedium": "Medium", "sHeavy": "Heavy", "sTo": "to", "sSkillAxe": "Axe",
    "sSkillShortblade": "Short Blade", "sSkillMarksman": "Marksman", "sSkillLongblade": "Long Blade",
    "sItemCastOnce": "Cast Once", "sItemCastWhenStrikes": "Cast When Strikes",
    "sItemCastWhenUsed": "Cast When Used", "sItemCastConstant": "Constant Effect",
    "iBaseArmorSkill": 30, "fCombatDistance": 128.0, "sWerewolfPopup": "Werewolf",
    "iHelmWeight": 5, "iCuirassWeight": 30, "iPauldronWeight": 10, "iGreavesWeight": 15,
    "iBootsWeight": 20, "iGauntletWeight": 5, "iShieldWeight": 15, "fLightMaxMod": 0.6, "fMedMaxMod": 0.9,
}


@pytest.fixture()
def gmsts():
    return tooltips.gmst_map(GMST)


def ref(**overrides):
    """A cell reference with the defaults of items.parse_cell_references."""
    base = {"refnum": 1, "base_id": "", "pos": [0.0, 0.0, 0.0], "rot": [0.0, 0.0, 0.0], "scale": 1.0,
            "owner": "", "global_variable": "", "soul": "", "faction": "", "faction_rank": 0,
            "charge": None, "enchant_charge": None, "gold_value": 0, "teleport": False, "door_dest": None,
            "dest_cell": "", "lock_level": 0, "key": "", "trap": "", "reference_blocked": -1,
            "deleted": False}
    base.update(overrides)
    return base


# --------------------------------------------------------------------------- the helpers of tooltips.cpp


def test_to_string_writes_a_whole_float_without_a_dot_and_a_fraction_with_three_digits():
    """ToolTips::toString sets std::setprecision(3) only when the value is not a whole number."""
    assert tooltips.to_string(12.0) == "12"
    assert tooltips.to_string(2.5) == "2.5"
    assert tooltips.to_string(0.25) == "0.25"
    assert tooltips.to_string(1.0 / 3.0) == "0.333"
    assert tooltips.to_string(-7) == "-7"


def test_the_string_helpers_hide_their_line_when_the_value_is_the_empty_one():
    """getWeightString, getValueString, getPercentString, getMiscString and getCountString."""
    assert tooltips.get_weight_string(0.0, "#{sWeight}") == ""
    assert tooltips.get_weight_string(2.5, "#{sWeight}") == "\n#{sWeight}: 2.5"
    assert tooltips.get_value_string(0, "#{sValue}") == ""
    assert tooltips.get_value_string(14, "#{sValue}") == "\n#{sValue}: 14"
    assert tooltips.get_percent_string(1.35, "#{sAttributeSpeed}") == "\n#{sAttributeSpeed}: 135%"
    assert tooltips.get_misc_string("", "Script") == ""
    assert tooltips.get_misc_string("CharGenFatigueBarrel", "Script") == "\nScript: CharGenFatigueBarrel"
    assert tooltips.get_count_string(1) == ""
    assert tooltips.get_count_string(0) == " (0)"
    assert tooltips.get_count_string(25) == " (25)"


def test_get_duration_string_shows_at_most_two_units():
    """ToolTips::getDurationString: the two biggest units, and "0 s" under a second."""
    assert tooltips.get_duration_string(0.5, "\n#{sDuration}") == "\n#{sDuration}: 0 s"
    assert tooltips.get_duration_string(30, "\n#{sDuration}") == "\n#{sDuration}: 30 s "
    assert tooltips.get_duration_string(3600, "\n#{sDuration}") == "\n#{sDuration}: 1 h "
    assert tooltips.get_duration_string(90061, "\n#{sDuration}") == "\n#{sDuration}: 1 d 1 h "
    assert tooltips.get_duration_string(3661, "\n#{sDuration}") == "\n#{sDuration}: 1 h 1 min 1 s "


def test_resolve_replaces_a_gmst_token_case_insensitively(gmsts):
    """MyGUI::setCaptionWithReplacing and the case-insensitive id of the OpenMW store."""
    assert tooltips.resolve("\n#{sWeight}: 1", gmsts) == "\nWeight: 1"
    assert tooltips.resolve("#{IBASEARMORSKILL}", gmsts) == "30"
    assert tooltips.resolve("#{sNotASetting}", gmsts) == "#{sNotASetting}"
    assert tooltips.missing_gmsts("#{sNotASetting} #{sWeight}", gmsts) == ["sNotASetting"]


# --------------------------------------------------------------------------- misc, gold and soul gems


def misc_record(name="Ramsaybe Bar Home Key", weight=0.0, value=100, is_key=1, rec_id="key_ramsaybe"):
    data = (sub("NAME", text(rec_id)) + sub("FNAM", text(name))
            + sub("MCDT", struct.pack("<fii", weight, value, is_key)) + sub("SCRI", text("MyScript")))
    return items_mod.parse_misc(data)


def test_a_misc_item_shows_its_name_its_weight_and_its_value(gmsts):
    record = misc_record(name="Bottle", weight=1.0, value=1, is_key=0, rec_id="misc_com_bottle_11")
    info = tooltips.tool_tip_info(record, gmsts=gmsts)
    assert info["lines"] == ["Bottle", "Weight: 1", "Value: 1"]


def test_a_key_shows_no_value_and_a_stack_shows_its_count(gmsts):
    """misc.cpp: "if (!gold && !ref->mBase->mData.mIsKey)" is the only guard on the value line."""
    info = tooltips.tool_tip_info(misc_record(), count=3, gmsts=gmsts)
    assert info["lines"] == ["Ramsaybe Bar Home Key (3)"]


def test_gold_multiplies_its_count_by_its_value_and_shows_it_even_for_one(gmsts):
    """Miscellaneous::isGold and "gold displays its count also if it's 1"."""
    record = misc_record(name="Gold", weight=0.0, value=100, is_key=0, rec_id="Gold_100")
    reference = ref(base_id="Gold_100", gold_value=100)
    info = tooltips.tool_tip_info(record, reference, records={record["id"]: record}, gmsts=gmsts)
    assert info["lines"] == ["Gold (100)"]
    assert info["gold"] is True


def test_a_soul_gem_multiplies_its_value_by_the_soul_of_its_creature(gmsts):
    """misc.cpp: "value *= soul" with the mSoul of the CREA record of the soul of the reference."""
    record = misc_record(name="Grand Soul Gem", weight=0.0, value=50, is_key=0, rec_id="Misc_Soul_Grand")
    creature = {"record": "CREA", "id": "guar", "name": "Guar", "soul": 50}
    reference = ref(base_id="misc_soul_grand", soul="guar")
    info = tooltips.tool_tip_info(record, reference, records={creature["id"]: creature}, gmsts=gmsts)
    assert info["lines"] == ["Grand Soul Gem (Guar)", "Value: 2500"]
    assert info["caption"] == "Grand Soul Gem (Guar)"


# --------------------------------------------------------------------------- weapons


def weapon_record(name="Iron Shardaxe", item_type=8, weight=30.0, value=100, health=1200, speed=1.0,
                  reach=1.0, damage=(1, 32, 1, 24, 1, 3), rec_id="iron shardaxe", enchant=""):
    wpdt = struct.pack("<fihhffHBBBBBBi", weight, value, item_type, health, speed, reach, 60, *damage, 0)
    data = sub("NAME", text(rec_id)) + sub("FNAM", text(name)) + sub("WPDT", wpdt)
    if enchant:
        data += sub("ENAM", text(enchant))
    return items_mod.parse_weapon(data)


def test_a_two_handed_axe_shows_its_type_the_three_damage_lines_and_its_condition(gmsts):
    info = tooltips.tool_tip_info(weapon_record(), gmsts=gmsts)
    assert info["lines"] == ["Iron Shardaxe", "Type: Axe, Two Handed", "Chop: 1 - 32", "Slash: 1 - 24",
                             "Thrust: 1 - 3", "Condition: 1200/1200", "Weight: 30", "Value: 100"]


def test_the_condition_of_a_weapon_is_the_charge_of_the_reference(gmsts):
    """Class::getItemHealth: "if (ptr.getCellRef().getCharge() == -1) max else charge"."""
    info = tooltips.tool_tip_info(weapon_record(), ref(charge=300), gmsts=gmsts)
    assert "Condition: 300/1200" in info["lines"]


def test_an_arrow_shows_no_damage_until_the_projectile_setting_is_on(gmsts):
    """weapon.cpp: the type and damage block is guarded by "!= Ammo || show projectile damage"."""
    arrow = weapon_record(name="Iron Arrow", item_type=12, weight=0.1, value=1, health=0,
                          damage=(1, 2, 0, 0, 0, 0), rec_id="iron arrow")
    assert tooltips.tool_tip_info(arrow, gmsts=gmsts)["lines"] == ["Iron Arrow", "Weight: 0.1", "Value: 1"]
    info = tooltips.tool_tip_info(arrow, gmsts=gmsts,
                                  settings=tooltips.settings_with(show_projectile_damage=True))
    assert info["lines"] == ["Iron Arrow", "Type: Marksman", "Attack: 1 - 2", "Weight: 0.1", "Value: 1"]


def test_a_thrown_weapon_shows_double_chop_as_its_attack(gmsts):
    """weapon.cpp: "Thrown weapons have 2x real damage applied as they're both the weapon and the ammo"."""
    dagger = weapon_record(name="Iron Dagger", item_type=11, weight=1.0, value=8, health=0,
                           damage=(4, 6, 0, 0, 0, 0), rec_id="iron dagger")
    info = tooltips.tool_tip_info(dagger, gmsts=gmsts)
    assert info["lines"] == ["Iron Dagger", "Type: Marksman", "Attack: 8 - 12", "Weight: 1", "Value: 8"]


def test_reach_and_speed_only_come_with_the_melee_info_setting(gmsts):
    """The "show melee info" block: fCombatDistance * mReach over UnitsPerFoot, then the speed per cent."""
    info = tooltips.tool_tip_info(weapon_record(reach=1.0, speed=1.35), gmsts=gmsts,
                                  settings=tooltips.settings_with(show_melee_info=True))
    assert "Range: 8 ft" in info["lines"]
    assert "Speed: 135%" in info["lines"]


def test_an_enchanted_weapon_names_its_type_and_its_charge_bar(gmsts):
    """createToolTip appends the ENCH type after the text; the bar is not a text line."""
    enchant = {"record": "ENCH", "id": "shard_en", "type": 2, "type_name": "WhenUsed", "charge": 120}
    record = weapon_record(enchant="shard_en")
    info = tooltips.tool_tip_info(record, ref(enchant_charge=40),
                                  records={enchant["id"]: enchant}, gmsts=gmsts)
    assert info["lines"][-1] == "Cast When Used"
    assert info["charge"] == {"label": "Charge:", "value": 40, "max": 120}


# --------------------------------------------------------------------------- armor and clothing


def armor_record(name="Imperial Newtscale Cuirass", item_type=1, weight=9.0, value=100, health=300,
                 armor=10, rec_id="newtscale_cuirass", enchant=""):
    aodt = struct.pack("<Ifiiii", item_type, weight, value, health, 0, armor)
    data = sub("NAME", text(rec_id)) + sub("FNAM", text(name)) + sub("AODT", aodt)
    if enchant:
        data += sub("ENAM", text(enchant))
    return items_mod.parse_armor(data)


def test_armor_shows_its_rating_its_condition_and_its_weight_with_the_type(gmsts):
    info = tooltips.tool_tip_info(armor_record(), gmsts=gmsts)
    assert info["lines"] == ["Imperial Newtscale Cuirass", "Armor Rating: 10", "Condition: 300/300",
                             "Weight: 9 (Light)", "Value: 100"]


def test_the_armor_rating_is_scaled_by_the_skill_of_the_armour_type(gmsts):
    """Armor::getEffectiveArmorRating: mArmor * skill / iBaseArmorSkill, cut to an int."""
    record = armor_record(item_type=3, name="Iron Cuirass", weight=20.0, armor=18)
    info = tooltips.tool_tip_info(record, actor_skills={"HeavyArmor": 40}, gmsts=gmsts)
    assert info["armor_rating"] == 24
    assert "Armor Rating: 24" in info["lines"]


def test_weightless_armor_shows_no_weight_line_at_all(gmsts):
    """armor.cpp builds the weight line only when typeText is not empty, and typeText needs a weight."""
    record = armor_record(name="Amulet of Waterbreathing", weight=0.0, armor=0)
    info = tooltips.tool_tip_info(record, gmsts=gmsts)
    assert info["lines"] == ["Amulet of Waterbreathing", "Armor Rating: 0", "Condition: 300/300",
                             "Value: 100"]


def test_clothing_shows_only_weight_and_value(gmsts):
    data = (sub("NAME", text("ring_keley")) + sub("FNAM", text("Engraved Ring of Healing"))
            + sub("CTDT", struct.pack("<IfHH", 26, 0.0, 100, 0)))
    record = items_mod.parse_clothing(data)
    info = tooltips.tool_tip_info(record, gmsts=gmsts)
    assert info["lines"] == ["Engraved Ring of Healing", "Value: 100"]


# --------------------------------------------------------------------------- books, potions, ingredients


def test_a_book_shows_weight_and_value_and_its_enchantment_without_a_remaining_charge(gmsts):
    data = (sub("NAME", text("chargen statssheet")) + sub("FNAM", text("Release Identification"))
            + sub("BKDT", struct.pack("<fiiii", 1.0, 1, 0, -1, 0)) + sub("ENAM", text("shield_en")))
    record = items_mod.parse_book(data)
    enchant = {"record": "ENCH", "id": "shield_en", "type": 3, "type_name": "ConstantEffect", "charge": 0}
    info = tooltips.tool_tip_info(record, records={enchant["id"]: enchant}, gmsts=gmsts)
    assert info["lines"] == ["Release Identification", "Weight: 1", "Value: 1", "Constant Effect"]
    assert info["remaining_enchant_charge"] is None


def test_a_potion_shows_its_weight_even_when_it_is_zero(gmsts):
    """potion.cpp writes the weight line itself, without the getWeightString guard."""
    effects = [struct.pack("<hbbiiiii", 79, -1, -1, 0, 0, 1, 1, 5)]
    data = (sub("NAME", text("potion_cyro_brandy_01")) + sub("FNAM", text("Cyrodiilic Brandy"))
            + sub("ALDT", struct.pack("<fii", 0.0, 100, 0)) + sub("ENAM", effects[0]))
    record = items_mod.parse_potion(data)
    info = tooltips.tool_tip_info(record, gmsts=gmsts)
    assert info["lines"] == ["Cyrodiilic Brandy", "Weight: 0", "Value: 100"]
    assert info["is_potion"] is True and info["effect_ids"] == [79]


def test_an_ingredient_reports_its_effects_by_id_and_drops_the_empty_slots(gmsts):
    """ingredient.cpp skips "mEffectID[i] < 0"; loadingr.cpp fixes the skills and attributes."""
    irdt = struct.pack("<f" + "i" * 13, 2.0, 2, 77, 45, -1, -1, 1, -1, -1, -1, 8, -1, -1, -1)
    data = sub("NAME", text("food_kwama_egg_02")) + sub("FNAM", text("Large Kwama Egg")) + sub("IRDT", irdt)
    record = items_mod.parse_ingredient(data)
    info = tooltips.tool_tip_info(record, gmsts=gmsts)
    assert info["lines"] == ["Large Kwama Egg", "Weight: 2", "Value: 2"]
    assert info["effect_ids"] == [77, 45]
    assert info["is_ingredient"] is True


# --------------------------------------------------------------------------- lights and the three tools


def light_record(name="Travel Lantern", weight=3.0, value=10, time=300, carry=True, rec_id="lantern"):
    flags = 0x002 if carry else 0x000
    lhdt = struct.pack("<fiii", weight, value, time, 64) + bytes([255, 200, 100, 0]) + struct.pack("<i", flags)
    data = sub("NAME", text(rec_id)) + sub("FNAM", text(name)) + sub("LHDT", lhdt)
    return items_mod.parse_light(data)


def test_a_carryable_light_shows_weight_and_value_and_only_its_duration_when_asked(gmsts):
    record = light_record()
    assert tooltips.tool_tip_info(record, gmsts=gmsts)["lines"] == ["Travel Lantern", "Weight: 3",
                                                                    "Value: 10"]
    info = tooltips.tool_tip_info(record, gmsts=gmsts,
                                  settings=tooltips.settings_with(show_effect_duration=True))
    assert info["lines"] == ["Travel Lantern", "Duration: 5 min ", "Weight: 3", "Value: 10"]


def test_a_lamp_without_the_carry_flag_has_no_tooltip_at_all(gmsts):
    """Light::hasToolTip is showsInInventory, which is false without ESM::Light::Carry."""
    record = light_record(name="", carry=False, rec_id="light_com_candle_07")
    info = tooltips.tool_tip_info(record, gmsts=gmsts)
    assert info["has_tool_tip"] is False and info["lines"] == []


def test_the_three_tools_show_their_remaining_uses_and_quality(gmsts):
    lockpick = items_mod.parse_lockpick(sub("NAME", text("pick_apprentice_01"))
                                        + sub("FNAM", text("Apprentice's Lockpick"))
                                        + sub("LKDT", struct.pack("<fifi", 0.25, 10, 1.0, 25)))
    assert tooltips.tool_tip_info(lockpick, gmsts=gmsts)["lines"] == ["Apprentice's Lockpick", "Uses: 25",
                                                                      "Quality: 1", "Weight: 0.25",
                                                                      "Value: 10"]
    repair = items_mod.parse_repair(sub("NAME", text("iron repair")) + sub("FNAM", text("Iron Repair"))
                                    + sub("RIDT", struct.pack("<fiif", 5.0, 10, 15, 8.0)))
    assert tooltips.tool_tip_info(repair, gmsts=gmsts)["lines"] == ["Iron Repair", "Uses: 15",
                                                                    "Quality: 8", "Weight: 5", "Value: 10"]
    assert tooltips.tool_tip_info(lockpick, ref(charge=3), gmsts=gmsts)["lines"][1] == "Uses: 3"


def test_an_apparatus_shows_its_quality_before_its_weight(gmsts):
    apparatus = items_mod.parse_apparatus(sub("NAME", text("apparatus_a_mortar_01"))
                                          + sub("FNAM", text("Apprentice's Mortar and Pestle"))
                                          + sub("AADT", struct.pack("<iffi", 0, 0.5, 5.0, 100)))
    assert tooltips.tool_tip_info(apparatus, gmsts=gmsts)["lines"] == ["Apprentice's Mortar and Pestle",
                                                                       "Quality: 0.5", "Weight: 5",
                                                                       "Value: 100"]


# --------------------------------------------------------------------------- containers, doors, activators


def container_record(name="", rec_id="chargen barrel fatigue", script=""):
    data = sub("NAME", text(rec_id))
    if name:
        data += sub("FNAM", text(name))
    data += sub("CNDT", struct.pack("<f", 25.0)) + sub("FLAG", struct.pack("<i", 0x8))
    if script:
        data += sub("SCRI", text(script))
    return items_mod.parse_container(data)


def test_a_container_without_a_name_is_labelled_by_its_id(gmsts):
    """Container::getName falls back to mId, so a nameless barrel is not silent."""
    info = tooltips.tool_tip_info(container_record(), gmsts=gmsts)
    assert info["lines"] == ["chargen barrel fatigue"]


def test_a_locked_container_shows_its_lock_level_and_an_unbreakable_one_shows_nothing(gmsts):
    record = container_record(name="Barrel")
    assert tooltips.tool_tip_info(record, ref(lock_level=50), gmsts=gmsts)["lines"] == ["Barrel",
                                                                                        "Lock Level: 50"]
    unbreakable = tooltips.tool_tip_info(record, ref(lock_level=tooltips.UNBREAKABLE_LOCK), gmsts=gmsts)
    assert unbreakable["lines"] == ["Barrel"]
    assert tooltips.tool_tip_info(record, ref(lock_level=-1), gmsts=gmsts)["lines"] == ["Barrel", "Unlocked"]


def test_a_trapped_container_shows_the_trap_that_openmw_0_48_prints(gmsts):
    """container.cpp: "if (ptr.getCellRef().getTrap() != \"\") text += \"\\n#{sTrapped}\""."""
    record = container_record(name="Chest")
    info = tooltips.tool_tip_info(record, ref(lock_level=20, trap="burst_of_flame_5"), gmsts=gmsts)
    assert info["lines"] == ["Chest", "Lock Level: 20", "Trapped"]
    quiet = tooltips.tool_tip_info(record, ref(lock_level=20, trap="burst_of_flame_5"), gmsts=gmsts,
                                   settings=tooltips.settings_with(show_trapped=False))
    assert quiet["lines"] == ["Chest", "Lock Level: 20"]


def door_record(name="Door", rec_id="chargen door hall"):
    return tooltips.parse_door(sub("NAME", text(rec_id)) + sub("FNAM", text(name)))


def test_a_teleporting_door_names_the_cell_it_leads_to(gmsts):
    reference = ref(teleport=True, dest_cell="Andrano Ancestral Tomb")
    assert tooltips.tool_tip_info(door_record(), reference, gmsts=gmsts)["lines"] == ["Door", "to",
                                                                                      "Andrano Ancestral Tomb"]


def test_an_exit_door_with_an_empty_destination_leaves_the_line_empty(gmsts):
    """Door::getDestination returns the DNAM of the reference, which an exit door leaves empty."""
    assert tooltips.tool_tip_info(door_record(name="Wooden Door"), ref(teleport=True),
                                  gmsts=gmsts)["text_resolved"] == "\nto\n"


def test_an_activator_without_a_name_has_no_label_and_a_named_one_has_only_its_name(gmsts):
    """Activator::hasToolTip is "!getName(ptr).empty()", and getName is the FNAM alone."""
    named = items_mod.parse_activator(sub("NAME", text("active_com_bed_05")) + sub("FNAM", text("Bed")))
    assert tooltips.tool_tip_info(named, gmsts=gmsts)["lines"] == ["Bed"]
    unnamed = items_mod.parse_activator(sub("NAME", text("chargen stuff room")))
    info = tooltips.tool_tip_info(unnamed, gmsts=gmsts)
    assert info["has_tool_tip"] is False and info["lines"] == []


# --------------------------------------------------------------------------- the actors and the statics


def test_an_npc_and_a_creature_are_labelled_by_their_name_or_their_id(gmsts):
    npc = tooltips.parse_actor(sub("NAME", text("fargoth")) + sub("FNAM", text("Fargoth"))
                               + sub("SCRI", text("CharGen_Fargoth")), "NPC_")
    assert tooltips.tool_tip_info(npc, gmsts=gmsts)["lines"] == ["Fargoth"]
    creature = tooltips.parse_actor(sub("NAME", text("guar")), "CREA")
    assert tooltips.tool_tip_info(creature, gmsts=gmsts)["lines"] == ["guar"]


def test_a_werewolf_is_called_by_the_gmst_string_instead_of_its_name(gmsts):
    """Npc::getName: "return store.find(\"sWerewolfPopup\")->mValue.getString()"."""
    npc = tooltips.parse_actor(sub("NAME", text("fargoth")) + sub("FNAM", text("Fargoth")), "NPC_")
    info = tooltips.tool_tip_info(npc, gmsts=gmsts, actor_state={"werewolf": True},
                                  settings=tooltips.settings_with(full_help=True))
    assert info["caption_resolved"] == "Werewolf (Fargoth)"


def test_a_static_has_no_tooltip(gmsts):
    """Static::hasToolTip of mwclass_static.cpp answers false and getName returns ""."""
    record = tooltips.parse_static(sub("NAME", text("in_nord_house_01")))
    info = tooltips.tool_tip_info(record, gmsts=gmsts)
    assert info["has_tool_tip"] is False and info["lines"] == []


# --------------------------------------------------------------------------- the full help block


def test_full_help_adds_the_owner_the_global_and_the_script_of_the_record(gmsts):
    """ToolTips::getCellRefString plus getMiscString(script, "Script"); the prefixes are plain English."""
    record = misc_record(name="Bottle", weight=1.0, value=1, is_key=0, rec_id="misc_com_bottle_11")
    record["script"] = "MyScript"
    reference = ref(base_id="misc_com_bottle_11", owner="Imperial Guard", global_variable="Daylight")
    info = tooltips.tool_tip_info(record, reference, gmsts=gmsts,
                                  settings=tooltips.settings_with(full_help=True))
    assert info["lines"] == ["Bottle", "Weight: 1", "Value: 1", "Owner: Imperial Guard",
                             "Global: Daylight", "Script: MyScript"]


# --------------------------------------------------------------------------- the reference of a cell


def test_describe_reference_reports_a_base_id_without_a_record_as_unknown(gmsts):
    row = tooltips.describe_reference(ref(base_id="no_such_thing"), {}, gmsts)
    assert row["has_tool_tip"] is False and row["reason"] == "no record for the base id"


def test_an_enchantment_record_is_named_by_its_name_subrecord(gmsts):
    """loadench.hpp reads the id with readHN: the original ESM files write it as NAME, not EDID."""
    endt = struct.pack("<iiii", 2, 6, 55, 0)
    enam = struct.pack("<hbbiiiii", 45, -1, -1, 0, 0, 5, 5, 5)
    record = tooltips.parse_enchantment(sub("NAME", text("swiftblade_en")) + sub("ENDT", endt)
                                        + sub("ENAM", enam))
    assert record["id"] == "swiftblade_en" and record["type_name"] == "WhenUsed"
    assert record["charge"] == 55 and record["effects"][0]["effect"] == 45


# --------------------------------------------------------------------------- the Seyda Neen data


@pytest.fixture(scope="module")
def result(data_dir):
    return tooltips.survey(data_dir, ("Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"))


def row_of(result, cell_key, refnum):
    for row in result["cells"][cell_key]["refs"]:
        if row["refnum"] == refnum:
            return row
    raise AssertionError(f"no reference 0x{refnum:x} in cell {cell_key}")


@pytest.mark.data
def test_the_survey_walks_the_seyda_neen_cells(result):
    """The thirteen interiors of the town and the nine grids of its island (items.seyda_neen_detail)."""
    assert len(result["cells"]) == 22
    assert result["counts"]["refs"] == 2959
    assert result["counts"]["with_tool_tip"] == 1070
    assert result["counts"]["without_tool_tip"] == 1889
    assert result["kinds"]["static"] == 1723 and result["kinds"]["container"] == 483
    assert result["gmst_count"] >= 1335
    # the merged record map of the three files, one entry per id
    assert result["record_counts"]["MISC"] == 585 and result["record_counts"]["ENCH"] == 795
    assert result["counts"]["locked"] == 24 and result["counts"]["enchanted"] == 3


@pytest.mark.data
def test_the_barrel_that_holds_fargoths_ring_is_labelled_barrel(result):
    """The one container of the load order whose NPCO line names ring_keley (items.py found it)."""
    row = row_of(result, "-2,-9", 0x2a333)
    assert row["base_id"] == "chargen barrel fatigue"
    assert row["lines"] == ["Barrel"]
    assert row["lock_level"] == 0 and row["key"] == ""


@pytest.mark.data
def test_the_census_office_door_is_locked_and_the_warehouse_door_is_not(result):
    row = row_of(result, "Seyda Neen, Census and Excise Office", 0x2a33c)
    assert row["base_id"] == "chargen door hall"
    assert row["lines"] == ["Door", "Lock Level: 100"]


@pytest.mark.data
def test_fargoth_himself_shows_only_his_name(result):
    row = row_of(result, "-2,-9", 0x1f7c4)
    assert row["record"] == "NPC_" and row["lines"] == ["Fargoth"]


@pytest.mark.data
def test_the_items_lying_around_seyda_neen_read_like_their_records(result):
    vase = row_of(result, "Seyda Neen, Census and Excise Office", 0x1d2ef)
    assert vase["lines"] == ["Vase", "Weight: 2.5", "Value: 14"]
    pick = row_of(result, "Seyda Neen, Census and Excise Office", 0x6ee8c)
    assert pick["lines"] == ["Apprentice's Lockpick", "Uses: 25", "Quality: 1", "Weight: 0.25", "Value: 10"]
    gold = row_of(result, "Seyda Neen, Census and Excise Warehouse", 0x4ea0c)
    assert gold["lines"] == ["Gold (100)"]
    axe = row_of(result, "-2,-10", 0x7557c)
    assert axe["lines"] == ["Iron Shardaxe", "Type: Axe, Two Handed", "Chop: 1 - 32", "Slash: 1 - 24",
                            "Thrust: 1 - 3", "Condition: 1200/1200", "Weight: 30", "Value: 100",
                            "Cast When Strikes"]
    assert axe["enchant"] == "shard_en" and axe["charge"]["max"] == 10


@pytest.mark.data
def test_the_statics_of_a_cell_and_an_unnamed_activator_have_no_label(result):
    cell = result["cells"]["Seyda Neen, Fargoth's House"]
    silent = [row for row in cell["refs"] if not row["has_tool_tip"]]
    assert [row["base_id"] for row in silent if row["record"] == "STAT"][:1] == ["in_nord_house_01"]
    assert all(row["lines"] == [] for row in silent)


@pytest.mark.data
def test_a_potion_and_an_ingredient_of_seyda_neen_list_their_effects_by_id(result):
    brandy = row_of(result, "Seyda Neen, Arrille's Tradehouse", 0x50f17)
    assert brandy["lines"] == ["Cyrodiilic Brandy", "Weight: 1", "Value: 100"]
    assert brandy["effect_ids"] == [79, 79]
    egg = row_of(result, "Seyda Neen, Census and Excise Office", 0x1d343)
    assert egg["lines"] == ["Large Kwama Egg", "Weight: 2", "Value: 2"]
    assert egg["effect_ids"] == [77, 45, 6, 80]
