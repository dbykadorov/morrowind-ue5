"""The Python reference interpreter of stage 5: one test per instruction, then the ring quest.

The unit tests build their own world model and their own script text, so they run without the Data
Files. The quest test walks Morrowind.esm: the greeting of Fargoth, the `ring` topic whose result
script writes the journal and asks a question, the choice with the ring in the inventory, and the
result script that ends the quest - journal 100, the ring in Fargoth's inventory and out of the
player's, disposition +5, `state` -1 in the locals of Fargoth's own script.
"""
import pytest

import mwinterp
from mwinterp import World


def run(source, world=None, **kwargs):
    """Parse and run one script; `end=False` is the default, as for a result script."""
    kwargs.setdefault("end", False)
    return mwinterp.run_source(source, world if world is not None else World(), **kwargs)


def value(source, **kwargs):
    """The value of one expression, read back from a local the script sets."""
    world = kwargs.pop("world", World())
    report = run(f"set probe to {source}\n", world, locals_={"probe": "float"}, **kwargs)
    assert report["completed"], report["errors"]
    return report["instance"].values["probe"]


# --------------------------------------------------------------------------- the statements


def test_a_declaration_makes_a_local_and_a_local_starts_at_zero():
    report = run("short state\nfloat height\n", locals_={})
    assert report["completed"]
    assert report["instance"].as_dict() == {"state": 0, "height": 0.0}


def test_set_writes_a_local_and_a_short_truncates_a_float():
    report = run("short state\nset state to 2.9\n", locals_={})
    assert report["instance"].values["state"] == 2


def test_set_widens_an_integer_into_a_float_local():
    report = run("float f\nset f to 3\n", locals_={})
    assert report["instance"].values["f"] == 3.0


def test_set_reads_a_global_of_the_world_and_writes_it_back():
    world = World(globals={"myglobal": {"type": "s", "value": 7}})
    report = run("set myglobal to myglobal + 1\n", world)
    assert report["completed"]
    assert world.globals["myglobal"]["value"] == 8
    assert [entry["kind"] for entry in world.log] == ["set_global"]


def test_set_to_an_unknown_variable_does_nothing_and_is_logged():
    world = World()
    report = run("set nosuchthing to 3\n", world)
    assert report["completed"]
    assert not report["instance"].values
    assert world.log == [{"kind": "unknown_variable", "name": "nosuchthing", "line": 1}]


def test_if_elseif_else_picks_one_clause():
    source = ("short x\n"
              "set x to %d\n"
              "if ( x == 1 )\n"
              "  set hit to 1\n"
              "elseif ( x == 2 )\n"
              "  set hit to 2\n"
              "else\n"
              "  set hit to 3\n"
              "endif\n")
    for x, expected in ((1, 1), (2, 2), (9, 3)):
        report = run(source % x, locals_={"hit": "short"})
        assert report["completed"], report["errors"]
        assert report["instance"].values["hit"] == expected, x


def test_a_float_test_is_truncated_before_the_compare_to_zero():
    # OpSkipZero reads mInteger of the test: 0.5 becomes 0, so the branch is not taken.
    report = run("float f\nset f to 0.5\nif f\n  set hit to 1\nelse\n  set hit to 2\nendif\n",
                 locals_={"hit": "short"})
    assert report["instance"].values["hit"] == 2
    report = run("float f\nset f to 1.5\nif f\n  set hit to 1\nelse\n  set hit to 2\nendif\n",
                 locals_={"hit": "short"})
    assert report["instance"].values["hit"] == 1


def test_while_runs_until_the_test_fails():
    report = run("long i\nset i to 0\nwhile ( i < 4 )\n  set i to i + 1\nendwhile\n", locals_={})
    assert report["instance"].values["i"] == 4


def test_return_ends_the_script_like_setpc_minus_one():
    report = run("set hit to 1\nreturn\nset hit to 2\n", locals_={"hit": "short"})
    assert report["returned"] and report["completed"]
    assert report["instance"].values["hit"] == 1


def test_a_step_limit_stops_an_endless_loop():
    report = run("long i\nset i to 0\nwhile ( i == 0 )\n  set i to i\nendwhile\n", locals_={},
                 max_steps=50)
    assert not report["completed"]
    assert report["errors"][0]["cause"] == "step_limit"


# --------------------------------------------------------------------------- arithmetic and names


def test_integer_division_truncates_toward_zero_and_float_division_does_not():
    assert value("7 / 2") == 3
    assert value("-7 / 2") == -3
    assert value("7.0 / 2") == 3.5


def test_one_float_operand_makes_the_whole_expression_float():
    assert value("1 + 2.5") == 3.5
    assert value("2 * 3") == 6


def test_a_name_that_is_nothing_is_the_number_zero_and_is_counted():
    world = World()
    report = run("set probe to nosuchname + 1\n", world, locals_={"probe": "short"})
    assert report["instance"].values["probe"] == 1
    assert world.unknown_names["nosuchname"] == 1


def test_division_by_zero_ends_the_script():
    world = World()
    report = run("set probe to 1 / 0\nset probe to 9\n", world, locals_={"probe": "short"})
    assert not report["completed"]
    assert report["errors"][0]["cause"] == "division_by_zero"
    assert report["instance"].values["probe"] == 0


# --------------------------------------------------------------------------- the instructions


def test_journal_adds_an_entry_the_journal_knows_and_moves_the_index():
    world = World(journal_data={"ms_fargothring": {10, 100}})
    report = run('Journal MS_FargothRing 10\n', world, self_ref="fargoth")
    assert report["completed"]
    assert world.journal == {"ms_fargothring": 10}
    assert world.journal_entries == [{"topic": "MS_FargothRing", "index": 10, "actor": "fargoth"}]


def test_journal_of_an_unknown_index_only_moves_the_index_up():
    world = World(journal_data={"ms_fargothring": {10}})
    run("Journal MS_FargothRing 40\n", world, self_ref="fargoth")
    assert world.journal == {"ms_fargothring": 40}
    assert world.journal_entries == []
    run("Journal MS_FargothRing 20\n", world, self_ref="fargoth")
    assert world.journal == {"ms_fargothring": 40}, "the index never goes down"


def test_getjournalindex_is_zero_for_a_quest_never_heard_of():
    world = World()
    report = run("set probe to GetJournalIndex MS_FargothRing\n", world,
                 locals_={"probe": "short"})
    assert report["instance"].values["probe"] == 0
    assert not report["unsupported"]


def test_journal_index_can_drive_a_condition():
    world = World(journal_data={"ms_fargothring": {10}})
    run("Journal MS_FargothRing 10\n", world)
    report = run('if ( GetJournalIndex MS_FargothRing == 10 )\n  set probe to 1\nendif\n',
                 world, locals_={"probe": "short"})
    assert report["instance"].values["probe"] == 1


def test_additem_goes_to_the_implicit_reference_and_getitemcount_counts_it():
    world = World()
    run('AddItem "ring_keley" 2\n', world, self_ref="fargoth")
    assert world.inventories == {"fargoth": {"ring_keley": 2}}
    report = run('set probe to GetItemCount "ring_keley"\n', world, self_ref="fargoth",
                 locals_={"probe": "short"})
    assert report["instance"].values["probe"] == 2


def test_an_explicit_reference_names_the_container():
    world = World()
    run('player->AddItem "ring_keley" 1\n', world, self_ref="fargoth")
    assert world.inventories == {"player": {"ring_keley": 1}, }
    assert "fargoth" not in world.inventories


def test_additem_of_zero_is_a_noop_and_a_negative_count_is_the_uint16_of_it():
    world = World()
    run('AddItem "a" 0\nAddItem "b" -1\n', world, self_ref="fargoth")
    assert world.inventories["fargoth"] == {"b": 65535}
    assert [entry["kind"] for entry in world.log] == ["additem_noop", "additem"]


def test_the_small_gold_ids_are_one_item_in_the_store():
    world = World()
    run('AddItem "gold_005" 2\nAddItem "gold_010" 1\n', world, self_ref="player")
    assert world.inventories["player"] == {"gold_001": 3}


def test_item_ids_of_the_inventory_are_case_insensitive():
    """ContainerStore keys a container by the lower-cased RefId (Misc::StringUtils::lowerCase).

    The result script of the "sealed orders" INFOs of HH_BankFraud writes `Player->RemoveItem
    "bk_TreasuryOrders" 1` while the filter of the next one asks `Function_Item > bk_treasuryorders`: with a
    case-sensitive key the orders stayed in the bag and every branch of the quest could be played, which the
    game does not allow - the orders are one item."""
    world = World()
    run('AddItem "bk_TreasuryOrders" 1\nRemoveItem "bk_treasuryorders" 1\n', world, self_ref="player")
    assert world.inventories["player"] == {}
    run('AddItem "BK_TreasuryOrders" 2\nRemoveItem "bk_treasuryorders" 1\n', world, self_ref="player")
    assert world.inventories["player"] == {"bk_treasuryorders": 1}
    assert world.count_item("player", "Bk_TreasuryOrders") == 1
    # the gold folding still applies, whatever the case of the id
    run('AddItem "Gold_010" 1\nRemoveItem "gold_005" 1\n', world, self_ref="player")
    assert world.inventories["player"] == {"bk_treasuryorders": 1}


def test_removeitem_removes_what_is_there_and_no_more():
    world = World(inventories={"player": {"ring_keley": 1}})
    run('player->RemoveItem "ring_keley" 5\n', world, self_ref="fargoth")
    assert world.inventories["player"] == {}
    assert world.log[0]["removed"] == 1


def test_addtopic_records_a_known_topic():
    world = World()
    run('AddTopic "Fargoth\'s hiding place"\n', world)
    assert world.topics == {"fargoth's hiding place"}
    assert world.log == [{"kind": "addtopic", "topic": "Fargoth's hiding place"}]


def test_messagebox_records_the_box_and_its_buttons():
    world = World()
    run('messagebox "You have nothing to say." "Leave"\n', world)
    assert world.message_boxes == [{"message": "You have nothing to say.", "buttons": ["Leave"],
                                    "line": 1}]


def test_choice_records_the_pairs_of_text_and_index():
    world = World()
    run('choice "Uhhh. No, sorry. No ring." 1 "Yes, I found it! Here take it." 2\n', world)
    assert world.choices == [{"text": "Uhhh. No, sorry. No ring.", "choice": 1},
                             {"text": "Yes, I found it! Here take it.", "choice": 2}]


def test_moddisposition_moves_the_disposition_of_the_implicit_reference():
    world = World(dispositions={"fargoth": 50}, npc_ids={"fargoth"})
    run("moddisposition 5\n", world, self_ref="fargoth")
    assert world.dispositions["fargoth"] == 55


def test_moddisposition_of_a_creature_does_nothing():
    world = World(npc_ids=set())
    report = run("moddisposition 5\n", world, self_ref="scamp")
    assert world.dispositions == {}
    assert world.log == [{"kind": "moddisposition_not_npc", "ref": "scamp", "value": 5}]
    assert report["completed"]


def test_getdisposition_reads_it_back():
    world = World(dispositions={"fargoth": 55}, npc_ids={"fargoth"})
    report = run("set probe to GetDisposition\n", world, self_ref="fargoth",
                 locals_={"probe": "short"})
    assert report["instance"].values["probe"] == 55


def test_goodbye_is_recorded():
    world = World()
    run("Goodbye\n", world, self_ref="fargoth")
    assert world.goodbye
    assert world.log == [{"kind": "goodbye", "ref": "fargoth"}]


# --------------------------------------------------------------------------- step 24 portion 4
#
# The six instructions decision 6 of docs/design/2026-10-22-runtime-step24-scripts-design.md adds:
# SetDisposition and ModReputation (mwscript_statsextensions.cpp:719-733 and
# mwscript_dialogueextensions.cpp:160-171), PCRaiseRank, PCJoinFaction and ModPCFacRep
# (mwscript_statsextensions.cpp:554-620 and 829-860 over NpcStats of mwmechanics_npcstats.cpp:80-156),
# and Enable / Disable (mwscript_miscextensions.cpp:170-190 over World::enable and World::disable of
# mwworld_worldimp.cpp:830-895).


def test_setdisposition_sets_the_base_disposition_and_does_not_clamp():
    world = World(dispositions={"fargoth": 50}, npc_ids={"fargoth"})
    run("SetDisposition 120\n", world, self_ref="fargoth")
    assert world.dispositions["fargoth"] == 120
    assert world.log == [{"kind": "setdisposition", "ref": "fargoth", "disposition": 120}]


def test_setdisposition_of_a_creature_does_nothing():
    world = World(npc_ids=set())
    report = run("SetDisposition 30\n", world, self_ref="scamp")
    assert world.dispositions == {}
    assert world.log == [{"kind": "setdisposition_not_npc", "ref": "scamp", "value": 30}]
    assert report["completed"]


def test_modreputation_moves_the_reputation_of_the_implicit_reference():
    world = World(npc_ids={"fargoth"})
    run("ModReputation 5\nModReputation -2\n", world, self_ref="fargoth")
    assert world.reputations["fargoth"] == 3
    assert [entry["kind"] for entry in world.log] == ["modreputation", "modreputation"]
    assert world.log[1] == {"kind": "modreputation", "ref": "fargoth", "value": -2, "reputation": 3}


def test_modreputation_of_an_explicit_reference_reaches_the_player():
    world = World(npc_ids={"fargoth", "player"})
    run("player->ModReputation 3\n", world, self_ref="fargoth")
    assert world.reputations == {"player": 3}


def test_modreputation_of_a_creature_is_recorded_and_skipped():
    world = World(npc_ids=set())
    run("ModReputation 5\n", world, self_ref="scamp")
    assert world.reputations == {}
    assert world.log == [{"kind": "modreputation_not_npc", "ref": "scamp", "value": 5}]


def test_pcjoinfaction_takes_the_faction_of_the_actor_when_the_argument_is_left_out():
    world = World(npc_factions={"fargoth": "Thieves Guild"})
    run("PCJoinFaction\n", world, self_ref="fargoth")
    assert world.faction_ranks == {"thieves guild": 0}
    assert world.log == [{"kind": "pcjoinfaction", "faction": "thieves guild", "rank": 0}]


def test_pcjoinfaction_of_a_named_faction_joins_it_and_changes_a_member_not():
    world = World(faction_ranks={"thieves guild": 3})
    run("PCJoinFaction " + '"Thieves Guild"\n', world, self_ref="fargoth")
    assert world.faction_ranks == {"thieves guild": 3}
    assert world.log == [{"kind": "pcjoinfaction", "faction": "thieves guild", "rank": 3}]


def test_pcraiserank_joins_a_faction_the_player_is_not_in():
    world = World()
    run('PCRaiseRank "Thieves Guild"\n', world, self_ref="fargoth")
    assert world.faction_ranks == {"thieves guild": 0}
    assert world.log == [{"kind": "pcraiserank", "faction": "thieves guild", "rank": 0,
                          "joined": True}]


def test_pcraiserank_steps_one_rank_up_and_stops_at_the_last():
    world = World(faction_ranks={"thieves guild": 2})
    run('PCRaiseRank "Thieves Guild"\nPCRaiseRank "Thieves Guild"\n', world, self_ref="fargoth")
    assert world.faction_ranks == {"thieves guild": 4}
    world.faction_ranks["thieves guild"] = 9
    run('PCRaiseRank "Thieves Guild"\n', world, self_ref="fargoth")
    assert world.faction_ranks == {"thieves guild": 9}


def test_a_faction_instruction_without_any_faction_is_recorded():
    world = World()
    report = run("PCJoinFaction\nPCRaiseRank\nModPCFacRep 5\n", world, self_ref="scamp")
    assert [entry["kind"] for entry in world.log] == ["pcjoinfaction_no_faction",
                                                      "pcraiserank_no_faction",
                                                      "modpcfacrep_no_faction"]
    assert report["completed"]


def test_modpcfacrep_moves_the_faction_reputation_of_the_player():
    world = World(faction_reputations={"thieves guild": 5}, npc_factions={"fargoth": "Thieves Guild"})
    run("ModPCFacRep 20\nModPCFacRep -30 " + '"Thieves Guild"\n', world, self_ref="fargoth")
    assert world.faction_reputations == {"thieves guild": -5}
    assert world.log[1] == {"kind": "modpcfacrep", "faction": "thieves guild", "value": -30,
                            "reputation": -5}


def test_disable_and_enable_move_the_flag_of_a_reference():
    world = World()
    run('Disable "fargoth"\n', world, self_ref="fargoth")
    assert world.disabled == {"fargoth": True}
    assert world.is_disabled("fargoth")
    run("Enable\n", world, self_ref="fargoth")
    assert world.disabled == {}
    assert [entry["kind"] for entry in world.log] == ["disable", "enable"]


def test_disable_of_an_already_disabled_reference_is_a_no_op():
    world = World(disabled={"fargoth": True})
    run('Disable "fargoth"\nEnable "nobody"\n', world, self_ref="fargoth")
    assert world.log == [{"kind": "disable_noop", "ref": "fargoth"},
                         {"kind": "enable_noop", "ref": "nobody"}]


def test_an_explicit_reference_disables_another_reference():
    world = World()
    run("fargoth->Disable\n", world, self_ref="arrille")
    assert world.disabled == {"fargoth": True}
    assert world.log == [{"kind": "disable", "ref": "fargoth"}]


# --------------------------------------------------------------------------- what is not supported


def test_an_unknown_instruction_is_recorded_and_the_script_goes_on():
    world = World()
    report = run("StartCombat \"fargoth\"\nset probe to 1\nDisablePlayerControls\n", world,
                 locals_={"probe": "short"})
    assert report["completed"]
    assert report["instance"].values["probe"] == 1
    assert report["unsupported"] == {"startcombat": 1, "disableplayercontrols": 1}
    assert world.unsupported["startcombat"] == 1


def test_an_unknown_function_in_an_expression_is_recorded_and_pushes_zero():
    world = World()
    report = run("set probe to GetDisabled + 1\n", world, locals_={"probe": "short"})
    assert report["completed"]
    assert report["instance"].values["probe"] == 1
    assert report["unsupported"] == {"getdisabled": 1}


def test_a_member_of_an_explicit_reference_is_recorded_as_unsupported():
    world = World()
    report = run("set fargoth.attack to 1\n", world)
    assert report["completed"]
    assert report["unsupported"] == {"member fargoth.attack": 1}


def test_a_result_script_gets_the_locals_of_the_speaker_script():
    world = World()
    report = run("set state to -1\n", world, locals_=["state"], self_ref="fargoth")
    assert report["completed"]
    assert report["instance"].values["state"] == -1
    assert not any(entry["kind"] == "unknown_variable" for entry in world.log)


# --------------------------------------------------------------------------- the ring quest
#
# The scene of ai/plans/160-roadmap-first-playable.md: the player greets Fargoth, asks about the
# ring, picks "Yes, I found it! Here take it." with the Engraved Ring of Healing in the inventory.
# Everything below is Morrowind.esm: the INFOs come from dialogue.py's filter and the effects from
# this module's interpreter.

RING_QUEST = "MS_FargothRing"


@pytest.fixture(scope="module")
def esm(data_dir):
    return data_dir / "Morrowind.esm"


@pytest.fixture(scope="module")
def store(esm):
    import dialogue

    return dialogue.DialogueStore.from_esm(esm)


@pytest.fixture(scope="module")
def speaker(esm):
    import dialogue

    npc = dialogue.read_npc_brief([esm], "fargoth")
    assert npc["script"] == "LocalState", "the script that holds the `state` local"
    return dialogue.Speaker.from_npc(npc, cell=dialogue.FIRST_SCENE_CELL)


@pytest.fixture(scope="module")
def fargoth_locals(esm):
    return mwinterp.actor_script_locals([esm], "fargoth")


@pytest.fixture(scope="module")
def arrille(esm):
    import dialogue

    return dialogue.read_npc_brief([esm], "arrille")


@pytest.fixture(scope="module")
def glob_table(esm):
    from esm_reader import read_globals

    return read_globals([esm])


@pytest.fixture(scope="module")
def journal_indexes(store):
    import dialogue

    report = dialogue.journal_report(store, RING_QUEST)
    assert report["found"] and report["type"] == "journal"
    return report["indexes"]


@pytest.fixture
def world(journal_indexes, speaker, arrille):
    """A fresh world: no journal, nothing in the inventory, the base disposition of the NPCs."""
    return World(journal_data={RING_QUEST.lower(): set(journal_indexes)},
                 dispositions={speaker.rec_id.lower(): speaker.disposition,
                               arrille["id"].lower(): arrille["disposition"]},
                 npc_ids={speaker.rec_id.lower(), arrille["id"].lower(), "player"})


@pytest.mark.data
def test_the_journal_topic_of_the_quest_holds_index_10_and_100(journal_indexes):
    assert journal_indexes == [10, 100]


@pytest.mark.data
def test_the_player_greets_fargoth_at_journal_index_zero(store, speaker, fargoth_locals, world):
    import dialogue

    assert world.journal_index(RING_QUEST) == 0
    player = dialogue.first_scene_player(cell=speaker.cell)
    found, _ = dialogue.greetings(store, speaker, player, None, search_all=False, strict=True)
    topic, info = found[0]
    assert topic == "Greeting 5"
    assert info["id"] == "31191105114705102"
    report = mwinterp.run_info(info, world, speaker=speaker.rec_id, locals_=fargoth_locals)
    assert report["completed"], report["errors"]
    assert not report["unsupported"]
    assert world.journal_index(RING_QUEST) == 0


@pytest.mark.data
def test_asking_about_the_ring_writes_the_journal_and_asks_a_question(store, speaker,
                                                                      fargoth_locals, world):
    import dialogue

    player = dialogue.first_scene_player(cell=speaker.cell)
    info = dialogue.search(store.topic("ring"), speaker, player, dialogue.State(), strict=True)
    assert info["id"] == "2507536232473510507"
    assert not info["conditions"]
    report = mwinterp.run_info(info, world, speaker=speaker.rec_id, locals_=fargoth_locals)
    assert report["completed"], report["errors"]
    assert not report["unsupported"]
    assert world.journal_index(RING_QUEST) == 10
    assert [entry["index"] for entry in world.journal_entries] == [10]
    assert world.choices == [{"text": "Uhhh. No, sorry. No ring.", "choice": 1},
                             {"text": "Yes, I found it! Here take it.", "choice": 2}]


@pytest.mark.data
def test_the_choice_without_the_ring_only_cools_him_down(store, speaker, fargoth_locals, world):
    import dialogue

    player = dialogue.first_scene_player(cell=speaker.cell)
    info = dialogue.search(store.topic("ring"), speaker, player, dialogue.State(choice=2),
                           strict=True)
    assert info["id"] == "158791326429969956"
    report = mwinterp.run_info(info, world, speaker=speaker.rec_id, locals_=fargoth_locals)
    assert report["completed"] and not report["unsupported"]
    assert world.dispositions[speaker.rec_id.lower()] == 45
    assert world.journal_index(RING_QUEST) == 0


@pytest.mark.data
def test_the_choice_with_the_ring_ends_the_quest(store, speaker, fargoth_locals, world):
    import dialogue

    player = dialogue.first_scene_player(cell=speaker.cell, items={"ring_keley": 1})
    info = dialogue.search(store.topic("ring"), speaker, player, dialogue.State(choice=2),
                           strict=True)
    assert info["id"] == "3245423813243151497"
    assert [condition["function"] for condition in info["conditions"]] == ["Function_Choice",
                                                                          "Function_Item"]
    report = mwinterp.run_info(info, world, speaker=speaker.rec_id, locals_=fargoth_locals)
    assert report["completed"], report["errors"]
    assert not report["unsupported"]
    # the journal
    assert world.journal_index(RING_QUEST) == 100
    assert [entry["index"] for entry in world.journal_entries] == [100]
    # the ring moves from the player to Fargoth
    assert world.inventories["fargoth"] == {"ring_keley": 1}
    assert "ring_keley" not in world.inventories.get("player", {})
    # the disposition, and the local of Fargoth's own script. The script of that reply is
    #   Journal MS_FargothRing 100 / additem "ring_keley" 1 / player->removeitem "ring_keley" 1 /
    #   set state to -1 / moddisposition 50 / "arrille"->moddisposition 40
    assert world.dispositions["fargoth"] == 100, "50 + 50"
    assert world.dispositions["arrille"] == 90, "50 + 40, through the explicit reference"
    assert report["instance"].values["state"] == -1


@pytest.mark.data
def test_the_whole_scene_in_one_run(store, speaker, fargoth_locals, world):
    import dialogue

    player = dialogue.first_scene_player(cell=speaker.cell, items={"ring_keley": 1})
    state = dialogue.State()

    found, _ = dialogue.greetings(store, speaker, player, state, search_all=False, strict=True)
    assert found[0][1]["id"] == "31191105114705102"

    info = dialogue.search(store.topic("ring"), speaker, player, state, strict=True)
    first = mwinterp.run_info(info, world, speaker=speaker.rec_id, locals_=fargoth_locals)
    assert world.journal_index(RING_QUEST) == 10
    state.choice = world.choices[1]["choice"]

    info = dialogue.search(store.topic("ring"), speaker, player, state, strict=True)
    second = mwinterp.run_info(info, world, speaker=speaker.rec_id, locals_=fargoth_locals)
    assert world.journal_index(RING_QUEST) == 100
    assert world.inventories["fargoth"] == {"ring_keley": 1}
    assert world.dispositions["fargoth"] == 100
    assert world.dispositions["arrille"] == 90
    assert first["steps"] + second["steps"] > 0

    # afterwards the topic holds the reply whose condition asks for state == -1. The filter of
    # dialogue.py cannot answer Function_Local: in permissive mode that reply comes first, in strict
    # mode it is skipped and the plain one is said again.
    state.choice = -1
    permissive = dialogue.search(store.topic("ring"), speaker, player, state, strict=False)
    assert permissive["id"] == "12942106023022017709"
    assert permissive["conditions"][0]["function"] == "Function_Local"
    strict = dialogue.search(store.topic("ring"), speaker, player, state, strict=True)
    assert strict["id"] == "2507536232473510507"


@pytest.mark.data
def test_the_locals_of_the_speaker_script_come_from_its_scpt_record(esm):
    names = mwinterp.actor_script_locals([esm], "fargoth")
    assert "state" in [name.lower() for name in names]


@pytest.mark.data
def test_every_result_script_of_the_scene_runs(store, speaker, fargoth_locals, glob_table,
                                               journal_indexes):
    """What Fargoth can say at all: 31 INFOs, 14 with a result script, and ModFight is all that is
    missing. This is the number the stage 5 spec is sized against."""
    import dialogue

    infos = dialogue.first_scene_infos(store, "fargoth")
    assert len(infos) == 31
    with_script = [info for info in infos if info["result_script"].strip()]
    assert len(with_script) == 14
    unsupported, clean, errors = set(), 0, 0
    for info in with_script:
        world = World(globals=dict(glob_table),
                      journal_data={RING_QUEST.lower(): set(journal_indexes)})
        report = mwinterp.run_info(info, world, speaker=speaker.rec_id, locals_=fargoth_locals)
        errors += len(report["errors"])
        unsupported.update(report["unsupported"])
        if not report["unsupported"] and not report["errors"]:
            clean += 1
    assert errors == 0
    assert unsupported == {"modfight"}
    assert clean == 10, "four greetings of Greeting 5 call ModFight"


# --------------------------------------------------------------------------- the log as text, and the report

def test_the_action_log_text_is_canonical():
    """One line per entry: the kind, then its fields in the order note() wrote them. The C++ fake world of
    Tests/MwScriptRunnerTest.cpp renders the same text, which is what the two interpreters are compared on."""
    world = World()
    run("AddTopic \"Fargoth's hiding place\"\nAddItem \"gold_005\" 2\n", world, self_ref="Fargoth")
    assert mwinterp.action_text(world) == (
        "addtopic topic=\"Fargoth's hiding place\"\n"
        "additem ref=\"fargoth\" item=\"gold_001\" count=2")
    assert len(mwinterp.action_hash(world)) == 40
    # the messagebox is the only entry with a list field, and a text keeps the quote the script wrote
    world = World()
    run('messagebox "Fargoth\'s box" "Leave" "Stay"\n', world)
    assert mwinterp.action_text(world) == (
        "messagebox message=\"Fargoth's box\" buttons=[\"Leave\", \"Stay\"]")


@pytest.mark.data
def test_the_action_report_of_the_esm_is_written(data_dir):
    """runtime/cache/reports/mwinterp_actions.json: every result script of Morrowind.esm run on the world the
    survey uses, with the hash of its action log. Tests/MwScriptRunnerTest.cpp reads this file and runs the
    same scripts in C++; the ue check of scripts/checks.py writes it before the UE tests run."""
    import mwscript
    from esm_reader import read_globals

    out = mwscript.REPO_REPORT / "mwinterp_actions.json"
    esm = data_dir / "Morrowind.esm"
    report = mwinterp.write_actions_report(esm, out)
    assert report["esm"] == "Morrowind.esm"
    assert report["totals"]["scripts"] == 12799 and report["totals"]["parsed"] == 12798
    assert len(report["rows"]) == report["totals"]["scripts"]
    # the INAM index of an INFO is only unique inside its topic, so the key adds the topic and the repeat
    assert len({row["key"] for row in report["rows"]}) == report["totals"]["scripts"]
    assert all(len(row["hash"]) == 40 for row in report["rows"])
    assert out.is_file()
    # the totals are the survey's: the C++ test reads them from here instead of hard-coding them
    survey = mwinterp.survey([esm], globals_=read_globals([esm]),
                             journal_data_=mwinterp.journal_data_of(esm))
    for key in ("scripts", "parsed", "clean", "with_unsupported", "runtime_errors", "unsupported_total"):
        assert report["totals"][key] == survey["totals"][key], key
    assert report["unsupported_distinct"] == survey["unsupported_distinct"]
    assert report["unsupported"] == survey["unsupported_all"]
