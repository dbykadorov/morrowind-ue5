#!/usr/bin/env python3
"""Step 28 layer 2, stages 1-2: the route of every "ready" quest, built from the data and simulated in Python.

Layer 1 (tools/tes3tool/quest_survey.py) answered which quest has which journal indexes, what moves them and
whether our systems can play them. This module turns the 356 quests it called `ready` into a **route**: the
short list of steps that walks the quest from the index a new game has to its last index. Each step is data, so
the C++ executor of portion 2 can replay it in the game (design section 4, decisions 1-3):

- `goto`   stand at a reference: the cell key, the refnum and the base id of the cell record, and its position
           (decision 1: teleport, no walking and no pathfinding). The reference is the speaker NPC_ of the INFO
           or the object whose script moves the index.
- `talk`   open the dialogue with that NPC (a `Greeting` INFO), `ask <topic>` ask a topic of it.
- `choose` click one of the buttons the answer before it showed. The step stands **after** the ask (or the talk)
           whose INFO calls `choice`, and it carries the topic, the INFO that answers when the choice is set (the
           `Function_Choice` condition, `Filter::testSelectStruct` of vendor/OpenMW-src/filter.cpp over
           `Filter::setChoice`) and the `expect`: the click itself re-runs the topic (DialogueManager::questionAnswered),
           so the index the journal reaches is checked on the click, not on the ask that showed the buttons.
- `activate` press the activation key of the reference whose script moves the index (only when that script reads
           `OnActivate`; the other contexts are named in the step as skipped).
- `seed`   what the route cannot produce itself: an item, a disposition, another quest's index, a global, a local
           of the script of the actor the route stands at, a level (decision 2 and 3: the check hands it over and
           reports it). A local seed only exists when the actor's script declares the name and the condition does
           not already answer the way the INFO needs (filter.cpp testFunctionLocal).
- `expect` the journal index of the quest after the step.

The route is then **simulated** with the Python reference: the world is seeded from
config/start_after_chargen.json (the state a new game starts in, step 26) plus the seeds, the dialogue filter of
tools/tes3tool/dialogue.py decides which INFO the topic gives in the state the route has reached, and
`mwinterp.run_info` runs that INFO's result script over the world. A step passes when the filter picked exactly
the INFO the route planned and the journal index of the quest is the expected one afterwards. A quest whose route
cannot be built, or whose simulation fails, keeps a reason; the reasons are grouped in the text report.

Usage (from repo root):

    venv/Scripts/python.exe tools/tes3tool/quest_routes.py [--limit N] [--only id,id]

It reads runtime/cache/reports/quest_survey.json (layer 1) and writes runtime/cache/reports/quest_routes.json
and quest_routes.txt, plus config/quest_set_first.json for the first set of quests.
"""
from __future__ import annotations

import argparse
import json
import re
import sys
from collections import Counter
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))

# The scene the game builds (runtime step 29, decision 1 of docs/design/2026-11-03-runtime-step29-expansions-design.md):
# with `cells: "all_exterior"` and `exterior_files`, only the exterior grids those files define are in the scene.
DEFAULT_SCENE = REPO / "config" / "scenes" / "vvardenfell.json"

import content  # noqa: E402
import dialogue  # noqa: E402
import esm_reader  # noqa: E402
import items  # noqa: E402
import mwinterp  # noqa: E402
import quest_survey as qs  # noqa: E402
from mwscript import Context, parse_script_source  # noqa: E402

_IF_LINE = re.compile(r"^\s*if\b(.*)$", re.I)
_ELSE_LINE = re.compile(r"^\s*(else|elseif)\b(.*)$", re.I)
_ENDIF_LINE = re.compile(r"^\s*endif\b", re.I)
_SET_LITERAL = re.compile(r"^\s*set\s+([A-Za-z_][A-Za-z0-9_]*)\s+to\s+(-?\d+(?:\.\d+)?)\s*;?\s*$", re.I)
_EQUIP_TEST = re.compile(r"onpcequip\s*(==|!=)\s*(-?\d+)", re.I)


def equip_global_values(scripts: dict, globals_raw: dict, attachments: dict) -> dict:
    """The globals an item script of an OnPCEquip context writes, and the value they hold when it is not worn.

    An SCPT attached to an item record runs every frame of the game (OpenMW ScriptRunner::runScripts, the
    OnPCEquip context of `short OnPCEquip`), so a global such as TGglove is not what its GLOB record says: the
    script of the glove sets it to 1 while the player wears the glove and back to 0 while he does not. The
    runner has no way to equip an item (MwQuestRun.cpp ApplySeed seeds the journal, the items, the globals and
    the locals, never the equipment), so the value a route can start from is the one the script writes in the
    branch where OnPCEquip is not 1.

    lower global name -> {"id", "type", "value", "script", "items"}. A global the script only writes inside a
    branch that is not an OnPCEquip test keeps the value of its GLOB record: the script does not decide it.
    """
    out: dict = {}
    for name, record in (scripts or {}).items():
        text = str(record.get("text") or "")
        if not _EQUIP_TEST.search(text):
            continue
        declared = {str(one).lower().strip("\r") for one in record.get("locals", [])}
        stack: list = []  # (condition of this if, condition of the if this else belongs to)
        for line in text.splitlines():
            if _ENDIF_LINE.match(line):
                if stack:
                    stack.pop()
                continue
            if _ELSE_LINE.match(line):
                if stack:
                    condition, parent = stack[-1]
                    stack[-1] = (_ELSE_LINE.match(line).group(2).strip(), condition)
                continue
            if _IF_LINE.match(line):
                stack.append((_IF_LINE.match(line).group(1).strip(), ""))
                continue
            for match in _SET_LITERAL.finditer(line):
                glob = match.group(1).lower()
                if glob in declared or glob not in globals_raw:
                    continue  # a local of the script, or a name the file has no GLOB for
                equipped = unequipped = False
                for condition, parent in stack:
                    test = _EQUIP_TEST.search(condition)
                    on_else = False
                    if not test:
                        test = _EQUIP_TEST.search(parent)
                        on_else = bool(test)  # the else of the if that tested OnPCEquip
                    if not test:
                        continue  # a branch the script decides on something else than the equipment
                    op, number = test.group(1), int(test.group(2))
                    is_equipped = (op == "==" and number == 1) or (op == "!=" and number == 0)
                    if on_else:
                        is_equipped = not is_equipped
                    if is_equipped:
                        equipped = True
                    else:
                        unequipped = True
                value = int(float(match.group(2)))
                one = out.setdefault(glob, {"id": globals_raw[glob].get("id", glob),
                                           "type": globals_raw[glob].get("type", "s"),
                                           "value": None, "script": str(record.get("id") or name),
                                           "items": [], "equipped": None})
                if unequipped:
                    one["value"] = value
                if equipped:
                    one["equipped"] = value
    for glob in [one for one in list(out) if out[one]["value"] is None]:
        del out[glob]  # the script only writes it in the equipped branch: the record value stands
    for one in out.values():
        one["items"] = sorted((attachments.get(one["script"].lower()) or {}).get("records", []))
    return out


def condition_text(info: dict) -> str:
    """The conditions of an INFO as one line: what the filter tested when it answered with it."""
    parts = []
    for condition in info.get("conditions") or []:
        name = condition.get("name") or condition.get("argument") or ""
        value = condition.get("value")
        parts.append(f"{condition['function']} {condition['compare']} {value if value is not None else name}")
    return "; ".join(parts) or "no condition"


def choice_buttons(source: str) -> list:
    """The button numbers the `Choice` lines of a result script show, in the order of the script.

    The rule is the one of `mwinterp._do_choice` (OpChoice, OpenMW `mwscript_instructions.cpp`): the
    arguments are pairs of (text, index), and a trailing text without an index gets index 1. The parser of
    tools/tes3tool/mwscript.py is used - the same one the Simulator runs - so the buttons here are the buttons
    the replay shows. A script the parser rejects is scanned line by line instead: the planner only needs the
    numbers, and a route whose script does not parse is caught by the Simulator anyway.
    """
    try:
        parse = parse_script_source(source, name="", end=False)
    except Exception:
        parse = None
    buttons = []
    if parse is not None and not parse.errors:
        for node in mwinterp._walk_instructions(parse.body):
            if str(node.get("name") or "").lower() != "choice":
                continue
            args = node.get("args") or []
            index = 0
            while index < len(args):
                nxt = args[index + 1] if index + 1 < len(args) else None
                if isinstance(nxt, dict) and nxt.get("kind") in ("int", "number", "float") \
                        and str(nxt.get("value", "")).lstrip("-").isdigit():
                    buttons.append(int(nxt["value"]))
                    index += 2
                else:
                    buttons.append(1)
                    index += 1
        return buttons
    for line in source.splitlines():
        line = line.split("//", 1)[0]
        hit = re.search(r"\bchoice\b", line, re.IGNORECASE)
        if not hit:
            continue
        for match in re.finditer(r'"[^"]*"\s*(-?\d+)?', line[hit.end():]):
            buttons.append(int(match.group(1)) if match.group(1) else 1)
    return buttons


START_CONFIG = REPO / "config" / "start_after_chargen.json"

# The cells of the first set (decision 6): the town the game starts in and the town of the road to Balmora.
FIRST_SET_REGIONS = ("seyda neen", "balmora")
FIRST_SET_GRIDS = {  # the exterior grids of the two towns (the same ranges actor_survey.py uses for Seyda Neen)
    "seyda neen": [(-3, -10), (-3, -9), (-2, -10), (-2, -9), (-1, -10), (-1, -9)],
    "balmora": [(-3, -12), (-3, -13), (-2, -12), (-2, -13), (-4, -12), (-4, -13)],
}

# How many frames an activated script gets before the step gives up.
ACTIVATE_FRAMES = 6

# The dialogue types a route can open by talking: `ask`/`choose` a Topic, `talk` a Greeting. A persuasion INFO
# (type 3, "Intimidate Success", "Admire Fail", "Bribe Success", ...) is reached only by the persuasion action
# (DialogueManager::persuade of vendor/OpenMW-src/dialoguemanagerimp.cpp), which neither the game runner nor the
# simulator has; a Voice (1) and a Journal (4) topic are never asked either.
OPENABLE_TYPES = ("topic", "greeting")

# What the game can press. World/MwQuestRun.cpp:952-958 answers an `activate` with FindActivatable
# (World/MwQuestRun.cpp:332-351), which looks at UMwActivatableComponent only, and a `goto` needs an actor or
# such a component (World/MwQuestRun.cpp:858-866). Data/MwCellPlan.cpp:117-131 builds that component for a
# container, for an item record, and for an activator record that names a script (Data/MwCellPlan.cpp:23-46);
# an NPC, creature, levitation or body reference is an actor instead (Data/MwSceneRules.cpp:31-32). A route that
# activates a reference the loader does not build is a route the game cannot play.
ACTIVATABLE_KINDS = ("activator", "container")

_IF_LINE_ = re.compile(r"^\s*if\b(.*)$", re.I)
_ELSE_LINE_ = re.compile(r"^\s*(?:else|elseif)\b(.*)$", re.I)
_ENDIF_LINE_ = re.compile(r"^\s*endif\b", re.I)
_JOURNAL_LINE_ = re.compile(r"^\s*journal\s+\"?([A-Za-z0-9_]+)\"?\s*(==|!=|>=|<=|>|<)?\s*(-?\d+)", re.I)
_SET_LINE_ = re.compile(r"^\s*set\s+([A-Za-z_][A-Za-z0-9_]*)\s+to\s+(-?\d+(?:\.\d+)?)", re.I)
_ONACTIVATE_ = re.compile(r"onactivate\s*(==|!=|>=|<=|>|<)\s*(-?\d+)", re.I)
_JOURNAL_TEST_ = re.compile(r"getjournalindex\s+\"?([a-z0-9_]+)\"?\s*(==|!=|>=|<=|>|<)\s*(-?\d+)", re.I)
_LOCAL_TEST_ = re.compile(r"^\(?\s*([a-z_][a-z0-9_]*)\s*(==|!=|>=|<=|>|<)\s*(-?\d+)", re.I)


def blocked_reason(blocked: dict) -> str:
    """Why the ladder stops: the indexes whose only advancers answer in a dialogue the player cannot open."""
    parts = [f"index {index} is only moved by INFOs of a {', '.join(sorted(types))} dialogue"
             for index, types in sorted(blocked.items())]
    return "; ".join(parts)

# The conditions of an INFO that speak about the person who says it: they choose the reference, not the state.
SPEAKER_CONDITIONS = {"Function_Level", "Function_Reputation", "Function_NotId", "Function_NotFaction",
                      "Function_NotClass", "Function_NotRace", "Function_NotCell", "Function_FactionRankDiff"}


# --------------------------------------------------------------------------- where the references stand


def scene_exterior_grids(esms, scene_path) -> set[str] | None:
    """The exterior grids the scene contains, as "x,y" keys, or None when the scene has no `exterior_files`.

    Without the key every exterior grid of the load order is in the scene (the old behaviour). A file named by
    `exterior_files` that is not in the load order is an error with its name, as the C++ scene loader
    (unreal/Source/MorrowindUE/Private/Data/MwSceneSource.cpp) does.
    """
    path = Path(scene_path)
    if not path.is_file():
        raise ValueError(f"missing scene file: {path}")
    scene = json.loads(path.read_text(encoding="utf-8"))
    names = scene.get("exterior_files")
    if names is None:
        return None
    if not isinstance(names, list) or not all(isinstance(one, str) and one for one in names):
        raise ValueError(f"scene file: exterior_files must be a list of content file names")
    by_name = {Path(p).name.lower(): Path(p) for p in esms}
    grids: set[str] = set()
    for name in names:
        esm = by_name.get(name.lower())
        if esm is None:
            raise ValueError(f"scene file: exterior_files names {name}, which is not in the load order")
        grids |= {f"{gx},{gy}" for gx, gy in esm_reader.exterior_grids(esm)}
    return grids


class Cells:
    """Every reference of the file: the cell it stands in, its refnum, its base id and its position."""

    def __init__(self, merged: content.Content, scene_grids: set[str] | None = None):
        self.rows: dict = {}      # lower base id -> the references of that record, sorted
        self.names: dict = {}     # cell key -> the cell name ("" outside)
        self.scene_grids = scene_grids   # None = every exterior grid is in the scene
        for (gx, gy), cell in merged.exteriors.items():
            key = f"{gx},{gy}"
            self.names[key] = cell.name or ""
            self._add(key, cell.name or "", cell.refs, exterior=True, header=cell.header)
        for name, cell in merged.interiors.items():
            self.names[name] = cell.name or name
            self._add(name, cell.name or name, cell.refs, exterior=False, header=cell.header)

    def _add(self, key: str, name: str, refs: list, exterior: bool, header: bytes = b"") -> None:
        region = esm_reader.get_cell_region(header) if exterior else ""
        for ref in refs:
            base = (ref.get("base_id") or "").lower()
            if not base:
                continue
            try:
                refnum = int(ref.get("id") or 0)
            except ValueError:
                refnum = 0
            self.rows.setdefault(base, []).append({
                "cell": key, "cell_name": name, "region": region, "exterior": exterior, "refnum": refnum,
                "base_id": ref.get("base_id") or "", "pos": dict(ref.get("pos") or {}),
                "rot": dict(ref.get("rot") or {}),
            })
        for rows in self.rows.values():
            rows.sort(key=lambda row: (0 if self.in_scene(row) else 1, row["cell"], row["refnum"]))

    def in_scene(self, row: dict) -> bool:
        """Is the cell of a reference in the scene the game builds? Interiors always are.

        An exterior reference is in the scene when its grid is one of the grids the scene's `exterior_files`
        define; with no such key every exterior grid of the load order is in the scene.
        """
        if not row["exterior"] or self.scene_grids is None:
            return True
        return row["cell"] in self.scene_grids

    def find(self, base_id: str) -> list:
        """The references of a base id, in the order of the cells: the first one is the one the route takes.

        The references standing in the scene come first, then the ones outside it; inside each group the order is
        the cell key and the refnum, as before.
        """
        return self.rows.get((base_id or "").lower(), [])

    def cell_key(self, row: dict) -> str:
        """What the dialogue filter and the world call the cell of a reference."""
        return row["cell_name"] if not row["exterior"] else row["cell"]

    def player_cell(self, row: dict) -> str:
        """The name OpenMW gives the cell a reference stands in (World::getCellName, worldimp.cpp).

        Filter::testPlayer (filter.cpp:137-146) compares the cell of an INFO, case-blind and as a prefix, with
        this name: an interior answers with its NAME; an exterior with its NAME when it has one, otherwise with
        the name of its region. The cell key of an exterior is its grid "x,y", which the game never says.
        """
        return row["cell_name"] or (row.get("region") or "")


# --------------------------------------------------------------------------- the planner


class Planner:
    """The routes of the quests layer 1 called ready, built from its JSON report and the load order."""

    def __init__(self, esm_paths, report: dict, start_state: dict | None = None, scene_path=None):
        self.esms = [Path(p) for p in (esm_paths if isinstance(esm_paths, (list, tuple)) else [esm_paths])]
        self.esm = self.esms[0]
        self.report = report
        self.scene_grids = scene_exterior_grids(self.esms, scene_path if scene_path is not None else DEFAULT_SCENE)
        self.store = dialogue.DialogueStore.from_esms(self.esms)
        self.cells = Cells(content.load_content(self.esms), self.scene_grids)
        self.npcs = self._npc_records()
        self.scripts = {str(s["id"]).lower(): s for s in mwinterp.scpt_records(self.esms)}
        self.globals_raw = {k.lower(): v for k, v in esm_reader.read_globals(self.esms).items()}
        self.attachments = mwinterp.scpt_attachments(self.esms)
        self.equip_globals = equip_global_values(self.scripts, self.globals_raw, self.attachments)
        self.objects = set(esm_reader.build_object_index(self.esms))
        self.infos = self._info_index()
        self.journal_data = self._journal_data()
        self.context = Context(ids=self.objects | {"player"}, globals_=set(self.globals_raw))
        self._speaker_row_cache: dict = {}
        self._edge_cache: dict = {}   # (quest, index, journal index the route stands at) -> the advancers that can move it
        self._kind_cache: dict | None = None
        self.start = start_state if start_state is not None else json.loads(
            START_CONFIG.read_text(encoding="utf-8"))

    # -- the tables of the file

    def _npc_records(self) -> dict:
        """The NPC_ records of the load order: a later file replaces the record of the same id."""
        out = {}
        for esm in self.esms:
            with open(esm, "rb") as f:
                while True:
                    rec = esm_reader.read_record(f)
                    if not rec:
                        break
                    if rec[0] != "NPC_":
                        continue
                    brief = dialogue.parse_npc_brief(rec[2])
                    if not brief["id"]:
                        continue
                    if rec[1] & 0x800:
                        out.pop(brief["id"].lower(), None)
                    else:
                        out[brief["id"].lower()] = brief
        return out

    def _activatable_kind(self, base_id: str) -> str:
        """What the reference of a base id names: item, container, activator, actor, static, door, ..."""
        if self._kind_cache is None:
            self._kind_cache = items.merge_records([items.scan_records(esm) for esm in self.esms])
        return items.classify_ref(str(base_id), self._kind_cache)

    def _branch_truth(self, condition: str, key: str, at: int, declared: set, local: dict):
        """True, False, or None when the press of the reference cannot tell.

        OnActivate is 1 for the reference the runner activates (World/MwQuestRun.cpp:952-958), the journal index
        is the one the route stands at, and a script local starts at zero.
        """
        text = str(condition or "").strip().strip("()").strip()
        if not text:
            return None
        low = text.lower()
        on = _ONACTIVATE_.search(low)
        if "onactivate" in low:
            return dialogue.select_compare(on.group(1), 1, int(on.group(2))) if on else True
        journal = _JOURNAL_TEST_.search(low)
        if journal:
            if journal.group(1) != key:
                return None
            return dialogue.select_compare(journal.group(2), at, int(journal.group(3)))
        test = _LOCAL_TEST_.match(low)
        if test and test.group(1) in declared:
            return dialogue.select_compare(test.group(2), int(local.get(test.group(1), 0)), int(test.group(3)))
        return None

    def _onactivate_journal_writes(self, key: str, script: str, at: int) -> list:
        """The indices of `key` the press of `script` writes, [] when the press writes none.

        A `journal` line is reached only when every `if` enclosing it is known true at the moment of the press:
        a line under a condition the planner cannot compute (a global, `Player->SayDone`, a local the script
        never sets) counts as not reached, the same way a provably false one does. The game shows the branch does
        not run when the press cannot make that condition (DA_Boethiah: the press of ex_dae_boethiah_fixed leaves
        the journal at 61, the branch of DaedraBoethiah2 needs Player->SayDone == 1, which the route never does),
        so an advancer whose journal lines all sit under a branch the press does not reach is dropped.
        """
        entry = self.scripts.get(str(script).lower()) or {}
        text = str(entry.get("text") or "")
        if not text:
            return []
        declared = {str(one).lower() for one in (entry.get("locals") or [])}
        local: dict = {}
        stack: list = []
        writes: list = []
        for raw in text.splitlines():
            line = raw.strip()
            if not line:
                continue
            match = _IF_LINE_.match(line)
            if match:
                stack.append(self._branch_truth(match.group(1), key, at, declared, local))
                continue
            match = _ELSE_LINE_.match(line)
            if match and stack:
                stack[-1] = self._branch_truth(match.group(1), key, at, declared, local)
                continue
            if _ENDIF_LINE_.match(line):
                if stack:
                    stack.pop()
                continue
            match = _JOURNAL_LINE_.match(line)
            if match and match.group(1).lower() == key:
                if all(one is True for one in stack):
                    writes.append(int(match.group(3)))
                continue
            match = _SET_LINE_.match(line)
            if match and all(one is True for one in stack):
                local[match.group(1).lower()] = int(float(match.group(2)))
        return writes

    def _activate_block(self, key: str, adv: dict, at: int) -> str:
        """Why the runner cannot advance `key` with this script advancer, "" when it can."""
        if adv["kind"] != "script":
            return ""
        script = str((adv.get("where") or {}).get("script") or "")
        row = None
        for base in sorted((adv.get("where") or {}).get("records") or []):
            rows = self.cells.find(base)
            if rows:
                row = rows[0]
                break
        if row is None:
            return f"no_reference_for_script_{script}"
        kind = self._activatable_kind(row["base_id"])
        if kind not in ACTIVATABLE_KINDS:
            return (f"{row['base_id']} is a {kind} record, and activate looks the reference up with FindActivatable "
                    f"(World/MwQuestRun.cpp:952-958), which only knows the component Data/MwCellPlan.cpp:117-131 "
                    f"builds for a container or a named activator")
        if not self._onactivate_journal_writes(key, script, at):
            return (f"the script {script} writes {key} only in a branch the press of {row['base_id']} does not "
                    f"reach, so activating it leaves the journal where it already is")
        return ""

    def _info_index(self) -> dict:
        """The INFO id -> (its topic, the INFO), for the topics of the store."""
        out = {}
        for topic in self.store.dialogues.values():
            for info in topic["infos"]:
                out[str(info["id"])] = (topic, info)
        return out

    def _journal_data(self) -> dict:
        """lower journal topic -> the indexes its INFOs hold (ESM::JournalData of the world)."""
        out: dict = {}
        for topic in self.store.topics_of_type("journal"):
            indexes = {info["journal_index"] for info in topic["infos"] if info["journal_index"]}
            out[topic["id"].lower()] = indexes
        return out

    # -- the path of a quest

    def route(self, row: dict, skip: set | None = None) -> dict:
        """The route of one quest, with the scene rule of runtime step 29 applied to it.

        A route that steps on an exterior grid the scene does not contain is not routable: the game cannot
        teleport to a cell that is not in the scene, so the reason names the first such step.
        """
        out = self._route(row, skip)
        outside = self._outside_scene_cell(out)
        if outside:
            out["reason"] = outside
        return out

    def _outside_scene_cell(self, route: dict) -> str:
        """The reason of the first goto step standing on an exterior grid outside the scene ("" when there is none)."""
        for step in route.get("steps") or []:
            if step.get("op") == "goto" and not self.cells.in_scene(step):
                return f"exterior_cell_{step['cell']}_not_in_scene"
        return ""

    def _route(self, row: dict, skip: set | None = None) -> dict:
        """The route of one quest row of the layer 1 report: steps, seeds, and a reason when there is none.

        `skip` is a set of journal indices of the quest the route leaves out: a quest with exclusive branches has
        indices that belong to a branch the route does not take, and playing them seeds a state (a global, an item,
        another quest's index) that the next INFO of the other branch does not accept. The target index is never
        skipped.
        """
        quest = row["id"]
        key = quest.lower()
        out = {"id": quest, "steps": [], "seeds": [], "reason": "", "notes": [], "shadows": []}
        target = row.get("last_index")
        if not target:
            out["reason"] = "no_last_index"
            return out
        advancers = [a for a in row.get("advancers") or [] if a.get("index") and int(a["index"]) > 0]
        if not advancers:
            out["reason"] = "no_advancer_with_a_fixed_index"
            return out
        start = int(row.get("start_index") or 0)
        path, skipped, blocked, unroutable, options, why_no_path = self._chain(key, start, target, advancers,
                                                                              row.get("indices") or [], set(skip or ()))
        if path is None:
            out["reason"] = f"no_path_from_{start}_to_{target}" + (f": {why_no_path or blocked_reason(blocked)}"
                                                    if (why_no_path or blocked) else "")
            if unroutable:
                out["reason"] += "; " + "; ".join(f"index {i}: {why}" for i, why in sorted(unroutable.items()))
            return out
        if skipped:
            out["notes"].append("indices the route cannot step on from the one before it, so it goes past them: "
                                + ",".join(str(i) for i in skipped))
            if unroutable:
                out["notes"].append("why those indices have no advancer the runner can play: "
                                    + "; ".join(f"index {i}: {why}" for i, why in sorted(unroutable.items())))
        out["start_index"] = start
        out["last_index"] = target
        out["skipped_indices"] = sorted(int(i) for i in (skip or set()))
        out["path_choice"] = (
            "the journal indices of the quest are walked in the order of the journal, from the index the start "
            "state has to the last one; for each index the advancer is the one whose own journal conditions hold "
            "at the index the route stands at, and among those the one with the fewest seeds (then the lowest "
            "INFO id), so an alternative answer of the same topic is a different route, not a hidden one")
        steps: list = []
        journal_moves = {str(a["where"].get("info")): int(a["index"])
                         for a in advancers if a["kind"] == "info" and a.get("index")}
        chain: list = []
        chain_infos: list = []
        at = start
        for adv in path:
            index = int(adv["index"])
            # Every advancer of this index is tried: an advancer whose buttons cannot be shown is not a route the
            # game plays, so the next advancer of the same index is asked. When none of them can be played, the
            # index is left out (the journal goes from the index before it to the next one) and the reason is kept.
            why = ""
            journal = max([int(s["expect"]) for s in steps if "expect" in s] + [start])
            order = [adv] + [c for c in options.get(index, []) if c is not adv]
            order = [c for c in order if not (c["kind"] == "info"
                                             and str(c["where"].get("info")) in chain_infos
                                             and int(journal_moves.get(str(c["where"].get("info")), 0)) <= journal)]
            for cand in order:
                built = self._steps_for(key, cand, steps, journal_moves)
                if not built.get("reason"):
                    steps.extend(built["steps"])
                    out["shadows"].extend(built.get("shadows") or [])
                    chain.append(index)
                    chain_infos.append(str(cand["where"].get("info") or ""))
                    at = index
                    break
                if not built.get("no_shower"):
                    out["reason"] = built["reason"]
                    out["chain"] = chain
                    out["chain_infos"] = chain_infos
                    out["skipped_indices"] = sorted(int(i) for i in (set(skip or ()) | {int(i) for i in skipped}))
                    out["steps"] = steps
                    out["seeds"] = [s for s in steps if s["op"] == "seed"]
                    return out
                why = why or built["reason"]
            else:
                skipped.append(index)
                if not order:
                    out["notes"].append(f"index {index} left out: no advancer of it can be played at the journal "
                                        f"the route stands at ({journal}): its advancers ask a journal value the "
                                        f"route never reaches, or their INFO already answered in this route")
                else:
                    out["notes"].append(f"index {index} left out: no advancer of it can be played ({why})")
        if at != target and max([int(s["expect"]) for s in steps if "expect" in s] + [start]) < target:
            out["reason"] = f"no_path_from_{start}_to_{target}: no advancer of the last index can be played"
            out["chain"] = chain
            out["chain_infos"] = chain_infos
            out["skipped_indices"] = sorted(int(i) for i in (set(skip or ()) | {int(i) for i in skipped}))
            out["steps"] = steps
            out["seeds"] = [s for s in steps if s["op"] == "seed"]
            return out
        out["chain"] = chain
        out["chain_infos"] = chain_infos
        out["skipped_indices"] = sorted(int(i) for i in (set(skip or ()) | {int(i) for i in skipped}))
        out["steps"] = steps
        out["seeds"] = [s for s in steps if s["op"] == "seed"]
        return out

    def _own_ok(self, key: str, adv: dict, at: int) -> bool:
        """Can this advancer run while the quest stands at index `at`? Only its own conditions are asked."""
        for condition in adv["conditions"]:
            if condition["function"] == "Function_Journal" and (condition["name"] or "").lower() == key:
                if not dialogue.select_compare(condition["compare"], at, condition["value"]):
                    return False
        return True

    def _edge(self, key: str, index: int, at: int, by_index: dict) -> tuple:
        """The advancers of `index` the route could step on while the quest stands at `at`.

        Returns (playable, blocked_types, why): the candidates in the order the ladder used to try them (cheapest
        first), the dialogue types of the advancers that answer in a dialogue the player cannot open, and the
        reason every openable advancer of the index has a condition the runner cannot make ("" when there is at
        least one candidate). The answer of one (index, at) pair does not depend on the rest of the path, so it
        is kept in a cache: the search asks the same edge again for every skip set of the same quest.
        """
        cached = self._edge_cache.get((key, index, at))
        if cached is not None:
            return cached
        ready = [a for a in by_index.get(index, []) if self._own_ok(key, a, at)]
        usable = [a for a in ready if self._openable(a)]
        types = {self._dialogue_type(a) for a in ready if not self._openable(a)}
        # An advancer whose own conditions cannot be seeded is not a candidate: the next advancer of the same
        # index is tried, and the index has no way in only when every one of them is unroutable.
        playable = [a for a in usable if not self._unroutable_seed(key, a)]
        playable = [a for a in playable if not self._activate_block(key, a, at)]
        why = ""
        if not playable:
            for a in usable:
                why = self._activate_block(key, a, at) or self._unroutable_seed(key, a)["why"]
        playable.sort(key=lambda a: (self._advancer_cost(key, a), str(a["where"].get("info")
                                                      or a["where"].get("script"))))
        result = (playable, types, why)
        self._edge_cache[(key, index, at)] = result
        return result

    def _chain(self, key: str, start: int, target: int, advancers: list, indices: list, skip: set) -> tuple:
        """The advancers that walk the journal of the quest from `start` to `target`.

        The journal of a quest is not always a ladder the route climbs index by index. A quest can have a branch
        whose last entry is reached straight from the start (FG_DebtOrc index 200 asks Journal == 0), or an entry
        whose only advancer asks for a journal value the walk never stands at (EB_Express index 50 asks == 40
        while the ladder stands at 30). So the route is searched in the graph of the journal: a node is the start
        index or an index of the quest, an edge i -> j exists when an advancer of j is playable while the quest
        stands at i (`_own_ok`, openable by talking, no seed the route cannot make, not blocked by
        `_activate_block`). Only forward edges (j > i) are used: the journal entries are numbered and the game
        shows them in that order, so a route never steps back to a lower index; an index above the target is not
        a node either, the route ends at the target. Among the paths start -> target the one that steps on the
        most indices is taken - the journal a player would read - and among those the one with the lowest
        `_advancer_cost`.
        """
        by_index: dict = {}
        for adv in advancers:  # noqa: E501
            by_index.setdefault(int(adv["index"]), []).append(adv)
        wanted = sorted(({int(i) for i in indices if start < int(i) <= target} | {target}) - skip)
        options: dict = {}   # index -> the advancers of that index the route could step on, cheapest first
        blocked: dict = {}      # index -> the dialogue types of the advancers that cannot be opened by talking
        unroutable: dict = {}   # index -> why every advancer of that index has a condition the runner cannot make
        # node -> (indices stepped on, total advancer cost, the node it came from, the advancer that moved there)
        best: dict = {start: (0, 0, None, None)}
        for index in wanted:
            for at in sorted(n for n in best if n < index):
                playable, types, why = self._edge(key, index, at, by_index)
                for one in types:
                    blocked.setdefault(index, set()).add(one)
                if not playable:
                    if why:
                        unroutable[index] = why
                    continue
                chosen = self._choose_advancer(key, playable, at)
                found = (best[at][0] + 1, best[at][1] + self._advancer_cost(key, chosen))
                if (index not in best or found[0] > best[index][0]
                        or (found[0] == best[index][0] and found[1] < best[index][1])):
                    best[index] = (found[0], found[1], at, chosen)
                    options[index] = playable
        if target not in best:
            return None, [i for i in wanted if i not in best], blocked, unroutable, options, self._no_path_reason(
                key, start, target, by_index, best)
        chain: list = []
        node = target
        while best[node][2] is not None:
            chain.append(best[node][3])
            node = best[node][2]
        chain.reverse()
        on_path = {int(a["index"]) for a in chain}
        return chain, [i for i in wanted if i not in on_path], blocked, unroutable, options, ""

    def _no_path_reason(self, key: str, start: int, target: int, by_index: dict, best: dict) -> str:
        """Why the target index cannot be reached: what its advancers ask the journal to be, and where the
        search can stand."""
        stands = sorted(n for n in best if n != target)
        parts = []
        for adv in by_index.get(target, []):
            where = str(adv["where"].get("info") or adv["where"].get("script") or "advancer")
            need = [f"Journal {adv['name'] if (adv.get('name') or '') else key} {c['compare']} {c['value']}"
                    for c in adv["conditions"]
                    if c["function"] == "Function_Journal" and (c.get("name") or "").lower() == key]
            if not need:
                need = [f"Journal {key} at one of {', '.join(str(n) for n in stands)}"]
            parts.append(f"{where} is moved only when " + " and ".join(need))
        return ("index " + str(target) + " has no advancer the route can play: " + "; ".join(parts)
                + f"; the search can stand at {', '.join(str(n) for n in stands)}")

    def _dialogue_type(self, adv: dict) -> str:
        """The type of the dialogue an info advancer answers in; "" for a script advancer (no dialogue)."""
        if adv["kind"] != "info":
            return ""
        one = self.infos.get(str(adv["where"].get("info")))
        if one is None:
            return "missing"
        return one[0].get("type_name") or "unknown"

    def _openable(self, adv: dict) -> bool:
        """Can the player reach this advancer by talking? Only a Topic (ask/choose) or a Greeting (talk).

        A persuasion INFO is only given by the persuasion action, which the route cannot do, so an advancer of
        that type is not a way to move the index: the path search takes another advancer of the same index.
        A script advancer has no dialogue at all, so it is not affected.
        """
        if adv["kind"] != "info":
            return True
        return self._dialogue_type(adv) in OPENABLE_TYPES

    def _choose_advancer(self, key: str, ready: list, at: int) -> dict:
        """Among the advancers of one index, the one the dialogue filter really gives at that point.

        Filter::search takes the first INFO of the topic that passes. An advancer whose INFO is not that first
        INFO is a route the game does not play: the player gets another answer and the index never moves. So the
        ladder prefers the advancer the filter picks, and keeps the cheapest one only when none of them is the
        filter's answer.
        """
        for adv in ready[:8]:
            if self._advancer_is_the_pick(key, adv, at):
                return adv
        return ready[0]

    def _advancer_is_the_pick(self, key: str, adv: dict, at: int) -> bool:
        """Does Filter::search give this advancer's INFO with the seeds the route has so far?"""
        if adv["kind"] != "info":
            return True
        one = self.infos.get(str(adv["where"].get("info")))
        if one is None:
            return False
        topic, info = one
        # An INFO that answers a click is only reachable with the choice in the state: Filter::search rejects
        # every Function_Choice condition while no choice is open. The choose step of the route is what opens it.
        if any(condition["function"] == "Function_Choice" for condition in info["conditions"]):
            return True
        row, _ = self._speaker_row(info, (adv["where"].get("speaker") or "").strip())
        if row is None:
            return False
        probe = self._seed_rows(key, adv, row["base_id"]) + [{"op": "ask", "expect": at}]
        picked = self._filter_pick(topic, row, key, probe)
        return picked is not None and str(picked["id"]) == str(info["id"])

    def _advancer_cost(self, key: str, adv: dict) -> int:
        """The cost of one advancer in the path search: seeds, and the trouble of finding its reference."""
        cost = len(self._seed_rows(key, adv, self._advancer_actor(adv)))
        if adv["kind"] == "info":
            if not (adv["where"].get("speaker") or "").strip():
                cost += 4          # an INFO with no speaker: we have to look for one that would say it
        else:
            cost += 3              # a script advancer: the object has to exist and read OnActivate
        return cost

    # -- the steps of one advancer

    def _steps_for(self, key: str, adv: dict, so_far: list, journal_moves: dict) -> dict:
        """The steps of one advancer: stand, seed, and then what the player does, in the order of the game.

        A choice is clicked after the answer that showed the buttons, so a `choose` step comes after the ask (or
        the talk) whose INFO calls `choice`, and the `expect` of the click is the index the INFO with the
        Function_Choice condition writes. An ask whose INFO moves the journal without a choice keeps its own expect.
        """
        where = adv["where"]
        expect = int(adv["index"])
        if adv["kind"] == "info":
            expect = self._info_journal_expect(key, self.infos.get(str(where.get("info")), (None, {}))[1], expect)
            one = self.infos.get(str(where.get("info")))
            if one is None:
                return {"reason": "info_not_in_the_store"}
            topic, info = one
            if topic.get("type_name") not in OPENABLE_TYPES:
                return {"reason": f"dialogue_type_{topic.get('type_name') or 'unknown'}_{topic['id']}"
                                   f": INFO {where['info']} is not a topic the player can ask"}
            speaker_id = (where.get("speaker") or "").strip()
            row, why = self._speaker_row(info, speaker_id)
            if row is None:
                return {"reason": why or f"no_reference_for_speaker_{speaker_id or 'any'}"}
            cell = self.cells.cell_key(row)
            player_cell = self.cells.player_cell(row)
            steps = [self._goto_step(row, f"the speaker {row['base_id']} of INFO {where['info']}")]
            seeds = self._seed_rows(key, adv, row["base_id"], so_far)
            blocked = [one for one in seeds if one["op"] == "unroutable"]
            if blocked:
                return {"reason": blocked[0]["why"]}
            steps.extend(seeds)
            blockers = self._blockers_for(topic, row, key, info, steps, expect=expect)
            blocked = [one for one in blockers if one["op"] == "unroutable"]
            if blocked:
                return {"reason": blocked[0]["why"]}
            shadows = [one for one in blockers if one["op"] == "shadow"]
            # The shadow is also judged with the whole state the route has built: the journal of this quest is
            # the index the route stands at, not 0 (HR_MudcrabNest index 200: INFO 1986149661173028475 asks
            # Journal HR_MudcrabNest > 0 and answers before INFO 1047220465778425 at journal 100). Only the
            # shadow is taken from this estimate; the seeds stay as they are, and `build` turns the shadow into
            # a reason only when the simulation really fails on that INFO.
            if not blockers and so_far:
                shadows.extend(one for one in self._blockers_for(topic, row, key, info, so_far + steps,
                                                                expect=expect) if one["op"] == "shadow")
            steps.extend([one for one in blockers if one["op"] != "shadow"])
            if topic["type_name"].lower() != "greeting":
                # The greeting is played with the whole state the route has built so far, not only the
                # seeds of this step: the journal and the locals the earlier steps put are what the game has
                # when the conversation opens (DialogueManager::startDialogue).
                greeting = self._greeting_block(row, key, so_far + steps, expect)
                if isinstance(greeting, str):
                    return {"reason": greeting}
                shadows.extend([one for one in greeting if one["op"] == "shadow"])
                steps.extend([one for one in greeting if one["op"] != "shadow"])
            choice = None
            for condition in info["conditions"]:
                if condition["function"] == "Function_Choice" and condition["compare"] == "==":
                    choice = int(condition["value"] or 0)
                    break
            if choice is None:
                steps.append({  # noqa: E501
                    "op": "talk" if topic["type_name"].lower() == "greeting" else "ask",
                    "topic": topic["id"], "info": str(where["info"]), "speaker": row["base_id"],
                    "cell": cell, "player_cell": player_cell, "expect": expect,
                    "why": f"the result script of INFO {where['info']} moves {key} to {expect}",
                })
                return {"steps": steps, "shadows": shadows}
            # The buttons: only the answer that closes the conversation can show them. The click comes right
            # after the last dialogue step of the conversation, so an ask of the same topic shows the buttons of
            # this choose only when it is the last step of the route so far, at the same speaker, with no goto,
            # seed or other dialogue step in between (a goto walks away and ends the conversation, a seed can
            # change which INFO the filter picks). Otherwise the ask that shows them is inserted here.
            # The buttons can also be the ones the last ask of this conversation already shows: the player clicks
            # from them, one click after the other, until the answer that moves the journal is reached. Each click
            # of that chain is checked with the filter, exactly as _choice_shower checks a fresh ask.
            shown = None
            pending = so_far + steps
            if pending:
                last = pending[-1]
                if (last["op"] in ("ask", "talk")
                        and (last.get("topic") or "").lower() == topic["id"].lower()
                        and (last.get("speaker") or "").lower() == row["base_id"].lower()):
                    if choice in self._buttons(last.get("info")):
                        shown = last
                    else:
                        chain, why = self._choice_shower(topic, row, key, pending, choice, journal_moves, 0,
                                                       {choice}, last.get("info"))
                        if chain is not None:
                            steps.extend(chain)
                            shown = chain[-1]
            if shown is None:
                shower, why = self._choice_shower(topic, row, key, pending, choice, journal_moves, 0, {choice})
                if shower is None:
                    return {"reason": why, "no_shower": True}
                steps.extend(shower)
                shown = shower[-1]
            else:
                shown["shows_choice"] = True
            steps.append({
                "op": "choose", "n": choice, "topic": topic["id"], "info": str(where["info"]),
                "speaker": row["base_id"], "cell": cell, "player_cell": player_cell, "expect": expect,
                "shown_by": str(shown["info"]),
                "why": f"the click on choice {choice} answers INFO {where['info']} "
                       f"(Function_Choice == {choice}), whose result script moves {key} to {expect}",
            })
            return {"steps": steps, "shadows": shadows}
        # a SCPT script advancer
        script = str(where.get("script") or "")
        events = self._script_events(script)
        if "onactivate" not in events:
            return {"reason": "script_has_no_onactivate_" + ("_".join(events) or "no_event")}
        row = None
        for base in sorted(where.get("records") or []):
            rows = self.cells.find(base)
            if rows:
                row = rows[0]
                break
        if row is None:
            return {"reason": f"no_reference_for_script_{script}"}
        # The press of the reference runs the script once. The index the journal holds afterwards is the one
        # that branch writes, not the index the survey named for the advancer: DaedraBoethiah writes 20 and 30
        # only when its local State is 10, which the first press of the head does not have.
        at = max([int(one["expect"]) for one in so_far if "expect" in one] + [0])
        writes = self._onactivate_journal_writes(key, script, at)
        if writes:
            expect = max(writes)
        steps = [self._goto_step(row, f"the object of the script {script}")]
        steps.extend(self._seed_rows(key, adv))
        steps.append({
            "op": "activate", "ref": row["base_id"], "cell": self.cells.cell_key(row),
            "script": script, "expect": expect,
            "skipped_contexts": [e for e in events if e != "onactivate"],
            "why": f"the script {script} moves {key} to {expect} in its OnActivate branch",
        })
        return {"steps": steps}

    def _info_journal_expect(self, key: str, info: dict, fallback: int) -> int:
        """The index the journal holds after this INFO: the highest one its result script writes.

        mwinterp.add_journal_entry keeps the highest entry of the topic, as GetJournalIndex of the game does,
        so an INFO that writes two indices of the same quest ends at the larger one: INFO 23130724226028218 of
        Romance_Ahnassi writes Journal romance_ahnassi 32 and then Journal "Romance_Ahnassi" 30, and the journal
        stands at 32, not at 30.
        """
        script = (info.get("result_script") or "") if info else ""
        written = [int(one) for one in re.findall(r'(?i)journal\s+"?"?' + re.escape(key) + r'"?\s*(?:>=|<=|==|!=)?\s*(\d+)', script)]
        return max(written + [fallback]) if written else fallback

    def _goto_step(self, row: dict, why: str) -> dict:
        alternatives = len(self.cells.find(row["base_id"]))
        return {
            "op": "goto", "cell": self.cells.cell_key(row), "cell_name": row["cell_name"],
            "exterior": row["exterior"], "refnum": row["refnum"], "base_id": row["base_id"],
            "pos": row["pos"], "why": why, "reference_count": alternatives,
        }

    def _speaker_row(self, info: dict, speaker_id: str) -> tuple:
        """A reference to stand at for one INFO, cached: the path search asks for the same INFO many times."""
        key = (str(info["id"]), (speaker_id or "").lower())
        if key not in self._speaker_row_cache:
            self._speaker_row_cache[key] = self._speaker_row_uncached(info, speaker_id)
        return self._speaker_row_cache[key]

    def _speaker_row_uncached(self, info: dict, speaker_id: str) -> tuple:
        """A reference to stand at for one INFO: its own speaker, or an NPC the filter lets say it.

        An INFO can name the cell the player has to stand in (Filter::testPlayer) and the kind of person it
        is said to (its actor field, or a Function_NotRace / Level / Reputation condition): both pick which
        reference of the base id the route stands at.
        """
        want_cell = (info.get("cell") or "").lower()

        def rows_for(base: str) -> list:
            rows = self.cells.find(base)
            if want_cell:
                # Filter::testPlayer: the INFO is only said by an actor standing in a cell whose OpenMW name
                # starts with the cell of the INFO. There is no fallback: an actor of another cell does not say
                # it in the game, and the route cannot seed the player's cell (the game takes it from the actor).
                rows = [row for row in rows
                        if dialogue._cell_matches(self.cells.player_cell(row).lower(), want_cell)]
            return rows

        if speaker_id:
            rows = rows_for(speaker_id)
            if not rows:
                return (None, f"no_reference_for_speaker_{speaker_id}_in_cell_{want_cell}"
                              if want_cell else f"no_reference_for_speaker_{speaker_id}")
            return (rows[0], "the speaker of the INFO")
        candidates = []
        for base in sorted(self.npcs):
            rows = rows_for(base)
            if not rows:
                continue
            speaker = dialogue.Speaker.from_npc(self.npcs[base], cell=self.cells.player_cell(rows[0]))
            if not dialogue.test_actor(info, speaker):
                continue
            if any(not dialogue.test_condition(condition, speaker, dialogue.Player(), dialogue.State(),
                                               strict=False)[0]
                   for condition in info["conditions"] if condition["function"] in SPEAKER_CONDITIONS):
                continue
            candidates.append((base, rows[0]))
        if not candidates:
            return None, ""
        # Filter::search answers with the FIRST INFO of the topic that passes. An INFO that names no actor is
        # only said by this candidate when no earlier INFO of the same topic names the candidate and passes:
        # otherwise the candidate answers with its own earlier INFO and the route's INFO is never reached.
        for base, row in candidates:
            if not self._topic_shadows(info, base):
                return row, f"no speaker in the INFO: {base} passes test_actor"
        base, row = candidates[0]
        return row, f"no speaker in the INFO: {base} passes test_actor (every candidate is answered earlier)"

    def _topic_shadows(self, info: dict, base: str) -> bool:
        """Does an INFO before this one of the same topic name `base` as its actor and pass the filter?

        Only the checks the filter makes of the speaker are looked at here (test_actor and the conditions of
        the speaker: level, reputation, race, faction...), not the journal or the items: the answer depends on
        the state the route stands at, and the cache key of `_speaker_row` is the INFO and the speaker. The
        Simulator replays the route with the real state and confirms the pick.
        """
        one = self.infos.get(str(info["id"]))
        if one is None:
            return False
        topic = one[0]
        infos = topic.get("infos") or []
        position = next((i for i, item in enumerate(infos) if str(item["id"]) == str(info["id"])), None)
        if position is None or position == 0:
            return False
        speaker = dialogue.Speaker.from_npc(self.npcs[base], cell=self.cells.player_cell(
            self.cells.find(base)[0])) if base in self.npcs else None
        if speaker is None:
            return False
        for earlier in infos[:position]:
            if earlier["deleted"] or not (earlier.get("actor") or "").strip():
                continue
            if not dialogue._ci_equal(earlier["actor"], base):
                continue
            # An INFO behind a choice is not the first answer of the search while no choice is open.
            if any(condition["function"] == "Function_Choice" for condition in earlier["conditions"]):
                continue
            if not dialogue.test_actor(earlier, speaker):
                continue
            if any(not dialogue.test_condition(condition, speaker, dialogue.Player(), dialogue.State(),
                                              strict=False)[0]
                   for condition in earlier["conditions"] if condition["function"] in SPEAKER_CONDITIONS):
                continue
            return True
        return False

    def _offers_choice(self, info_id: str) -> bool:
        """Does the result script of this INFO call `choice`, so the window shows buttons after it answers?"""
        one = self.infos.get(str(info_id))
        if one is None:
            return False
        return "choice" in (one[1].get("result_script") or "").lower()

    def _buttons(self, info_id) -> list:
        """The button numbers the result script of this INFO shows, as the Simulator sees them."""
        if isinstance(info_id, dict):
            return choice_buttons(info_id.get("result_script") or "")
        one = self.infos.get(str(info_id))
        return choice_buttons((one[1].get("result_script") or "")) if one else []

    def _choice_shower(self, topic: dict, row: dict, key: str, so_far: list, n: int,
                       journal_moves: dict, depth: int = 0, seen: frozenset = frozenset(),
                       shown_info: str | None = None) -> tuple:
        """The dialogue steps that show the button `n` of this topic for this speaker, or (None, the reason).

        Three ways, from the shortest to the longest, all of them the game's:
        1. the INFO Filter::search picks right now already shows `n`;
        2. an ask INFO of the topic (no Function_Choice) that shows `n`, with the seeds its own conditions need;
        3. a chain: the player first clicks `m`, and the INFO with Function_Choice == m - the answer the choice
           opens - shows `n`. The shower of `m` is built the same way, recursively, at most 4 clicks deep and
           without clicking the same button twice.
        Returns (the steps, "") - seeds first, then the ask, then the clicks of the chain - or (None, why).

        `shown_info` is the INFO the conversation has just answered: its buttons are already on the screen. Then
        no new ask and no seed can be inserted (the player is still in the same conversation), only clicks on the
        buttons that INFO shows; the chain of clicks is checked with the filter at every step.
        """
        cell, player_cell = self.cells.cell_key(row), self.cells.player_cell(row)
        at = max([int(one["expect"]) for one in so_far if "expect" in one] + [0])
        if shown_info is not None:
            if n in self._buttons(shown_info):
                return [], ""
            reason = ""
            if depth < 4:
                for info in topic["infos"]:
                    if info["deleted"]:
                        continue
                    m = None
                    for condition in info["conditions"]:
                        if condition["function"] == "Function_Choice" and condition["compare"] == "==":
                            m = int(condition["value"] or 0)
                            break
                    if m is None or m == n or m in seen or n not in self._buttons(info):
                        continue
                    if m not in self._buttons(shown_info):
                        continue
                    actor = (info.get("actor") or "").strip()
                    if actor and not dialogue._ci_equal(actor, row["base_id"]):
                        continue
                    inner, why = self._choice_shower(topic, row, key, so_far, m, journal_moves,
                                                    depth + 1, frozenset(seen) | {n}, shown_info)
                    if inner is None:
                        reason = reason or why
                        continue
                    picked = self._filter_pick(topic, row, key, so_far, m)
                    if picked is None or str(picked["id"]) != str(info["id"]) or n not in self._buttons(picked):
                        continue
                    step = {
                        "op": "choose", "n": m, "topic": topic["id"], "info": str(info["id"]),
                        "speaker": row["base_id"], "cell": cell, "player_cell": player_cell,
                        "shown_by": str(inner[-1]["info"]) if inner else str(shown_info), "shows_choice": True,
                        "why": f"the click on choice {m} answers INFO {info['id']} of the topic {topic['id']} "
                               f"(Function_Choice == {m}): its result script shows the button {n}",
                    }
                    moved = journal_moves.get(str(info["id"]))
                    if moved:
                        step["expect"] = int(moved)
                    return inner + [step], ""
            return None, reason or f"no_info_of_topic_{topic['id']}_shows_choice_{n}_from_buttons_of_{shown_info}"
        picked = self._filter_pick(topic, row, key, so_far)
        if picked is not None and n in self._buttons(picked):
            return self._ask_step(topic, picked, row, cell, player_cell, journal_moves, n, at), ""
        reason = ""
        if picked is not None:
            # Filter::search answers with the FIRST INFO of the topic that passes. Naming the INFO that got
            # there first is the exact reason the button n never appears on the screen.
            reason = (f"INFO {picked['id']} of the topic {topic['id']} answers first for {row['base_id']} "
                      f"at journal {at} ({condition_text(picked)}) and its result script shows no button {n}")
        candidates = [info for info in topic["infos"]  # noqa: E501 - the list of the topic's INFOs
                      if not info["deleted"]
                      and not any(condition["function"] == "Function_Choice" for condition in info["conditions"])
                      and n in self._buttons(info)
                      and not ((info.get("actor") or "").strip()
                               and not dialogue._ci_equal(info["actor"], row["base_id"]))]
        for info in candidates:
            seeds = self._new_seeds(self._info_seed_rows(key, info, row["base_id"], row["base_id"], so_far),
                                   so_far)
            blocked = [one for one in seeds if one["op"] == "unroutable"]
            if blocked:
                reason = reason or blocked[0]["why"]
                continue
            picked = self._filter_pick(topic, row, key, so_far + seeds)
            if picked is not None and str(picked["id"]) == str(info["id"]):
                return seeds + self._ask_step(topic, info, row, cell, player_cell, journal_moves, n, at), ""
        if depth < 4:
            for info in topic["infos"]:
                if info["deleted"]:
                    continue
                m = None
                for condition in info["conditions"]:
                    if condition["function"] == "Function_Choice" and condition["compare"] == "==":
                        m = int(condition["value"] or 0)
                        break
                if m is None or m == n or m in seen or n not in self._buttons(info):
                    continue
                actor = (info.get("actor") or "").strip()
                if actor and not dialogue._ci_equal(actor, row["base_id"]):
                    continue
                inner, why = self._choice_shower(topic, row, key, so_far, m, journal_moves,
                                                depth + 1, frozenset(seen) | {n})
                if inner is None:
                    reason = reason or why
                    continue
                # The click on m re-runs the topic with the choice in the state (DialogueManager::questionAnswered):
                # the answer the buttons lead to is the INFO the filter picks with that choice, not any INFO of the
                # topic that names it.
                picked = self._filter_pick(topic, row, key, so_far + [one for one in inner if one["op"] == "seed"], m)
                if picked is None or str(picked["id"]) != str(info["id"]) or n not in self._buttons(picked):
                    if picked is not None and str(picked["id"]) != str(info["id"]):
                        reason = reason or (f"the click on choice {m} answers INFO {picked['id']} of the topic "
                                           f"{topic['id']} ({condition_text(picked)}), not INFO {info['id']} "
                                           f"(Function_Choice == {m}) that shows the button {n}")
                    continue
                step = {
                    "op": "choose", "n": m, "topic": topic["id"], "info": str(info["id"]),
                    "speaker": row["base_id"], "cell": cell, "player_cell": player_cell,
                    "shown_by": str(inner[-1]["info"]), "shows_choice": True,
                    "why": f"the click on choice {m} answers INFO {info['id']} of the topic {topic['id']} "
                           f"(Function_Choice == {m}): its result script shows the button {n}",
                }
                moved = journal_moves.get(str(info["id"]))
                if moved:
                    step["expect"] = int(moved)
                return inner + [step], ""
        # The estimate of the state is not the world itself: the Simulator replays the route with the real
        # journal, globals and locals and replaces the ask by the INFO the filter really gives - but only when
        # that INFO shows the button. Keep a candidate that shows it, so the simulation can confirm it.
        if candidates:
            info = candidates[0]
            seeds = self._new_seeds(self._info_seed_rows(key, info, row["base_id"], row["base_id"], so_far),
                                   so_far)
            blocked = [one for one in seeds if one["op"] == "unroutable"]
            if not blocked:
                # The estimate of the state is not the world, so only one kind of candidate is dropped here:
                # the INFO the route has already asked in this very conversation, whose own result script moved
                # the journal past its own condition (MV_SkoomaCorpse: INFO 25959573123342439 asks
                # Journal MV_SkoomaCorpse < 10 and writes Journal MV_SkoomaCorpse 10). One INFO cannot answer
                # twice: after its script has run, the second ask of it gives no answer at that index. Every
                # other candidate is kept - the simulator replays the route with the real journal and decides.
                asked_before = {str(one["info"]) for one in so_far if one["op"] in ("ask", "choose", "talk")}
                if str(info["id"]) in asked_before:
                    again_speaker = self._filter_speaker(row, so_far + seeds)
                    again_player = self._filter_player(key, so_far + seeds, player_cell)
                    again_state = self._filter_state(again_speaker, so_far + seeds)
                    if dialogue.test_conditions(info, again_speaker, again_player, again_state, strict=True)[0]:
                        return seeds + self._ask_step(topic, info, row, cell, player_cell, journal_moves, n, at), ""
                    reason = reason or (f"INFO {info['id']} of the topic {topic['id']} shows the button {n} but "
                                        f"does not answer at the index the route stands at")
                else:
                    return seeds + self._ask_step(topic, info, row, cell, player_cell, journal_moves, n, at), ""
        return None, reason or f"no_info_of_topic_{topic['id']}_shows_choice_{n}"

    def _ask_step(self, topic: dict, info: dict, row: dict, cell: str, player_cell: str,
                  journal_moves: dict, n: int, at: int = 0) -> list:
        """The ask of the INFO that shows the button `n`."""
        step = {
            "op": "ask", "topic": topic["id"], "info": str(info["id"]),
            "speaker": row["base_id"], "cell": cell, "player_cell": player_cell, "shows_choice": True,
            "why": f"the filter picks INFO {info['id']} of the topic {topic['id']} for {row['base_id']} at the "
                   f"index the route stands at: its result script shows the button {n}",
        }
        moved = journal_moves.get(str(info["id"]))
        if moved:
            # GetJournalIndex keeps the highest entry of the topic (mwinterp.add_journal_entry): an INFO that
            # writes a lower index than the journal already holds leaves the journal where it is. The ask of a
            # shower that shows a button cannot expect the journal to go down (MV_ThiefTrader: INFO
            # 3025081672668520201 writes 10 while the route already stands at 15).
            step["expect"] = max(int(at), int(moved))
        return [step]

    def _filter_pick(self, topic: dict, row: dict, key: str, so_far: list, choice: int = -1):
        """Filter::search over the topic with the state the route stands at: the first INFO that passes.

        `choice` is the button the player has just clicked (Filter::setChoice): a chain of clicks has to check
        the answer the choice opens, not the first INFO of the topic.
        """
        speaker = self._filter_speaker(row, so_far)
        player = self._filter_player(key, so_far, self.cells.player_cell(row))
        state = self._filter_state(speaker, so_far, choice)
        picked, _ = dialogue.list_infos(topic, speaker, player, state, search_all=False, strict=True)
        return picked[0] if picked else None

    def _greeting_block(self, row: dict, key: str, so_far: list, expect: int = 0) -> list | str:
        """The seeds that stop the greeting the game plays when the conversation opens, or why the route cannot.

        DialogueManager::startDialogue plays the first greeting that passes, runs its result script, and a
        `goodbye` in that script ends the conversation: the player never gets to ask the topic of the route. The
        simulator replays that greeting, so a route whose opening greeting says goodbye is only playable when the
        greeting stops passing - the same way `_blockers_for` turns an earlier INFO of a topic off.
        """
        info = self._greeting_pick(row, key, so_far)
        if info is None or "goodbye" not in (info.get("result_script") or "").lower():
            return []
        script = (info.get("result_script") or "").lower()
        moved = int(info.get("journal_index") or 0)
        match = re.search(r'journal\s*,\s*"' + re.escape(key) + r'"\s*,\s*(\d+)', script)
        if match:
            moved = int(match.group(1))
        if expect and moved == expect:
            # The greeting is the advancer of this step itself: startDialogue runs its result script, which
            # moves the journal to the index the route expects, and only then says goodbye. The conversation
            # ends, but the index is reached, so the route is playable.
            return []
        topic = self.infos[str(info["id"])][0]
        def greeting_pick(made: list):
            # The greeting is played with the state the route has already built plus the blocker seeds of this
            # round: DialogueManager::startDialogue reads the world as it stands when the conversation opens.
            again_speaker = self._filter_speaker(row, so_far + made)
            again_player = self._filter_player(key, so_far + made, self.cells.player_cell(row))
            again_state = self._filter_state(again_speaker, so_far + made)
            hit, _ = dialogue.greetings(self.store, again_speaker, again_player, again_state,
                                        search_all=False, strict=True)
            return hit[0][1] if hit else None
        seeds = self._blockers_for(topic, row, key, info, so_far,
                                   pick=greeting_pick, expect=expect,
                                   accept=lambda picked: "goodbye" not in
                                                         (picked.get("result_script") or "").lower())
        blocked = [one for one in seeds if one["op"] == "unroutable"]
        if blocked:
            return blocked[0]["why"]
        if not seeds:
            return (f"greeting_{info['id']}_says_goodbye: opening the conversation with {row['base_id']} plays "
                    f"INFO {info['id']} of the greeting topic {topic['id']} (Filter::search), whose result script "
                    f"says goodbye and ends the dialogue, and no condition of that INFO can be turned")
        return self._new_seeds(seeds, so_far)

    def _greeting_pick(self, row: dict, key: str, so_far: list):
        """The INFO DialogueManager::startDialogue plays for the actor the route stands at, or None."""
        speaker = self._filter_speaker(row, so_far)
        player = self._filter_player(key, so_far, self.cells.player_cell(row))
        state = self._filter_state(speaker, so_far)
        found, _ = dialogue.greetings(self.store, speaker, player, state, search_all=False, strict=True)
        return found[0][1] if found else None

    @staticmethod
    def _new_seeds(seeds: list, so_far: list) -> list:
        """The seeds the route has not made yet (the same seed twice is one seed)."""
        def mark(step: dict) -> tuple:
            return tuple(sorted((k, str(v).lower()) for k, v in step.items() if k != "why"))
        made = {mark(step) for step in so_far if step["op"] == "seed"}
        out = []
        for seed in seeds:
            if mark(seed) not in made:
                made.add(mark(seed))
                out.append(seed)
        return out

    BLOCKER_ROUNDS = 12

    def _blockers_for(self, topic: dict, row: dict, key: str, info: dict, so_far: list,
                      pick=None, accept=None, expect: int = 0) -> list:
        """The seeds that make the INFO the filter would answer first fail, so the route's INFO is the answer.

        Filter::search takes the first INFO of the topic that passes. When an earlier INFO of the same topic also
        passes, the route cannot keep its own INFO: the player gets the other answer and the index never moves.
        The route then puts the state where that earlier INFO stops passing - the journal index its condition
        rejects, the faction the player has joined, the global or the local it reads. A condition the route cannot
        turn (a death, an item the player must not carry) is left alone: that route is not playable.

        Turning one INFO is not enough when several earlier INFOs of the topic pass at once: after the first is
        turned off, the filter answers the next one. The route repeats pick - seed - pick until the route's INFO
        is the pick, until a picked INFO has no condition the route can turn, or until BLOCKER_ROUNDS rounds, and
        returns the seeds of every round (the player who did the earlier token quests first, in the game).
        """
        def answered(made: list):
            return pick(made) if pick else self._filter_pick(topic, row, key, so_far + made)

        def is_the_route(one) -> bool:
            return one is not None and (accept(one) if accept else str(one["id"]) == str(info["id"]))

        picked = answered([])
        seeds: list = []
        stuck: list = []
        for _ in range(self.BLOCKER_ROUNDS):
            if picked is None:
                return stuck[:1]
            if is_the_route(picked):
                return self._new_seeds(seeds, so_far)
            for candidate in self._blocker_seeds(topic, row, key, info, picked, so_far + seeds):
                if candidate["op"] == "unroutable":
                    # The picked INFO answers with the value the world already has and the route has no way to
                    # change it (a global an item script writes from OnPCEquip): this round has no seed.
                    stuck.append(candidate)
                    continue
                trial = answered(seeds + [candidate])
                # A seed that answers nothing at all also kills the route's own INFO: it is not a route.
                # A seed that changes nothing keeps the same pick: it is not a seed.
                if trial is None or str(trial["id"]) == str(picked["id"]):
                    continue
                if is_the_route(trial):
                    return self._new_seeds(seeds + [candidate], so_far)
                seeds.append(candidate)
                picked = trial
        # Every condition of the picked INFO has been tried and it still answers before the route's INFO.
        # The estimate of the state is not the world: the shadow may answer first in the estimate and not in the
        # conversation the simulator replays (IC27_Oracle: the game plays INFO 55971413168782832 of the topic
        # Greeting 5). So the planner does not pre-empt the simulator here: it keeps the route and records the
        # shadow. `build` turns it into the reason only when the simulation of this route really fails on that
        # same INFO with filter_picked_another_info.
        if stuck:
            return stuck[:1]
        if any(condition["function"] == "Function_Choice" for condition in info["conditions"]):
            # The route's INFO answers a click: it cannot be the pick of the topic while no choice is open, so
            # the shadow is judged by the ask that shows the buttons, not here.
            return []
        if expect and self._info_journal_expect(key, picked, 0) == expect:
            # The shadow moves the journal to the index the step expects: the game answers the other INFO and
            # the route still reaches its index, so the route is playable and the simulator confirms it.
            return []
        if str(picked["id"]) == str(info["id"]):
            # The picked INFO is the route's own INFO (the greeting that says goodbye is judged by
            # `_greeting_block`, which names it itself): there is no shadow here.
            return []
        # The estimate of the state is not the world: the journal of the quest here is the highest index the
        # steps so far name, not the index the route really stands at. When the route's own INFO does not even
        # pass in that estimate, the shadow is not a fact of the route but of the estimate, and the simulator
        # (which replays the route with the real journal) decides.
        speaker = self._filter_speaker(row, so_far)
        player = self._filter_player(key, so_far, self.cells.player_cell(row))
        state = self._filter_state(speaker, so_far)
        if not dialogue.test_conditions(info, speaker, player, state, strict=True)[0]:
            return []
        script = (picked.get("result_script") or "").lower()
        extra = " and its result script says goodbye, ending the conversation" if "goodbye" in script else ""
        return [{"op": "shadow", "what": "shadow_info", "id": str(picked["id"]),
                "why": f"INFO {picked['id']} of the topic {topic['id']} answers first under every state the "
                       f"route can seed{extra}: no condition of it can be turned off, so INFO {info['id']} of "
                       f"the same topic is never the pick"}]

    def _blocker_seeds(self, topic: dict, row: dict, key: str, info: dict, picked: dict, so_far: list) -> list:
        """One seed per condition of the picked INFO that the route can turn, in the order of the conditions.

        Filter::testDisposition is a condition too: an INFO whose DATA disposition is above the route INFO's only
        answers when the actor's derived disposition reaches it, so a disposition seed on the speaker below it
        turns that INFO off while the route's INFO still passes.
        """
        seeds = []
        for condition in picked["conditions"]:
            function = condition["function"]
            name = condition["name"] or ""
            compare = condition["compare"]
            value = condition["value"]
            if function == "Function_Journal" and name.lower() != key:
                wanted = int(value or 0)
                if compare in ("<", ">"):
                    index = wanted
                elif compare == ">=":
                    index = max(0, wanted - 1)
                elif compare == "==":
                    index = wanted + 1
                else:
                    continue
                if index > 0:
                    seeds.append({"op": "seed", "what": "journal", "id": name, "index": index,
                                  "why": f"INFO {picked['id']} asks {function} {compare} {name}: the route puts "
                                         f"{name} at {index} so this INFO does not answer before INFO {info['id']}"})
            elif function == "Function_SameFaction" and compare == "==" and int(value or 0) == 0:
                seed = self._rank_seed(row["base_id"], 0, so_far + seeds,
                                       f"INFO {picked['id']} asks the player not to be of the speaker's faction: "
                                       f"the route makes the player a member of it",
                                       cond=dict(condition, info_id=picked["id"], value=value), want=False)
                if seed:
                    seeds.append(seed)
            elif function == "Function_Global":
                block = self._equip_global_block(name, compare, value, want=False)
                if block:
                    seeds.append(block)
                    continue
                state = self._filter_state(self._filter_speaker(row, so_far), so_far)
                if state.globals is not None:
                    for candidate in (int(value or 0) + 1, max(0, int(value or 0) - 1), 0, 1):
                        if not dialogue.select_compare(compare, candidate, value):
                            seeds.append({"op": "seed", "what": "global", "id": name, "value": candidate,
                                          "why": f"INFO {picked['id']} asks {function} {compare} {name}: the route "
                                                 f"sets it to {candidate} so this INFO does not answer before "
                                                 f"INFO {info['id']}"})
                            break
            elif function == "Function_FactionRankDiff":
                # filter.cpp 398-408 Function_FactionRankDiff: the player's rank in the primary faction of the
                # actor minus the actor's own rank in it (0 when the actor has no faction). The Imperial Legion
                # greeting "You're out of uniform. Talk to me when you're serious." (INFO 2350315055279237208)
                # asks Function_FactionRankDiff <= 1 and Function_Global WearingLegionUni == 0; the equip global
                # cannot be turned (portion 16), so the rank is the only seed the route has.
                speaker = self._filter_speaker(row, so_far)
                faction = (speaker.faction or "").lower()
                if not faction:
                    # filter.cpp returns 0 for an actor with no faction: the value is fixed, no seed changes it.
                    continue
                rank = None
                for candidate in range(0, 10):   # 0..9, 9 is the top rank of a faction (loadnpc.cpp)
                    if not dialogue.select_compare(compare, candidate - int(speaker.rank or 0), value):
                        rank = candidate
                        break
                if rank is None:
                    # Every rank of the faction answers the compare: the route cannot turn this condition.
                    continue
                # The rank must not break the INFO of the route itself: Filter::testPlayer (pc_faction / pc_rank)
                # and Function_RankLow / Function_RankHigh of that INFO can ask a rank of their own. A seed that
                # kills the route's own INFO is not a route, so the planner does not make one and the greeting
                # stays a blocker.
                if rank is not None:
                    for cond in info["conditions"]:
                        if cond["function"] in ("Function_RankLow", "Function_RankHigh"):
                            if not dialogue.select_compare(cond["compare"], rank, cond["value"]):
                                rank = None
                                break
                if rank is not None:
                    made_player = self._filter_player(key, so_far + [{"op": "seed", "what": "faction_rank",
                                                                      "id": faction, "value": rank}],
                                                     self.cells.player_cell(row))
                    if not dialogue.test_player(info, made_player, speaker):
                        rank = None
                if rank is None:
                    continue
                seed = self._rank_seed(faction, rank, so_far + seeds,
                                       f"INFO {picked['id']} asks {function} {compare} {value}: {row['base_id']} is "
                                       f"rank {speaker.rank} of {faction}, so the route takes the player to rank "
                                       f"{rank} of {faction} (the smallest rank that makes the compare false, "
                                       f"capped at the top rank 9) and this INFO does not answer before "
                                       f"INFO {info['id']}",
                                       cond=dict(condition, info_id=picked["id"], value=value), want=False,
                                       speaker_rank=int(speaker.rank or 0))
                if seed:
                    seeds.append(seed)
                continue
            elif function in ("Function_Local", "Function_NotLocal") and name:
                # filter.cpp testFunctionLocal: a local only answers for an actor whose script declares the name.
                # A blocker seed on a scriptless actor, or on a name its script does not declare, changes nothing
                # in the game, so the route does not make one.
                if name.lower() in self._declared_locals(row["base_id"]):
                    for candidate in (int(value or 0) + 1, max(0, int(value or 0) - 1), 0, 1):
                        answered = dialogue.select_compare(compare, candidate, value)
                        if not (answered if function == "Function_Local" else not answered):
                            seeds.append({"op": "seed", "what": "local", "id": name, "value": candidate,
                                          "ref": row["base_id"],
                                          "why": f"INFO {picked['id']} asks {function} {compare} {name}: the route "
                                                f"sets {name} to {candidate} on {row['base_id']} so this INFO does "
                                                "not answer"})
                            break
        if int(picked.get("disposition") or 0) > int(info.get("disposition") or 0) and (row.get("base_id") or "").lower() in self.npcs:
            # Filter::testDisposition: the INFO needs the actor's disposition >= its DATA disposition. The value
            # just below the shadow's, and not below the route INFO's, turns the shadow off and keeps the route.
            below = int(picked.get("disposition") or 0) - 1
            keep = int(info.get("disposition") or 0)
            if below >= keep:
                seeds.append({"op": "seed", "what": "disposition", "id": row["base_id"], "value": below,
                              "why": f"INFO {picked['id']} of the topic {topic['id']} needs a disposition of "
                                     f"{picked['disposition']} on {row['base_id']}: the route sets it to {below} "
                                     f"so this INFO does not answer before INFO {info['id']}"})
        return seeds

    def _filter_speaker(self, row: dict, so_far: list) -> dialogue.Speaker:
        """The actor of the reference the route stands at, with the disposition the seeds gave it."""
        base = (row["base_id"] or "").lower()
        brief = self.npcs.get(base, {"id": row["base_id"]})
        disposition = None
        for step in so_far:
            if step["op"] == "seed" and step["what"] == "disposition" and (step.get("id") or "").lower() == base:
                disposition = int(step.get("value") or 0)
        speaker = dialogue.Speaker.from_npc(brief, cell=self.cells.cell_key(row), disposition=disposition)
        speaker.level = brief.get("level", 1)
        return speaker

    def _faction_of(self, who: str) -> str:
        """The faction a faction_rank seed names: the faction of a person, or the faction id itself.

        Same resolution as _filter_player and Simulator.apply: a seed naming a person (stacey) is a rank in
        that NPC's faction (Thieves Guild), a seed naming a faction is a rank in it.
        """
        who = (who or "").lower()
        return (self.npcs.get(who, {}).get("faction") or "").lower() or who

    def _rank_held(self, faction: str, steps: list) -> int:
        """The highest rank the route has already set for this faction, -1 when it has set none."""
        held = -1
        for step in steps:
            if step["op"] == "seed" and step["what"] == "faction_rank" and self._faction_of(step.get("id")) == faction:
                held = max(held, int(step.get("value") or 0))
        return held

    @staticmethod
    def _rank_condition_holds(cond: dict, rank: int, speaker_rank: int = 0) -> bool:
        """Does this rank condition of an INFO hold when the player holds `rank` in the faction?"""
        function, compare, value = cond["function"], cond["compare"], cond["value"]
        if function in ("Function_RankLow", "Function_RankHigh"):
            return dialogue.select_compare(compare, rank, value)
        if function == "Function_FactionRankDiff":
            # filter.cpp 398-408: the player's rank in the speaker's primary faction minus the speaker's rank.
            return dialogue.select_compare(compare, rank - int(speaker_rank or 0), value)
        if function == "Function_SameFaction":
            # filter.cpp 492-503: true when the player is of the speaker's faction (any rank, 0 included).
            return dialogue.select_compare(compare, 1 if rank >= 0 else 0, value)
        return True

    def _rank_seed(self, who: str, value: int, steps: list, why: str, cond: dict | None = None,
                   want: bool = True, speaker_rank: int = 0) -> dict | None:
        """A faction_rank seed, or None when the route already sets a higher rank for that faction.

        MwQuestRun.cpp ApplySeed sets the rank exactly (State->SetPlayerFactionRank, read only), so a seed of
        a lower rank than an earlier seed of the same route takes the player back down in the game while the
        Simulator and _filter_player keep the higher one. The route never lowers a rank it already set: the
        higher rank already satisfies a membership or a minimum-rank need, so the lowering seed is not emitted.
        When the INFO this seed comes from needs a rank lower than the one the route holds (a RankLow /
        RankHigh compare that the higher rank fails), the step is not routable: the planner says so instead of
        silently keeping the higher rank.
        """
        faction = self._faction_of(who)
        held = self._rank_held(faction, steps)
        if not faction or held < 0 or int(value or 0) >= held:
            return {"op": "seed", "what": "faction_rank", "id": who, "value": value, "why": why}
        if cond is not None and self._rank_condition_holds(cond, held, speaker_rank) != want:
            return {"op": "unroutable", "what": "faction_rank", "id": who,
                    "why": f"INFO {cond.get('info_id') or ''} asks {cond['function']} {cond['compare']} "
                           f"{cond['value']} of {faction} and the route already sets rank {held} of {faction}: "
                           f"the seed would take the player down to {value} (MwQuestRun.cpp ApplySeed sets the "
                           f"rank exactly) and the higher rank does not answer the condition"}
        return None

    def _filter_player(self, key: str, so_far: list, cell: str) -> dialogue.Player:
        """The player at this point of the route: the start state plus every seed and journal move so far."""
        journal = {str(one["quest"]).lower(): int(one["index"]) for one in (self.start.get("journal") or [])}
        journal[key] = max([int(step["expect"]) for step in so_far if "expect" in step] + [0])
        race, female = dialogue.FIRST_SCENE_RACE, False   # the player before the same_race / same_gender seeds
        items: dict = {}
        for one in self.start.get("items") or []:
            items[str(one["id"]).lower()] = items.get(str(one["id"]).lower(), 0) + int(one.get("count") or 1)
        ranks, deaths = {}, {}
        level, reputation, crime = 1, 0, 0
        for step in so_far:
            if step["op"] != "seed":
                continue
            what = step["what"]
            name = (step.get("id") or "").lower()
            if what == "item":
                items[name] = items.get(name, 0) + int(step.get("count") or 1)
            elif what == "journal":
                journal[name] = int(step.get("index") or 0)
            elif what == "faction_rank":
                # MwQuestRun.cpp ApplySeed: the seed names the speaker, and Function_RankLow / Filter::testPlayer
                # ask for a rank in the faction of that person (stacey -> Thieves Guild), not in the person.
                faction = (self.npcs.get(name, {}).get("faction") or "").lower() or name
                ranks[faction] = max(ranks.get(faction, -1), int(step.get("value") or 0))
            elif what == "death":
                deaths[name] = int(step.get("count") or 0)
            elif what == "level":
                level = int(step.get("value") or 1)
            elif what == "pc_reputation":
                reputation = int(step.get("value") or 0)
            elif what == "crime_level":
                crime = int(step.get("value") or 0)
            elif what == "same_gender":
                # MwQuestRun.cpp ApplySeed 522-536 sets Runner.bFemale to the sex of the seeded NPC, so the
                # estimate of the conversation must carry that too: a later Function_SameGender of the same
                # conversation is tested against the player the seeds have built (HH_DisguisedArmor: the ask of
                # INFO 8038280651571829605 after the seed same_gender nileno dorvayn).
                female = bool(self.npcs.get(name, {}).get("female"))
            elif what == "same_race":
                race = self.npcs.get(name, {}).get("race") or race
        return dialogue.Player(race=race, class_name="", female=female, cell=cell,  # ApplySeed's same_race/same_gender
                               level=level, faction_ranks=ranks, journal=journal, items=items, deaths=deaths,
                               reputation=reputation, crime_level=crime)

    def world_globals(self) -> dict:
        """The GLOB table of the world the route starts in: the record value, except for the equip globals.

        `mwinterp.fill_globals` is the one conversion the game makes at load (a short GLOB holds the FLTV bytes
        read as a float, cast to int once), so the planner and the Simulator start from the same number. On top
        of it, a global an item script writes from OnPCEquip already has the value that script writes while the
        item is not worn: TGglove is 0 in the running game, not INT_MIN, because gloveScript runs every frame.
        """
        filled = mwinterp.fill_globals(self.globals_raw)
        for name, one in self.equip_globals.items():
            if name in filled:
                filled[name] = dict(filled[name], value=one["value"])
        return filled

    def _equip_global_block(self, name: str, compare: str, value, want: bool) -> dict | None:
        """Why a Function_Global condition on an equip global cannot be made to answer `want`, or None.

        The runner can seed a global (MwQuestRun.cpp ApplySeed), but it cannot put an item on the player, so the
        only value a route can give such a global is the one its script writes when the item is not worn. When
        the INFO needs the other one, the route is not playable.
        """
        one = self.equip_globals.get((name or "").lower())
        if one is None:
            return None
        if dialogue.select_compare(compare, float(one["value"]), value) == want:
            return None
        items = ", ".join(one["items"]) or "the item that carries that script"
        return {"op": "unroutable", "what": "global", "id": name,
                "why": f"{one['id']} is written by {one['script']} from OnPCEquip: the player must wear "
                       f"{items}, the runner cannot equip"}

    def _filter_state(self, speaker: dialogue.Speaker, so_far: list, choice: int = -1) -> dialogue.State:
        """The state of the conversation at this point: no choice yet, the locals of the speaker's script.

        filter.cpp testFunctionLocal answers the local conditions for every actor: an actor with no script has no
        locals (Local false, NotLocal true), and a script that does not declare the name is false as well. The SCPT
        table of the planner holds every script of the file, so the locals are always known here: a scriptless
        speaker gets an empty set, never None.
        """
        record = self.scripts.get((speaker.script or "").lower()) or {}
        local_types = {str(name).lower(): "short" for name in record.get("locals", [])}
        locals_ = {}
        talked = False
        for step in so_far:
            if step["op"] != "seed":
                continue
            if step["what"] == "local" and (step.get("ref") or "").lower() == speaker.rec_id.lower():
                locals_[str(step["id"]).lower()] = step.get("value")
            elif step["what"] == "talked_to_pc":
                talked = bool(int(step.get("value") or 0))
        globals_ = {name: one["value"] for name, one in self.world_globals().items()}
        globals_.update({str(one["id"]).lower(): one.get("value") for one in (self.start.get("globals") or [])})
        for step in so_far:
            if step["op"] == "seed" and step["what"] == "global":
                globals_[str(step["id"]).lower()] = step.get("value")
        return dialogue.State(choice=choice, talked_to_pc=talked, exterior=True, weather=0,
                              globals=globals_, local_types=local_types, locals=locals_)

    def _script_events(self, script: str) -> list:
        """The event-like names a SCPT script reads (the context its own ifs show)."""
        record = self.scripts.get((script or "").lower())
        if not record:
            return []
        parsed = parse_script_source(record["text"], name=script, context=self.context, end=True,
                                     locals_=record.get("locals"))
        if parsed.errors:
            return []
        return qs.script_context(parsed)["events"]

    # -- the locals of the actor the route stands at

    def _advancer_actor(self, adv: dict) -> str:
        """The reference the route stands at for one advancer: the speaker of its INFO, or its object."""
        if adv["kind"] != "info":
            return ""
        one = self.infos.get(str(adv["where"].get("info")))
        if one is None:
            return ""
        row, _ = self._speaker_row(one[1], (adv["where"].get("speaker") or "").strip())
        return row["base_id"] if row else ""

    def _declared_locals(self, base_id: str) -> set:
        """The names the script of an actor declares (ScriptManager::getLocals over the SCPT source).

        An empty set is the honest answer for an actor with no script and for a script that declares no local:
        filter.cpp testFunctionLocal returns false for both, so a Local condition on such an actor can never be
        made true and a NotLocal one is already true without any seed.
        """
        script = (self.npcs.get((base_id or "").lower(), {}).get("script") or "").lower()
        record = self.scripts.get(script) or {}
        return {str(name).lower() for name in record.get("locals", [])}

    def _local_seed(self, actor: str, name: str, value, compare: str, function: str, why: str,
                   so_far: list) -> dict | None:
        """The seed of one Function_Local / Function_NotLocal condition, or why the route cannot have one.

        filter.cpp testFunctionLocal reads the RefData locals of the actor the dialogue is open with, so the
        reference of the seed is the actor the route stands at (the last goto), not the speaker field of the
        INFO. No seed when the condition already answers the way the INFO needs: a scriptless actor, a name its
        script does not declare, or the value the route has already given. When a Local condition can never be
        made true for that actor, the route is not routable: seeding a name the script does not declare does
        nothing in the game.
        """
        if not name or not actor:
            return {"op": "unroutable", "what": "local", "id": name, "ref": actor,
                    "why": f"local_without_an_actor: {why} needs a reference to carry the local {name or '?'}"}
        declared = name.lower() in self._declared_locals(actor)
        current = 0
        for step in so_far:
            if (step["op"] == "seed" and step["what"] == "local"
                    and (step.get("ref") or "").lower() == actor.lower()):
                current = int(step.get("value") or 0)
        # Local wants the compare of the local to be true, NotLocal wants it false (filter.cpp: NotLocal is
        # !testFunctionLocal, and testFunctionLocal is false with no script or no declaration of the name).
        want = function == "Function_Local"
        holds = dialogue.select_compare(compare, current, value) if declared else False
        if holds == want:
            return None
        if not declared:
            return {"op": "unroutable", "what": "local", "id": name, "ref": actor,
                    "why": f"local_not_declared_for_{actor}: {why} but the actor {actor} has no script declaring "
                           f"{name}, so the filter can never answer {function} the way the INFO needs"}
        return {"op": "seed", "what": "local", "id": name, "value": _local_value(compare, value, want),
                "ref": actor, "why": f"{why}: the route sets {name} to {_local_value(compare, value, want)} on "
                                     f"{actor}, whose script declares it"}

    # -- the seeds

    def _unroutable_seed(self, key: str, adv: dict) -> dict | None:
        """The first condition of this advancer the runner cannot make true, or None if all of them can.

        A candidate whose seeds contain an `unroutable` row is never played by the game, so it is not a
        candidate: the shower, the chain of clicks and the ladder of one index try the next one instead.
        """
        for row in self._seed_rows(key, adv, self._advancer_actor(adv)):
            if row["op"] == "unroutable":
                return row
        return None

    def _seed_rows(self, key: str, adv: dict, actor: str = "", so_far: list | None = None) -> list:
        """What the step needs and the route does not produce: from the conditions of the advancer."""
        rows = []
        if adv["kind"] != "info":
            return rows
        one = self.infos.get(str(adv["where"].get("info")))
        if one is None:
            return rows
        _topic, info = one
        return self._info_seed_rows(key, info, (adv["where"].get("speaker") or "").strip(),
                                    actor or (adv["where"].get("speaker") or "").strip(), so_far or [])

    def _info_seed_rows(self, key: str, info: dict, speaker: str, actor: str = "",
                        so_far: list | None = None) -> list:
        """The seeds of the conditions of one INFO said by this speaker, standing at `actor`."""
        rows = []
        for condition in info["conditions"]:
            function = condition["function"]
            name = condition["name"] or ""
            value = condition["value"]
            compare = condition["compare"]
            if function == "Function_Journal" and name.lower() == key:
                continue
            if function == "Function_Choice":
                continue
            why = f"INFO {info['id']} asks {function} {compare} {name or value}"
            if function == "Function_Item":
                need = _count_needed(compare, value)
                if need > 0:
                    rows.append({"op": "seed", "what": "item", "id": name, "count": need, "why": why})
            elif function == "Function_Journal":
                need = _count_needed(compare, value)
                if compare in (">", ">=", "==", "!=") and need > 0:
                    rows.append({"op": "seed", "what": "journal", "id": name, "index": need, "why": why})
            elif function == "Function_Global":
                block = self._equip_global_block(name, compare, value, want=True)
                if block:
                    rows.append(block)
                else:
                    rows.append({"op": "seed", "what": "global", "id": name,
                                 "value": _compare_value(compare, value), "why": why})
            elif function in ("Function_Local", "Function_NotLocal"):
                seed = self._local_seed(actor or speaker, name, value, compare, function, why, so_far or [])
                if seed:
                    rows.append(seed)
            elif function == "Function_Dead":
                rows.append({"op": "seed", "what": "death", "id": name, "count": _count_needed(compare, value),
                             "why": why})
            elif function == "Function_PcLevel":
                # NpcStats::mLevel is never below 1 in the game, so the seed is clamped at 1.
                rows.append({"op": "seed", "what": "level",
                            "value": _compare_value(compare, value, floor=1), "why": why})
            elif function == "Function_Level":
                rows.append({"op": "seed", "what": "speaker_level", "id": speaker,
                            "value": _compare_value(compare, value, floor=1), "why": why})
            elif function == "Function_Reputation":
                rows.append({"op": "seed", "what": "speaker_reputation", "id": speaker,
                            "value": _compare_value(compare, value), "why": why})
            elif function == "Function_RankRequirement":
                # Filter::testRankRequirement (filter.cpp 360-380 and 576-603) computes the rank the player needs
                # for the NEXT rank of the speaker's faction from his skills, his attributes and his faction
                # reputation. Neither dialogue.py nor unreal/Source/MorrowindUE/Private/Data/MwDialogue.cpp has
                # that computation, and MwQuestRun.cpp ApplySeed has no seed for it, so an INFO carrying this
                # condition never answers in the game either: the route is not routable, not seeded.
                rows.append({"op": "unroutable", "what": "rank_requirement", "id": speaker,
                             "why": f"INFO {info['id']} asks {function} {compare} {value}: "
                                    f"Function_RankRequirement is not answered by dialogue.py and "
                                    f"MwDialogue.cpp (filter.cpp 360-380, 576-603: it is computed from the "
                                    f"player's skills, attributes and faction reputation for the next rank), "
                                    f"so no INFO with it ever passes"})
            elif function in ("Function_RankLow", "Function_RankHigh"):
                seed = self._rank_seed(speaker, value, so_far + rows, why,
                                       cond=dict(condition, info_id=info["id"], value=value), want=True)
                if seed:
                    rows.append(seed)
            elif function == "Function_TalkedToPc":
                rows.append({"op": "seed", "what": "talked_to_pc", "value": value, "why": why})
            elif function == "Function_PcCrimeLevel":
                rows.append({"op": "seed", "what": "crime_level", "value": value, "why": why})
            elif function == "Function_PCReputation":
                rows.append({"op": "seed", "what": "pc_reputation", "value": value, "why": why})
            elif function in ("Function_SameRace", "Function_SameGender", "Function_SameFaction"):
                # filter.cpp:492-503: these three functions return a bool - true when the player is of the
                # speaker's gender / race / faction. The names the C++ runner of portion 2 knows are
                # same_race, same_gender, same_faction (MwQuestRun.cpp ApplySeed); `samerace` was not one of
                # them, so the game refused the seed.
                what = {"Function_SameRace": "same_race", "Function_SameGender": "same_gender",
                        "Function_SameFaction": "same_faction"}[function]
                axis = {"same_race": "race", "same_gender": "gender", "same_faction": "faction"}[what]
                if not speaker:
                    rows.append({"op": "unroutable", "what": what, "id": "",
                                 "why": f"INFO {info['id']} asks {function} {compare} {value} but names no "
                                        f"speaker: ApplySeed needs the person the player must match"})
                elif dialogue.select_compare(compare, 1, value):
                    # The condition is satisfied when the player is the same as the speaker: ApplySeed sets the
                    # player's race / sex / faction to the speaker's, which is exactly what the INFO asks.
                    rows.append({"op": "seed", "what": what, "id": speaker, "value": 1, "why": why})
                elif function == "Function_SameGender" and not self.npcs.get(speaker.lower(), {}).get("female"):
                    # The player of the C++ run is male: MwQuestRun.cpp line 728 sets Runner.bFemale = false at
                    # the start of the run and the only seed that changes it is same_gender (ApplySeed 522-536).
                    # So Function_SameGender == 0 (filter.cpp: the function is true when the player is of the
                    # speaker's sex) already holds when the speaker is female: no seed, the INFO answers as it
                    # is - the same answer dialogue.py gives with dialogue.Player(female=False).
                    rows.append({"op": "unroutable", "what": what, "id": speaker,
                                 "why": f"INFO {info['id']} asks {function} {compare} {value}: filter.cpp makes "
                                        f"it true only when the player is NOT of the {axis} of {speaker}, and "
                                        f"MwQuestRun.cpp ApplySeed can only set the player to the {axis} of the "
                                        f"seeded person"})
                elif function == "Function_SameGender":
                    # The speaker is female and the runner's player is male: Function_SameGender is 0, so the
                    # condition == 0 is already true in the game and in dialogue.py (Player.female False).
                    continue
                else:
                    # The condition is satisfied only when the player differs from the speaker in that axis.
                    # ApplySeed can only make the player match the person the seed names; it has no way to say
                    # 'different', so the route is not routable rather than seeded with the opposite.
                    rows.append({"op": "unroutable", "what": what, "id": speaker,
                                 "why": f"INFO {info['id']} asks {function} {compare} {value}: filter.cpp makes "
                                        f"it true only when the player is NOT of the {axis} of {speaker}, and "
                                        f"MwQuestRun.cpp ApplySeed can only set the player to the {axis} of the "
                                        f"seeded person"})
            elif function in ("Function_NotId", "Function_NotFaction", "Function_NotClass", "Function_NotRace",
                              "Function_NotCell"):
                rows.append({"op": "seed", "what": function[len("Function_"):].lower(), "id": name,
                             "value": value, "why": why})
            elif function == "Function_Weather":
                rows.append({"op": "seed", "what": "weather", "value": value, "why": why})
            elif function in ("Function_PcAttribute", "Function_PcSkill"):
                # filter.cpp testPcSkill / testPcAttribute read the player's own stats with selectCompare. The C++
                # runner has no seed for them (MwQuestRun.cpp ApplySeed), and the player it tests has every skill
                # and attribute at 0: MwDialogue.cpp reads Player.Skills.FindRef / Player.Attributes.FindRef and
                # nothing in unreal/Source fills those maps, and the Simulator's dialogue.Player() is empty too.
                # So the condition is tested at 0 with the same select_compare: true at 0 needs no seed and the
                # INFO plays in the game, false at 0 is a route the runner cannot play.
                stat = function[len("Function_"):].lower()
                if dialogue.select_compare(compare, 0, value):
                    continue
                rows.append({"op": "unroutable", "what": stat, "id": name,
                             "why": f"INFO {info['id']} asks {function} {compare} {value}: the runner's player "
                                    f"has {stat} 0 and MwQuestRun.cpp ApplySeed has no seed for the player's "
                                    f"{stat}"})
            elif function == "Function_PcGender":
                # filter.cpp 335-337: SelectWrapper::Function_PcGender returns 0 when the player is male and 1
                # when she is female, compared with selectCompare. The C++ runner's player is male:
                # MwQuestRun.cpp line 728 sets Runner.bFemale = false at the start of the run and the only seed
                # that changes it is same_gender (ApplySeed line 522-536), which sets it to the sex of the
                # seeded person. So a condition the male player does not satisfy has no seed: the route is not
                # routable rather than seeded.
                if dialogue.select_compare(compare, 0, value):
                    continue
                rows.append({"op": "unroutable", "what": "pcgender", "id": "",
                             "why": f"INFO {info['id']} asks {function} {compare} {value}: the runner's player "
                                    f"is male and MwQuestRun.cpp ApplySeed has no seed for the player's gender"})
            else:
                # No rule here: MwQuestRun.cpp ApplySeed has no seed for this function, so a route that needs it
                # can never play. Naming the function is the reason; a seed the runner does not know is not a
                # route (the game refuses it - MV_VictimRomance step 16 at 385b951).
                rows.append({"op": "unroutable", "what": function[len("Function_"):].lower(), "id": name,
                             "why": f"INFO {info['id']} asks {function} {compare} {name or value}: "
                                    f"MwQuestRun.cpp ApplySeed has no seed for {function}"})
        if int(info.get("disposition") or 0) > 0:
            who = speaker or actor
            if not who:
                rows.append({"op": "unroutable", "what": "disposition", "id": "",
                            "why": f"INFO {info['id']} needs a disposition of {info['disposition']} "
                                   f"(Filter::testDisposition) but no actor is named: neither the INFO has a "
                                   "speaker nor the route stands at a reference"})
            else:
                rows.append({"op": "seed", "what": "disposition", "id": who,
                            "value": int(info["disposition"]),
                            "why": f"INFO {info['id']} needs a disposition of {info['disposition']} "
                                   f"(Filter::testDisposition) on {who}"})
        # Filter::testPlayer: the faction and the rank the INFO asks the player to hold. A PC faction with no
        # rank (-1) still asks the player to be a member of it.
        rank = int(info.get("pc_rank") if info.get("pc_rank") is not None else -1)
        faction = info.get("pc_faction") or (speaker if rank >= 0 else "")
        if faction and (rank >= 0 or info.get("pc_faction")):
            # Filter::testPlayer asks for a member of the faction with at least pc_rank: a rank the route
            # already holds is enough, and a seed of a lower rank would take the player down in the game.
            seed = self._rank_seed(faction, max(rank, 0), so_far + rows,
                                   f"INFO {info['id']} asks the player to be rank {rank} of {faction} "
                                   f"(Filter::testPlayer)",
                                   cond={"function": "Function_RankHigh", "compare": ">=",
                                         "value": rank, "info_id": info["id"]}, want=True)
            if seed:
                rows.append(seed)
        # The cell of an INFO is not a seed: Filter::testPlayer reads the cell of the player, and in a
        # conversation the player stands in the cell of the actor (DialogueManager::startDialogue sets it to
        # the cell of the actor). The reference the route stands at is chosen so that cell matches.
        return rows


def _lower_counts(items: dict) -> dict:
    """The player's items keyed lower-cased, as dialogue.Player.item_count reads them (ids are case-blind)."""
    out: dict = {}
    for name, count in items.items():
        out[str(name).lower()] = out.get(str(name).lower(), 0) + count
    return out


def _count_needed(compare: str, value) -> int:
    """How many of an item the compare asks for: `> 0` is one, `>= 3` is three, `< 2` is none."""
    wanted = int(value or 0)
    if compare == ">":
        return wanted + 1
    if compare == ">=":
        return max(0, wanted)
    if compare == "==":
        return max(0, wanted)
    if compare == "!=":
        return 1 if wanted == 0 else 0
    return 0


def _compare_value(compare: str, value, floor: int | None = None) -> int:
    """A value that makes `compare value` come out true, as the strict filter compares it (filter.cpp).

    Seeding the compared value itself only works for `>=`, `<=` and `==`: `Function_PcLevel < 3` is false for a
    player of level 3, so the INFO the route planned is not the one the filter gives. Every candidate is checked
    with dialogue.select_compare, the same comparison the filter uses, and clamped at `floor` where the game
    clamps (a level is never below 1).
    """
    base = int(value or 0)
    for candidate in (base, base + 1, base - 1, 0, 1):
        if floor is not None and candidate < floor:
            continue
        if dialogue.select_compare(compare, candidate, value):
            return candidate
    return max(base, floor) if floor is not None else base


def _local_value(compare: str, value, want: bool) -> int:
    """A short value that makes `compare local value` come out true (want) or false (not want).

    The locals of a script are shorts, longs or floats; the planner models them as shorts, which is what the
    SCPT locals of these scripts declare.
    """
    base = int(value or 0)
    for candidate in (base, base + 1, base - 1, 0, 1):
        if dialogue.select_compare(compare, candidate, value) == want:
            return candidate
    return base


# --------------------------------------------------------------------------- the simulation


class Simulator:
    """Replays a route with the Python reference: the dialogue filter and mwinterp over a seeded world."""

    def __init__(self, planner: Planner):
        self.p = planner
        self.level = 1
        self.race = dialogue.FIRST_SCENE_RACE
        self.female = False
        self.deaths: dict = {}
        self.crime_level = 0
        self.talked_to_pc = False

    # -- the world of one quest

    def new_world(self) -> mwinterp.World:
        """The world of a new game (config/start_after_chargen.json), fresh for every quest (decision 5)."""
        start = self.p.start
        world = mwinterp.World(
            globals=self.p.world_globals(),
            journal_data=dict(self.p.journal_data),
            npc_ids=set(self.p.npcs),
            npc_factions={key: (brief.get("faction") or "") for key, brief in self.p.npcs.items()},
            frame_model=True,
        )
        # ScriptManager::compile: every SCPT of the file is in the world of a new game. Without them
        # `world.has_script` is false and `_add_ref` drops the script of the reference, so every OnActivate
        # advancer failed as `no_scripted_reference_<ref>` (DA_Boethiah, MV_DeadTaxman).
        for name, record in self.p.scripts.items():
            world.add_script(name, record.get("text") or "", record.get("locals") or ())
        # NpcStats::mDisposition starts from the disposition of the NPC_ record (OpenMW NpcStats, and the
        # same value dialogue.Speaker.from_npc uses when the scene hands no derived one), so every NPC the
        # world knows begins at its base disposition. Seeding it here - once, for the whole quest - is what
        # makes a result script `ModDisposition -25` count from the base instead of from 0, and it is the
        # same number the planner's _filter_speaker falls back to, so the two agree without a second source.
        # A disposition seed still sets the value it names: it overwrites this base.
        world.dispositions = {key: int(brief.get("disposition") or 0) for key, brief in self.p.npcs.items()}
        for entry in start.get("journal") or []:
            world.journal[str(entry["quest"]).lower()] = int(entry["index"])
        for item in start.get("items") or []:
            world.add_item("player", str(item["id"]), int(item.get("count") or 1))
        for glob in start.get("globals") or []:
            world.set_global(str(glob["id"]), "", glob.get("value"))
        for topic in start.get("topics") or []:
            world.topics.add(str(topic["id"]).lower())
        for row in start.get("disabled_refs") or []:
            world.disabled[str(row["ref"]).lower()] = True
        place = (start.get("start") or {}).get("pos") or {}
        world.player_pos = (float(place.get("x") or 0.0), float(place.get("y") or 0.0),
                            float(place.get("z") or 0.0))
        world.player_cell = str((start.get("start") or {}).get("cell") or "")
        self.level = 1
        self.race = dialogue.FIRST_SCENE_RACE
        self.female = False
        self.deaths = {}
        self.crime_level = 0
        self.talked_to_pc = False
        self.conversation = ""
        return world

    # -- the parts the filter asks about

    def _speaker(self, world: mwinterp.World, base_id: str, cell: str) -> dialogue.Speaker:
        brief = self.p.npcs.get((base_id or "").lower(), {"id": base_id})
        disposition = world.dispositions.get((base_id or "").lower(), brief.get("disposition", 0))
        speaker = dialogue.Speaker.from_npc(brief, cell=cell, disposition=disposition)
        speaker.level = self.p.npcs.get((base_id or "").lower(), {}).get("level", 1)
        return speaker

    def _player(self, world: mwinterp.World, cell: str) -> dialogue.Player:
        """The player as Filter::testPlayer sees it.

        DialogueManager::startDialogue opens the dialogue in the cell of the actor (our game session does the
        same, World/MwDialogueSession.cpp), so the cell of the player is the OpenMW name of the cell the route
        stands at - never a seeded value.
        """
        return dialogue.Player(race=self.race, class_name="", female=self.female,
                               cell=cell, level=self.level,
                               faction_ranks=world.faction_ranks, journal=world.journal,
                               items=_lower_counts(world.inventories.get("player", {})), deaths=self.deaths,
                               reputation=world.get_reputation("player"), crime_level=self.crime_level)

    def _state(self, world: mwinterp.World, speaker: dialogue.Speaker, choice: int) -> dialogue.State:
        """The state the strict filter asks about: the globals of the world and the locals of the speaker.

        Like OpenMW (filter.cpp testFunctionLocal), a speaker with no script answers Local false and NotLocal
        true: its local set is empty, not unknown. `local_types` stays None only for a scripted speaker when this
        run read no SCPT record at all, which is the case the strict filter must leave unanswered.
        """
        script = (speaker.script or "").lower()
        if script and not self.p.scripts:
            local_types = None
        else:
            record = self.p.scripts.get(script) or {}
            local_types = {str(name).lower(): "short" for name in record.get("locals", [])}
        ref = world.get_ref(speaker.rec_id)
        values = dict(ref.instance.as_dict()) if ref is not None and ref.instance else {}
        return dialogue.State(choice=choice, talked_to_pc=self.talked_to_pc, exterior=True, weather=0,
                              globals={name: glob["value"] for name, glob in world.globals.items()},
                              local_types=local_types, locals=values)

    # -- the steps

    def run(self, route: dict) -> dict:
        """Every step of the route in order; the first step that does not give what it expects is the reason."""
        world = self.new_world()
        quest = route["id"].lower()
        choice = -1
        offered: list = []
        here = ""
        # The speaker of the last answer of the conversation the player is still in: "" when none is open.
        self.conversation = ""
        for number, step in enumerate(route["steps"], start=1):
            handler = getattr(self, f"_step_{step['op']}")
            outcome = handler(world, step, route, choice, offered)
            if isinstance(outcome, tuple):
                choice, offered = outcome
            if outcome and not isinstance(outcome, tuple):
                return {"simulated": "fail", "reason": outcome, "step": number, "op": step["op"],
                        "where": here}
            index = world.journal_index(quest)
            if "expect" in step and index != int(step["expect"]):
                reason = ("filter_picked_another_info" if step.get("filter_info")
                          else f"journal_at_{index}_expected_{step['expect']}")
                return {"simulated": "fail", "reason": reason, "step": number, "op": step["op"],
                        "where": here, "journal": index}
            here = str(step.get("cell") or step.get("topic") or step.get("ref") or here)
        return {"simulated": "ok", "journal": world.journal_index(quest)}

    def _step_goto(self, world: mwinterp.World, step: dict, route: dict, choice: int, offered: list):
        cell = step["cell"]
        world.player_cell = cell
        world.active_cells = {cell}
        pos = step.get("pos") or {}
        world.player_pos = (float(pos.get("x") or 0.0), float(pos.get("y") or 0.0), float(pos.get("z") or 0.0))
        self._add_ref(world, step["base_id"], cell, pos)
        # Walking to another reference ends the conversation: no buttons are left to click.
        self.conversation = ""
        return "", ""

    def _add_ref(self, world: mwinterp.World, base_id: str, cell: str, pos: dict) -> mwinterp.Ref:
        """The reference to stand at, with the script of its record, so its locals and OnActivate work."""
        ref = world.get_ref(base_id)
        if ref is not None:
            return ref
        brief = self.p.npcs.get((base_id or "").lower(), {})
        script = brief.get("script") or self._record_script(base_id)
        if script and not world.has_script(script.lower()):
            script = ""
        return world.add_ref(base_id, script=script, cell=cell,
                             pos=(float(pos.get("x") or 0.0), float(pos.get("y") or 0.0),
                                  float(pos.get("z") or 0.0)))

    def _actor_script(self, base_id: str) -> str:
        """The script of an actor as the dialogue filter sees it: the NPC record first, then the object record."""
        return (self.p.npcs.get((base_id or "").lower(), {}).get("script") or "") or self._record_script(base_id)

    def _record_script(self, base_id: str) -> str:
        """The SCPT the object record of a base id names (mwinterp.scpt_attachments, read once)."""
        if not hasattr(self.p, "by_record"):
            self.p.by_record: dict = {}
            for name, one in mwinterp.scpt_attachments(self.p.esms).items():
                for record in one["records"]:
                    self.p.by_record.setdefault(record, name)
        return self.p.by_record.get((base_id or "").lower(), "")

    def _step_seed(self, world: mwinterp.World, step: dict, route: dict, choice: int, offered: list):
        what = step["what"]
        key = (step.get("id") or "").lower()
        if what == "item":
            world.add_item("player", step["id"], int(step.get("count") or 1))
        elif what == "journal":
            world.journal[key] = int(step.get("index") or 0)
        elif what == "global":
            world.set_global(key, "", step.get("value"))
        elif what == "disposition":
            if not key:
                # Filter::testDisposition reads the disposition of the actor the dialogue is open with; a seed
                # that names no actor has no place in the game, as the C++ runner of portion 2 reports.
                return "seed disposition without an actor"
            world.set_disposition(key, int(step.get("value") or 0))
        elif what == "level":
            self.level = int(step.get("value") or 1)
        elif what == "death":
            self.deaths[key] = int(step.get("count") or 0)
        elif what == "pc_reputation":
            world.reputations["player"] = int(step.get("value") or 0)
        elif what == "crime_level":
            self.crime_level = int(step.get("value") or 0)
        elif what == "talked_to_pc":
            self.talked_to_pc = bool(int(step.get("value") or 0))
        elif what == "faction_rank":
            rank = int(step.get("value") or 0)
            key2 = key
            if key2 in self.p.npcs:      # the faction of the speaker, when the seed names a person
                key2 = (self.p.npcs[key2].get("faction") or "").lower()
            if key2:
                world.faction_ranks[key2] = max(rank, world.faction_ranks.get(key2, -1))
        elif what == "same_race":
            self.race = self.p.npcs.get(key, {}).get("race") or self.race
        elif what == "same_gender":
            self.female = bool(self.p.npcs.get(key, {}).get("female"))
        elif what == "same_faction":
            faction = (self.p.npcs.get(key, {}).get("faction") or "").lower()
            if faction:
                world.faction_ranks[faction] = max(0, world.faction_ranks.get(faction, -1))
        elif what == "speaker_reputation":
            world.reputations[key] = int(step.get("value") or 0)
        elif what == "speaker_level":
            self.p.npcs.setdefault(key, {})['level'] = int(step.get("value") or 1)
        elif what == "local":
            # The C++ runner of portion 2 (World/MwQuestRun.cpp ApplySeed) fails the quest when a local seed has
            # no reference; the simulator does the same instead of passing the step in silence. A local only
            # exists on an actor whose script declares the name (filter.cpp testFunctionLocal).
            if not key:
                return "seed local without a name"
            ref = world.get_ref(step.get("ref") or "")
            if ref is None:
                return "seed local without a reference"
            script = ref.script or self._actor_script(ref.base_id)
            if not script:
                return f"seed local {key} on {step['ref']}: that actor has no script"
            record = self.p.scripts.get(script.lower()) or {}
            if key not in {str(one).lower() for one in record.get("locals", [])}:
                return f"seed local {key} not declared by the script {script} of {step['ref']}"
            instance = mwinterp.instance_of(world, script, ref.instance)
            instance.set(key, "short", step.get("value"))
            ref.instance = instance      # RefData::mLocals: the filter reads them off the reference
        return ""

    def _step_choose(self, world: mwinterp.World, step: dict, route: dict, choice: int, offered: list):
        """DialogueManager::questionAnswered: the same topic is searched again with the choice in the state.

        The click can only land on a button the last answer of this conversation showed: the numbers of the
        `choice` lines of the INFO the filter executed. After a goto, or with another speaker, no buttons are
        open, so a number that is not offered is a route that cannot be played.
        """
        numbers = [int(one["choice"]) for one in offered if isinstance(one, dict)]
        if int(step["n"]) not in numbers or (step.get("speaker") or "").lower() != self.conversation:
            return "choice_not_offered"
        if not step.get("topic"):
            return int(step["n"]), offered
        return self._dialogue_step(world, step, int(step["n"]), offered, route)

    def _step_ask(self, world: mwinterp.World, step: dict, route: dict, choice: int, offered: list):
        return self._dialogue_step(world, step, choice, offered, route)

    def _step_talk(self, world: mwinterp.World, step: dict, route: dict, choice: int, offered: list):
        return self._dialogue_step(world, step, choice, offered, route)

    def _dialogue_step(self, world: mwinterp.World, step: dict, choice: int, offered: list, route: dict | None = None):
        topic = self.p.store.topic(step["topic"])
        if topic is None:
            return f"no_topic_{step['topic']}"
        kind = topic.get("type_name") or "unknown"
        if kind not in OPENABLE_TYPES:
            # DialogueManager::executeTopic is only reached by asking a topic or by a greeting; a persuasion
            # INFO comes from DialogueManager::persuade and a voice/journal topic is never asked. The runner
            # has no persuasion action, so such a step is a route the game cannot play.
            return f"ask_on_{kind}_dialogue_{step['topic']}"
        speaker = self._speaker(world, step["speaker"], step["cell"])
        player = self._player(world, step.get("player_cell") or step["cell"])
        state = self._state(world, speaker, choice)
        if step["op"] == "ask" and self.conversation != (step.get("speaker") or "").lower():
            # DialogueManager::startDialogue: asking a topic opens the conversation, and opening it plays the
            # first greeting that passes. Its result script runs before the player asks anything, and a
            # `goodbye` in it ends the conversation, so the ask never happens.
            reason = self._play_greeting(world, speaker, player, state, step, route)
            if reason:
                return reason
            if world.goodbye:
                # DialogueManager::startDialogue set mGoodbye: the conversation is over and the ask of this
                # step never happens. The step is still played when the greeting itself moved the journal.
                return ""
            state = self._state(world, speaker, choice)
        if step["op"] == "talk":
            # DialogueManager::startDialogue: the greeting is the first INFO of the first greeting topic that
            # passes; the player does not choose it.
            found, _ = dialogue.greetings(self.p.store, speaker, player, state, strict=True)
            picked = [info for _topic_id, info in found]
        else:
            picked, _skipped = dialogue.list_infos(topic, speaker, player, state, search_all=False,
                                                   strict=True)
        if not picked:
            return "no_info_passes_for_topic"
        info = picked[0]
        if str(info["id"]) != str(step["info"]):
            # DialogueManager::executeTopic takes filter.search, the first INFO that passes: when that is not
            # the one the route planned, the route says which one the filter really gives.
            step["filter_info"] = str(info["id"])
            step["filter_text"] = (info.get("text") or "")[:90]
            if step.get("shows_choice"):
                wanted = None
                if route is not None:
                    for later in route["steps"]:
                        if later["op"] == "choose" and later.get("shown_by") == str(step["info"]):
                            wanted = int(later["n"])
                            break
                if wanted is not None and wanted not in choice_buttons(info.get("result_script") or ""):
                    # The INFO the filter really gives does not show the button the next choose clicks: the
                    # route keeps the INFO it planned (the replay still runs the answer the filter picked, so
                    # the click fails with choice_not_offered) and does not pretend the buttons are there.
                    step["filter_note"] = (f"INFO {info['id']} of the topic {step['topic']} is the answer the "
                                          f"filter gives, and its buttons do not include {wanted}")
                elif "choice" in (info.get("result_script") or "").lower():
                    # The ask that shows the buttons must be the INFO the filter executes: the route names the
                    # one the planner estimated, the replay puts the one the filter really gives.
                    step["planned_info"] = str(step["info"])
                    step["info"] = str(info["id"])
                    if "expect" in step and int(step["expect"]) != int(info.get("journal_index") or 0):
                        step.pop("expect")
                    if route is not None:
                        for later in route["steps"]:
                            if later["op"] == "choose" and later.get("shown_by") == step["planned_info"]:
                                later["shown_by"] = str(info["id"])
                                break
                else:
                    # The INFO the filter picks does not call choice: the buttons never appear, so the click
                    # of the choice cannot be made here.
                    return "filter_picked_another_info_for_choice"
        record = self.p.scripts.get((speaker.script or "").lower())
        before = len(world.choices)
        report = mwinterp.run_info(info, world, speaker=step["speaker"],
                                   locals_=(record or {}).get("locals"), context=self.p.context)
        if not report["parsed"]:
            return "result_script_did_not_parse"
        if report["errors"]:
            return "result_script_error_" + str(report["errors"][0]["cause"])
        self.conversation = (step.get("speaker") or "").lower()
        return choice, world.choices[before:]

    def _play_greeting(self, world: mwinterp.World, speaker: dialogue.Speaker, player: dialogue.Player,
                       state: dialogue.State, step: dict, route: dict | None = None) -> str:
        """The greeting DialogueManager::startDialogue plays when a conversation opens.

        Returns "" when the conversation stays open, and the reason the ask that follows cannot be played when
        the greeting said goodbye. The result script of the greeting runs on the world, so a moddisposition or a
        global it writes is in the state the ask is tested against.
        """
        # DialogueManager::startDialogue: line 144 of dialoguemanagerimp.cpp sets mGoodbye = false for every
        # new conversation. A goodbye of an earlier conversation (or of an earlier result script) does not
        # carry over to the greeting of the next one.
        world.goodbye = False
        found, _ = dialogue.greetings(self.p.store, speaker, player, state, search_all=False, strict=True)
        if not found:
            return ""
        _topic_id, info = found[0]
        record = self.p.scripts.get((speaker.script or "").lower())
        report = mwinterp.run_info(info, world, speaker=step["speaker"],
                                   locals_=(record or {}).get("locals"), context=self.p.context)
        if not report["parsed"]:
            return "greeting_result_script_did_not_parse"
        if report["errors"]:
            return "greeting_result_script_error_" + str(report["errors"][0]["cause"])
        if world.goodbye:
            self.conversation = ""
            quest = (route or {}).get("id", "").lower()
            if quest and "expect" in step and world.journal_index(quest) == int(step["expect"]):
                # The greeting is the advancer of this step: its result script moved the journal before it
                # said goodbye, so the index the route expects is already reached (the game plays the
                # greeting itself, DialogueManager::startDialogue).
                return ""
            return f"greeting_{info['id']}_said_goodbye"
        self.conversation = (step.get("speaker") or "").lower()
        return ""

    def _step_activate(self, world: mwinterp.World, step: dict, route: dict, choice: int, offered: list):
        ref = world.get_ref(step["ref"])
        if ref is None or not ref.script:
            return f"no_scripted_reference_{step['ref']}"
        world.frame(1.0 / 60.0)          # the script reads OnActivate once and suppresses the default action
        for _ in range(ACTIVATE_FRAMES):
            world.press_activate(ref)
            world.frame(1.0 / 60.0)
            if world.journal_index(route["id"].lower()) == int(step["expect"]):
                return ""
        return "activate_did_not_move_the_index"


# --------------------------------------------------------------------------- stage 2: all the ready quests


def cell_in_region(row: dict, region: str) -> bool:
    """Does a goto cell belong to a town: its name starts with the town, or its grid is one of its cells."""
    if row.get("exterior"):
        return row["cell"] in {f"{x},{y}" for x, y in FIRST_SET_GRIDS.get(region, [])}
    return (row.get("cell_name") or "").lower().startswith(region)


def first_set(rows: list, want: int = 20) -> list:
    """The first set (decision 6): the ring quest plus the quests of the two towns with the fewest seeds."""
    ring = [{"id": one["id"], "seeds": len(one["seeds"]), "steps": len(one["steps"]),
             "regions": ["seyda neen"], "ring_quest": True}
            for one in rows if one["id"].lower() == "ms_fargothring"]
    others = []
    for one in rows:
        if one["id"].lower() == "ms_fargothring":
            continue
        if one.get("simulated") != "ok":
            continue
        cells = [s for s in one["steps"] if s["op"] == "goto"]
        regions = sorted({region for region in FIRST_SET_REGIONS
                          if any(cell_in_region(cell, region) for cell in cells)})
        if not regions:
            continue
        others.append((len(one["seeds"]), len(one["steps"]), one["id"].lower(), one, regions))
    others.sort()
    chosen = []
    per_speaker: Counter = Counter()
    for one in others:
        steps = one[3]["steps"]
        speaker = next((step["base_id"].lower() for step in steps if step["op"] == "goto"), "")
        if per_speaker[speaker] >= 2:      # not twenty answers of the same person
            continue
        per_speaker[speaker] += 1
        chosen.append({"id": one[3]["id"], "seeds": one[0], "steps": len(steps), "regions": one[4],
                       "speaker": speaker})
        if len(chosen) >= want:
            break
    return ring + chosen


MAX_SKIP_TRIES = 12          # routes with one index left out, per quest
MAX_PAIR_TRIES = 6          # routes with two indices left out, only when no single one works
MAX_BRANCH_TRIES = 12       # routes that keep one answer of one topic and leave out the other branches


def _topic_runs(planner: Planner, quest: dict, route: dict) -> list:
    """Runs of consecutive journal indices whose advancer INFO belongs to the same dialogue topic.

    The indices the planner already left out (no advancer of them can be played, defect 2) are part of the run
    too: leaving such an index out is a choice, not a fact about the journal, and the skip search has to be able
    to keep it instead and drop the indices of the same conversation that the route did step on.

    A quest whose journal ladder lists several indices advanced by INFOs of one topic has exclusive branches:
    the same conversation answers differently depending on what the player still holds (HH_BankFraud: the topic
    "sealed orders" is asked of tenisi lladri, crassius curio, baren alen and rovone arvel, and each of those
    answers needs Function_Item > bk_treasuryorders - the orders are one item, so only one of them can happen).
    Such a run is a branch the route has to choose, not a ladder it has to climb.
    """
    info_of: dict = {int(index): str(info_id)
                     for index, info_id in zip(route.get("chain") or [], route.get("chain_infos") or [])}
    for index in route.get("skipped_indices") or []:
        index = int(index)
        if index in info_of:
            continue
        for adv in quest.get("advancers") or []:
            if adv["kind"] == "info" and int(adv.get("index") or 0) == index and adv["where"].get("info"):
                info_of[index] = str(adv["where"]["info"])
                break
    runs: list = []
    for index in sorted(info_of):
        one = planner.infos.get(info_of[index])
        topic = one[0]["id"] if one else ""
        if runs and runs[-1][-1][1] == topic:
            runs[-1].append((index, topic))
        else:
            runs.append([(index, topic)])
    return runs


def _skip_search(planner: Planner, sim: Simulator, quest: dict, route: dict, outcome: dict,
                 last_try: bool = False) -> dict | None:
    """The first route that leaves out journal indices and the simulator plays, or None.

    Order: every single index of the chain except the target, from the last one backwards (the branch that seeds
    the state breaking the rest is usually the one the route stands closest to when it fails); then, if none of
    them works and the chain is short, the pairs of consecutive indices, same order. Limits: MAX_SKIP_TRIES
    singles and MAX_PAIR_TRIES pairs per quest. The target index is never left out.
    """
    chain = [int(i) for i in route.get("chain") or []]
    target = int(quest.get("last_index") or (chain[-1] if chain else 0))
    intermediates = [i for i in chain if i != target]
    if not intermediates:
        return None
    for drop in list(reversed(intermediates))[:MAX_SKIP_TRIES]:
        alt = planner.route(quest, skip={drop})
        if alt["reason"]:
            continue
        alt_out = sim.run(alt)
        if alt_out["simulated"] == "ok":
            alt["notes"].append(f"the route leaves out the journal index {drop}: the branch that index belongs "
                                f"to seeds a state the rest of the route does not accept")
            return {"route": alt, "outcome": alt_out}
    if len(intermediates) >= 2:
        pairs = [(intermediates[i], intermediates[i + 1]) for i in range(len(intermediates) - 1)]
        for pair in list(reversed(pairs))[:MAX_PAIR_TRIES]:
            alt = planner.route(quest, skip=set(pair))
            if alt["reason"]:
                continue
            alt_out = sim.run(alt)
            if alt_out["simulated"] == "ok":
                alt["notes"].append(f"the route leaves out the journal indices {pair[0]},{pair[1]}: the branches "
                                    f"they belong to seed a state the rest of the route does not accept")
                return {"route": alt, "outcome": alt_out}
    # Exclusive branches of one conversation: keep one answer of the topic, leave out the other answers of the
    # same topic. Tried only when no single index and no pair of consecutive indices works. The run also lists the
    # indices the planner left out on its own (defect 2), so the search can keep one of them instead.
    tried = 0
    for run in _topic_runs(planner, quest, route):
        if len(run) < 3:
            continue
        indices = [i for i, _ in run]
        # every index of this conversation except the kept answer and the target: the base chain does not have to
        # have stepped on it (the planner may already have left it out), and an index outside chain[:-1] can still
        # be the one the route steps on and has to go for the branch to be playable.
        for keep in indices:
            drop = {i for i in indices if i != keep and i != target}
            if not drop or tried >= MAX_BRANCH_TRIES:
                continue
            tried += 1
            alt = planner.route(quest, skip=drop)
            if alt["reason"]:
                continue
            alt_out = sim.run(alt)
            if alt_out["simulated"] == "ok":
                alt["notes"].append(
                    f"the route takes the branch of journal index {keep} and leaves out "
                    + ",".join(str(i) for i in sorted(drop))
                    + f": the INFOs of these indices are answers of the same topic, and the item the first of "
                      f"them hands over is what the others still ask for, so the game can only play one of them")
                return {"route": alt, "outcome": alt_out}
    # Last try (only when the planner itself cannot bring the route to the last index): leave out every
    # intermediate index of the chain, so the journal goes straight from the start index to the target.
    start = int(quest.get("start_index") or 0)
    drop = {i for i in (set(intermediates) | {int(i) for i in (route.get("skipped_indices") or [])})
            if i != target and i != start} if last_try else set()
    if drop:
        alt = planner.route(quest, skip=drop)
        if not alt["reason"]:
            alt_out = sim.run(alt)
            if alt_out["simulated"] == "ok":
                alt["notes"].append("the route leaves out every journal index between the start and the last one "
                                    + "(" + ",".join(str(i) for i in sorted(drop)) + "): none of the branches in "
                                    f"between can be played with the rest of the route, so the journal goes from "
                                    f"{start} straight to {target}")
                return {"route": alt, "outcome": alt_out}
    return None


def _confirmed_shadow(route: dict, outcome: dict) -> dict | None:
    """The shadow INFO the simulator really answered with, or None.

    `_blockers_for` sees a shadow only in its estimate of the state; the simulator replays the route with the
    real journal, globals and locals. The shadow is a reason only when that replay fails on the same INFO
    (filter_picked_another_info, or the greeting that said goodbye): otherwise the route is the one the game
    plays and the planner must not reject it.
    """
    shadows = [one for one in (route.get("shadows") or []) if one.get("what") == "shadow_info"]
    if not shadows:
        return None
    steps = route.get("steps") or []
    number = int(outcome.get("step") or 0)
    step = steps[number - 1] if 1 <= number <= len(steps) else {}
    picked = str(step.get("filter_info") or "")
    reason = str(outcome.get("reason") or "")
    for shadow in shadows:
        sid = str(shadow.get("id") or "")
        if sid and (picked == sid or sid in reason):
            return shadow
    return None


def _own_journal_block(planner: Planner, route: dict, outcome: dict) -> str:
    """Why the route cannot be played when the INFO it asks asks for a journal index of its own quest.

    The simulator replays the route and fails on an ask: the INFO of that ask has a Function_Journal condition on
    the quest of the route, and that condition is false at the journal index the replay stood at when it failed.
    The filter answers that INFO only when its own journal condition holds, so the route can never get past this
    step: the index the INFO asks for is not a state the route can stand in. Same shape as HR_MudcrabNest: the
    reason is written only when the simulation really fails on this INFO.
    """
    steps = route.get("steps") or []
    number = int(outcome.get("step") or 0)
    if not (1 <= number <= len(steps)):
        return ""
    step = steps[number - 1]
    if step.get("op") != "ask" or not step.get("info"):
        return ""
    found = planner.infos.get(str(step["info"]))
    if not found:
        return ""
    topic, info = found
    key = route["id"].lower()
    at = int(outcome.get("journal") or 0)
    for condition in info.get("conditions") or []:
        if condition["function"] == "Function_Journal" and (condition["name"] or "").lower() == key:
            if not dialogue.select_compare(condition["compare"], at, condition["value"]):
                return (f"INFO {info['id']} of the topic {topic['id']} asks Journal {route['id']} "
                        f"{condition['compare']} {condition['value']}, the route stands at {at}: "
                        f"index {condition['value']} cannot be played")
    return ""


def build(planner: Planner, only: list | None = None, limit: int = 0) -> dict:
    """Routes and simulation for every quest layer 1 called ready."""
    survey = planner.report
    sim = Simulator(planner)
    rows = []
    for quest in survey["quests"]:
        if quest["verdict"] != "ready":
            continue
        if only and quest["id"].lower() not in {str(x).lower() for x in only}:
            continue
        route = planner.route(quest)
        row = {
            "id": quest["id"], "last_index": quest.get("last_index"),
            "start_index": int(quest.get("start_index") or 0),
            "indices": quest["indices"], "routable": not route["reason"],
            "reason": route["reason"], "steps": route["steps"], "seeds": route["seeds"],
            "path_choice": route.get("path_choice", ""),
            "chain": route.get("chain", []),
            "skipped_indices": route.get("skipped_indices", []),
            "notes": route.get("notes", []),
            "shadows": route.get("shadows", []),
        }
        if row["routable"]:
            outcome = sim.run(route)
            if outcome["simulated"] != "ok":
                found = _skip_search(planner, sim, quest, route, outcome)
                if found:
                    route, outcome = found["route"], found["outcome"]
                    row["steps"] = route["steps"]
                    row["seeds"] = route["seeds"]
                    row["chain"] = route.get("chain", [])
                    row["skipped_indices"] = route.get("skipped_indices", [])
                    row["notes"] = route.get("notes", [])
                    row["reason"] = ""
                else:
                    shadow = _confirmed_shadow(route, outcome)
                    if shadow:
                        # The replay failed on the very INFO the planner recorded as the shadow of this step:
                        # rule B becomes a reason, not a guess about the state.
                        row["routable"] = False
                        row["reason"] = shadow["why"]
                        row["simulated"] = "no"
                        row["notes"].append("the simulation fails on this route for the reason above: " + shadow["why"])
                        rows.append(row)
                        continue
                    own = _own_journal_block(planner, route, outcome)
                    if own:
                        # The ask of this step asks for a journal index of its own quest the route never stands at:
                        # the filter answers another INFO, so the step can never be played.
                        row["routable"] = False
                        row["reason"] = own
                        row["simulated"] = "no"
                        row["notes"].append("the simulation fails on this route for the reason above: " + own)
                        rows.append(row)
                        continue
            row["simulated"] = outcome["simulated"]
            if outcome["simulated"] != "ok":
                row["reason"] = outcome["reason"]
                row["failed_step"] = outcome.get("step")
                row["failed_op"] = outcome.get("op")
                row["failed_where"] = outcome.get("where")
        elif "no advancer of the last index can be played" in (route["reason"] or "") and len(route.get("chain") or []) > 1:
            # The planner walked the chain but none of the advancers of the last index can be played from the
            # journal it stands at: the indices in between may be the branch that seeds the state closing the
            # last one, so the same skip search is tried before the route is given up as not routable.
            found = _skip_search(planner, sim, quest, route, {"simulated": "no", "reason": route["reason"]},
                                 last_try=True)
            if found:
                route, outcome = found["route"], found["outcome"]
                row["routable"] = True
                row["steps"] = route["steps"]
                row["seeds"] = route["seeds"]
                row["chain"] = route.get("chain", [])
                row["skipped_indices"] = route.get("skipped_indices", [])
                row["notes"] = route.get("notes", [])
                row["reason"] = ""
                row["simulated"] = outcome["simulated"]
            else:
                row["simulated"] = "no"
        else:
            row["simulated"] = "no"
        rows.append(row)
        if limit and len(rows) >= limit:
            break
    return summarize(survey, rows)


def summarize(survey: dict, rows: list) -> dict:
    """The totals of the run: routable, simulated ok, and the reason groups of the two kinds of failure."""
    fail = Counter()
    unroutable = Counter()
    ops = Counter()
    seeds = Counter()
    for one in rows:
        for step in one["steps"]:
            ops[step["op"]] += 1
            if step["op"] == "seed":
                seeds[step["what"]] += 1
        if not one["routable"]:
            unroutable[_reason_group(one["reason"])] += 1
        elif one["simulated"] != "ok":
            fail[_reason_group(one["reason"])] += 1
    return {
        "esm": survey["esm"],
        "survey": {"quests": survey["totals"]["quests"], "ready": survey["totals"]["ready"]},
        "totals": {
            "ready": len(rows),
            "routable": sum(1 for one in rows if one["routable"]),
            "not_routable": sum(1 for one in rows if not one["routable"]),
            "simulated_ok": sum(1 for one in rows if one.get("simulated") == "ok"),
            "simulated_fail": sum(1 for one in rows if one["routable"] and one.get("simulated") != "ok"),
            "steps": sum(len(one["steps"]) for one in rows),
            "step_ops": dict(ops.most_common()),
            "seed_kinds": dict(seeds.most_common()),
            "seeds": sum(len(one["seeds"]) for one in rows),
            "not_routable_reasons": dict(unroutable.most_common()),
            "simulated_fail_reasons": dict(fail.most_common()),
        },
        "quests": rows,
    }


def _reason_group(reason: str) -> str:
    """The reason without the names in it, so the report can group them."""
    head = (reason or "").split(":")[0]
    for cut in ("_from_", "_for_", "_picked_", "_did_not_"):
        if cut in head:
            head = head.split(cut)[0] + cut
    return head or "empty"


# --------------------------------------------------------------------------- the reports


def report_text(out: dict, first: list) -> str:
    """The totals, the reason groups and the first set."""
    totals = out["totals"]
    lines = [f"Quest routes of {out['esm']} (tools/tes3tool/quest_routes.py)", ""]
    lines.append(f"layer 1: quests {out['survey']['quests']}, ready {out['survey']['ready']}")
    lines.append(f"routes built: routable {totals['routable']}, not routable {totals['not_routable']}")
    lines.append(f"simulated ok {totals['simulated_ok']}, routable but the simulation fails "
                 f"{totals['simulated_fail']}")
    lines.append(f"steps {totals['steps']} ({', '.join(f'{k} {v}' for k, v in totals['step_ops'].items())}), "
                 f"seeds {totals['seeds']} ({', '.join(f'{k} {v}' for k, v in totals['seed_kinds'].items())})")
    lines.append("")
    lines.append(f"routable but the simulation fails ({totals['simulated_fail']}), by reason:")
    for reason, count in totals["simulated_fail_reasons"].items():
        lines.append(f"  {reason}  {count}")
    lines.append("")
    lines.append(f"not routable ({totals['not_routable']}), by reason:")
    for reason, count in totals["not_routable_reasons"].items():
        lines.append(f"  {reason}  {count}")
    lines.append("")
    lines.append(f"the first set ({len(first)} quests, decision 6):")
    for one in first:
        lines.append(f"  {one['id']}  seeds {one['seeds']}  steps {one['steps']}  "
                     + ",".join(one.get("regions") or []))
    lines.append("")
    lines.append("Every route step names the cell key, the refnum and the base id of the reference to stand at, "
                 "so the C++ executor of portion 2 can teleport there; every seed is marked as handed over by "
                 "the check (decisions 2 and 3).")
    return "\n".join(lines) + "\n"


def write_reports(out: dict, first: list, prefix: Path, set_path: Path) -> None:
    """runtime/cache/reports/quest_routes.json and .txt, and config/quest_set_first.json."""
    prefix.parent.mkdir(parents=True, exist_ok=True)
    prefix.with_suffix(".json").write_text(json.dumps(out, indent=1, ensure_ascii=False), encoding="utf-8")
    prefix.with_suffix(".txt").write_text(report_text(out, first), encoding="utf-8")
    set_path.parent.mkdir(parents=True, exist_ok=True)
    set_path.write_text(json.dumps({
        "version": 1,
        "esm": out["esm"],
        "how": ("MS_FargothRing first (the known route of the design), then the quests whose route stands in a "
                "Seyda Neen or Balmora cell, are routable and simulated ok in Python, sorted by the number of "
                "seeds they need and then by id; the first 20 of them, at most 2 per speaker, so the set is not "
                "twenty answers of the same person."),
        "quests": [one["id"] for one in first],
        "rows": first,
    }, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")


def main(argv: list) -> int:
    from paths import load_paths

    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--esm", action="append", default=[],
                       help="one ESM of the load order, repeatable; the default is config/paths.json source_esms")
    parser.add_argument("--survey", default="", help="the quest_survey.json of layer 1")
    parser.add_argument("--scene", default="", help="the scene file that decides which exterior cells are in the "
                       "game scene (default config/scenes/vvardenfell.json)")
    parser.add_argument("--out", default="", help="the report prefix, without a suffix")
    parser.add_argument("--only", default="", help="only these quest ids, comma separated")
    parser.add_argument("--limit", type=int, default=0, help="stop after N quests")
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
    survey_path = Path(args.survey) if args.survey else paths.reports_dir / "quest_survey.json"
    if not survey_path.is_file():
        print(f"missing layer 1 report: {survey_path} (run tools/tes3tool/quest_survey.py first)")
        return 1
    report = json.loads(survey_path.read_text(encoding="utf-8"))
    planner = Planner(esms, report, scene_path=Path(args.scene) if args.scene else DEFAULT_SCENE)
    out = build(planner, only=args.only.split(",") if args.only else None, limit=args.limit)
    first = first_set(out["quests"])
    prefix = Path(args.out) if args.out else paths.reports_dir / "quest_routes"
    write_reports(out, first, prefix, REPO / "config" / "quest_set_first.json")
    print(report_text(out, first))
    print(f"wrote {prefix.with_suffix('.json')} and {prefix.with_suffix('.txt')}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
