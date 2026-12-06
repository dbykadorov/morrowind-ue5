"""The leveled creature rule of leveled.py (runtime step 15): the record, the generator, the rule.

The rule itself is getLevelledItem of OpenMW 0.48 (vendor/OpenMW-src/levelledlist.hpp); the generator is ours
(a splitmix64 stream seeded by the cell and the reference), and Data/MwLeveledTest.cpp checks the C++ pair of
them against the fixture tests/fixtures/runtime/leveled_creatures.json that these rules produce.
"""
import struct
from pathlib import Path

import pytest

import leveled


def sub(kind, payload):
    return kind.encode("ascii") + struct.pack("<I", len(payload)) + payload


def lev(name, entries, flags=0x0000, chance_none=0):
    """A LEVC record. The default carries no flag; 0x0001 is CreatureLevList::AllLevels (loadlevlist.hpp)."""
    data = (sub("NAME", name.encode("latin-1") + b"\x00") + sub("DATA", struct.pack("<I", flags))
            + sub("NNAM", bytes([chance_none])) + sub("INDX", struct.pack("<i", len(entries))))
    for entry_id, level in entries:
        data += sub("CNAM", entry_id.encode("latin-1") + b"\x00") + sub("INTV", struct.pack("<h", level))
    return data


def store(**kwargs):
    """A store of ids: creatures=(), lists=() (a name maps to its entries), npcs=()."""
    out = leveled.Store()
    for rec_id in kwargs.get("creatures", ()):
        out.creatures[rec_id.lower()] = {"id": rec_id}
    for rec_id in kwargs.get("npcs", ()):
        out.npcs[rec_id.lower()] = {"id": rec_id}
    for rec_id, entries in kwargs.get("lists", {}).items():
        out.lists[rec_id.lower()] = {"id": rec_id, "flags": entries[0], "chance_none": entries[1],
                                     "entries": [{"id": eid, "level": level} for eid, level in entries[2]]}
    return out


# --------------------------------------------------------------------------- the record


def test_parse_leveled_creature_reads_the_id_the_flags_the_chance_and_the_entries():
    rec = leveled.parse_leveled_creature(lev("ex_crab_lev+0", [("mudcrab", 1), ("guar", 5)],
                                             flags=0x0003, chance_none=25))
    assert rec == {"id": "ex_crab_lev+0", "flags": 3, "chance_none": 25,
                   "entries": [{"id": "mudcrab", "level": 1}, {"id": "guar", "level": 5}]}


def test_parse_leveled_creature_keeps_defaults_without_subrecords():
    assert leveled.parse_leveled_creature(b"") == {"id": "", "flags": 0, "chance_none": 0, "entries": []}


def test_parse_leveled_creature_drops_an_entry_without_a_level():
    data = sub("NAME", b"l\x00") + sub("CNAM", b"x\x00") + sub("CNAM", b"y\x00") + sub("INTV", struct.pack("<h", 2))
    assert leveled.parse_leveled_creature(data)["entries"] == [{"id": "y", "level": 2}]


def test_leveled_flags_names_the_all_levels_bit_of_a_creature_list():
    """loadlevlist.hpp: CreatureLevList::AllLevels is 0x01; the 0x02 an item list uses for it is not one."""
    assert leveled.LEVC_FLAG_ALL_LEVELS == 0x01
    assert leveled.LEVI_FLAG_EACH == 0x01 and leveled.LEVI_FLAG_ALL_LEVELS == 0x02
    assert leveled.leveled_flags(0x0000) == {"all_levels": False, "other": []}
    assert leveled.leveled_flags(0x0001) == {"all_levels": True, "other": []}
    # The all levels bit of an item list stays "other" for a creature list.
    assert leveled.leveled_flags(0x0002) == {"all_levels": False, "other": ["0x0002"]}
    assert leveled.leveled_flags(0x0003) == {"all_levels": True, "other": ["0x0002"]}
    assert leveled.leveled_flags(0x0004)["other"] == ["0x0004"]


# --------------------------------------------------------------------------- the generator


def test_fnv1a64_matches_the_published_vectors():
    """The two vectors the FNV specification publishes for 64 bit FNV-1a, and the step of the loop."""
    assert leveled.fnv1a64("") == 0xCBF29CE484222325
    assert leveled.fnv1a64("a") == 0xAF63DC4C8601EC8C
    # The loop is xor, then multiply, wrapped to 64 bits: the same step the C++ rule takes.
    assert leveled.fnv1a64("ab") == ((leveled.fnv1a64("a") ^ 0x62) * leveled.FNV_PRIME) & leveled.MASK64
    assert leveled.fnv1a64("a") < (1 << 64)


def test_reference_seed_is_the_cell_and_the_reference_and_stays_in_64_bits():
    seed = leveled.reference_seed("-2,-9", "1000")
    assert seed == leveled.fnv1a64("-2,-9/1000")
    assert 0 <= seed < (1 << 64)
    assert leveled.reference_seed("-2,-9", "1000") != leveled.reference_seed("-2,-9", "1001")
    assert leveled.reference_seed("-2,-9", "1000") != leveled.reference_seed("-1,-9", "1000")
    assert leveled.cell_key((-2, -9)) == "-2,-9" and leveled.cell_key(None, "Test Room") == "Test Room"


def test_the_generator_stream_of_a_seed_is_fixed_and_its_rolls_stay_in_range():
    first = leveled.Rng(12345)
    again = leveled.Rng(12345)
    assert [first.next_u64() for _ in range(4)] == [again.next_u64() for _ in range(4)]
    assert all(0 <= value < (1 << 64) for value in [leveled.Rng(7).next_u64() for _ in range(8)])
    gen = leveled.Rng(99)
    for _ in range(200):
        assert 0 <= gen.roll0to99() <= 99
        for count in (1, 2, 3, 6, 100):
            assert 0 <= gen.roll_dice(count) < count
    assert leveled.Rng(1).roll_dice(1) == 0


def test_roll_dice_of_nothing_is_an_error():
    with pytest.raises(leveled.LeveledError):
        leveled.Rng(1).roll_dice(0)


# --------------------------------------------------------------------------- the rule


def test_the_chance_of_the_list_picks_nothing():
    lists = {"l": (0, 100, [("mudcrab", 1)])}
    pick = leveled.resolve_reference("l", store(lists=lists), 1, leveled.Rng(3))
    assert pick["kind"] == leveled.KIND_NONE and pick["why"] == "chance_none" and pick["id"] == ""


def test_only_the_highest_level_the_player_reaches_is_a_candidate():
    lists = {"l": (0x0000, 0, [("mudcrab", 1), ("guar", 1), ("scamp", 5)])}
    for _ in range(20):
        pick = leveled.resolve_reference("l", store(lists=lists, creatures=["mudcrab", "guar", "scamp"]),
                                         1, leveled.Rng(5))
        assert pick["kind"] == leveled.KIND_CREATURE and pick["id"] in ("mudcrab", "guar")
    # At level 6 the highest level the player reaches is 5, so only the scamp is left.
    for _ in range(20):
        pick = leveled.resolve_reference("l", store(lists=lists, creatures=["mudcrab", "guar", "scamp"]),
                                         6, leveled.Rng(5))
        assert pick["kind"] == leveled.KIND_CREATURE and pick["id"] == "scamp"


def test_the_all_levels_flag_keeps_every_entry_the_player_reaches():
    lists = {"l": (0x0001, 0, [("mudcrab", 1), ("guar", 1), ("scamp", 5)])}
    seen = set()
    for index in range(40):
        pick = leveled.resolve_reference("l", store(lists=lists, creatures=["mudcrab", "guar", "scamp"]),
                                         1, leveled.Rng(index))
        assert pick["kind"] == leveled.KIND_CREATURE
        # An entry above the player is out even with the flag: OpenMW asks playerLevel >= mLevel first.
        assert pick["id"] in ("mudcrab", "guar")
        seen.add(pick["id"])
    assert seen == {"mudcrab", "guar"}


def test_the_all_levels_bit_of_an_item_list_does_nothing_in_a_creature_list():
    """ItemLevList::AllLevels is 0x02; a creature list reads its flag as 0x01, so 0x02 changes nothing."""
    entries = [("mudcrab", 1), ("guar", 1), ("scamp", 5)]
    st = store(lists={"l": (0x0002, 0, entries)}, creatures=["mudcrab", "guar", "scamp"])
    for _ in range(20):
        pick = leveled.resolve_reference("l", st, 6, leveled.Rng(5))
        assert pick["kind"] == leveled.KIND_CREATURE and pick["id"] == "scamp"
    # The same list with the creature bit set gives every entry the player reaches.
    flagged = store(lists={"l": (0x0001, 0, entries)}, creatures=["mudcrab", "guar", "scamp"])
    seen = {leveled.resolve_reference("l", flagged, 6, leveled.Rng(index))["id"] for index in range(40)}
    assert seen == {"mudcrab", "guar", "scamp"}


def test_a_list_whose_entries_all_stand_above_the_player_picks_nothing():
    lists = {"l": (0x0000, 0, [("scamp", 5), ("guar", 7)])}
    pick = leveled.resolve_reference("l", store(lists=lists, creatures=["scamp", "guar"]),
                                     1, leveled.Rng(11))
    assert pick["kind"] == leveled.KIND_NONE and pick["why"] == "no_entry_for_level"
    assert leveled.resolve_reference("l", store(lists=lists, creatures=["scamp", "guar"]),
                                     7, leveled.Rng(11))["kind"] == leveled.KIND_CREATURE


def test_an_entry_of_level_0_stays_a_candidate_below_the_other_entries():
    """OpenMW starts the highest level it found at 0 and only moves it up, so a level 0 entry is a candidate."""
    lists = {"l": (0x0000, 0, [("slaughterfish", 0), ("scamp", 5)])}
    pick = leveled.resolve_reference("l", store(lists=lists, creatures=["slaughterfish", "scamp"]),
                                     1, leveled.Rng(4))
    assert pick["kind"] == leveled.KIND_CREATURE and pick["id"] == "slaughterfish"


def test_an_empty_list_picks_nothing():
    pick = leveled.resolve_reference("l", store(lists={"l": (0x0000, 0, [])}), 1, leveled.Rng(4))
    assert pick["kind"] == leveled.KIND_NONE and pick["why"] == "no_entry_for_level"


def test_a_nested_list_is_resolved_with_the_same_generator():
    lists = {"outer": (0x0000, 0, [("inner", 1), ("guar", 1)]), "inner": (0x0000, 0, [("mudcrab", 1)])}
    where = {}
    for index in range(40):
        pick = leveled.resolve_reference("outer", store(lists=lists, creatures=["mudcrab", "guar"]),
                                         1, leveled.Rng(index))
        assert pick["kind"] == leveled.KIND_CREATURE
        where[pick["id"]] = pick["depth"]
    assert where == {"mudcrab": 1, "guar": 0}


def test_a_list_entry_that_names_a_npc_record_names_an_actor_of_its_own():
    """The cattle of the vampire lairs of Morrowind.esm are NPC_ records inside a LEVC list."""
    lists = {"in_vamp_cattle_aun": (0x0000, 0, [("cattle_red_m01", 1)])}
    pick = leveled.resolve_reference("in_vamp_cattle_aun", store(lists=lists, npcs=["cattle_red_m01"]),
                                     1, leveled.Rng(2))
    assert pick["kind"] == leveled.KIND_NPC and pick["id"] == "cattle_red_m01"


def test_a_list_entry_that_names_no_record_fails():
    lists = {"l": (0x0000, 0, [("no_such_creature", 1)])}
    pick = leveled.resolve_reference("l", store(lists=lists), 1, leveled.Rng(2))
    assert pick["kind"] == leveled.KIND_FAIL and pick["why"] == "missing_record" and pick["id"] == "no_such_creature"


def test_a_list_that_names_itself_stops_instead_of_recurring_for_ever():
    lists = {"l": (0x0000, 0, [("l", 1)])}
    pick = leveled.resolve_reference("l", store(lists=lists), 1, leveled.Rng(2))
    assert pick["kind"] == leveled.KIND_FAIL and pick["why"] == "list_cycle"
    assert pick["depth"] == leveled.MAX_LIST_DEPTH - 1


def test_a_reference_to_a_creature_is_that_creature_and_an_unknown_id_fails():
    st = store(creatures=["mudcrab"])
    assert leveled.resolve_reference("mudcrab", st, 1, leveled.Rng(0)) == {
        "kind": leveled.KIND_CREATURE, "id": "mudcrab", "why": "", "depth": 0}
    failed = leveled.resolve_reference("nobody", st, 1, leveled.Rng(0))
    assert failed["kind"] == leveled.KIND_FAIL and failed["why"] == "no_record"


def test_the_same_reference_gives_the_same_creature_and_two_references_differ():
    lists = {"l": (0x0000, 0, [("mudcrab", 1), ("guar", 1), ("scamp", 1), ("rat", 1)])}
    st = store(lists=lists, creatures=["mudcrab", "guar", "scamp", "rat"])
    once = leveled.resolve_cell_reference("-2,-9", "1000", "l", st)
    twice = leveled.resolve_cell_reference("-2,-9", "1000", "l", st)
    assert once == twice
    assert once["state"] == twice["state"]
    # Over the references of one cell the picks spread out: the seed is not the cell alone.
    picks = {leveled.resolve_cell_reference("-2,-9", str(1000 + i), "l", st)["id"] for i in range(12)}
    assert len(picks) > 1


def test_the_level_of_a_new_game_is_one():
    assert leveled.PLAYER_LEVEL_NEW_GAME == 1


# --------------------------------------------------------------------------- the fixture of the C++ test


def fixture():
    """tests/fixtures/runtime/leveled_creatures.json, the golden file Data/MwLeveledTest.cpp reads."""
    import json

    path = Path(__file__).resolve().parent / "fixtures" / "runtime" / "leveled_creatures.json"
    return json.loads(path.read_text(encoding="utf-8"))


def fixture_store(data):
    store = leveled.Store()
    for rec in data["creatures"]:
        store.creatures[rec["id"].lower()] = rec
    for rec in data["lists"]:
        store.lists[rec["id"].lower()] = rec
    for rec in data["npcs"]:
        store.npcs[rec["id"].lower()] = rec
    return store


def test_the_fixture_pairs_one_list_with_the_all_levels_flag_and_one_without():
    """The pair the flag is tested on: the same three entries, DATA 0x0001 against DATA 0x0000.

    At level 1 the two agree (every entry the player reaches has level 1); at level 6 the flagged list keeps
    the entries of level 1 as candidates and the other one keeps only the entry of level 5.
    """
    data = fixture()
    lists = {rec["id"]: rec for rec in data["lists"]}
    flagged, plain = lists["ex_all_lev+0"], lists["ex_low_lev+0"]
    assert flagged["flags"] == 0x0001 and flagged["flags_named"]["all_levels"] is True
    assert plain["flags"] == 0x0000 and plain["flags_named"]["all_levels"] is False
    assert [(e["id"], e["level"]) for e in flagged["entries"]] == [(e["id"], e["level"]) for e in plain["entries"]]
    store = fixture_store(data)
    assert ({leveled.resolve_reference("ex_all_lev+0", store, 1, leveled.Rng(seed))["id"] for seed in range(40)}
            == {leveled.resolve_reference("ex_low_lev+0", store, 1, leveled.Rng(seed))["id"]
                for seed in range(40)} == {"mudcrab", "guar"})
    assert ({leveled.resolve_reference("ex_all_lev+0", store, 6, leveled.Rng(seed))["id"] for seed in range(40)}
            == {"mudcrab", "guar", "scamp"})
    assert ({leveled.resolve_reference("ex_low_lev+0", store, 6, leveled.Rng(seed))["id"] for seed in range(40)}
            == {"scamp"})
    # The all levels bit of an item list (0x02) is no creature flag: that list reads as an unflagged one.
    assert lists["ex_item_flag_lev+0"]["flags_named"] == {"all_levels": False, "other": ["0x0002"]}
    assert ({leveled.resolve_reference("ex_item_flag_lev+0", store, 6, leveled.Rng(seed))["id"]
             for seed in range(40)} == {"scamp"})
    # And the cases of the fixture show it: over the twelve references of the pair the flagged list names all
    # three entries at level 6, the unflagged one and the one with the item bit never leave level 5.
    def picked(base, level):
        return {case["id"] for case in data["cases"] if case["base_id"] == base and case["level"] == level}

    assert picked("ex_all_lev+0", 6) == {"mudcrab", "guar", "scamp"}
    assert picked("ex_low_lev+0", 6) == {"scamp"}
    assert picked("ex_item_flag_lev+0", 6) == {"scamp"}


# --------------------------------------------------------------------------- over the game's ESM


@pytest.fixture(scope="module")
def walk(data_dir):
    import leveled_creatures

    return leveled_creatures.walk(data_dir / "Morrowind.esm")


@pytest.mark.data
def test_every_creature_reference_of_morrowind_resolves(walk):
    """The counts of runtime/cache/reports/leveled_creatures.txt: no reference of the file fails."""
    assert walk["refs"] == 7215
    assert walk["direct"] == 863
    kinds = walk["kinds"]
    assert kinds[leveled.KIND_CREATURE] == 3864
    assert kinds[leveled.KIND_NONE] == 3326
    assert kinds[leveled.KIND_NPC] == 25
    assert kinds[leveled.KIND_FAIL] == 0
    assert sum(kinds.values()) == walk["refs"]
    assert walk["whys"] == {"chance_none": 2089, "no_entry_for_level": 1237}
    # Morrowind.esm holds no creature list inside a creature list, and 215 creatures end up in a cell.
    assert not walk["nested"]
    assert len(walk["picked"]) == 215
    # 101 of the 116 creature lists carry the all levels flag (DATA 0x01), but at level 1 it changes the
    # candidates of none of them: no entry of the file stands below level 1.
    assert walk["store"]["lists"] == 116
    assert walk["store"]["lists_all_levels"] == 101
    assert walk["flag_lists"] == 0
    assert walk["flag_refs"] == 0


@pytest.mark.data
def test_the_report_of_the_walk_reads_as_a_report(walk):
    import leveled_creatures

    text = leveled_creatures.render(walk)
    for line in ("creature_references=7215", "resolve_to_creature=3864", "resolve_to_none=3326",
                 "resolve_to_npc=25", "failed=0"):
        assert line in text
    assert "LEVC with the all levels flag (DATA bit 0x01)=101" in text
    assert "lists whose candidates the flag changes at this level=0" in text
    assert "ex_shore_mudcrab" in text and "slaughterfish_small" in text
