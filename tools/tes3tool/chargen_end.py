#!/usr/bin/env python3
"""The state of the world at the end of character creation (runtime step 26 portion 1).

The game starts as Morrowind starts it after character creation (docs/design/
2026-10-24-runtime-step26-start-after-chargen-design.md). This module walks the character creation chain of
Morrowind.esm in the order the game plays it and writes what the chain leaves behind to
config/start_after_chargen.json: the items the player holds, the journal, the globals, the script locals of the
references of the chain, the topics the player knows, the references the chain leaves disabled or enabled, and the
place the exit door of the office puts the player at.

# The chain, as the game plays it

`CharGen` (the global script `Main` starts at CharGenState 1) moves the player onto the prison ship and sets
CharGenState to 10. On the ship `CharGenNameNPC` asks the name (state -1 when the guard comes), `CharGenWalkNPC`
walks the player below deck (state -1), `CharGenBoatNPC` and `CharGenBoatWomen` talk on deck (state 10). On the
dock `CharGenRaceNPC` asks the race (state -1 when the player may follow him to the office). In the first room of
the office `CharGenClassNPC` (Socucius Ergalla) runs the class, birth and review menus, disables the boat and the
dock outside, starts the global script `RaceCheck` (which writes the global PCRace for the race of the player) and
enables the papers on the table (state -1 when the papers are explained). `CharGenStatsSheet` shows the inventory
menu when the player takes them (state 20). `CharGenFatigueBarrel` gives the map menu in the courtyard; the barrel
holds the ring of the next door. `CharGenDoorGuardTalker` unlocks "CharGen Door Hall" for the player who holds the
papers (done 1). `CharGenDoorEnterCaptain` opens the door of the captain's room for the player who holds
ring_keley (done 1). In that room `CharGenDialogueMessage` is Sellus Gravius: the greeting that takes the papers
(INFO 103402350204808451) removes "chargen statssheet" from the player and sets his local state to -1, and the
answer of the topic "duties" (INFO 1729913769476329813) writes the journal A1_1_FindSpymaster 1, gives the letter,
the package and 87 gold, and adds the topics of the road to Balmora. `CharGenDoorExitCaptain` on the door out of
that room sets CharGenState to -1 (done 1), and `CharGenDisable` - which sits on the chargen collision of the
ship, the dock and the street - disables itself once CharGenState is negative.

# The main path where the chain branches

The chain branches where the player chooses: the class, the birth sign, the race and the name are the player's
answers, and the "murder of Processus Vitellius" answers of the class NPC belong to a later quest, not to the
chain. Only what every path leaves is kept here: the items the chain adds and does not take back (the package, the
letter, the 87 gold, and the ring the door of the captain's room makes the player take), the journal index and the
topics the "duties" answer writes, the locals that gate the doors and the greetings, and the references the chain
disables. Optional picks - the dagger, the bread, the candle, the lockpick, the whiskey, the note of the stuff
room, resting in the bed - are not kept: a path may leave them in the room.

# Sources

Every value names where it comes from: the SCPT of the script and the line of its source, or the id of the INFO
and the line of its result script. The line numbers are found in the file, never written here, so a test can
check them against the ESM.

Run from repo root to write the file:

    venv/Scripts/python.exe tools/tes3tool/chargen_end.py [--out config/start_after_chargen.json]
"""
from __future__ import annotations

import json
import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))

import dialogue  # noqa: E402
import esm_reader  # noqa: E402
import mwinterp  # noqa: E402

ESM_NAME = "Morrowind.esm"
VERSION = 1

# The office door the player leaves by, and the cell it belongs to.
EXIT_DOOR_BASE = "chargen exit door"
EXIT_DOOR_CELL = "Seyda Neen, Census and Excise Office"

# The INFOs of the chain (the id of the INFO record, as dialogue.py reads INAM).
INFO_PAPERS = "103402350204808451"      # Greeting 1: "First, let me take your identification papers."
INFO_DUTIES = "1729913769476329813"     # duties: the package, the letter, the gold, the topics, the journal.
INFO_MORROWIND = "3253423749290424070"  # the captain's answer about Morrowind, which names the topic "duties".

# Gold is not a record of the ESM: OpenMW names the stack "gold_001" (ContainerStore::sGoldId of
# vendor/OpenMW-src/containerstore.cpp:140), which is what the result script of the "duties" answer adds.
GOLD_ID = "Gold_001"


def _norm(line: str) -> str:
    """One source line for matching: collapsed whitespace, lower-cased, no trailing comment."""
    text = re.sub(r"\s+", " ", line).strip().lower()
    return text.split(";")[0].strip()


class Source:
    """Where a value comes from: a script line or an INFO result script line."""

    def __init__(self, kind: str, name: str, line: int, text: str):
        self.kind = kind
        self.name = name
        self.line = line
        self.text = text

    def as_dict(self) -> dict:
        return {"kind": self.kind, "name": self.name, "line": self.line, "text": self.text}

    def __str__(self) -> str:
        if self.kind == "info":
            return f"INFO {self.name} line {self.line}: {self.text}"
        return f"{self.name} line {self.line}: {self.text}"


def find_line(lines: list[str], want: str, where: str) -> Source:
    """The 1-based line of `want` in a script source; raises when it is not there."""
    target = _norm(want)
    hits = [i for i, line in enumerate(lines, start=1) if _norm(line) == target]
    if not hits:
        raise LookupError(f"{where}: no line {want!r}")
    if len(hits) > 1:
        raise LookupError(f"{where}: {want!r} is on {len(hits)} lines, name one of them")
    return Source("script", where, hits[0], lines[hits[0] - 1].strip())


class ChargenEnd:
    """The end state of the chain, with the ESM at hand to read the sources from."""

    def __init__(self, esm_path: Path):
        self.esm = Path(esm_path)
        self.store = dialogue.DialogueStore.from_esm(self.esm)
        self.objects = esm_reader.build_object_index(self.esm)
        self.globals = {k.lower(): v for k, v in esm_reader.read_globals([self.esm]).items()}
        self._scripts: dict[str, dict] = {}
        self._scripts_loaded = False
        self._attachments: dict | None = None

    # ------------------------------------------------------------------ the sources

    def script(self, script_id: str) -> dict:
        """One SCPT of the ESM by id ({"id", "locals", "text"})."""
        key = script_id.lower()
        if key not in self._scripts:
            if not self._scripts_loaded:
                # One walk of the file: script_record would read the whole ESM for every name.
                for rec in mwinterp.scpt_records(self.esm):
                    if rec["id"]:
                        self._scripts.setdefault(rec["id"].lower(), rec)
                self._scripts_loaded = True
            if key not in self._scripts:
                raise LookupError(f"no SCPT {script_id} in {self.esm.name}")
        return self._scripts[key]

    def script_lines(self, script_id: str) -> list[str]:
        return self.script(script_id)["text"].splitlines()

    def info(self, info_id: str) -> dict:
        """One INFO of the store by id (dialogue.py keeps the INAM as a decimal string)."""
        want = str(info_id)
        for topic in self.store.dialogues.values():
            for info in topic["infos"]:
                if str(info["id"]) == want:
                    info = dict(info)
                    info["topic_id"] = topic["id"]
                    info["topic_type"] = topic["type_name"]
                    return info
        raise LookupError(f"no INFO {info_id} in {self.esm.name}")

    def info_lines(self, info_id: str) -> tuple[list[str], str]:
        info = self.info(info_id)
        script = info.get("result_script") or ""
        return script.splitlines(), info["topic_id"]

    def info_source(self, info_id: str, want: str) -> Source:
        lines, topic_id = self.info_lines(info_id)
        src = find_line(lines, want, f"INFO {info_id} (topic {topic_id!r})")
        return Source("info", str(info_id), src.line, src.text)

    def script_source(self, script_id: str, want: str) -> Source:
        return find_line(self.script_lines(script_id), want, script_id)

    # ------------------------------------------------------------------ the checks of the data

    def check_item(self, item_id: str) -> None:
        if item_id.lower() == GOLD_ID.lower():
            return
        if item_id.lower() not in self.objects:
            raise LookupError(f"no object record {item_id!r} in {self.esm.name}")

    def check_topic(self, topic_id: str) -> None:
        if self.store.topic(topic_id) is None:
            raise LookupError(f"no DIAL topic {topic_id!r} in {self.esm.name}")

    def check_journal(self, quest: str, index: int) -> None:
        topic = self.store.topic(quest)
        if topic is None:
            raise LookupError(f"no journal topic {quest!r} in {self.esm.name}")
        if topic["type_name"].lower() != "journal":
            raise LookupError(f"{quest!r} is a {topic['type_name']}, not a Journal topic")
        indexes = {info.get("journal_index") for info in topic["infos"]}
        if index not in indexes:
            raise LookupError(f"the journal topic {quest!r} has no entry with index {index}: {sorted(indexes)}")

    def check_global(self, name: str) -> None:
        if name.lower() not in self.globals:
            raise LookupError(f"no GLOB {name!r} in {self.esm.name}")

    def check_local(self, ref_id: str, script_id: str, name: str) -> None:
        """The local `name` is declared by the SCPT `script_id`, which is the script of the record `ref_id`."""
        declared = [str(x).lower() for x in (self.script(script_id).get("locals") or [])]
        if name.lower() not in declared:
            raise LookupError(f"{script_id} declares {declared}, not {name!r}")
        attached = self.attachments().get(script_id.lower(), {})
        records = {str(r).lower() for r in attached.get("records", set())}
        if ref_id.lower() not in records:
            raise LookupError(f"{script_id} is not the script of the record {ref_id!r} ({sorted(records)})")

    def attachments(self) -> dict:
        """Which records carry each script (mwinterp.scpt_attachments), read once."""
        if self._attachments is None:
            self._attachments = mwinterp.scpt_attachments(self.esm)
        return self._attachments

    # ------------------------------------------------------------------ the start position

    def exit_door(self) -> dict:
        """The DOOR reference of the office that leads outside, with where it puts the player."""
        with open(self.esm, "rb") as f:
            while True:
                rec = esm_reader.read_record(f)
                if not rec:
                    break
                if rec[0] != "CELL":
                    continue
                name, refs = esm_reader.get_cell_name_and_refs(rec[2])
                if name.lower() != EXIT_DOOR_CELL.lower():
                    continue
                for ref in refs:
                    if ref["base_id"].lower() == EXIT_DOOR_BASE:
                        if "door_dest" not in ref:
                            raise LookupError(f"the door {ref['base_id']!r} of {name!r} has no DODT")
                        return {"cell_name": name, "ref": int(ref["id"]), "base_id": ref["base_id"],
                                "dest": ref["door_dest"], "dest_cell": ref.get("door_cell", ""),
                                "pos": ref["pos"], "rot": ref["rot"]}
        raise LookupError(f"no door {EXIT_DOOR_BASE!r} in the cell {EXIT_DOOR_CELL!r}")

    @staticmethod
    def exterior_key(x: float, y: float) -> str:
        """The cell key of an exterior position: the grid OpenMW takes from it (a door with no DNAM)."""
        import math

        return f"{math.floor(x / 8192.0)},{math.floor(y / 8192.0)}"

    # ------------------------------------------------------------------ the state

    def build(self) -> dict:
        items, removed, journal, globals_, locals_, topics, disabled, enabled = ([] for _ in range(8))
        def add_item(item_id: str, count: int, src: Source):
            self.check_item(item_id)
            items.append({"id": item_id, "count": count, "source": str(src), "origin": src.as_dict()})

        def add_journal(quest: str, index: int, src: Source):
            self.check_journal(quest, index)
            journal.append({"quest": quest, "index": index, "source": str(src), "origin": src.as_dict()})

        def add_global(name: str, value: float, src: Source):
            self.check_global(name)
            globals_.append({"id": name, "value": value, "source": str(src), "origin": src.as_dict()})

        def add_local(ref_id: str, script_id: str, name: str, value: float, src: Source):
            self.check_local(ref_id, script_id, name)
            locals_.append({"ref": ref_id, "script": script_id, "name": name, "value": value,
                            "source": str(src), "origin": src.as_dict()})

        def add_topic(topic_id: str, src: Source):
            self.check_topic(topic_id)
            topics.append({"id": topic_id, "source": str(src), "origin": src.as_dict()})

        def set_ref(ref_id: str, b_disabled: bool, src: Source, out: list):
            out.append({"ref": ref_id, "source": str(src), "origin": src.as_dict()})

        # -- the globals the chain leaves
        add_global("CharGenState", -1,
                   self.script_source("CharGenDoorExitCaptain", "set CharGenState to -1"))
        # RaceCheck is started by CharGenClassNPC and writes the race of the player once.
        self.script_source("CharGenClassNPC", "StartScript RaceCheck")
        race_values = {}
        for race in ("Argonian", "Breton", "Dark Elf", "High Elf", "Imperial", "Khajiit", "Nord", "Orc",
                     "Redguard", "Wood Elf"):
            # The line of RaceCheck that writes this race, so the mapping is read from the ESM and not invented.
            self.script_source("RaceCheck", f"set PCRace to {RACE_ORDER[race]}")
            race_values[race] = RACE_ORDER[race]
        add_global("PCRace", race_values["Dark Elf"], self.script_source("RaceCheck", "set PCRace to 3"))

        # -- the items the chain adds and does not take back
        add_item("bk_A1_1_DirectionsCaiusCosades", 1,
                 self.info_source(INFO_DUTIES, 'player->AddItem, "bk_A1_1_DirectionsCaiusCosades", 1'))
        add_item("bk_a1_1_caiuspackage", 1,
                 self.info_source(INFO_DUTIES, 'player->AddItem, "bk_a1_1_caiuspackage", 1'))
        add_item(GOLD_ID, 87, self.info_source(INFO_DUTIES, 'player->Additem, "Gold_001", 87'))
        # The door into the captain's room asks for "ring_keley", which the player takes from the barrel during the
        # walk-through. No script of the chain puts it in the inventory, and the barrel of the record still holds it,
        # so the end state leaves the ring where the world has it: the player picks it up as in the original, and
        # mw.ring_test keeps its meaning. The gate is recorded here as the reason the ring is not taken back.
        self.script_source("CharGenDoorEnterCaptain", 'if ( player->GetItemCount, "ring_keley" < 1 )')

        # -- what the chain takes back
        removed.append({"id": "chargen statssheet", "count": 1,
                        "source": str(self.info_source(INFO_PAPERS, 'player->removeitem "chargen statssheet", 1')),
                        "origin": self.info_source(INFO_PAPERS,
                                                   'player->removeitem "chargen statssheet", 1').as_dict()})

        # -- the journal
        add_journal("A1_1_FindSpymaster", 1, self.info_source(INFO_DUTIES, 'Journal, "A1_1_FindSpymaster", 1'))

        # -- the topics the chain adds
        for name in ("Caius Cosades", "South Wall", "specific place", "someone in particular", "services",
                     "my trade", "little secret", "latest rumors", "little advice"):
            add_topic(name, self.info_source(INFO_DUTIES, f'addtopic "{name}"'))
        # "duties" is not an AddTopic: the player learns it from the captain's own answer about Morrowind, which
        # says "I have instructions on your duties" - DialogueManager::addTopicsFromText of
        # vendor/OpenMW-src/dialoguemanagerimp.cpp:106, run over the answer at line 337. Without it the player
        # could never ask the "duties" answer that gives the package, so the chain leaves the topic known.
        answer = self.info(INFO_MORROWIND)
        if "duties" not in (answer.get("text") or "").lower():
            raise LookupError(f"INFO {INFO_MORROWIND} does not name the topic 'duties'")
        add_topic("duties", Source("info_text", INFO_MORROWIND, 1, (answer.get("text") or "").strip()))

        # -- the locals of the chain's references, in their final values
        add_local("chargen name", "CharGenNameNPC", "state", -1,
                  self.script_source("CharGenNameNPC", "set State to -1"))
        add_local("chargen boat guard 2", "CharGenWalkNPC", "state", -1,
                  self.script_source("CharGenWalkNPC", "set state to -1"))
        add_local("chargen boat guard 1", "CharGenBoatNPC", "state", 10,
                  self.script_source("CharGenBoatNPC", "set state to 10"))
        add_local("chargen boat guard 3", "CharGenBoatWomen", "state", 10,
                  self.script_source("CharGenBoatWomen", "set state to 10"))
        add_local("chargen dock guard", "CharGenRaceNPC", "state", -1,
                  self.script_source("CharGenRaceNPC", "set state to -1"))
        add_local("chargen class", "CharGenClassNPC", "state", -1,
                  self.script_source("CharGenClassNPC", "set State to -1"))
        add_local("chargen statssheet", "CharGenStatsSheet", "state", 20,
                  self.script_source("CharGenStatsSheet", "set state to 20"))
        add_local("chargen door guard", "CharGenDoorGuardTalker", "done", 1,
                  self.script_source("CharGenDoorGuardTalker", "set done to 1"))
        add_local("chargen barrel fatigue", "CharGenFatigueBarrel", "done", 1,
                  self.script_source("CharGenFatigueBarrel", "set done to 1"))
        add_local("chargen door captain", "CharGenDoorEnterCaptain", "done", 1,
                  self.script_source("CharGenDoorEnterCaptain", "set done to 1"))
        add_local("chargen captain", "CharGenDialogueMessage", "done", 1,
                  self.script_source("CharGenDialogueMessage", "set done to 1"))
        add_local("chargen captain", "CharGenDialogueMessage", "state", -1,
                  self.info_source(INFO_PAPERS, "set state to -1"))
        add_local("chargen exit door", "CharGenDoorExitCaptain", "done", 1,
                  self.script_source("CharGenDoorExitCaptain", "set done to 1"))

        # -- the references the chain leaves disabled
        for ref in ("CharGen Boat", "CharGen Boat Guard 1", "CharGen Boat Guard 2", "CharGen Dock Guard",
                    "CharGen_cabindoor", "CharGen_chest_02_empty", "CharGen_crate_01", "CharGen_crate_01_empty",
                    "CharGen_crate_01_misc01", "CharGen_crate_02", "CharGen_lantern_03_sway",
                    "CharGen_ship_trapdoor", "CharGen_barrel_01", "CharGen_barrel_02",
                    "CharGenbarrel_01_drinks", "CharGen_plank"):
            set_ref(ref, True, self.script_source("CharGenClassNPC", f'"{ref}"->disable'), disabled)
        # CharGenDisable sits on the chargen collision and disables itself once the creation is over.
        set_ref("CharGenCollision - extra", True, self.script_source("CharGenDisable", "disable"), disabled)
        # The papers: the class NPC enables them on the table, the player takes them, Sellus removes the item.
        enabled.append({"ref": "chargen statssheet",
                        "source": str(self.script_source("CharGenClassNPC", '"CharGen StatsSheet"->Enable')),
                        "origin": self.script_source("CharGenClassNPC", '"CharGen StatsSheet"->Enable').as_dict()})
        set_ref("chargen statssheet", True,
                self.info_source(INFO_PAPERS, 'player->removeitem "chargen statssheet", 1'), disabled)

        door = self.exit_door()
        dest = door["dest"]["pos"]
        start = {
            "cell": self.exterior_key(dest["x"], dest["y"]),
            "cell_name": "",
            "pos": {"x": dest["x"], "y": dest["y"], "z": dest["z"]},
            "facing_rad": door["dest"]["rot"]["z"],
            "from_cell": door["cell_name"],
            "from_ref": door["ref"],
            "from_base_id": door["base_id"],
            "source": (f"DOOR reference {door['ref']} ({door['base_id']!r}, script CharGenDoorExitCaptain) of the "
                       f"cell {door['cell_name']!r}: DODT {dest['x']}, {dest['y']}, {dest['z']} and the facing "
                       f"{door['dest']['rot']['z']}; no DNAM, so the cell is the exterior of that position"),
        }

        return {
            "version": VERSION,
            "esm": ESM_NAME,
            "main_path": MAIN_PATH,
            "start": start,
            "items": items,
            "removed_items": removed,
            "journal": journal,
            "globals": globals_,
            "race_values": race_values,
            "locals": locals_,
            "topics": topics,
            "disabled_refs": disabled,
            "enabled_refs": enabled,
        }


# The value RaceCheck writes for each race (SCPT RaceCheck).
RACE_ORDER = {"Argonian": 1, "Breton": 2, "Dark Elf": 3, "High Elf": 4, "Imperial": 5, "Khajiit": 6, "Nord": 7,
              "Orc": 8, "Redguard": 9, "Wood Elf": 10}

MAIN_PATH = (
    "The ship (name, walk below deck, deck guards), the dock (race), the first room of the office (class, birth, "
    "review, the papers on the table), the courtyard (the barrel with the ring), the door guard with the papers, "
    "the door of the captain's room with the ring, Sellus Gravius (the papers greeting, the topic duties), and the "
    "door out of his room. The answers of the menus - class, birth sign, race, name - are the branches: only what "
    "every answer leaves is kept. The dagger, the bread, the candle, the lockpick, the whiskey and the note of the "
    "stuff room and the bed are optional and not kept."
)


def build_state(esm_path: Path) -> dict:
    return ChargenEnd(esm_path).build()


def main(argv: list) -> int:
    out = REPO / "config" / "start_after_chargen.json"
    if "--out" in argv:
        out = Path(argv[argv.index("--out") + 1])
    esm = REPO / "runtime" / "mw" / ESM_NAME
    if not esm.is_file():
        import json as _json

        cfg = _json.loads((REPO / "config" / "paths.json").read_text(encoding="utf-8"))
        esm = Path(cfg["morrowind_data_path"]) / ESM_NAME
    state = build_state(esm)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(state, indent=1, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"{out}: items={len(state['items'])} journal={len(state['journal'])} globals={len(state['globals'])} "
          f"locals={len(state['locals'])} topics={len(state['topics'])} disabled={len(state['disabled_refs'])} "
          f"start={state['start']['cell']} {state['start']['pos']}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
