# Step 41: character statistics

Date: 26.11.2026. Specification: `docs/design/2026-11-26-runtime-step41-stats-design.md`.

## Result

The owner launched the game from the desktop on 26.11.2026 (New Game), checked the bars, the window via Tab, saving and loading: the step is accepted. Merged into main 2f513fd.

## What was done

1. **ESM records** (`Data/MwEsmParse.*`, `Data/MwContent.*`): CLAS, BSGN, SKIL, SPEL, MGEF and the full stat fields of RACE, NPC_ (NPDT 52 bytes and 12 bytes of auto-calculation), CREA.
2. **Python reference** (`tools/tes3tool/stats.py`, `tests/test_stats.py`): OpenMW 0.48 rules - player build, NPC auto-calculation in float32 with round-half-to-even, creatures; 3041 NPCs and 396 creatures, one line per actor.
3. **Stats in C++** (`Data/MwStats.*`): `BuildPlayer`, `ForNpc`, `ForCreature`, abilities (Fortify Attribute/Skill/Maximum Magicka), side effects of `SetAttribute`; skill growth, level progress, attribute multipliers, level-up (code exists, enabled in the game by step 42). Cross-checked against all reference records.
4. **Default player**: Dunmer, Battle Mage, Mage sign (`Fay`); `Birthsign` field in `config/player.example.json`.
5. **World state and dialogues** (`World/MwWorldState.*`): player stats and stats of modified actors; dialogue filters use the real skills and attributes (`FillDialoguePlayer`). Command `mw.actor_stats [skills] [ref=]` (the name `mw.stats` was taken, left as is).
6. **Scripts** (`World/MwScriptRunner.*`, `World/MwScriptWorld.*`): Get/Set/Mod/ModCurrent/GetRatio for attributes, skills, health, magicka, fatigue and level, including via `player->`.
7. **Save format 2** (`Data/MwSaveFormat.*`): sign, player stats, level progress, actor stats; format 1 is read, stats are rebuilt from scratch.
8. **Interface** (`UI/MwUiHud.*`, `UI/MwStatsWindow.*`, `UI/MwUiSubsystem.*`): three bars at the bottom left per `openmw_hud.layout`; the stats window per `openmw_stats_window.layout` opens on Tab together with the inventory (left and right); `mw.ui_shot window=stats`.
9. **Found along the way:**
   - `game.py run` without `--window` renders without a window; a manual run with a new game requires `--mem-limit-mb 8000` (the 3000 MB watchdog stops world loading).

## Checks

1. `MorrowindUE` tests: 205, 0 failed (was 198; new `MwEsmStatsRecordsTest`, `Stats`, `StatsProgress`, `StatsScript`, `MwStatsStateTest`, `Save.Stats`, `MwScriptWorld.ActorStats`). Build and packaging clean.
2. Python: `tests/test_stats.py` passes. Full `pytest tests` on main after the merge: 1182 passed, 7 failed; these 7 also fail before the merge (30737d3): local scene cache and the `mods:` line with `groundcover`.
3. Quests (`--mem-limit-mb 8000`): 359 / 3, broke 0, same as before the step. The interface work came last; quests were not re-run after it.
4. In the game: bars, stats window, values match the reference (health 45, magicka 75, fatigue 160).
5. Manual check by the owner on his own machine.

## Remaining

- Step 42: skill growth (books, trainers), level-up while sleeping.
- Skill and attribute tooltips in the window.
- Dialogue filters by health percentage and by faction rank requirements still skip the line for now.
- Red Python tests on main (7) - not from this step.