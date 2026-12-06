# Step 42: Character Growth

Basis: step 41 (attributes) was accepted by the owner on 26.11.2026, main 2f513fd. Reference - OpenMW 0.48 (`vendor/OpenMW-src`, tag openmw-0.48.0; missing files are downloaded there as well, not into git).

## 1. Why

In step 41 the character gained attributes, but they do not change and affect nothing. In this step the character starts to grow: skills rise from books, trainers, running and jumping, the level increases during sleep, and the attributes themselves change speed, jump and fatigue. Growth must be visible in the game, not only in a window.

Owner decisions of 26.11:
- the step includes resting and waiting with level-up, reading books, training with a trainer (specification of step 41);
- attributes affect movement and grow from it;
- the approach - porting OpenMW rules into data modules with C++ tests on numbers computed according to OpenMW (a Python reference is not needed: the formulas are short).

## 2. Goals, non-goals, anti-goals

Goals:
1. **Movement from attributes.** `MwWalkRules::PlayerInputs` receives the real Speed, Athletics, Acrobatics, current and maximum fatigue, and normalized load (inventory weight / (Strength * `fEncumbranceStrMult`)). Speeds and jump are recomputed whenever any of this changes.
2. **Fatigue.** Running, swimming and jumping spend fatigue (`character.cpp`: `fFatigueRunBase/Mult`, `fFatigueSwimWalk*/SwimRun*`, `fFatigueJumpBase/Mult`). Fatigue recovers every second (`actors.cpp`: `fFatigueReturnBase`, `fFatigueReturnMult`, `fEndFatigueMult`). The HUD bar shows it.
3. **Growth from movement.** Athletics: type 0 for each second of running, type 1 for a second of swimming. Acrobatics: type 0 for a jump. Via `MwStats::UseSkill` with progress from `SKIL`.
4. **Growth messages.** A skill increased - HUD message `sNotifyMessage39` ("Your %s skill increased to %d."). Level progress reached `iLevelUpTotal` - `sLevelUpMsg`. As in `NpcStats::increaseSkill`.
5. **Resting and waiting.** The T key opens a window (`mwgui_waitdialog.cpp`): a slider for 1-24 hours, "Rest"/"Wait" buttons, "Until you recover", "Cancel". Time passes quickly with a progress bar; the game hour, `GameHour`, `DaysPassed`, `Day`, `Month` and the weather advance. Sleep restores health, magic and fatigue per hour (`actors.cpp` `restoreDynamicStats`/`calculateRestoration`), waiting - only fatigue, as in OpenMW.
6. **Where sleeping is forbidden.** The cell flag "no sleeping" (`CELL` `DATA` 0x04) leaves only waiting; the refusal captions and texts are the same GMSTs that `waitdialog` uses. In the air and underwater the window does not open (`Rest_PlayerIsInAir`, `Rest_PlayerIsUnderwater`, messages from GMST). Beds: the script function `ShowRestMenu` opens the window with sleep regardless of the cell flag, as in OpenMW.
7. **Level-up.** After sleep, if progress >= `iLevelUpTotal`, the level-up window opens (`mwgui_levelupdialog.cpp`): the class picture, the `sLevelUpMsg`/`Level_Up_LevelX` text from GMST, 8 attributes with multipliers from `LevelupAttributeMultiplier`, exactly three chosen, an OK button. `MwStats::LevelUp` is applied: level +1, attributes, health per `fLevelUpHealthEndMult`, progress reset.
8. **Books and scrolls.** Activating a book in the world or using it in the inventory (that item action already exists in the step 22 inventory; if it does not exist - a click on the book) opens the book window (`mwgui_bookwindow.cpp`, two pages, page turning, "Take", "Close") or the scroll window (`mwgui_scrollwindow.cpp`, one scrollable page). The text - via the ready-made `MwBookTypesetter`. If the book has a skill (`BKDT` skillId >= 0) and it has not been read yet - the skill gets +1 (`increaseSkill`), and the book is marked as read forever (`NpcStats::flagAsUsed`). "Take" from the world moves the book into the inventory, like picking up an item.
9. **Trainers.** Reading NPC services (`AIDT`, Training flag) and class services. In a dialogue with a trainer - a "Training" button (`sServiceTrainingTitle`), the training window (`mwgui_trainingwindow.cpp`): the trainer's three best skills with prices, a skill button, the player's gold. The price is `iTrainingMod` * the skill base, via the barter formula `getBarterOffer` (Barter, Personality, Luck, fatigue, reaction; reaction - what dialogues already compute, otherwise the base value from the NPC record). Refusal if the player's skill is not below the trainer's skill (`sServiceTrainingWords`) or not below the governing attribute (`sNotifyMessage17`). Training: skill +1 via `increaseSkill`, gold to the trainer, +2 hours of game time, screen dimming.
10. **Scripts.** `ShowRestMenu`, `GetPCSleep` (1 during sleep) work; the rest does not change.
11. **Save format 3.** Added read books with a skill and everything needed to continue (running/swimming seconds in the counter). Formats 1 and 2 are read.

Non-goals:
- fall damage (there is no player death, that is the combat step);
- sleep interruption by creatures (`SleepCreature` of the region) - there is no AI and combat;
- skill growth from combat, magic, trade, persuasion, lockpicking (their steps);
- trading (`Barter`) and other services besides training;
- character creation, class selection;
- skill and attribute hints in the attributes window - if cheap, otherwise later.

Anti-goals:
- movement noticeably differs from step 41 at the same numbers, or a pedestrian gets stuck without fatigue in a way that prevents moving (OpenMW: at zero fatigue speed does not drop to zero, jump is weaker) - check on OpenMW values;
- quests below 359/3 or a broke appeared, and it is not investigated;
- save formats 1 and 2 fail to load;
- rest time moves the weather, sky or clock differently than normal time passage (a sky jerk, a broken date);
- the new step's windows lose the mouse or Esc, like the start screen layer in step 40.

## 3. Approaches

- **1. Porting OpenMW rules into data modules (`Data/MwStats`, `Data/MwWalkRules`, a new module for rest and training) with C++ tests on OpenMW numbers, then wiring into the game and windows (chosen by the owner).** This is how step 41, walking and dialogues were done.
- **2. Rules directly in the character and windows.** Rejected: without verification against OpenMW, formula errors are not visible by eye.
- **3. A Python reference for everything.** Rejected: the formulas are short, a reference is only justified for tricky arithmetic like NPC auto-calculation.

## 4. Data and formulas

- Sources (already in vendor): `character.cpp` (running, swimming, jumping, fatigue, Athletics and Acrobatics growth), `mwmechanics_actors.cpp` (restoration), `mwmechanics_npcstats.cpp` (growth, level, `flagAsUsed`), `mwclass_npc.cpp` (`skillUsageSucceeded`, load), `mwclass_book.cpp`, `mwworld_worldimp.cpp` (`canRest`, `advanceTime`).
- To download: `mwgui_waitdialog.cpp/.hpp`, `mwgui_levelupdialog.cpp`, `mwgui_bookwindow.cpp`, `mwgui_scrollwindow.cpp`, `mwgui_trainingwindow.cpp`, `mechanicsmanagerimp.cpp` (`getBarterOffer`, `rest`), the layouts `openmw_wait_dialog.layout`, `openmw_levelup_dialog.layout`, `openmw_book.layout`, `openmw_scroll.layout`, `openmw_trainingwindow.layout`.
- All numbers - GMSTs from the loaded content.
- Load: the player's inventory weight is computed from item record weights (already read).

## 5. Interface

```
 Rest (T)                          New Level
 +---------------------------+     +-----------------------------+
 | 21:00, 16 Last Seed       |     | [class picture]             |
 | Hours of rest: 8  [====--]|     | You have reached level 2    |
 | [Rest] [Until you recov.] |     | Strength x2   Intelligence x1|
 | [Wait]        [Cancel]    |     | Willpower x3  [3 chosen]    |
 +---------------------------+     |              [OK]           |
                                   +-----------------------------+
 Book: two pages, [<] [>] [Take] [Close]
 Scroll: one page with scrolling, [Take] [Close]
 Training: trainer's skills with prices, your gold, [Cancel]
```

- Layouts - per the downloaded `.layout` files, textures - from the BSA (book `tx_menubook*`, scroll `scroll.dds`), like the windows of steps 21-27.
- All new windows are modal, Esc closes them (except the level-up window: only OK after choosing three attributes). The mouse works (checked by hand, the lesson of step 40).
- The T key - rest (as in Morrowind). Nothing is added to the Esc menu.

## 6. Saving

- Format 3: format 2 plus a list of read books with a skill and running/swimming seconds counters. Bump `WorldStateFieldSize` if not enough, with the same `static_assert`.
- Slots of formats 1 and 2 load: no read books, counters 0.

## 7. Verification

- C++ tests:
  - speeds, jump and fatigue drain/recovery on 3-4 sets of attributes computed by hand according to OpenMW (in the spirit of `MwWalkRulesTest`);
  - Athletics and Acrobatics growth from running seconds and jumps;
  - rest: restoration for N hours of sleep and waiting, `canRest` for the cell flag, air, water;
  - level-up after sleep: the window appears only at progress >= `iLevelUpTotal`;
  - a book with a skill raises it once; a book without a skill - nothing;
  - training prices and refusals;
  - time: 8 hours of rest advance `GameHour`/`Day` the same as 8 hours of time passage;
  - save format 3, loading 1 and 2.
- Runs: tests, quests (359/3, broke 0, changes investigated), frames of each window, verification commands like `mw.rest hours= sleep=`, `mw.read <book>`, `mw.train <npc> <skill>` (names - at the implementer's discretion, check that they are not taken, the lesson of step 41).
- Owner acceptance: running spends fatigue and raises Athletics; T - rest, sleep, a new morning; read a training book; train with a trainer; gain a level and choose attributes.

## 8. Implementer (controller) decisions, the owner may adjust

- Fall damage is not done: there is no player death. Acrobatics growth type 1 (falling) is postponed along with it.
- There is no sleep interruption.
- T - the rest key.
- The trainer for acceptance - the nearest NPC to the start with the Training flag (find via `AIDT`; if there is none in Seyda Neen - the first one on the way to Balmora), the implementer names it in the report.
- Read books are stored by record id (like `flagAsUsed`), not by reference: a second copy of the same book does not grant the skill.

## 9. What remains for the implementer

- A new module for rest and training or extending `MwStats` - depending on size.
- How often to recompute the character's speeds: on every attribute change or once per frame.
- Screen dimming during rest and training - if cheap, otherwise only the progress bar.