# Step 39: Saving and Loading

Date: 17-19.11.2026. Specification: `docs/design/2026-11-17-runtime-step39-save-design.md`.

## What was done

1. **Format** (`Data/MwSaveFormat.*`): one JSON per slot, `format` = 1. Header: slot name, real time, cell, game date, character name, list of content files. Sections `world` (all `UMwWorldState` fields and `SeededNpcs`), `environment` (time, weather, regions, wind, `Random` state), `player` (cell, position and rotation in Morrowind units), `scripts` (running global scripts with locals). Text is stable: keys sorted, lossless double. Reading - first parse the whole file, then apply; unknown key - a warning, missing key - new-game value.
2. **Slots** (`World/MwSaveGame.*`, `World/MwSaveCommands.cpp`): `Saved/MwSaves/<slot>.json`, written atomically via `.tmp`. Commands `mw.save`, `mw.load`, `mw.saves`, `mw.save_dump`; F5/F9 - `quicksave`. Saving is queued and written at the end of the frame, after scripts. Saving is forbidden: dialog, container, book, loading screen, flight, quest run.
3. **Loading**: file checked before the world is modified, `ResetToWorldStart` (now also resets global scripts), sections applied, `Travel` to the saved cell; time and scripts are paused until the cells are built.
4. **Quests with a midway load** (`quests --save-midway`): at the midpoint of each quest's route, `mw.save` and `mw.load` in the same process.
5. **Menu on Esc** (`UI/MwMainMenu.*`): Return, New, Save, Load, Exit on `menu_*` textures from `Morrowind.bsa`; time, weather, and scripts paused while the menu is open. New game and exit - with confirmation.
6. **Save and load windows** (`UI/MwSaveLoadWindow.*`): new slots on top (name, cell, game date, real time), deletion with confirmation. A foreign plugin set - a "Load anyway / Cancel" window with a list of differences; from the console and F9 - loading with a warning line.
7. **Beyond the specification, found along the way:**
   - static materials of the underwater distortion (`World/MwWaterLook.cpp`) and parents of the swaying (`World/MwWind.cpp`) without a root - GC freed them on map change, the remaster crashed on transition; added `AddToRoot`;
   - after `mw.load` and `mw.coc`, objects of the previous map (about 530 materials and 500 textures) lived up to 60 s: UE 5.8 does a full GC pass once per `GTimeBetweenPurgingPendingKillObjects`. Now the loader's first idle after a transition does `FlushRenderingCommands` + `CollectGarbage` (`World/MwWorldSubsystem.cpp`). Three consecutive loads: materials 564 / 564 / 564, previously 564 / 1098 / 1098;
   - "New game" lost global variables (3 of 143): `ResetToWorldStart` cleared them, and the dialog cache did not reseed (`SeedGlobalsFromContent`, `World/MwWorldState.cpp`);
   - the confirmation window did not accept Enter: focus moved to the first button.

## Checks (acceptance, section 8 of the specification)

1. Round-trip test over all sections: texts A and B are equal; forgotten-field test (`static_assert` on the size of `UMwWorldState` with a hint to update the format).
2. Round trip in Seyda Neen's shop: save in the shop, exit outside, ring of Fargoth, load - player in the shop, no ring, barrel untouched. Before and after snapshots differ only in time, weather, `random100`, and the pawn's Z by 1e-6.
3. Same after a process restart - the same differences.
4. Quests (`--mem-limit-mb 8000`): regular 359 passed / 3 failed (HR_FindTharen, MV_ParalyzedBarbarian, B7_DrathaHort); with a midway load - the same result and list, 374 `midway save+load` lines, no part killed by the limiter (peak 2.5-4.0 GB per part).
5. Broken file, `format` 2 - refusal with a message, world untouched; foreign plugin set - choice window, Cancel leaves the world untouched (test `MorrowindUE.Menu.SlotCheck`).
6. Menu: frames of the menu, save and load windows, confirmations; world hour when opening and closing the menu is equal (9.08 / 9.08), after closing it continues. New game: world as at start (position, inventory, containers, 143 globals); cancel changes nothing. Exit: Cancel - game continues, Exit - process terminates itself with code 0. Slot deletion: file and line disappear.
7. Build, tests 194/0 (previously 178), packaging clean. Startup of classic and remaster without windows.

## Decisions

- One JSON per slot, no binary format and no compression: readable by eye, comparable with `diff`.
- Saving - at the end of the frame, after scripts: no script is saved midway.
- Forced GC after a transition - in the loader's first idle, not right after `OpenLevel`: there the render thread still holds draw lists of the old map, and the collector considers objects alive.
- Menu and window labels - in English, as in the original (the game data is English).

## Not done / open

- No frame thumbnails in slots (specification: later, at the owner's discretion).
- After a new game, three references have no local variable records (values zero, as by default) - scripts of these references had not yet run within 900 frames.
- The first log entry on a regular start is dated 0/0/1, after a new game - 16/7: the date of a regular start is wrong, it was so before this step too.
- Window buttons were checked with commands (`mw.menu press=`, `mw.ui_press`), not with the mouse.