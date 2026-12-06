#!/usr/bin/env python3
"""How much MWScript the first playable scene needs: the survey of stage 5.

Every script of the ESMs named in config/paths.json is read with tools/tes3tool/mwscript.py and parsed
with its parser: the scripts of the file (the SCPT records), the scripts the objects name (the SCRI
subrecord of an object record names the SCPT record that holds the text), the scripts of the placed
references (the SCRI subrecord inside the FRMR chain of a CELL record) and the result scripts of the
dialogues (the BNAM subrecord of an INFO record, whose topic the DIAL record in front of it names).
The count of what parses, the failures grouped by the cause OpenMW words in parser.cpp, and the
frequency of every function and instruction are what the stage 5 spec will be sized against.

The same numbers are written a second time for the scene the roadmap aims at (ai/plans/160-roadmap-
first-playable.md): the scripts that touch Seyda Neen and the ring quest of Fargoth, found by the
journal topic of that quest and by the objects placed in the cells of Seyda Neen.

The dialogue records are read here by a tiny reader of the two record types, following
vendor/OpenMW-src/loaddial.cpp, loaddial.hpp and loadinfo.cpp: a DIAL record names the topic (NAME)
and its type (DATA, ESM::Dialogue::Type of loaddial.hpp, where Journal is 4), and the INFO records
that follow it belong to it, each with its result text (NAME), its result script (BNAM), the speaker
that says it (ONAM) and the cell it is said in (ANAM). Only those parts are read; the conditions of a
reply are stage 4.

The script of an object is a name, not a text: loadnpc.cpp and the other loaders of
vendor/OpenMW-src read SCRI as a string, and the text sits in a SCPT record of the file
(vendor/OpenMW-src/loadscpt.cpp). The survey resolves the name and counts the attachment, so an
object that names a script of another file is reported as a missing script rather than parsed twice.

Usage (from repo root):

    python tools/tes3tool/mwscript_survey.py
"""
from __future__ import annotations

import json
import sys
from collections import Counter
from pathlib import Path
from typing import Optional

sys.path.insert(0, str(Path(__file__).resolve().parent))

from esm_reader import (  # noqa: E402
    OBJECT_RECORD_TYPES,
    build_object_index,
    get_cell_data_subrecord,
    get_cell_name,
    iter_subrecords,
    read_globals,
    read_record,
)
from mwscript import EXTENSIONS, Context, parse_script, parse_script_source  # noqa: E402

# The cells of the scene and the journal topic of its quest (ai/plans/160-roadmap-first-playable.md).
SCENE_CELL = "seyda neen"
SCENE_QUEST = "MS_FargothRing"

# ESM::Dialogue::Type of vendor/OpenMW-src/loaddial.hpp.
DIALOGUE_TYPES = {0: "topic", 1: "voice", 2: "greeting", 3: "persuasion", 4: "journal"}

# The record types that can name a script: the ones with a SCRI subrecord in loadacti.cpp, loadnpc.cpp
# and the other loaders of vendor/OpenMW-src.
SCRIPT_RECORD_TYPES = ("ACTI", "ALCH", "APPA", "ARMO", "BOOK", "CLOT", "CONT", "CREA", "DOOR",
                       "INGR", "LIGH", "LOCK", "MISC", "NPC_", "PROB", "REPA", "STAT", "WEAP")


def _string(payload: bytes) -> str:
    """Subrecord payload as a NUL terminated latin-1 string."""
    return payload.split(b"\x00")[0].decode("latin-1", errors="replace").strip()


# --------------------------------------------------------------------------- the records of a file


def _parse_info(data: bytes) -> dict:
    """The parts of an INFO record this survey needs: index, speaker, cell, result text, script."""
    info = {"index": "", "speaker": "", "cell": "", "result": "", "script": ""}
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "INAM" and len(payload) >= 4:
            info["index"] = str(int.from_bytes(payload[:4], "little"))
        elif sub_type == "ONAM":
            info["speaker"] = _string(payload)
        elif sub_type == "ANAM":
            info["cell"] = _string(payload)
        elif sub_type == "NAME":
            info["result"] = _string(payload)
        elif sub_type == "BNAM":
            info["script"] = payload.split(b"\x00")[0].decode("latin-1", errors="replace")
    return info


def _dial_topic_and_type(data: bytes) -> tuple:
    """A DIAL record: its topic id (NAME) and its type (DATA, ESM::Dialogue::Type)."""
    topic = ""
    topic_type = -1
    for sub_type, payload in iter_subrecords(data):
        if sub_type == "NAME" and not topic:
            topic = _string(payload)
        elif sub_type == "DATA" and payload:
            topic_type = payload[0]
    return topic, topic_type


def collect_file(esm_path: Path) -> dict:
    """One pass over an ESM: its scripts, the objects and references that name them, its dialogues.

    {"scripts": {name: {"id", "text", "locals"}}, "attachments": [{"kind", "rec_type", "rec_id",
    "script", "cell"}], "infos": [{"topic", "topic_type", "speaker", "cell", "result", "script"}],
    "cells": {"exterior": [grid], "interior": {name}}, "refs": {lower-cased base id of a reference}}
    """
    out = {"scripts": {}, "attachments": [], "infos": [], "missing": [],
           "cells": {"exterior": {}, "interior": set()}, "cell_refs": {}, "refs": set()}
    topic = ""
    topic_type = -1
    with open(esm_path, "rb") as f:
        while True:
            rec = read_record(f)
            if not rec:
                break
            rec_type, flags, data = rec
            if rec_type == "SCPT":
                script = parse_script(data)
                if script["id"]:
                    out["scripts"][script["id"].lower()] = script
            elif rec_type == "DIAL":
                topic, topic_type = _dial_topic_and_type(data)
            elif rec_type == "INFO":
                info = _parse_info(data)
                info["topic"] = topic
                info["topic_type"] = topic_type
                info["deleted"] = bool(flags & 0x800)
                out["infos"].append(info)
            elif rec_type == "CELL":
                cell = get_cell_name(data)
                sub = get_cell_data_subrecord(data)
                key = cell.lower()
                if cell and sub:
                    if sub[0] & 0x01:
                        out["cells"]["interior"].add(key)
                    else:
                        out["cells"]["exterior"][key] = (sub[1], sub[2])
                ref_id = ""
                in_refs = False
                for sub_type, payload in iter_subrecords(data):
                    if sub_type == "FRMR":
                        in_refs = True
                        ref_id = ""
                    elif sub_type == "NAME" and in_refs:
                        ref_id = _string(payload)
                        if ref_id:
                            out["refs"].add(ref_id.lower())
                            out["cell_refs"].setdefault(key, set()).add(ref_id.lower())
                    elif sub_type == "SCRI" and payload:
                        out["attachments"].append({"kind": "reference", "rec_type": "CELL",
                                                   "rec_id": ref_id, "cell": cell,
                                                   "script": _string(payload)})
            elif rec_type in SCRIPT_RECORD_TYPES:
                rec_id = ""
                for sub_type, payload in iter_subrecords(data):
                    if sub_type == "NAME" and not rec_id:
                        rec_id = _string(payload)
                    elif sub_type == "SCRI" and payload:
                        out["attachments"].append({"kind": "object", "rec_type": rec_type,
                                                   "rec_id": rec_id, "cell": "",
                                                   "script": _string(payload)})
    return out


# --------------------------------------------------------------------------- the parsing part


def survey_scripts(scripts: list, context: Context) -> dict:
    """Parse every script and count what the parser made of them."""
    causes: Counter = Counter()
    warning_causes: Counter = Counter()
    functions: Counter = Counter()
    statements: Counter = Counter()
    failures = []
    parsed = with_warnings = failed = 0
    for script in scripts:
        result = parse_script_source(script["text"], name=script["id"], context=context,
                                     end=script.get("end", True),
                                     locals_=script.get("actor_locals"))
        for node in _walk(result.body):
            if node.get("kind"):
                statements[node["kind"]] += 1
        functions.update(result.functions)
        if result.errors:
            failed += 1
            for error in result.errors:
                causes[error["cause"]] += 1
            failures.append({"kind": script["kind"], "rec_type": script.get("rec_type", ""),
                             "rec_id": script.get("rec_id", ""), "id": script["id"],
                             "line": result.errors[0]["line"], "cause": result.errors[0]["cause"],
                             "text": result.errors[0]["text"], "source": script["text"][:160]})
        else:
            parsed += 1
            if result.warnings:
                with_warnings += 1
                for warning in result.warnings:
                    warning_causes[warning["cause"]] += 1
    return {"scripts": len(scripts), "parsed": parsed, "parsed_with_warnings": with_warnings,
            "failed": failed, "locals": sum(len(s.get("locals") or []) for s in scripts),
            "causes": dict(causes.most_common()), "warning_causes": dict(warning_causes.most_common()),
            "functions": dict(functions.most_common()), "statements": dict(statements.most_common()),
            "failures": failures}


def _walk(node):
    """Every dict node of a parsed tree."""
    if isinstance(node, dict):
        yield node
        for value in node.values():
            yield from _walk(value)
    elif isinstance(node, list):
        for item in node:
            yield from _walk(item)


def file_report(collected: dict, context: Context, defined: Optional[set] = None) -> dict:
    """The survey of one ESM: its own scripts, the result scripts of its dialogues, its attachments.
    `defined` is the set of script names of all loaded files: an object of a plugin may name a script
    of its master, which is not in the file itself."""
    scripts = []
    for script in collected["scripts"].values():
        scripts.append({"kind": "global", "id": script["id"], "text": script["text"],
                        "locals": script["locals"], "rec_type": "SCPT", "rec_id": script["id"],
                        "end": True})
    # DialogueManager::compile: a result script gets the locals of the script of its actor
    actor_locals = {}
    for attachment in collected["attachments"]:
        script = collected["scripts"].get(attachment["script"].lower())
        if script and attachment["rec_id"]:
            actor_locals[attachment["rec_id"].lower()] = script["locals"]
    for info in collected["infos"]:
        if info["script"].strip():
            scripts.append({"kind": "info", "id": info["topic"], "text": info["script"],
                            "locals": [], "actor_locals": actor_locals.get(info["speaker"].lower()),
                            "rec_type": "INFO", "rec_id": info["index"], "end": False})
    report = survey_scripts(scripts, context)
    by_kind = Counter(s["kind"] for s in scripts)
    report["by_kind"] = dict(by_kind)
    attachments = Counter(a["kind"] for a in collected["attachments"])
    named = {a["script"].lower() for a in collected["attachments"]}
    known = named & (defined if defined is not None else set(collected["scripts"]))
    report["attachments"] = {"total": len(collected["attachments"]), "by_kind": dict(attachments),
                             "distinct_names": len(named),
                             "resolved": len(known),
                             "missing": sorted(named - known)[:40]}
    report["dialogue"] = {
        "infos": len(collected["infos"]),
        "topics": len({i["topic"] for i in collected["infos"]}),
        "by_type": dict(Counter(DIALOGUE_TYPES.get(i["topic_type"], str(i["topic_type"]))
                                for i in collected["infos"])),
        "with_script": sum(1 for i in collected["infos"] if i["script"].strip()),
        "with_result_text": sum(1 for i in collected["infos"] if i["result"]),
        "result_chars": sum(len(i["result"]) for i in collected["infos"]),
    }
    return report


def scene_report(collected: dict, context: Context) -> dict:
    """The scripts of the scene: the ring quest of Fargoth and the cells of Seyda Neen."""
    cells = collected["cells"]
    scene_interiors = sorted(name for name in cells["interior"] if SCENE_CELL in name)
    scene_exterior = {name: grid for name, grid in cells["exterior"].items() if SCENE_CELL in name}
    # the objects placed in the cells of the scene, by the base id of the reference
    scene_object_ids = set()
    for name, refs in collected["cell_refs"].items():
        if SCENE_CELL in name:
            scene_object_ids.update(refs)
    infos = collected["infos"]
    quest = [i for i in infos if i["topic_type"] == 4 and i["topic"].lower() == SCENE_QUEST.lower()]
    # every reply whose text or result script names the quest: the lines that write the journal
    mentions = [i for i in infos
                if SCENE_QUEST.lower() in (i["script"] + " " + i["result"]).lower()]
    quest_speakers = {i["speaker"].lower() for i in quest if i["speaker"]}
    scene_infos = [i for i in infos
                   if (i["topic_type"] == 4 and i["topic"].lower() == SCENE_QUEST.lower())
                   or (i["cell"] and SCENE_CELL in i["cell"].lower())
                   or (i["speaker"] and i["speaker"].lower() in quest_speakers)
                   or (i["speaker"] and i["speaker"].lower() in scene_object_ids)
                   or SCENE_QUEST.lower() in (i["script"] + " " + i["result"]).lower()]
    scripts = []
    seen = set()
    missing = set()
    for attachment in collected["attachments"]:
        in_scene = (SCENE_CELL in (attachment["cell"] or "").lower()
                    or (attachment["kind"] == "object"
                        and attachment["rec_id"].lower() in scene_object_ids))
        if not in_scene:
            continue
        script = collected["scripts"].get(attachment["script"].lower())
        if script is None:
            missing.add(attachment["script"])
            continue
        if script["id"].lower() in seen:
            continue
        seen.add(script["id"].lower())
        scripts.append({"kind": attachment["kind"], "id": script["id"], "text": script["text"],
                        "locals": script["locals"], "rec_type": attachment["rec_type"],
                        "rec_id": attachment["rec_id"], "end": True})
    actor_locals = {}
    for attachment in collected["attachments"]:
        script = collected["scripts"].get(attachment["script"].lower())
        if script and attachment["rec_id"]:
            actor_locals[attachment["rec_id"].lower()] = script["locals"]
    info_scripts = [{"kind": "info", "id": i["topic"], "text": i["script"], "locals": [],
                     "actor_locals": actor_locals.get(i["speaker"].lower()),
                     "rec_type": "INFO", "rec_id": i["index"], "end": False}
                    for i in scene_infos if i["script"].strip()]
    report = survey_scripts(scripts + info_scripts, context)
    report["by_kind"] = dict(Counter(s["kind"] for s in scripts + info_scripts))
    report["objects"] = {"refs_in_scene_cells": len(scene_object_ids),
                         "scripts_of_them": len(scripts), "missing_names": sorted(missing)[:20]}
    report["cells"] = {"exterior": {name: list(grid) for name, grid in scene_exterior.items()},
                       "interiors": scene_interiors}
    report["quest_journal"] = {
        "topic": SCENE_QUEST,
        "infos": len(quest),
        "with_script": sum(1 for i in quest if i["script"].strip()),
        "with_result_text": sum(1 for i in quest if i["result"]),
        "result_chars": sum(len(i["result"]) for i in quest),
        "journal_indexes": sorted({int(v) for i in infos for v in _journal_indexes(i["script"])}),
        "mentioned_by_infos": len(mentions),
        "mentioned_by_scripts": sum(1 for i in mentions if i["script"].strip()),
        "mentioned_by_texts": sum(1 for i in mentions if i["result"]),
    }
    report["scene_infos"] = {"total": len(scene_infos),
                             "with_script": sum(1 for i in scene_infos if i["script"].strip()),
                             "topics": dict(Counter(i["topic"] for i in scene_infos).most_common(20))}
    return report


def _journal_indexes(script: str) -> iter:
    """The journal index numbers a Journal or SetJournalIndex line writes."""
    import re
    for match in re.finditer(r"(?i)\b(journal|setjournalindex)\s+(\S+)\s+(\d+)", script):
        if match.group(2).lower() == SCENE_QUEST.lower():
            yield match.group(3)


# --------------------------------------------------------------------------- the survey


def survey(esm_names: list, data_dir: Path) -> dict:
    """The survey of the ESMs in load order: all of them, and the scene subset."""
    esm_paths = [data_dir / name for name in esm_names if (data_dir / name).is_file()]
    ids = set()
    for path in esm_paths:
        ids.update(build_object_index(path))
    ids.add("player")
    globals_ = set(read_globals(esm_paths))
    context = Context(ids=ids, globals_=globals_)

    out = {"data_dir": str(data_dir), "context": {"ids": len(ids), "globals": len(globals_)},
           "files": {}, "all": {}, "scene": {}, "keywords": {"known": len(EXTENSIONS)}}
    collected_by_name = {}
    for name in esm_names:
        path = data_dir / name
        if path.is_file():
            collected_by_name[name] = collect_file(path)
    defined = set()
    for collected in collected_by_name.values():
        defined.update(collected["scripts"])
    out["defined_scripts"] = len(defined)
    collected_first = next(iter(collected_by_name.values()), None)
    merged_causes: Counter = Counter()
    merged_functions: Counter = Counter()
    merged_warnings: Counter = Counter()
    merged_statements: Counter = Counter()
    totals = {"scripts": 0, "parsed": 0, "parsed_with_warnings": 0, "failed": 0, "locals": 0}
    for name in esm_names:
        if name not in collected_by_name:
            continue
        collected = collected_by_name[name]
        report = file_report(collected, context, defined)
        out["files"][name] = report
        totals = {key: totals[key] + report[key] for key in totals}
        merged_causes.update(report["causes"])
        merged_functions.update(report["functions"])
        merged_warnings.update(report["warning_causes"])
        merged_statements.update(report["statements"])
    out["all"] = {"totals": totals, "causes": dict(merged_causes.most_common()),
                  "warning_causes": dict(merged_warnings.most_common()),
                  "statements": dict(merged_statements.most_common()),
                  "functions": dict(merged_functions.most_common())}
    stage5 = ["journal", "getjournalindex", "additem", "removeitem", "addtopic", "messagebox",
              "moddisposition", "onactivate", "set", "if", "while", "short", "long", "float"]
    out["all"]["stage5_functions"] = {name: merged_functions.get(name, 0) for name in stage5}
    out["all"]["functions_used"] = len(merged_functions)
    out["scene"] = scene_report(collected_first, context) if collected_first else {}
    return out


# --------------------------------------------------------------------------- the report


def write_text(out: dict, path: Path) -> None:
    lines = ["MWScript survey (tools/tes3tool/mwscript_survey.py)", ""]
    for name, one in out["files"].items():
        lines.append(f"{name}: {one['scripts']} scripts, {one['parsed']} parsed "
                     f"({one['parsed_with_warnings']} with warnings), {one['failed']} failed")
        lines.append(f"  by kind: {one['by_kind']}")
        lines.append(f"  dialogue: {one['dialogue']}")
        lines.append(f"  script names used by records: {one['attachments']}")
        if one["causes"]:
            lines.append("  failures:")
            for cause, count in one["causes"].items():
                lines.append(f"    {count:>6}  {cause}")
    lines.append("")
    totals = out["all"]["totals"]
    lines.append(f"all files: {totals['scripts']} scripts, {totals['parsed']} parsed, "
                 f"{totals['failed']} failed, {totals['locals']} local variables")
    lines.append("failure causes:")
    for cause, count in out["all"]["causes"].items():
        lines.append(f"  {count:>6}  {cause}")
    lines.append("warning causes:")
    for cause, count in out["all"]["warning_causes"].items():
        lines.append(f"  {count:>6}  {cause}")
    lines.append("statement kinds:")
    for kind, count in out["all"]["statements"].items():
        lines.append(f"  {count:>6}  {kind}")
    lines.append(f"functions and instructions used ({out['all']['functions_used']} of "
                 f"{out['keywords']['known']} known):")
    for name, count in list(out["all"]["functions"].items()):
        lines.append(f"  {count:>6}  {name}")
    lines.append("the functions of stage 5:")
    for name, count in out["all"]["stage5_functions"].items():
        lines.append(f"  {count:>6}  {name}")
    scene = out["scene"]
    lines.append("")
    lines.append(f"scene (Seyda Neen and the quest {scene['quest_journal']['topic']}): "
                 f"{scene['scripts']} scripts, {scene['parsed']} parsed, {scene['failed']} failed")
    lines.append(f"  by kind: {scene['by_kind']}")
    lines.append(f"  cells: {scene['cells']}")
    lines.append(f"  journal: {scene['quest_journal']}")
    lines.append(f"  dialogues of the scene: {scene['scene_infos']}")
    if scene["causes"]:
        lines.append(f"  failures: {scene['causes']}")
    lines.append("  scene functions:")
    for name, count in list(scene["functions"].items()):
        lines.append(f"    {count:>5}  {name}")
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def main(argv: list) -> int:
    config = Path("config/paths.json")
    if not config.is_file():
        print(f"ERROR: {config} not found. Run from repo root.", file=sys.stderr)
        return 1
    with open(config, encoding="utf-8") as f:
        raw = json.load(f)
    data_dir = Path(raw.get("morrowind_data_path", ""))
    esm_names = raw.get("source_esms", ["Morrowind.esm"])
    out = survey(esm_names, data_dir)
    reports = Path(raw.get("cache_dir", "runtime/cache")) / "reports"
    reports.mkdir(parents=True, exist_ok=True)
    (reports / "mwscript_survey.json").write_text(json.dumps(out, indent=1, sort_keys=False,
                                                             default=sorted), encoding="utf-8")
    write_text(out, reports / "mwscript_survey.txt")
    totals = out["all"]["totals"]
    scene = out["scene"]
    print(f"{totals['scripts']} scripts, {totals['parsed']} parsed, {totals['failed']} failed; "
          f"scene {scene['scripts']} scripts, {scene['parsed']} parsed")
    print(f"wrote {reports / 'mwscript_survey.json'} and {reports / 'mwscript_survey.txt'}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
