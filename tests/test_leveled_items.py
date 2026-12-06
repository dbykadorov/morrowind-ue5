"""The leveled item rule of leveled.py (runtime step 19): the LEVI record, the pick, the inventory line.

The rule is getLevelledItem of OpenMW 0.48 (vendor/OpenMW-src/levelledlist.hpp) read with creature=false, and
the flags are the ones of ItemLevList (vendor/OpenMW-src/loadlevlist.hpp): Each 0x01 and AllLevels 0x02, the
pair swapped against the flags of a creature list. The generator is the one of leveled.py (a splitmix64 stream
seeded per NPC reference), and Tests/MwLeveledItemsTest.cpp checks the C++ pair of them against the fixture
tests/fixtures/runtime/leveled_items.json that these rules produce.
"""
import struct
from pathlib import Path

import pytest

import leveled


def sub(kind, payload):
    return kind.encode("ascii") + struct.pack("<I", len(payload)) + payload


def levi(name, entries, flags=0x0000, chance_none=0):
    """A LEVI record. The entry subrecord is INAM (ItemLevList::sRecName of loadlevlist.hpp)."""
    data = (sub("NAME", name.encode("latin-1") + b"\x00") + sub("DATA", struct.pack("<I", flags))
            + sub("NNAM", bytes([chance_none])) + sub("INDX", struct.pack("<i", len(entries))))
    for entry_id, level in entries:
        data += sub("INAM", entry_id.encode("latin-1") + b"\x00") + sub("INTV", struct.pack("<h", level))
    return data


def store(**kwargs):
    """A store of ids: items=() (a name maps to nothing interesting), lists=() (a name maps to its entries)."""
    out = leveled.ItemStore()
    for rec_id in kwargs.get("items", ()):
        out.items[rec_id.lower()] = {"id": rec_id}
    for rec_id, entries in kwargs.get("lists", {}).items():
        out.lists[rec_id.lower()] = {"id": rec_id, "flags": entries[0], "chance_none": entries[1],
                                     "entries": [{"id": eid, "level": level} for eid, level in entries[2]]}
    return out


def pick(list_id, st, level, seed):
    return leveled.pick_item_from_list(st.lists[list_id.lower()], st, level, leveled.Rng(seed))


# --------------------------------------------------------------------------- the record


def test_parse_leveled_item_reads_the_id_the_flags_the_chance_and_the_entries():
    rec = leveled.parse_leveled_item(levi("random_iron_fur_armor", [("iron_bracer_right", 1), ("fur_boots", 5)],
                                          flags=0x0003, chance_none=25))
    assert rec == {"id": "random_iron_fur_armor", "flags": 3, "chance_none": 25,
                   "entries": [{"id": "iron_bracer_right", "level": 1}, {"id": "fur_boots", "level": 5}]}


def test_parse_leveled_item_keeps_defaults_without_subrecords():
    assert leveled.parse_leveled_item(b"") == {"id": "", "flags": 0, "chance_none": 0, "entries": []}


def test_parse_leveled_item_drops_an_entry_without_a_level():
    data = sub("NAME", b"l\x00") + sub("INAM", b"x\x00") + sub("INAM", b"y\x00") + sub("INTV", struct.pack("<h", 2))
    assert leveled.parse_leveled_item(data)["entries"] == [{"id": "y", "level": 2}]


def test_parse_leveled_item_does_not_read_the_cnam_of_a_creature_list():
    """The two record types share their header and differ only in the subrecord of the entry id."""
    data = sub("NAME", b"l\x00") + sub("CNAM", b"x\x00") + sub("INTV", struct.pack("<h", 1))
    assert leveled.parse_leveled_item(data)["entries"] == []
    assert leveled.parse_leveled_creature(data)["entries"] == [{"id": "x", "level": 1}]


def test_item_flags_names_both_flags_of_an_item_list():
    """loadlevlist.hpp: ItemLevList::Each is 0x01 and ItemLevList::AllLevels 0x02."""
    assert leveled.LEVI_FLAG_EACH == 0x01 and leveled.LEVI_FLAG_ALL_LEVELS == 0x02
    assert leveled.item_flags(0x0000) == {"each": False, "all_levels": False, "other": []}
    assert leveled.item_flags(0x0001) == {"each": True, "all_levels": False, "other": []}
    assert leveled.item_flags(0x0002) == {"each": False, "all_levels": True, "other": []}
    assert leveled.item_flags(0x0003) == {"each": True, "all_levels": True, "other": []}
    assert leveled.item_flags(0x0004)["other"] == ["0x0004"]


# --------------------------------------------------------------------------- the rule


def test_the_chance_of_an_item_list_names_nothing():
    st = store(lists={"l": (0, 100, [("iron helmet", 1)])}, items=["iron helmet"])
    got = pick("l", st, 1, 3)
    assert got["kind"] == leveled.KIND_NONE and got["why"] == "chance_none" and got["id"] == ""


def test_only_the_highest_level_the_player_reaches_is_a_candidate_without_the_flag():
    st = store(lists={"l": (0x0000, 0, [("iron helmet", 1), ("fur boots", 1), ("chitin greaves", 5)])},
               items=["iron helmet", "fur boots", "chitin greaves"])
    for seed in range(20):
        assert pick("l", st, 1, seed)["id"] in ("iron helmet", "fur boots")
        assert pick("l", st, 6, seed)["id"] == "chitin greaves"


def test_the_all_levels_bit_of_an_item_list_is_0x02():
    """The flag of an item list is 0x02, not the 0x01 a creature list uses ("the flags are swapped")."""
    entries = [("iron helmet", 1), ("fur boots", 1), ("chitin greaves", 5)]
    items = ["iron helmet", "fur boots", "chitin greaves"]
    each = store(lists={"l": (0x0001, 0, entries)}, items=items)
    flagged = store(lists={"l": (0x0002, 0, entries)}, items=items)
    assert {pick("l", each, 6, seed)["id"] for seed in range(20)} == {"chitin greaves"}
    assert {pick("l", flagged, 6, seed)["id"] for seed in range(20)} == {"iron helmet", "fur boots",
                                                                        "chitin greaves"}
    # Both flags at once (the DATA value of 67 of the 227 lists of Morrowind.esm) is all levels too.
    both = store(lists={"l": (0x0003, 0, entries)}, items=items)
    assert {pick("l", both, 6, seed)["id"] for seed in range(20)} == {"iron helmet", "fur boots",
                                                                     "chitin greaves"}


def test_an_entry_above_the_player_is_out_even_with_the_all_levels_flag():
    st = store(lists={"l": (0x0002, 0, [("iron helmet", 1), ("chitin greaves", 5)])},
               items=["iron helmet", "chitin greaves"])
    assert {pick("l", st, 1, seed)["id"] for seed in range(20)} == {"iron helmet"}


def test_a_list_whose_entries_all_stand_above_the_player_names_nothing():
    st = store(lists={"l": (0x0000, 0, [("chitin greaves", 5)])}, items=["chitin greaves"])
    got = pick("l", st, 1, 11)
    assert got["kind"] == leveled.KIND_NONE and got["why"] == "no_entry_for_level"
    assert pick("l", st, 5, 11)["kind"] == leveled.KIND_ITEM


def test_an_entry_of_level_0_stays_a_candidate_below_the_other_entries():
    st = store(lists={"l": (0x0000, 0, [("welding soap", 0), ("chitin greaves", 5)])},
               items=["welding soap", "chitin greaves"])
    assert pick("l", st, 1, 4)["id"] == "welding soap"


def test_an_empty_list_names_nothing():
    st = store(lists={"l": (0x0000, 0, [])})
    assert pick("l", st, 1, 4)["why"] == "no_entry_for_level"


def test_a_nested_item_list_is_resolved_with_the_same_generator():
    lists = {"outer": (0x0002, 0, [("inner", 1), ("chitin greaves", 5)]),
             "inner": (0x0000, 0, [("iron helmet", 1), ("fur boots", 1)])}
    st = store(lists=lists, items=["iron helmet", "fur boots", "chitin greaves"])
    where = {}
    for seed in range(40):
        got = pick("outer", st, 1, seed)
        assert got["kind"] == leveled.KIND_ITEM
        where[got["id"]] = got["depth"]
    assert where == {"iron helmet": 1, "fur boots": 1}


def test_a_list_entry_that_names_no_record_fails():
    st = store(lists={"l": (0x0000, 0, [("no_such_item", 1)])})
    got = pick("l", st, 1, 2)
    assert got["kind"] == leveled.KIND_FAIL and got["why"] == "missing_record" and got["id"] == "no_such_item"


def test_a_list_that_names_itself_stops_instead_of_recurring_for_ever():
    st = store(lists={"l": (0x0000, 0, [("l", 1)])})
    got = pick("l", st, 1, 2)
    assert got["kind"] == leveled.KIND_FAIL and got["why"] == "list_cycle"
    assert got["depth"] == leveled.MAX_LIST_DEPTH - 1


def test_the_item_store_tells_a_list_from_an_item_from_nothing():
    st = store(items=["iron helmet"], lists={"l": (0, 0, [("iron helmet", 1)])})
    assert st.kind_of("L") == leveled.TYPE_ITEM_LIST
    assert st.kind_of("Iron Helmet") == leveled.TYPE_ITEM
    assert st.kind_of("nobody") == ""


# --------------------------------------------------------------------------- the inventory line


def test_a_line_that_names_no_list_is_the_line_itself():
    st = store(items=["common_shirt"])
    rows = leveled.expand_entry({"id": "common_shirt", "count": 2}, st, 1, leveled.Rng(1))
    assert rows == [{"id": "common_shirt", "count": 2, "kind": leveled.KIND_ITEM, "why": "", "depth": 0,
                     "list": ""}]


def test_a_line_of_a_list_without_each_is_rolled_once_for_its_whole_count():
    st = store(items=["iron helmet", "fur boots"],
               lists={"l": (0x0000, 0, [("iron helmet", 1), ("fur boots", 1)])})
    rows = leveled.expand_entry({"id": "l", "count": 5}, st, 1, leveled.Rng(7))
    assert len(rows) == 1 and rows[0]["count"] == 5 and rows[0]["list"] == "l"
    assert rows[0]["id"] in ("iron helmet", "fur boots")


def test_a_line_of_a_list_with_each_rolls_every_unit_of_its_count():
    """ItemLevList::Each: "select a new item each time this list is instantiated".

    addInitialItemImp of containerstore.cpp spreads the line over abs(count) rolls of one unit when the list
    carries the flag and the count names more than one unit. Morrowind.esm uses that shape for the purses of
    its NPCs: a line of 100 gold is 100 rolls, and the units of one line may name different items.
    """
    st = store(items=["iron helmet", "fur boots"],
               lists={"l": (leveled.LEVI_FLAG_EACH, 0, [("iron helmet", 1), ("fur boots", 1)])})
    rows = leveled.expand_entry({"id": "l", "count": 12}, st, 1, leveled.Rng(7))
    assert len(rows) == 12
    assert {row["count"] for row in rows} == {1}
    assert len({row["id"] for row in rows}) > 1


def test_a_line_of_a_list_that_names_nothing_adds_nothing():
    st = store(items=["iron helmet"], lists={"l": (0, 100, [("iron helmet", 1)])})
    rows = leveled.expand_entry({"id": "l", "count": 3}, st, 1, leveled.Rng(3))
    # No Each: the line is one roll, and that roll named nothing.
    assert [row["kind"] for row in rows] == [leveled.KIND_NONE]
    assert rows[0]["id"] == "" and rows[0]["why"] == "chance_none" and rows[0]["count"] == 3


def test_a_line_with_a_count_of_zero_rolls_nothing():
    """"if (count == 0) return; //Don't restock with nothing." (addInitialItem of containerstore.cpp)."""
    st = store(items=["iron helmet"], lists={"l": (leveled.LEVI_FLAG_EACH, 0, [("iron helmet", 1)])})
    assert leveled.expand_entry({"id": "l", "count": 0}, st, 1, leveled.Rng(3)) == []
    assert leveled.expand_entry({"id": "iron helmet", "count": 0}, st, 1, leveled.Rng(3)) == []


def test_a_line_of_a_negative_count_rolls_and_keeps_its_sign():
    """addInitialItemImp of containerstore.cpp keeps the sign of the count of the line.

    A negative count is not a mistake in the file: Morrowind.esm writes 1429 of them, and OpenMW hands them
    to addImp, which takes that many of the item out of the container. With Each the line is abs(count) rolls
    of -1, without it one roll of the whole negative count.
    """
    plain = store(items=["iron helmet"], lists={"l": (0, 0, [("iron helmet", 1)])})
    rows = leveled.expand_entry({"id": "l", "count": -4}, plain, 1, leveled.Rng(3))
    assert len(rows) == 1 and rows[0]["count"] == -4 and rows[0]["id"] == "iron helmet"
    each = store(items=["iron helmet"], lists={"l": (leveled.LEVI_FLAG_EACH, 0, [("iron helmet", 1)])})
    rows = leveled.expand_entry({"id": "l", "count": -4}, each, 1, leveled.Rng(3))
    assert len(rows) == 4 and {row["count"] for row in rows} == {-1}
    # A line of one unit is one roll of that unit, with Each or without it.
    assert [row["count"] for row in leveled.expand_entry({"id": "l", "count": -1}, each, 1, leveled.Rng(3))] == [-1]


def test_each_spreads_only_the_list_the_line_names_itself():
    """The spread is the `topLevel` branch of addInitialItemImp.

    A nested list is resolved inside the one roll of getLevelledItem, and the item it rolled is re-added with
    topLevel false: the Each of the inner list never spreads the count of the line over several rolls.
    """
    st = store(items=["iron helmet"],
               lists={"outer": (0, 0, [("inner", 1)]),
                      "inner": (leveled.LEVI_FLAG_EACH, 0, [("iron helmet", 1)])})
    rows = leveled.expand_entry({"id": "outer", "count": 5}, st, 1, leveled.Rng(3))
    assert len(rows) == 1 and rows[0]["count"] == 5 and rows[0]["id"] == "iron helmet"
    assert rows[0]["depth"] == 1


def test_expand_inventory_stacks_the_items_of_one_id_and_keeps_the_order():
    st = store(items=["common_shirt", "iron longsword"],
               lists={"l": (0x0000, 0, [("common_shirt", 1)])})
    inventory = [{"id": "common_shirt", "count": 1}, {"id": "iron longsword", "count": 1},
                 {"id": "common_shirt", "count": 2}, {"id": "l", "count": 4}]
    resolved, picks = leveled.expand_inventory(inventory, st, 1, leveled.Rng(9))
    assert resolved == [{"id": "common_shirt", "count": 7}, {"id": "iron longsword", "count": 1}]
    assert len(picks) == 4


def test_the_seed_of_a_record_is_its_own_and_gives_the_same_bag_twice():
    assert leveled.record_seed("Fargoth") == leveled.fnv1a64("record/fargoth")
    assert leveled.record_seed("Fargoth") == leveled.record_seed("fargoth")
    assert leveled.record_seed("fargoth") != leveled.reference_seed("-2,-9", "1000")
    st = store(items=["iron helmet", "fur boots"],
               lists={"l": (leveled.LEVI_FLAG_EACH, 0, [("iron helmet", 1), ("fur boots", 1)])})
    inventory = [{"id": "l", "count": 6}]
    once = leveled.expand_npc_inventory("Some Rando", inventory, st)
    twice = leveled.expand_npc_inventory("some rando", inventory, st)
    assert once[0] == twice[0]
    assert [row["id"] for row in once[1]] == [row["id"] for row in twice[1]]


# --------------------------------------------------------------------------- the fixture of the C++ test


def fixture():
    """tests/fixtures/runtime/leveled_items.json, the golden file Data/MwLeveledItemsTest.cpp reads."""
    import json

    path = Path(__file__).resolve().parent / "fixtures" / "runtime" / "leveled_items.json"
    return json.loads(path.read_text(encoding="utf-8"))


def fixture_store(data):
    store = leveled.ItemStore()
    for rec in data["items"]:
        store.items[rec["id"].lower()] = rec
    for rec in data["lists"]:
        store.lists[rec["id"].lower()] = rec
    return store


def test_the_fixture_pairs_one_list_with_the_all_levels_flag_and_one_without():
    """The pair the flag is tested on: the same three entries, DATA 0x0002 against DATA 0x0000.

    At level 1 the two agree; at level 6 the flagged list keeps the entries of level 1 as candidates and the
    other one keeps only the entry of level 5. The list carrying 0x01 (Each, the bit that is AllLevels for a
    creature list) behaves like the unflagged one: that is the swap of levelledlist.hpp.
    """
    data = fixture()
    lists = {rec["id"]: rec for rec in data["lists"]}
    flagged, plain, each = lists["ex_i_all"], lists["ex_i_low"], lists["ex_i_each"]
    assert flagged["flags_named"] == {"each": False, "all_levels": True, "other": []}
    assert plain["flags_named"] == {"each": False, "all_levels": False, "other": []}
    assert each["flags_named"] == {"each": True, "all_levels": False, "other": []}
    assert [(e["id"], e["level"]) for e in flagged["entries"]] == [(e["id"], e["level"]) for e in plain["entries"]]
    store = fixture_store(data)

    def picked(rec_id, level):
        return {leveled.pick_item_from_list(store.lists[rec_id], store, level,
                                            leveled.Rng(leveled.record_seed(f"ex_levi_npc_{index:02d}")))["id"]
                for index in range(8)}

    assert picked("ex_i_all", 6) == {"iron helmet", "fur boots", "chitin greaves"}
    assert picked("ex_i_low", 6) == {"chitin greaves"}
    assert picked("ex_i_each", 6) == {"chitin greaves"}
    assert picked("ex_i_all", 1) == picked("ex_i_low", 1) == picked("ex_i_each", 1) == {"iron helmet",
                                                                                       "fur boots"}
    # And the cases of the fixture show it: over the eight references of the pair the flagged list names all
    # three entries at level 6, the unflagged one and the one with the Each bit never leave level 5.
    def from_cases(rec_id, level):
        return {case["id"] for case in data["picks"] if case["list"] == rec_id and case["level"] == level}

    assert from_cases("ex_i_all", 6) == {"iron helmet", "fur boots", "chitin greaves"}
    assert from_cases("ex_i_low", 6) == from_cases("ex_i_each", 6) == {"chitin greaves"}


def test_the_fixture_rolls_the_count_of_a_line_both_ways():
    """One line of a list without Each is one roll for the whole count; with Each, abs(count) rolls of one
    unit of the same sign (addInitialItemImp of containerstore.cpp)."""
    data = fixture()
    cases = {case["npc"]: case for case in data["inventories"]}
    once, every = cases["ex_levi_npc_01"], cases["ex_levi_npc_02"]
    assert [row["list"] for row in once["picks"]] == ["ex_i_two", ""]
    assert once["picks"][0]["count"] == 3 and once["resolved"][0]["count"] == 3
    assert [row["list"] for row in every["picks"]] == ["ex_i_gold"] * 6 + [""]
    assert {row["count"] for row in every["picks"]} == {1}
    assert every["resolved"] == [{"id": "Gold_001", "count": 6}, {"id": "welding soap", "count": 1}]
    # A negative count rolls too, and keeps its sign: one roll of -4 without Each, three rolls of -1 with it.
    minus, minus_each = cases["ex_levi_npc_08"], cases["ex_levi_npc_09"]
    assert [(row["list"], row["count"]) for row in minus["picks"]][:2] == [("ex_i_gold_once", -4), ("", 6)]
    assert minus["resolved"] == [{"id": "Gold_001", "count": -4}, {"id": "common_ring_04", "count": 4}]
    assert [(row["list"], row["count"]) for row in minus_each["picks"]][:3] == [("ex_i_gold", -1)] * 3
    # The Each of a list inside the picked item does not spread the count of the line.
    nested = cases["ex_levi_npc_10"]
    assert [(row["list"], row["count"], row["depth"]) for row in nested["picks"]] == [("ex_i_nested_each", 5, 1)]


def test_the_fixture_covers_every_branch_of_the_item_rule():
    data = fixture()
    kinds = {case["kind"] for case in data["picks"]}
    assert kinds == {leveled.KIND_ITEM, leveled.KIND_NONE, leveled.KIND_FAIL}
    whys = {case["why"] for case in data["picks"]}
    assert whys == {"", "chance_none", "no_entry_for_level", "missing_record", "list_cycle"}
    assert any(case["depth"] for case in data["picks"])
    # The fixture is what the Python rule produced: the same rule over the same records gives it again.
    store = fixture_store(data)
    for case in data["picks"]:
        rng = leveled.Rng(int(case["seed"]))
        got = leveled.pick_item_from_list(store.lists[case["list"].lower()], store, case["level"], rng)
        assert (got["kind"], got["id"], got["why"], got["depth"]) == (case["kind"], case["id"], case["why"],
                                                                     case["depth"])
        assert str(rng.state) == case["state"]
    for case in data["inventories"]:
        rng = leveled.Rng(int(case["seed"]))
        resolved, rows = leveled.expand_inventory(case["inventory"], store, 1, rng)
        assert resolved == case["resolved"]
        assert len(rows) == len(case["picks"])
        assert str(rng.state) == case["state"]


@pytest.mark.data
def test_the_lists_of_morrowind_name_items_and_lists_only(data_dir):
    """The 227 LEVI records of Morrowind.esm: 2676 entries, 198 of them another list, no broken id."""
    store = leveled.ItemStore.from_esm(data_dir / "Morrowind.esm")
    assert len(store.lists) == 227
    entries = sum(len(rec["entries"]) for rec in store.lists.values())
    assert entries == 2676
    nested = sum(1 for rec in store.lists.values() for e in rec["entries"] if e["id"].lower() in store.lists)
    assert nested == 198
    broken = [e["id"] for rec in store.lists.values() for e in rec["entries"]
              if store.kind_of(e["id"]) == ""]
    # One entry of the 2676 names no item: random_imp_armor holds "imperial cuirass", which is a BODY record
    # (the mesh of the part), not the ARMO record "imperial cuirass armor" of the same shop.
    assert broken == ["imperial cuirass"]
    # Each 0x01 in 203 lists, AllLevels 0x02 in 78; 115 lists carry a chance to name nothing.
    assert sum(1 for rec in store.lists.values() if rec["flags"] & leveled.LEVI_FLAG_EACH) == 203
    assert sum(1 for rec in store.lists.values() if rec["flags"] & leveled.LEVI_FLAG_ALL_LEVELS) == 78
    assert sum(1 for rec in store.lists.values() if rec["chance_none"]) == 115
