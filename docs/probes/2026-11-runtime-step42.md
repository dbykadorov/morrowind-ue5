# Step 42: character growth

Date: 26-27.11.2026. Specification: `docs/design/2026-11-26-runtime-step42-growth-design.md`.

## Result

Accepted by the owner on 27.11.2026: items 1-4 verified by the owner in the game, items 5 (training, cancel, Goodbye) and 6 (saving and loading) - at the owner's request via the `mw.train_input_test elone` command with real mouse clicks, PASS.

## What was done

1. **Movement driven by stats**: speed, jump and load (encumbrance from inventory weight / (Strength * `fEncumbranceStrMult`)); recalculated when Speed, Athletics, Acrobatics, current and maximum fatigue and load change.
2. **Fatigue**: running, swimming and jumping spend fatigue (`fFatigueRunBase/Mult`, `fFatigueSwimWalk*/SwimRun*`, `fFatigueJumpBase/Mult`); recovery every second (`fFatigueReturnBase`, `fFatigueReturnMult`, `fEndFatigueMult`); the HUD bar shows this.
3. **Growth from movement**: Athletics - type 0 per second of running, type 1 per second of swimming; Acrobatics - type 0 per jump; via `MwStats::UseSkill` with progress from `SKIL`.
4. **Growth messages**: skill raised - HUD message (`sNotifyMessage39`); level progress reached `iLevelUpTotal` - `sLevelUpMsg`.
5. **Rest and wait**: the T key opens the window (`mwgui_waitdialog`): 1-24 h via the < and > buttons, "Rest"/"Wait" buttons, "Until healed". Time advances hour by hour through the weather (game hour, `GameHour`, `DaysPassed`, `Day`, `Month`, weather). Sleep restores health, magicka and fatigue by the hour; waiting - only fatigue. Sleep is forbidden in a cell (CELL flag 0x04), in the air and underwater; the window does not open (`Rest_PlayerIsInAir`, `Rest_PlayerIsUnderwater`); a bed via `ShowRestMenu` opens the window with sleep regardless of the cell flag; `GetPCSleep` (1 during sleep).
6. **New level window** after sleep (`mwgui_levelupdialog`): class image, `sLevelUpMsg`/`Level_Up_LevelX` text, attributes with multipliers from `LevelupAttributeMultiplier`, choose exactly three, OK button, no Esc. Applies `MwStats::LevelUp`: level +1, attributes, health per `fLevelUpHealthEndMult`, progress reset.
7. **Books and scrolls** (`mwgui_bookwindow`, `mwgui_scrollwindow`): text via the `BookTextParser` port, line-by-line wrapping across pages, WINDOWS-1252 quotes, `%PCName`/`%PCRace`/`%PCClass` placeholders, teaching book once (skill +1, marked as read), "Take" for a book in the world, click on a book in the inventory.
8. **Trainers**: a Training line above the topics, a training window with three skills and prices from `getBarterOffer` (Commerce, Personality, Luck, fatigue, disposition); lesson: skill +1, gold deducted, 2 hours, the conversation closes.
9. **Save format 3**: read books and running/swimming counters; formats 1 and 2 are read.
10. **Commands**: `mw.run`, `mw.rest`, `mw.levelup`, `mw.read_book`, `mw.train`, `ui_shot window=rest|levelup|book|training`.

**Found along the way:**
- Esc closed windows bypassing their `OnKey` (windows could not be reopened, the level window closed on Esc) - fixed in `SMwWindow`.
- Journal layout moved a whole section to a new page - for books, line-by-line wrapping mode.
- ESM is read as Latin-1, quotes 0x93/0x94 were "?" - for books, converted to WINDOWS-1252 (dialogues probably have the same issue, not touched).
- `-ExecCmds` splits commands by commas.
- `mw.key` does not understand `after=`.
- Deferred commands were cancelled by the shared 1800-frame limit.

## Checks

1. `MorrowindUE` tests: 213, 0 failed (was 205).
2. Quests (`--mem-limit-mb 8000`): PASS 359, FAIL 3, broke 0, fixed 0 (758 quests, set 362; NOT_ROUTABLE 48, SIM_FAIL 3, MISSING 195, BROKEN 150).
3. In the game: sleep 8 h 9:03 -> 17:04; level 2 with attributes +1 and health 45 -> 49.1; Commerce 5 -> 6 for 80 gold and +2 hours; Training line at Elone.
4. Acceptance error: after "Cancel" in the training window the dialogue did not close - `CloseWindow` did not return input to the window under the closing modal; fixed, the lesson now ends the conversation via Goodbye. `mw.train_input_test elone` (without a window): lesson 209 gold, skill 5 -> 21, dialogue closed; without gold the lesson is rejected, Cancel, a Goodbye click closed the dialogue; saving and loading restored skill 21, gold 123 and the read book - PASS.

## Remaining

- A visual check of fatigue drain while running (at the start the character gets stuck against obstacles; drain verified by test).
- Esc in the book and rest windows from the keyboard - not checked separately.
- Interrupting sleep, fall damage, trading - not goals of this step.
- WINDOWS-1252 encoding in dialogues - a separate task.