"""The dialogue records and the speaker filter of dialogue.py (roadmap stage 4).

The records are the ones loaddial.cpp and loadinfo.cpp of OpenMW 0.48 read; the conditions are named by
selectwrapper.cpp and answered the way filter.cpp answers them. The data tests walk Morrowind.esm and check
the numbers of runtime/cache/reports/dialogue_survey.json, including what Fargoth greets the fixed first-scene
player with at journal index 0.
"""
import struct

import pytest

import dialogue


def sub(kind, payload):
    return kind.encode("ascii") + struct.pack("<I", len(payload)) + payload


def dial(name, rec_type, deleted=False):
    data = sub("NAME", name.encode("latin-1") + b"\x00")
    if deleted:
        data += sub("DELE", b"\x00\x00\x00")
    else:
        data += sub("DATA", bytes([rec_type]))
    return data


def info(rec_id, prev="", next_id="", text="", conditions=(), **fields):
    """An INFO record. conditions are (rule, value) pairs, an int for INTV or a float for FLTV."""
    data = (sub("INAM", rec_id.encode("latin-1") + b"\x00")
            + sub("PNAM", prev.encode("latin-1") + b"\x00")
            + sub("NNAM", next_id.encode("latin-1") + b"\x00"))
    data += sub("DATA", struct.pack("<ii4b", fields.get("unknown1", 0), fields.get("disposition", 0),
                                    fields.get("rank", -1), fields.get("gender", -1),
                                    fields.get("pc_rank", -1), 0))
    for kind, key in (("ONAM", "actor"), ("RNAM", "race"), ("CNAM", "klass"), ("FNAM", "faction"),
                      ("ANAM", "cell"), ("DNAM", "pc_faction"), ("SNAM", "sound"),
                      ("BNAM", "result_script")):
        if fields.get(key):
            data += sub(kind, fields[key].encode("latin-1") + b"\x00")
    if text:
        data += sub("NAME", text.encode("latin-1") + b"\x00")
    for rule, value in conditions:
        data += sub("SCVR", rule.encode("latin-1") + b"\x00")
        if isinstance(value, float):
            data += sub("FLTV", struct.pack("<f", value))
        else:
            data += sub("INTV", struct.pack("<i", value))
    for kind in ("QSTN", "QSTF", "QSTR"):
        if fields.get("quest") == kind:
            data += sub(kind, b"\x01")
    if fields.get("deleted"):
        data += sub("DELE", b"\x00\x00\x00")
    return data


# --------------------------------------------------------------------------- DIAL


def test_parse_dialogue_reads_the_id_and_the_type_by_name():
    """loaddial.hpp: Topic 0, Voice 1, Greeting 2, Persuasion 3, Journal 4."""
    for rec_type, name in ((0, "topic"), (1, "voice"), (2, "greeting"), (3, "persuasion"), (4, "journal")):
        parsed = dialogue.parse_dialogue(dial("ring", rec_type))
        assert parsed == {"id": "ring", "type": rec_type, "deleted": False, "type_name": name}


def test_parse_dialogue_of_a_deleted_topic_has_no_type():
    parsed = dialogue.parse_dialogue(dial("ring", 0, deleted=True))
    assert parsed["type"] == -1 and parsed["type_name"] == "unknown" and parsed["deleted"]


# --------------------------------------------------------------------------- INFO


def test_parse_info_reads_the_chain_the_filters_and_the_text():
    data = info("42", prev="41", next_id="43", text="Hello there.", actor="fargoth", race="Wood Elf",
                klass="Commoner", faction="Thieves Guild", cell="Seyda Neen", pc_faction="Thieves Guild",
                sound="fargoth01", result_script="moddisposition 5", rank=2, gender=0, pc_rank=3,
                disposition=40)
    parsed = dialogue.parse_info(data)
    assert parsed["id"] == "42" and parsed["prev"] == "41" and parsed["next"] == "43"
    assert parsed["actor"] == "fargoth" and parsed["race"] == "Wood Elf" and parsed["class"] == "Commoner"
    assert parsed["faction"] == "Thieves Guild" and not parsed["faction_less"]
    assert parsed["cell"] == "Seyda Neen" and parsed["pc_faction"] == "Thieves Guild"
    assert parsed["sound"] == "fargoth01" and parsed["text"] == "Hello there."
    assert parsed["result_script"] == "moddisposition 5"
    # The DATA ints and the four signed bytes of loadinfo.hpp.
    assert parsed["disposition"] == 40 and parsed["rank"] == 2 and parsed["pc_rank"] == 3
    assert parsed["gender"] == 0


def test_parse_info_keeps_both_names_of_the_data_union():
    """One int stands for the disposition of a response and the journal index of a journal entry."""
    parsed = dialogue.parse_info(info("1", disposition=100))
    assert parsed["disposition"] == 100 and parsed["journal_index"] == 100


def test_parse_info_reads_every_condition_and_its_value_subrecord():
    """An SCVR is the rule string; its value is the INTV or FLTV subrecord right behind it."""
    parsed = dialogue.parse_info(info("1", conditions=[("04JX3MS_FargothRing", 10),
                                                       ("02sX4fargothwalk", 1.5)]))
    first, second = parsed["conditions"]
    assert first["function"] == "Function_Journal" and first["compare"] == ">="
    assert first["name"] == "MS_FargothRing" and first["value"] == 10 and first["value_type"] == "int"
    assert second["function"] == "Function_Global" and second["compare"] == "<"
    assert second["name"] == "fargothwalk" and second["value_type"] == "float"
    assert round(second["value"], 5) == 1.5


def test_parse_info_reads_the_factionless_marker_the_quest_flags_and_the_deletion():
    assert dialogue.parse_info(info("1", faction="FFFF"))["faction_less"] is True
    for kind, name in (("QSTN", "name"), ("QSTF", "finished"), ("QSTR", "restart")):
        assert dialogue.parse_info(info("1", quest=kind))["quest_status"] == name
    assert dialogue.parse_info(info("1", deleted=True))["deleted"] is True


def test_parse_info_without_subrecords_keeps_the_defaults():
    parsed = dialogue.parse_info(b"")
    assert parsed["id"] == "" and parsed["conditions"] == []
    # -1 is "no requirement" for rank, gender and PC rank (loadinfo.hpp DATAstruct).
    assert (parsed["rank"], parsed["gender"], parsed["pc_rank"]) == (-1, -1, -1)
    assert parsed["quest_status"] == "none" and parsed["faction_less"] is False


# --------------------------------------------------------------------------- the SCVR rule


def test_parse_select_rule_splits_the_five_characters_and_the_name():
    rule = dialogue.parse_select_rule("04JX3MS_FargothRing")
    assert rule["unknown"] == "0" and rule["type"] == "4" and rule["tag"] == "JX"
    assert rule["compare"] == ">=" and rule["name"] == "MS_FargothRing"
    assert rule["function"] == "Function_Journal" and rule["index"] is None


def test_parse_select_rule_names_the_function_of_a_type_one_rule():
    """decodeFunction: the two characters after the type are a decimal function index."""
    assert dialogue.parse_select_rule("01500")["function"] == "Function_Choice"
    assert dialogue.parse_select_rule("01630")["function"] == "Function_TalkedToPc"
    assert dialogue.parse_select_rule("01075")["function"] == "Function_PcHealthPercent"
    assert dialogue.parse_select_rule("01390")["function"] == "Function_PcExpelled"
    assert dialogue.parse_select_rule("91990")["function"] == "Function_False"


def test_parse_select_rule_names_the_direct_types_of_getfunction():
    for char, function in (("2", "Function_Global"), ("3", "Function_Local"), ("4", "Function_Journal"),
                           ("5", "Function_Item"), ("6", "Function_Dead"), ("7", "Function_NotId"),
                           ("8", "Function_NotFaction"), ("9", "Function_NotClass"), ("A", "Function_NotRace"),
                           ("B", "Function_NotCell"), ("C", "Function_NotLocal")):
        rule = dialogue.parse_select_rule("0" + char + "sX0some_name")
        assert rule["function"] == function
        assert rule["name"] == "some_name"
    assert dialogue.parse_select_rule("0ZsX0x")["function"] == "Function_None"


def test_parse_select_rule_carries_the_argument_of_a_function_index():
    """getArgument: the dynamic stat, the attribute, the skill and the AI setting an index stands for."""
    for index, argument in ((8, 1), (9, 2), (64, 0)):
        assert dialogue.parse_select_rule(f"01{index:02d}0")["argument"] == argument
    for index in (10, 51, 52, 53, 54, 55, 56, 57):
        rule = dialogue.parse_select_rule(f"01{index:02d}0")
        assert rule["function"] == "Function_PcAttribute"
        assert rule["argument"] == (0 if index == 10 else index - 50)
    for index in (11, 12, 37):
        rule = dialogue.parse_select_rule(f"01{index:02d}0")
        assert rule["function"] == "Function_PcSkill" and rule["argument"] == index - 11
    for index, argument in ((67, 1), (68, 0), (69, 3), (70, 2)):
        rule = dialogue.parse_select_rule(f"01{index:02d}0")
        assert rule["function"] == "Function_AiSetting" and rule["argument"] == argument


def test_select_type_names_how_filter_cpp_reads_the_value():
    assert dialogue.select_type("Function_Journal") == "integer"
    assert dialogue.select_type("Function_Global") == "numeric"
    assert dialogue.select_type("Function_SameRace") == "boolean"
    assert dialogue.select_type("Function_NotCell") == "inverted"
    assert dialogue.select_type("Function_None") == "none"


def test_select_compare_implements_the_six_compare_characters():
    assert dialogue.select_compare("==", 3, 3) and dialogue.select_compare("!=", 3, 4)
    assert dialogue.select_compare(">", 4, 3) and dialogue.select_compare(">=", 3, 3)
    assert dialogue.select_compare("<", 2, 3) and dialogue.select_compare("<=", 3, 3)
    assert not dialogue.select_compare(">=", 2, 3)
    with pytest.raises(dialogue.DialogueError):
        dialogue.select_compare("?", 1, 1)


# --------------------------------------------------------------------------- the INFO chain


def test_the_report_text_prints_the_counts_the_conditions_and_the_journal():
    """The txt of the survey is the same facts as the json, in the order they are read."""
    infos = [dialogue.parse_info(info("a", conditions=[("04JX3MS_FargothRing", 10)])),
             dialogue.parse_info(info("b"))]
    out = {"files": {"Morrowind.esm": {"dial": 2, "info": 2}},
           "conditions": {"Morrowind.esm": dialogue.condition_rows(infos)},
           "scene": {"npc_count": 1, "info_count": 2, "own_info_count": 1,
                     "conditions": dialogue.condition_rows(infos),
                     "own_conditions": dialogue.condition_rows(infos[:1])},
           "first_scene": {"info_count": 2, "conditions": dialogue.condition_rows(infos),
                           "needs": ["Function_Journal"], "needs_unsupported": []},
           "fargoth": {"actor": "fargoth", "topic_count": 1, "info_count": 1,
                       "topics": [{"id": "ring", "type": "topic", "infos": 1, "mine": 1, "any_actor": 0,
                                   "rows": [dialogue.info_row(infos[0])]}]},
           "journal": {"id": "MS_FargothRing", "indexes": [10],
                       "entries": [dialogue.info_row(infos[0])]},
           "greetings": {"actor": "fargoth", "speaker": {"race": "Wood Elf", "disposition": 50},
                         "player": {"race": "Dark Elf", "female": False, "cell": "Seyda Neen"},
                         "suitable": [{"topic": "Greeting 5", **dialogue.info_row(infos[0])}],
                         "suitable_strict": [{"topic": "Greeting 5", **dialogue.info_row(infos[0])}],
                         "first_topic": "Greeting 1", "first_topic_strict": "Greeting 5",
                         "unsupported": {"Function_Global": 1}}}
    text = dialogue.report_text(out)
    assert "Morrowind.esm: dial=2 info=2" in text
    assert "Function_Journal: 1" in text
    assert "needs: Function_Journal" in text
    assert "[topic] ring: 1 of 1 INFOs" in text
    assert "Function_Journal >= 10 (MS_FargothRing)" in text
    assert "journal MS_FargothRing: indexes [10]" in text
    assert "a Dark Elf male in Seyda Neen" in text
    assert "the greeting the filter decides: Greeting 5" in text
    assert "the first suitable INFO, with the conditions this filter cannot answer left passing: Greeting 1" in text


def test_info_order_of_the_first_file_keeps_the_order_of_that_file():
    """loaddial.cpp line 81: with merge false - the flag of the first file of the load order, esmstore.cpp:176
    `esm.getIndex() != 0` - every record goes to the end of the list, so the file decides the order."""
    a = dialogue.parse_info(info("a"))
    b = dialogue.parse_info(info("b", prev="a"))
    c = dialogue.parse_info(info("c", prev="b"))
    # A chain the file writes back to front: nothing is moved, because readInfo only appends here.
    assert [row["id"] for row in dialogue.info_order([c, b, a], merge=False)] == ["c", "b", "a"]
    assert [row["id"] for row in dialogue.info_order([a, c, b], merge=False)] == ["a", "c", "b"]
    # A record with no PNAM that is not the first one stays where the file wrote it: it does not go to the
    # front here, which is what the ring topic of the dialogue fixture shows.
    tail = dialogue.parse_info(info("d"))
    assert [row["id"] for row in dialogue.info_order([a, b, c, tail], merge=False)] == ["a", "b", "c", "d"]
    # A repeated id of one file is inserted twice, as line 84 does, and the lookup keeps the newer record.
    again = dialogue.parse_info(info("b", prev="a", text="twice"))
    assert [(row["id"], row["text"]) for row in dialogue.info_order([a, b, again], merge=False)] == [
        ("a", ""), ("b", ""), ("b", "twice")]


def test_info_order_of_a_later_file_follows_the_prev_chain():
    """loaddial.cpp readInfo with merge true: a record with no PNAM goes to the front, the others behind
    the record their PNAM names."""
    first = dialogue.parse_info(info("a"))
    second = dialogue.parse_info(info("b", prev="a"))
    third = dialogue.parse_info(info("c", prev="a"))
    # Both name a, so each goes right behind it: the last one read stands closest to the record it names.
    assert [row["id"] for row in dialogue.info_order([first, second, third], merge=True)] == ["a", "c", "b"]
    # A record that names a previous one written later keeps its place: the previous is not in the list yet.
    lone = dialogue.parse_info(info("z", prev="q"))
    assert [row["id"] for row in dialogue.info_order([lone], merge=True)] == ["z"]
    # A record with no PNAM that is not the first one goes to the front of the list (loaddial.cpp 116-117).
    front = dialogue.parse_info(info("c"))
    assert [row["id"] for row in dialogue.info_order([first, second, front], merge=True)] == ["c", "a", "b"]


def test_info_order_of_a_chain_the_file_does_not_write_in_order():
    """A chain read back to front: readInfo builds a list out of it, it does not give up on it."""
    a = dialogue.parse_info(info("a"))
    b = dialogue.parse_info(info("b", prev="a"))
    c = dialogue.parse_info(info("c", prev="b"))
    # With merge true c names nothing yet and b names nothing yet, so both go to the end; a has no PNAM and
    # goes to the front. Nothing moves a record behind its previous afterwards: readInfo only places a
    # record when it reads it.
    assert [row["id"] for row in dialogue.info_order([c, b, a], merge=True)] == ["a", "c", "b"]
    # The same chain written so that each previous is already there: every record goes right behind it.
    # This is the chain the C++ test of Tests/MwDialogueTest.cpp builds the same way and expects a, b, c.
    assert [row["id"] for row in dialogue.info_order([a, c, b], merge=True)] == ["a", "b", "c"]
    # The same chain of the first file of the load order: the file order, in both writings.
    assert [row["id"] for row in dialogue.info_order([c, b, a], merge=False)] == ["c", "b", "a"]
    assert [row["id"] for row in dialogue.info_order([a, c, b], merge=False)] == ["a", "c", "b"]


def test_info_order_moves_a_record_a_later_file_re_links():
    """A later file that gives a record another PNAM moves it; one that repeats the PNAM does not."""
    a = dialogue.parse_info(info("a"))
    c = dialogue.parse_info(info("c", prev="b", text="first file"))
    b = dialogue.parse_info(info("b", prev="a"))
    # The three records of the first file: the order of that file, whatever the PNAMs name.
    assert [(row["id"], row["text"]) for row in dialogue.info_order([a, c, b], merge=False)] == [
        ("a", ""), ("c", "first file"), ("b", "")]
    # The record c of the later file names a instead of b: it is taken out of the list and put behind a.
    # The same expectation is in Tests/MwDialogueTest.cpp as "re-linked behind a" and "the new record".
    again = dialogue.parse_info(info("c", prev="a", text="later file"))
    assert [(row["id"], row["text"]) for row in dialogue.info_order([a, c, b, again],
                                                                    merge=[False, False, False, True])] == [
        ("a", ""), ("c", "later file"), ("b", "")]
    # The record b of the later file keeps its PNAM, so it only replaces the record where it stands.
    edited = dialogue.parse_info(info("b", prev="a", text="edited"))
    assert [(row["id"], row["text"]) for row in dialogue.info_order([a, c, b, again, edited],
                                                                    merge=[False, False, False, True, True])] == [
        ("a", ""), ("c", "later file"), ("b", "edited")]
    # A record with no PNAM that a later file adds goes to the front of the list: that is the ring5 of the
    # dialogue fixture, which Data/MwDialogue.cpp AddInfo has to put in front of the INFOs of the base file.
    added = dialogue.parse_info(info("d"))
    assert [row["id"] for row in dialogue.info_order([a, c, b, added],
                                                     merge=[False, False, False, True])] == ["d", "a", "c", "b"]


@pytest.mark.data
def test_the_info_chain_of_morrowind_is_already_in_file_order(morrowind):
    """No topic of Morrowind.esm is reordered by info_order: the file writes each chain in order."""
    for key in morrowind.order:
        infos = morrowind.dialogues[key]["infos"]
        assert [row["id"] for row in dialogue.info_order(infos)] == [row["id"] for row in infos]


# --------------------------------------------------------------------------- the speaker filter


def speaker(**kwargs):
    kwargs.setdefault("rec_id", "fargoth")
    kwargs.setdefault("race", "Wood Elf")
    kwargs.setdefault("class_name", "Commoner")
    return dialogue.Speaker(**kwargs)


def player(**kwargs):
    kwargs.setdefault("race", "Dark Elf")
    return dialogue.Player(**kwargs)


def test_test_actor_wants_the_actor_the_info_names():
    row = dialogue.parse_info(info("1", actor="fargoth"))
    assert dialogue.test_actor(row, speaker())
    assert not dialogue.test_actor(row, speaker(rec_id="arrille"))


def test_an_info_that_names_no_actor_is_closed_to_a_creature():
    """filter.cpp: "Creatures must not have topics aside of those specific to their id"."""
    row = dialogue.parse_info(info("1"))
    assert dialogue.test_actor(row, speaker())
    assert not dialogue.test_actor(row, speaker(rec_id="scamp", is_npc=False))


def test_test_actor_checks_the_race_the_class_and_the_faction_rank():
    assert dialogue.test_actor(dialogue.parse_info(info("1", race="Wood Elf")), speaker())
    assert not dialogue.test_actor(dialogue.parse_info(info("1", race="Dark Elf")), speaker())
    assert not dialogue.test_actor(dialogue.parse_info(info("1", klass="Servant")), speaker())
    with_faction = dialogue.parse_info(info("1", faction="Thieves Guild", rank=3))
    assert not dialogue.test_actor(with_faction, speaker())
    assert dialogue.test_actor(with_faction, speaker(faction="Thieves Guild", rank=3))
    assert not dialogue.test_actor(with_faction, speaker(faction="Thieves Guild", rank=2))
    # A rank with no faction names the rank of the actor in its own faction.
    rank_only = dialogue.parse_info(info("1", rank=2))
    assert dialogue.test_actor(rank_only, speaker(faction="Thieves Guild", rank=2))
    assert not dialogue.test_actor(rank_only, speaker(faction="Thieves Guild", rank=1))


def test_test_actor_factionless_wants_an_actor_of_no_faction():
    row = dialogue.parse_info(info("1", faction="FFFF"))
    assert dialogue.test_actor(row, speaker())
    assert not dialogue.test_actor(row, speaker(faction="Thieves Guild"))


def test_test_actor_gender_wants_the_sex_the_info_names():
    """The DATA gender is 0 for a male INFO and 1 for a female one; -1 asks for nothing."""
    male = dialogue.parse_info(info("1", gender=0))
    female = dialogue.parse_info(info("1", gender=1))
    assert dialogue.test_actor(male, speaker(female=False))
    assert not dialogue.test_actor(male, speaker(female=True))
    assert dialogue.test_actor(female, speaker(female=True))
    assert not dialogue.test_actor(female, speaker(female=False))
    assert dialogue.test_actor(dialogue.parse_info(info("1")), speaker(female=True))


def test_test_player_checks_the_pc_faction_rank_and_the_cell_prefix():
    row = dialogue.parse_info(info("1", pc_faction="Thieves Guild", pc_rank=2))
    assert not dialogue.test_player(row, player(), speaker())
    assert dialogue.test_player(row, player(faction_ranks={"thieves guild": 3}), speaker())
    assert not dialogue.test_player(row, player(faction_ranks={"thieves guild": 1}), speaker())
    # A PC rank with no PC faction uses the faction of the speaker.
    rank_only = dialogue.parse_info(info("1", pc_rank=2))
    assert not dialogue.test_player(rank_only, player(), speaker())
    assert dialogue.test_player(rank_only, player(faction_ranks={"thieves guild": 2}),
                                speaker(faction="Thieves Guild"))
    cell = dialogue.parse_info(info("1", cell="Seyda Neen"))
    assert dialogue.test_player(cell, player(cell="Seyda Neen, Census Office"), speaker())
    assert not dialogue.test_player(cell, player(cell="Gnaar Mok"), speaker())


def test_a_pc_faction_the_player_never_joined_has_no_rank_at_all():
    """Filter::testPlayer, filter.cpp:113-123: the faction must be in the map of the player.

    The greeting INFO 2350315055279237208 of the chargen boat guard ("You're out of uniform") names the DNAM
    faction "Imperial Legion" with DATA pc_rank -1. A player that never joined the Legion is not in the map, so
    the INFO is closed to it; rank 0, the lowest rank of a member, opens it.
    """
    row = dialogue.parse_info(info("1", pc_faction="Imperial Legion"))
    guard = speaker(faction="Imperial Legion", rank=1)
    assert not dialogue.test_player(row, player(), guard)
    assert dialogue.test_player(row, player(faction_ranks={"imperial legion": 0}), guard)


def test_faction_rank_diff_counts_a_factionless_player_as_no_rank():
    """Filter::getFactionRank and Function_FactionRankDiff, filter.cpp:398-408: `rank - npcRank`.

    The SCVR '01475' of that same INFO asks for the difference of the rank of the player in the faction of the
    speaker and the rank of the speaker, compared with '<=' 1. The player of the chargen ship is in no faction,
    which is -1 and not 0, so against a rank 1 guard the answer is -2; the compare characters '>=' -2 and '>=' -1
    pin that value.
    """
    guard = speaker(faction="Imperial Legion", rank=1)
    assert player().rank_in("Imperial Legion") == -1
    condition = lambda wanted: dialogue.parse_info(info("1", conditions=[("01473", wanted)]))["conditions"][0]
    assert dialogue.test_condition(condition(-2), guard, player(), dialogue.State())[0]
    assert not dialogue.test_condition(condition(-1), guard, player(), dialogue.State())[0]
    # A member of the faction answers with its own rank.
    officer = player(faction_ranks={"imperial legion": 3})
    assert dialogue.test_condition(condition(2), guard, officer, dialogue.State())[0]
    assert not dialogue.test_condition(condition(3), guard, officer, dialogue.State())[0]


def test_test_disposition_refuses_a_low_disposition_and_inverts_for_a_service():
    row = dialogue.parse_info(info("1", disposition=30))
    assert dialogue.test_disposition(row, speaker(disposition=50))
    assert not dialogue.test_disposition(row, speaker(disposition=20))
    # Inverted (the service refusal): a 0 still always succeeds.
    assert dialogue.test_disposition(row, speaker(disposition=20), invert=True)
    assert not dialogue.test_disposition(row, speaker(disposition=50), invert=True)
    assert dialogue.test_disposition(dialogue.parse_info(info("1")), speaker(disposition=0), invert=True)


def test_the_filter_answers_the_journal_and_the_item_conditions():
    journal = dialogue.parse_info(info("1", conditions=[("04JX3MS_FargothRing", 10)]))
    assert not dialogue.test_conditions(journal, speaker(), player(), dialogue.State())[0]
    known = player(journal={"ms_fargothring": 10})
    assert dialogue.test_conditions(journal, speaker(), known, dialogue.State())[0]
    item = dialogue.parse_info(info("1", conditions=[("05IX0ring_keley", 0)]))
    assert dialogue.test_conditions(item, speaker(), player(), dialogue.State())[0]
    assert dialogue.test_conditions(item, speaker(), player(items={"ring_keley": 1}),
                                    dialogue.State())[0] is False
    have_one = dialogue.parse_info(info("1", conditions=[("05IX2ring_keley", 0)]))
    assert dialogue.test_conditions(have_one, speaker(), player(items={"ring_keley": 1}),
                                    dialogue.State())[0]


def test_a_choice_condition_fails_while_no_choice_is_open():
    row = dialogue.parse_info(info("1", conditions=[("01500", 2)]))
    assert dialogue.test_conditions(row, speaker(), player(), dialogue.State())[0] is False
    assert dialogue.test_conditions(row, speaker(), player(), dialogue.State(choice=2))[0]
    assert dialogue.test_conditions(row, speaker(), player(), dialogue.State(choice=1))[0] is False


def test_the_boolean_conditions_answer_with_the_speaker_and_the_player():
    same_race = dialogue.parse_info(info("1", conditions=[("01450", 1)]))
    assert dialogue.test_conditions(same_race, speaker(), player(race="Wood Elf"), dialogue.State())[0]
    assert dialogue.test_conditions(same_race, speaker(), player(race="Dark Elf"), dialogue.State())[0] is False
    not_cell = dialogue.parse_info(info("1", conditions=[("0BLX0seyda neen", 1)]))
    assert dialogue.test_conditions(not_cell, speaker(cell="Gnaar Mok"), player(), dialogue.State())[0]
    assert dialogue.test_conditions(not_cell, speaker(cell="Seyda Neen"), player(), dialogue.State())[0] is False


def test_a_creature_passes_the_conditions_only_an_npc_can_answer():
    """SelectWrapper::isNpcOnly and the first line of testSelectStruct."""
    same_race = dialogue.parse_info(info("1", conditions=[("01450", 1)]))
    assert dialogue.test_conditions(same_race, speaker(), player(race="Dark Elf"), dialogue.State())[0] is False
    ok, _ = dialogue.test_conditions(same_race, speaker(rec_id="scamp", is_npc=False),
                                     player(race="Dark Elf"), dialogue.State())
    assert ok


def test_a_weather_condition_fails_in_an_interior():
    row = dialogue.parse_info(info("1", conditions=[("01590", 1)]))
    assert dialogue.test_conditions(row, speaker(), player(), dialogue.State(exterior=False))[0] is False
    assert dialogue.test_conditions(row, speaker(), player(), dialogue.State(exterior=True, weather=1))[0]


def test_a_script_condition_passes_and_is_reported_until_scripts_are_read():
    row = dialogue.parse_info(info("1", conditions=[("02sX3fargothwalk", 1)]))
    ok, skipped = dialogue.test_conditions(row, speaker(), player(), dialogue.State())
    assert ok and skipped == ["Function_Global"]
    # strict=True: a condition the filter cannot answer decides nothing, so the INFO is not offered.
    strict_ok, strict_skipped = dialogue.test_conditions(row, speaker(), player(), dialogue.State(),
                                                         strict=True)
    assert not strict_ok and strict_skipped == ["Function_Global"]


def test_the_local_conditions_answer_for_a_speaker_that_has_no_script():
    """Filter::testFunctionLocal of vendor/OpenMW-src/filter.cpp (runtime step 28 portion 3c).

    "if (scriptName.empty()) return false; // no script": a speaker with no script has no locals, so Function_Local
    is false and Function_NotLocal true - answered, not "unknown". The strict filter used to leave every
    Local/NotLocal condition unanswered, which threw out the INFOs gated by NotLocal NoLore == 0 when the speaker
    had no script. The locals stay unanswered only when the caller really does not know them.
    """
    local = dialogue.parse_info(info("1", conditions=[("03sX0nolore", 1)]))     # Local == NoLore, 1
    not_local = dialogue.parse_info(info("2", conditions=[("0CsX0nolore", 0)]))  # NotLocal == NoLore, 0
    scriptless = speaker(script="")
    scripted = speaker(script="LocalState")

    # No script: Local false, NotLocal true, and strict mode answers it (not "unanswered").
    assert dialogue.test_conditions(local, scriptless, player(), dialogue.State(), strict=True) == (False, [])
    assert dialogue.test_conditions(not_local, scriptless, player(), dialogue.State(), strict=True) == (True, [])

    # A scripted speaker whose SCPT record this run did not read: still unanswered, strict rejects the INFO.
    ok, skipped = dialogue.test_conditions(not_local, scripted, player(), dialogue.State(), strict=True)
    assert not ok and skipped == ["Function_NotLocal"]
    assert dialogue.test_conditions(not_local, scripted, player(), dialogue.State())[0] is True

    # A scripted speaker whose locals the state knows: the value the reference wrote decides.
    declared = dialogue.State(local_types={"nolore": "short"})          # declared, never written -> 0
    assert dialogue.test_conditions(local, scripted, player(), declared, strict=True) == (False, [])
    assert dialogue.test_conditions(not_local, scripted, player(), declared, strict=True) == (False, [])
    written = dialogue.State(local_types={"nolore": "short"}, locals={"nolore": 1})
    assert dialogue.test_conditions(local, scripted, player(), written, strict=True) == (True, [])
    assert dialogue.test_conditions(not_local, scripted, player(), written, strict=True) == (True, [])


def test_list_infos_walks_the_chain_and_stops_at_the_first_that_passes():
    topic = {"id": "Greeting 5", "type": 2, "type_name": "greeting", "deleted": False,
             "infos": [dialogue.parse_info(info("a", text="first", actor="arrille")),
                       dialogue.parse_info(info("b", text="second", actor="fargoth")),
                       dialogue.parse_info(info("c", text="third", actor="fargoth"))]}
    found, _ = dialogue.list_infos(topic, speaker(), player())
    assert [row["text"] for row in found] == ["second", "third"]
    assert dialogue.search(topic, speaker(), player())["text"] == "second"


def test_list_infos_leaves_out_the_info_a_low_disposition_refuses():
    topic = {"id": "ring", "type": 0, "type_name": "topic", "deleted": False,
             "infos": [dialogue.parse_info(info("a", text="high", disposition=60)),
                       dialogue.parse_info(info("b", text="low", disposition=10))]}
    found, _ = dialogue.list_infos(topic, speaker(disposition=30), player())
    assert [row["text"] for row in found] == ["low"]


def test_greetings_searches_every_greeting_topic_in_the_order_of_the_store():
    def topic(topic_id, infos):
        return {topic_id.lower(): {"id": topic_id, "type": 2, "type_name": "greeting", "deleted": False,
                                   "infos": [dialogue.parse_info(info(row[0], text=row[1], **row[2]))
                                             for row in infos]}}

    store = dialogue.DialogueStore()
    for topic_id, rows in (("Greeting 5", [("b", "five", {"actor": "fargoth"})]),
                           ("Greeting 1", [("a", "one", {"actor": "fargoth"})]),
                           ("Greeting 9", [("z", "nine", {"actor": "fargoth"})])):
        entry = topic(topic_id, rows)
        store.dialogues.update(entry)
        store.order.append(topic_id.lower())
    found, _ = dialogue.greetings(store, speaker(), player(), dialogue.State(), search_all=True)
    assert [topic_id for topic_id, _ in found] == ["Greeting 1", "Greeting 5", "Greeting 9"]
    first, _ = dialogue.greetings(store, speaker(), player(), dialogue.State())
    assert [row["text"] for _, row in first] == ["one"]


# --------------------------------------------------------------------------- the NPC_ record


def npc_record(rec_id, **fields):
    data = sub("NAME", rec_id.encode("latin-1") + b"\x00")
    for kind, key in (("FNAM", "name"), ("RNAM", "race"), ("CNAM", "class_name"), ("ANAM", "faction"),
                      ("SCRI", "script")):
        if fields.get(key):
            data += sub(kind, fields[key].encode("latin-1") + b"\x00")
    data += sub("FLAG", struct.pack("<I", 0x0001 if fields.get("female") else 0x0008))
    if fields.get("npdt12") is not None:
        level, disposition, reputation, rank, gold = fields["npdt12"]
        data += sub("NPDT", struct.pack("<hBBB3x", level, disposition, reputation, rank)
                    + struct.pack("<i", gold))
    if fields.get("npdt52") is not None:
        level, disposition, reputation, rank, gold = fields["npdt52"]
        payload = bytearray(52)
        payload[0:2] = struct.pack("<h", level)
        payload[44:47] = bytes((disposition, reputation, rank))
        payload[48:52] = struct.pack("<i", gold)
        data += sub("NPDT", bytes(payload))
    return data


def test_parse_npc_brief_reads_the_race_the_class_the_faction_and_the_sex():
    brief = dialogue.parse_npc_brief(npc_record("fargoth", name="Fargoth", race="Wood Elf",
                                                class_name="Commoner", script="LocalState"))
    assert brief["id"] == "fargoth" and brief["name"] == "Fargoth"
    assert brief["race"] == "Wood Elf" and brief["class"] == "Commoner"
    assert brief["script"] == "LocalState" and brief["female"] is False and brief["faction"] == ""
    assert dialogue.parse_npc_brief(npc_record("gwen", female=True))["female"] is True


def test_parse_npc_brief_reads_both_npdt_sizes():
    """loadnpc.hpp: NPDTstruct12 for auto-calculated stats, NPDTstruct52 with the attributes and skills."""
    brief = dialogue.parse_npc_brief(npc_record("fargoth", npdt12=(2, 50, 0, 0, 25)))
    assert (brief["level"], brief["disposition"], brief["reputation"], brief["rank"], brief["gold"]) == (
        2, 50, 0, 0, 25)
    brief = dialogue.parse_npc_brief(npc_record("arrille", npdt52=(5, 60, 3, 4, 100)))
    assert (brief["level"], brief["disposition"], brief["reputation"], brief["rank"], brief["gold"]) == (
        5, 60, 3, 4, 100)


def test_a_speaker_of_no_faction_has_no_rank():
    """loadnpc.cpp NPC::getFactionRank: -1 when the record names no faction."""
    brief = dialogue.parse_npc_brief(npc_record("fargoth", npdt12=(2, 50, 0, 7, 25)))
    assert dialogue.Speaker.from_npc(brief).rank == -1
    brief = dialogue.parse_npc_brief(npc_record("arrille", faction="Thieves Guild", npdt12=(2, 50, 0, 7, 25)))
    made = dialogue.Speaker.from_npc(brief)
    assert made.rank == 7 and made.faction == "Thieves Guild" and made.disposition == 50


# --------------------------------------------------------------------------- the ESMs


@pytest.fixture(scope="module")
def morrowind(data_dir):
    return dialogue.DialogueStore.from_esm(data_dir / "Morrowind.esm")


@pytest.mark.data
def test_morrowind_holds_its_dialogue_records(morrowind):
    """The counts of runtime/cache/reports/dialogue_survey.json."""
    assert morrowind.counts["dial"] == 2358
    assert morrowind.counts["info"] == 23693
    assert morrowind.counts["dial_topic"] == 1698
    assert morrowind.counts["dial_journal"] == 632
    assert morrowind.counts["dial_greeting"] == 10
    assert morrowind.counts["dial_voice"] == 8
    assert morrowind.counts["dial_persuasion"] == 10
    assert morrowind.counts["dial_deleted"] == 0
    assert morrowind.counts["info_deleted"] == 0
    # 17044 of the 23693 INFOs carry at least one SCVR condition.
    assert morrowind.counts["info_with_conditions"] == 17044
    assert len(morrowind.dialogues) == 2358


@pytest.mark.data
def test_the_condition_survey_of_morrowind_counts_every_scvr_function(morrowind):
    all_infos = [row for key in morrowind.order for row in morrowind.dialogues[key]["infos"]]
    row = dialogue.condition_rows(all_infos)
    assert row["conditions"] == 24835
    assert row["infos_with_conditions"] == 17044
    # Every SCVR takes an INTV or an FLTV; only 16 of them are floats.
    assert row["value_types"] == {"int": 24819, "float": 16}
    functions = row["functions"]
    assert functions["Function_Journal"] == 8212
    assert functions["Function_Global"] == 4746
    assert functions["Function_NotLocal"] == 2593
    assert functions["Function_Choice"] == 1748
    assert functions["Function_Dead"] == 1258
    assert functions["Function_Item"] == 1048
    assert functions["Function_Detected"] == 1
    assert sum(functions.values()) == row["conditions"]


@pytest.mark.data
def test_tribunal_and_bloodmoon_are_counted_apart(data_dir):
    """The survey reads the ESMs of config/paths.json one by one."""
    tribunal = dialogue.DialogueStore.from_esm(data_dir / "Tribunal.esm")
    bloodmoon = dialogue.DialogueStore.from_esm(data_dir / "Bloodmoon.esm")
    assert (tribunal.counts["dial"], tribunal.counts["info"]) == (893, 6757)
    assert (bloodmoon.counts["dial"], bloodmoon.counts["info"]) == (860, 6504)
    # The quest journal flags of loadinfo.hpp only appear with the quest system of Tribunal.
    tribunal_infos = [row for key in tribunal.order for row in tribunal.dialogues[key]["infos"]]
    assert any(row["quest_status"] != "none" for row in tribunal_infos)


@pytest.mark.data
def test_morrowind_holds_no_quest_journal_flag(morrowind):
    """QSTN / QSTF / QSTR of loadinfo.hpp come with the quest system of Tribunal."""
    morrowind_infos = [row for key in morrowind.order for row in morrowind.dialogues[key]["infos"]]
    assert not [row for row in morrowind_infos if row["quest_status"] != "none"]


# --------------------------------------------------------------------------- Fargoth and the ring quest


@pytest.mark.data
def test_fargoth_speaks_four_topics_of_morrowind(morrowind):
    report = dialogue.fargoth_report(morrowind, "fargoth")
    assert report["topic_count"] == 4 and report["info_count"] == 11
    by_id = {topic["id"]: topic for topic in report["topics"]}
    assert set(by_id) == {"Fargoth's hiding place", "Bitter Coast region", "Greeting 5", "ring"}
    assert by_id["Greeting 5"]["mine"] == 3 and by_id["Greeting 5"]["infos"] == 1409
    assert by_id["ring"]["mine"] == 5
    assert by_id["Fargoth's hiding place"]["mine"] == 2
    assert by_id["Bitter Coast region"]["mine"] == 1


@pytest.mark.data
def test_the_ring_topic_of_fargoth_needs_the_ring_and_a_choice(morrowind):
    topics = {topic["id"]: topic for topic in dialogue.fargoth_report(morrowind, "fargoth")["topics"]}
    rows = {row["id"]: row for row in topics["ring"]["rows"]}
    asked = rows["2507536232473510507"]
    assert asked["conditions"] == []
    assert "Journal MS_FargothRing 10" in asked["result_script"]
    assert 'choice "Uhhh. No, sorry. No ring." 1' in asked["result_script"]
    given = rows["3245423813243151497"]
    functions = [(row["function"], row["name"], row["compare"], row["value"])
                 for row in given["conditions"]]
    assert functions == [("Function_Choice", "", "==", 2), ("Function_Item", "ring_keley", ">", 0)]
    assert "Journal MS_FargothRing 100" in given["result_script"]
    assert 'player->removeitem "ring_keley" 1' in given["result_script"]


@pytest.mark.data
def test_the_ring_journal_topic_holds_the_two_indexes(morrowind):
    journal = dialogue.journal_report(morrowind, "MS_FargothRing")
    assert journal["found"] and journal["type"] == "journal"
    assert journal["indexes"] == [10, 100]
    texts = {entry["journal_index"]: entry["text"] for entry in journal["entries"]}
    assert all(texts[index].strip() for index in (10, 100))
    # The journal entries of Morrowind.esm carry no quest flags and no conditions.
    assert all(entry["quest_status"] == "none" and not entry["conditions"] for entry in journal["entries"])


# --------------------------------------------------------------------------- the greeting of the first scene


@pytest.mark.data
def test_fargoth_greets_the_fixed_player_with_the_boat_line(morrowind, data_dir):
    """What the first scene starts with: a Dark Elf male of no faction, journal index 0.

    Only the INFOs whose conditions this filter answers are listed: the greeting topics of the town are full of
    Random100 and script conditions, and an INFO the filter cannot decide is not an answer it may give.
    """
    brief = dialogue.read_npc_brief([data_dir / "Morrowind.esm"], "fargoth")
    assert (brief["race"], brief["class"], brief["faction"], brief["female"]) == (
        "Wood Elf", "Commoner", "", False)
    assert brief["disposition"] == 50 and brief["level"] == 2
    made = dialogue.Speaker.from_npc(brief, cell=dialogue.FIRST_SCENE_CELL)
    assert made.rank == -1
    rows = dialogue.greeting_rows(morrowind, made, dialogue.first_scene_player(), dialogue.State(),
                                  search_all=True, strict=True)
    assert rows[0]["topic"] == "Greeting 5"
    assert rows[0]["id"] == "31191105114705102"
    assert "ring" in rows[0]["text"].lower()
    assert [(row["topic"], row["id"]) for row in rows] == [
        ("Greeting 5", "31191105114705102"),
        ("Greeting 9", "30114325312443117980"),
        ("Greeting 9", "24307151843247324430"),
        ("Greeting 9", "24749969537626515"),
        ("Greeting 9", "332876861111019943"),
        ("Greeting 9", "5381221512135823609"),
        ("Greeting 9", "3178018216748532354"),
        ("Greeting 9", "25249198542886620984"),
    ]
    # The greeting OpenMW would say is the first of them: the ring line of Greeting 5.
    chosen, _ = dialogue.greetings(morrowind, made, dialogue.first_scene_player(), dialogue.State(),
                                   strict=True)
    assert chosen[0][0] == "Greeting 5" and chosen[0][1]["id"] == "31191105114705102"


@pytest.mark.data
def test_the_first_scene_needs_no_condition_beyond_the_journal_the_item_and_the_choice(morrowind):
    """The subset of filter.cpp the first scene asks for."""
    infos = dialogue.first_scene_infos(morrowind, "fargoth")
    row = dialogue.condition_rows(infos)
    needs = set(row["functions"])
    assert needs == {"Function_Journal", "Function_Local", "Function_SameFaction", "Function_Item",
                     "Function_NotId", "Function_Choice", "Function_PcCrimeLevel", "Function_Global",
                     "Function_NotLocal", "Function_TalkedToPc", "Function_RankRequirement"}
    # Runtime step 28 portion 3c: the script conditions are answered when the State knows the globals and the
    # locals, so nothing of the first scene is left in UNSUPPORTED_FUNCTIONS.
    assert needs & set(dialogue.UNSUPPORTED_FUNCTIONS) == set()
