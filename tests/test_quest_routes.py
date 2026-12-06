"""The quest routes of roadmap step 28 layer 2 (tools/tes3tool/quest_routes.py).

The rows are the ones the module writes to runtime/cache/reports/quest_routes.json: for every quest layer 1
called `ready`, the steps that walk its journal from the index a new game has to its last index, the seeds the
check hands over, and whether the Python reference (the dialogue filter of dialogue.py and mwinterp) replays the
route to the expected index. The data tests skip when Morrowind.esm is missing, as the other data tests do, and
the layer 1 report is the input of the module.
"""
import json

import pytest

import content
import dialogue
import mwinterp
import quest_routes as qr

# The ring quest of the design (the route the task names) and a few quests of the two towns of decision 6, so
# the module runs over a set instead of the whole file in a test.
SUBSET = ["MS_FargothRing", "MS_Nuccius", "A2_4_MiloCaiusGone", "blades_elone2", "book_OnMorrowind",
          "MG_Bowl", "MG_KillNecro2", "HH_IndEsp3", "HH_LiteracyCampaign", "IC0_Stendarr_token",
          "IC25_JonHawker", "HT_FleshAmulet", "HH_BankFraud", "B7_AryonHort",
          "MS_Nord_burial", "B6_DrenHortator", "IC14_Tell"]
DIALOGUE_OPS = ("talk", "ask", "activate", "choose")

# The `what` names MwQuestRun.cpp ApplySeed (portion 2) knows. A seed of any other name is a seed the game
# refuses: the runner fails the quest with "seed <what> not supported".
RUNNER_SEED_KINDS = {"item", "journal", "global", "local", "disposition", "faction_rank", "level",
                     "pc_reputation", "death", "crime_level", "talked_to_pc", "speaker_reputation",
                     "same_race", "same_gender", "same_faction", "notid", "notfaction", "notclass",
                     "notrace", "notcell", "player_cell"}


@pytest.fixture(scope="module")
def planner(data_dir, project_paths, tmp_path_factory):
    """The planner over the layer 1 report, built once for the module.

    The routes these rows check are the Morrowind-only ones (the `--esm Morrowind.esm` preset of step 29
    portion 2), so the survey of the preset is built here instead of reading the report of the load order
    that now sits in runtime/cache/reports.
    """
    import quest_survey

    prefix = tmp_path_factory.mktemp("quest_survey_mw") / "quest_survey"
    quest_survey.survey(data_dir / "Morrowind.esm", prefix)
    survey = json.loads(prefix.with_suffix(".json").read_text(encoding="utf-8"))
    return qr.Planner([data_dir / "Morrowind.esm"], survey)


@pytest.fixture(scope="module")
def report(planner, tmp_path_factory):
    """The JSON the module writes, read back from the file."""
    out = qr.build(planner, only=SUBSET)
    first = qr.first_set(out["quests"])
    prefix = tmp_path_factory.mktemp("quest_routes") / "quest_routes"
    qr.write_reports(out, first, prefix, tmp_path_factory.mktemp("quest_set") / "quest_set_first.json")
    out["first_set"] = first
    return out


def row(report, quest_id):
    for one in report["quests"]:
        if one["id"].lower() == quest_id.lower():
            return one
    raise AssertionError(f"no quest {quest_id}")


def ops(one):
    return [step["op"] for step in one["steps"]]


# --------------------------------------------------------------------------- stage 1: the ring quest


def test_the_ring_quest_route_walks_its_two_indices(report):
    ring = row(report, "MS_FargothRing")
    assert ring["routable"] is True
    assert ring["simulated"] == "ok", ring.get("reason")
    assert ring["start_index"] == 0
    assert ring["last_index"] == 100
    steps = ring["steps"]
    # 1. stand at Fargoth: the cell, the refnum and the base id of the reference in the cell record
    goto = steps[0]
    assert goto["op"] == "goto"
    assert goto["base_id"].lower() == "fargoth"
    assert goto["refnum"] > 0 and goto["cell"]
    assert set(goto["pos"]) == {"x", "y", "z"}
    # 2. ask "ring": the INFO of Fargoth writes the journal index 10 and offers the two choices
    ask = next(step for step in steps if step["op"] == "ask" and step["topic"] == "ring")
    assert ask["expect"] == 10
    assert ask["speaker"].lower() == "fargoth"
    # 3. the ring is handed over by the check and marked as such
    seed = next(step for step in steps if step["op"] == "seed")
    assert seed["what"] == "item" and seed["id"].lower() == "ring_keley"
    assert seed["count"] >= 1 and "Function_Item" in seed["why"]
    # 4. the click on choice 2 comes after the ask that showed the buttons and ends the quest at index 100
    choose = next(step for step in steps if step["op"] == "choose")
    assert choose["n"] == 2
    assert choose["topic"] == "ring" and choose["expect"] == 100
    assert choose["shown_by"] == ask["info"], "the click must follow the answer that shows the buttons"
    last = steps[-1]
    assert last["op"] == "choose" and last["topic"] == "ring" and last["expect"] == 100
    # The goto to Fargoth and the seed of the ring close the conversation, so the buttons of the click are
    # shown again by a second ask of the topic right before the choose (pass 4: a choose can only click a
    # button the last answer of the conversation really showed).
    assert [step["op"] for step in steps] == ["goto", "ask", "goto", "seed", "ask", "choose"]
    shown = steps[4]
    assert shown["shows_choice"] and choose["shown_by"] == shown["info"]
    assert shown["speaker"].lower() == choose["speaker"].lower()
    # the ask that shows the buttons keeps its own expect: its INFO moves the journal with no choice
    assert ask["expect"] == 10 and ask["why"].startswith("the result script of INFO")
    assert "Function_Choice" not in ask["why"]


def test_the_route_says_which_info_the_filter_gives(report):
    ring = row(report, "MS_FargothRing")
    for step in ring["steps"]:
        if step["op"] == "ask":
            assert step["info"], step["info"]
            assert step["why"].startswith("the result script of INFO") or step["why"].startswith("the filter picks")


# --------------------------------------------------------------------------- the INFO that shows the buttons


def test_the_ask_that_shows_the_choice_is_the_info_the_filter_picks(report):
    """The buttons of a choice come from the INFO Filter::search executes, not from any INFO that calls choice.

    MG_KillNecro2 stands at journal index 50 when it clicks choice 1 of the topic "necromancy": the answer that
    shows the buttons is the INFO the filter picks for Ranis Athrys at that index ("Did you kill the
    necromancer?", Function_Journal MG_KillNecro2 >= 40), not the first INFO of the topic whose result script
    calls choice (3590166513109528514, which writes index 40 and does not pass there).
    """
    quest = row(report, "MG_KillNecro2")
    assert quest["simulated"] == "ok", quest.get("reason")
    shown = [step for step in quest["steps"] if step["op"] in ("ask", "talk") and step.get("shows_choice")]
    assert shown, "a choose must have an answer that shows its buttons"
    for step in shown:
        assert "filter_info" not in step, f"the filter picks {step.get('filter_info')}, not {step['info']}"
    choose = next(step for step in quest["steps"] if step["op"] == "choose")
    assert choose["shown_by"] == shown[-1]["info"]
    assert choose["speaker"] == shown[-1]["speaker"]
    assert choose["expect"] == quest["last_index"]


def test_the_ask_that_shows_the_choice_gets_the_seeds_of_its_own_info(report):
    """The INFO that shows the buttons has its own conditions; the route seeds them before the ask.

    MG_Bowl: Ajira shows the buttons only when the player carries the bowl the advancer does not ask for.
    HH_LiteracyCampaign: Vala Catraso asks for two books with mixed-case ids (bk_ABCs), and the item count is
    case-blind. HH_IndEsp3: Bivale Teneran's INFO names the PC faction Hlaalu with no rank, so the player has to be
    a member (Filter::testPlayer).
    """
    for quest_id, what, name in (("MG_Bowl", "item", "misc_de_bowl_orange_green_01"),
                                 ("HH_LiteracyCampaign", "item", "bk_ABCs"),
                                 ("HH_IndEsp3", "faction_rank", "Hlaalu")):
        quest = row(report, quest_id)
        assert quest["simulated"] == "ok", (quest_id, quest.get("reason"))
        steps = quest["steps"]
        shown = next(n for n, step in enumerate(steps) if step.get("shows_choice"))
        seeds = [step for step in steps[:shown] if step["op"] == "seed"]
        assert any(step["what"] == what and step["id"].lower() == name.lower() for step in seeds), (quest_id, seeds)
        assert "filter_info" not in steps[shown], (quest_id, steps[shown].get("filter_info"))


# --------------------------------------------------------------------------- the blocker seed of a gained quest


def test_the_stendarr_token_route_blocks_the_earlier_info_of_the_topic(report):
    """IC0_Stendarr_token simulates ok because the route seeds the journal of another quest before the ask.

    Filter::search takes the first INFO of the topic "Greeting 5" that passes. INFO 1190517056137129881
    (Function_Journal < IC0_Maran_token 5) comes before INFO 19710239871065327709 (Function_Journal <
    IC0_Stendarr_token 5), so without the seed the player gets the Maran-token answer and the quest never moves.
    The seed is a state the game really reaches: 5 is the last journal index of IC0_Maran_token, written by the
    same Iulus Truptor INFO 1190517056137129881, and the route of IC0_Maran_token itself simulates ok.
    """
    quest = row(report, "IC0_Stendarr_token")
    assert quest["simulated"] == "ok", quest.get("reason")
    steps = quest["steps"]
    ask = next(n for n, step in enumerate(steps) if step["op"] in DIALOGUE_OPS)
    blockers = [step for step in steps[:ask] if step["op"] == "seed" and step["what"] == "journal"
                and step["id"].lower() == "ic0_maran_token"]
    assert blockers, (quest["id"], steps[:ask])
    assert blockers[0]["index"] == 5, blockers[0]
    assert "does not answer before" in blockers[0]["why"], blockers[0]["why"]
    assert "1190517056137129881" in blockers[0]["why"], "the seed must name the INFO it silences"


# --------------------------------------------------------------------------- the local seeds


def test_a_notlocal_condition_of_a_scriptless_actor_gets_no_seed(planner):
    """filter.cpp testFunctionLocal: 174-206, and NotLocal is its negation at 247-255.

    An actor with no script has no locals, so Function_NotLocal == NoLore is already true for adairan lalansour
    (IC25_JonHawker): seeding NoLore on such an actor does nothing in the game and the route must not ask for it.
    A Function_Local condition on the same actor can never be made true, so the route says so instead of seeding.
    """
    assert planner._declared_locals("adairan lalansour") == set()
    why = "INFO 19995174332597810918 asks Function_NotLocal == NoLore"
    assert planner._local_seed("adairan lalansour", "NoLore", 0, "==", "Function_NotLocal", why, []) is None
    blocked = planner._local_seed("adairan lalansour", "NoLore", 0, "==", "Function_Local", why, [])
    assert blocked["op"] == "unroutable" and "local_not_declared_for_adairan lalansour" in blocked["why"]
    # a declared name gets a value that makes the compare come out the way the INFO needs
    seed = planner._local_seed("mehra milo", "NoLore", 0, "==", "Function_NotLocal", why, [])
    assert seed["ref"] == "mehra milo" and seed["value"] == 1
    already = planner._local_seed("mehra milo", "NoLore", 0, "==", "Function_NotLocal", why,
                                  [{"op": "seed", "what": "local", "id": "NoLore", "value": 1,
                                    "ref": "mehra milo"}])
    assert already is None, "the route does not seed a condition that already holds"


def test_the_local_seed_of_ic25_jonhawker_is_gone(report, planner):
    quest = row(report, "IC25_JonHawker")
    assert quest["simulated"] == "ok", quest.get("reason")
    seeds = [step for step in quest["steps"] if step["op"] == "seed" and step["what"] == "local"]
    assert not seeds, seeds
    info = planner.infos["19995174332597810918"][1]
    assert any(condition["function"] == "Function_NotLocal" and condition["name"].lower() == "nolore"
               for condition in info["conditions"]), "the INFO the route asks really carries the NotLocal"


def test_a_simulated_local_seed_without_a_reference_fails(planner):
    """The simulator fails what the game runner fails: World/MwQuestRun.cpp ApplySeed has no place for it.

    Before this pass the simulator looked up the reference, found nothing, and went on: the route was simulated
    ok while the C++ runner of portion 2 answered FAIL seed local without a reference.
    """
    sim = qr.Simulator(planner)
    route = {"id": "MS_FargothRing", "steps": [
        {"op": "goto", "cell": "seyda neen", "cell_name": "", "exterior": True, "refnum": 1,
         "base_id": "fargoth", "pos": {"x": 0.0, "y": 0.0, "z": 0.0}},
        {"op": "seed", "what": "local", "id": "NoLore", "value": 0, "ref": ""},
    ]}
    outcome = sim.run(route)
    assert outcome["simulated"] == "fail", outcome
    assert outcome["reason"] == "seed local without a reference", outcome
    assert outcome["step"] == 2 and outcome["op"] == "seed"


def test_a_simulated_local_seed_of_an_undeclared_name_fails(planner):
    """The script of fargoth (LocalState) declares `state`, not `NoLore`: the local does not exist there."""
    sim = qr.Simulator(planner)
    route = {"id": "MS_FargothRing", "steps": [
        {"op": "goto", "cell": "seyda neen", "cell_name": "", "exterior": True, "refnum": 1,
         "base_id": "fargoth", "pos": {"x": 0.0, "y": 0.0, "z": 0.0}},
        {"op": "seed", "what": "local", "id": "NoLore", "value": 1, "ref": "fargoth"},
    ]}
    outcome = sim.run(route)
    assert outcome["simulated"] == "fail", outcome
    assert "not declared by the script" in outcome["reason"], outcome
    # the same seed on a name the script does declare is applied to the reference
    world = sim.new_world()
    sim._add_ref(world, "fargoth", "seyda neen", {})
    reason = sim._step_seed(world, {"op": "seed", "what": "local", "id": "state", "value": 1,
                                    "ref": "fargoth"}, {}, -1, [])
    assert reason == "", reason
    assert world.get_ref("fargoth").instance.get("state")[1] == 1


# --------------------------------------------------------------------------- the shape of every route


def test_every_dialogue_step_is_preceded_by_a_goto(report):
    for one in report["quests"]:
        standing = None
        for step in one["steps"]:
            if step["op"] == "goto":
                standing = step
                assert step["refnum"] > 0, one["id"]
                assert step["cell"], one["id"]
                continue
            if step["op"] in DIALOGUE_OPS:
                assert standing is not None, f"{one['id']}: {step['op']} without a goto"
                assert standing["cell"] == step["cell"], f"{one['id']}: {step['op']} in another cell"
                if step["op"] == "activate":
                    assert standing["base_id"].lower() == step["ref"].lower(), one["id"]


def test_every_choose_follows_the_ask_that_showed_its_buttons(report):
    """A click can only land on a button the last answer of the conversation showed (pass 4).

    In every simulated-ok route of SUBSET the step right before a `choose` is an ask, a talk or another
    `choose` at the same speaker - the answer of the previous click is itself an INFO whose result script can
    show the next buttons - marked as the one that shows the buttons, and the choose names that INFO as its
    `shown_by`.
    """
    for one in report["quests"]:
        if one["simulated"] != "ok":
            continue
        steps = one["steps"]
        for n, step in enumerate(steps):
            if step["op"] != "choose":
                continue
            assert n > 0, one["id"]
            shown = steps[n - 1]
            assert shown["op"] in ("ask", "talk", "choose"), (one["id"], shown["op"])
            assert shown.get("shows_choice"), (one["id"], shown["op"])
            assert shown["speaker"].lower() == step["speaker"].lower(), (one["id"], shown["speaker"], step["speaker"])
            assert shown["info"] == step["shown_by"], (one["id"], shown["info"], step["shown_by"])


def test_choice_buttons_reads_the_buttons_of_a_result_script():
    """The helper reads the `Choice` lines the way `mwinterp._do_choice` runs them.

    OpChoice takes pairs of (text, index); a trailing text without an index gets index 1. The real scripts
    use commas, several lines, quotes with spaces and comments - all of them must give the same numbers the
    Simulator puts in `world.choices`.
    """
    assert qr.choice_buttons('Choice "Hello there" 2, "Goodbye" 5, "Nothing"') == [2, 5, 1]
    assert qr.choice_buttons('choice "a"\nchoice "b" 3') == [1, 3]
    assert qr.choice_buttons('if 1\n  Choice "Yes" 1\n  Choice "No" 4\nendif') == [1, 4]
    assert qr.choice_buttons('Choice "A, B" 7 // a comment with 9 in it') == [7]
    assert qr.choice_buttons('') == []
    # the same buttons the interpreter records for the same script
    world = mwinterp.World(globals={}, journal={})
    report = mwinterp.run_source('Choice "one" 3, "two" 1, "three"', world, name="t", end=False)
    assert report["parsed"], report["errors"]
    assert [one["choice"] for one in world.choices] == qr.choice_buttons('Choice "one" 3, "two" 1, "three"')


def buttons_of(planner, info_id):
    """The buttons an INFO of the planner shows, with the same helper the routes use."""
    one = planner.infos.get(str(info_id))
    return qr.choice_buttons((one[1].get("result_script") or "") if one else "")


def test_a_choose_can_click_a_button_shown_by_an_earlier_click(report, planner):
    """MS_Nord_burial: the button 5 is shown by the answer to 4, which is shown by the answer to 3.

    The route asks the INFO that shows 3 (behind the seed of Potion_Local_Brew_01 and a disposition), then
    clicks 3, then 4, then 5: every click is preceded by an answer that shows the button it clicks.
    """
    quest = row(report, "MS_Nord_burial")
    assert quest["simulated"] == "ok", quest.get("reason")
    clicks = [step for step in quest["steps"] if step["op"] == "choose"]
    assert [step["n"] for step in clicks] == [3, 4, 5], [step["n"] for step in clicks]
    for step in quest["steps"]:
        if step["op"] != "choose":
            continue
        index = quest["steps"].index(step)
        shown = quest["steps"][index - 1]
        assert shown.get("shows_choice"), (quest["id"], shown["op"])
        assert step["n"] in buttons_of(planner, shown["info"]), (quest["id"], step["n"], shown["info"])
    assert clicks[-1]["shown_by"] == clicks[-2]["info"], "the last click answers the INFO the previous one showed"


def test_an_ask_variant_behind_a_seed_shows_the_clicked_button(report, planner):
    """B6_DrenHortator: the INFO that shows button 2 of "Hlaalu Hortator" is not the advancer's own.

    The advancer INFO 1418519662163017603 (Function_Choice == 2) shows no buttons; the buttons come from the
    ask INFO 25900322532069326821, which the filter only gives with a disposition of 70 on Orvas Dren and the
    item bk_drenblackmail. The route seeds them before the ask.
    """
    quest = row(report, "B6_DrenHortator")
    assert quest["simulated"] == "ok", quest.get("reason")
    choose = next(step for step in quest["steps"] if step["op"] == "choose")
    assert choose["n"] == 2
    shown = quest["steps"][ops(quest).index("choose") - 1]
    assert shown["op"] == "ask" and shown.get("shows_choice")
    assert shown["info"] == "25900322532069326821", shown["info"]
    assert choose["shown_by"] == shown["info"]
    assert any(seed["what"] == "item" and seed["id"].lower() == "bk_drenblackmail" for seed in quest["seeds"])
    assert any(seed["what"] == "disposition" for seed in quest["seeds"])


def test_no_route_clicks_a_button_no_info_of_the_topic_shows(report, planner):
    """Every click of every simulated-ok route is shown by the answer that precedes it."""
    for one in report["quests"]:
        if one["simulated"] != "ok":
            continue
        steps = one["steps"]
        for n, step in enumerate(steps):
            if step["op"] != "choose":
                continue
            shown = steps[n - 1]
            assert step["n"] in buttons_of(planner, shown["info"]), (one["id"], step["n"], shown["info"])


def test_every_seed_names_what_it_hands_over(report):
    for one in report["quests"]:
        for step in one["steps"]:
            if step["op"] == "seed":
                assert step["what"] and step["why"], one["id"]
        assert one["seeds"] == [step for step in one["steps"] if step["op"] == "seed"]


def test_a_step_that_cannot_be_built_leaves_a_reason(report):
    for one in report["quests"]:
        if not one["routable"]:
            assert one["reason"]
            assert one["simulated"] == "no"
        elif one["simulated"] != "ok":
            assert one["reason"] and one["failed_step"] >= 1


def test_a_speaker_without_a_script_answers_its_notlocal_condition(report):
    """Runtime step 28 portion 3c: IC25_JonHawker is simulated ok.

    The INFO 19995174332597810918 of the topic "Ring of the Wind" is gated by Function_NotLocal == NoLore and its
    speaker adairan lalansour has no script: filter.cpp testFunctionLocal answers false for an actor with no
    script, so NotLocal is true and the INFO passes. The strict filter used to leave that condition unanswered and
    the quest failed with no_info_passes_for_topic.
    """
    quest = row(report, "IC25_JonHawker")
    assert quest["routable"] is True and quest["simulated"] == "ok", quest.get("reason")
    ask = next(step for step in quest["steps"] if step["op"] == "ask" and step["topic"] == "Ring of the Wind")
    assert ask["speaker"].lower() == "adairan lalansour" and ask["info"] == "19995174332597810918"
    assert ask["expect"] == 5 and quest["indices"] == [1, 5, 10, 50]
    # The step that carries the NotLocal INFO is the one the filter really gives: no filter_info was needed.
    assert "filter_info" not in ask


# --------------------------------------------------------------------------- stage 2: the totals and the set


def test_the_totals_are_the_rows_of_the_json(report):
    totals = report["totals"]
    rows = report["quests"]
    assert totals["ready"] == len(rows) > 0
    assert totals["routable"] + totals["not_routable"] == totals["ready"]
    assert totals["simulated_ok"] + totals["simulated_fail"] == totals["routable"]
    assert totals["steps"] == sum(len(one["steps"]) for one in rows)
    assert totals["seeds"] == sum(len(one["seeds"]) for one in rows)
    ops = {}
    for one in rows:
        for step in one["steps"]:
            ops[step["op"]] = ops.get(step["op"], 0) + 1
    assert totals["step_ops"] == ops
    assert sum(totals["not_routable_reasons"].values()) == totals["not_routable"]
    assert sum(totals["simulated_fail_reasons"].values()) == totals["simulated_fail"]
    assert report["survey"]["ready"] >= totals["ready"] > 0


def test_the_ring_quest_is_in_the_first_set_with_the_two_towns(report):
    first = report["first_set"]
    assert first[0]["id"] == "MS_FargothRing"
    assert len(first) >= 2
    for one in first[1:]:
        assert one["seeds"] >= 0
        quest = row(report, one["id"])
        assert quest["simulated"] == "ok"
        cells = [step for step in quest["steps"] if step["op"] == "goto"]
        assert any(qr.cell_in_region(cell, region) for cell in cells
                   for region in qr.FIRST_SET_REGIONS), one["id"]


# --------------------------------------------------------------------------- the type of the dialogue a step opens


def test_a_route_never_asks_a_dialogue_the_player_cannot_open(planner):
    """HR_CalderaCorrupt is routed through a Topic, not through the persuasion INFO "Intimidate Success".

    A persuasion INFO (DIAL type 3: "Intimidate Success", "Admire Fail", "Bribe Success", ...) is reached only
    by DialogueManager::persuade, which the route cannot do, so the planner must not build an ask on it: the
    path search takes another advancer of the same journal index.
    """
    out = qr.build(planner, only=["HR_CalderaCorrupt"])
    quest = out["quests"][0]
    assert quest["id"] == "HR_CalderaCorrupt"
    assert quest["routable"] is True, quest.get("reason")
    assert quest["simulated"] == "ok", quest.get("reason")
    persuasion = [step for step in quest["steps"]
                  if step["op"] in ("ask", "talk", "choose")
                  and (step.get("topic") or "").lower() in ("intimidate success", "intimidate fail",
                                                             "admire success", "admire fail",
                                                             "bribe success", "bribe fail")]
    assert not persuasion, [step["topic"] for step in persuasion]
    for step in quest["steps"]:
        if step["op"] in ("ask", "talk", "choose"):
            topic = planner.store.topic(step["topic"])
            assert topic is not None, step["topic"]
            assert topic["type_name"] in qr.OPENABLE_TYPES, (step["op"], step["topic"], topic["type_name"])
    assert any(step["op"] == "ask" and step["topic"] == "evidence of corruption" for step in quest["steps"])


def test_an_ask_on_a_persuasion_topic_fails_the_simulation(planner):
    """The simulator fails an ask on a dialogue the player cannot open, as the game runner does."""
    sim = qr.Simulator(planner)
    world = sim.new_world()
    step = {"op": "ask", "topic": "Intimidate Success", "info": "2267528022103868317",
            "speaker": "cunius pelelius", "cell": "Caldera", "expect": 30}
    route = {"id": "HR_CalderaCorrupt", "steps": [step]}
    outcome = sim._dialogue_step(world, step, -1, [], route)
    assert isinstance(outcome, str), outcome
    assert "persuasion" in outcome, outcome
    run = sim.run({"id": "HR_CalderaCorrupt", "steps": [{"op": "goto", "cell": "Caldera",
                                                        "cell_name": "Caldera", "exterior": True,
                                                        "refnum": 0, "base_id": "cunius pelelius",
                                                        "pos": {}, "why": "test", "reference_count": 1}, step]})
    assert run["simulated"] == "fail" and "persuasion" in run["reason"], run


def test_an_info_with_a_cell_is_said_in_that_cell(planner):
    """Filter::testPlayer compares the cell of an INFO with the name of the cell the player stands in.

    In a conversation the player stands in the cell of the actor (DialogueManager::startDialogue, and our game
    session World/MwDialogueSession.cpp), so the route must stand at a reference of that cell: the planner picks
    it and the simulator reads the cell name off the step. A `player_cell` seed is not a thing the game has.
    """
    row = next(one for one in planner.report["quests"] if one["id"].lower() == "c0_act_c_expo")
    route = planner.route(row)
    assert route["reason"] == "", route["reason"]
    ask = next(step for step in route["steps"] if step["op"] == "ask")
    info = planner.infos[ask["info"]][1]
    assert info["cell"].lower() == "ghostgate", info["cell"]
    assert dialogue._cell_matches(ask["player_cell"].lower(), info["cell"].lower()), ask["player_cell"]
    assert not [seed for seed in route["seeds"] if seed["what"] == "player_cell"], route["seeds"]
    # an INFO of a cell no reference of that base id stands in is not routable, not seeded
    speaker, why = planner._speaker_row(info, "")
    assert speaker is not None and planner.cells.player_cell(speaker).lower().startswith("ghostgate")
    assert why


def test_a_disposition_seed_names_the_actor_it_is_on(report, planner):
    """Filter::testDisposition reads the disposition of the actor the dialogue is open with (pass 4 for locals).

    An INFO with no speaker gets the disposition of the reference the route stands at; a disposition seed with no
    actor has no place in the game, so the simulator fails it like the C++ runner of portion 2 does.
    """
    for one in report["quests"]:
        for seed in one["seeds"]:
            if seed["what"] == "disposition":
                assert seed.get("id"), f"{one['id']}: disposition seed without an actor"
    sim = qr.Simulator(planner)
    route = {"id": "MS_FargothRing", "steps": [
        {"op": "goto", "cell": "seyda neen", "cell_name": "Seyda Neen", "exterior": True, "refnum": 1,
         "base_id": "fargoth", "pos": {}, "why": "test", "reference_count": 1},
        {"op": "seed", "what": "disposition", "id": "", "value": 30, "why": "test"},
    ]}
    outcome = sim.run(route)
    assert outcome["simulated"] == "fail", outcome
    assert "disposition" in outcome["reason"] and "actor" in outcome["reason"], outcome


def test_the_greeting_that_says_goodbye_ends_the_conversation(planner):
    """DialogueManager::startDialogue plays the greeting before the player can ask anything.

    IL_ScrapMetal stands at radd hard-heart and asks 'scrap metal'; the game answers Greeting 1 INFO
    2350315055279237208 ("You're out of uniform...", Function_FactionRankDiff <= 1, Function_Global
    WearingLegionUni == 0) whose script says goodbye, so the ask never happens. The simulator replays the
    greeting, and the planner reports the route unroutable when no condition of that greeting can be turned.
    """
    sim = qr.Simulator(planner)
    faction = (planner.npcs.get("radd hard-heart", {}).get("faction") or "").lower()
    variants = [[], [{"op": "seed", "what": "faction_rank", "id": faction, "value": 0}]] if faction else [[]]
    row = None
    for one in planner.cells.find("radd hard-heart"):
        for so_far in variants:
            pick = planner._greeting_pick(one, "il_scrapmetal", so_far)
            if pick is not None and "goodbye" in (pick.get("result_script") or "").lower():
                row, greeting, seeds = one, pick, so_far
                break
        if row:
            break
    assert row is not None, "no reference of radd hard-heart opens with a greeting that says goodbye"
    world = sim.new_world()
    for seed in seeds:
        assert sim._step_seed(world, seed, {}, -1, []) == "", seed
    sim._add_ref(world, row["base_id"], planner.cells.cell_key(row), row["pos"])
    speaker = sim._speaker(world, row["base_id"], planner.cells.cell_key(row))
    player = sim._player(world, planner.cells.player_cell(row))
    state = sim._state(world, speaker, -1)
    found, _ = dialogue.greetings(planner.store, speaker, player, state, search_all=False, strict=True)
    assert found and str(found[0][1]["id"]) == str(greeting["id"]), (found[:1], greeting["id"])
    assert "goodbye" in (found[0][1].get("result_script") or "").lower(), found[:1]
    reason = sim._play_greeting(world, speaker, player, state, {"speaker": row["base_id"]})
    assert "goodbye" in reason and str(greeting["id"]) in reason, reason
    assert sim.conversation == "", sim.conversation
    assert world.goodbye, "the greeting's result script ran"
    route = {"id": "IL_ScrapMetal", "steps": [
        {"op": "goto", "cell": planner.cells.cell_key(row), "cell_name": row["cell_name"],
         "exterior": row["exterior"], "refnum": row["refnum"], "base_id": row["base_id"],
         "pos": row["pos"], "why": "test", "reference_count": 1},
        {"op": "seed", "what": "faction_rank", "id": faction, "value": 0, "why": "test"},
        {"op": "ask", "topic": "scrap metal", "info": "111349392731216268",
         "speaker": row["base_id"], "cell": planner.cells.cell_key(row),
         "player_cell": planner.cells.player_cell(row)},
    ]}
    outcome = sim.run(route)
    assert outcome["simulated"] == "fail", outcome
    assert "greeting" in outcome["reason"] and "goodbye" in outcome["reason"], outcome
    assert outcome["step"] == 3 and outcome["op"] == "ask", outcome
    row = next(one for one in planner.report["quests"] if one["id"].lower() == "il_scrapmetal")
    built = planner.route(row)
    # Portion 21: the planner turns the greeting off with the player's rank (FactionRankDiff <= 1 fails at the
    # speaker's rank + 2), so the route is built and the rank seed is in it.
    assert not built["reason"], built["reason"]
    assert any(s["op"] == "seed" and s["what"] == "faction_rank" and int(s.get("value") or 0) >= 2
               for s in built["steps"]), built["steps"]


def test_a_goodbye_of_an_earlier_conversation_does_not_close_the_next_one(planner):
    """DialogueManager::startDialogue sets mGoodbye = false for every new conversation (line 144).

    Larrius Varro greets with Greeting 5 INFO 16043226829728694, whose result script is only the comment
    ";Larrius Varro": the game says "larrius varro greets with Greeting 5 (16043226829728694)" and MV_Bastard
    passes. A goodbye left in the world by an earlier result script must not make this greeting close the
    conversation.
    """
    sim = qr.Simulator(planner)
    row = planner.cells.find("larrius varro")[0]
    world = sim.new_world()
    world.goodbye = True                      # a goodbye of a conversation that is already over
    sim._add_ref(world, row["base_id"], planner.cells.cell_key(row), row["pos"])
    speaker = sim._speaker(world, row["base_id"], planner.cells.cell_key(row))
    player = sim._player(world, planner.cells.player_cell(row))
    state = sim._state(world, speaker, -1)
    reason = sim._play_greeting(world, speaker, player, state, {"speaker": row["base_id"]}, {"id": "MV_Bastard"})
    assert reason == "", reason
    assert not world.goodbye, "startDialogue clears mGoodbye when the conversation opens"
    assert sim.conversation == "larrius varro", sim.conversation
    quest = next(one for one in planner.report["quests"] if one["id"].lower() == "mv_bastard")
    route = planner.route(quest)
    assert not route.get("reason"), route["reason"]
    assert sim.run(route)["simulated"] == "ok", sim.run(route)


def test_the_greeting_is_picked_with_the_seeds_the_route_already_made(planner):
    """The greeting of the conversation is played with the state the route has built, not only its own seeds.

    Sul-Matuul greets with Greeting 5 INFO 248414305611922759 (Function_TalkedToPc == 0, ModDisposition -20,
    Goodbye) while nothing else passes. After the route seeds journal A2_6_Incarnate 50, the INFO that comes
    first in the topic - 21945303761825113652, Function_Journal >= A2_6_Incarnate 50, no goodbye - is the one
    the game plays: the run of 31.10.2026 logs "sul-matuul greets with Greeting 5 (21945303761825113652)".
    """
    row = planner.cells.find("sul-matuul")[0]
    plain = planner._greeting_pick(row, "b1_unifyurshilaku", [])
    assert plain is not None and "goodbye" in (plain.get("result_script") or "").lower(), plain
    seeded = [{"op": "seed", "what": "journal", "id": "A2_6_Incarnate", "index": 50, "why": "test"}]
    pick = planner._greeting_pick(row, "b1_unifyurshilaku", seeded)
    assert pick is not None and str(pick["id"]) == "21945303761825113652", pick and pick["id"]
    assert "goodbye" not in (pick.get("result_script") or "").lower(), pick["result_script"]
    quest = next(one for one in planner.report["quests"] if one["id"].lower() == "b1_unifyurshilaku")
    route = planner.route(quest)
    assert not route.get("reason"), route["reason"]
    assert qr.Simulator(planner).run(route)["simulated"] == "ok", route["reason"]


def test_a_greeting_that_moves_the_journal_is_an_advancer_not_a_blocker(planner):
    """A greeting that moves the journal and then says goodbye still plays the step (the game logs it).

    Mehra Milo's Greeting 5 INFO 252108991767214832 has the script AiTravel / Journal "A1_10_MehraMilo" 10 /
    Goodbye: the conversation ends, but the index the route expects is reached by the greeting itself, so the
    route is playable - the game of 31.10.2026 passes A1_10_MehraMilo with exactly this greeting.
    """
    row = planner.cells.find("mehra milo")[0]
    greeting = planner.infos["252108991767214832"][1]
    assert "goodbye" in (greeting.get("result_script") or "").lower(), greeting["result_script"]
    seeds = [{"op": "seed", "what": "journal", "id": "A1_V_VivecInformants", "index": 1, "why": "test"}]
    import re
    moved = int(re.search(r'journal\s*,\s*"a1_10_mehramilo"\s*,\s*(\d+)',
                         (greeting.get("result_script") or "").lower()).group(1))
    quest = next(one for one in planner.report["quests"] if one["id"].lower() == "a1_10_mehramilo")
    assert planner._greeting_block(row, "a1_10_mehramilo", seeds, moved) == []
    assert planner._greeting_block(row, "a1_10_mehramilo", seeds) != [], (
        "without the journal move of the greeting the goodbye still closes the conversation")
    quest = next(one for one in planner.report["quests"] if one["id"].lower() == "a1_10_mehramilo")
    route = planner.route(quest)
    assert not route.get("reason"), route["reason"]
    assert qr.Simulator(planner).run(route)["simulated"] == "ok", route["reason"]


def test_moddisposition_counts_from_the_base_disposition_of_the_npc(planner):
    """NpcStats::mDisposition starts from the disposition of the NPC_ record, not from 0.

    OpenMW builds an NPC's NpcStats with mDisposition taken from the record, so the greeting of dratha running
    `ModDisposition -25` leaves her at 50 - 25 = 25, not at -25 (HT_FleshAmulet). The world of a quest seeds the
    base disposition of every NPC it knows, and a disposition seed still sets the value it names.
    """
    base_id = next((key for key, brief in planner.npcs.items() if int(brief.get("disposition") or 0) == 40), None)
    if base_id is None:
        pytest.skip("no NPC of the ESM has the base disposition 40")
    sim = qr.Simulator(planner)
    world = sim.new_world()
    assert world.dispositions[base_id] == 40, f"{base_id} seeded at {world.dispositions.get(base_id)}"
    info = {"id": "test-moddisposition", "result_script": "ModDisposition -25"}
    report = mwinterp.run_info(info, world, speaker=base_id, context=planner.context)
    assert report["parsed"] and not report["errors"], report["errors"]
    assert world.dispositions[base_id] == 15, world.dispositions[base_id]
    # a seed still sets the value it names, on top of the base
    sim._step_seed(world, {"op": "seed", "what": "disposition", "id": base_id, "value": 30}, {}, 0, [])
    assert world.dispositions[base_id] == 30, world.dispositions[base_id]
    # the planner and the simulator read the same number: the planner's _filter_speaker falls back to the
    # disposition of the NPC_ record when no seed names one, and the seeded world now holds that same base
    fresh = qr.Simulator(planner).new_world()
    assert sim._speaker(fresh, base_id, "").disposition == int(planner.npcs[base_id]["disposition"])
    assert planner._filter_speaker({"base_id": base_id, "cell_name": "", "exterior": False}, []).disposition == 40


def test_ht_flesh_amulet_is_simulated_ok(report):
    """The greeting of dratha (INFO 6982233912908919046, `ModDisposition -25`) must not sink the quest.

    dratha has the base disposition 50 of her NPC_ record, so after the greeting she is at 25 and the ask of
    INFO 1725260422893830061 still passes - the game passes this quest (runtime/step28 34b0c04).
    """
    quest = row(report, "HT_FleshAmulet")
    assert quest["simulated"] == "ok", quest.get("reason")


def test_the_text_report_prints_the_totals_and_the_reasons(report):
    text = qr.report_text(report, report["first_set"])
    assert f"simulated ok {report['totals']['simulated_ok']}" in text
    assert "not routable" in text and "by reason" in text
    for one in report["first_set"]:
        assert one["id"] in text


def test_an_actor_less_info_is_not_said_by_a_speaker_answered_earlier(planner):
    """Filter::search answers with the FIRST INFO of the topic that passes, so an INFO with no actor is
    only said by the candidate the planner stands at when no earlier INFO of the topic names that candidate.

    INFO 4789216531527029884 of the topic "trade goods wanted" (town_Tel_Vos_she) names no actor and asks for
    a female Ashlander of Zainab Camp with disposition 50. The first such NPC sorted by id is sonummu zabamat,
    but she has her own INFO of the topic at position 2, before the actor-less one at position 4: standing at
    her the game answers with her own INFO and the journal never moves. The planner must pick another Ashlander
    of the camp, and keep the first one when no candidate is better.
    """
    info_id = "4789216531527029884"
    topic, info = planner.infos[info_id]
    assert not info["actor"], info["actor"]
    position = next(i for i, item in enumerate(topic["infos"]) if str(item["id"]) == info_id)
    assert position > 0, position
    row, why = planner._speaker_row(info, "")
    assert row is not None, why
    assert row["base_id"] != "sonummu zabamat", (row["base_id"], why)
    assert planner._topic_shadows(info, "sonummu zabamat"), "the earlier INFO of the topic names her"
    assert not planner._topic_shadows(info, row["base_id"]), row["base_id"]
    # the speaker picked really answers with the INFO: the route of the quest is simulated ok
    quest = next(one for one in planner.report["quests"] if one["id"].lower() == "town_tel_vos_she")
    route = planner.route(quest)
    outcome = qr.Simulator(planner).run(route)
    assert outcome["simulated"] == "ok", outcome
    assert route["steps"][0]["base_id"] == row["base_id"], route["steps"][0]
    # the fallback: when every candidate is answered earlier, the first one is kept (no route is lost)
    original = planner._topic_shadows
    planner._topic_shadows = lambda one, base: True
    planner._speaker_row_cache.clear()          # the cache key is (INFO, speaker): the pick is recomputed
    try:
        fallback, fallback_why = planner._speaker_row(info, "")
    finally:
        planner._topic_shadows = original
        planner._speaker_row_cache.clear()
    assert fallback["base_id"] == "sonummu zabamat", (fallback["base_id"], fallback_why)
    assert "every candidate is answered earlier" in fallback_why, fallback_why


def test_a_strict_compare_seed_is_a_value_that_passes_the_compare(planner):
    """A seed of a level, a global, a speaker level or a reputation must satisfy the compare, not equal it.

    `Function_PcLevel < 3` is false for a player of level 3: seeding the compared value gives the player the
    next INFO of the topic instead of the one the route planned (Filter::search takes the first INFO that
    passes). The value is clamped where the game clamps: NpcStats::mLevel is never below 1.
    """
    cases = [("<", 3, 2), (">", 0, 1), (">=", 3, 3), ("<=", 2, 2), ("==", 5, 5), ("!=", 5, 6),
             (">", -1, 0)]
    for compare, value, want in cases:
        assert qr._compare_value(compare, value) == want, (compare, value, qr._compare_value(compare, value))
        assert dialogue.select_compare(compare, qr._compare_value(compare, value), value), (compare, value)
    assert qr._compare_value("<", 1, floor=1) == 1, "a level cannot go below 1"

    info = {"id": "2581185871472231536", "disposition": 0, "conditions": [
        {"function": "Function_PcLevel", "name": "", "compare": "<", "value": 3},
        {"function": "Function_Global", "name": "RedoranMurdered", "compare": "<", "value": 2},
        {"function": "Function_Level", "name": "", "compare": ">", "value": 5},
        {"function": "Function_Reputation", "name": "", "compare": "!=", "value": 3},
    ]}
    seeds = {row["what"]: row["value"] for row in planner._info_seed_rows("a1_4_muzgobinformant", info, "caius cosades")}
    assert seeds["level"] == 2, seeds
    assert seeds["global"] == 1, seeds
    assert seeds["speaker_level"] == 6, seeds
    assert seeds["speaker_reputation"] == 4, seeds

    # the quest the controller names: step 13 of A1_4_MuzgobInformant asks Function_PcLevel < 3
    out = qr.build(planner, only=["A1_4_MuzgobInformant"])
    row = out["quests"][0]
    levels = [s for s in row["seeds"] if s["what"] == "level"]
    assert levels and levels[0]["value"] == 2, levels
    assert row["simulated"] == "ok", row["reason"]


def test_a_route_can_skip_an_index_of_a_branch_it_does_not_take(planner):
    """An exclusive branch of the journal is left out when the state it seeds breaks the rest of the route."""
    sim = qr.Simulator(planner)
    quest = next(one for one in planner.report["quests"] if one["id"] == "A1_6_AddhiranirrInformant")
    base = planner.route(quest)
    outcome = sim.run(base)
    assert outcome["simulated"] != "ok", outcome
    found = qr._skip_search(planner, sim, quest, base, outcome)
    assert found, "no route with a skipped index was found"
    alt = found["route"]
    assert found["outcome"]["simulated"] == "ok", found["outcome"]
    assert alt["last_index"] == quest["last_index"], (alt["last_index"], quest["last_index"])
    assert alt["skipped_indices"] == [53], alt["skipped_indices"]
    assert any("leaves out the journal index 53" in note for note in alt["notes"]), alt["notes"]
    # the plain route walks every index of the journal, the found one does not
    assert 53 in base["chain"] and 53 not in alt["chain"], (base["chain"], alt["chain"])

    # B5_ArobarHort: the INFO that moves index 5 asks RedoranMurdered == 1 and comes before the INFO that
    # offers the choice in the topic, so Filter::search keeps giving the first one; with RedoranMurdered == 2
    # (the branch of index 10) the INFO of that branch is the pick instead. Since the click on 2 is answered by
    # an INFO whose result script shows the button 3, the chain of two clicks makes the route that leaves out
    # the indices of the branch it does not take playable: the skip search now finds one.
    hort = next(one for one in planner.report["quests"] if one["id"] == "B5_ArobarHort")
    base_hort = planner.route(hort)
    found_hort = qr._skip_search(planner, sim, hort, base_hort, sim.run(base_hort))
    assert found_hort, "the chain of clicks should make a route of B5_ArobarHort playable"
    assert found_hort["outcome"]["simulated"] == "ok", found_hort["outcome"]
    assert found_hort["route"]["chain"] != base_hort["chain"], (base_hort["chain"], found_hort["route"]["chain"])
    assert found_hort["route"]["last_index"] == hort["last_index"], found_hort["route"]["last_index"]


# --------------------------------------------------- portion 12: the item id case and the same_* seeds


def test_hh_bankfraud_gives_the_orders_in_one_branch_only(planner, report):
    """The topic "sealed orders" has four exclusive answers: the player holds one copy of the orders."""
    one = row(report, "HH_BankFraud")
    assert one["routable"], one["reason"]
    assert one["simulated"] == "ok", (one["reason"], one.get("failed_step"), one.get("failed_op"))
    branches = [i for i in one["chain"] if i in (50, 55, 60, 65)]
    assert len(branches) == 1, one["chain"]
    assert len([s for s in one["steps"] if s["op"] == "choose"]) == 1, one["steps"]
    gives = [s for s in one["steps"] if s["op"] == "seed" and s["what"] == "item"]
    assert len(gives) == 1 and gives[0]["id"].lower() == "bk_treasuryorders", gives
    assert any("branch of journal index" in note for note in one["notes"]), one["notes"]

    # the plain route plays all four answers and the simulator now sees the orders leave the bag after the
    # first give: the second give has nothing to give, so the topic no longer passes.
    sim = qr.Simulator(planner)
    quest = next(one for one in planner.report["quests"] if one["id"] == "HH_BankFraud")
    base = planner.route(quest)
    outcome = sim.run(base)
    assert outcome["simulated"] != "ok", outcome
    assert len([i for i in base["chain"] if i in (50, 55, 60, 65)]) == 4, base["chain"]


def test_same_race_gender_faction_seeds_are_named_as_the_runner_knows(planner):
    """filter.cpp:492-503 returns true when the player matches the speaker; ApplySeed knows same_race,
    same_gender, same_faction and can only set the player to the seeded person."""
    info = planner.infos["2555103552142726969"][1]
    rows = planner._info_seed_rows("b7_aryonhort", info, "aryon", "aryon")
    seeds = [one for one in rows if one["what"] in ("same_race", "same_gender", "same_faction",
                                                   "samerace", "samegender", "samefaction")]
    assert seeds, rows
    assert seeds[0]["op"] == "seed" and seeds[0]["what"] == "same_gender" and seeds[0]["value"] == 1, seeds

    other = planner.infos["3612301291764127765"][1]
    rows = planner._info_seed_rows("b7_aryonhort", other, "aryon", "aryon")
    blocked = [one for one in rows if one["what"] == "same_gender"]
    assert blocked and blocked[0]["op"] == "unroutable", rows
    assert "NOT of the gender" in blocked[0]["why"], blocked[0]["why"]


def test_no_seed_of_a_route_is_a_name_the_game_does_not_know(report):
    """Every `what` of a simulated-ok route is one ApplySeed of MwQuestRun.cpp handles."""
    for one in report["quests"]:
        if one.get("simulated") != "ok":
            continue
        for step in one["steps"]:
            if step["op"] == "seed":
                assert step["what"] in RUNNER_SEED_KINDS, (one["id"], step)


def test_a_player_skill_or_attribute_condition_is_tested_at_zero(planner):
    """MwDialogue.cpp reads Player.Skills.FindRef / Player.Attributes.FindRef and nothing fills those maps:
    the runner's player has every skill and attribute at 0, so the condition is compared with 0 by the same
    select_compare the filter uses. True at 0 needs no seed; false at 0 is not routable."""
    info = planner.infos["620624443268656991"][1]          # IC29_Crusher greeting, Function_PcSkill < 40
    rows = planner._info_seed_rows("ic29_crusher", info, "crusher", "crusher")
    assert not [one for one in rows if one["what"] in ("pcskill", "pcattribute")], rows
    assert any(c["function"] == "Function_PcSkill" for c in info["conditions"]), info["conditions"]

    blocked = planner.infos["10187246142699128506"][1]     # B4_KillWarLovers, Function_PcSkill >= 50
    rows = planner._info_seed_rows("b4_killwarlovers", blocked, "nerevar", "nerevar")
    bad = [one for one in rows if one["what"] == "pcskill"]
    assert bad and bad[0]["op"] == "unroutable", rows
    assert "the runner's player has pcskill 0" in bad[0]["why"], bad[0]["why"]

    attribute = {"id": "test-attr", "conditions": [{"function": "Function_PcAttribute",
                                                    "name": "Agility", "compare": ">", "value": 0}],
                 "disposition": 0, "pc_rank": -1, "pc_faction": ""}
    rows = planner._info_seed_rows("test", attribute, "nerevar", "nerevar")
    assert rows and rows[0]["op"] == "unroutable" and "the runner's player has pcattribute 0" in rows[0]["why"]
    attribute["conditions"][0]["compare"] = ">="          # Agility >= 0 is true at 0: no seed is needed
    assert planner._info_seed_rows("test", attribute, "nerevar", "nerevar") == []


def test_an_unroutable_advancer_is_skipped_and_the_next_one_is_taken(planner):
    """The ladder of one index tries every advancer: the one whose seeds cannot be made is dropped, and the
    quest only gets the unroutable reason when no advancer of that index is left."""
    quest = next(one for one in planner.report["quests"] if one["id"] == "B4_KillWarLovers")
    route = planner.route(quest)
    assert not route["reason"], route["reason"]
    assert 35 not in route["chain"], route["chain"]
    assert route["chain"][:3] == [5, 10, 40], route["chain"]
    assert "35" in " ".join(route["notes"]), route["notes"]
    infos = {step["info"] for step in route["steps"] if step["op"] in ("ask", "choose")}
    assert "10187246142699128506" not in infos, sorted(infos)
    assert not any(step["op"] == "seed" and step["what"] in ("pcskill", "pcattribute") for step in route["steps"])



def test_a_chain_of_clicks_starts_from_the_buttons_the_last_ask_already_shows():
    """A chain of clicks can start from the buttons the ask before it shows, not only from a new ask.

    The fixture is the shape of HT_Odirniran: the ask INFO shows 2 and 4; the answer of the click on 2 shows 1
    and 4; the INFO with Function_Choice == 1 is the advancer of the next index. No INFO of the topic shows
    button 1 by itself, so only the chain from the buttons of the ask reaches it.
    """
    q, nl = chr(34), chr(10)
    ask = {"id": "ask-1", "deleted": False, "conditions": [], "actor": "milyn",
           "result_script": "Choice " + q + "two" + q + " 2" + nl + "Choice " + q + "four" + q + " 4"}
    two = {"id": "info-2", "deleted": False, "conditions": [{"function": "Function_Choice", "name": "",
                                                             "compare": "==", "value": 2}], "actor": "milyn",
           "result_script": "Choice " + q + "one" + q + " 1" + nl + "Choice " + q + "four" + q + " 4"}
    one = {"id": "info-1", "deleted": False, "conditions": [{"function": "Function_Choice", "name": "",
                                                             "compare": "==", "value": 1}], "actor": "milyn",
           "result_script": ""}
    topic = {"id": "odirniran", "type_name": "journal", "infos": [ask, two, one]}
    row = {"base_id": "milyn", "cell_name": "cell", "exterior": False, "refnum": 1, "pos": (0, 0, 0)}

    class Mini:
        """Only the parts _choice_shower needs: the buttons of an INFO and the INFO the filter picks."""
        class _Cells:
            def cell_key(self, r): return "cell"
            player_cell = cell_key
        cells = _Cells()
        by_id = {"ask-1": ask, "info-2": two, "info-1": one}
        def _buttons(self, info_id):
            info = info_id if isinstance(info_id, dict) else Mini.by_id.get(str(info_id), {"result_script": ""})
            return qr.choice_buttons(info.get("result_script") or "")
        def _filter_pick(self, topic, row, key, so_far, choice=-1):
            # once a choice is open, the topic answers with the INFO that names that choice; while no choice is
            # open, the ask INFO (no Function_Choice) is the pick
            for info in topic["infos"]:
                cs = info["conditions"]
                if any(c["function"] == "Function_Choice" for c in cs):
                    if choice >= 0 and all(dialogue.select_compare(c["compare"], choice, c["value"]) for c in cs):
                        return info
                elif choice < 0:
                    return info
            return None
        def _new_seeds(self, seeds, so_far): return list(seeds)
        def _ask_step(self, topic, info, row, cell, player_cell, moves, n, at=0):
            return [{"op": "ask", "topic": topic["id"], "info": str(info["id"]), "speaker": row["base_id"],
                     "cell": cell, "player_cell": player_cell, "expect": moves.get(str(info["id"]), 0)}]
        def _info_seed_rows(self, key, info, speaker, actor, so_far): return []
        def _choice_shower(self, topic, row, key, so_far, n, moves, depth=0, seen=frozenset(), shown_info=None):
            return qr.Planner._choice_shower(self, topic, row, key, so_far, n, moves, depth, seen, shown_info)

    mini = Mini()
    so_far = [{"op": "ask", "topic": "odirniran", "info": "ask-1", "speaker": "milyn",
               "cell": "cell", "player_cell": "cell", "expect": 50}]
    moves = {"info-1": 60}
    assert mini._buttons(ask) == [2, 4], mini._buttons(ask)
    steps, why = qr.Planner._choice_shower(mini, topic, row, "ht_odirniran", so_far, 1, moves, 0, frozenset({1}),
                                          "ask-1")
    assert steps is not None, why
    assert [s["op"] for s in steps] == ["choose"], steps
    assert steps[0]["n"] == 2 and steps[0]["shown_by"] == "ask-1", steps
    assert steps[0]["info"] == "info-2" and steps[0]["shows_choice"], steps
    assert all(s["n"] in mini._buttons(s["shown_by"]) for s in steps), steps
    # without the buttons of that ask, the same button 1 needs a new ask of the topic first
    fresh, why = qr.Planner._choice_shower(mini, topic, row, "ht_odirniran", so_far, 1, moves, 0, frozenset({1}))
    assert fresh is not None, why
    assert any(s["op"] == "ask" for s in fresh) and any(s["op"] == "choose" for s in fresh), fresh

def test_ht_odirniran_is_routable_with_the_index_that_has_no_shower_left_out(planner):
    """Index 60 of HT_Odirniran has one advancer, INFO 272792969286132687, which answers a click on button 1.
    When no chain can show that button, the index is left out and the journal goes from 50 to 100; the quest is
    not lost. Every choose step of the route shows the button it clicks."""
    quest = next(one for one in planner.report["quests"] if one["id"] == "HT_Odirniran")
    route = planner.route(quest)
    assert not route["reason"], route["reason"]
    assert route["chain"] == [10, 30, 50, 100], route["chain"]
    assert 60 not in route["chain"] and 60 in route["skipped_indices"], route["skipped_indices"]
    assert any("index 60 left out" in note for note in route["notes"]), route["notes"]
    for step in route["steps"]:
        if step["op"] == "choose":
            assert step["n"] in planner._buttons(step["shown_by"]), step

def test_a_chain_of_three_earlier_infos_of_a_topic_is_turned_off(planner):
    """Filter::search answers the first INFO of the topic that passes: turning one is not enough.

    Greeting 5 of Lalatia Varian (IC0_Akatosh_token, INFO 115164787603920823) is shadowed by three earlier INFOs
    of the same topic: 2394357342382936 (Journal IC0_Maran_token < 5), 3088669742689128865 (Journal
    IC0_Stendarr_token < 5) and 1374916972099912878 (Journal IC0_Septim_token < 5). Seeding only the first moves
    the pick to the second, so the route seeds against every pick in turn until the route's INFO is the answer.
    """
    out = qr.build(planner, only=["IC0_Akatosh_token"])
    quest = out["quests"][0]
    assert quest["simulated"] == "ok", quest
    journals = {seed["id"].lower() for seed in quest["seeds"] if seed["what"] == "journal"}
    for name in ("ic0_maran_token", "ic0_stendarr_token", "ic0_septim_token"):
        assert name in journals, quest["seeds"]
    assert len([seed for seed in quest["seeds"] if seed["what"] == "journal"
                and seed["id"].lower() in ("ic0_maran_token", "ic0_stendarr_token", "ic0_septim_token")]) == 3


def test_a_samefaction_shadow_is_turned_off_by_the_faction_of_the_speaker(planner):
    """MwQuestRun.cpp ApplySeed: a faction_rank seed naming a person sets the rank of that person's faction.

    TG_SS_Generosity1: INFO 6792257962008624827 of the topic asked of stacey has Function_SameFaction == 0, so
    the route seeds faction_rank on the speaker. Filter::testPlayer with no PC faction named asks the rank of the
    player in the faction of the speaker, so the planner must read the seed as Thieves Guild, not as a faction
    named "stacey".
    """
    out = qr.build(planner, only=["TG_SS_Generosity1"])
    quest = out["quests"][0]
    # Portion 16: the quest is no longer routable at all - INFO 273043401663532546 of the same topic answers
    # with TGglove == 0, the value gloveScript writes while the glove is not worn, and the route cannot turn it.
    # The faction seed of this test is still the one the planner makes for the INFO it does ask.
    assert not quest["routable"], quest
    assert "TGglove is written by gloveScript from OnPCEquip" in quest["reason"], quest
    seeds = [seed for seed in quest["seeds"] if seed["what"] == "faction_rank"]
    assert any((seed.get("id") or "").lower() == "stacey" for seed in seeds), seeds
    faction = (planner.npcs.get("stacey", {}).get("faction") or "").lower()
    assert faction, "stacey has no faction in the NPC_ record"
    cell = next(step["player_cell"] for step in quest["steps"] if step["op"] == "ask")
    player = planner._filter_player("tg_ss_generosity1",
                                    [{"op": "seed", "what": "faction_rank", "id": "stacey", "value": 0}],
                                    cell)
    assert player.rank_in(faction) == 0, player.faction_ranks
    assert "stacey" not in player.faction_ranks, player.faction_ranks


def test_a_shadow_with_a_higher_data_disposition_is_turned_off_by_a_disposition_seed(planner):
    """Filter::testDisposition: the INFO needs the actor's disposition >= its DATA disposition.

    town_Tel_Vos_ashur, topic "trade goods wanted", ashur-dan of Zainab Camp: INFO 16264196901221710107 (no
    actor, cell "Zainab Camp", disposition 30, Journal town_Tel_Vos >= 10) answers before INFO 728280721362531967
    (disposition 0, the same journal condition). The only way to turn it off is a disposition of the speaker below
    30 and not below 0.
    """
    topic, info = planner.infos["728280721362531967"]
    row, why = planner._speaker_row(info, "ashur-dan")
    assert row is not None, why
    so_far = [{"op": "seed", "what": "journal", "id": "town_tel_vos", "index": 10}]
    seeds = planner._blockers_for(topic, row, "town_tel_vos", info, so_far)
    disp = [seed for seed in seeds if seed["what"] == "disposition"]
    assert disp, seeds
    assert disp[0]["id"].lower() == "ashur-dan" and 0 <= disp[0]["value"] < 30, disp
    picked = planner._filter_pick(topic, row, "town_tel_vos", so_far + seeds)
    assert picked is not None and str(picked["id"]) == str(info["id"]), picked


def test_the_planner_globals_are_the_values_the_world_holds(planner):
    """The planner reads the GLOB table through mwinterp.fill_globals, like the Simulator does.

    TGglove is the case the two used to disagree on: its GLOB record holds four bytes of text, so the raw float
    is 6.16e28 and the world starts with INT_MIN (the x86 cast of a value that does not fit an int). The planner
    now takes the same conversion, and on top of it the value the script of the glove writes while it is not
    worn: the script runs every frame of the game, so TGglove is 0 in the running world.
    """
    filled = mwinterp.fill_globals(planner.globals_raw)
    world = planner.world_globals()
    assert filled["tgglove"]["value"] == -2147483648
    assert world["tgglove"]["value"] == 0
    changed = {name for name in world if world[name]["value"] != filled[name]["value"]}
    assert changed <= set(planner.equip_globals)  # only the equip globals differ from the record value
    for name, one in planner.equip_globals.items():
        assert world[name]["value"] == one["value"]
    simulator = qr.Simulator(planner)
    assert simulator.new_world().globals["tgglove"]["value"] == 0
    for name in planner.equip_globals:
        assert simulator.new_world().globals[name]["value"] == world[name]["value"]


def test_the_equip_globals_and_the_items_that_carry_them(planner):
    """Every global an OnPCEquip script writes, with its script and the records that carry that script."""
    equip = planner.equip_globals
    assert "tgglove" in equip
    glove = equip["tgglove"]
    assert glove["script"] == "gloveScript"
    assert glove["value"] == 0 and glove["equipped"] == 1
    assert glove["items"] == ["common_glove_r_balmolagmer"]
    assert equip["wearinghelmhhda"]["script"] == "disguisedArmor"
    assert equip["wearinghelmhhda"]["value"] == 0
    assert "wraithguardequipped" in equip


def test_the_glove_info_answers_for_the_planner_before_any_equip(planner):
    """INFO 273043401663532546 of the topic Hlervu Locket asks TGglove == 0, and the planner sees it pass.

    The route cannot equip the glove, so the state the planner builds is the state the game has: the glove is not
    worn and TGglove is 0. The INFO that says "You aren't wearing the gloves" therefore answers.
    """
    topic, info = planner.infos["273043401663532546"]
    condition = next(c for c in info["conditions"] if c["function"] == "Function_Global")
    assert condition["name"].lower() == "tgglove" and condition["compare"] == "==" and condition["value"] == 0
    rows = planner.cells.find("stacey")
    assert rows, "stacey has no reference in the file"
    speaker = planner._filter_speaker(rows[0], [])
    state = planner._filter_state(speaker, [])
    assert state.globals["tgglove"] == 0.0
    assert dialogue.select_compare(condition["compare"], state.globals["tgglove"], condition["value"])


def test_a_condition_on_the_worn_value_of_an_equip_global_is_unroutable(planner):
    """An INFO that needs TGglove == 1 cannot be played: the runner has no way to put the glove on the player."""
    info = {"id": "test-info", "disposition": 0, "conditions": [
        {"function": "Function_Global", "name": "TGglove", "compare": "==", "value": 1}]}
    rows = planner._info_seed_rows("tg_ss_generosity1", info, "stacey", "stacey", [])
    assert len(rows) == 1 and rows[0]["op"] == "unroutable"
    why = rows[0]["why"]
    assert "TGglove is written by gloveScript from OnPCEquip" in why
    assert "common_glove_r_balmolagmer" in why and "the runner cannot equip" in why
    # The value the world already has satisfies the opposite condition without any seed.
    other = {"id": "test-info-2", "disposition": 0, "conditions": [
        {"function": "Function_Global", "name": "TGglove", "compare": "==", "value": 0}]}
    rows = planner._info_seed_rows("tg_ss_generosity1", other, "stacey", "stacey", [])
    assert all(one["op"] != "unroutable" for one in rows)


def test_generosity1_is_not_routable_because_of_the_glove_info(planner):
    """The quest of the game run: INFO #2 of Hlervu Locket answers first and cannot be turned off."""
    out = qr.build(planner, only=["TG_SS_Generosity1"])
    quest = out["quests"][0]
    assert quest["id"] == "TG_SS_Generosity1"
    assert not quest["routable"]
    assert "TGglove is written by gloveScript from OnPCEquip" in quest["reason"]


def test_a_rank_requirement_condition_is_unroutable(planner):
    """Filter::testRankRequirement is not in dialogue.py nor in MwDialogue.cpp: no INFO with it ever passes."""
    info = {"id": "2746832535745532019", "disposition": 0, "conditions": [
        {"function": "Function_RankRequirement", "name": "", "compare": "==", "value": 3}]}
    rows = planner._info_seed_rows("mg_advancement", info, "edwinna elbert", "edwinna elbert", [])
    assert len(rows) == 1 and rows[0]["op"] == "unroutable", rows
    why = rows[0]["why"]
    assert "Function_RankRequirement is not answered by dialogue.py and MwDialogue.cpp" in why
    assert "filter.cpp 360-380" in why and "skills, attributes and faction reputation" in why
    # Function_RankLow / Function_RankHigh are still answered by the faction rank of the speaker.
    low = {"id": "test-ranklow", "disposition": 0, "conditions": [
        {"function": "Function_RankLow", "name": "", "compare": "==", "value": 1}]}
    rows = planner._info_seed_rows("mg_advancement", low, "edwinna elbert", "edwinna elbert", [])
    assert rows and rows[0]["op"] == "seed" and rows[0]["what"] == "faction_rank", rows


def test_the_rank_requirement_indices_are_left_out_with_the_reason(planner):
    """HR_MudcrabNest and MG_Advancement: the index whose only advancer asks Function_RankRequirement is left
    out and the route says why; no step of a route plays an INFO with that condition."""
    out = qr.build(planner, only=["HR_MudcrabNest", "MG_Advancement"])
    for quest in out["quests"]:
        note = " ".join(quest.get("notes") or [])
        assert "Function_RankRequirement is not answered by dialogue.py and MwDialogue.cpp" in note, quest
        for step in quest["steps"]:
            info = planner.infos.get(str(step.get("info") or ""))
            if info:
                assert not any(c["function"] == "Function_RankRequirement"
                               for c in info[1]["conditions"]), (quest["id"], step)


def test_a_shadow_the_route_cannot_turn_off_makes_the_route_unroutable(planner):
    """town_Tel_Vos_ashur: INFO 16264196901221710107 of the topic answers before the advancer INFO 56822687351231947."""
    out = qr.build(planner, only=["town_Tel_Vos_ashur"])
    quest = out["quests"][0]
    assert not quest["routable"], quest
    assert "INFO 16264196901221710107 of the topic trade goods wanted answers first" in quest["reason"]
    assert "under every state the route can seed" in quest["reason"]
    assert "INFO 56822687351231947" in quest["reason"]


def test_a_shadow_of_a_topic_is_not_turned_off_by_a_seed_that_kills_the_route(planner):
    """The blocker of a journal condition that also rejects the route's own INFO is not a seed.

    Portion 17b: the shadow is recorded as `op: "shadow"`, not as an `unroutable` blocker - the planner does not
    pre-empt the simulator with its estimate of the state. `build` turns it into the reason only when the replay
    of this route really fails on that same INFO (test_a_shadow_the_route_cannot_turn_off_makes_the_route_unroutable).
    """
    topic = planner.store.dialogues["trade goods wanted"]
    row = planner.cells.find("ashur-dan")[0]
    info = planner.infos["56822687351231947"][1]
    so_far = [{"op": "seed", "what": "journal", "id": "town_tel_vos", "index": 10}]
    seeds = planner._blockers_for(topic, row, "town_tel_vos", info, so_far, expect=5)
    assert seeds and seeds[0]["op"] == "shadow", seeds
    assert str(16264196901221710107) in seeds[0]["why"]


def test_the_runner_only_presses_a_container_or_a_named_activator(planner):
    """What Data/MwCellPlan.cpp:117-131 builds a UMwActivatableComponent for, and what it does not."""
    assert planner._activatable_kind("active_DAE_B_Bo_Head") == "activator"
    assert planner._activatable_kind("Ex_DAE_Boethiah_fixed") == "activator"
    assert planner._activatable_kind("processus vitellius") == "actor"
    assert planner._activatable_kind("misc_dwrv_ark_cube00") == "item"
    assert planner._activate_block("a1_2_antabolisinformant",
                                   {"kind": "script", "index": 7,
                                    "where": {"script": "Dwemer_box", "records": ["misc_dwrv_ark_cube00"]}}, 5)
    assert planner._activate_block("mv_deadtaxman",
                                   {"kind": "script", "index": 10,
                                    "where": {"script": "processusScript", "records": ["processus vitellius"]}}, 5)


def test_a_press_writes_only_the_branch_it_reaches(planner):
    """Dwemer_box writes 7 on the press; DaedraBoethiah writes 20 and 30 only when its local State is 10."""
    assert planner._onactivate_journal_writes("a1_2_antabolisinformant", "Dwemer_box", 5) == [7]
    assert planner._onactivate_journal_writes("da_boethiah", "DaedraBoethiah", 10) == []
    # fix 2: the branch of DaedraBoethiah2 that writes 70 sits under `Player->SayDone == 1`, a condition the
    # press cannot make, so it is not reached and the advancer is dropped (this assertion pinned the old rule
    # that an unknown condition keeps the journal line)
    writes = planner._onactivate_journal_writes("da_boethiah", "DaedraBoethiah2", 61)
    assert writes == [], writes


def test_a1_2_goes_back_past_the_arkngthand_cube(planner):
    out = qr.build(planner, only=["A1_2_AntabolisInformant"])
    quest = out["quests"][0]
    assert quest["routable"], quest["reason"]
    assert not [s for s in quest["steps"] if s["op"] == "activate"]
    assert 7 in quest["skipped_indices"]
    assert "misc_dwrv_ark_cube00 is a item record" in quest["notes"][1]


def test_mv_dead_taxman_leaves_index_10_out(planner):
    out = qr.build(planner, only=["MV_DeadTaxman"])
    quest = out["quests"][0]
    assert quest["routable"], quest["reason"]
    assert not [s for s in quest["steps"] if s["op"] == "activate"]
    assert 10 in quest["skipped_indices"]
    assert "processus vitellius is a actor record" in quest["notes"][1]


def test_da_boethiah_has_no_press_that_moves_the_last_index(planner):
    """Portion 19, fix 2: the OnActivate branch of DaedraBoethiah2 is not reachable, so DA_Boethiah has no route.

    This test of portion 18 asserted the press of Ex_DAE_Boethiah_fixed moves the journal to 70. It is changed
    because it pinned the rule that a journal line under a condition the planner cannot compute (here
    `Player->SayDone == 1`) is kept; the game shows the branch does not run, and fix 2 counts an unknown
    condition as not reachable.
    """
    out = qr.build(planner, only=["DA_Boethiah"])
    quest = out["quests"][0]
    assert not quest["routable"], quest["steps"]
    assert quest["reason"].startswith("no_path_from_0_to_70"), quest["reason"]
    assert ("DaedraBoethiah2 writes da_boethiah only in a branch the press of Ex_DAE_Boethiah_fixed does not reach"
            in quest["reason"]), quest["reason"]
    assert "the search can stand at" in quest["reason"], quest["reason"]


def test_an_unknown_condition_of_an_onactivate_branch_is_not_reachable(planner):
    """`Player->SayDone` is not a condition the press can make, so the journal line under it is not reached."""
    assert planner._onactivate_journal_writes("da_boethiah", "DaedraBoethiah2", 61) == []
    assert planner._activate_block("da_boethiah", {
        "kind": "script", "index": 70,
        "where": {"script": "DaedraBoethiah2", "records": ["ex_dae_boethiah_fixed"]}, "conditions": []}, 61)
    # a branch the press provably reaches still writes: the box of A1_2 writes 7 when the journal stands at 5
    assert planner._onactivate_journal_writes("a1_2_antabolisinformant", "Dwemer_box", 5) == [7]


def test_a_branch_reached_straight_from_the_start_is_a_path(planner):
    """Fix 1: FG_DebtOrc index 200 is moved by an INFO that needs Journal FG_DebtOrc == 0, so the route goes
    from the start straight to 200 instead of stopping at 100 with `no_path_from_0_to_200`."""
    quest = next(one for one in planner.report["quests"] if one["id"] == "FG_DebtOrc")
    route = planner.route(quest)
    assert not route["reason"], route["reason"]
    assert route["chain"] == [200], route["chain"]
    assert route["skipped_indices"] == [10, 50, 100], route["skipped_indices"]
    assert route["steps"][-1]["expect"] == 200, route["steps"][-1]
    assert any("goes past them: 10,50,100" in note for note in route["notes"]), route["notes"]


def test_the_journal_search_steps_on_the_most_indices(planner):
    """Fix 1: between the start and the last index the search takes the path that reads the most entries.

    FG_SuranBandits can jump from 0 to 110, but 10 -> 30 -> 110 is a path too, and it is the one taken.
    """
    quest = next(one for one in planner.report["quests"] if one["id"] == "FG_SuranBandits")
    route = planner.route(quest)
    assert not route["reason"], route["reason"]
    assert len(route["chain"]) > 1, route["chain"]
    assert route["chain"][-1] == quest["last_index"], route["chain"]
    assert all(a < b for a, b in zip(route["chain"], route["chain"][1:])), route["chain"]


def test_a_no_path_reason_names_the_condition_the_target_needs(planner):
    """Fix 1: IC4_scrib_A index 1 is moved only by an INFO that asks Journal IC4_scrib_A >= 1, so the quest
    cannot be routed and the reason says what the target's advancer needs and where the search can stand."""
    quest = next(one for one in planner.report["quests"] if one["id"] == "IC4_scrib_A")
    route = planner.route(quest)
    assert route["reason"].startswith("no_path_from_0_to_1"), route["reason"]
    assert "Journal ic4_scrib_a >= 1" in route["reason"], route["reason"]
    assert "the search can stand at 0" in route["reason"], route["reason"]


def test_romance_ahnassi_keeps_its_step_to_index_32(planner):
    """Romance_Ahnassi has no activate step at all, so the new rule leaves it as it was (portion 17)."""
    out = qr.build(planner, only=["Romance_Ahnassi"])
    quest = out["quests"][0]
    assert any(step.get("expect") == 32 for step in quest["steps"]), quest["steps"]
    assert not [step for step in quest["steps"] if step["op"] == "activate"]


def test_a_pcgender_condition_is_tested_against_the_runner_s_male_player(planner):
    """Fix 1 (portion 20): filter.cpp 335-337 Function_PcGender returns 0 for a male player, 1 for a female one.
    MwQuestRun.cpp line 728 sets Runner.bFemale = false and only the same_gender seed (ApplySeed 522-536) can
    change it, so the runner's player is male: a pcgender condition the male player satisfies needs no seed, one
    she does not is not routable - ApplySeed has no seed for the player's gender."""
    male = planner.infos["1774643442223216683"][1]          # MV_VictimRomance, Function_PcGender == 0
    rows = planner._info_seed_rows("mv_victimromance", male, "maurrie aurmine", "maurrie aurmine")
    assert not [one for one in rows if one["what"] == "pcgender"], rows
    assert any(c["function"] == "Function_PcGender" and c["value"] == 0 for c in male["conditions"])

    female = planner.infos["2829522118217825567"][1]        # MV_VictimRomance, Function_PcGender == 1
    rows = planner._info_seed_rows("mv_victimromance", female, "maurrie aurmine", "maurrie aurmine")
    bad = [one for one in rows if one["what"] == "pcgender"]
    assert bad and bad[0]["op"] == "unroutable", rows
    assert "the runner's player is male and MwQuestRun.cpp ApplySeed has no seed for the player's gender" \
        in bad[0]["why"], bad[0]["why"]

    info = {"id": "test-gender", "conditions": [{"function": "Function_PcGender", "name": "",
                                                "compare": "<", "value": 1}],
            "disposition": 0, "pc_rank": -1, "pc_faction": ""}
    assert planner._info_seed_rows("test", info, "nerevar", "nerevar") == []   # 0 < 1: the male player passes


def test_mv_victimromance_is_routed_without_a_pcgender_seed(planner):
    """Fix 1: the INFO asking for a female player is dropped and the route goes through the male one, so the
    quest is simulated ok with no pcgender seed at all (at 385b951 the game refused step 16 seed pcgender)."""
    out = qr.build(planner, only=["MV_VictimRomance"])
    quest = out["quests"][0]
    assert quest["simulated"] == "ok", quest
    seeds = [step for step in quest["steps"] if step["op"] == "seed"]
    assert not [one for one in seeds if one["what"] == "pcgender"], seeds
    assert not [one for one in seeds if one.get("kind_unhandled")], seeds


def test_a_condition_with_no_rule_is_unroutable_and_not_a_seed(planner):
    """Fix 2: MwQuestRun.cpp ApplySeed knows no seed for a function the planner has no rule for, so such a
    condition makes the route unroutable instead of a seed marked kind_unhandled (the game refuses it)."""
    info = {"id": "test-unknown", "conditions": [{"function": "Function_PcClothingModifier", "name": "",
                                                 "compare": ">", "value": 10}],
            "disposition": 0, "pc_rank": -1, "pc_faction": ""}
    rows = planner._info_seed_rows("test", info, "nerevar", "nerevar")
    assert len(rows) == 1 and rows[0]["op"] == "unroutable", rows
    assert rows[0]["what"] == "pcclothingmodifier" and "Function_PcClothingModifier" in rows[0]["why"], rows
    assert not rows[0].get("kind_unhandled"), rows


def test_no_route_of_the_report_seeds_a_function_the_runner_does_not_know(report):
    """Fix 2: no simulated-ok route carries a seed with kind_unhandled; every seed is one ApplySeed knows."""
    for one in report["quests"]:
        for step in one["steps"]:
            if step["op"] == "seed":
                assert not step.get("kind_unhandled"), (one["id"], step)
                assert step["what"] in RUNNER_SEED_KINDS, (one["id"], step)


def test_the_out_of_uniform_greeting_is_turned_off_by_a_rank(planner):
    """Fix: Function_FactionRankDiff is a blocker seed - the player's rank in the speaker's faction.

    filter.cpp 398-408: Function_FactionRankDiff is the player's rank in the primary faction of the actor minus
    the actor's rank in it. Greeting 1 INFO 2350315055279237208 ("You're out of uniform. Talk to me when you're
    serious.", Function_FactionRankDiff <= 1, Function_Global WearingLegionUni == 0) says goodbye and ends the
    conversation. WearingLegionUni is an equip global the runner cannot change (portion 16), so the rank is the
    only seed: radd hard-heart is rank 7 of the Imperial Legion, so the player has to reach rank 9 (7 + 2, capped
    at the top rank 9) for the greeting to stop answering.
    """
    row = planner.cells.find("radd hard-heart")[0]
    topic, greeting = planner.infos["2350315055279237208"]
    route = planner.infos["111349392731216268"][1]          # the INFO of IL_ScrapMetal
    made = [{"op": "seed", "what": "faction_rank", "id": "imperial legion", "value": 0, "why": "a member"}]
    seeds = planner._blocker_seeds(topic, row, "il_scrapmetal", route, greeting, made)
    rank = [one for one in seeds if one["what"] == "faction_rank"]
    assert len(rank) == 1 and rank[0]["value"] == 9 and rank[0]["id"] == "imperial legion", seeds
    assert "FactionRankDiff" in rank[0]["why"], rank[0]["why"]
    speaker = planner._filter_speaker(row, made + rank)
    player = planner._filter_player("il_scrapmetal", made + rank, planner.cells.player_cell(row))
    state = planner._filter_state(speaker, made + rank)
    hit, _ = dialogue.greetings(planner.store, speaker, player, state, search_all=False, strict=True)
    assert hit and str(hit[0][1]["id"]) != "2350315055279237208", hit[:1]
    assert "goodbye" not in (hit[0][1].get("result_script") or "").lower(), hit[0][1]["text"]
    assert dialogue.test_conditions(route, speaker, player, state, strict=False)[0], route["conditions"]

    # The seed is not made when the rank it gives the player breaks the INFO of the route itself: an INFO that
    # asks Function_RankLow <= 5 of the Legion cannot answer at rank 9, so the greeting stays a blocker.
    asks_rank = dict(route)
    asks_rank["conditions"] = [{"rule": "", "unknown": "0", "type": "1", "tag": "0", "compare": "<=",
                                "name": "", "index": 0, "function": "Function_RankLow", "argument": 0,
                                "select_type": "integer", "value_type": "int", "value": 5}]
    seeds = planner._blocker_seeds(topic, row, "il_scrapmetal", asks_rank, greeting, made)
    assert not [one for one in seeds if one["what"] == "faction_rank"], seeds


def test_a_route_never_lowers_a_rank_it_already_set(planner):
    """Fix: a faction_rank seed of a rank lower than an earlier seed of the same route is not emitted.

    MwQuestRun.cpp ApplySeed sets the rank exactly (State->SetPlayerFactionRank, read only), so the seed of
    step 12 of IL_Damsel (faction_rank Imperial Legion 0, the membership seed of a later advancer) took the
    player back to rank 0 after step 4 gave rank 9, and the Imperial Legion greeting answered in the game while
    the Simulator, which keeps max(rank, held), never saw the drop.
    """
    made = [{"op": "seed", "what": "faction_rank", "id": "imperial legion", "value": 9, "why": "test"}]
    assert planner._rank_seed("Imperial Legion", 0, made, "a lower rank") is None, made
    assert planner._rank_seed("imperial legion", 9, made, "the same rank")["value"] == 9
    # A person id resolves to that NPC's faction, the same way _filter_player and the Simulator read it.
    speaker = planner.cells.find("radd hard-heart")[0]["base_id"]
    assert planner._rank_seed(speaker, 0, made, "a lower rank") is None, made
    # An INFO that needs a rank the route no longer holds is not routable: the step gets a reason, the
    # higher rank is not kept in silence.
    low = planner._rank_seed("imperial legion", 0, made, "a lower rank",
                             cond={"function": "Function_RankLow", "compare": "<=", "value": 5,
                                   "info_id": "1"}, want=True)
    assert low["op"] == "unroutable" and "rank 9" in low["why"], low
    # The blocker of the greeting: rank 9 already makes Function_FactionRankDiff <= 1 false, so the route
    # does not need the membership seed of rank 0 and IL_Damsel has no lowering seed at all.
    out = qr.build(planner, only=["IL_Damsel"])
    quest = out["quests"][0]
    assert quest["routable"] and quest["simulated"], quest["reason"]
    ranks = [one for one in quest["seeds"] if one["what"] == "faction_rank"]
    held = -1
    for seed in ranks:
        faction = planner._faction_of(seed.get("id"))
        assert int(seed["value"]) >= held, (faction, held, seed)
        held = max(held, int(seed["value"]))
    assert len(ranks) == 2 and held == 9, ranks


def test_mv_thief_trader_ask_expects_the_journal_the_route_stands_at(planner):
    """Fix (portion 23): an ask that shows a button expects the journal the route already has, not the lower
    index its INFO writes. GetJournalIndex keeps the highest entry of the topic (mwinterp.add_journal_entry),
    so INFO 3025081672668520201 (Journal "MV_ThiefTrader" 10) asked while the route stands at 15 leaves the
    journal at 15: the expect is max(at, moved), not 10."""
    out = qr.build(planner, only=["MV_ThiefTrader"])
    quest = out["quests"][0]
    assert quest["routable"] and quest["simulated"] == "ok", quest["reason"]
    asks = [s for s in quest["steps"] if s["op"] == "ask" and s["info"] == "3025081672668520201"]
    assert len(asks) >= 2, asks
    assert asks[0]["expect"] == 10 and asks[1]["expect"] == 15, asks
    assert all(int(s["expect"]) >= 10 for s in asks), asks


def test_romance_ahnassi_one_info_advances_two_indices_and_answers_once(planner):
    """Fix (portion 23): INFO 30744916578855883 writes both Journal 60 and Journal 50, so one click reaches
    indices 50 and 60. The route steps on 50 and leaves 60 out: asking the same INFO a second time is not a
    route the game plays (INFO 1516726798376127158 then answers the topic and shows no button)."""
    out = qr.build(planner, only=["Romance_Ahnassi"])
    quest = out["quests"][0]
    assert quest["routable"] and quest["simulated"] == "ok", quest["reason"]
    asked = [s for s in quest["steps"] if s.get("info") == "30744916578855883"]
    assert len(asked) == 1 and asked[0]["op"] == "choose" and asked[0]["expect"] == 60, asked
    assert 50 in quest["chain"] and 60 in quest["skipped_indices"], (quest["chain"], quest["skipped_indices"])
    assert quest["last_index"] == 95 and quest["chain"][-1] == 95, quest["chain"]


def test_hr_mudcrab_nest_is_not_routable_because_of_the_shadow_info(planner):
    """Fix (portion 23): INFO 1986149661173028475 of the topic hostile mudcrabs answers before INFO
    1047220465778425 under every state the route can seed, and its only turnable condition is the journal of
    this very quest, which the route cannot put back to 0. The shadow is confirmed only when the simulation
    really fails on it (build, _confirmed_shadow)."""
    out = qr.build(planner, only=["HR_MudcrabNest"])
    quest = out["quests"][0]
    assert not quest["routable"] and quest["simulated"] == "no", quest
    assert "1986149661173028475" in quest["reason"], quest["reason"]
    assert "answers first" in quest["reason"], quest["reason"]


def test_mt_writ_oran_is_not_routable_when_its_ask_asks_its_own_journal(planner):
    """Fix (portion 23b): INFO 1709420591376330367 asks Function_Journal MT_WritOran >= 10 and the replay
    stands at 0 when it fails, so the filter answers another INFO (Goodbye) and index 10 can never be played.
    Simulator.run returns the journal index of the failure ("journal") and build turns it into a reason next
    to _confirmed_shadow; a route the simulator calls ok is never touched."""
    out = qr.build(planner, only=["MT_WritOran"])
    quest = out["quests"][0]
    assert not quest["routable"] and quest["simulated"] == "no", quest
    assert "1709420591376330367" in quest["reason"], quest["reason"]
    assert ">= 10" in quest["reason"] and "stands at 0" in quest["reason"], quest["reason"]
    # The simulator itself still reports the index it stood at, so the reason can name it.
    survey_row = next(q for q in planner.report["quests"] if q["id"] == "MT_WritOran")
    route = planner.route(survey_row)
    outcome = qr.Simulator(planner).run(route)
    assert outcome["simulated"] == "fail" and outcome.get("journal") == 0, outcome


def test_same_gender_zero_is_already_true_for_a_female_speaker(planner):
    """Fix 1 (portion 24): filter.cpp 492-503 Function_SameGender is true when the player is of the speaker's
    sex. MwQuestRun.cpp line 728 sets Runner.bFemale = false at the start of the run and only the same_gender
    seed (ApplySeed 522-536) changes it, so the runner's player is male. Dratha and Raven Omayn are female
    NPC_ records, so Function_SameGender == 0 already holds with no seed - the same answer dialogue.py gives
    with dialogue.Player(female=False). A male speaker asking == 0 stays unroutable."""
    info = planner.infos["3612301291764127765"][1]        # Telvanni Hortator / dratha, Function_SameGender == 0
    assert planner.npcs["dratha"]["female"], planner.npcs["dratha"]
    rows = planner._info_seed_rows("b7_drathahort", info, "dratha", "dratha")
    assert not [one for one in rows if one["what"] == "same_gender"], rows

    male = {"id": "test-gender", "conditions": [{"function": "Function_SameGender", "name": "",
                                                 "compare": "==", "value": 0}],
            "disposition": 0, "pc_rank": -1, "pc_faction": ""}
    rows = planner._info_seed_rows("test", male, "crassius curio", "crassius curio")
    assert len(rows) == 1 and rows[0]["op"] == "unroutable", rows
    assert "NOT of the gender of crassius curio" in rows[0]["why"], rows[0]["why"]


def test_b7_dratha_hort_walks_the_indices_the_gender_seed_unlocks(planner):
    """Fix 1: with the male player Function_SameGender == 0 is true for the female speakers, so indices 10 and
    30 of B7_DrathaHort are now stepped on and no same_gender seed is written for them."""
    # Portion 25: `build` now finds B7 a route that leaves the blocked branch out (chain [10,60]), so the gender
    # rule is checked on the planner's own chain, before the skip search.
    row = next(one for one in planner.report["quests"] if one["id"] == "B7_DrathaHort")
    quest = planner.route(row)
    assert 10 in quest["chain"] and 30 in quest["chain"], quest["chain"]
    assert "Function_SameGender == 0" not in str(quest["notes"]), quest["notes"]


def test_a_choice_shower_names_the_info_that_answers_first(planner):
    """Fix 2 (portion 24): Filter::search answers with the FIRST INFO of the topic that passes, so the reason
    for a button that never appears must name that INFO and its conditions, not only say that no INFO of the
    topic shows the choice (B5_ArobarHort: INFO 433412842268101273, Function_Global == RedoranMurdered 2)."""
    topic, info = planner.infos["117446442114211947"]     # B5_ArobarHort 60, Function_Choice == 3
    row, _ = planner._speaker_row(info, "miner arobar")
    so_far = [{"op": "seed", "what": "journal", "id": "B5_ArobarHort", "index": 10},
              {"op": "seed", "what": "global", "id": "RedoranMurdered", "value": 2}]
    shower, reason = planner._choice_shower(topic, row, "B5_ArobarHort", so_far, 3, {})
    assert shower is None, shower
    assert "answers INFO 433412842268101273" in reason and "not INFO 129001121962487496" in reason, reason


def test_a_route_blocked_at_the_last_index_is_found_by_leaving_the_chain_out(planner):
    """Fix (portion 25): the reason "no advancer of the last index can be played" now goes through the skip
    search too. MV_SkoomaCorpse: the INFO of index 30 (Note From Ernil, Function_Journal >= 20) answers first
    for tsiya and its result script has no button 2, so no advancer of the last index can be played after the
    route stepped on 10 and 20; leaving every intermediate index out makes the journal go 0 -> 30 and the route
    simulates ok."""
    sim = qr.Simulator(planner)
    quest = next(one for one in planner.report["quests"] if one["id"] == "MV_SkoomaCorpse")
    base = planner.route(quest)
    assert "no advancer of the last index can be played" in base["reason"], base["reason"]
    assert len(base["chain"]) > 1, base["chain"]
    found = qr._skip_search(planner, sim, quest, base, {"simulated": "no", "reason": base["reason"]},
                                last_try=True)
    assert found, "a route that leaves the intermediate indices out should be playable"
    alt = found["route"]
    assert found["outcome"]["simulated"] == "ok", found["outcome"]
    assert not alt["reason"], alt["reason"]
    assert alt["last_index"] == quest["last_index"], alt["last_index"]
    assert not [i for i in base["chain"] if i != quest["last_index"] and i in alt["chain"]], (base["chain"], alt["chain"])
    assert any("leaves out every journal index" in note for note in alt["notes"]), alt["notes"]
    # build() turns that found route into a routable row with no reason
    row = qr.build(planner, only=["MV_SkoomaCorpse"])["quests"][0]
    assert row["routable"] and not row["reason"] and row["simulated"] == "ok", (row["routable"], row["reason"], row["simulated"])


# ---------------------------------------------------------------- the scene filter (runtime step 29 portion 3)
#
# The game builds its scene from config/scenes/vvardenfell.json: with `cells: "all_exterior"` and
# `exterior_files: ["Morrowind.esm"]` only the exterior grids those files define are in the scene, so a route
# that steps on a grid only Bloodmoon or Tribunal defines cannot be played (the C++ runner says
# "goto the scene has no cell x,y"). These tests build a tiny load order with one grid in the scene and one
# outside it.

import struct  # noqa: E402
from pathlib import Path  # noqa: E402
from esm_write import write_esm  # noqa: E402


def _z(text: str) -> bytes:
    return text.encode("latin-1") + b"\x00"


def _cell(grid: tuple, refs=(), interior=False) -> tuple:
    """One CELL record: the grid (or the interior flag) and its references."""
    flags = 1 if interior else 0
    subs = [("DATA", struct.pack("<Iii", flags, grid[0], grid[1]))]
    for refnum, base in refs:
        subs.append(("FRMR", struct.pack("<I", refnum)))
        subs.append(("NAME", _z(base)))
        subs.append(("DATA", struct.pack("<6f", 1.0, 2.0, 3.0, 0.0, 0.0, 0.0)))
    return ("CELL", 0, subs)


def _npc(name: str) -> tuple:
    return ("NPC_", 0, [("NAME", _z(name)), ("MODL", _z("n/npc.nif"))])


def tiny_esm(path: Path, grids: list[tuple], refs_by_grid: dict | None = None) -> Path:
    """A minimal ESM: the TES3 header, the NPC_ records it has, and one exterior CELL per grid."""
    refs_by_grid = refs_by_grid or {}
    records = [("TES3", 0, [("HEDR", b"\x00" * 300)])]
    for grid in grids:
        records.append(_cell(grid, refs_by_grid.get(grid, [])))
    write_esm(path, records)
    return path


@pytest.fixture()
def tiny_load_order(tmp_path):
    """base.esm defines grid (0,0) and (-19,23); extra.esm defines only (-22,17), the Bloodmoon case."""
    base = tiny_esm(tmp_path / "base.esm", [(0, 0), (-19, 23)],
                   {(0, 0): [(1, "speaker_a")], (-19, 23): [(2, "speaker_a")]})
    extra = tiny_esm(tmp_path / "extra.esm", [(-22, 17)],
                    {(-22, 17): [(3, "speaker_a")]})
    return [base, extra]


def test_scene_exterior_grids_are_the_grids_of_the_exterior_files(tmp_path, tiny_load_order):
    scene = tmp_path / "scene.json"
    scene.write_text(json.dumps({"name": "s", "cells": "all_exterior", "exterior_files": ["base.esm"]}),
                     encoding="utf-8")
    grids = qr.scene_exterior_grids(tiny_load_order, scene)
    assert grids == {"0,0", "-19,23"}, grids
    # a grid only the second file defines is not in the scene
    assert "-22,17" not in grids
    # every file of the load order: the old behaviour, but written out
    scene.write_text(json.dumps({"name": "s", "cells": "all_exterior",
                                 "exterior_files": ["base.esm", "extra.esm"]}), encoding="utf-8")
    assert qr.scene_exterior_grids(tiny_load_order, scene) == {"0,0", "-19,23", "-22,17"}
    # no key at all: every exterior grid of the load order is in the scene
    scene.write_text(json.dumps({"name": "s", "cells": "all_exterior"}), encoding="utf-8")
    assert qr.scene_exterior_grids(tiny_load_order, scene) is None
    # a file of exterior_files that is not in the load order is an error naming it, as the C++ loader does
    scene.write_text(json.dumps({"name": "s", "cells": "all_exterior", "exterior_files": ["nope.esm"]}),
                     encoding="utf-8")
    with pytest.raises(ValueError, match="exterior_files names nope.esm, which is not in the load order"):
        qr.scene_exterior_grids(tiny_load_order, scene)


def test_cells_find_returns_the_references_in_the_scene_first(tiny_load_order):
    merged = content.load_content(tiny_load_order)
    outside_first = qr.Cells(merged)                       # no scene: the order of the cells, as before
    inside = qr.Cells(merged, scene_grids={"0,0", "-19,23"})
    assert [r["cell"] for r in outside_first.find("speaker_a")] == ["-19,23", "-22,17", "0,0"]
    rows = inside.find("speaker_a")
    assert [r["cell"] for r in rows] == ["-19,23", "0,0", "-22,17"], [r["cell"] for r in rows]
    # the two grids of the scene come first, in the cell order, and the grid outside the scene last
    assert all(inside.in_scene(r) for r in rows[:2]) and not inside.in_scene(rows[2])
    # an interior reference is always in the scene
    inside_rows = {"cell": "x", "cell_name": "x", "exterior": False, "refnum": 1, "base_id": "y",
                   "pos": {}, "rot": {}, "region": ""}
    assert inside.in_scene(inside_rows)


def test_a_route_that_steps_on_a_grid_outside_the_scene_is_not_routable(tiny_load_order):
    merged = content.load_content(tiny_load_order)
    planner = qr.Planner.__new__(qr.Planner)
    planner.esms = tiny_load_order
    planner.scene_grids = {"0,0", "-19,23"}
    planner.cells = qr.Cells(merged, planner.scene_grids)
    planner._route = lambda row, skip=None: {
        "id": row["id"], "reason": "", "steps": [
            {"op": "goto", "cell": "-22,17", "cell_name": "", "exterior": True, "refnum": 3,
             "base_id": "speaker_a", "pos": {"x": 1.0, "y": 2.0, "z": 3.0}, "why": "the speaker",
             "reference_count": 3},
            {"op": "talk", "speaker": "speaker_a"},
        ], "seeds": [], "notes": [], "shadows": [], "chain": [10]}
    route = planner.route({"id": "q", "last_index": 10, "start_index": 0, "indices": [10], "advancers": []})
    assert route["reason"] == "exterior_cell_-22,17_not_in_scene", route["reason"]
    assert not route["reason"] == ""  # build() reads routable = not reason, so the Simulator never runs

    # the same route with every grid in the scene stays routable
    planner.scene_grids = None
    planner.cells = qr.Cells(merged, None)
    assert planner.route({"id": "q"})["reason"] == ""

    # the first step outside the scene names the reason
    planner.scene_grids = {"0,0"}
    planner.cells = qr.Cells(merged, planner.scene_grids)
    assert planner._outside_scene_cell({"steps": [{"op": "goto", "cell": "0,0", "exterior": True},
                                                  {"op": "goto", "cell": "-19,23", "exterior": True}]}) == \
        "exterior_cell_-19,23_not_in_scene"
    # an interior goto is never the reason
    assert planner._outside_scene_cell({"steps": [{"op": "goto", "cell": "Balmora", "exterior": False}]}) == ""
