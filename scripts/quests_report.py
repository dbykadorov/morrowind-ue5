"""The report of the quest batch run (runtime step 28, portion 26).

Pure functions, no game: they read the log of one `mw.quest_batch` run, join every quest of the layer 1 survey
(runtime/cache/reports/quest_survey.json) with its route (runtime/cache/reports/quest_routes.json) and with what
the game did with it, compare with the previous run and write quest_runs.json / quest_runs.txt.

The lines of the C++ runner (unreal/Source/MorrowindUE/Private/World/MwQuestRun.cpp):
  quest_run <id>: PASS seeded: <...>          (line 710)
  quest_run <id>: FAIL step <n> <op> <reason> (line 716)
  quest_run <id> step <n> <op> <detail>       (line 688, progress)
  quest_batch: <passed>/<total>               (line 737, end of a batch)
  quest_batch: FAIL <error>                  (line 1047)
Every line carries the UE prefix "[date][frame]LogMw: Display: " or "LogMw: Error: ".
"""
from __future__ import annotations

import json
import re
from pathlib import Path

# The log lines of the runner, without the UE prefix.
PASS_RE = re.compile(r"quest_run (.+): PASS seeded: (.*)")
FAIL_RE = re.compile(r"quest_run (.+): FAIL step (\d+) (\S+)(?: (.*))?")
STEP_RE = re.compile(r"quest_run (.+?) step (\d+) (\S+)(?: (.*))?")
BATCH_RE = re.compile(r"quest_batch: (\d+)/(\d+)")
BATCH_FAIL_RE = re.compile(r"quest_batch: FAIL (.*)")
CRASH_RE = re.compile(r"=== Critical error: ===")

# The results of a row: what the game or the route says about a quest.
PASS, FAIL, CRASH, UNFINISHED, NOT_RUN, NOT_ROUTABLE, SIM_FAIL, MISSING, BROKEN = (
    "PASS", "FAIL", "CRASH", "UNFINISHED", "NOT_RUN", "NOT_ROUTABLE", "SIM_FAIL", "MISSING", "BROKEN")
RESULTS = (PASS, FAIL, CRASH, UNFINISHED, NOT_RUN, NOT_ROUTABLE, SIM_FAIL, MISSING, BROKEN)


def _message(line: str) -> str:
    """The text of a UE log line, without the "[date][frame]LogMw: Display: " prefix."""
    marker = "LogMw: "
    if marker in line:
        return line.split(marker, 1)[1]
    return line


def parse_run_log(text: str) -> dict:
    """{quest id: result} of one batch log, plus the "batch" key with the end line of the batch.

    A quest is PASS when the runner printed its PASS line, FAIL when it printed FAIL step n op reason, CRASH when
    it started steps and the log has "=== Critical error: ===" after its last step, UNFINISHED when it started
    steps and the game was killed before the runner ended it (the memory guard does that to a long batch). A quest
    with no line at all is not in the dict: the caller sees it as NOT_RUN.
    """
    runs: dict[str, dict] = {}
    lines = text.splitlines()
    crash_at = [i for i, line in enumerate(lines) if CRASH_RE.search(line)]
    batch = None
    for number, line in enumerate(lines):
        message = _message(line)
        if match := PASS_RE.search(message):
            quest = runs.setdefault(match.group(1), {"result": PASS, "step": None, "op": "", "reason": "",
                                                    "seeded": "", "steps": []})
            quest["result"] = PASS
            quest["seeded"] = match.group(2).strip()
        elif match := FAIL_RE.search(message):
            quest = runs.setdefault(match.group(1), {"result": FAIL, "step": None, "op": "", "reason": "",
                                                    "seeded": "", "steps": []})
            quest["result"] = FAIL
            quest["step"] = int(match.group(2))
            quest["op"] = match.group(3)
            quest["reason"] = (match.group(4) or "").strip()
        elif match := BATCH_FAIL_RE.search(message):
            batch = {"error": match.group(1).strip()}
        elif match := BATCH_RE.search(message):
            batch = {"passed": int(match.group(1)), "total": int(match.group(2))}
        elif match := STEP_RE.search(message):
            quest = runs.setdefault(match.group(1), {"result": UNFINISHED, "step": None, "op": "", "reason": "",
                                                     "seeded": "", "steps": []})
            quest["steps"].append({"step": int(match.group(2)), "op": match.group(3),
                                   "detail": (match.group(4) or "").strip()})
            quest["last_line"] = number
    for quest in runs.values():
        if quest["result"] in (PASS, FAIL):
            continue
        if quest["steps"] and any(line > quest.get("last_line", -1) for line in crash_at):
            quest["result"] = CRASH
            quest["reason"] = f"the game crashed at step {quest['steps'][-1]['step']} {quest['steps'][-1]['op']}"
        elif quest["steps"]:
            quest["result"] = UNFINISHED
            quest["reason"] = "the run ended before the quest finished (killed by a guard or by the timeout)"
    runs["batch"] = batch
    return runs


def batch_line(text: str) -> dict | None:
    """The end line of a batch: {"passed": n, "total": m}, {"error": ...}, or None when the log has none."""
    return parse_run_log(text).get("batch")


def _placeholder(text: str) -> str:
    """Numbers and INFO ids become <n>, so the same cause falls into one group.

    "no_path_from_1234567890_to_9876543210" and "no_path_from_11_to_22" both become
    "no_path_from_<n>_to_<n>"; "greeting 1341589332622117393 says goodbye" becomes "greeting <n> says goodbye".
    """
    return re.sub(r"\d+", "<n>", text)


def _cause(reason: str) -> str:
    """The cause of a route reason, without its long explanation: "no_path_from_<n>_to_<n>", not the whole sentence.

    The route report writes "no_path_from_123_to_456: index 20 has no advancer ..."; the part before the colon is the
    cause, and two quests blocked by the same cause get the same group.
    """
    head = reason.split(":", 1)[0].strip()
    if head.startswith("exterior_cell_"):
        # runtime step 29 portion 3: "exterior_cell_-19,23_not_in_scene" - the grid numbers become <n>, and the
        # minus of a negative grid is part of the number, so every grid outside the scene falls in one group.
        return "exterior_cell_<n>,<n>_not_in_scene"
    return _placeholder(head) or "unknown"


def build_table(survey: dict, routes: dict, runs: dict) -> list[dict]:
    """One row per quest of the layer 1 survey: id, verdict, result, group, reason.

    The verdict of the survey decides first: a quest missing systems or broken in layer 1 never reaches the game.
    Then the route report: not routable, or routable but failing its own simulation. Only a ready, simulated route
    is in the batch set, and its result comes from the log: PASS, FAIL, CRASH, UNFINISHED, or NOT_RUN when the id
    is not in the set that was run.
    """
    route_of = {one["id"]: one for one in routes.get("quests", [])}
    rows = []
    for quest in survey.get("quests", []):
        quest_id = quest["id"]
        verdict = quest.get("verdict", "")
        route = route_of.get(quest_id)
        run = runs.get(quest_id)
        if verdict == "missing":
            systems = quest.get("missing_systems") or []
            result, group = MISSING, "missing: " + ", ".join(systems) if systems else "missing: unknown"
            reason = ", ".join(systems) or "no systems named"
        elif verdict == "broken":
            broken = quest.get("broken") or []
            result = BROKEN
            group = "broken: " + _cause(broken[0]) if broken else "broken: unknown"
            reason = "; ".join(broken)
        elif route is None:
            result, group, reason = NOT_ROUTABLE, "no route in the report", "no route in the report"
        elif not route.get("routable"):
            reason = route.get("reason", "") or "no reason given"
            result, group = NOT_ROUTABLE, _cause(reason)
        elif route.get("simulated", True) in (False, "fail"):
            # quest_routes.py writes "ok" / "fail" / "no"; the tests of portion 26 wrote a bool.
            reason = route.get("sim_reason", "") or route.get("reason", "") or "the simulation failed"
            result, group = SIM_FAIL, "sim: " + _cause(reason)
        elif run is None:
            result, group, reason = NOT_RUN, "not in the set", "the id is not in the batch set that was run"
        else:
            result = run["result"]
            if result == PASS:
                group, reason = "", run.get("seeded", "")
            elif result == FAIL:
                group = f"game: {run['op']}"
                reason = f"step {run['step']} {run['op']} {run['reason']}"
            elif result == CRASH:
                group, reason = "game: crash", run["reason"]
            else:
                group, reason = "game: unfinished", run["reason"]
        rows.append({"id": quest_id, "verdict": verdict, "result": result, "group": group, "reason": reason})
    return rows


def compare(previous_rows: list[dict], rows: list[dict]) -> dict:
    """broke (was PASS, is not), fixed (was not PASS, is PASS), new (not in the previous run) - sorted ids."""
    before = {one["id"]: one["result"] for one in previous_rows}
    after = {one["id"]: one["result"] for one in rows}
    broke = sorted(one["id"] for one in rows if before.get(one["id"]) == PASS and one["result"] != PASS)
    fixed = sorted(one["id"] for one in rows if before.get(one["id"]) not in (None, PASS) and one["result"] == PASS)
    new = sorted(one["id"] for one in rows if one["id"] not in before)
    return {"broke": broke, "fixed": fixed, "new": new}


def totals(rows: list[dict]) -> dict:
    """How many quests of each result."""
    out = {result: 0 for result in RESULTS}
    for one in rows:
        out[one["result"]] = out.get(one["result"], 0) + 1
    return out


def groups(rows: list[dict]) -> dict:
    """{group: {"count": n, "ids": [...]}} of every non-PASS row, sorted by count then by name."""
    found: dict[str, list[str]] = {}
    for one in rows:
        if one["result"] == PASS:
            continue
        found.setdefault(one["group"], []).append(one["id"])
    return {name: {"count": len(ids), "ids": sorted(ids)}
           for name, ids in sorted(found.items(), key=lambda item: (-len(item[1]), item[0]))}


def report_text(rows: list[dict], diff: dict, set_path: str = "") -> str:
    """quest_runs.txt: the totals, the groups by count with their ids, then the diff with the previous run."""
    total = totals(rows)
    lines = [f"Quest runs of {set_path} (scripts/game.py quests)", ""]
    lines.append(f"quests {len(rows)}: " + ", ".join(f"{name} {count}" for name, count in total.items() if count))
    lines.append(f"PASS {total[PASS]} of {len(rows)}")
    lines.append("")
    found = groups(rows)
    lines.append(f"non-PASS ({len(rows) - total[PASS]}), by group:")
    for name, entry in found.items():
        lines.append(f"  {name}  {entry['count']}")
        for quest_id in entry["ids"]:
            row = next(one for one in rows if one["id"] == quest_id)
            lines.append(f"    {quest_id}  {row['result']}  {row['reason']}")
    lines.append("")
    lines.append(f"diff with the previous run: broke {len(diff['broke'])}, fixed {len(diff['fixed'])}, "
                 f"new {len(diff['new'])}")
    for name in ("broke", "fixed", "new"):
        if diff[name]:
            lines.append(f"  {name}: " + ", ".join(diff[name]))
    lines.append("")
    return "\n".join(lines) + "\n"


def write_report(rows: list[dict], diff: dict, out_dir: Path, set_path: str = "") -> tuple[Path, Path]:
    """quest_runs.json and quest_runs.txt in out_dir; returns the two paths."""
    out_dir.mkdir(parents=True, exist_ok=True)
    data = {"version": 1, "set": set_path, "totals": totals(rows), "groups": groups(rows),
            "rows": rows, "diff": diff}
    json_path = out_dir / "quest_runs.json"
    text_path = out_dir / "quest_runs.txt"
    json_path.write_text(json.dumps(data, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")
    text_path.write_text(report_text(rows, diff, set_path), encoding="utf-8")
    return json_path, text_path
