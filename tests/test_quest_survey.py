"""The quest survey of roadmap section 3.3 layer 1 (tools/tes3tool/quest_survey.py).

The rows are the ones the module writes to its JSON report: every DIAL of type journal of Morrowind.esm, the
indexes its INFOs hold, the advancers that move them (the result scripts of INFOs and the SCPT scripts), and
the verdict of stage 2. The data tests skip when Morrowind.esm is missing, as the other data tests do.
"""
import json

import pytest

import quest_survey as qs


@pytest.fixture(scope="module")
def report(data_dir, tmp_path_factory):
    """The JSON the module writes for Morrowind.esm, read back from the file."""
    prefix = tmp_path_factory.mktemp("quest_survey") / "quest_survey"
    qs.survey(data_dir / "Morrowind.esm", prefix)
    return json.loads(prefix.with_suffix(".json").read_text(encoding="utf-8"))


def row(report, quest_id):
    for one in report["quests"]:
        if one["id"].lower() == quest_id.lower():
            return one
    raise AssertionError(f"no quest {quest_id}")


# --------------------------------------------------------------------------- stage 1


def test_the_survey_reads_the_journal_topics_and_their_advancers(report):
    assert report["totals"]["quests"] == len(report["quests"]) > 500
    assert report["totals"]["advancers"] == (sum(q["advancer_count"] for q in report["quests"])
                                             + report["totals"]["advancers_unknown_quest"]) > 2000
    # character creation already moved the first main quest (config/start_after_chargen.json)
    assert report["totals"]["start_quests"] == 1


def test_fargoth_ring_is_ready_and_its_indices_are_reachable(report):
    ring = row(report, "MS_FargothRing")
    assert ring["verdict"] == "ready"
    assert ring["missing_systems"] == []
    assert ring["indices"] == [10, 100]
    for index in (10, 100):
        assert index in ring["reachable_indices"]
    assert ring["last_index"] == 100
    # the advancers are Fargoth's own INFOs, on the topic "ring"
    assert ring["advancers"] and all(a["kind"] == "info" for a in ring["advancers"])
    assert {a["where"]["speaker"] for a in ring["advancers"]} == {"fargoth"}
    assert {a["index"] for a in ring["advancers"]} == {10, 100}
    # the ring itself is a requirement the survey notes but does not solve
    assert any(r.startswith("item") and "ring_keley" in r for r in ring["requirements"])


def test_findspymaster_index_1_comes_from_the_start_state(report):
    quest = row(report, "A1_1_FindSpymaster")
    assert quest["start_index"] == 1
    assert 1 in quest["reachable_indices"]
    # the first index an advancer reaches without any condition on the quest itself
    assert quest["first_index"] == 2


def test_a_script_advancer_names_the_records_it_is_on(report):
    # ouch_keening is the script of the Keening artifact and moves C0_Act_C
    quest = row(report, "C0_Act_C")
    scripted = [a for a in quest["advancers"] if a["kind"] == "script"]
    assert scripted
    keening = [a for a in scripted if a["where"]["script"] == "ouch_keening"][0]
    assert keening["index"] == 10
    assert "keening" in keening["where"]["records"]


# --------------------------------------------------------------------------- stage 2


def test_a_quest_that_needs_combat_is_classified_with_combat(report):
    quest = row(report, "FG_BigBosses")
    assert quest["verdict"] == "missing"
    assert quest["missing_systems"] == ["combat"]
    assert "startcombat" in quest["path_names"]
    assert qs.system_of("startcombat") == "combat"


def test_the_totals_are_the_rows_of_the_json(report):
    totals = report["totals"]
    verdicts = {}
    for one in report["quests"]:
        verdicts[one["verdict"]] = verdicts.get(one["verdict"], 0) + 1
    assert totals["ready"] == verdicts.get("ready", 0)
    assert totals["missing"] == verdicts.get("missing", 0)
    assert totals["broken"] == verdicts.get("broken", 0)
    assert totals["ready"] + totals["missing"] + totals["broken"] == totals["quests"]
    by_system = {}
    for one in report["quests"]:
        for system in one["missing_systems"]:
            by_system[system] = by_system.get(system, 0) + 1
    assert totals["missing_by_system"] == by_system
    assert totals["indices"] == sum(len(q["indices"]) for q in report["quests"])
    assert totals["unset_indices"] == sum(len(q["unset_indices"]) for q in report["quests"])
    # every broken quest says why, and a ready quest has nothing missing
    assert all(q["broken"] for q in report["quests"] if q["verdict"] == "broken")
    assert all(not q["broken"] and not q["missing_systems"]
               for q in report["quests"] if q["verdict"] == "ready")


def test_the_system_table_places_every_name_that_occurs(report):
    names = list(report["unsupported_names"])
    assert names, "the survey found no unsupported name at all"
    unplaced = {n for n in names if qs.system_of(n) == "other"}
    assert unplaced == set(report["unplaced_names"])
    for one in report["quests"]:
        for name in one["unplaced_names"]:
            assert name in names
        for system in one["missing_systems"]:
            assert system in qs.SYSTEMS and system != "other"
    # the names of the systems the task names are all placed (and none of them is supported yet)
    for name in ("startcombat", "aifollow", "addspell", "positioncell", "pcexpell", "setpccrimelevel"):
        assert name not in qs.SUPPORTED_NAMES
        assert qs.system_of(name) != "other"


def test_the_text_report_lists_the_totals_and_the_broken_quests(report):
    text = qs.report_text(report)
    assert f"ready {report['totals']['ready']}" in text
    assert "missing by system:" in text
    assert "closest to ready" in text
    for one in report["quests"]:
        if one["verdict"] == "broken":
            assert one["id"] in text
            break
