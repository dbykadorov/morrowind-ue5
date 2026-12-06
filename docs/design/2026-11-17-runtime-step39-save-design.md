# Step 39: saving and loading (stage 9 of the roadmap)

Basis: roadmap, stage 9 - the final stage of the first
playable scene ("can save and continue"). Owner decision of 17.11.2026: after graphics (steps 30-38)
we move to the gameplay part, saving first, then combat and magic.

## 1. Why

The player exits the game and continues from the same spot: the same cell and position, the same inventory, journal, quest
and world state. Saving comes before combat and magic so that each following system immediately writes its own state and
doesn't have to be retrofitted later.

Success: quests are completed with saving and loading in the middle of the run with the same result as without them (359/3); the owner
is saved and loaded from a Morrowind-style menu.

## 2. What already exists

- `UMwWorldState` (`World/MwWorldState.h`, a GameInstance subsystem) holds all world changes, and its comment already
  says that stage 9 saving writes it:
  - taken references, opened containers and their contents, the player's inventory, inhabitant inventories;
  - the player character (`FMwPlayer`), known topics, relation, reputation, ranks and faction reputation, "dead" ones;
  - disabled references (`Disabled`), the journal (`MwJournal::FJournal`), the game clock for journal stamps;
  - global variables, script local variables by reference.
- `ResetToWorldStart` returns the world to a new-game state (step 28, quest verification) - the basis for loading without
  restarting the process.
- `FMwEnvironment` (`Data/MwEnvironment.h`, in `UMwGameInstance`): time, time scale, weather, weather by region,
  hours until the weather changes, random number generator, wind.
- `UMwGameInstance::Travel(World, FMwTravelTarget)` moves the player to a cell and position (used by doors and
  `mw.coc`).
- Running global scripts live in the frame world (`World/MwScriptWorld.h`: `StartScript`, `ScriptRunning`,
  `RunningGlobalScripts`).
- The step 21 interface: windows, buttons, lists, Morrowind frames (`UI/MwUiWindow`, `MwUiWidgets`, `MwUiSubsystem`).
  There is no Esc menu.
- Step 28 quest verification: `scripts/game.py quests`, 13 parts, result 359/3 (HR_FindTharen,
  MV_ParalyzedBarbarian, B7_DrathaHort), run with `--mem-limit-mb 8000`.

## 3. Goals, non-goals, anti-goals

Goals:
- saving to a slot and loading from a slot: from a menu, quick F5/F9, console `mw.save <name>` / `mw.load <name>`;
- after loading, the world is indistinguishable from the world at the moment of saving in everything the world currently remembers;
- loading works both in the same process and after restarting the game, and from any cell to any cell.

Non-goals:
- compatibility with Morrowind (`.ess`) and OpenMW (`.omwsave`) saves;
- autosaving (on cell change, on rest) - separately later;
- the "Settings" and "Credits" windows of the main menu;
- state that the world currently doesn't remember even on cell reload (for example, if a door's "open"
  state currently doesn't survive cell unload, saving doesn't write it either). The implementer checks and records
  the list of such places in the report - these are future tasks, not defects of this step;
- state of future systems (health, magic, combat) - their steps will add their own fields themselves.

Anti-goals (a failure, even if it "works"):
- loading that "almost" restores the world: a quest after loading proceeds differently than without it;
- silently lost data: an unknown field, a read failure, or a foreign plugin set without telling the player;
- a corrupted slot on a write failure (we write to a temporary file and rename);
- changing the behavior of the classic and the remaster: saving doesn't depend on the preset.

## 4. Owner decisions (17.11.2026)

1. Step 39 is saving (not combat, magic, or graphics leftovers).
2. Interface: quick save and load (F5/F9) plus an Esc menu in the Morrowind style with a slot list.
3. Format: our own JSON file per slot (option 1 below).

## 5. Design options

1. **Our own JSON per slot - chosen.** Explicit code writes every field of `UMwWorldState`, the environment, the player, and the scripts;
   loading is `ResetToWorldStart`, then applying the file and moving the player. The file is human-readable, the test compares
   the state before and after as text; `config/player.json` and `config/start_after_chargen.json` are built the same
   way. The downside - a new field is easy to forget; the round-trip test covers it (section 8).
2. The engine's `USaveGame` with binary serialization - rejected: the state is not from UPROPERTY (struct maps, the journal,
   local variables), storage would have to be redone; a binary file can't be compared in a test.
3. A change log and replay on load - rejected: replaying scripts and `random100` rolls may diverge.

## 6. Design

### 6.1. Save file

- Directory: `<Saved>/MwSaves/` (in a packaged game - `Saved` next to the game). A slot is one file `<slot>.json`;
  quick save is the slot `quicksave`. The file name comes from the slot name: safe characters, length limited. (My choice.)
- Writing is atomic: `<slot>.json.tmp`, then rename.
- Header: `format` (format version number, starting with 1), name, display name of the slot, save time by
  real clock, the cell and its name for the list, game date and time, character name, list of content files
  (ESM/ESP in load order; groundcover is not included - it doesn't affect state), graphics preset for
  information only.
- Body: sections by state owner:
  - `world` - all fields of `UMwWorldState` from section 2;
  - `player` - cell (key like `MwLeveled::CellKey`), position and rotation in Morrowind coordinates, mode (walking;
    developer flight is not saved);
  - `environment` - time, time scale, weather state and transition, weather by region, hours until the weather changes,
    region, wind, random number generator state; `FixedWeather` (developer key) is not written;
  - `scripts` - running global scripts with their local variables and target (`StartScript ... Target`),
    rotations and positions of references that scripts changed (`SetAngle`, `SetPos`, etc.), if the world currently remembers them.
- Key order and number format are stable so that two saves of the same state match as text (the round-trip
  test needs this). Floating-point numbers are lossless (round-trip).

### 6.2. Loading

1. Read and validate the whole file before any world changes. A parse error or a `format` newer than ours - refuse with
   a message, the world is untouched.
2. A different content-file list - a warning in a window with the choice "Load anyway" / "Cancel" (as in
   Morrowind); from the console and F9 - load with a warning line in the log and on screen. (My choice.)
3. `ResetToWorldStart`, then apply all sections, then `Travel` to the saved cell and position. Scripts and
   time are paused until the start cells are ready (the step 21 loading screen).
4. Unknown keys in the file - a line in the log, not an error (for future versions). Missing keys - new-game
   value and a line in the log.

### 6.3. When saving is not allowed

A dialogue, container, or book window is open, a loading screen is running, the player is in developer flight, `mw.quests` is running.
Saving is refused with a Morrowind-style message (`MessageBox`/HUD line). Loading is always possible, except on
a loading screen.

### 6.4. Esc menu

Modeled on the Morrowind main menu (OpenMW `mainmenu.cpp`, `savegamedialog.cpp`), on the step 21 widgets:

```
        [ Return ]
        [ New Game ]
        [ Save ]
        [ Load ]
        [ Quit ]
```

- Buttons - menu textures from the player's BSA (`menu_*`), as in the original; if a texture is missing - a step 21 text button.
- While the menu is open, the game is paused: time, scripts, weather, world sound.
- "New Game" - `ResetToWorldStart` and start as after character creation (step 26), with confirmation.
- "Save": a window with a slot list (newest on top) and a name field; choosing a slot overwrites it after
  confirmation; buttons "Save", "Delete", "Cancel".
- "Load": the same list; in the slot line - name, cell, game date and real save time; buttons
  "Load", "Delete", "Cancel". Deletion - with confirmation.
- A frame thumbnail in the slot - not in this step (owner's option later).
- Esc in an open window closes the window (as now), Esc in the game opens the menu.

### 6.5. Commands and keys

- F5 - quick save to `quicksave`, F9 - quick load from it; a confirmation line on screen.
- `mw.save <slot>`, `mw.load <slot>`, `mw.saves` (list), `mw.save_dump <file>` - a text snapshot of the current
  state in the same format without writing a slot (for tests and comparison).

## 7. Strata portions

Portions of 30-60 minutes, Opus writes the assignments and verifies.

1. **S1 - format core.** Writing and reading all sections `world`, `environment`, `player`; `mw.save_dump`;
   round-trip unit tests: filled state -> JSON -> state -> JSON, texts are equal; a broken file and
   a newer `format` - refusal without world changes.
2. **S2 - scripts and the "world doesn't remember" inventory.** Running global scripts with local variables,
   script-changed rotations and positions; checking what survives cell unload now, list in the report.
3. **S3 - in-game loading.** `mw.save`/`mw.load`/`mw.saves`, F5/F9, travel to a cell, the 6.3 restrictions; an in-game round:
   save in an Interior, go outside, load, the state snapshot is equal; the same after restarting the process.
4. **S4 - quests with loading in the middle.** Quest verification mode where each quest is saved and loaded
   in the middle of the route (after half the steps) and after a process restart for one part; result 359/3, the same
   list.
5. **S5 - menu and windows.** Esc menu, save and load windows, pause, confirmations, plugin
   warning; frames to the owner.
6. **S6 - acceptance.** Build, tests, packaging, quests normal and with loading, menu frames, report.

## 8. Acceptance

1. Round-trip unit test for all sections: two texts are equal; every field of `UMwWorldState` is covered (the test fails if
   a field is added to the state but not to the format - the approach is up to the implementer, for example a field counter or
   filling all fields and comparing).
2. In game: save in the Sadrith Mora Telvanni office (interior), go outside, take Fargota's ring, load -
   the ring is not in the inventory, the barrel is in its previous state, the player is in the office; `mw.save_dump` snapshots before and after are equal.
3. The same after restarting the game (`mw.load` in a new process).
4. Quests: a normal run 359/3 and a run with loading in the middle 359/3, the same list of unpassed ones.
5. A broken file, a newer file, a foreign plugin set - messages to the player, the world untouched (except "load
   anyway").
6. Menu: menu frames, save window and load window with slots; time pause (hours before and after the menu are equal).
7. Build, tests 0 failed, packaging - 0; classic and remaster - start frames unchanged.

## 9. Clarifications (after specification review, Opus decisions)

1. **What counts as "the world is indistinguishable".** Everything is saved that currently survives cell
   unload and reload. Inhabitants and creatures currently don't walk (no movement AI), there is no combat, `Lock`/`Unlock` are only
   handled by script, but the world doesn't store them; an open door and inhabitant equipment are rebuilt from scratch. A difference in such places
   is acceptable if it exists without saving on cell reload too; S2 lists them in the report. The criterion is
   359/3 and equal snapshots, not "everything like OpenMW".
2. **The `mw.save_dump` snapshot** - exactly what saving writes, in the same format. Derived state that
   is rebuilt from scratch (contents of containers not yet opened, inhabitant inventories before first access) is not written:
   it is determined by the reference generator. Already opened containers (`Containers`) and already filled inhabitant inventories
   (`NpcInventories` together with the `SeededNpcs` set of the frame world) are written so that loading doesn't re-roll them.
   The "before = after" check is done both in the same process and after a restart (acceptance 2-3).
3. **Reference keys** - the same ones the state uses now: `CellKey` + FRMR number for taken references and containers,
   reference id for `Disabled`, local variables, and relation. References created during play (`PlaceAtPC`,
   `PlaceAtMe`) don't exist in the world yet, no creation journal is needed; when they appear, their step will add a section.
4. **Quests with loading (S4).** The route cursor, step, and dialogue session stay in `MwQuestRun` and are not
   saved. Saving and loading are done between route steps, when the dialogue is closed, in the same process.
   A process restart is verified by acceptance 3, not by a quest run.
5. **Scripts at the moment of saving.** `mw.save`, F5, and the menu queue the save; it runs at the end
   of the frame, after the script frame (`UMwWorldSubsystem::Tick`), so no script runs halfway.
   MWScript has no timers (script time is counted by scripts in local variables via `GetSecondsPassed`), they
   are saved as locals.
6. **Plugin comparison** - content-file names in order, case-insensitive. Size and hash are not compared.
7. **Menu pause** - up to the implementer, but with the condition: don't break `Travel` and the loading screen, and after closing
   the menu the game clock, weather, and scripts continue from the same value (acceptance 6). Loading from the menu first
   closes the menu and lifts the pause.
8. **After loading** the cells around the player are built by `Travel` the same way as when traveling through a door; the HUD (clock,
   captions) re-reads the state. There are no spell effects yet.

## 10. What the implementer decides

- Code structure: a separate save module (for example `Data/MwSaveFormat` for JSON and `World/MwSaveGame` for
  applying), function and file names.
- How the test catches a forgotten field.
- The format of individual sections inside the JSON (nesting, key names), if it is stable and human-readable.
- Which exact menu button textures to take, window layout modeled on OpenMW.