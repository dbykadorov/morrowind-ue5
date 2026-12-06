"""The item, container and reference records of roadmap stage 3 (tools/tes3tool/items.py).

The record layout is the loader of OpenMW 0.48 named in the module docstring (loadmisc.hpp, loadweap.hpp,
loadbook.hpp, loadingr.hpp, loadalch.hpp, loadligh.hpp, loadappa.hpp, loadlock.hpp, loadprob.hpp,
loadrepa.hpp, loadcont.hpp and, for a cell reference, cellref.hpp/.cpp). The rolling of a leveled line of a
container is leveled.expand_entry, the rule of levelledlist.hpp read with creature=false.
"""

import json
import struct
from pathlib import Path

import esm_write
import items
import leveled
import pytest
from esm_reader import CELL_FLAG_INTERIOR, get_cell_data_subrecord, read_record


def sub(kind, payload):
    return kind.encode("ascii") + struct.pack("<I", len(payload)) + payload


def text(value):
    return value.encode("latin-1") + b"\x00"


def id32(value):
    """An item id inside an NPCO line: the 32 fixed bytes loadcont.cpp reads."""
    return value.encode("latin-1").ljust(32, b"\x00")


# --------------------------------------------------------------------------- the item records


def test_parse_misc_reads_the_mcdt_weight_value_and_is_key():
    data = (sub("NAME", text("key_ramsaybe")) + sub("MODL", text("m\\key_c_01.nif"))
            + sub("FNAM", text("Ramsaybe Bar Home Key")) + sub("MCDT", struct.pack("<fii", 0.0, 100, 1))
            + sub("ITEX", text("m\\tx_key_c_01.tga")) + sub("SCRI", text("MyScript")))
    rec = items.parse_misc(data)
    assert rec["id"] == "key_ramsaybe"
    assert rec["kind"] == "misc"
    assert rec["name"] == "Ramsaybe Bar Home Key"
    assert rec["model"] == "m\\key_c_01.nif"
    assert rec["icon"] == "m\\tx_key_c_01.tga"
    assert rec["script"] == "MyScript"
    assert (rec["weight"], rec["value"], rec["is_key"]) == (0.0, 100, 1)


def test_parse_weapon_reads_the_type_the_damage_pairs_and_the_flags():
    """WPDT of loadweap.hpp: the three damage pairs and the flags Magical 0x01, Silver 0x02."""
    wpdt = struct.pack("<fihhffHBBBBBBi", 12.0, 175, 1, 150, 1.0, 1.5, 500,
                       5, 8, 6, 9, 4, 7, 3)
    data = sub("NAME", text("iron longsword")) + sub("FNAM", text("Iron Longsword")) + sub("WPDT", wpdt) \
        + sub("ENAM", text("fire_shield"))
    rec = items.parse_weapon(data)
    assert rec["type"] == 1 and rec["type_name"] == "LongBladeOneHand"
    assert (rec["weight"], rec["value"], rec["health"]) == (12.0, 175, 150)
    assert (rec["speed"], rec["reach"], rec["enchant_points"]) == (1.0, 1.5, 500)
    assert rec["damage"] == {"chop": [5, 8], "slash": [6, 9], "thrust": [4, 7]}
    assert rec["enchant"] == "fire_shield"
    assert rec["flags"]["magical"] and rec["flags"]["silver"]


def test_parse_book_reads_the_scroll_flag_the_skill_and_the_page():
    data = (sub("NAME", text("bk_A2_1_SevenVisions")) + sub("FNAM", text("The Seven Visions"))
            + sub("BKDT", struct.pack("<fiiii", 0.2, 25, 0, 15, 0)) + sub("TEXT", text("In the beginning..."))
            + sub("ITEX", text("book\\tx_book01.tga")))
    rec = items.parse_book(data)
    assert rec["is_scroll"] == 0
    assert rec["skill"] == 15 and rec["skill_name"] == "Restoration"
    assert rec["text"] == "In the beginning..."
    assert rec["weight"] == pytest.approx(0.2) and rec["value"] == 25


def test_parse_potion_takes_the_icon_from_text_as_loadalch_cpp_does():
    """loadalch.cpp: case fourCC("TEXT"): // not ITEX here for some reason."""
    effect = struct.pack("<hbbiiiii", 13, -1, 4, 0, 0, 6, 5, 10)
    data = (sub("NAME", text("P_Restore_Health_S")) + sub("FNAM", text("Restore Health Potion"))
            + sub("ALDT", struct.pack("<fii", 0.5, 50, 1)) + sub("TEXT", text("p\\tx_potion01.tga"))
            + sub("ENAM", effect))
    rec = items.parse_potion(data)
    assert rec["icon"] == "p\\tx_potion01.tga"
    assert (rec["weight"], rec["value"], rec["auto_calc"]) == (0.5, 50, 1)
    assert rec["effects"] == [{"effect": 13, "skill": -1, "attribute": 4, "range": 0, "area": 0,
                               "duration": 6, "magnitude": [5, 10]}]


def test_parse_ingredient_keeps_the_raw_and_the_fixed_effects_of_loadingr_cpp():
    """The "horrible hack to fix broken data in record": only five effect ids keep an attribute."""
    values = [1.0, 10] + [22, 0, 0, 0] + [17, 0, 0, 0] + [0, 0, 0, 0]
    data = sub("NAME", text("ingred_bread_01")) + sub("IRDT", struct.pack("<f" + "i" * 13, *values))
    rec = items.parse_ingredient(data)
    assert rec["effects"][0] == {"effect": 22, "skill": 17, "attribute": 0}
    assert rec["fixed"][0] == {"effect": 22, "skill": -1, "attribute": 0}


def test_parse_light_only_carries_the_carry_flag_of_loadligh_hpp():
    """Carry = 0x002 "Can be carried"; without it the record is the lamp of a cell, not an item."""
    lhdt = struct.pack("<fiii", 0.5, 10, 60, 300) + bytes([255, 180, 90, 0]) + struct.pack("<i", 0x002)
    rec = items.parse_light(sub("NAME", text("misc_com_bottle_15")) + sub("LHDT", lhdt))
    assert rec["carryable"] is True
    assert (rec["time"], rec["radius"], rec["color"]) == (60, 300, [255, 180, 90])
    static = items.parse_light(sub("NAME", text("street_lamp"))
                               + sub("LHDT", lhdt[:20] + struct.pack("<i", 0x020)))
    assert static["carryable"] is False
    assert static["flags"]["off_by_default"] and not static["flags"]["carry"]


def test_parse_apparatus_reads_the_type_and_the_quality():
    data = (sub("NAME", text("apparatus_alembic_01"))
            + sub("AADT", struct.pack("<iffi", 1, 55.0, 10.0, 300)))
    rec = items.parse_apparatus(data)
    assert rec["type"] == 1 and rec["type_name"] == "Alembic"
    assert rec["quality"] == pytest.approx(55.0)
    assert (rec["weight"], rec["value"]) == (pytest.approx(10.0), 300)


def test_the_tools_keep_uses_and_quality_in_the_order_of_their_own_header():
    """LKDT and PBDT are quality then uses; RIDT of loadrepa.hpp is uses then quality."""
    lock = items.parse_lockpick(sub("NAME", text("lockpick_01"))
                                + sub("LKDT", struct.pack("<fifi", 0.2, 25, 60.0, 12)))
    probe = items.parse_probe(sub("NAME", text("probe_01"))
                              + sub("PBDT", struct.pack("<fifi", 0.2, 15, 40.0, 30)))
    repair = items.parse_repair(sub("NAME", text("hammer_01"))
                                + sub("RIDT", struct.pack("<fiif", 0.5, 20, 25, 70.0)))
    assert (lock["quality"], lock["uses"]) == (pytest.approx(60.0), 12)
    assert (probe["quality"], probe["uses"]) == (pytest.approx(40.0), 30)
    assert (repair["uses"], repair["quality"]) == (25, pytest.approx(70.0))


def test_parse_container_reads_the_npco_lines_and_the_flags():
    """loadcont.cpp reads the contents as NPCO, not CNTO, and FLAG Organic 1 / Respawn 2 / Unknown 8."""
    data = (sub("NAME", text("barrel_01_cheapfood20")) + sub("MODL", text("o\\barrel.nif"))
            + sub("FNAM", text("Wooden Barrel")) + sub("CNDT", struct.pack("<f", 25.0))
            + sub("FLAG", struct.pack("<i", 0x00B)) + sub("SCRI", text("BarrelScript"))
            + sub("NPCO", struct.pack("<i", 20) + id32("ingred_saltrice_01"))
            + sub("NPCO", struct.pack("<i", -2) + id32("random_de_cheapfood_01_nc")))
    rec = items.parse_container(data)
    assert rec["id"] == "barrel_01_cheapfood20" and rec["name"] == "Wooden Barrel"
    assert rec["capacity"] == pytest.approx(25.0)
    assert rec["organic"] and rec["respawns"] and rec["flags"]["unknown"]
    assert rec["script"] == "BarrelScript"
    assert rec["contents"] == [{"count": 20, "id": "ingred_saltrice_01"},
                               {"count": -2, "id": "random_de_cheapfood_01_nc"}]


def test_parse_activator_keeps_the_script():
    rec = items.parse_activator(sub("NAME", text("door_01")) + sub("FNAM", text("Door"))
                                + sub("SCRI", text("DoorScript")))
    assert rec == {"record": "ACTI", "kind": "activator", "id": "door_01", "name": "Door", "model": "",
                   "script": "DoorScript"}


def test_parse_item_rejects_a_record_that_is_not_an_item():
    with pytest.raises(items.ItemError):
        items.parse_item(sub("NAME", text("some_stat")), "STAT")


# --------------------------------------------------------------------------- the references


def frmr(refnum, base_id, *subrecords):
    return sub("FRMR", struct.pack("<I", refnum)) + sub("NAME", text(base_id)) + b"".join(subrecords)


def cell(name, *subrecords):
    return (sub("NAME", text(name)) + sub("DATA", struct.pack("<iii", 1, 0, 0)) + b"".join(subrecords))


def ref_subs(refnum, base_id, *subrecords):
    """One reference as the (subrecord, payload) pairs esm_write.write_esm takes."""
    return [("FRMR", struct.pack("<I", refnum)), ("NAME", text(base_id))] + list(subrecords)


def test_parse_cell_references_reads_every_field_of_cellref_cpp():
    data = cell("Test Cell",
                frmr(1, "chest_01",
                     sub("DATA", struct.pack("<6f", 1.0, 2.0, 3.0, 0.0, 0.0, 0.0)),
                     sub("ANAM", text("Imperial Guard")), sub("CNAM", text("Thieves Guild"))
                     + sub("INDX", struct.pack("<i", 2)),
                     sub("FLTV", struct.pack("<i", 35)), sub("KNAM", text("key_chest")),
                     sub("TNAM", text("fireball_trap")), sub("INTV", struct.pack("<i", 5)),
                     sub("XCHG", struct.pack("<f", 12.5)), sub("NAM9", struct.pack("<i", 100)),
                     sub("XSCL", struct.pack("<f", 1.5)), sub("XSOL", text("guar")),
                     sub("BNAM", text("bought_it"))))
    ref = items.parse_cell_references(data)[0]
    assert ref["base_id"] == "chest_01" and ref["refnum"] == 1
    assert ref["pos"] == [pytest.approx(1.0), pytest.approx(2.0), pytest.approx(3.0)]
    assert ref["owner"] == "Imperial Guard"
    assert ref["faction"] == "Thieves Guild" and ref["faction_rank"] == 2
    assert ref["lock_level"] == 35 and ref["key"] == "key_chest" and ref["trap"] == "fireball_trap"
    assert ref["charge"] == 5 and ref["enchant_charge"] == pytest.approx(12.5)
    assert ref["gold_value"] == 100 and ref["scale"] == pytest.approx(1.5)
    assert ref["soul"] == "guar" and ref["global_variable"] == "bought_it"


def test_parse_cell_references_applies_the_lock_rule_of_cellref_cpp():
    """if (mLockLevel == 0 && !mKey.empty()) mLockLevel = UnbreakableLock, and the trap is dropped."""
    data = cell("Test Cell", frmr(2, "chest_01", sub("KNAM", text("key_chest")),
                                  sub("TNAM", text("trap_01"))))
    ref = items.parse_cell_references(data)[0]
    assert ref["lock_level"] == items.UNBREAKABLE_LOCK
    assert ref["trap"] == ""


def test_parse_cell_references_clamps_the_scale_and_drops_a_deleted_reference():
    data = cell("Test Cell", frmr(3, "chest_01", sub("XSCL", struct.pack("<f", 9.0))),
                frmr(4, "chest_02", sub("DELE", b"\x00\x00\x00")))
    refs = items.parse_cell_references(data)
    assert len(refs) == 1
    assert refs[0]["base_id"] == "chest_01"
    assert refs[0]["scale"] == items.SCALE_MAX
    assert refs[0]["scale_stored"] == pytest.approx(9.0)


def classify_records(**kwargs):
    """The record maps classify_ref looks at, from ids given per table."""
    records = {name: {} for name in ("items", "containers", "activators", "lights_static", "leveled_items",
                                     "leveled_creatures", "actors", "statics", "doors", "flora")}
    for table, ids in kwargs.items():
        for rec_id in ids:
            records[table][rec_id.lower()] = {"id": rec_id, "record": table}
    return records


def test_classify_ref_tells_an_item_from_a_container_a_lamp_and_a_static():
    records = classify_records(items=("ring_keley",), containers=("barrel_01",),
                               activators=("lever_01",),
                               lights_static=("street_lamp",), statics=("wall_01",))
    assert items.classify_ref("Ring_Keley", records) == "item"
    assert items.classify_ref("barrel_01", records) == "container"
    assert items.classify_ref("lever_01", records) == "activator"
    assert items.classify_ref("street_lamp", records) == "light"
    assert items.classify_ref("wall_01", records) == "static"
    assert items.classify_ref("nothing_here", records) == "other"


# --------------------------------------------------------------------------- the contents of a container


def lev_item(name, entries, flags=0, chance_none=0):
    """A LEVI record: INAM id / INTV level pairs, the flags of ItemLevList and the chance to name nothing."""
    data = (sub("NAME", text(name)) + sub("DATA", struct.pack("<I", flags)) + sub("NNAM", bytes([chance_none]))
            + sub("INDX", struct.pack("<i", len(entries))))
    for entry_id, level in entries:
        data += sub("INAM", text(entry_id)) + sub("INTV", struct.pack("<h", level))
    return data


def store_of(items_by_id, lists_by_record=()):
    store = leveled.ItemStore()
    for rec_id in items_by_id:
        store.items[rec_id.lower()] = {"id": rec_id, "record": "MISC"}
    for data in lists_by_record:
        parsed = leveled.parse_leveled_item(data)
        store.lists[parsed["id"].lower()] = parsed
    return store


def test_container_contents_rolls_a_leveled_line_and_stacks_by_id():
    container = items.parse_container(
        sub("NAME", text("crate")) + sub("NPCO", struct.pack("<i", 3) + id32("gold_001"))
        + sub("NPCO", struct.pack("<i", 2) + id32("random_pos"))
        + sub("NPCO", struct.pack("<i", 0) + id32("bread_01")))
    store = store_of(["gold_001", "cup_01", "bowl_01"],
                     [lev_item("random_pos", [("cup_01", 1), ("bowl_01", 1)], flags=leveled.LEVI_FLAG_EACH)])
    merged, picks = items.container_contents(container, store, rng=leveled.Rng(7))
    assert merged[0] == {"id": "gold_001", "count": 3}
    assert sum(entry["count"] for entry in merged[1:]) == 2
    assert [pick["kind"] for pick in picks if pick["list"]] == ["item", "item"]
    assert not any(pick["id"] == "bread_01" for pick in picks)  # "Don't restock with nothing"


def test_container_contents_of_a_list_without_each_is_one_roll_for_the_whole_count():
    container = items.parse_container(sub("NAME", text("crate"))
                                      + sub("NPCO", struct.pack("<i", 5) + id32("random_pos")))
    store = store_of(["cup_01"], [lev_item("random_pos", [("cup_01", 1)])])
    merged, picks = items.container_contents(container, store, rng=leveled.Rng(1))
    assert merged == [{"id": "cup_01", "count": 5}]
    assert len(picks) == 1


def test_container_weight_adds_the_weight_of_the_resolved_items():
    container = items.parse_container(sub("NAME", text("crate"))
                                      + sub("NPCO", struct.pack("<i", 2) + id32("cup_01")))
    store = store_of(["cup_01"])
    items_by_id = {"cup_01": {"id": "cup_01", "weight": 0.5}}
    assert items.container_weight(container, items_by_id, store, rng=leveled.Rng(3)) == pytest.approx(1.0)


# --------------------------------------------------------------------------- the quest item by name


def mini_esm(path, records):
    esm_write.write_esm(path, records)
    return path


def test_quest_clues_finds_the_item_of_the_line_that_writes_the_journal(tmp_path):
    """The route the survey uses for Fargoth's ring: the topic carries the name of the quest, and the line
    that finishes it sits under another topic but writes the journal of the quest."""
    path = mini_esm(tmp_path / "Mini.esm", [
        ("DIAL", 0, [("NAME", text("MS_RingQuest"))]),
        ("INFO", 0, [("BNAM", text('Journal "MS_RingQuest" 10'))]),
        ("DIAL", 0, [("NAME", text("ring"))]),
        ("INFO", 0, [("BNAM", text("Journal MS_RingQuest 100 | additem \"ring_special\" 1 "
                                   "| player->removeitem \"ring_special\" 1"))]),
        ("DIAL", 0, [("NAME", text("other"))]),
        ("INFO", 0, [("BNAM", text('additem "gold_001" 5'))]),
    ])
    clues = items.quest_clues(path, "RingQuest")
    assert clues["topics"] == ["MS_RingQuest"]
    assert clues["script_item_ids"] == [("ring_special", 2)]
    lines = {hit["topic"]: hit for hit in clues["dialogue_lines"]}
    assert sorted(lines) == ["MS_RingQuest", "ring"]  # the line of the topic "other" is not part of the quest
    assert lines["ring"]["mentioned"] == ["MS_RingQuest"]
    assert lines["ring"]["item_ids"] == ["ring_special", "ring_special"]


def test_quest_clues_also_reports_the_item_records_that_carry_the_name(tmp_path):
    path = mini_esm(tmp_path / "Mini.esm", [
        ("CLOT", 0, [("NAME", text("ring_fargoth")), ("FNAM", text("Fargoth Ring"))]),
        ("MISC", 0, [("NAME", text("stone")), ("FNAM", text("Plain Stone"))]),
    ])
    clues = items.quest_clues(path, "Fargoth")
    assert clues["item_records_matching_needle"] == [{"record": "CLOT", "id": "ring_fargoth",
                                                      "name": "Fargoth Ring"}]


# --------------------------------------------------------------------------- the records and cells of a mini ESM


def test_scan_records_splits_the_carryable_lights_from_the_lamps_of_a_cell(tmp_path):
    carry = struct.pack("<fiii", 0.5, 10, 60, 300) + bytes([0, 0, 0, 0]) + struct.pack("<i", 0x002)
    lamp = struct.pack("<fiii", 0.0, 0, 60, 300) + bytes([0, 0, 0, 0]) + struct.pack("<i", 0x020)
    path = mini_esm(tmp_path / "Mini.esm", [
        ("LIGH", 0, [("NAME", text("torch")), ("LHDT", carry)]),
        ("LIGH", 0, [("NAME", text("street_lamp")), ("LHDT", lamp)]),
        ("CONT", 0, [("NAME", text("barrel_01"))]),
        ("ACTI", 0, [("NAME", text("lever_01"))]),
        ("STAT", 0, [("NAME", text("wall_01"))]),
    ])
    scan = items.scan_records(path)
    assert sorted(scan["items"]) == ["torch"]
    assert sorted(scan["lights_static"]) == ["street_lamp"]
    assert (scan["lights_total"], scan["lights_carryable"]) == (2, 1)
    assert sorted(scan["containers"]) == ["barrel_01"]
    assert sorted(scan["activators"]) == ["lever_01"]
    assert sorted(scan["statics"]) == ["wall_01"]


def test_scan_cells_keeps_the_containers_and_items_of_a_detail_cell(tmp_path):
    carry = struct.pack("<fiii", 0.5, 10, 60, 300) + bytes([0, 0, 0, 0]) + struct.pack("<i", 0x002)
    path = mini_esm(tmp_path / "Mini.esm", [
        ("MISC", 0, [("NAME", text("ring_keley")), ("FNAM", text("Engraved Ring"))]),
        ("LIGH", 0, [("NAME", text("torch")), ("LHDT", carry)]),
        ("CONT", 0, [("NAME", text("barrel_01")), ("FNAM", text("Barrel")),
                     ("CNDT", struct.pack("<f", 25.0)), ("FLAG", struct.pack("<i", 0x008)),
                     ("NPCO", struct.pack("<i", 1) + id32("ring_keley"))]),
        ("CELL", 0, [("NAME", text("Mini Cell")), ("DATA", struct.pack("<iii", 1, 0, 0))]
         + ref_subs(1, "barrel_01", ("FLTV", struct.pack("<i", 20)), ("KNAM", text("key_barrel")),
                    ("ANAM", text("Fargoth")))
         + ref_subs(2, "ring_keley", ("ANAM", text("Fargoth")))
         + ref_subs(3, "torch")),
    ])
    records = items.merge_records([items.scan_records(path)])
    stats = items.scan_cells(path, records, detail=lambda name, grid: name == "Mini Cell")
    assert stats["refs"] == 3
    assert stats["kinds"] == {"container": 1, "item": 2}
    cell_entry = stats["detail"]["Mini Cell"]
    barrel = cell_entry["containers"][0]
    assert barrel["base_id"] == "barrel_01" and barrel["lock_level"] == 20
    assert barrel["key"] == "key_barrel" and barrel["owner"] == "Fargoth"
    assert barrel["contents"] == [{"id": "ring_keley", "count": 1}]
    assert [entry["base_id"] for entry in cell_entry["items"]] == ["ring_keley", "torch"]


def test_find_item_places_names_the_container_and_the_cell_that_holds_it(tmp_path):
    path = mini_esm(tmp_path / "Mini.esm", [
        ("MISC", 0, [("NAME", text("ring_keley"))]),
        ("CONT", 0, [("NAME", text("barrel_01")), ("NPCO", struct.pack("<i", 1) + id32("ring_keley"))]),
        ("CELL", 0, [("NAME", text("Mini Cell")), ("DATA", struct.pack("<iii", 1, 0, 0))]
         + ref_subs(1, "barrel_01")),
    ])
    records = items.merge_records([items.scan_records(path)])
    scans = {"Mini.esm": items.scan_cells(path, records, wanted={"barrel_01"})}
    places = items.find_item_places("ring_keley", records, scans)
    assert places["holders"] == [{"container": "barrel_01", "count": 1, "name": "barrel_01"}]
    assert places["places"][0]["cell"] == "Mini Cell"
    assert places["places"][0]["refnum"] == 1


# --------------------------------------------------------------------------- the fixture the C++ test reads


def fixture():
    """tests/fixtures/runtime/items.json, the golden file Tests/MwItemsTest.cpp reads."""
    path = Path(__file__).resolve().parent / "fixtures" / "runtime" / "items.json"
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def fixture_store(data):
    """The records of the fixture as the maps items.py keeps, parsed from their hex as the C++ does."""
    records = {"items": {}, "containers": {}, "leveled_items": {}}
    for case in data["items"]:
        parsed = items.parse_item(bytes.fromhex(case["hex"]), case["record"])
        records["items"][parsed["id"].lower()] = parsed
    for case in data["clothing"]:
        parsed = items.parse_clothing(bytes.fromhex(case["hex"]))
        records["items"][parsed["id"].lower()] = parsed
    for case in data["armor"]:
        parsed = items.parse_armor(bytes.fromhex(case["hex"]))
        records["items"][parsed["id"].lower()] = parsed
    for case in data["lists"]:
        parsed = leveled.parse_leveled_item(bytes.fromhex(case["hex"]))
        records["leveled_items"][parsed["id"].lower()] = parsed
    for case in data["containers"]:
        parsed = items.parse_container(bytes.fromhex(case["hex"]))
        records["containers"][parsed["id"].lower()] = parsed
    return records


def test_the_fixture_item_records_are_what_items_py_reads():
    """The golden file is the answer of the Python parsers over the same bytes the C++ test feeds."""
    data = fixture()
    assert data["items"]
    kinds = {case["record"] for case in data["items"]}
    assert kinds == {"MISC", "WEAP", "BOOK", "INGR", "ALCH", "LIGH", "APPA", "LOCK", "PROB", "REPA"}
    for case in data["items"]:
        parsed = items.parse_item(bytes.fromhex(case["hex"]), case["record"])
        assert parsed == {key: value for key, value in case.items() if key != "hex"}
    for key in ("clothing", "armor"):
        for case in data[key]:
            parsed = (items.parse_clothing if key == "clothing" else items.parse_armor)(bytes.fromhex(case["hex"]))
            assert parsed == {name: value for name, value in case.items() if name != "hex"}
    # The names of the types and of the skills: the tables of loadweap.hpp, loadappa.hpp and loadskil.hpp.
    assert data["names"]["weapon_types"]["0"] == "ShortBladeOneHand" and data["names"]["weapon_types"]["-4"]
    assert data["names"]["apparatus_types"] == ["MortarPestle", "Alembic", "Calcinator", "Retort"]
    assert data["names"]["skills"][0] == "Block" and len(data["names"]["skills"]) == 27


def test_the_fixture_records_cover_the_branches_of_the_loaders():
    """A short data subrecord, a type out of range, the icon of an ALCH in TEXT, the Carry flag of a LIGH and
    the quality/uses pair written the other way round by RIDT."""
    data = fixture()
    by_id = {case["id"]: case for case in data["items"]}
    # A MCDT of eight bytes is too short for the loader: weight, value and isKey all stay at their default.
    assert by_id["ex_misc_short_mcdt"]["is_key"] == 0 and by_id["ex_misc_short_mcdt"]["value"] == 0
    assert by_id["ex_misc_short_mcdt"]["weight"] == 0.0
    # A WPDT of 31 bytes: no type, and the type number of -1 is the ESM::Weapon::Type "None" of loadweap.hpp.
    assert by_id["ex_weap_short_wpdt"]["type"] == -1 and by_id["ex_weap_short_wpdt"]["type_name"] == "None"
    assert by_id["ex_weap_short_wpdt"]["flags"] == {}
    assert by_id["ex_silver_dagger"]["flags"]["silver"] and not by_id["ex_silver_dagger"]["flags"]["magical"]
    assert by_id["ex_ebony_dagger_of_fire"]["flags"]["magical"]
    assert by_id["ex_ebony_dagger_of_fire"]["enchant"] == "fire_en"
    assert by_id["ex_scroll_of_flight"]["is_scroll"] == 1 and by_id["ex_book_lor_01_02_01"]["skill_name"]
    assert by_id["ex_book_bad_skill"]["skill_name"] == ""
    # The "horrible hack to fix broken data in record" of loadingr.cpp: 999 keeps neither, 85 and 17 their
    # attribute, 26 its skill.
    raw = by_id["ex_ing_red_ear"]["effects"]
    fixed = by_id["ex_ing_red_ear"]["fixed"]
    assert [e["effect"] for e in raw] == [e["effect"] for e in fixed] == [85, 26, 17, 999]
    assert [e["attribute"] for e in fixed] == [0, -1, 2, -1]
    assert [e["skill"] for e in fixed] == [-1, 1, -1, -1]
    assert by_id["ex_ing_short_irdt"]["effects"] == []
    # The icon of an ALCH is TEXT; with no TEXT the ITEX the Construction Set wrote counts.
    assert by_id["ex_potion_cure_common"]["icon"] == "i\\p\\potion_cure.tga"
    assert by_id["ex_potion_itex_only"]["icon"] == "i\\p\\itex.tga"
    assert by_id["ex_potion_itex_only"]["effects"][0]["skill"] == -1
    # Only the light with Carry 0x002 is an item.
    assert by_id["ex_light_c_01"]["carryable"] and not by_id["ex_lamp_of_the_watch"]["carryable"]
    assert all(by_id["ex_light_all_flags"]["flags"][name] for name in items.LIGHT_FLAGS)
    assert by_id["ex_appa_bad_type"]["type_name"] == ""
    # RIDT writes uses before quality, LKDT and PBDT the other way round.
    assert (by_id["ex_repair_b"]["uses"], by_id["ex_repair_b"]["quality"]) == (15, 40.0)
    assert (by_id["ex_lockpick_b"]["uses"], by_id["ex_lockpick_b"]["quality"]) == (10, 20.0)


def test_the_fixture_containers_keep_the_npco_lines_of_loadcont_cpp():
    data = fixture()
    by_id = {case["id"]: case for case in data["containers"]}
    barrel = by_id["ex_barrel_ring"]
    assert barrel["capacity"] == 25.0 and barrel["script"] == "CharGenFatigueBarrel"
    assert barrel["contents"] == [{"count": 1, "id": "ex_ring_keley"}, {"count": 2, "id": "ex_list_cups"}]
    assert barrel["flags"]["unknown"] and not barrel["flags"]["organic"]
    basket = by_id["ex_organic_basket"]
    assert basket["organic"] and basket["respawns"] and basket["flags"]["value"] == 11
    assert by_id["ex_chest_empty"]["contents"] == []
    # A negative line and a line of count 0 are both real lines of the record.
    assert [e["count"] for e in by_id["ex_barrel_plain"]["contents"]] == [250, 2, -1]
    assert 0 in [e["count"] for e in by_id["ex_sack_mixed"]["contents"]]


def test_the_fixture_references_carry_every_field_of_cellref_cpp():
    """The cells of the fixture: the same parse the C++ MwEsmCellRefsOf does, field for field."""
    data = fixture()
    for case in data["cells"]:
        refs = items.parse_cell_references(bytes.fromhex(case["hex"]))
        assert refs == case["refs"]
    refs = {ref["refnum"]: ref for ref in data["cells"][0]["refs"]}
    # A key and no lock level: UnbreakableLock, and the trap is dropped (cellref.cpp).
    locked, kept = refs[4], refs[5]
    assert locked["lock_level"] == items.UNBREAKABLE_LOCK and locked["trap"] == ""
    assert kept["lock_level"] == 50 and kept["trap"] == "ex_trap_01"
    # The scale is clamped to 0.5..2.0 and kept as the file has it.
    assert (refs[6]["scale"], refs[6]["scale_stored"]) == (0.5, 0.10000000149011612)
    assert (refs[7]["scale"], refs[7]["scale_stored"]) == (2.0, 3.0)
    # A deleted reference and one with no base id are not part of the cell.
    assert 8 not in refs and 11 not in refs
    owned = refs[9]
    assert owned["faction"] == "Thieves Guild" and owned["faction_rank"] == 3
    assert owned["soul"] == "ex_soul_01" and owned["global_variable"] == "ex_glob_daylight"
    assert owned["enchant_charge"] == 12.5 and owned["charge"] == -4 and owned["reference_blocked"] == 1
    assert refs[3]["charge"] == 5 and refs[3]["gold_value"] == 5
    assert refs[10]["dest_cell"].startswith("Seyda Neen, Census") and refs[10]["teleport"]
    assert data["cells"][1]["grid"] is None and data["cells"][0]["grid"] == [-2, -9]


def test_the_fixture_container_contents_are_the_leveled_rule_of_the_reference():
    """The contents, the rolls, the seed and the state of the generator: what Data/MwItems.h answers."""
    data = fixture()
    records = fixture_store(data)
    store = items.item_store(records)
    assert data["contents"]
    for case in data["contents"]:
        container = records["containers"][case["container"].lower()]
        seed = leveled.reference_seed(case["cell"], str(case["refnum"]))
        assert str(seed) == case["seed"]
        rng = leveled.Rng(seed)
        merged, picks = items.container_contents(container, store, rng=rng)
        assert merged == case["contents"]
        assert [(p["id"], p["count"], p["kind"], p["why"], p["depth"], p["list"]) for p in picks] == [
            (p["id"], p["count"], p["kind"], p["why"], p["depth"], p["list"]) for p in case["picks"]]
        assert str(rng.state) == case["state"]
        assert items.container_weight(container, records["items"], store, rng=leveled.Rng(seed)) == case["weight"]


def test_the_fixture_contents_cover_the_branches_of_the_leveled_rule():
    """Each spread over a count, one roll for the whole count, a nested list, a list that names nothing, an
    entry above the level of a new game, a broken entry, a line of count 0 and an unknown id."""
    data = fixture()
    cases = {(case["cell"], case["refnum"]): case for case in data["contents"]}
    barrel = cases[("-2,-9", 172851)]
    assert barrel["contents"] == [{"id": "ex_ring_keley", "count": 1}, {"id": "ex_misc_wood_cup", "count": 2}]
    assert [pick["list"] for pick in barrel["picks"]] == ["", "ex_list_cups", "ex_list_cups"]
    # A list with Each over six units: six rolls of one item each.
    gold = cases[("ex_items_cell", 1)]
    assert gold["contents"] == [{"id": "ex_key_ramsaybe", "count": 6}]
    assert [pick["count"] for pick in gold["picks"]] == [1] * 7
    assert {pick["kind"] for pick in gold["picks"]} == {leveled.KIND_ITEM, leveled.KIND_NONE}
    mixed = cases[("ex_items_cell", 2)]
    whys = {pick["why"] for pick in mixed["picks"]}
    assert whys == {"", "missing_record", "no_entry_for_level"}
    assert any(pick["depth"] == 1 for pick in mixed["picks"])  # the nested list
    assert mixed["contents"] == [{"id": "ex_cloth_shirt", "count": 4}]
    assert cases[("ex_items_cell", 3)]["contents"] == []
    # A line naming a record the fixture does not have is still a line of the container, and weighs nothing.
    plain = cases[("-2,-9", 2)]
    assert {entry["id"] for entry in plain["contents"]} == {"ex_iron_arrow", "ex_cloth_shirt", "ex_iron_boots"}
    assert plain["weight"] == 2 * 1.0 - 3.0  # two shirts of 1.0, one pair of boots taken out


# --------------------------------------------------------------------------- the game's ESM


@pytest.fixture(scope="module")
def result(data_dir):
    return items.survey(data_dir, ("Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"))


@pytest.mark.data
def test_morrowind_item_and_container_counts(result):
    """The record counts of Morrowind.esm; Tribunal and Bloodmoon are counted on their own row."""
    morrowind = result["per_file"]["Morrowind.esm"]
    assert morrowind["records"] == {"MISC": 536, "WEAP": 485, "ARMO": 280, "CLOT": 510, "BOOK": 574,
                                    "INGR": 95, "ALCH": 258, "LIGH": 574, "APPA": 22, "LOCK": 6,
                                    "PROB": 6, "REPA": 6}
    assert morrowind["containers"] == 890
    assert morrowind["activators"] == 697
    assert morrowind["leveled_item_lists"] == 227
    # loadligh.hpp: only the light with Carry (0x002) is an item; the rest are the lamps of a cell.
    assert morrowind["lights_carryable"] == 151 and morrowind["lights_total"] == 574
    assert result["merged"]["by_type"]["LIGH"] == 157  # the merged map keeps one record per id
    assert result["per_file"]["Tribunal.esm"]["lights_carryable"] == 3
    assert result["per_file"]["Bloodmoon.esm"]["lights_carryable"] == 11
    assert result["per_file"]["Tribunal.esm"]["containers"] == 104
    assert result["per_file"]["Bloodmoon.esm"]["containers"] == 133


@pytest.mark.data
def test_morrowind_reference_counts(result):
    morrowind = result["per_file"]["Morrowind.esm"]
    assert morrowind["refs"] == 316116
    assert morrowind["kinds"]["item"] == 37975
    assert morrowind["kinds"]["container"] == 39405
    assert morrowind["kinds"]["activator"] == 8744
    assert morrowind["kinds"]["light"] == 16570
    assert morrowind["kinds"]["static"] == 199005
    assert morrowind["locked"] == 1459
    assert morrowind["with_key"] == 420
    assert morrowind["with_trap"] == 456
    # INTV and NAM9 come together: the 40303 references of gold.
    assert morrowind["with_charge"] == morrowind["gold_refs"] == 40303


@pytest.mark.data
def test_fargoths_ring_is_the_cloth_the_quest_line_names(result):
    """Found by the dialogue: the topic MS_FargothRing, and the line of the topic "ring" that writes its
    journal and names additem "ring_keley"."""
    quest = result["quest"]
    assert "MS_FargothRing" in quest["clues"]["topics"]
    assert quest["clues"]["item_records_matching_needle"] == []
    assert [rec_id for rec_id, _ in quest["clues"]["script_item_ids"]] == ["Gold_001", "ring_keley"]
    ring = quest["items"]["ring_keley"]
    assert ring["record"] == "CLOT" and ring["name"] == "Engraved Ring of Healing"
    assert ring["script"] == "CharGen_ring_keley" and ring["enchant"] == "Heal_minor"
    assert ring["places"]["holders"] == [{"container": "chargen barrel fatigue", "count": 1,
                                          "name": "Barrel"}]
    place = ring["places"]["places"][0]
    assert place["file"] == "Morrowind.esm" and place["cell"] == "Seyda Neen"
    assert place["lock_level"] == 0 and place["key"] == ""


@pytest.mark.data
def test_the_barrel_of_the_ring_lies_in_the_seyda_neen_exterior_and_holds_the_ring(result):
    seyda = result["seyda_neen"]
    assert seyda["cells"] == 22  # the thirteen interiors of the town and the nine grids of its island
    assert seyda["containers"] == 483 and seyda["items"] == 466
    cells = {cell["key"]: cell for cell in seyda["detail"]}
    barrel = next(entry for entry in cells["-2,-9"]["containers"]
                  if entry["base_id"] == "chargen barrel fatigue")
    assert barrel["display"] == "Barrel" and barrel["script"] == "CharGenFatigueBarrel"
    assert barrel["capacity"] == 25.0
    assert barrel["contents"] == [{"id": "ring_keley", "count": 1},
                                  {"id": "misc_com_wood_cup_01", "count": 2}]
    assert [pick["list"] for pick in barrel["leveled"]] == ["random_pos", "random_pos"]


@pytest.mark.data
def test_a_warehouse_container_of_seyda_neen_holds_what_the_file_says(result):
    """A container without a leveled line: the NPCO lines of the CONT record are the contents."""
    cells = {cell["key"]: cell for cell in result["seyda_neen"]["detail"]}
    warehouse = cells["Seyda Neen, Census and Excise Warehouse"]
    arrows = next(entry for entry in warehouse["containers"] if entry["base_id"] == "barrel_01_arrows")
    assert arrows["owner"] == "Imperial Guard"
    assert arrows["contents"] == [{"id": "iron arrow", "count": 250}]
    assert arrows["leveled"] == []


@pytest.mark.data
def test_the_barrel_of_the_ring_resolves_from_the_cell_and_the_reference_number(data_dir):
    """What Data/MwItems.h is given for a container of a cell: the key of the cell and the number of the
    reference. The barrel of the ring of Fargoth is the one the survey names, so the same two numbers have to
    give the same contents here: MwItems::ContainerSeed is leveled.reference_seed of the same pair."""
    esm = data_dir / "Morrowind.esm"
    records = items.merge_records([items.scan_records(esm)])
    store = items.item_store(records)
    container = records["containers"]["chargen barrel fatigue"]
    assert container["script"] == "CharGenFatigueBarrel" and container["capacity"] == 25.0

    refnum = None
    with open(esm, "rb") as f:
        while True:
            rec = read_record(f)
            if not rec:
                break
            rec_type, _, data = rec
            if rec_type != "CELL":
                continue
            header = get_cell_data_subrecord(data) or (0, 0, 0)
            if header[0] & CELL_FLAG_INTERIOR or (header[1], header[2]) != (-2, -9):
                continue
            hits = [ref for ref in items.parse_cell_references(data)
                    if ref["base_id"].lower() == "chargen barrel fatigue"]
            if hits:
                refnum = hits[0]["refnum"]
                break
    assert refnum == 0x02a333

    seed = leveled.reference_seed("-2,-9", str(refnum))
    merged, picks = items.container_contents(container, store, rng=leveled.Rng(seed))
    assert merged == [{"id": "ring_keley", "count": 1}, {"id": "misc_com_wood_cup_01", "count": 2}]
    assert [pick["list"] for pick in picks] == ["", "random_pos", "random_pos"]
    # The weight of the barrel: the ring of 0.1 and two wood cups of 1.0 (ContainerStore::getWeight).
    assert round(items.container_weight(container, records["items"], store, rng=leveled.Rng(seed)), 3) == 2.1
