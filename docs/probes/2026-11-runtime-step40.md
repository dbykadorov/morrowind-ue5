# Step 40: Start screen and acceptance of the first scene

Date: 20-21.11.2026. Specification: `docs/design/2026-11-20-runtime-step40-first-scene-design.md`.

## Result

On 21.11.2026 the owner ran the game without the console, passed the ring of Fargoth, saved and loaded: the first scene is "playable" (roadmap section 2).

## What was done

1. **Showcase mode** (`UI/MwStartScreen.*`, `MwStart::ShouldShowMenu`): the screen is shown at startup without `-MWStart`, `-ExecCmds`, and `-MWNoMenu`; `-MWMenu` always shows it (`game.py run --menu`). Quests, tests, and command runs start into the world, as before.
2. **Menu map** (variant A): the same map, `AMwGameMode::StartPlay` reads the scene (needed for travel to the slot's cell) and builds no cells; the world is built by `AMwGameMode::StartWorld` - on the "New game" button or immediately without the screen. The screen - a layer `UMwUiSubsystem::StartLayer` above the HUD and below windows, not a window in the stack.
3. **Screen**: a random `Splash/*.tga` full screen, buttons `menu_newgame`, `menu_loadgame`, `menu_exitgame` (shared widget `SMwMenuButton` with the Esc menu of step 39). "Continue" - the word in the game font x2 in text colors, without a frame (`menu_return` is labeled Return).
4. **Buttons**: Continue - first slot of `ListSlots()`, no slots - no button; foreign plugins - step 39 choice window; broken slot - window with OK, screen remains. New game and Exit without confirmation. Load - step 39 window over the screen, Cancel returns to the screen. Esc on the screen does nothing.
5. **Music**: `Music/Special/morrowind title.mp3` on loop while the screen is open; on entering the world it stops, then world music.
6. **Verification commands** (`World/MwDevCommands.cpp`): `mw.start_menu press=<continue|newgame|load|exit>`, `mw.ui_shot window=start`, `after=` for `ui_shot`/`ui_press`/`start_menu`, `mw.save_damage slot= from= kind=truncate|plugins`.
7. **Found along the way:**
   - loading a slot from the "Load" window on the screen did not close the screen: title music played in the world, Esc did not work (`MwStart::LoadSlotWithScreen` - a single place where loading closes the screen);
   - an unreadable slot file did not appear in `ListSlots()`, and "Continue" silently took an older slot; now it is a "does not read" line (can be deleted in the load window);
   - screen buttons could not be pressed with the mouse (found by the owner): the cursor and UI input were enabled only when a window was in the stack; `ApplyInputMode` accounts for the screen (`WantsPointer`);
   - HUD messages are drawn under the screen: while the screen is open, `ShowMessage` shows a window with OK.

## Checks

1. `MorrowindUE` tests: 198, 0 failed (previously 194; new `StartScreen.ShowDecision`, `StartScreen.ContinueSlot`, `StartScreen.BrokenSlot`, and others). Build and packaging clean.
2. Runs with `--menu`: New game - player at -2,-9, `title music stopped`; Continue - most recent slot loaded; Load - Cancel - screen; loading from the window - world music, menu on Esc; Exit - code 0; foreign plugins - window, "Load anyway" loads; broken slot - error window, code 0; Load - Cancel - New game - time runs, no pause.
3. A run without `--menu` starts straight into the world (scene ready line, no screen lines).
4. Quests (`--mem-limit-mb 8000`): 359 / 3, broke 0. The later fixes touch only the screen (input, messages while the screen is open), the automation does not open the screen - quests were not repeated after them.
5. Manual playthrough by the owner on his own machine: buttons, ring of Fargoth, saving, loading.

## Remaining

- Not goals of the step: character creation, intro video, "Settings", "Credits", combat, movement AI.
- The error window on the screen was verified by a frame, the OK response - by log (`mw.ui_press msgbox` responds immediately, `after=` does not apply to it).