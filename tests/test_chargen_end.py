"""The end state of character creation (runtime step 26 portion 1).

config/start_after_chargen.json is what the game seeds at a new game (tools/tes3tool/chargen_end.py writes it from
Morrowind.esm). These tests check the file against the ESM: every item, topic, journal index, global and local it
names exists in the file, a local is declared by the script of the record it is keyed by, every value names a line
of a script or of an INFO result script that really holds it, and the start position is where the exit door of the
office puts the player. The last test rebuilds the state with the module, so a file that was not regenerated fails.
"""
from __future__ import annotations

import json
import math
import sys
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / "tools" / "tes3tool"))

import chargen_end  # noqa: E402
import esm_reader  # noqa: E402

CONFIG = REPO / "config" / "start_after_chargen.json"


@pytest.fixture(scope="module")
def state() -> dict:
    assert CONFIG.is_file(), f"{CONFIG} is missing: run tools/tes3tool/chargen_end.py"
    return json.loads(CONFIG.read_text(encoding="utf-8"))


@pytest.fixture(scope="module")
def esm(data_dir) -> Path:
    return data_dir / chargen_end.ESM_NAME


@pytest.fixture(scope="module")
def walk(esm) -> chargen_end.ChargenEnd:
    return chargen_end.ChargenEnd(esm)


def test_shape(state):
    assert state["version"] == chargen_end.VERSION
    assert state["esm"] == chargen_end.ESM_NAME
    for key in ("main_path", "start", "items", "removed_items", "journal", "globals", "locals", "topics",
                "disabled_refs", "enabled_refs"):
        assert key in state, key
    # The main path is written down, and every value says where it came from.
    assert len(state["main_path"]) > 80
    for group in ("items", "journal", "globals", "locals", "topics", "disabled_refs", "enabled_refs",
                  "removed_items"):
        for row in state[group]:
            assert row.get("source"), (group, row)


def test_items_exist_in_the_esm(state, walk):
    ids = [row["id"].lower() for row in state["items"]]
    assert "bk_a1_1_caiuspackage" in ids and "bk_a1_1_directionscaiuscosades" in ids
    assert "gold_001" in ids
    for row in state["items"]:
        # Gold is not a record: OpenMW names the stack gold_001 (containerstore.cpp:140).
        if row["id"].lower() == chargen_end.GOLD_ID.lower():
            assert row["count"] == 87
            continue
        assert row["id"].lower() in walk.objects, row["id"]
    # The papers are taken back: the chain leaves them out of the inventory.
    removed = [row["id"].lower() for row in state["removed_items"]]
    assert "chargen statssheet" in removed
    assert "chargen statssheet" not in ids


def test_topics_exist(state, walk):
    names = [row["id"].lower() for row in state["topics"]]
    assert "caius cosades" in names and "south wall" in names
    for row in state["topics"]:
        assert walk.store.topic(row["id"]) is not None, row["id"]


def test_journal_indices_exist(state, walk):
    rows = {(row["quest"], row["index"]) for row in state["journal"]}
    assert ("A1_1_FindSpymaster", 1) in rows
    for quest, index in rows:
        walk.check_journal(quest, index)


def test_globals_exist(state, walk):
    names = [row["id"].lower() for row in state["globals"]]
    assert "chargenstate" in names and "pcrace" in names
    for row in state["globals"]:
        walk.check_global(row["id"])
    chargen = next(row for row in state["globals"] if row["id"].lower() == "chargenstate")
    assert chargen["value"] == -1
    # The race of the character of config/player.example.json and the value RaceCheck writes for it.
    pc = next(row for row in state["globals"] if row["id"].lower() == "pcrace")
    assert pc["value"] == state["race_values"]["Dark Elf"]
    for race, value in state["race_values"].items():
        assert value == chargen_end.RACE_ORDER[race]


def test_locals_are_declared_by_the_script_of_the_record(state, walk):
    keyed = {(row["ref"].lower(), row["name"].lower()): row for row in state["locals"]}
    # The gate of the papers greeting, the gate of the exit door, the class NPC.
    assert keyed["chargen captain", "state"]["value"] == -1
    assert keyed["chargen exit door", "done"]["value"] == 1
    assert keyed["chargen class", "state"]["value"] == -1
    for row in state["locals"]:
        walk.check_local(row["ref"], row["script"], row["name"])


def test_sources_are_the_lines_they_name(state, walk):
    """Every origin names a line of a script or of an INFO result script that holds the text."""
    for group in ("items", "journal", "globals", "locals", "topics", "disabled_refs", "enabled_refs",
                  "removed_items"):
        for row in state[group]:
            origin = row.get("origin") or {}
            if origin.get("kind") == "script":
                lines = walk.script_lines(origin["name"])
                assert lines[origin["line"] - 1].strip() == origin["text"], row["source"]
            elif origin.get("kind") == "info":
                lines, _ = walk.info_lines(origin["name"])
                assert lines[origin["line"] - 1].strip() == origin["text"], row["source"]
            elif origin.get("kind") == "info_text":
                # A topic the player learns from the text of an answer (addTopicsFromText).
                assert "duties" in (walk.info(origin["name"]).get("text") or "").lower(), row["source"]
            else:
                # Nothing is taken from a bare record: every value names a line of a script or of an answer.
                assert group == "enabled_refs", row["source"]


def test_start_is_where_the_door_puts_the_player(state, esm):
    start = state["start"]
    door = None
    with open(esm, "rb") as f:
        while True:
            rec = esm_reader.read_record(f)
            if not rec:
                break
            if rec[0] != "CELL":
                continue
            name, refs = esm_reader.get_cell_name_and_refs(rec[2])
            if name.lower() != chargen_end.EXIT_DOOR_CELL.lower():
                continue
            for ref in refs:
                if ref["base_id"].lower() == chargen_end.EXIT_DOOR_BASE:
                    door = ref
    assert door is not None, "the office has no exit door"
    assert door["id"] == str(start["from_ref"])
    dest = door["door_dest"]
    for axis in ("x", "y", "z"):
        assert start["pos"][axis] == pytest.approx(dest["pos"][axis])
    assert start["facing_rad"] == pytest.approx(dest["rot"]["z"])
    # No DNAM: the cell is the exterior of the destination position (cellref.cpp:103 reads DNAM only when there).
    assert door.get("door_cell", "") == ""
    assert start["cell"] == f"{math.floor(dest['pos']['x'] / 8192.0)},{math.floor(dest['pos']['y'] / 8192.0)}"
    assert start["from_cell"] == chargen_end.EXIT_DOOR_CELL


def test_the_disabled_refs_are_the_ones_the_chain_leaves(state, walk):
    refs = {row["ref"].lower() for row in state["disabled_refs"]}
    # The boat and the dock are gone, the chargen collision is off, the papers are off the table.
    assert "chargen boat" in refs and "chargen dock guard" in refs
    assert "chargen statssheet" in refs
    for row in state["disabled_refs"]:
        origin = row["origin"]
        assert origin["kind"] in ("script", "info")
    # The class NPC disables the boat things; CharGenDisable disables its own object.
    assert "chargencollision - extra" in refs
    assert walk.script("CharGenDisable")["text"].count("disable") >= 1


def test_the_file_is_what_the_module_builds(esm, state):
    assert chargen_end.build_state(esm) == state
