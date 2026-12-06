"""The quest run report of runtime step 28 portion 26: the log of a batch, the table of every quest, the diff.

No game is started: the runs of game.py quests are done with game.run monkeypatched, as in tests/test_game.py.
"""
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
import game  # noqa: E402
from quests_report import (  # noqa: E402
    BROKEN, CRASH, FAIL, MISSING, NOT_ROUTABLE, NOT_RUN, PASS, SIM_FAIL, UNFINISHED,
    build_table, batch_line, compare, parse_run_log, report_text, totals, write_report,
)


def line(frame: int, text: str) -> str:
    """One UE log line of the runner, with the prefix the engine puts in front of every LogMw line."""
    return f"[2026.11.02-14:55:{frame:02d}:000][{frame}]LogMw: Display: {text}"


def error_line(frame: int, text: str) -> str:
    return f"[2026.11.02-14:55:{frame:02d}:000][{frame}]LogMw: Error: {text}"


PASS_LOG = "\n".join([
    line(1, "quest_run: 2 quests from runtime/cache/reports/quest_routes.json"),
    line(2, "quest_run ok_pass: random100 fixed to 0"),
    line(3, "quest_run ok_pass step 1 goto travelling to Moonmoth Legion Fort, Interior"),
    line(4, "quest_run ok_pass: PASS seeded: journal A1_V_VivecInformants 1"),
    error_line(5, "quest_run ok_fail: FAIL step 3 ask INFO 1986149661173028475 answers first"),
    line(6, "quest_batch: 1/2"),
])

CRASH_LOG = "\n".join([
    line(1, "quest_run ok_crash step 1 goto travelling to Balmora"),
    line(2, "quest_run ok_crash step 2 talk greeting"),
    "LogWindows: Error: === Critical error: ===",
    "LogWindows: Error: Fatal error!",
])

KILLED_LOG = "\n".join([
    line(1, "quest_run ok_killed step 1 goto travelling to Seyda Neen"),
    line(2, "quest_run ok_killed step 2 ask essential supplies"),
])

BATCH_FAIL_LOG = error_line(1, "quest_batch: FAIL no such quest id in the route report")


def test_parse_run_log_reads_pass_fail_and_the_batch_line():
    runs = parse_run_log(PASS_LOG)
    assert runs["batch"] == {"passed": 1, "total": 2}
    assert runs["ok_pass"]["result"] == PASS
    assert runs["ok_pass"]["seeded"] == "journal A1_V_VivecInformants 1"
    assert runs["ok_pass"]["steps"] == [{"step": 1, "op": "goto", "detail": "travelling to Moonmoth Legion Fort, Interior"}]
    fail = runs["ok_fail"]
    assert (fail["result"], fail["step"], fail["op"], fail["reason"]) == (FAIL, 3, "ask", "INFO 1986149661173028475 answers first")
    assert "ok_crash" not in runs  # no line of it in this log


def test_parse_run_log_calls_a_crashed_quest_crash_and_a_killed_one_unfinished():
    crash = parse_run_log(CRASH_LOG)["ok_crash"]
    assert crash["result"] == CRASH
    assert "step 2 talk" in crash["reason"]
    killed = parse_run_log(KILLED_LOG)["ok_killed"]
    assert killed["result"] == UNFINISHED
    assert parse_run_log(BATCH_FAIL_LOG)["batch"] == {"error": "no such quest id in the route report"}
    assert batch_line(PASS_LOG) == {"passed": 1, "total": 2}
    assert batch_line(KILLED_LOG) is None


def test_parse_run_log_keeps_a_quest_that_crashed_before_its_first_step():
    runs = parse_run_log("LogWindows: Error: === Critical error: ===")
    assert runs == {"batch": None}


SURVEY = {"quests": [
    {"id": "ok_pass", "verdict": "ready", "missing_systems": [], "broken": []},
    {"id": "ok_fail", "verdict": "ready", "missing_systems": [], "broken": []},
    {"id": "ok_crash", "verdict": "ready", "missing_systems": [], "broken": []},
    {"id": "ok_killed", "verdict": "ready", "missing_systems": [], "broken": []},
    {"id": "ok_not_run", "verdict": "ready", "missing_systems": [], "broken": []},
    {"id": "no_route", "verdict": "ready", "missing_systems": [], "broken": []},
    {"id": "sim_fail", "verdict": "ready", "missing_systems": [], "broken": []},
    {"id": "no_systems", "verdict": "missing", "missing_systems": ["combat", "magic"], "broken": []},
    {"id": "not_broken", "verdict": "broken", "missing_systems": [], "broken": ["no_advancer_for_index 20"]},
]}

ROUTES = {"quests": [
    {"id": "ok_pass", "routable": True, "reason": "", "simulated": True},
    {"id": "ok_fail", "routable": True, "reason": "", "simulated": True},
    {"id": "ok_crash", "routable": True, "reason": "", "simulated": True},
    {"id": "ok_killed", "routable": True, "reason": "", "simulated": True},
    {"id": "ok_not_run", "routable": True, "reason": "", "simulated": True},
    {"id": "no_route", "routable": False, "reason": "no_path_from_1234567890_to_9876543210", "simulated": False},
    {"id": "sim_fail", "routable": True, "reason": "greeting 1341589332622117393 says goodbye", "simulated": False},
    {"id": "no_systems", "routable": False, "reason": "no_path_from_11_to_22", "simulated": False},
    {"id": "not_broken", "routable": False, "reason": "no reference for_ 5", "simulated": False},
]}

RUNS = {"batch": {"passed": 1, "total": 4},
        "ok_pass": {"result": PASS, "step": None, "op": "", "reason": "", "seeded": "none", "steps": []},
        "ok_fail": {"result": FAIL, "step": 3, "op": "ask", "reason": "INFO 198 answers first", "seeded": "", "steps": []},
        "ok_crash": {"result": CRASH, "step": None, "op": "", "reason": "the game crashed at step 2 talk",
                     "seeded": "", "steps": [{"step": 2, "op": "talk", "detail": "greeting"}]},
        "ok_killed": {"result": UNFINISHED, "step": None, "op": "", "reason": "the run ended before the quest finished",
                      "seeded": "", "steps": []}}


def test_build_table_gives_every_quest_one_result_and_one_group():
    rows = {one["id"]: one for one in build_table(SURVEY, ROUTES, RUNS)}
    assert len(rows) == len(SURVEY["quests"])
    assert rows["ok_pass"]["result"] == PASS and rows["ok_pass"]["group"] == ""
    assert rows["ok_fail"]["result"] == FAIL and rows["ok_fail"]["group"] == "game: ask"
    assert rows["ok_crash"]["result"] == CRASH and rows["ok_crash"]["group"] == "game: crash"
    assert rows["ok_killed"]["result"] == UNFINISHED and rows["ok_killed"]["group"] == "game: unfinished"
    assert rows["ok_not_run"]["result"] == NOT_RUN and rows["ok_not_run"]["group"] == "not in the set"
    assert rows["no_route"]["result"] == NOT_ROUTABLE
    assert rows["no_route"]["group"] == "no_path_from_<n>_to_<n>"
    assert rows["sim_fail"]["result"] == SIM_FAIL
    assert rows["sim_fail"]["group"] == "sim: greeting <n> says goodbye"
    assert rows["no_systems"]["result"] == MISSING and rows["no_systems"]["group"] == "missing: combat, magic"
    assert rows["not_broken"]["result"] == BROKEN
    assert rows["not_broken"]["group"] == "broken: no_advancer_for_index <n>"
    assert all(one["reason"] for one in rows.values())


def test_build_table_groups_equal_causes_together():
    rows = build_table(SURVEY, ROUTES, RUNS)
    groups = {one["group"] for one in rows if one["result"] != PASS}
    assert "no_path_from_<n>_to_<n>" in groups
    assert "no_path_from_1234567890_to_9876543210" not in groups


def test_compare_reports_broke_fixed_and_new():
    previous = [{"id": "ok_pass", "result": PASS}, {"id": "ok_fail", "result": FAIL}, {"id": "gone", "result": PASS}]
    rows = [{"id": "ok_pass", "result": FAIL}, {"id": "ok_fail", "result": PASS}, {"id": "fresh", "result": NOT_RUN}]
    diff = compare(previous, rows)
    assert diff == {"broke": ["ok_pass"], "fixed": ["ok_fail"], "new": ["fresh"]}


def test_report_text_lists_totals_groups_and_the_diff():
    rows = build_table(SURVEY, ROUTES, RUNS)
    text = report_text(rows, compare([], rows), "config/quest_set_all.json")
    assert "PASS 1 of 9" in text
    assert "game: ask  1" in text
    assert "ok_not_run  NOT_RUN  the id is not in the batch set that was run" in text
    assert "new 9" in text
    total = totals(rows)
    assert total[PASS] == 1 and total[NOT_RUN] == 1 and total[MISSING] == 1


def test_write_report_writes_json_and_text(tmp_path):
    rows = build_table(SURVEY, ROUTES, RUNS)
    json_path, text_path = write_report(rows, compare([], rows), tmp_path, "config/quest_set_all.json")
    data = json.loads(json_path.read_text(encoding="utf-8"))
    assert data["version"] == 1 and len(data["rows"]) == 9
    assert data["totals"]["PASS"] == 1
    assert data["groups"]["game: ask"]["ids"] == ["ok_fail"]
    assert "by group:" in text_path.read_text(encoding="utf-8")


# ---------------------------------------------------------------- the quests subcommand of game.py


class Paths:
    ue_engine_dir = Path("C:/UE")
    cache_dir = Path("C:/cache")
    repo = Path("C:/no-repo")
    data_dir = Path("C:/mw")


def test_quest_parts_splits_the_set_into_parts_of_at_most_part():
    ids = [f"q{i}" for i in range(31)]
    parts = game.quest_parts(ids, 30)
    assert [len(p) for p in parts] == [30, 1]
    assert parts[1] == ["q30"]
    assert game.quest_parts([], 30) == []
    assert game.quest_parts(ids, 0) == [ids]  # a part of 0 would run nothing


def _set_up(monkeypatch, tmp_path):
    """Points the reports, the survey and the set of the subcommand at tmp_path; no game is started."""
    report = tmp_path / "reports"
    report.mkdir(parents=True, exist_ok=True)
    (report / "quest_survey.json").write_text(json.dumps(SURVEY), encoding="utf-8")
    (report / "quest_routes.json").write_text(json.dumps(ROUTES), encoding="utf-8")
    set_path = tmp_path / "set.json"
    set_path.write_text(json.dumps({"quests": ["ok_pass", "ok_fail", "ok_crash", "ok_killed", "ok_not_run"]}),
                        encoding="utf-8")
    monkeypatch.setattr(game, "REPORT_DIR", report)
    monkeypatch.setattr(game, "LOG_DIR", tmp_path / "game")
    monkeypatch.setattr(game, "QUEST_DIR", tmp_path / "game" / "quests")
    return set_path, report


def test_quests_from_logs_needs_the_game_and_writes_the_report(monkeypatch, tmp_path):
    set_path, report = _set_up(monkeypatch, tmp_path)
    logs = tmp_path / "logs"
    logs.mkdir()
    (logs / "part_01.log").write_text(PASS_LOG, encoding="utf-8")
    (logs / "part_02.log").write_text(CRASH_LOG + "\n" + KILLED_LOG, encoding="utf-8")
    code = game.quests(Paths(), set_path, 30, 1, logs)
    assert code == 1  # ok_not_run is NOT_RUN
    data = json.loads((report / "quest_runs.json").read_text(encoding="utf-8"))
    assert data["totals"]["PASS"] == 1 and data["totals"]["CRASH"] == 1
    assert data["totals"]["UNFINISHED"] == 1 and data["totals"]["NOT_RUN"] == 1
    assert (report / "quest_runs.txt").is_file()
    assert not (report / "quest_runs.json.prev").exists()  # there was no previous run


def test_quests_keeps_the_previous_report_as_the_base_of_the_diff(monkeypatch, tmp_path):
    set_path, report = _set_up(monkeypatch, tmp_path)
    (report / "quest_runs.json").write_text(json.dumps({"rows": [{"id": "ok_pass", "result": FAIL},
                                                                 {"id": "ok_not_run", "result": PASS}]}), encoding="utf-8")
    logs = tmp_path / "logs"
    logs.mkdir()
    (logs / "part_01.log").write_text(PASS_LOG, encoding="utf-8")
    game.quests(Paths(), set_path, 30, 1, logs)
    prev = json.loads((report / "quest_runs.json.prev").read_text(encoding="utf-8"))
    assert prev["rows"][0]["id"] == "ok_pass"
    diff = json.loads((report / "quest_runs.json").read_text(encoding="utf-8"))["diff"]
    assert diff["broke"] == ["ok_not_run"] and diff["fixed"] == ["ok_pass"]


def test_quests_runs_every_part_and_retries_a_part_that_has_no_end_line(monkeypatch, tmp_path):
    set_path, report = _set_up(monkeypatch, tmp_path)
    calls = []

    def fake_run(paths, commands, frames, level, **kwargs):
        calls.append(commands)
        log = game.LOG_DIR / "run.log"
        log.parent.mkdir(parents=True, exist_ok=True)
        if len(calls) == 1:
            log.write_text(KILLED_LOG, encoding="utf-8")  # killed by the guard: no quest_batch line
            return 1
        log.write_text(PASS_LOG, encoding="utf-8")
        return 0

    monkeypatch.setattr(game, "run", fake_run)
    code = game.quests(Paths(), set_path, 2, 1, None)
    assert code == 1
    assert len(calls) == 4  # 3 parts of 2, 2, 1 ids; part 1 ran twice (retried)
    assert "mw.quest_batch" in calls[0][0] and calls[0][0].endswith("quit")
    parts = sorted((game.QUEST_DIR / "parts").glob("*.txt"))
    assert len(parts) == 3
    assert len(parts[0].read_text(encoding="utf-8").splitlines()) == 2
    assert (game.QUEST_DIR / "part_01.log").read_text(encoding="utf-8") == PASS_LOG  # the last log counts
    data = json.loads((report / "quest_runs.json").read_text(encoding="utf-8"))
    assert data["totals"]["PASS"] == 1


def test_quests_exits_zero_when_every_quest_of_the_set_passes(monkeypatch, tmp_path):
    set_path, report = _set_up(monkeypatch, tmp_path)
    logs = tmp_path / "logs"
    logs.mkdir()
    (logs / "part_01.log").write_text(
        "\n".join([line(number, f"quest_run {one}: PASS seeded: none") for number, one in enumerate(
            ("ok_pass", "ok_fail", "ok_crash", "ok_killed", "ok_not_run"), 1)]) + "\nquest_batch: 5/5",
        encoding="utf-8")
    assert game.quests(Paths(), set_path, 30, 1, logs) == 0
    assert json.loads((report / "quest_runs.json").read_text(encoding="utf-8"))["totals"]["PASS"] == 5


def test_quests_does_not_retry_a_part_that_ended_with_a_failed_quest(monkeypatch, tmp_path):
    """A part whose batch ran to its end line (`quest_batch: n/m`) is a result, even with exit code 1 for a FAIL:
    only a game that crashed or was killed (no end line) is run again (controller, portion 26)."""
    set_path, report = _set_up(monkeypatch, tmp_path)
    calls = []

    def fake_run(paths, commands, frames, level, **kwargs):
        calls.append(commands)
        log = game.LOG_DIR / "run.log"
        log.parent.mkdir(parents=True, exist_ok=True)
        log.write_text(line(1, "quest_run ok_pass: FAIL step 2 ask journal at 0 expected 10") + "\n"
                       + line(2, "quest_batch: 0/1"), encoding="utf-8")
        return 1

    monkeypatch.setattr(game, "run", fake_run)
    game.quests(Paths(), set_path, 30, 1, None)
    assert len(calls) == 1, calls


def test_quests_runs_the_game_with_the_quest_memory_guard(monkeypatch, tmp_path):
    """Quest batches run with --mem-limit-mb 4000 by default (owner, 03.11.2026: the quest runs of the full version
    pass 3000 MB of working set; the guard of `game.py run` stays 3000)."""
    set_path, report = _set_up(monkeypatch, tmp_path)
    limits = []

    def fake_run(paths, commands, frames, level, **kwargs):
        limits.append(kwargs.get("mem_limit_mb"))
        log = game.LOG_DIR / "run.log"
        log.parent.mkdir(parents=True, exist_ok=True)
        log.write_text(PASS_LOG, encoding="utf-8")
        return 0

    monkeypatch.setattr(game, "run", fake_run)
    game.quests(Paths(), set_path, 30, 1, None)
    assert limits == [4000]
    game.quests(Paths(), set_path, 30, 1, None, mem_limit_mb=3500)
    assert limits == [4000, 3500]


def test_run_prints_a_log_line_the_console_code_page_cannot_encode(monkeypatch, tmp_path):
    """A Tribunal reply carries \x92 (a cp1252 quote byte read as latin-1); printing it to a cp1252 console must not
    raise UnicodeEncodeError (step 29: game.py quests crashed at part 13 and wrote no report)."""
    import io
    raw = io.BytesIO()
    console = io.TextIOWrapper(raw, encoding="cp1252")
    monkeypatch.setattr(sys, "stdout", console)
    game.safe_console()
    print("LogMw: Display: he said \x92hello\x92 — ok")
    sys.stdout.flush()
    assert b"hello" in raw.getvalue()


def test_an_exterior_cell_outside_the_scene_groups_by_grid_placeholder():
    """The reason of runtime step 29 portion 3, "exterior_cell_-19,23_not_in_scene", becomes one group.

    The plain number replacement would leave the minus of a negative grid in the group, so two quests blocked by
    grids of different sign would fall in two groups; the cause of an exterior cell is always
    "exterior_cell_<n>,<n>_not_in_scene".
    """
    survey = {"quests": [{"id": "bm_fur_armor", "verdict": "ready"},
                         {"id": "co_choice", "verdict": "ready"}],
              "totals": {"quests": 2, "ready": 2}}
    routes = {"quests": [{"id": "bm_fur_armor", "routable": False, "simulated": "no",
                          "reason": "exterior_cell_-19,23_not_in_scene", "steps": []},
                         {"id": "co_choice", "routable": False, "simulated": "no",
                          "reason": "exterior_cell_25,19_not_in_scene", "steps": []}]}
    rows = {one["id"]: one for one in build_table(survey, routes, {})}
    assert rows["bm_fur_armor"]["result"] == NOT_ROUTABLE
    assert rows["bm_fur_armor"]["group"] == "exterior_cell_<n>,<n>_not_in_scene", rows["bm_fur_armor"]["group"]
    assert rows["co_choice"]["group"] == "exterior_cell_<n>,<n>_not_in_scene"
    assert rows["bm_fur_armor"]["reason"] == "exterior_cell_-19,23_not_in_scene"


def test_a_route_the_simulator_failed_is_sim_fail_with_the_report_strings():
    """quest_routes.py writes `simulated` as "ok" / "fail" / "no" (not a bool): a "fail" route is SIM_FAIL, not
    NOT_RUN (step 29: BM_Airship, BM_Morale and MS_BattleBots1 were listed as not in the set)."""
    survey = {"quests": [{"id": one, "verdict": "ready"} for one in ("ok", "failed")]}
    routes = {"quests": [{"id": "ok", "routable": True, "reason": "", "simulated": "ok"},
                         {"id": "failed", "routable": True, "reason": "", "simulated": "fail",
                          "sim_reason": "choice_not_offered"}]}
    rows = {row["id"]: row for row in build_table(survey, routes, {})}
    assert rows["failed"]["result"] == "SIM_FAIL"
    assert rows["failed"]["group"] == "sim: choice_not_offered"
    assert rows["ok"]["result"] == "NOT_RUN"
