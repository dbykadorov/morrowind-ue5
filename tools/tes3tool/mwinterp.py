#!/usr/bin/env python3
"""A Python reference interpreter for the MWScript subset of stage 5.

# What this module is

Roadmap stage 5 gives the game a C++ interpreter for the MWScript subset the Seyda Neen scene needs.
This module is the reference that C++ is checked against: it executes the tree that tools/tes3tool/
mwscript.py builds over a small world model, and it keeps a log of everything the script did, so a test
can assert the whole ring quest of Fargoth - journal index, inventories, disposition, locals.

It is deliberately small. It supports the control flow of the language (set, if/elseif/else, while,
return), the dialogue instructions the first scene needs (Journal, GetJournalIndex, AddItem,
RemoveItem, GetItemCount, AddTopic, MessageBox, Choice, ModDisposition, GetDisposition, Goodbye) and
explicit references (`player->RemoveItem "ring_keley" 1`). Everything else is recorded as
`unsupported <name>` and the script goes on - the arguments of the unknown instruction are still
evaluated, so a function it calls is counted too. A survey of what is missing is the point of the
whole exercise, not a reason to stop.

# The OpenMW sources it follows

`vendor/OpenMW-src/` (flat; the names this module cites are the
ones it downloaded, see RESULT.md):

- `interp_interpreter.cpp` (`components/interpreter/interpreter.cpp`): `run` walks the opcode stream
  while `0 <= PC < opcodes`; `begin`/`end` swap the runtime out for a nested script. A tree walker has
  no PC, but `return` is `OpReturn` -> `setPC(-1)`, which ends the script: here it unwinds every block.
- `interp_runtime.cpp` (`components/interpreter/runtime.cpp`): the value stack. `Data` is a union of
  `mInteger` and `mFloat`, so the *static* type of a value decides which member is read. This module
  carries the type with the value: every expression evaluates to `("i", int)` or `("f", float)`.
- `interp_localopcodes.hpp` / `interp_genericopcodes.hpp` / `interp_mathopcodes.hpp`: `short` and `long`
  locals are read and written through `mInteger`, `float` locals through `mFloat`; `Generator::
  assignToLocal` inserts IntToFloat/FloatToInt, so storing a float into a short truncates and storing an
  int into a float widens. Arithmetic is integer arithmetic unless one operand is float; integer `/` is
  C++ integer division (truncating toward zero).
- `interp_controlopcodes.hpp`: `OpSkipZero`/`OpSkipNonZero` read `mInteger` of the test, so the test of
  an `if` or `while` is converted to int first - a float test of 0.5 is true.
- `mwscript_dialogueextensions.cpp` (`apps/openmw/mwscript/dialogueextensions.cpp`): `Journal` (the
  actor of the explicit reference, the player when there is none; `addEntry` when the journal knows that
  index, otherwise `setJournalIndex` only when the index grows), `GetJournalIndex`, `AddTopic`, `Choice`
  (pairs of text and index handed to the dialogue manager), `Goodbye`.
- `mwscript_dialogueextensions.cpp` + `journalimp.cpp`: `getJournalIndex` is 0 for a quest never heard
  of; `Journal` of an unknown index is allowed and only moves the index up.
- `mwscript_containerextensions.cpp`: `AddItem` / `RemoveItem` / `GetItemCount`: the count is a
  `Type_Integer`, a negative count becomes `static_cast<uint16_t>(count)`, a count of 0 is a no-op, and
  `gold_005/010/025/100` are folded into `gold_001`. `GetItemCount` is `ContainerStore::count`.
- `mwscript_statsextensions.cpp`: `ModDisposition` only touches an NPC (`must not throw exception (used
  by an Almalexia dialogue script)`), `SetDisposition` likewise, `GetDisposition` pushes 0 for a
  creature and the *derived* disposition for an NPC.
- `mwmechanics_npcstats.cpp`: `setBaseDisposition` does not clamp in 0.48; the clamp of the dialogue
  window is elsewhere, so this module does not clamp either.
- `lineparser.cpp`: `messagebox <text> <button>...` - the message and up to N buttons, all names, with
  strict keywords (which is why mwscript.py parses them as names).
- `dialoguemanagerimp.cpp`: `compile` gives a result script the locals of the *actor's* script
  ("grab local variables from actor's script, if available"), and `executeScript` runs it with
  `InterpreterContext(&actor.getRefData().getLocals(), actor)` - the actor is the implicit reference,
  and the locals live on the actor's reference data, which is why Fargoth's reply can `set state to -1`.
- `mwscript_miscextensions.cpp`, `mwscript_guiextensions.cpp`, `mwscript_controlextensions.cpp`,
  `mwscript_ref.cpp`, `mwscript_locals.cpp`, `interp_context.hpp`, `interp_types.hpp`,
  `interp_installopcodes.cpp`, `interp_*opcodes.hpp`: read for the shape of the rest.

# What is not the same

- No bytecode: the tree of mwscript.py is walked directly. There is no opcode table, so "supported" is
  a set of names in this file, not a registered opcode.
- A name that is neither a local, a global nor an id is the number 0.0 in OpenMW
  (`exprparser.cpp`, "Parsing a non-variable string as a number"); here it is 0 as well, but counted
  (`world.unknown_names`) so a survey can see how often the fallback is used.
- `GetDisposition` returns the base disposition of the model. The derived one adds the race reaction of
  the player and fame/infamy (`MechanicsManager::getDerivedDisposition`), which the model has no room
  for.
- Integer division by zero is an error that ends the script (`division_by_zero`); in C++ it is undefined
  behaviour and OpenMW does not check.
- A `while` loop is bounded by `max_steps`; OpenMW would hang. Vanilla has 6 while loops, all of them
  bounded by a counter, so the bound never fires on the shipped files.
- `set` to a member (`set x.y to 1`) and member access in an expression are recorded as
  `unsupported member <id>.<member>`: the members come from `extensions0.cpp`'s member table and the
  world model has no such fields.
- The optional third argument of `AddItem`/`RemoveItem` (the `X` of `"clX"`) is read and then never
  popped - `OpAddItem` and `OpRemoveItem` take only the item and the count, so OpenMW leaves that
  value on the stack. Here it is evaluated (a nested call can have an effect) and dropped.
- `AddItem` into the player's inventory also shows a notify message box in OpenMW
  (`#{sNotifyMessage60}`); the model logs the `additem` effect and stays quiet.

# What step 25 adds: object scripts and global scripts, frame by frame

`World(frame_model=True)` is a world with references, a clock and events; `World.frame(dt, menu_mode=...,
cell_changed=...)` runs one frame and `run_frame(world)` runs the global scripts in start order and then the
local scripts of the references of the active cells, each instance from the start of its body to its end or
to `return`. The instance - the parsed tree of the SCPT and its locals - belongs to the reference
(`RefData::mLocals`) or to the global script (`GlobalScriptDesc::mLocals`) and lives between frames. The
model follows the OpenMW sources named in RESULT.md; the ones that matter here:

- `mwscript_globalscripts.cpp`: `addStartup` (203-227) starts `Main` and the SSCR records, `addScript`
  (138-165) starts a script with fresh locals or restarts a stopped one with the locals it has,
  `removeScript` (167-173) only clears the running flag, `run` (185-196) stops a script whose run failed.
- `mwworld_worldimp.cpp`: `startNewGame(bypass)` sets `chargenstate` to -1 when character generation is
  bypassed (230-236); `activate` (3831-3841) does the default action only when `RefData::activate` allows
  it; `disable` (872-899) leaves the script of a reference running; `hasCellChanged` (630-633) is the flag
  of the frame.
- `mwworld_refdata.cpp`: the three activation flags (15-19) and their moves (259-284) - `OnActivate` is read
  once and reading it suppresses the default action, which is what decision 3 of the design is about.
- The frame-only names are installed only on a frame world: the result-script comparison of step 24 is
  frozen (11619 / 1179 / 0 / 1484 / 38) and 83 result scripts call `StartScript`, so a `World` that is not a
  frame world keeps the old behaviour and its log keeps the old text (no frame number).
- Decision 4: the names of the systems the model does not have (AI packages, the menus, the player
  controls, the controller) are written to the log once per world and answered neutrally (`SayDone` 1,
  `GetAiPackageDone` 1, `Xbox` 0 - the last exactly as OpenMW pushes it); the counter still counts every use.
- `Random` is a documented 64-bit LCG (`World.roll`), because OpenMW's PRNG state is not reproducible and
  the C++ has to reach the same number.
- The survey of the object scripts is `--object-survey`: every SCPT of the file, 3 frames on a neutral
  world, with the hash of the canonical action text per script, as `--actions-report` does for the result
  scripts.

Usage (from repo root): the survey of every result script of the ESMs is at the bottom of this file
(`python tools/tes3tool/mwinterp.py`).
"""
from __future__ import annotations

import json
import math
import sys
from collections import Counter
from dataclasses import dataclass, field
from pathlib import Path
from typing import Optional

sys.path.insert(0, str(Path(__file__).resolve().parent))

from esm_reader import read_globals  # noqa: E402
from mwscript import Context, parse_script_source  # noqa: E402

# --------------------------------------------------------------------------- the value model

# Interpreter::Type_Integer is int32_t and Type_Float is float (interp_types.hpp); the runtime keeps
# both in a union and the opcode decides which one is read. A value here is ("i", int) or ("f", float).
INT, FLOAT = "i", "f"

# The gold ids ContainerStore folds into one (mwscript_containerextensions.cpp).
GOLD_IDS = {"gold_005": "gold_001", "gold_010": "gold_001", "gold_025": "gold_001",
            "gold_100": "gold_001"}

# The instructions and functions this interpreter runs. Anything else is `unsupported <name>`.
SUPPORTED_INSTRUCTIONS = {
    "journal", "getjournalindex", "additem", "removeitem", "getitemcount", "addtopic",
    "moddisposition", "getdisposition", "goodbye", "choice",
    # step 24 portion 4 (decision 6 of the design): the rest of the dialogue instructions the ring quest
    # and its neighbours use.
    "setdisposition", "modreputation", "pcraiserank", "pcjoinfaction", "modpcfacrep",
    "enable", "disable",
}
SUPPORTED_STATEMENTS = {"declare", "set", "if", "while", "return", "messagebox", "expr",
                        "instruction", "call"}

# Decision 5 of the step 25 design: the instructions and functions of the frame model. They are only
# installed on a World that is a frame world (`World.frame_model`), because the result-script comparison of
# step 24 portion 2 is frozen at 11619 clean / 1179 with unsupported / 0 errors / 1484 uses / 38 names and
# 83 result scripts of Morrowind.esm call `StartScript`: supporting it for result scripts too would move
# those scripts out of `with_unsupported` and change the hash of their action log.
FRAME_INSTRUCTIONS = {
    "activate", "unlock", "startscript", "stopscript", "say", "rotate", "setangle",
    "playsound3d", "playsound3dvp", "playloopsound3d", "playloopsound3dvp", "stopsound",
}
FRAME_FUNCTIONS = {
    "menumode", "onactivate", "getdistance", "getsecondspassed", "getdisabled", "cellchanged",
    "scriptrunning", "random", "unlock", "getstandingpc", "getangle", "getstartingangle",
    "saydone", "getsoundplaying",
}

# The systems stage 5 does not have: AI packages, the menus (character generation, rest, the map), the
# player controls, the controller. Decision 4 of the design: they are written to the log **once** per world
# - a script that runs every frame would otherwise write the same line every frame - and answered
# neutrally. The counter `World.unsupported` still counts every use, so the survey keeps the real numbers.
# The names are the ones the 632 SCPT of Morrowind.esm actually use.
UNSUPPORTED_ONCE = {
    # MWScript::Ai (extensions0.cpp:30-75): no AI package system.
    "aiescort", "aifollow", "aitravel", "aiwander", "forcegreeting", "forcesneak",
    "clearforcesneak", "getattacked", "getcurrentaipackage", "getflee", "gethello", "setfight",
    "setflee", "sethello", "startcombat", "stopcombat", "hitonme", "hurtstandingactor",
    # MWScript::Gui (extensions0.cpp:203-238): the menus and the screen.
    "enablebirthmenu", "enableclassmenu", "enableinventorymenu", "enablemagicmenu",
    "enablemapmenu", "enablenamemenu", "enableracemenu", "enablerest", "enablestatreviewmenu",
    "enablestatsmenu", "showmap", "showrestmenu", "getbuttonpressed", "getpcsleep", "wakeuppc",
    "fadein", "fadeout", "playbink", "streammusic",
    # the player controls and the camera (MWScript::Control, extensions0.cpp:131-174).
    "disableplayercontrols", "disableplayerfighting", "disableplayerjumping",
    "disableplayermagic", "disableplayerviewswitch", "enableplayercontrols",
    "enableplayerfighting", "enableplayerjumping", "enableplayermagic", "enableplayerviewswitch",
    "disableteleporting", "enableteleporting", "disablevanitymode", "enablevanitymode",
    # the controller: OpenMW's own OpXBox pushes 0 (mwscript_miscextensions.cpp:252-260).
    "xbox",
    # the two neutral answers of decision 4 that belong to a system the model does not have: nothing is
    # saying (SoundManager::sayDone) and no AI package is running.
    "saydone", "getaipackagedone",
}

# The neutral answers of decision 4: `SayDone` is 1 because nothing is saying (SoundManager::sayDone,
# soundmanagerimp.cpp:406-416, is true when the reference has no say sound), `GetAiPackageDone` is 1
# because there is no package to wait for, `Xbox` is 0 exactly as OpenMW pushes it.
NEUTRAL_ANSWERS = {"saydone": 1, "getaipackagedone": 1, "xbox": 0}

# The axes of Rotate / SetAngle / GetAngle / GetStartingAngle are the three of ESM::Position::rot.
AXES = ("x", "y", "z")

DEFAULT_MAX_STEPS = 200000


def _vec(value) -> tuple:
    """A position or a rotation as a tuple of three floats."""
    got = list(value or ()) + [0.0, 0.0, 0.0]
    return tuple(_to_float(item) for item in got[:3])


def _ci(name: str) -> str:
    """Misc::StringUtils::lowerCase: ids and names are compared case-insensitively."""
    return (name or "").lower()


def _gold(item: str) -> str:
    """The inventory key of an item id: lower-cased, then folded for gold.

    OpenMW keys every container by the lower-cased RefId (ContainerStore::addItem / removeItem / getItemcount
    use Misc::StringUtils::lowerCase, mwscript_containerextensions.cpp), so `bk_TreasuryOrders` and
    `bk_treasuryorders` are the same item. The gold_005/010/025/100 folding of OpAddItem, OpRemoveItem and
    OpGetItemCount is applied to that lower-cased key."""
    key = _ci(item)
    return GOLD_IDS.get(key, key)


def _to_int(value) -> int:
    """The FloatToInt of the generator: C++ truncates toward zero."""
    if isinstance(value, bool):
        return int(value)
    if isinstance(value, float):
        return int(value)
    return int(value)


def _to_float(value) -> float:
    return float(value)


def fill_globals(globals_: dict) -> dict:
    """The GLOB table as the world holds it: GlobalVariables::fill of OpenMW's scriptmanagerimp.cpp.

    Every GLOB of Morrowind.esm carries its value in FLTV as four float bytes, whatever its FNAM type
    character says: `Month` is 00 00 e0 40, which is the float 7.0 and not the int 1088421888, and
    `ThreadsWebspinner` is 30 28 c5 00, the denormal float 1.81e-38. OpenMW reads the record into a
    Variant whose type comes from FNAM (components/esm/variant.cpp:73-85, "s" -> VT_Short, "l" -> VT_Long,
    "f" -> VT_Float) and a VT_Short or VT_Long Variant holds an int (variant.cpp:221-249; variant.hpp:18
    calls VT_Short "stored as a float, kinda"), so the float becomes an integer **once, at load**. After
    that a short global is an int everywhere: getGlobalShort and getGlobalLong both go through
    World::getGlobalInt -> Variant::getInteger (apps/openmw/mwscript/interpretercontext.cpp:203-216,
    apps/openmw/mwworld/worldimp.cpp:653-662), and `set some_float to ThreadsWebspinner` stores 0.0, not
    the denormal the file held.

    The conversion belongs to the world, not to the reader: esm_reader.parse_glob reports the four bytes of
    the record as the float they are, and this is where the type character turns them into what the running
    game starts with. Unreal/Source/MorrowindUE/Private/World/MwWorldState.cpp does the same at its own seed.

    Five GLOBs of Morrowind.esm - MT_WritDiscount, ratskilled, RedoranMurdered, TGglove, wearingHelmHHDA -
    hold four bytes of text or 0xff ff ff ff instead of a number, so their "float" is NaN or 7.7e31. The
    value of those is whatever the C++ cast of the engine makes of it, which on x86 is INT_MIN; no result
    script of the file reads one of them, so the number only ever reaches the log.
    """
    filled = {}
    for name, glob in (globals_ or {}).items():
        if glob["type"] in ("s", "l"):
            if not math.isfinite(glob["value"]):
                value = -2147483648  # the cvttsd2si of x86 for a value that does not fit an int
            else:
                value = _to_int(glob["value"])
                if not -2147483648 <= value <= 2147483647:
                    value = -2147483648
        else:
            value = _to_float(glob["value"])
        filled[name] = {"id": glob.get("id", name), "type": glob["type"], "value": value}
    return filled


class InterpreterError(Exception):
    """A runtime problem that ends the script: the wording is ours, not OpenMW's."""

    def __init__(self, cause: str, line: int = 0, text: str = ""):
        super().__init__(f"{cause} at line {line}")
        self.cause = cause
        self.line = line
        self.text = text


class _Return(Exception):
    """OpReturn: setPC(-1), so the rest of the script is not run."""


class _StepLimit(Exception):
    """The bounded while loop of this module; OpenMW would keep going."""


# --------------------------------------------------------------------------- the world


@dataclass
class Ref:
    """One reference of the world: what a local script runs on (MWWorld::Ptr + RefData).

    base_id        the id of the record the reference points at ("treestump")
    ref_id         the name the log and the explicit references use; the base id when not given
    cell           the cell the reference stands in; "" is the cell of the player
    script         the SCPT of the reference (CellRef::mScript)
    pos / rot      the current position and angles, in the units and degrees of ESM::Position
    start_pos / start_rot the position and angles of the cell record: GetStartingPos, GetStartingAngle
    disabled       RefData::mEnabled, turned over by Disable / Enable
    on_activate    RefData Flag_OnActivate: the activation the player gave and the script has not read
    activate_suppressed  Flag_SuppressActivate, set by the first OnActivate the script reads
    activation_buffered  Flag_ActivationBuffered
    instance       the ScriptInstance of its script (RefData::mLocals), made once
    """

    base_id: str = ""
    ref_id: str = ""
    cell: str = ""
    script: str = ""
    pos: tuple = field(default_factory=lambda: (0.0, 0.0, 0.0))
    rot: tuple = field(default_factory=lambda: (0.0, 0.0, 0.0))
    start_pos: Optional[tuple] = None
    start_rot: Optional[tuple] = None
    disabled: bool = False
    on_activate: bool = False
    activate_suppressed: bool = False
    activation_buffered: bool = False
    instance: Optional["ScriptInstance"] = None

    def __post_init__(self):
        if not self.ref_id:
            self.ref_id = self.base_id
        self.pos = _vec(self.pos)
        self.rot = _vec(self.rot)
        self.start_pos = _vec(self.start_pos) if self.start_pos is not None else self.pos
        self.start_rot = _vec(self.start_rot) if self.start_rot is not None else self.rot

    # the three flag moves of mwworld_refdata.cpp

    def activate(self) -> bool:
        """RefData::activate (266-277): with suppression on the activation goes to the script."""
        if self.activate_suppressed:
            self.on_activate = True
            self.activation_buffered = True
            return False
        return True

    def read_on_activate(self) -> bool:
        """RefData::onActivate (279-284): the flag, read once; reading it suppresses the default action."""
        got = self.on_activate
        self.activate_suppressed = True
        self.on_activate = False
        return got

    def activate_by_script(self) -> bool:
        """RefData::activateByScript (259-264): the activation the script asked for with Activate."""
        got = self.activation_buffered
        self.activate_suppressed = False
        self.on_activate = False
        return got


@dataclass
class GlobalScriptDesc:
    """One global script (MWScript::GlobalScriptDesc of mwscript_globalscripts.hpp).

    The locals live here, not on a reference, and `running` is what `StopScript` clears: the description
    and its locals stay (mwscript_globalscripts.cpp:167-173), so `StartScript` starts the same locals up
    again.
    """

    name: str = ""
    target: str = ""          # the reference StartScript was called on; "" is the player
    running: bool = True
    instance: Optional["ScriptInstance"] = None


class FrameError(Exception):
    """A problem with the frame world itself (not with one script); the wording is ours."""


@dataclass
class World:
    """The small world a script runs over.

    globals        lower-case GLOB id -> {"type": "s" | "l" | "f", "value": int | float}
    journal        lower-case journal topic id -> index (getJournalIndex; 0 when absent)
    journal_data   lower-case journal topic id -> the indexes the journal knows (its INFOs). Empty
                   means "the journal knows nothing", which is the case OpenMW's `catch` in OpJournal
                   covers: Journal then only moves the index up.
    journal_entries the entries actually read: [(topic, index, actor)]
    inventories    lower-case actor or container id -> {lower-case item id -> count}
    dispositions   lower-case actor id -> base disposition (NpcStats::mDisposition)
    reputations    lower-case actor id -> reputation (NpcStats::mReputation, `ModReputation`)
    faction_ranks  the player: lower-case faction id -> rank (NpcStats::mFactionRank). The factions of
                   the player record are the start value; after a script this dict is the truth.
    faction_reputations the player: lower-case faction id -> faction reputation (`ModPCFacRep`)
    disabled       lower-case reference id -> True when `Disable` turned it off (`getDisabled` is the
                   negation of `RefData::isEnabled`)
    npc_factions   lower-case actor id -> the faction of its NPC_ record, which the forms of
                   PCRaiseRank/PCJoinFaction/ModPCFacRep without an argument use
                   (`getDialogueActorFaction`); None means "the model knows no factions"
    npc_ids        the ids known to be NPCs; None means "assume the reference is an NPC"
    default_reputation the reputation of an actor the model has not seen (`NpcStats::mReputation` starts
                   at 0 for everyone but the player, whose fame comes from its record)
    topics         the dialogue topics the player knows (AddTopic)
    log            every side effect, in order, as a dict

    The fields of the frame model (step 25). They stay out of the way of a result-script run: with
    `frame_model` false the world is exactly the one of step 24, the frame-only instructions are not
    installed and the log entries carry no frame number.

    frame_model    True for a world that runs scripts frame by frame
    frame_number   the frame being run; -1 before the first `World.frame`
    frame_duration GetSecondsPassed: the duration of the frame in seconds
    menu_mode      MenuMode: an interface window is open
    cell_changed   CellChanged: the player changed cell during this frame
    refs           lower reference id -> Ref, in the order they were added
    active_cells   the cells whose references run their scripts; None is "every cell of this world"
    player_pos / player_cell   where the player is, for GetDistance and the active cells
    script_sources / script_locals / script_bodies   the SCPT of the world: source, locals, parsed tree
    global_scripts lower script name -> GlobalScriptDesc, in the order they were started
    sounds         lower reference id -> the ids of the loop sounds playing on it
    rng_state      the state of the deterministic roll of `Random`
    once_logged    the names already written to the log by the "once" rule
    """

    globals: dict = field(default_factory=dict)
    journal: dict = field(default_factory=dict)
    journal_data: dict = field(default_factory=dict)
    journal_entries: list = field(default_factory=list)
    inventories: dict = field(default_factory=dict)
    dispositions: dict = field(default_factory=dict)
    reputations: dict = field(default_factory=dict)
    faction_ranks: dict = field(default_factory=dict)
    faction_reputations: dict = field(default_factory=dict)
    disabled: dict = field(default_factory=dict)
    npc_factions: Optional[dict] = None
    npc_ids: Optional[set] = None
    topics: set = field(default_factory=set)
    log: list = field(default_factory=list)
    message_boxes: list = field(default_factory=list)
    choices: list = field(default_factory=list)
    goodbye: bool = False
    unsupported: Counter = field(default_factory=Counter)
    unknown_names: Counter = field(default_factory=Counter)
    default_disposition: int = 0
    default_reputation: int = 0
    frame_model: bool = False
    frame_number: int = -1
    frame_duration: float = 0.0
    menu_mode: bool = False
    cell_changed: bool = False
    refs: dict = field(default_factory=dict)
    active_cells: Optional[set] = None
    player_pos: tuple = field(default_factory=lambda: (0.0, 0.0, 0.0))
    player_cell: str = ""
    script_sources: dict = field(default_factory=dict)
    script_locals: dict = field(default_factory=dict)
    script_bodies: dict = field(default_factory=dict)
    global_scripts: dict = field(default_factory=dict)
    sounds: dict = field(default_factory=dict)
    rng_state: int = 0x1234567890ABCDEF
    once_logged: set = field(default_factory=set)

    # -- logging

    def note(self, kind: str, **fields) -> dict:
        """One entry of the action log. A frame world writes the frame number first, after the kind."""
        entry = {"kind": kind}
        if self.frame_model:
            entry["frame"] = self.frame_number
        entry.update(fields)
        self.log.append(entry)
        return entry

    def unsupported_name(self, name: str, line: int = 0, where: str = "",
                         once: bool = False) -> None:
        """`unsupported <name>`: counted, logged, and the script goes on.

        `once` is decision 4 of the step 25 design: the names of the systems the model does not have (AI,
        menus, player controls, the controller) are written the first time only, because the same script
        runs every frame. The counter keeps every use."""
        self.unsupported[name] += 1
        if once:
            if name in self.once_logged:
                return
            self.once_logged.add(name)
        self.note("unsupported", name=name, line=line, where=where)

    # -- the scripts of the world (ESM::Script records)

    def add_script(self, name: str, source: str, locals_=()) -> None:
        """One SCPT of the world: its source and the locals of its record.

        `GlobalScriptDesc::mLocals.configure(*script)` (mwscript_globalscripts.cpp:147) and
        `ScriptManager::compile` (scriptmanagerimp.cpp:42-90) are the two sides of the same thing: the
        locals come from the record once, and the tree is parsed once and kept.
        """
        key = _ci(name)
        self.script_sources[key] = source or ""
        self.script_locals[key] = list(locals_ or ())
        self.script_bodies.pop(key, None)

    def has_script(self, name: str) -> bool:
        return _ci(name) in self.script_sources

    def script_tree(self, name: str):
        """The parsed body of one script, parsed once: (body, error or None)."""
        key = _ci(name)
        if key not in self.script_sources:
            return None, "no_script_record"
        if key not in self.script_bodies:
            parse = parse_script_source(self.script_sources[key], name=key, end=False)
            self.script_bodies[key] = (parse.body if not parse.errors else None,
                                       parse.errors[0]["cause"] if parse.errors else None)
        return self.script_bodies[key]

    def new_instance(self, name: str) -> "ScriptInstance":
        return ScriptInstance(_ci(name), self.script_locals.get(_ci(name), ()))

    # -- the references

    def add_ref(self, base_id: str, *, script: str = "", cell: str = "", pos=None, rot=None,
                ref_id: str = "", disabled: bool = False) -> Ref:
        """A reference of the world, in insertion order: the order the local scripts run in."""
        ref = Ref(base_id=base_id, ref_id=ref_id or base_id, cell=cell, script=script, pos=_vec(pos),
                  rot=_vec(rot))
        key = _ci(ref.ref_id)
        if key in self.refs:
            raise FrameError(f"duplicate reference {ref.ref_id}")
        self.refs[key] = ref
        if disabled:
            ref.disabled = True
            self.disabled[key] = True
        return ref

    def get_ref(self, name: str) -> Optional[Ref]:
        """A reference by its own name, else by its base id (World::searchPtr, active only)."""
        key = _ci(name)
        if not key or key == "player":
            return None
        ref = self.refs.get(key)
        if ref is not None:
            return ref
        for one in self.refs.values():
            if _ci(one.base_id) == key:
                return one
        return None

    def refs_in_active_cells(self) -> list:
        """The references whose script runs this frame.

        OpenMW walks the active cells - the player's cell and its neighbours outside, the interior the
        player is in (`mWorldScene->getActiveCells()`, mwworld_worldimp.cpp:597, 709, 794) - and the
        scripts of a disabled reference keep running: `World::disable` (872-899) only takes the reference
        out of the scene, it does not touch the set of local scripts.
        """
        if self.active_cells is None:
            return list(self.refs.values())
        active = {_ci(cell) for cell in self.active_cells}
        return [one for one in self.refs.values() if _ci(one.cell) in active]

    def position_of(self, name: str) -> Optional[tuple]:
        """Where a name is: the player, or one of the references."""
        key = _ci(name)
        if not key or key == "player":
            return _vec(self.player_pos)
        ref = self.get_ref(key)
        return _vec(ref.pos) if ref is not None else None

    def distance_from(self, ref_id: str, name: str) -> Optional[float]:
        """OpGetDistance: the distance between two references.

        OpenMW takes the distance of the two positions and subtracts the half extents of their collision
        boxes; the model has no collision boxes, so it is the plain three-dimensional distance.
        """
        here = self.position_of(ref_id)
        there = self.position_of(name)
        if here is None or there is None:
            return None
        return math.sqrt(sum((a - b) ** 2 for a, b in zip(here, there)))

    # -- the activation of a reference (mwworld_refdata.cpp:15-19, 259-284)

    def press_activate(self, ref: Ref) -> bool:
        """The player's activation key: `World::activate` (mwworld_worldimp.cpp:3831-3841).

        True when the reference did its default action, False when the activation went to the OnActivate
        flag of a script that had already read it once.
        """
        if ref.activate():
            self.note("activate_default", ref=ref.ref_id)
            return True
        self.note("activate_deferred", ref=ref.ref_id)
        return False

    # -- the global scripts (mwscript_globalscripts.cpp)

    def add_startup(self, names=("main",)) -> list:
        """GlobalScripts::addStartup (203-227): "main" first, then the SSCR records."""
        started = []
        for name in names:
            if self.start_global_script(name):
                started.append(_ci(name))
        return started

    def start_global_script(self, name: str, target: str = "") -> bool:
        """GlobalScripts::addScript (138-165): a new script runs with fresh locals, a stopped one starts
        again with the locals it has, and a name with no SCPT record is only a log line."""
        key = _ci(name)
        known = self.has_script(key)
        self.note("start_script", name=key, target=_ci(target or "player"),
                  known=1 if known else 0)
        if not known:
            return False
        desc = self.global_scripts.get(key)
        if desc is None:
            self.global_scripts[key] = GlobalScriptDesc(name=key, target=_ci(target),
                                                        instance=self.new_instance(key))
        elif not desc.running:
            desc.running = True
            desc.target = _ci(target)
        return True

    def stop_global_script(self, name: str) -> bool:
        """GlobalScripts::removeScript (167-173): the description and its locals stay."""
        key = _ci(name)
        desc = self.global_scripts.get(key)
        self.note("stop_script", name=key, found=1 if desc is not None else 0)
        if desc is None:
            return False
        desc.running = False
        return True

    def script_running(self, name: str) -> bool:
        """GlobalScripts::isRunning (175-183)."""
        desc = self.global_scripts.get(_ci(name))
        return bool(desc is not None and desc.running)

    # -- the sounds of a reference (step 12's system, seen from a script)

    def sound_playing(self, ref_id: str, sound: str) -> bool:
        """SoundManager::getSoundPlaying (soundmanagerimp.cpp:705-715)."""
        return _ci(sound) in self.sounds.get(_ci(ref_id), set())

    def play_sound(self, ref_id: str, sound: str, loop: bool, volume, pitch) -> None:
        key = _ci(ref_id)
        self.note("sound_play", ref=key, sound=_ci(sound), loop=1 if loop else 0,
                  volume=_to_float(volume), pitch=_to_float(pitch))
        if loop:
            self.sounds.setdefault(key, set()).add(_ci(sound))

    def stop_sound(self, ref_id: str, sound: str) -> None:
        key = _ci(ref_id)
        self.sounds.get(key, set()).discard(_ci(sound))
        self.note("sound_stop", ref=key, sound=_ci(sound))

    # -- Random (OpRandom, mwscript_miscextensions.cpp:103-119)

    def roll(self, limit: int) -> int:
        """A number in [0, limit).

        OpenMW draws from `MWBase::Environment::get().getWorld()->getPrng()`, whose state depends on the
        frame and on the seed of the save, so no two runs of it agree. The reference has to be repeatable
        for the C++ to be compared with it, so this is a documented 64-bit linear congruential step
        (Knuth's multiplier) and the C++ does the same.
        """
        self.rng_state = (6364136223846793005 * self.rng_state + 1442695040888963407) \
            & 0xFFFFFFFFFFFFFFFF
        return (self.rng_state >> 33) % limit


    def effect_counts(self) -> Counter:
        return Counter(entry["kind"] for entry in self.log)

    # -- globals

    def get_global(self, name: str):
        glob = self.globals.get(_ci(name))
        return glob["type"], glob["value"]

    def set_global(self, name: str, type_: str, value) -> bool:
        glob = self.globals.get(_ci(name))
        if glob is None:
            return False
        if glob["type"] in ("s", "l"):
            glob["value"] = _to_int(value)
        else:
            glob["value"] = _to_float(value)
        self.note("set_global", name=name, type=glob["type"], value=glob["value"])
        return True

    def has_global(self, name: str) -> bool:
        return _ci(name) in self.globals

    # -- containers

    def container(self, ref: str) -> dict:
        return self.inventories.setdefault(_ci(ref), {})

    def add_item(self, ref: str, item: str, count: int) -> int:
        """OpAddItem: a negative count is the uint16 of the count, 0 is a no-op, gold folds."""
        item = _gold(item)
        store = self.container(ref)
        store[item] = store.get(item, 0) + count
        self.note("additem", ref=_ci(ref), item=item, count=count)
        return count

    def remove_item(self, ref: str, item: str, count: int) -> int:
        """OpRemoveItem: what is there is removed, the rest is silently lost."""
        item = _gold(item)
        store = self.container(ref)
        have = store.get(item, 0)
        removed = min(have, count)
        if have - removed <= 0:
            store.pop(item, None)
        else:
            store[item] = have - removed
        self.note("removeitem", ref=_ci(ref), item=item, count=count, removed=removed)
        return removed

    def count_item(self, ref: str, item: str) -> int:
        return self.container(ref).get(_gold(item), 0)

    # -- disposition

    def is_npc(self, ref: str) -> bool:
        return self.npc_ids is None or _ci(ref) in self.npc_ids

    def get_disposition(self, ref: str) -> int:
        if not self.is_npc(ref):
            return 0
        return self.dispositions.get(_ci(ref), self.default_disposition)

    def mod_disposition(self, ref: str, value: int) -> Optional[int]:
        if not self.is_npc(ref):
            self.note("moddisposition_not_npc", ref=_ci(ref), value=value)
            return None
        # NpcStats::setBaseDisposition does not clamp in 0.48.
        new = self.get_disposition(ref) + value
        self.dispositions[_ci(ref)] = new
        self.note("moddisposition", ref=_ci(ref), value=value, disposition=new)
        return new

    def set_disposition(self, ref: str, value: int) -> Optional[int]:
        if not self.is_npc(ref):
            self.note("setdisposition_not_npc", ref=_ci(ref), value=value)
            return None
        self.dispositions[_ci(ref)] = value
        self.note("setdisposition", ref=_ci(ref), disposition=value)
        return value

    # -- reputation (NpcStats::mReputation; OpModReputation of mwscript_dialogueextensions.cpp)

    def get_reputation(self, ref: str) -> int:
        return self.reputations.get(_ci(ref), self.default_reputation)

    def mod_reputation(self, ref: str, value: int) -> Optional[int]:
        """`ModReputation <value>`: the reputation of the reference, up or down, not clamped.

        OpenMW calls `getNpcStats (ptr).setReputation (getReputation () + value)`, which throws for a
        creature; the model has no creature stats, so a reference that is known not to be an NPC is
        logged and skipped, as ModDisposition does."""
        if not self.is_npc(ref):
            self.note("modreputation_not_npc", ref=_ci(ref), value=value)
            return None
        new = self.get_reputation(ref) + value
        self.reputations[_ci(ref)] = new
        self.note("modreputation", ref=_ci(ref), value=value, reputation=new)
        return new

    # -- the factions of the player (NpcStats::mFactionRank and mFactionReputation)

    def faction_of(self, ref: str, faction: str) -> str:
        """The faction an instruction works on: its own argument, else the faction of the actor
        (`getDialogueActorFaction` of mwscript_dialogueextensions.cpp). Empty when neither is known."""
        if faction:
            return _ci(faction)
        return _ci((self.npc_factions or {}).get(_ci(ref), ""))

    def pc_join_faction(self, ref: str, faction: str) -> None:
        """`PCJoinFaction [<faction>]`: NpcStats::joinFaction, which sets rank 0 and changes nothing
        when the player is already a member."""
        key = self.faction_of(ref, faction)
        if not key:
            self.note("pcjoinfaction_no_faction", ref=_ci(ref))
            return
        if key not in self.faction_ranks:
            self.faction_ranks[key] = 0
        self.note("pcjoinfaction", faction=key, rank=self.faction_ranks[key])

    def pc_raise_rank(self, ref: str, faction: str) -> None:
        """`PCRaiseRank [<faction>]`: joinFaction when the player is in no rank of that faction,
        otherwise NpcStats::raiseRank. OpenMW only steps to the next rank when the faction record names
        one (`!factionPtr->mRanks[rank + 1].empty()`); the model has no rank names, so it stops at 9."""
        key = self.faction_of(ref, faction)
        if not key:
            self.note("pcraiserank_no_faction", ref=_ci(ref))
            return
        if key not in self.faction_ranks:
            self.faction_ranks[key] = 0
            self.note("pcraiserank", faction=key, rank=0, joined=True)
            return
        rank = self.faction_ranks[key]
        if rank + 1 < 10:
            self.faction_ranks[key] = rank + 1
        self.note("pcraiserank", faction=key, rank=self.faction_ranks[key], joined=False)

    def mod_pc_faction_rep(self, ref: str, faction: str, value: int) -> None:
        """`ModPCFacRep <value> [<faction>]`: setFactionReputation (getFactionReputation () + value)."""
        key = self.faction_of(ref, faction)
        if not key:
            self.note("modpcfacrep_no_faction", ref=_ci(ref))
            return
        new = self.faction_reputations.get(key, 0) + value
        self.faction_reputations[key] = new
        self.note("modpcfacrep", faction=key, value=value, reputation=new)

    # -- the reference of the script: Enable and Disable (World::enable / World::disable)

    def is_disabled(self, ref: str) -> bool:
        return bool(self.disabled.get(_ci(ref), False))

    def set_disabled(self, ref: str, b_disabled: bool) -> None:
        """`Enable` / `Disable`: RefData::setEnabled of the reference. A reference already disabled is
        not disabled again - OpenMW's `World::disable` returns early and does not move it or its
        children - so the second call is logged as a no-op."""
        key = _ci(ref)
        if self.disabled.get(key, False) == b_disabled:
            self.note("disable_noop" if b_disabled else "enable_noop", ref=key)
            return
        if b_disabled:
            self.disabled[key] = True
        else:
            self.disabled.pop(key, None)
        one = self.refs.get(key)
        if one is not None:
            one.disabled = b_disabled
        self.note("disable" if b_disabled else "enable", ref=key)

    # -- journal

    def journal_index(self, topic: str) -> int:
        return self.journal.get(_ci(topic), 0)

    def set_journal_index(self, topic: str, index: int) -> None:
        self.journal[_ci(topic)] = index
        self.note("journal_index", topic=topic, index=index)

    def add_journal_entry(self, topic: str, index: int, actor: str) -> bool:
        """Journal: the entry exists in the journal data -> add it; else only move the index up."""
        known = self.journal_data.get(_ci(topic)) or set()
        if index in known:
            self.journal_entries.append({"topic": topic, "index": index, "actor": _ci(actor)})
            self.journal[_ci(topic)] = max(self.journal_index(topic), index)
            self.note("journal_entry", topic=topic, index=index, actor=_ci(actor))
            return True
        if self.journal_index(topic) < index:
            self.set_journal_index(topic, index)
        return False

    # -- topics

    def add_topic(self, topic: str) -> None:
        self.topics.add(_ci(topic))
        self.note("addtopic", topic=topic)

    # -- the frame

    def frame(self, dt: float = 1.0 / 60.0, menu_mode: bool = False, cell_changed: bool = False,
              max_steps: int = DEFAULT_MAX_STEPS) -> dict:
        """One frame of the world: the clock moves, the scripts of the frame run, the flags of the frame clear.

        `World::update(duration, paused)` of OpenMW is the same shape: the frame time goes to the world and
        the scripts run over it; `GlobalScripts::run` and the local scripts of the active cells are the two
        lists the design copies (section 4).
        """
        self.frame_number += 1
        self.frame_duration = _to_float(dt)
        self.menu_mode = bool(menu_mode)
        self.cell_changed = bool(cell_changed)
        report = run_frame(self, max_steps=max_steps)
        self.cell_changed = False
        return report


# --------------------------------------------------------------------------- the frame


def _run_script(world: World, name: str, instance: ScriptInstance, self_ref: str,
                max_steps: int) -> dict:
    """One instance for one frame: from the start of the body to its end or to `return`."""
    body, cause = world.script_tree(name)
    entry = {"script": _ci(name), "self": _ci(self_ref), "parsed": cause is None,
             "completed": False, "returned": False, "steps": 0, "unsupported": {}, "errors": []}
    if cause is not None:
        entry["errors"] = [cause]
        return entry
    if instance is None:
        instance = world.new_instance(name)
    interpreter = Interpreter(world, instance, self_ref=_ci(self_ref), max_steps=max_steps)
    report = interpreter.run(body)
    entry["completed"] = bool(report["completed"])
    entry["returned"] = bool(report["returned"])
    entry["steps"] = int(report["steps"])
    entry["unsupported"] = dict(report["unsupported"])
    entry["errors"] = [error["cause"] for error in report["errors"]]
    return entry


def run_frame(world: World, max_steps: int = DEFAULT_MAX_STEPS) -> dict:
    """The scripts of one frame: the global scripts, then the local scripts of the active cells.

    The order is the one of section 4 of the design. `GlobalScripts::run`
    (mwscript_globalscripts.cpp:185-196) walks `mScripts`, a `std::map<std::string, GlobalScriptDesc>` keyed
    by the lower-cased name (`mwscript_globalscripts.hpp:53`, `addScript` inserts with `lowerCase`), so
    OpenMW's order is the **byte order of the lower-cased name** and not the order the scripts were started
    in: `StartScript CharGen` and `StartScript Startup` from `Main` run as `chargen, main, startup` there.
    A global script whose run fails is not run again - `ScriptManager::run` returns false and
    `GlobalScripts::run` clears `mRunning`.

    The local scripts run in the order the references were added to the world; OpenMW walks its set of
    references, whose order the model cannot see (its file is not in the OpenMW copy), so the order here is
    the order of the cell, which is what the C++ of portion 2 will walk too.
    """
    report = {"frame": world.frame_number, "global": [], "local": [], "steps": 0,
              "unsupported": Counter(), "errors": []}
    for name in sorted(world.global_scripts):    # the std::map order of mwscript_globalscripts.hpp:53
        desc = world.global_scripts[name]
        if not desc.running:
            continue
        desc.instance = instance_of(world, name, desc.instance)
        entry = _run_script(world, name, desc.instance, desc.target or "player", max_steps)
        if not entry["completed"]:
            desc.running = False
        report["global"].append(entry)
    for ref in world.refs_in_active_cells():
        if not _ci(ref.script):
            continue
        ref.instance = instance_of(world, ref.script, ref.instance)
        entry = _run_script(world, ref.script, ref.instance, ref.ref_id, max_steps)
        report["local"].append(entry)
    for entry in report["global"] + report["local"]:
        report["steps"] += entry["steps"]
        report["unsupported"].update(entry["unsupported"])
        report["errors"].extend({"script": entry["script"], "cause": cause}
                                for cause in entry["errors"])
    report["unsupported"] = dict(report["unsupported"])
    return report


def instance_of(world: World, name: str, instance: Optional[ScriptInstance]) -> ScriptInstance:
    """The locals of a script, made once and kept (RefData::mLocals, GlobalScriptDesc::mLocals)."""
    return instance if instance is not None else world.new_instance(name)


# --------------------------------------------------------------------------- the script instance


class ScriptInstance:
    """The locals of one running script (ESM::PagedLocals of the reference data of a reference).

    `locals_` is a mapping name -> type ("short" / "long" / "float"), name -> value, or an iterable of
    names. A result script gets the locals of the script of its actor (dialoguemanagerimp.cpp compile).
    """

    def __init__(self, name: str = "", locals_=None):
        self.name = name
        self.types: dict = {}
        self.values: dict = {}
        if isinstance(locals_, dict):
            for key, value in locals_.items():
                if isinstance(value, str) and value in ("short", "long", "float"):
                    self.types[_ci(key)] = value
                    self.values[_ci(key)] = 0.0 if value == "float" else 0
                else:
                    self.types[_ci(key)] = "float" if isinstance(value, float) else "short"
                    self.values[_ci(key)] = value
        else:
            for key in locals_ or ():
                self.types[_ci(key)] = "short"
                self.values[_ci(key)] = 0

    def declare(self, type_: str, name: str) -> None:
        key = _ci(name)
        self.types[key] = type_
        self.values.setdefault(key, 0.0 if type_ == "float" else 0)

    def has(self, name: str) -> bool:
        return _ci(name) in self.types

    def get(self, name: str):
        key = _ci(name)
        if self.types.get(key) == "float":
            return FLOAT, _to_float(self.values.get(key, 0.0))
        return INT, _to_int(self.values.get(key, 0))

    def set(self, name: str, type_: str, value) -> None:
        key = _ci(name)
        declared = self.types.get(key, "short")
        if declared == "float":
            self.values[key] = _to_float(value)
        else:
            self.values[key] = _to_int(value)
        self.types.setdefault(key, declared)

    def as_dict(self) -> dict:
        return {name: self.values[name] for name in sorted(self.values)}


# --------------------------------------------------------------------------- the interpreter


class Interpreter:
    """The tree walker: the statements of mwscript.py against a World."""

    def __init__(self, world: World, instance: Optional[ScriptInstance] = None,
                 self_ref: str = "player", context: Optional[Context] = None,
                 max_steps: int = DEFAULT_MAX_STEPS):
        self.world = world
        self.instance = instance or ScriptInstance()
        self.self_ref = self_ref
        self.context = context or Context()
        self.max_steps = max_steps
        self.steps = 0
        self.unsupported: Counter = Counter()
        self.errors: list = []
        self.returned = False

    # -- entry point

    def run(self, body: list, self_ref: Optional[str] = None) -> dict:
        """Run one script body. Returns a report; the world keeps the effects."""
        if self_ref is not None:
            self.self_ref = self_ref
        try:
            self._block(body)
        except _Return:
            self.returned = True
        except _StepLimit as exc:
            self.errors.append({"cause": "step_limit", "line": 0, "text": str(exc)})
        except InterpreterError as exc:
            self.errors.append({"cause": exc.cause, "line": exc.line, "text": exc.text})
        return {"completed": not self.errors, "returned": self.returned, "steps": self.steps,
                "unsupported": dict(self.unsupported), "errors": self.errors}

    # -- statements

    def _step(self, node: dict) -> None:
        self.steps += 1
        if self.steps > self.max_steps:
            raise _StepLimit(f"{self.steps} statements")

    def _block(self, body: list) -> None:
        for node in body or ():
            self._statement(node)

    def _statement(self, node: dict) -> None:
        if not isinstance(node, dict):
            return
        kind = node.get("kind")
        self._step(node)
        if kind not in SUPPORTED_STATEMENTS:
            # a statement kind that is not one of the statements of the subset
            self.world.unsupported_name(f"statement {kind}", node.get("line", 0))
            return
        if kind == "declare":
            self.instance.declare(node["type"], node["name"])
            return
        if kind == "set":
            self._set(node)
            return
        if kind == "if":
            for clause in node["clauses"]:
                if self._test(clause["test"]):
                    self._block(clause["body"])
                    return
            if node.get("else") is not None:
                self._block(node["else"])
            return
        if kind == "while":
            while self._test(node["test"]):
                self._step(node)
                self._block(node["body"])
            return
        if kind == "return":
            raise _Return()
        if kind == "messagebox":
            self._messagebox(node)
            return
        if kind in ("instruction", "call"):
            self._call(node)
            return
        if kind == "expr":
            self._expr(node["expr"])
            return

    def _test(self, node) -> bool:
        """OpSkipZero reads mInteger of the test, so a float test is truncated first."""
        type_, value = self._expr(node)
        return _to_int(value) != 0

    def _set(self, node: dict) -> None:
        target = node["target"]
        type_, value = self._expr(node["value"])
        if target["kind"] == "member":
            self.world.unsupported_name(f"member {target['id']}.{target['member']}",
                                        node.get("line", 0), "set")
            self.unsupported[f"member {target['id']}.{target['member']}"] += 1
            return
        name = target["name"]
        if self.instance.has(name):
            self.instance.set(name, type_, value)
            self.world.note("set_local", script=self.instance.name, name=name, value=value)
            return
        if self.world.has_global(name):
            self.world.set_global(name, type_, value)
            return
        # LineParser: "Unknown variable", and the line is skipped.
        self.world.note("unknown_variable", name=name, line=node.get("line", 0))

    def _messagebox(self, node: dict) -> None:
        box = {"message": node["message"], "buttons": list(node["buttons"]),
               "line": node.get("line", 0)}
        self.world.message_boxes.append(box)
        self.world.note("messagebox", message=node["message"], buttons=box["buttons"])

    # -- instructions and functions

    def _call(self, node: dict) -> None:
        """An instruction statement or a function call; the explicit reference is the target."""
        name = node["name"]
        ref = _ci(node["explicit"]) if node.get("explicit") else self.self_ref
        args = [self._arg(value) for value in node.get("args", [])]
        if name not in SUPPORTED_INSTRUCTIONS and not (
                self.world.frame_model and name in FRAME_INSTRUCTIONS):
            self._record_unsupported(name, node, node["kind"])
            return
        handler = getattr(self, "_do_" + name, None)
        if handler is None:
            self._record_unsupported(name, node, node["kind"])
            return
        handler(node, args, ref)

    def _record_unsupported(self, name: str, node: dict, where: str) -> None:
        """`unsupported <name>`: counted every time, written once for the systems the model lacks."""
        self.world.unsupported_name(name, node.get("line", 0), where,
                                    once=self.world.frame_model and name in UNSUPPORTED_ONCE)
        self.unsupported[name] += 1

    def _arg(self, node):
        """One argument: a string/id kept as text, an expression evaluated."""
        kind = node.get("kind")
        if kind in ("string", "id", "discarded"):
            return node["value"]
        return self._expr(node)

    def _int_arg(self, value) -> int:
        if isinstance(value, tuple):
            return _to_int(value[1])
        return _to_int(value)

    def _float_arg(self, value) -> float:
        if isinstance(value, tuple):
            return _to_float(value[1])
        return _to_float(value)

    def _number_arg(self, value):
        """An argument the compiler reads as an expression.

        A bare name written where a number is expected - the `y` of `Rotate, y, 2` - is not an id here but
        a name: ExprParser has no local, no global and no id for it and falls through to "Parsing a
        non-variable string as a number" (exprparser.cpp:328-339), which pushes 0.0. That is counted in
        `unknown_names`, as every other such name is.
        """
        if isinstance(value, tuple):
            return value
        return self._variable(str(value))

    def _text_arg(self, value) -> str:
        if isinstance(value, tuple):
            return str(value[1])
        return str(value)

    # the instructions

    def _do_journal(self, node: dict, args: list, ref: str) -> None:
        topic = self._text_arg(args[0]) if args else ""
        index = self._int_arg(args[1]) if len(args) > 1 else 0
        actor = ref or "player"
        if not self.world.add_journal_entry(topic, index, actor):
            self.world.note("journal_unknown_entry", topic=topic, index=index, actor=actor)

    def _do_getjournalindex(self, node: dict, args: list, ref: str) -> None:
        pass  # the value comes from _expr; see _call_function

    def _do_additem(self, node: dict, args: list, ref: str) -> None:
        item = self._text_arg(args[0]) if args else ""
        count = self._int_arg(args[1]) if len(args) > 1 else 0
        if count < 0:
            count = count & 0xFFFF  # static_cast<uint16_t>
        if count == 0:
            self.world.note("additem_noop", ref=ref, item=_gold(item), count=0)
            return
        self.world.add_item(ref, item, count)

    def _do_removeitem(self, node: dict, args: list, ref: str) -> None:
        item = self._text_arg(args[0]) if args else ""
        count = self._int_arg(args[1]) if len(args) > 1 else 0
        if count < 0:
            count = count & 0xFFFF
        if count == 0:
            self.world.note("removeitem_noop", ref=ref, item=_gold(item), count=0)
            return
        self.world.remove_item(ref, item, count)

    def _do_getitemcount(self, node: dict, args: list, ref: str) -> None:
        pass  # the value comes from _expr; see _call_function

    def _do_addtopic(self, node: dict, args: list, ref: str) -> None:
        self.world.add_topic(self._text_arg(args[0]) if args else "")

    def _do_moddisposition(self, node: dict, args: list, ref: str) -> None:
        self.world.mod_disposition(ref, self._int_arg(args[0]) if args else 0)

    def _do_setdisposition(self, node: dict, args: list, ref: str) -> None:
        self.world.set_disposition(ref, self._int_arg(args[0]) if args else 0)

    def _do_modreputation(self, node: dict, args: list, ref: str) -> None:
        self.world.mod_reputation(ref, self._int_arg(args[0]) if args else 0)

    def _do_pcjoinfaction(self, node: dict, args: list, ref: str) -> None:
        # "pcjoinfaction": ("i", "", "/S", False) of mwscript.py: the faction may be left out.
        self.world.pc_join_faction(ref, self._text_arg(args[0]) if args else "")

    def _do_pcraiserank(self, node: dict, args: list, ref: str) -> None:
        self.world.pc_raise_rank(ref, self._text_arg(args[0]) if args else "")

    def _do_modpcfacrep(self, node: dict, args: list, ref: str) -> None:
        # "modpcfacrep": ("i", "", "l/c", False): the value, then the faction as a case-sensitive id.
        value = self._int_arg(args[0]) if args else 0
        faction = self._text_arg(args[1]) if len(args) > 1 else ""
        self.world.mod_pc_faction_rep(ref, faction, value)

    def _do_enable(self, node: dict, args: list, ref: str) -> None:
        self.world.set_disabled(self._ref_of(node, args, ref), False)

    def _do_disable(self, node: dict, args: list, ref: str) -> None:
        self.world.set_disabled(self._ref_of(node, args, ref), True)

    def _ref_of(self, node: dict, args: list, ref: str) -> str:
        """The reference Enable and Disable work on: `id->Enable`, else `Enable "id"` (the optional 'x'
        argument of the instruction), else the implicit reference of the script."""
        if node.get("explicit"):
            return _ci(node["explicit"])
        if args:
            text = self._text_arg(args[0]).strip()
            if text:
                return _ci(text)
        return _ci(ref or "")

    def _own_ref(self, node: dict, ref: str) -> str:
        """The reference of an instruction whose first argument is **not** a reference.

        `Rotate <axis> <angle>`, `SetAngle <axis> <angle>`, `GetAngle <axis>`, `GetStartingAngle <axis>`
        (the Transformation namespace, extensions0.cpp:550-567) and `GetSoundPlaying <sound>`
        (extensions0.cpp:380) take an axis or an id first: the reference they work on is the one written
        in front of the name, else the one of the script. Reading their first argument as a reference is
        what makes vanilla `Rotate, y, 2` look for a thing called "y".
        """
        return _ci(node["explicit"]) if node.get("explicit") else _ci(ref or "")

    def _sound_ref(self, node: dict, args: list, ref: str) -> str:
        """The reference a sound plays on: `id->PlaySound3D "sound"`, else the optional reference the
        instruction may name after the sound (`playsound3d "cXX"`), else the reference of the script."""
        if node.get("explicit"):
            return _ci(node["explicit"])
        if len(args) > 1 and not isinstance(args[1], tuple):
            text = self._text_arg(args[1]).strip()
            if text:
                return _ci(text)
        return _ci(ref or "")

    def _do_getdisposition(self, node: dict, args: list, ref: str) -> None:
        pass  # the value comes from _expr; see _call_function


    def _do_goodbye(self, node: dict, args: list, ref: str) -> None:
        self.world.goodbye = True
        self.world.note("goodbye", ref=ref)

    def _do_choice(self, node: dict, args: list, ref: str) -> None:
        # OpChoice: pairs of (text, index); a trailing text without an index gets index 1.
        index = 0
        while index < len(args):
            text = self._text_arg(args[index])
            choice = self._int_arg(args[index + 1]) if index + 1 < len(args) else 1
            self.world.choices.append({"text": text, "choice": choice})
            self.world.note("choice", text=text, choice=choice)
            index += 2

    # the instructions of the frame model (decision 5 of the step 25 design)

    def _do_activate(self, node: dict, args: list, ref: str) -> None:
        """`Activate`: the default action of the reference, as a world entry.

        OpenMW gates it on `RefData::activateByScript() || getContainerStore()`
        (mwscript_miscextensions.cpp:276-290) and then runs `getClass().activate(ptr, player)`
        (interpretercontext.cpp:419-429). The model has no doors, containers or activators yet - the real
        action is portion 3 of the step - so the entry `activate_default` is the whole of it. The buffered
        flag is cleared the way `activateByScript` clears it.
        """
        key = self._ref_of(node, args, ref)
        target = self.world.get_ref(key)
        if target is not None:
            target.activate_by_script()
            key = target.ref_id
        self.world.note("activate_default", ref=_ci(key))

    def _do_unlock(self, node: dict, args: list, ref: str) -> None:
        """`Unlock`: CellRef::unlock (mwscript_miscextensions.cpp:324-331). No lock system: the entry."""
        key = self._ref_of(node, args, ref)
        target = self.world.get_ref(key)
        self.world.note("unlock", ref=_ci(target.ref_id if target else key),
                        known=1 if target is not None else 0)

    def _do_startscript(self, node: dict, args: list, ref: str) -> None:
        """`StartScript <name>`: GlobalScripts::addScript of the reference the instruction ran on."""
        name = self._text_arg(args[0]) if args else ""
        self.world.start_global_script(name, ref)

    def _do_stopscript(self, node: dict, args: list, ref: str) -> None:
        self.world.stop_global_script(self._text_arg(args[0]) if args else "")

    def _do_say(self, node: dict, args: list, ref: str) -> None:
        """`Say <text> <flags>`: DialogueManager::say (dialoguemanagerimp.cpp:633-667).

        OpenMW looks the topic up among the dialogue of the actor and plays its sound, shows its response
        and runs its result script. The model has no such topic here, so the entry `say` is what the sound
        system of step 12 and the dialogue window are given.
        """
        text = self._text_arg(args[0]) if args else ""
        extra = [self._text_arg(value) for value in args[1:]]
        self.world.note("say", ref=_ci(ref), text=text, flags=extra)

    def _sound_args(self, node: dict, args: list, ref: str, loop: bool) -> None:
        """`PlaySound3D`, `PlaySound3DVP`, `PlayLoopSound3D`, `PlayLoopSound3DVP` (extensions0.cpp:368-377):
        the sound id, then the volume and pitch when the VP form gives them."""
        sound = self._text_arg(args[0]) if args else ""
        volume = self._float_arg(args[1]) if len(args) > 1 else 1.0
        pitch = self._float_arg(args[2]) if len(args) > 2 else 1.0
        key = self._sound_ref(node, args, ref)
        target = self.world.get_ref(key)
        self.world.play_sound(target.ref_id if target else key, sound, loop, volume, pitch)

    def _do_playsound3d(self, node: dict, args: list, ref: str) -> None:
        self._sound_args(node, args, ref, loop=False)

    def _do_playsound3dvp(self, node: dict, args: list, ref: str) -> None:
        self._sound_args(node, args, ref, loop=False)

    def _do_playloopsound3d(self, node: dict, args: list, ref: str) -> None:
        self._sound_args(node, args, ref, loop=True)

    def _do_playloopsound3dvp(self, node: dict, args: list, ref: str) -> None:
        self._sound_args(node, args, ref, loop=True)

    def _do_stopsound(self, node: dict, args: list, ref: str) -> None:
        key = self._sound_ref(node, args, ref)
        target = self.world.get_ref(key)
        self.world.stop_sound(target.ref_id if target else key,
                              self._text_arg(args[0]) if args else "")

    def _axis_of(self, value) -> Optional[int]:
        """The axis argument of Rotate / SetAngle / GetAngle / GetStartingAngle: one of the three of
        ESM::Position::rot.

        The argument is a **'c'** (id) argument - `extensions0.cpp:550` `registerInstruction("setangle","cf")`,
        `:562` `("rotate","cf")`, `:548` `registerFunction("getangle",'f',"c")`, `:567`
        `("getstartingangle",'f',"c")` - and `ExprParser::parseArguments` reads a 'c' argument as a name
        (`exprparser.cpp:632-642`: `stringParser.smashCase()`, `scanner.enableExpectName()`,
        `scanner.scan(stringParser)`), so `Rotate, y, 2` reaches the runner as the text `y` and not as the
        number 0. The runner maps the three letters to the three angles of `ESM::Position::rot`; a script
        that writes a number still gets that number.
        """
        if isinstance(value, tuple):
            value = value[1]
        text = str(value).strip().lower()
        if text in AXES:
            return AXES.index(text)
        try:
            axis = int(float(text))
        except ValueError:
            return None
        return axis if 0 <= axis < len(AXES) else None

    def _axis_as_number(self, value) -> int:
        """The axis of a `rotate_bad` / `setangle_bad` entry: the text as a number, 0 when it is not one."""
        if isinstance(value, tuple):
            return _to_int(value[1])
        try:
            return int(float(str(value).strip()))
        except ValueError:
            return 0

    def _do_rotate(self, node: dict, args: list, ref: str) -> None:
        """`Rotate <axis> <degrees>`: the angle of the reference, moved.

        The implementation of the Transformation extensions is not in the OpenMW copy (its file is a 404),
        but `SignRotate` swings `+2`, then `-2`, then `+2` and puts the reference back with
        `SetAngle, y, GetStartingAngle, y`: Rotate is relative, SetAngle absolute. Angles are kept in
        degrees, as the DATA subrecord of a reference holds them.
        """
        key = self._own_ref(node, ref)
        target = self.world.get_ref(key)
        axis = self._axis_of(args[0]) if args else None
        angle = self._float_arg(args[1]) if len(args) > 1 else 0.0
        if target is None or axis is None:
            self.world.note("rotate_bad", ref=_ci(key),
                            axis=self._axis_as_number(args[0]) if args else 0,
                            angle=angle, known=0)
            return
        rot = list(target.rot)
        rot[axis] = rot[axis] + angle
        target.rot = tuple(rot)
        self.world.note("rotate", ref=target.ref_id, axis=axis, angle=angle)

    def _do_setangle(self, node: dict, args: list, ref: str) -> None:
        """`SetAngle <axis> <degrees>`: the angle of the reference, set."""
        key = self._own_ref(node, ref)
        target = self.world.get_ref(key)
        axis = self._axis_of(args[0]) if args else None
        angle = self._float_arg(args[1]) if len(args) > 1 else 0.0
        if target is None or axis is None:
            self.world.note("setangle_bad", ref=_ci(key),
                            axis=self._axis_as_number(args[0]) if args else 0,
                            angle=angle, known=0)
            return
        rot = list(target.rot)
        rot[axis] = angle
        target.rot = tuple(rot)
        self.world.note("setangle", ref=target.ref_id, axis=axis, angle=angle)

    def _call_function(self, node: dict, ref: str):
        """A function used in an expression: the value it pushes."""
        name = node["name"]
        args = [self._arg(value) for value in node.get("args", [])]
        if name == "getjournalindex":
            return INT, self.world.journal_index(self._text_arg(args[0]) if args else "")
        if name == "getitemcount":
            return INT, self.world.count_item(ref, self._text_arg(args[0]) if args else "")
        if name == "getdisposition":
            return INT, self.world.get_disposition(ref)
        if self.world.frame_model:
            value = self._call_frame_function(name, node, args, ref)
            if value is not None:
                return value
        self._record_unsupported(name, node, "call")
        return INT, 0

    def _call_frame_function(self, name: str, node: dict, args: list, ref: str):
        """The functions of decision 5, and the neutral answers of decision 4.

        None means "not one of them": the caller records it as unsupported. The value of a function that
        reads a reference uses the reference of the script, or the one written in front of it
        (`Fargoth->GetAiPackageDone`), as the ImplicitRef / ExplicitRef pair of OpenMW does.
        """
        if name not in FRAME_FUNCTIONS and name not in NEUTRAL_ANSWERS:
            return None
        line = node.get("line", 0)
        if name in NEUTRAL_ANSWERS:
            self._record_unsupported(name, node, "call")
            return INT, NEUTRAL_ANSWERS[name]
        if name == "menumode":
            # OpMenuMode: WindowManager::isGuiMode (mwscript_miscextensions.cpp:93-100).
            return INT, 1 if self.world.menu_mode else 0
        if name == "cellchanged":
            # World::hasCellChanged (mwworld_worldimp.cpp:630-633): the flag of this frame.
            return INT, 1 if self.world.cell_changed else 0
        if name == "getsecondspassed":
            # OpGetSecondsPassed: getFrameDuration (mwscript_miscextensions.cpp:159-166).
            return FLOAT, _to_float(self.world.frame_duration)
        if name == "onactivate":
            # OpOnActivate: RefData::onActivate, the flag read once.
            target = self.world.get_ref(self._ref_of(node, args, ref))
            if target is None:
                self.world.note("unknown_reference", name=self._ref_of(node, args, ref), line=line)
                return INT, 0
            return INT, 1 if target.read_on_activate() else 0
        if name == "getdisabled":
            # OpGetDisabled: !RefData::isEnabled.
            key = self._ref_of(node, args, ref)
            target = self.world.get_ref(key)
            if target is None:
                return INT, 1 if self.world.is_disabled(key) else 0
            return INT, 1 if target.disabled else 0
        if name == "getdistance":
            # OpGetDistance (the implementation is not in the OpenMW copy): the distance of the script's
            # reference and the one named, the player for "player".
            target = self._text_arg(args[0]) if args else ""
            distance = self.world.distance_from(ref, target)
            if distance is None:
                self.world.note("unknown_reference", name=target, line=line)
                return INT, 0
            return FLOAT, distance
        if name == "scriptrunning":
            # OpScriptRunning: GlobalScripts::isRunning.
            return INT, 1 if self.world.script_running(self._text_arg(args[0]) if args else "") else 0
        if name == "random":
            # OpRandom: a float in [0, limit); a negative limit ends the script.
            limit = self._int_arg(args[0]) if args else 0
            if limit < 0:
                raise InterpreterError("random_argument_out_of_range", line)
            return FLOAT, float(self.world.roll(limit))
        if name == "getstandingpc":
            # OpGetStandingPc: how many player instances stand on the reference. No physics: 0.
            return INT, 0
        if name in ("getangle", "getstartingangle"):
            # GetAngle / GetStartingAngle (Transformation): the current angle, or the one of the cell.
            key = self._own_ref(node, ref)
            target = self.world.get_ref(key)
            axis = self._axis_of(args[0]) if args else None
            if target is None or axis is None:
                self.world.note("unknown_reference", name=key, line=line)
                return INT, 0
            return FLOAT, _to_float(target.start_rot[axis] if name == "getstartingangle"
                                    else target.rot[axis])
        if name == "saydone":
            return INT, NEUTRAL_ANSWERS["saydone"]
        if name == "getsoundplaying":
            # SoundManager::getSoundPlaying (soundmanagerimp.cpp:705-715).
            key = self._own_ref(node, ref)
            target = self.world.get_ref(key)
            sound = self._text_arg(args[0]) if args else ""
            return INT, 1 if self.world.sound_playing(target.ref_id if target else key, sound) else 0
        if name == "unlock":
            # `Unlock` used as a name: the instruction has no value, and OpenMW pushes nothing.
            self._do_unlock(node, args, ref)
            return INT, 0
        return None

    # -- expressions

    def _expr(self, node):
        """One expression -> ("i" | "f", value)."""
        if node is None:
            return INT, 0
        kind = node.get("kind")
        line = node.get("line", 0)
        if kind == "int":
            return INT, _to_int(node["value"])
        if kind == "float":
            return FLOAT, _to_float(node["value"])
        if kind == "group":
            return self._expr(node["expr"])
        if kind == "neg":
            type_, value = self._expr(node["expr"])
            return type_, (-value if type_ == FLOAT else -_to_int(value))
        if kind == "variable":
            return self._variable(node["name"], line)
        if kind == "member":
            self.world.unsupported_name(f"member {node['id']}.{node['member']}", line, "expr")
            self.unsupported[f"member {node['id']}.{node['member']}"] += 1
            return INT, 0
        if kind in ("call", "instruction"):
            ref = _ci(node["explicit"]) if node.get("explicit") else self.self_ref
            if kind == "instruction":
                # an instruction used as a name: the parser already warned
                self._record_unsupported(node["name"], node, "expr")
                return INT, 0
            return self._call_function(node, ref)
        if kind == "binary":
            return self._binary(node, line)
        self.world.unsupported_name(f"expression {kind}", line)
        return INT, 0

    def _variable(self, name: str, line: int = 0):
        if self.instance.has(name):
            return self.instance.get(name)
        if self.world.has_global(name):
            type_, value = self.world.get_global(name)
            return (FLOAT if type_ == "f" else INT), value
        # ExprParser: "Parsing a non-variable string as a number" - OpenMW pushes 0.0.
        self.world.unknown_names[name] += 1
        self.world.note("unknown_name_as_number", name=name, line=line)
        return INT, 0

    def _binary(self, node: dict, line: int = 0):
        op = node["op"]
        lt, lv = self._expr(node["left"])
        rt, rv = self._expr(node["right"])
        if op in ("cmp_eq", "cmp_ne", "cmp_lt", "cmp_le", "cmp_gt", "cmp_ge"):
            if lt == FLOAT or rt == FLOAT:
                lv, rv = _to_float(lv), _to_float(rv)
            else:
                lv, rv = _to_int(lv), _to_int(rv)
            ok = {"cmp_eq": lv == rv, "cmp_ne": lv != rv, "cmp_lt": lv < rv,
                  "cmp_le": lv <= rv, "cmp_gt": lv > rv, "cmp_ge": lv >= rv}[op]
            return INT, 1 if ok else 0
        if lt == FLOAT or rt == FLOAT:
            lt, lv, rt, rv = FLOAT, _to_float(lv), FLOAT, _to_float(rv)
        else:
            lt, lv, rt, rv = INT, _to_int(lv), INT, _to_int(rv)
        if op == "plus":
            return lt, lv + rv
        if op == "minus":
            return lt, lv - rv
        if op == "mult":
            return lt, lv * rv
        if op == "div":
            if rv == 0:
                raise InterpreterError("division_by_zero", line)
            if lt == FLOAT:
                return FLOAT, lv / rv
            # C++ integer division truncates toward zero; Python floors.
            quotient = abs(lv) // abs(rv)
            return INT, quotient if (lv >= 0) == (rv >= 0) else -quotient
        self.world.unsupported_name(f"operator {op}", line)
        return INT, 0


# --------------------------------------------------------------------------- running one script


def run_source(source: str, world: World, *, name: str = "", locals_=None,
               self_ref: str = "player", end: bool = False, context: Optional[Context] = None,
               max_steps: int = 200000) -> dict:
    """Parse and run one script source. The report says what happened; the world holds the effects."""
    parse = parse_script_source(source, name=name, context=context, end=end, locals_=locals_)
    if parse.errors:
        return {"parsed": False, "parse": parse, "completed": False, "returned": False,
                "steps": 0, "unsupported": {}, "errors": [parse.errors[0]], "instance": None}
    instance = ScriptInstance(name, locals_)
    interpreter = Interpreter(world, instance, self_ref=self_ref, context=context,
                              max_steps=max_steps)
    report = interpreter.run(parse.body)
    report.update({"parsed": True, "parse": parse, "instance": instance})
    return report


def run_info(info: dict, world: World, *, speaker: str, locals_=None,
             context: Optional[Context] = None, max_steps: int = 200000) -> dict:
    """The result script of one INFO record (DialogueManager::executeScript).

    The implicit reference is the actor the player is talking to, and the locals are those of the
    script of that actor - both from dialoguemanagerimp.cpp.
    """
    return run_source(info.get("result_script", ""), world, name=info.get("id", ""),
                      locals_=locals_, self_ref=speaker, end=False, context=context,
                      max_steps=max_steps)


# --------------------------------------------------------------------------- the survey


def script_record(esm_paths, script_id: str) -> Optional[dict]:
    """One SCPT record by id: {"id", "locals": [names], "text": the source}.

    ScriptManager::getLocals of scriptmanagerimp.cpp is what the dialogue manager asks for the locals
    of the script of an actor; this is the same lookup in the file.
    """
    from esm_reader import read_record
    from mwscript import parse_script

    want = _ci(script_id)
    for path in esm_paths:
        with open(path, "rb") as f:
            while True:
                rec = read_record(f)
                if not rec:
                    break
                if rec[0] != "SCPT":
                    continue
                parsed = parse_script(rec[2])
                if _ci(parsed["id"]) == want:
                    return parsed
    return None


def actor_script_locals(esm_paths, actor_id: str) -> list:
    """The local variable names of the script an NPC_ record names ([] when it names none)."""
    from esm_reader import iter_subrecords, read_record

    want = _ci(actor_id)
    script_name = ""
    for path in esm_paths:
        with open(path, "rb") as f:
            while True:
                rec = read_record(f)
                if not rec:
                    break
                if rec[0] != "NPC_":
                    continue
                rec_id = ""
                names = []
                for sub_type, payload in iter_subrecords(rec[2]):
                    if sub_type == "NAME" and not rec_id:
                        rec_id = payload.split(b"\x00")[0].decode("latin-1", errors="replace")
                    elif sub_type == "SCRI":
                        names.append(payload.split(b"\x00")[0].decode("latin-1", errors="replace"))
                if _ci(rec_id) == want and names:
                    script_name = names[0]
                    break
        if script_name:
            break
    if not script_name:
        return []
    record = script_record(esm_paths, script_name)
    return list(record["locals"]) if record else []


def result_scripts_of(esm_path: Path) -> list:
    """Every INFO result script of one ESM, with the locals of the script of its speaker.

    The record walk is the one of mwscript_survey.collect_file; the locals come from the SCRI of the
    speaker (file_report), which is what DialogueManager::compile does.
    """
    from mwscript_survey import collect_file

    collected = collect_file(esm_path)
    actor_locals = {}
    for attachment in collected["attachments"]:
        script = collected["scripts"].get(attachment["script"].lower())
        if script and attachment["rec_id"]:
            actor_locals[attachment["rec_id"].lower()] = script["locals"]
    out = []
    for info in collected["infos"]:
        if not info["script"].strip():
            continue
        out.append({"id": info["index"], "topic": info["topic"], "speaker": info["speaker"],
                    "script": info["script"], "locals": actor_locals.get(info["speaker"].lower())})
    return out


def journal_data_of(esm_path) -> dict:
    """The journal topics of one ESM with the indexes their INFOs hold.

    The DIAL records of type journal and their INFOs are the entries the journal can add: OpJournal
    calls `addEntry` for one of them and only falls back to `setJournalIndex` for an index the journal
    does not know (the `catch` of mwscript_dialogueextensions.cpp).
    """
    import dialogue

    store = dialogue.DialogueStore.from_esm(Path(esm_path))
    out = {}
    for topic in store.topics_of_type("journal"):
        indexes = {info["journal_index"] for info in store.infos_of(topic["id"])}
        out[topic["id"].lower()] = {index for index in indexes if index}
    return out


def survey(esm_paths, globals_: Optional[dict] = None, journal_data_: Optional[dict] = None) -> dict:
    """Run every result script of the files on a fresh world model and count what was missing.

    `globals_` is the GLOB table (the starting value of every global) and `journal_data_` the journal
    topics with the indexes they hold (the DIAL records of type journal): a fresh game world still
    knows which journal entries exist, which is what decides whether `Journal` adds an entry or only
    moves the index (OpJournal and its `catch`).
    """
    globals_ = fill_globals(globals_)
    out = {"files": {}, "totals": {}}
    merged_unsupported: Counter = Counter()
    merged_supported: Counter = Counter()
    merged_errors: Counter = Counter()
    totals = {"scripts": 0, "parsed": 0, "parse_failed": 0, "comment_only": 0, "clean": 0,
              "with_unsupported": 0, "runtime_errors": 0, "step_limit": 0, "steps": 0,
              "instructions": 0, "unsupported_total": 0, "unknown_names": 0}
    samples = []
    failures = []
    effects: Counter = Counter()
    for path in esm_paths:
        scripts = result_scripts_of(Path(path))
        one = {"file": Path(path).name, "scripts": len(scripts), "parsed": 0, "parse_failed": 0,
               "comment_only": 0, "clean": 0, "with_unsupported": 0, "runtime_errors": 0,
               "step_limit": 0, "steps": 0, "instructions": 0, "unsupported_total": 0,
               "unknown_names": 0, "causes": {}, "unsupported": {}, "supported": {}, "errors": {}}
        for script in scripts:
            world = World(globals=dict(globals_ or {}),
                          journal_data={key: set(value) for key, value in
                                        (journal_data_ or {}).items()})
            report = run_source(script["script"], world, name=script["topic"],
                                locals_=script["locals"], self_ref=script["speaker"] or "player",
                                end=False)
            if not report["parsed"]:
                one["parse_failed"] += 1
                one["causes"][report["errors"][0]["cause"]] = \
                    one["causes"].get(report["errors"][0]["cause"], 0) + 1
                if len(failures) < 10:
                    failures.append({"file": one["file"], "info": script["id"],
                                     "topic": script["topic"], "cause": report["errors"][0]["cause"],
                                     "line": report["errors"][0]["line"]})
                continue
            one["parsed"] += 1
            if not report["parse"].body:
                one["comment_only"] += 1
            one["steps"] += report["steps"]
            one["unsupported_total"] += sum(report["unsupported"].values())
            one["unknown_names"] += sum(world.unknown_names.values())
            for name, count in report["unsupported"].items():
                one["unsupported"][name] = one["unsupported"].get(name, 0) + count
                if len(samples) < 20:
                    samples.append({"file": one["file"], "info": script["id"],
                                    "topic": script["topic"], "name": name})
            for entry in world.log:
                effects[entry["kind"]] += 1
            used = Counter()
            for node in _walk_instructions(report["parse"].body):
                used[node["name"]] += 1
            one["instructions"] += sum(used.values())
            for name, count in used.items():
                if name in SUPPORTED_INSTRUCTIONS:
                    one["supported"][name] = one["supported"].get(name, 0) + count
            if any(report["errors"]):
                one["runtime_errors"] += 1
                for error in report["errors"]:
                    one["errors"][error["cause"]] = one["errors"].get(error["cause"], 0) + 1
                if any(error["cause"] == "step_limit" for error in report["errors"]):
                    one["step_limit"] += 1
            elif report["unsupported"]:
                one["with_unsupported"] += 1
            else:
                one["clean"] += 1
        one["unsupported"] = dict(sorted(one["unsupported"].items(), key=lambda kv: -kv[1]))
        one["supported"] = dict(sorted(one["supported"].items(), key=lambda kv: -kv[1]))
        one["clean_with_statements"] = one["clean"] - one["comment_only"]
        out["files"][one["file"]] = one
        for key in totals:
            if key in one:
                totals[key] += one[key]
        merged_unsupported.update(one["unsupported"])
        merged_supported.update(one["supported"])
        merged_errors.update(one["errors"])
    totals["clean_with_statements"] = totals["clean"] - totals["comment_only"]
    out["totals"] = totals
    out["unsupported_top30"] = merged_unsupported.most_common(30)
    out["unsupported_distinct"] = len(merged_unsupported)
    out["unsupported_all"] = dict(merged_unsupported)
    out["supported_used"] = dict(merged_supported)
    out["runtime_errors"] = dict(merged_errors)
    out["world_effects"] = dict(effects)
    out["samples"] = samples
    out["parse_failures"] = failures
    return out


def _walk_instructions(body: list):
    """Every instruction and call node of a tree (mwscript.walk gives the same, this one is typed)."""
    from mwscript import walk

    for node in walk(body):
        if isinstance(node, dict) and node.get("kind") in ("instruction", "call") \
                and node.get("name"):
            yield node


def report_text(out: dict) -> str:
    lines = ["MWScript interpreter survey (tools/tes3tool/mwinterp.py)", ""]
    for name, one in out["files"].items():
        lines.append(f"{name}: {one['scripts']} result scripts, {one['parsed']} parsed, "
                     f"{one['parse_failed']} failed to parse")
        lines.append(f"  clean (only supported instructions): {one['clean']} "
                     f"({one['clean_with_statements']} with a statement)")
        lines.append(f"  with unsupported instructions:       {one['with_unsupported']}")
        lines.append(f"  runtime errors:                      {one['runtime_errors']} "
                     f"(step limit {one['step_limit']})")
        lines.append(f"  comment only (no statement):         {one['comment_only']}")
        lines.append(f"  instructions and calls in the tree:  {one['instructions']}")
        lines.append(f"  statements executed:                 {one['steps']}")
        lines.append(f"  unsupported instruction uses:        {one['unsupported_total']}")
        lines.append(f"  names read as the number 0:          {one['unknown_names']}")
        if one["errors"]:
            lines.append("  runtime errors by cause: " + ", ".join(
                f"{count} {cause}" for cause, count in
                sorted(one["errors"].items(), key=lambda kv: -kv[1])))
    totals = out["totals"]
    lines.append("")
    lines.append(f"all files: {totals['scripts']} result scripts, {totals['parsed']} parsed, "
                 f"{totals['parse_failed']} failed to parse, "
                 f"{totals['comment_only']} with no statement at all (a comment)")
    lines.append(f"  {totals['clean']} complete with only supported instructions "
                 f"({(100.0 * totals['clean'] / totals['parsed']) if totals['parsed'] else 0:.2f} % "
                 f"of the parsed ones), {totals['clean_with_statements']} of them with at least one "
                 f"statement")
    lines.append(f"  {totals['with_unsupported']} need at least one unsupported instruction, "
                 f"{totals['runtime_errors']} stop with a runtime error")
    lines.append(f"  {totals['instructions']} instructions and calls, "
                 f"{totals['unsupported_total']} of them unsupported, "
                 f"{out['unsupported_distinct']} distinct unsupported names")
    lines.append("the top 30 unsupported names:")
    for name, count in out["unsupported_top30"]:
        lines.append(f"  {count:>6}  {name}")
    lines.append("supported instructions used:")
    for name, count in sorted(out["supported_used"].items(), key=lambda kv: -kv[1]):
        lines.append(f"  {count:>6}  {name}")
    lines.append("world effects:")
    for kind, count in sorted(out["world_effects"].items(), key=lambda kv: -kv[1]):
        lines.append(f"  {count:>6}  {kind}")
    if out["parse_failures"]:
        lines.append("result scripts that do not parse:")
        for failure in out["parse_failures"]:
            lines.append(f"  {failure['file']} INFO {failure['info']} topic {failure['topic']!r}: "
                         f"{failure['cause']} at line {failure['line']}")
    lines.append("the first unsupported names seen, one per sample:")
    for sample in out["samples"][:10]:
        lines.append(f"  {sample['file']} INFO {sample['info']} topic {sample['topic']!r}: "
                     f"{sample['name']}")
    return "\n".join(lines) + "\n"


# --------------------------------------------------------------------------- the action log as text


def _fmt_value(value) -> str:
    """One value of an action log entry as canonical text: an int, a float as Python's shortest repr, a
    list as its items in brackets, and any text quoted with its quotes and backslashes escaped. The C++
    fake world of Tests/MwScriptRunnerTest.cpp renders the same way, which is what lets the two logs be
    hashed. Only the messagebox entry has a list field (its buttons)."""
    if isinstance(value, bool):
        return "1" if value else "0"
    if isinstance(value, int):
        return str(value)
    if isinstance(value, float):
        return repr(value)
    if isinstance(value, (list, tuple, set, frozenset)):
        return "[" + ", ".join(_fmt_value(item) for item in value) + "]"
    text = str(value)
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"') + '"'


def entry_text(entry: dict) -> str:
    """One entry of World.log: its kind, then its fields in the order note() wrote them."""
    parts = [str(entry["kind"])]
    parts += [f"{key}={_fmt_value(value)}" for key, value in entry.items() if key != "kind"]
    return " ".join(parts)


def action_text(world: World) -> str:
    """The whole action log of a world as canonical text, one entry per line.

    This is only a rendering: nothing here runs and nothing it executes changes. The hash of this text is
    what the report of every result script keeps, and the C++ runner's fake world builds the same text."""
    return "\n".join(entry_text(entry) for entry in world.log)


def action_hash(world: World) -> str:
    """The sha1 of action_text, the way mwscript.dump_hash keeps a tree dump."""
    import hashlib

    return hashlib.sha1(action_text(world).encode("utf-8")).hexdigest()


# --------------------------------------------------------------------------- the report of the runner


def actions_report(esm_path) -> dict:
    """Every result script of one ESM run on the world the survey uses.

    The rows are what Tests/MwScriptRunnerTest.cpp compares the C++ runner against: the INFO key, the
    locals the run was given, whether it completed, the unsupported names with their counts, the causes of
    the runtime errors and the hash of the action log (with its text, so a mismatch can be printed). The
    totals follow the same rules as `survey`, so the two must agree; the globals and the journal data are
    the seed of the world the survey builds, which the C++ test hands to its fake world.
    """
    from esm_reader import read_globals

    esm = Path(esm_path)
    globals_ = fill_globals(read_globals([esm]))
    journal_data_ = journal_data_of(esm)
    # `survey` hands every script `dict(globals_)`, a shallow copy: the GLOB records themselves are shared, so
    # a script can see what an earlier one of the file wrote. Here every script starts from the seed of a
    # fresh game world instead, so a row says what the script does and not what the file before it did - the
    # only way the C++ test, which walks the INFOs in the order of the store, can reach the same log.
    seed = {name: dict(glob) for name, glob in globals_.items()}
    rows = []
    seen: dict = {}
    merged: Counter = Counter()
    totals = {"scripts": 0, "parsed": 0, "parse_failed": 0, "clean": 0, "with_unsupported": 0,
              "runtime_errors": 0, "step_limit": 0, "steps": 0, "unsupported_total": 0}
    for script in result_scripts_of(esm):
        world = World(globals={name: dict(glob) for name, glob in seed.items()},
                      journal_data={key: set(value) for key, value in journal_data_.items()})
        report = run_source(script["script"], world, name=script["topic"], locals_=script["locals"],
                            self_ref=script["speaker"] or "player", end=False)
        # The key of the parse report: the topic, the INAM index of the INFO and which of its repeats this
        # is, because the index is only unique inside its topic.
        pair = script["topic"].lower() + "|" + script["id"]
        seen[pair] = seen.get(pair, 0) + 1
        row = {"key": f"{pair}|{seen[pair] - 1}", "id": script["id"], "topic": script["topic"],
               "speaker": script["speaker"], "parsed": bool(report["parsed"]),
               "completed": bool(report["completed"]),
               "unsupported": dict(sorted(report["unsupported"].items())),
               "errors": [error["cause"] for error in report["errors"]],
               "locals": list(script["locals"]) if script["locals"] else None,
               "steps": report["steps"], "hash": action_hash(world), "actions": action_text(world)}
        rows.append(row)
        totals["scripts"] += 1
        if not report["parsed"]:
            totals["parse_failed"] += 1
            continue
        totals["parsed"] += 1
        totals["steps"] += report["steps"]
        totals["unsupported_total"] += sum(report["unsupported"].values())
        merged.update(report["unsupported"])
        if any(report["errors"]):
            totals["runtime_errors"] += 1
            if any(error["cause"] == "step_limit" for error in report["errors"]):
                totals["step_limit"] += 1
        elif report["unsupported"]:
            totals["with_unsupported"] += 1
        else:
            totals["clean"] += 1
    return {"esm": esm.name, "totals": totals, "unsupported": dict(merged),
            "unsupported_distinct": len(merged),
            "globals": {name: {"type": glob["type"], "value": glob["value"]}
                        for name, glob in sorted(seed.items())},
            "journal_data": {key: sorted(value) for key, value in sorted(journal_data_.items())},
            "rows": rows}


def write_actions_report(esm_path, out_path) -> dict:
    """actions_report as a JSON file: what the C++ runner of World/MwScriptRunner.cpp is checked against."""
    report = actions_report(esm_path)
    out_path = Path(out_path)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(json.dumps(report, indent=1, sort_keys=True), encoding="utf-8")
    return report


# --------------------------------------------------------------------------- the survey of the object scripts


def scpt_records(esm_path) -> list:
    """Every SCPT of one ESM, or of a load order: [{"id", "locals", "text"}].

    The same walk as mwscript_survey.collect_file. With several files, as `ESMStore::load` does, a script of
    a later file replaces the script of the same id (case-insensitive) and a deleted SCPT drops it; the order
    of the list is the order of the first appearance of each id.
    """
    from esm_reader import read_record
    from mwscript import parse_script

    paths = [Path(p) for p in (esm_path if isinstance(esm_path, (list, tuple)) else [esm_path])]
    by_id: dict[str, dict] = {}
    for path in paths:
        with open(path, "rb") as f:
            while True:
                rec = read_record(f)
                if not rec:
                    break
                if rec[0] != "SCPT":
                    continue
                if rec[1] & 0x800:
                    key = _ci(str(parse_script(rec[2])["id"] or ""))
                    if key:
                        by_id.pop(key, None)
                    continue
                script = parse_script(rec[2])
                if script["id"]:
                    by_id[_ci(script["id"])] = script
    return list(by_id.values())


def scpt_attachments(esm_paths) -> dict:
    """What names each script: lower script name -> {"references", "objects", "cells"}.

    A reference carries its script in the SCRI subrecord of its FRMR group (a cell), an object in the SCRI
    of its own record; `mwscript_survey.collect_file` collects both, and this only counts them. In
    Morrowind.esm every script is on the object record - the cell form of the subrecord is what a plugin
    writes when it overrides one - so `references` is 0 for the ESM and the count that matters is the
    number of references whose record names the script, which `reference_ids` gives.

    `esm_paths` is one file or the files of a load order: the record of a later file replaces the record of
    the same id, so its script is the one that counts.
    """
    from mwscript_survey import collect_file

    paths = [Path(p) for p in (esm_paths if isinstance(esm_paths, (list, tuple)) else [esm_paths])]
    if len(paths) == 1:
        attachments = collect_file(paths[0])["attachments"]
    else:
        merged: dict[tuple, dict] = {}
        for path in paths:
            for one in collect_file(path)["attachments"]:
                key = (one["kind"], _ci(one["rec_id"]), _ci(one.get("cell") or ""))
                merged[key] = one
        attachments = list(merged.values())

    out: dict = {}
    for attachment in attachments:
        key = _ci(attachment["script"])
        one = out.setdefault(key, {"references": 0, "objects": 0, "cells": set(),
                                   "records": set()})
        if attachment["kind"] == "reference":
            one["references"] += 1
            if attachment["cell"]:
                one["cells"].add(attachment["cell"].lower())
        else:
            one["objects"] += 1
            one["records"].add(_ci(attachment["rec_id"]))
    return out


def seyda_neen_script_names(esm_path) -> list:
    """The scripts the references of the Seyda Neen cells carry, in the order of the cells.

    The cells are `actor_survey.seyda_neen_cells` (the exterior grids of the town and its interiors) and the
    references come from `content.load_content`. In Morrowind.esm every script is a SCRI subrecord of the
    **object** record (an ACTI, a CONT, an NPC_), not of the reference - a cell only names a script when a
    plugin overrides it - so the script of a reference is the script of the record it points at.
    """
    import actor_survey
    from content import load_content
    from mwscript_survey import collect_file

    esm = Path(esm_path)
    content = load_content([esm])
    collected = collect_file(esm)
    by_object = {_ci(attachment["rec_id"]): _ci(attachment["script"])
                 for attachment in collected["attachments"] if attachment["kind"] == "object"}
    by_reference = {_ci(attachment["cell"]): _ci(attachment["script"])
                    for attachment in collected["attachments"] if attachment["kind"] == "reference"}
    names = []
    seen = set()
    for key in actor_survey.seyda_neen_cells(content):
        cell = actor_survey._cell(content, key)
        refs = getattr(cell, "refs", None) or (cell or {}).get("refs") or ()
        for ref in refs:
            script = by_reference.get(_ci(key)) or by_object.get(_ci(ref.get("base_id") or ""))
            if script and script not in seen:
                seen.add(script)
                names.append(script)
    return names


def neutral_object_world(esm_path, script, globals_, journal_data_) -> World:
    """The world one SCPT is surveyed on: a dummy reference in one cell, the player next to it.

    `CharGenState` is -1, the value OpenMW gives a new game that skips character generation
    (mwworld_worldimp.cpp:230-236) - decision 1 of the design. Only the script itself is a script of the
    world, so `StartScript` of another name is a log line and nothing else: the row says what this script
    does, not what the script it starts does.
    """
    world = World(globals={name: dict(glob) for name, glob in globals_.items()},
                  journal_data={key: set(value) for key, value in journal_data_.items()},
                  frame_model=True)
    world.add_script(script["id"], script["text"], script["locals"])
    if world.has_global("chargenstate"):
        world.globals[_ci("chargenstate")]["value"] = -1.0
    world.player_pos = (0.0, 0.0, 0.0)
    world.player_cell = "survey"
    world.add_ref("dummy", script=script["id"], cell="survey")
    return world


def object_survey(esm_path, frames: int = 3, dt: float = 1.0 / 60.0,
                  only: Optional[list] = None) -> dict:
    """Every SCPT of one ESM run for `frames` frames on a neutral world.

    The rows are what the C++ of portion 2 is compared with, as `actions_report` is for the result scripts:
    the script, its locals, what names it, whether it parsed and ran cleanly, the unsupported names with
    their counts, the causes of the runtime errors, the steps, and the hash of the canonical action text of
    the whole run (with the text, so a mismatch can be printed).
    """
    from esm_reader import read_globals

    esm = Path(esm_path)
    globals_ = fill_globals(read_globals([esm]))
    journal_data_ = journal_data_of(esm)
    scripts = scpt_records(esm)
    wanted = [_ci(name) for name in only] if only else None
    attachments = scpt_attachments(esm)
    rows = []
    merged: Counter = Counter()
    totals = {"scripts": 0, "parsed": 0, "parse_failed": 0, "clean": 0, "with_unsupported": 0,
              "runtime_errors": 0, "step_limit": 0, "frames": 0, "steps": 0,
              "unsupported_total": 0, "attached_references": 0, "attached_objects": 0}
    for script in scripts:
        key = _ci(script["id"])
        if wanted is not None and key not in wanted:
            continue
        world = neutral_object_world(esm, script, globals_, journal_data_)
        frame_reports = []
        for _ in range(frames):
            frame_reports.append(world.frame(dt))
        steps = sum(one["steps"] for one in frame_reports)
        ran = [one for report in frame_reports for one in report["global"] + report["local"]]
        errors = [error for one in ran for error in one["errors"]]
        unsupported: Counter = Counter()
        for one in ran:
            unsupported.update(one["unsupported"])
        parsed = bool(ran) and all(one["parsed"] for one in ran)
        attached = attachments.get(key, {"references": 0, "objects": 0, "cells": set(),
                                         "records": set()})
        rows.append({
            "key": key, "id": script["id"], "locals": list(script["locals"]),
            "attached_references": attached["references"], "attached_objects": attached["objects"],
            "attached_records": sorted(attached["records"]), "cells": sorted(attached["cells"]), "parsed": parsed, "ran": bool(ran),
            "clean": bool(parsed and not unsupported and not errors),
            "completed": all(one["completed"] for one in ran) if ran else False,
            "unsupported": dict(sorted(unsupported.items())), "errors": sorted(errors),
            "steps": steps, "frames": frames, "hash": action_hash(world),
            "actions": action_text(world),
        })
        totals["scripts"] += 1
        totals["frames"] += frames
        totals["attached_references"] += attached["references"]
        totals["attached_objects"] += attached["objects"]
        if not parsed:
            totals["parse_failed"] += 1
            continue
        totals["parsed"] += 1
        totals["steps"] += steps
        totals["unsupported_total"] += sum(unsupported.values())
        merged.update(unsupported)
        if errors:
            totals["runtime_errors"] += 1
            if any(cause == "step_limit" for cause in errors):
                totals["step_limit"] += 1
        elif unsupported:
            totals["with_unsupported"] += 1
        else:
            totals["clean"] += 1
    return {"esm": esm.name, "frames": frames, "dt": dt, "totals": totals,
            "unsupported": dict(merged), "unsupported_distinct": len(merged),
            "unsupported_top": merged.most_common(40),
            # the seed of the neutral world, as `actions_report` gives it: the C++ test seeds its world with
            # the same globals (CharGenState -1) and the same journal data.
            "globals": {name: {"type": glob["type"], "value": glob["value"]}
                        for name, glob in sorted(globals_.items())},
            "journal_data": {key: sorted(value) for key, value in sorted(journal_data_.items())},
            "rows": rows}


def write_object_survey(esm_path, out_path, frames: int = 3, only: Optional[list] = None) -> dict:
    """object_survey as a JSON file, plus the .txt a person reads."""
    report = object_survey(esm_path, frames=frames, only=only)
    out_path = Path(out_path)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(json.dumps(report, indent=1, sort_keys=True), encoding="utf-8")
    out_path.with_suffix(".txt").write_text(object_report_text(report), encoding="utf-8")
    return report


def object_report_text(out: dict) -> str:
    lines = [f"MWScript object-script survey (tools/tes3tool/mwinterp.py): {out['esm']}, "
             f"{out['frames']} frames of {out['dt']} s on a neutral world (CharGenState -1, a dummy "
             f"reference, the player at the origin)", ""]
    totals = out["totals"]
    lines.append(f"{totals['scripts']} SCPT records, {totals['parsed']} parsed and ran, "
                 f"{totals['parse_failed']} did not parse")
    lines.append(f"  clean (only supported names):   {totals['clean']}")
    lines.append(f"  with unsupported names:        {totals['with_unsupported']}")
    lines.append(f"  with a runtime error:          {totals['runtime_errors']} "
                 f"(step limit {totals['step_limit']})")
    lines.append(f"  statements executed:           {totals['steps']} in {totals['frames']} frames")
    lines.append(f"  unsupported name uses:         {totals['unsupported_total']} "
                 f"({out['unsupported_distinct']} distinct names)")
    lines.append(f"  attached to references:        {totals['attached_references']}, "
                 f"to objects {totals['attached_objects']}")
    lines.append("the unsupported names:")
    for name, count in out["unsupported_top"]:
        lines.append(f"  {count:>6}  {name}")
    lines.append("the scripts that stop with a runtime error:")
    for row in out["rows"]:
        if row["errors"]:
            lines.append(f"  {row['id']}: {', '.join(row['errors'])}")
    lines.append("the scripts that run clean and do something:")
    for row in out["rows"]:
        if row["clean"] and row["steps"]:
            lines.append(f"  {row['id']}: {row['steps']} steps, "
                         f"{row['attached_references']} references, "
                         f"{row['attached_objects']} objects")
    return "\n".join(lines) + "\n"


def main(argv: list) -> int:
    if len(argv) >= 2 and argv[0] == "--actions-report":
        # python tools/tes3tool/mwinterp.py --actions-report <esm.esm> [<json>]: the report the UE test reads.
        # The default is the reports folder of this repo, not the cache_dir of config/paths.json: a worktree
        # reads its own runtime/cache/reports (mwscript.REPO_REPORT, the same place as mwscript_parse.json).
        esm = Path(argv[1])
        out = Path(argv[2]) if len(argv) > 2 else (
            Path(__file__).resolve().parents[2] / "runtime" / "cache" / "reports"
            / "mwinterp_actions.json")
        report = write_actions_report(esm, out)
        totals = report["totals"]
        print(f"mwinterp: {report['esm']} {totals['parsed']} of {totals['scripts']} result scripts ran, "
              f"{totals['clean']} clean, {totals['with_unsupported']} with unsupported, "
              f"{totals['runtime_errors']} errors, {totals['unsupported_total']} unsupported uses, "
              f"{report['unsupported_distinct']} distinct names -> {out}")
        return 0
    if len(argv) >= 2 and argv[0] == "--object-survey":
        # python tools/tes3tool/mwinterp.py --object-survey <esm.esm> [<json>]: the report the C++ of the
        # step 25 compares its frame model against - every SCPT, and the scripts of the Seyda Neen cells.
        esm = Path(argv[1])
        out = Path(argv[2]) if len(argv) > 2 else (
            Path(__file__).resolve().parents[2] / "runtime" / "cache" / "reports"
            / "mwinterp_object_survey.json")
        report = write_object_survey(esm, out)
        totals = report["totals"]
        print(f"mwinterp: {report['esm']} {totals['parsed']} of {totals['scripts']} SCPT ran "
              f"{report['frames']} frames, {totals['clean']} clean, "
              f"{totals['with_unsupported']} with unsupported, {totals['runtime_errors']} errors, "
              f"{totals['unsupported_total']} unsupported uses, {report['unsupported_distinct']} "
              f"distinct names -> {out}")
        names = seyda_neen_script_names(esm)
        town = out.with_name(out.stem + "_seyda_neen" + out.suffix)
        town_report = write_object_survey(esm, town, only=names)
        town_totals = town_report["totals"]
        print(f"mwinterp: {len(names)} scripts of the Seyda Neen cells, {town_totals['clean']} clean, "
              f"{town_totals['with_unsupported']} with unsupported, "
              f"{town_totals['runtime_errors']} errors -> {town}")
        return 0
    config = Path("config/paths.json")
    if not config.is_file():
        print(f"ERROR: {config} not found. Run from repo root.", file=sys.stderr)
        return 1
    with open(config, encoding="utf-8") as f:
        raw = json.load(f)
    data_dir = Path(raw.get("morrowind_data_path", ""))
    esm_names = raw.get("source_esms", ["Morrowind.esm"])
    paths = [data_dir / name for name in esm_names if (data_dir / name).is_file()]
    if not paths:
        print(f"ERROR: no ESM in {data_dir}.", file=sys.stderr)
        return 1
    esm = paths[0]  # the survey of the task: every result script of Morrowind.esm
    out = survey([esm], globals_=read_globals([esm]), journal_data_=journal_data_of(esm))
    reports = Path(raw.get("cache_dir", "runtime/cache")) / "reports"
    reports.mkdir(parents=True, exist_ok=True)
    (reports / "mwinterp_survey.json").write_text(json.dumps(out, indent=1, sort_keys=False,
                                                             default=list), encoding="utf-8")
    (reports / "mwinterp_survey.txt").write_text(report_text(out), encoding="utf-8")
    totals = out["totals"]
    print(f"{totals['scripts']} result scripts, {totals['parsed']} parsed, "
          f"{totals['clean']} clean, {totals['with_unsupported']} with unsupported, "
          f"{totals['runtime_errors']} errors")
    print(f"wrote {reports / 'mwinterp_survey.json'} and {reports / 'mwinterp_survey.txt'}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
