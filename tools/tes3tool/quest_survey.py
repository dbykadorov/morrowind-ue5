#!/usr/bin/env python3
"""Quest check layer 1: every quest of an ESM, what moves its journal index, and what we can play it with.

Roadmap ai/plans/160-roadmap-first-playable.md section 3.3, layer 1: the analysis of the data alone, no game.
A quest is a DIAL record of type journal (loaddial.hpp, Journal = 4); its journal entries are the INFO records
of that topic, each holding its index in the DATA union (loadinfo.cpp: the int a response uses as a disposition
is the journal index of a journal entry) and its text. `Quest::getName`, `Quest::isFinished` and
`Quest::setJournal` of vendor/OpenMW-src/quest.cpp read the three quest subrecords: QS_Name names the quest,
QS_Finished ends it and QS_Restart ends it and lets it start again.

An **advancer** is a place that moves that index: a `Journal <quest> <n>` or `SetJournalIndex <quest> <n>` line
(OpJournal and OpSetJournalIndex of mwscript_dialogueextensions.cpp) in

- the result script of an INFO (BNAM), with the topic, the speaker and the conditions of that INFO, decoded the
  way tools/tes3tool/dialogue.py decodes them (parse_select_rule, selectwrapper.cpp), and
- a SCPT script, global or attached to records (the SCRI subrecord mwscript_survey.collect_file collects),
  with the events its own lines show (OnActivate, OnDeath, an item reference) as the context.

Stage 2 classifies every quest: which of its indices a player can reach (a fixed point from the start state of
config/start_after_chargen.json, only the conditions on the quest itself are solved), and whether the advancers
on the path to its last index use only names our systems have (SUPPORTED_INSTRUCTIONS of step 24 and
FRAME_INSTRUCTIONS / FRAME_FUNCTIONS of step 25 in tools/tes3tool/mwinterp.py) and conditions our dialogue
filter answers. The names we do not have are grouped into systems (combat, AI, magic, positioning, factions and
crime, services, ...); a quest whose journal has an index nothing sets, or whose last index cannot be reached,
is broken in the data.

Usage (from repo root):

    python tools/tes3tool/quest_survey.py [Morrowind.esm]

It writes runtime/cache/reports/quest_survey.json and quest_survey.txt. Without an argument it takes the first
source ESM of config/paths.json.
"""
from __future__ import annotations

import json
import re
import sys
from collections import Counter
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import dialogue  # noqa: E402
import mwinterp  # noqa: E402
from mwscript import Context, parse_script_source, walk  # noqa: E402

REPO = Path(__file__).resolve().parents[2]

# The two instructions that move a journal index (extensions0.cpp: Journal and SetJournalIndex).
JOURNAL_INSTRUCTIONS = ("journal", "setjournalindex")

# The regex for a script the parser could not read: the same shape mwscript_survey._journal_indexes uses.
JOURNAL_LINE = re.compile(r"(?i)\b(journal|setjournalindex)[,\s]+\"?([^\s,\"]+)\"?[,\s]+(-?\d+)")

# The event-like names of a script: they say when its journal lines can run. MWScript has no real event
# system - a script runs every frame and the event function returns true in the frame of the event - so this
# is read from the script's own lines, exactly as the task asks ("the context where it is visible from the
# script's ifs").
EVENT_NAMES = {
    "onactivate", "ondeath", "onhit", "onmagicpthit", "onpchoit", "onequip", "onequipitem",
    "onunequip", "onunequipitem", "onaddspell", "onremovespell", "ontrigger", "onscriptdonesignal",
    "startscript", "stopscript", "cellchanged", "menumode", "getsecondspassed", "random",
}

# --------------------------------------------------------------------------- what we support

# The names the interpreter of step 24 runs for a result script, and the ones of the frame model of step 25.
# The three value functions of _call_function are not in SUPPORTED_INSTRUCTIONS but are answered.
SUPPORTED_NAMES = {
    *(name.lower() for name in mwinterp.SUPPORTED_INSTRUCTIONS),
    *(name.lower() for name in mwinterp.FRAME_INSTRUCTIONS),
    *(name.lower() for name in mwinterp.FRAME_FUNCTIONS),
    *(name.lower() for name in mwinterp.NEUTRAL_ANSWERS),
    "getjournalindex", "getitemcount", "getdisposition",
}

# --------------------------------------------------------------------------- the systems

# The unsupported names grouped by the system that would have to exist for the quest to play. The names are
# the lower-cased MWScript names of mwscript.EXTENSIONS and the Function_* names of dialogue.py (the SCVR
# conditions); a name that is not here is reported under "other".
SYSTEMS = {
    "combat": {
        "startcombat", "stopcombat", "getfight", "setfight", "getattacked", "attack",
        "gethealth", "sethealth", "getdeadcount", "ondeath", "onhit", "onpchoit", "onmagicpthit",
        "hitonme", "hurtstandingactor", "getdamagefatigue", "getshouldattack", "function_pcdynamicstat",
        "function_pchealthpercent", "function_healthpercent", "function_detected",
        "function_alarmed", "function_attacked", "function_shouldattack", "function_creaturetargetted",
        "function_friendlyhit", "gettarget", "onknockout", "getweaponrange", "getweapon",
    },
    "ai": {
        "aifollow", "aitravel", "aiescort", "aiwander", "aiforward", "forcegreeting", "forcesneak",
        "clearforcesneak", "getaipackage", "getcurrentaipackage", "getaipackagedone", "gethello",
        "sethello", "getfight", "getflee", "setflee", "setfight", "function_aisetting",
        "function_werewolf", "function_werewolfkills", "aifollowcell", "modfight", "setalarm",
        "getalarm", "modalarm",
    },
    "magic": {
        "addspell", "removespell", "cast", "getspell", "geteffect", "geteffects", "getspellpoints",
        "setspellpoints", "getmagicka", "setmagicka", "getmagiceffect", "enchant", "setenchant",
        "getspellcost", "function_pccommondisease", "function_pcblightdisease", "function_pccorprus",
        "function_pcvampire", "getcommondisease", "getblightdisease", "getcorprusdisease",
        "getdisease", "spellbound",
    },
    "positioning": {
        "positioncell", "positionglobal", "placeatme", "placeatpc", "getpccell", "getdistance",
        "getincell", "getinteriorcell", "setposition", "movemagic", "rotate", "setangle", "getangle",
        "getpos", "setpos", "move", "setspeed", "getspeed", "getcell", "drop", "dropn", "equipitem",
        "getstartingangle", "cellchanged", "activate",
    },
    "factions_crime": {
        "pcexpell", "setpccrimelevel", "function_pcexpelled", "function_pccrimelevel",
        "function_ranklow", "function_rankhigh", "function_rankrequirement", "function_factionrankdiff",
        "function_pcreputation", "function_reputation", "getpccrimelevel", "pcclearexpelled",
        "modfactionreaction", "factionreaction", "payfinethief", "raiserank", "onmurder",
    },
    "services": {
        "barter", "travel", "train", "getservicerecharge", "setservicerecharge", "getbuyprice",
        "setbuyprice", "getbartergold", "setbartergold", "function_pcclothingmodifier",
        "repairitem", "getrepairs",
    },
    "menus_controls": {
        "enablebirthmenu", "enableclassmenu", "enableinventorymenu", "enablemagicmenu", "enablemapmenu",
        "enablenamemenu", "enableracemenu", "enablerest", "enablestatreviewmenu", "enablestatsmenu",
        "showmap", "showrestmenu", "getbuttonpressed", "getpcsleep", "wakeuppc", "fadein", "fadeout",
        "playbink", "streammusic", "xbox", "disableplayercontrols", "disableplayerfighting",
        "disableplayerjumping", "disableplayermagic", "disableplayerviewswitch", "enableplayercontrols",
        "enableplayerfighting", "enableplayerjumping", "enableplayermagic", "enableplayerviewswitch",
        "disableteleporting", "enableteleporting", "disablevanitymode", "enablevanitymode", "menumode",
        "function_weather",
    },
    "variables": {
        "function_global", "function_local", "function_notlocal", "function_false",
    },
    "stats_progress": {
        "setlevel", "setpclevel", "function_pclevel", "function_level", "function_pcskill",
        "function_pcattribute", "function_pcgametime", "setattack", "function_pcgender",
        "function_samegender", "function_samerace", "function_samefaction", "getrace", "modmercantile",
        "modstrength", "modrestoration", "modskill", "modattribute", "modcurrenthealth", "modmagicka",
        "modfatigue",
    },
    # The name of an animation group: no animation graph yet (roadmap steps 17-18).
    "animation": {"playgroup", "getanimationduration", "disablelink"},
    "other": set(),
}


def system_of(name: str) -> str:
    """The system an unsupported name belongs to; "other" for the ones the table does not place."""
    key = (name or "").lower()
    for system, names in SYSTEMS.items():
        if key in names:
            return system
    return "other"


# --------------------------------------------------------------------------- stage 1: the quests and their advancers


def _arg_text(node) -> str | None:
    """The quest name of a Journal line: the quoted string or id argument, None when it is computed."""
    if isinstance(node, dict) and node.get("kind") in ("string", "id"):
        return str(node.get("value") or "")
    return None


def _arg_int(node) -> int | None:
    """The index of a Journal line when the script writes a number, None when it computes one."""
    if isinstance(node, dict) and node.get("kind") == "int":
        return int(node.get("value") or 0)
    if isinstance(node, dict) and node.get("kind") == "float":
        return int(node.get("value") or 0)
    return None


def journal_calls(result) -> list:
    """The (quest, index) a parsed script moves; index None when the script computes it."""
    out = []
    for node in walk(result.body):
        if isinstance(node, dict) and node.get("kind") in ("instruction", "call") \
                and node.get("name") in JOURNAL_INSTRUCTIONS:
            args = node.get("args") or []
            quest = _arg_text(args[0]) if args else None
            index = _arg_int(args[1]) if len(args) > 1 else None
            out.append({"quest": quest, "index": index, "line": node.get("line", 0)})
    return out


def journal_calls_text(text: str) -> list:
    """The same for a script the parser could not read."""
    return [{"quest": match.group(2), "index": int(match.group(3)), "line": 0, "regex": True}
            for match in JOURNAL_LINE.finditer(text)]


def script_names(result) -> list:
    """Every function and instruction name a parsed script used."""
    return list(result.functions)


def script_context(result) -> dict:
    """What a SCPT script is about: the events it reads and the references and items it names."""
    events, refs, items = set(), set(), set()
    for node in walk(result.body):
        if not isinstance(node, dict):
            continue
        name = node.get("name")
        if name and name.lower() in EVENT_NAMES:
            events.add(name.lower())
        if node.get("kind") in ("instruction", "call") and node.get("explicit"):
            refs.add(str(node["explicit"]).lower())
        if node.get("kind") in ("member", "call", "instruction") and node.get("id"):
            refs.add(str(node["id"]).lower())
        if node.get("kind") in ("instruction", "call") and node.get("name") in \
                ("additem", "removeitem", "getitemcount", "function_item"):
            text = _arg_text((node.get("args") or [None])[0])
            if text:
                items.add(text.lower())
    return {"events": sorted(events), "refs": sorted(refs)[:12], "items": sorted(items)[:12]}


def condition_rows(info: dict, speaker: dialogue.Speaker, player: dialogue.Player,
                   state: dialogue.State) -> list:
    """The SCVR conditions of an INFO, decoded as dialogue.py does, with what our filter answers."""
    rows = []
    for condition in info["conditions"]:
        _ok, why = dialogue.test_condition(condition, speaker, player, state, strict=True)
        rows.append({
            "function": condition["function"], "compare": condition["compare"],
            "name": condition["name"], "value": condition["value"],
            "answered": not why,
        })
    return rows


def quest_records(store: dialogue.DialogueStore) -> dict:
    """Every DIAL of type journal: its indices, its name and its finished / restart flags."""
    quests: dict = {}
    for topic in store.topics_of_type("journal"):
        entries = {}
        name, finished, restart = "", False, False
        for info in store.infos_of(topic["id"]):
            if info["deleted"]:
                continue
            index = info["journal_index"]
            if info["quest_status"] == "name":
                name = info["text"] or name
            elif info["quest_status"] == "finished":
                finished = True
            elif info["quest_status"] == "restart":
                restart = True
            if index:
                one = entries.setdefault(index, {"index": index, "texts": [], "status": "none"})
                if info["text"]:
                    one["texts"].append(info["text"][:120])
                if info["quest_status"] != "none":
                    one["status"] = info["quest_status"]
        quests[topic["id"].lower()] = {
            "id": topic["id"], "name": name, "finished": finished, "restart": restart,
            "indices": sorted(entries), "entries": [entries[i] for i in sorted(entries)],
            "info_count": len(store.infos_of(topic["id"])),
        }
    return quests


def info_advancers(store: dialogue.DialogueStore, context: Context) -> list:
    """The Journal lines of the result scripts of every INFO, with the INFO's topic, speaker and conditions."""
    out = []
    speaker = dialogue.Speaker()
    player = dialogue.Player()
    state = dialogue.State()
    for topic in store.order:
        one = store.dialogues[topic]
        for info in one["infos"]:
            text = (info["result_script"] or "").strip()
            if not text or info["deleted"]:
                continue
            low = text.lower()
            if not any(name in low for name in JOURNAL_INSTRUCTIONS):
                continue
            result = parse_script_source(text, name=info["id"], context=context, end=False)
            calls = journal_calls(result) if not result.errors else []
            if not calls:
                calls = journal_calls_text(text)
            names = script_names(result) if not result.errors else []
            conditions = condition_rows(info, speaker, player, state)
            for call in calls:
                if not call["quest"]:
                    continue
                out.append({
                    "kind": "info", "quest": call["quest"], "index": call["index"],
                    "where": {"topic": one["id"], "topic_type": one["type_name"],
                              "speaker": info["actor"], "info": info["id"],
                              "dialogue_index": info["journal_index"], "line": call["line"],
                              "regex": bool(call.get("regex")), "parse_failed": bool(result.errors)},
                    "conditions": conditions,
                    "names": sorted(set(names)),
                    "condition_functions": sorted({c["function"] for c in conditions}),
                })
    return out


def script_advancers(scripts: list, attachments: dict, context: Context) -> list:
    """The Journal lines of the SCPT scripts, with what names each script."""
    out = []
    for script in scripts:
        text = script["text"]
        if not any(name in text.lower() for name in JOURNAL_INSTRUCTIONS):
            continue
        result = parse_script_source(text, name=script["id"], context=context, end=script.get("end", True),
                                     locals_=script.get("locals"))
        calls = journal_calls(result) if not result.errors else journal_calls_text(text)
        if not calls:
            continue
        names = script_names(result) if not result.errors else []
        context_rows = script_context(result) if not result.errors else {"events": [], "refs": [], "items": []}
        who = attachments.get(script["id"].lower(), {})
        for call in calls:
            if not call["quest"]:
                continue
            out.append({
                "kind": "script", "quest": call["quest"], "index": call["index"],
                "where": {"script": script["id"], "records": sorted(who.get("records") or [])[:12],
                          "cells": sorted(who.get("cells") or [])[:12],
                          "objects": who.get("objects", 0), "references": who.get("references", 0),
                          "line": call["line"], "regex": bool(call.get("regex")),
                          "parse_failed": bool(result.errors)},
                "conditions": [],
                "names": sorted(set(names)),
                "condition_functions": [],
                "context": context_rows,
            })
    return out


def start_indices(config_path: Path = REPO / "config" / "start_after_chargen.json") -> dict:
    """The journal indexes a new game already has (config/start_after_chargen.json)."""
    if not config_path.is_file():
        return {}
    data = json.loads(config_path.read_text(encoding="utf-8"))
    out = {}
    for entry in data.get("journal") or []:
        quest = str(entry.get("quest") or "").lower()
        if quest:
            out[quest] = max(int(entry.get("index") or 0), out.get(quest, 0))
    return out


def _load_order(esm_paths) -> list:
    """One path or the list of paths of a load order, as a list of Paths."""
    if isinstance(esm_paths, (str, Path)):
        return [Path(esm_paths)]
    return [Path(p) for p in esm_paths]


def _collect_load_order(paths: list) -> dict:
    """The scripts and the attachments of the files of a load order, merged as `ESMStore::load` does.

    A script of a later file replaces the script of the same id; the record of a later file replaces the
    record of the same id, so its SCRI is the only attachment that counts for that record.
    """
    from mwscript_survey import collect_file

    if len(paths) == 1:
        return collect_file(paths[0])
    scripts: dict = {}
    attachments: dict = {}
    for path in paths:
        one = collect_file(path)
        for name, script in one["scripts"].items():
            scripts[name] = script
        for attachment in one["attachments"]:
            key = (attachment["kind"], (attachment["rec_id"] or "").lower(),
                   (attachment["cell"] or "").lower())
            attachments[key] = attachment
    return {"scripts": scripts, "attachments": list(attachments.values())}


def collect(esm_paths) -> dict:
    """Stage 1: the quests of a load order, every advancer of their indexes, and the start state."""
    from esm_reader import build_object_index, read_globals
    from mwscript_survey import collect_file

    paths = _load_order(esm_paths)
    store = dialogue.DialogueStore.from_esms(paths)
    collected = _collect_load_order(paths)
    ids = set(build_object_index(paths)) | {"player"}
    globals_ = set(read_globals(paths))
    context = Context(ids=ids, globals_=globals_)

    quests = quest_records(store)
    advancers = info_advancers(store, context) + script_advancers(list(collected["scripts"].values()),
                                                                  _attachments(collected), context)
    known = set(quests)
    for one in advancers:
        one["known_quest"] = one["quest"].lower() in known
    return {"esm": [Path(p).name for p in paths], "store": store, "quests": quests, "advancers": advancers,
            "start": start_indices(), "collected": collected}


def _attachments(collected: dict) -> dict:
    """Lower script name -> the records and cells that name it (mwscript_survey.collect_file's list)."""
    out: dict = {}
    for attachment in collected["attachments"]:
        one = out.setdefault(attachment["script"].lower(), {"objects": 0, "references": 0,
                                                            "records": set(), "cells": set()})
        if attachment["kind"] == "reference":
            one["references"] += 1
            if attachment["cell"]:
                one["cells"].add(attachment["cell"].lower())
        else:
            one["objects"] += 1
            if attachment["rec_id"]:
                one["records"].add(attachment["rec_id"].lower())
    return out


# --------------------------------------------------------------------------- stage 2: classify


def own_conditions(advancer: dict, quest_key: str) -> list:
    """The conditions of an advancer that ask about the index of the quest it moves."""
    return [c for c in advancer["conditions"]
            if c["function"] == "Function_Journal" and (c["name"] or "").lower() == quest_key]


def other_conditions(advancer: dict, quest_key: str) -> list:
    """The conditions of an advancer that ask about anything else: noted, not solved."""
    return [c for c in advancer["conditions"]
            if not (c["function"] == "Function_Journal" and (c["name"] or "").lower() == quest_key)]


def requirement_rows(advancer: dict, quest_key: str) -> list:
    """What an advancer asks for besides the index of its own quest, as short strings."""
    out = []
    for condition in other_conditions(advancer, quest_key):
        function = condition["function"][len("Function_"):].lower() if \
            condition["function"].startswith("Function_") else condition["function"].lower()
        name = condition["name"] or ""
        if name:
            out.append(f"{function} {condition['compare']} {name}")
        else:
            out.append(f"{function} {condition['compare']} {condition['value']}")
    where = advancer["where"]
    if advancer["kind"] == "info":
        if where.get("speaker"):
            out.append(f"speaker {where['speaker']}")
        if where.get("topic_type") != "topic":
            out.append(f"topic {where['topic_type']} {where['topic']}")
    else:
        for event in (advancer.get("context") or {}).get("events") or []:
            out.append(f"event {event}")
        for ref in (advancer.get("context") or {}).get("refs") or []:
            out.append(f"ref {ref}")
    return sorted(set(out))


def reach_from_start(quests: dict, advancers: list, start: dict) -> dict:
    """The indexes a player can reach: a fixed point from the start, only the conditions on the quest solved.

    Index 0 is the state of a quest the player never started (`Quest::Quest` of quest.cpp starts at 0), and
    the start state of config/start_after_chargen.json adds what character creation already moved. An advancer
    can run once every index its own journal conditions compare against is reachable; its other conditions are
    requirements, not obstacles.
    """
    reach = {key: {0} for key in quests}
    for key, index in start.items():
        reach.setdefault(key, set()).add(index)
    changed = True
    while changed:
        changed = False
        for advancer in advancers:
            key = advancer["quest"].lower()
            index = advancer["index"]
            if index is None or index <= 0:
                continue
            have = reach.setdefault(key, {0})
            if index in have:
                continue
            blocked = False
            for condition in own_conditions(advancer, key):
                # The condition can hold in some state the player can be in: one of the reachable indexes
                # has to answer the compare (select_compare of dialogue.py). "!= 1" is satisfied by 0, a
                # ">= 50" needs 50 to be reachable first.
                if not any(dialogue.select_compare(condition["compare"], candidate, condition["value"])
                           for candidate in sorted(have)):
                    blocked = True
                    break
            if not blocked:
                have.add(index)
                changed = True
    return reach


def last_index(quest: dict) -> int | None:
    """The index that ends the quest: the one of its QSTF / QSTR entry, else its highest index."""
    for entry in quest["entries"]:
        if entry["status"] in ("finished", "restart"):
            return entry["index"]
    return quest["indices"][-1] if quest["indices"] else None


def path_advancers(quest_key: str, index: int, by_target: dict, seen: set | None = None) -> list:
    """The advancers that lead to one index: those that set it, and recursively those that set the index
    their own journal conditions compare against. A full graph search would have to solve the other
    conditions, which stage 2 does not do."""
    seen = seen if seen is not None else set()
    if (quest_key, index) in seen:
        return []
    seen.add((quest_key, index))
    out = []
    for advancer in by_target.get((quest_key, index), []):
        out.append(advancer)
        for condition in own_conditions(advancer, quest_key):
            # Only a condition that asks for an index the player must already have (==, >=, >) makes that
            # index part of the path; "!= 1" or "< 20" do not.
            wanted = int(condition["value"] or 0)
            if wanted > 0 and condition["compare"] in ("==", ">=", ">"):
                out.extend(path_advancers(quest_key, wanted, by_target, seen))
    return out


def classify(data: dict) -> dict:
    """Every quest of the file: reachable indexes, verdict, missing systems, requirements."""
    quests, advancers, start = data["quests"], data["advancers"], data["start"]
    reach = reach_from_start(quests, advancers, start)
    by_target: dict = {}
    for advancer in advancers:
        if advancer["index"] is not None:
            by_target.setdefault((advancer["quest"].lower(), advancer["index"]), []).append(advancer)

    out = {"esm": data["esm"], "quests": [], "totals": {}, "unsupported_names": {}, "unplaced_names": {}}
    name_counts: Counter = Counter()
    system_counts: Counter = Counter()
    totals: Counter = Counter()
    for key in sorted(quests, key=lambda k: quests[k]["id"].lower()):
        quest = quests[key]
        mine = [a for a in advancers if a["quest"].lower() == key]
        reachable = reach.get(key, {0})
        final = last_index(quest)
        # An index nothing sets is a break in the data, unless some advancer of the quest writes a computed
        # index the survey cannot read.
        dynamic = any(a["index"] is None for a in mine)
        unset = [] if dynamic else [i for i in quest["indices"] if (key, i) not in by_target]
        first = [a["index"] for a in mine if a["index"] and not own_conditions(a, key)]
        path = path_advancers(key, final, by_target) if final else []
        names = sorted({n for a in path for n in a["names"] if n.lower() not in SUPPORTED_NAMES})
        unanswered = sorted({c["function"] for a in path for c in a["conditions"] if not c["answered"]})
        name_counts.update(names)
        name_counts.update(unanswered)
        systems = sorted({system_of(n) for n in names} | {system_of(f) for f in unanswered})
        systems = [s for s in systems if s != "other"]
        unplaced = sorted({n for n in names + unanswered if system_of(n) == "other"})
        for system in systems:
            system_counts[system] += 1
        out["unplaced_names"].update({n: name_counts[n] for n in unplaced if n in name_counts})
        broken = []
        if unset:
            broken.append("no_advancer_for_index " + ",".join(str(i) for i in unset))
        if final is None:
            broken.append("no_journal_index")
        elif final not in reachable:
            broken.append(f"last_index_{final}_unreachable")
        elif not path:
            broken.append(f"last_index_{final}_no_advancer")
        if broken:
            verdict = "broken"
        elif path and not names and not unanswered:
            verdict = "ready"
        else:
            verdict = "missing"
        requirements = sorted({r for a in path for r in requirement_rows(a, key)})
        totals[verdict] += 1
        out["quests"].append({
            "id": quest["id"], "name": quest["name"], "finished": quest["finished"],
            "restart": quest["restart"], "indices": quest["indices"], "last_index": final,
            "reachable_indices": sorted(reachable), "first_index": min(first) if first else None,
            "start_index": start.get(key), "advancer_count": len(mine),
            "unset_indices": unset, "dynamic_advancer": dynamic, "verdict": verdict,
            "missing_systems": systems, "unplaced_names": unplaced,
            "broken": broken, "path_names": names, "unanswered_conditions": unanswered,
            "requirements": requirements[:24],
            "advancers": [{"kind": a["kind"], "index": a["index"], "where": a["where"],
                           "names": a["names"],
                           "conditions": [{"function": c["function"], "compare": c["compare"],
                                           "name": c["name"], "value": c["value"],
                                           "answered": c["answered"]} for c in a["conditions"]]}
                          for a in mine],
        })
    out["unsupported_names"] = dict(name_counts.most_common())
    out["totals"] = {
        "quests": len(quests), "advancers": len(advancers),
        "ready": totals["ready"], "missing": totals["missing"], "broken": totals["broken"],
        "missing_by_system": dict(system_counts.most_common()),
        "quests_with_unplaced_names": sum(1 for q in out["quests"] if q["unplaced_names"]),
        "indices": sum(len(q["indices"]) for q in out["quests"]),
        "reachable_indices": sum(len(q["reachable_indices"]) - 1 for q in out["quests"]),
        "unset_indices": sum(len(q["unset_indices"]) for q in out["quests"]),
        "start_quests": len(start),
        "advancers_unknown_quest": sum(1 for a in advancers if a["quest"].lower() not in quests),
    }
    return out


# --------------------------------------------------------------------------- the report


def report_text(out: dict) -> str:
    """The totals, the quests closest to ready and the broken ones."""
    totals = out["totals"]
    lines = [f"Quest survey of {out['esm']} (tools/tes3tool/quest_survey.py)", ""]
    lines.append(f"quests {totals['quests']}  advancers {totals['advancers']}  "
                 f"journal indices {totals['indices']} ({totals['reachable_indices']} reachable)")
    lines.append(f"ready {totals['ready']}  missing {totals['missing']}  broken {totals['broken']}")
    lines.append("missing by system: " + ", ".join(f"{k} {v}" for k, v in
                                                   totals["missing_by_system"].items()))
    lines.append(f"quests with names the system table does not place: "
                 f"{totals['quests_with_unplaced_names']}")
    lines.append("")
    lines.append("the 20 quests closest to ready (missing one system):")
    close = [q for q in out["quests"] if len(q["missing_systems"]) == 1]
    close.sort(key=lambda q: (-len(q["reachable_indices"]), q["id"].lower()))
    for one in close[:20]:
        lines.append(f"  {one['id']}  {one['missing_systems'][0]}  "
                     f"indices {one['indices']}  reachable {one['reachable_indices']}")
    lines.append("")
    lines.append(f"broken quests ({totals['broken']}):")
    for one in out["quests"]:
        if one["verdict"] == "broken":
            lines.append(f"  {one['id']}  {'; '.join(one['broken'])}")
    lines.append("")
    lines.append("the 25 unsupported names that occur most:")
    for name, count in list(out["unsupported_names"].items())[:25]:
        lines.append(f"  {name} {count}  -> {system_of(name)}")
    unplaced = sorted(n for n in out["unsupported_names"] if system_of(n) == "other")
    lines.append("")
    lines.append(f"names the system table does not place ({len(unplaced)}): "
                 + (", ".join(unplaced) if unplaced else "none"))
    lines.append("")
    lines.append("Only the named ESM was read: an index nothing in it sets may be moved by a plugin "
                 "(Tribunal, Bloodmoon) or by a script that computes the index.")
    return "\n".join(lines) + "\n"


def write_reports(out: dict, prefix: Path) -> None:
    """runtime/cache/reports/quest_survey.json and .txt."""
    prefix.parent.mkdir(parents=True, exist_ok=True)
    prefix.with_suffix(".json").write_text(json.dumps(out, indent=1), encoding="utf-8")
    prefix.with_suffix(".txt").write_text(report_text(out), encoding="utf-8")


def survey(esm_paths, out_prefix: Path | None = None) -> dict:
    """Stage 1 + stage 2 for a load order; the report is written when an out_prefix is given."""
    out = classify(collect(esm_paths))
    if out_prefix is not None:
        write_reports(out, out_prefix)
    return out


def main(argv: list) -> int:
    import argparse
    from paths import load_paths

    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--esm", action="append", default=[],
                       help="one ESM of the load order, repeatable; the default is config/paths.json source_esms")
    parser.add_argument("--out", default="", help="the report prefix, without a suffix")
    args = parser.parse_args(argv[1:])
    paths = load_paths(REPO)
    if args.esm:
        esms = [Path(one) for one in args.esm]
    else:
        with open(REPO / "config" / "paths.json", encoding="utf-8") as f:
            names = json.load(f).get("source_esms", [])
        esms = [paths.data_dir / name for name in names] or [paths.data_dir / "Morrowind.esm"]
    for esm in esms:
        if not esm.is_file():
            print(f"missing ESM: {esm}")
            return 1
    prefix = Path(args.out) if args.out else paths.reports_dir / "quest_survey"
    out = survey(esms, prefix)
    print(report_text(out))
    print(f"wrote {prefix.with_suffix('.json')} and {prefix.with_suffix('.txt')}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
