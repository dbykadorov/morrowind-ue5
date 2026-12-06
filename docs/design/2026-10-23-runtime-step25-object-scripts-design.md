# Runtime plan step 25: object scripts and global scripts (stage 5, part 2)

Date: 2026-10-23. Status: approved by the owner on 2026-10-23 (decisions 1-6 - per the proposals in section 3).

Basis: roadmap, stage 5; step 24 (dialogue scripts) was accepted
on 2026-10-23. Reference - OpenMW 0.48 (`vendor/OpenMW-src`).

## 1. What already exists

- Step 24: MWScript parsing (`Data/MwScript`), executor (`World/MwScriptRunner`, `IWorld` interface), world for
  scripts (`World/MwScriptWorld`), the `mwinterp.py` reference and the C++-vs-Python comparison on all dialogue
  scripts.
- The executor runs a script once, from start to finish. There are no scripts that run every frame.
- Activation (space, E) always performs the default action: door, item, container, conversation.

## 2. What the survey showed (Morrowind.esm)

- 632 SCPT scripts; no SSCR records (startup scripts). OpenMW's global script `Main` always runs (`mwscript_globalscripts.cpp:203-208` `addStartup`):
  every frame it sets `Random100` and when `CharGenState == 1` (new game with character creation) it starts `CharGen`
  and `Startup`.
- In 22 cells of Seyda Neen (streets and interiors) there are 65 references with scripts, 25 distinct scripts:
  - **character creation** - 14 scripts (`CharGenBoatNPC`, `CharGenClassNPC`, `CharGenDagger`, etc.): race and
    class menus, control locking, hints. In our game the character is ready, there is no creation;
  - **`CharGenDisable`** - 22 objects: `if ( CharGenState >= 0 ) return else disable`. These are items only
    needed during character creation (they currently sit in the world);
  - **marker variables** - `LocalState` (Fargoth), `nolore` (4 NPCs): they only declare variables;
  - **behavior** - `bed_standard` (10 beds, rest menu), `sound_boat_creak` (6, boat creaking script),
    `signrotate` (3, swinging signs), `treestumpScript` (stump: journal entry on OnActivate),
    `lookoutScript` (Fargoth's night walks, AI), `fallingScript` (falling Tarrr, AI and death), etc.
- The most frequent unsupported functions in these scripts: MenuMode 12, OnActivate 11, GetDistance 10,
  GetSecondsPassed 7, Activate 7, Xbox 7, Say/SayDone 5/4, GetDisabled 4, CellChanged 2; further on: AI (AiTravel,
  AiWander), menus (Enable*Menu, ShowRestMenu), player control, sounds, Rotate/SetAngle.

## 3. Owner decisions (2026-10-23)

| # | Question | Decision (Opus proposal, accepted) |
|---|---|---|
| 1 | Game-start state | `CharGenState = -1`, like OpenMW at startup without character creation (`mwworld_worldimp.cpp:230-236`, `bypass`): `Main` does not start creation, `CharGenDisable` removes the 22 creation items, creation scripts stay silent |
| 2 | Where object scripts run | Like OpenMW: on references in active cells (the player's cell and the 3x3 neighbors outside, the current interior); distant loaded cells do not run scripts |
| 3 | Activating an object with a script | Like OpenMW: if the object's script reads OnActivate, space hands the activation to the script, and the default action happens only via the `Activate` command |
| 4 | Commands without their own systems | AI, creation and rest menus, player control - written to the log once and skipped; functions return neutral values (`SayDone` = 1, `GetAiPackageDone` = 1). Sounds (`PlaySound3D`, `PlayLoopSound3DVP`, `Say`) - via the step 12 sound system |
| 5 | Scope of new functions | MenuMode, OnActivate, Activate, GetDistance, GetSecondsPassed, GetDisabled, CellChanged, StartScript, StopScript, ScriptRunning, Random, Unlock, GetStandingPC, Rotate / SetAngle / GetStartingAngle |
| 6 | Acceptance | The Python reference and C++ match on all 632 scripts (parsing) and on per-frame scenarios; in game: the 22 creation items are gone, the stump writes a journal entry on OnActivate, signs and the boat creaking script work if sounds are in; script time per frame in the log is under 1 ms (was 0.5 ms; raised by the owner on 2026-10-24 after measuring 0.68-0.72 ms in the most loaded segments of a short flight, bytecode is a fallback for later); a short flight without new stutters, memory up to 2.5 GB; the owner's playthrough |

## 4. Architecture

- **Script instance** - the script tree (parsed once per SCPT) and local variables. The instance lives on the
  reference (local script) or in the global script list. Local variables are already stored in the world state
  by reference (step 23), and they stay there.
- **Frame.** The world subsystem once per frame runs the global scripts, then the local scripts of references in
  active cells, like OpenMW's `World::update` -> `LocalScripts` and `GlobalScripts`. Each instance runs from start
  to finish or until `return`. The step limit remains.
- **Events.** OnActivate - a reference flag that the script reads once (like `RefData::onActivate`); CellChanged -
  a frame flag of a cell change; MenuMode - whether an interface window is open.
- **Global scripts.** A list started by name; `StartScript`, `StopScript`, `ScriptRunning`; `Main`
  is started at startup.
- **Comparison with the reference.** `mwinterp.py` gets a frame model: the same script, the same events and time,
  an action log per frame. C++ is compared against it on all 632 scripts (parsing) and on a set of scenarios (stump,
  bed, sign, `CharGenDisable`, `Main`).

## 5. Batches for the Muse (preliminary)

1. Reference: frame model in `mwinterp.py`, new functions, survey of the 632 scripts (how many run cleanly).
2. C++: instances, frame, events, new functions on a fake world; comparison with the reference.
3. Game: scripts on references in active cells, global scripts and `Main`, `CharGenState = -1`, activation via
   OnActivate/Activate, script time in the log.
4. Sounds and signs (if in scope), `mw.script_test` with real input (stump, creation items), acceptance runs.

Each batch is estimated at 60-90 minutes. Tasks that build the game run one at a time.
