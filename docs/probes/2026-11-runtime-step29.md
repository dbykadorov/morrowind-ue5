# Runtime plan step 29: report (Tribunal and Bloodmoon expansions)

Date: 03.11.2026. Status: accepted by the owner on 03.11.2026 (main 112facc). Specification:
[2026-11-03-runtime-step29-expansions-design.md](../design/2026-11-03-runtime-step29-expansions-design.md).

Commits for runtime/step29 (on top of main 2e5e398):
- 58477d0 / 77badad - specification, owner decisions 03.11.2026;
- 5260e8e (merge 211ed12) - portion 1: full version by default, SSCR start scripts, Solstheim out of the scene;
- 2fe9b92 (merge 779e892) - portion 2: quest survey and routes in load order;
- 955795a - merge of a fix from main (item id case in the C++ executor, 021961b);
- 57674c4 - `game.py quests`: 4000 MB memory watchdog for quest runs (owner decision 03.11.2026), output
  without crashing on Tribunal characters;
- a29c62b (merge fc04f2f), 3556bc7 - portion 3: routes do not go into exteriors outside the scene;
- b9940c3 - quest report: a route that the simulator cannot pass is SIM_FAIL; `quest_set_all` set of 362 quests;
- b5df5f2 - the global `Random100` seed in a route is held until the next quest;
- this report.

## What was done

- **Full version by default**: `content_files` - Morrowind.esm + Tribunal.esm + Bloodmoon.esm (`game.py`,
  `paths.example.json`; the config takes precedence). The "Morrowind only" preset is `content_files: ["Morrowind.esm"]` in
  `config/paths.json`.
- **Start scripts** (SSCR) of all load-order files run on a new game and after a world reset
  `mw.quest_batch`: in the game log `start: start script tribunalmain (Tribunal.esm)`, `marktrstartscript`,
  `tribfabattackcheck`, `bmstartupscript (Bloodmoon.esm)`.
- **Solstheim out of the scene**: the scene key `exterior_files: ["Morrowind.esm"]` - only the exterior meshes
  defined by Morrowind.esm enter the scene (1404 meshes; 155 Solstheim meshes are out of the scene). `mw.coc` on them says "not in scene".
  Interiors of all files are in the scene: Mournhold opens.
- **Quest tools** (`quest_survey.py`, `quest_routes.py`) read the entire load order following OpenMW rules
  (a later record replaces, a deleted one removes, dialogs via INFO chains). On Morrowind.esm alone the reports match
  the step 28 reports field for field (verified in portions 2 and 3). A route that needs a mesh outside the scene gets
  the reason `exterior_cell_<x>,<y>_not_in_scene`.

## Quest run results 03.11.2026

`game.py quests`, set `config/quest_set_all.json`, 13 parts, watchdog threshold 4000 MB. No crashes, no watchdog kills and
no repeated parts. Peak working set 3106 MB (step 28 on Morrowind alone: 1892-2082 MB), video memory 2.3-3.3 GB.
The report was assembled from the part logs of the run (370 quests before portion 3) and a single run of town_ald_ienas after fix
b5df5f2; 8 Solstheim quests that portion 3 made unbuildable were removed from the set.

| Result | Total | Morrowind | Expansions | What it is |
|---|---|---|---|---|
| PASS | 359 | 340 | 19 | quest completed in the game up to the last index |
| FAIL | 3 | 3 | 0 | reasons below |
| SIM_FAIL | 3 | 0 | 3 | route exists, the simulator cannot pass it |
| NOT_ROUTABLE | 48 | 19 | 29 | route cannot be built (13 Bloodmoon quests - Solstheim out of the scene) |
| MISSING | 195 | 140 | 55 | the quest needs a system that does not exist in the game yet |
| BROKEN | 150 | 130 | 20 | layer 1 did not find what writes one of the indices |
| total | 758 | 632 | 126 | |

Step 28 (Morrowind only): PASS 340, FAIL 1, NOT_ROUTABLE 15, MISSING 145, BROKEN 131.

### Lost Morrowind PASS (22) - all explained

Tribunal and Bloodmoon modify Morrowind journal records: they add a quest name and a "completed" flag to earlier
indices (for example, HR_FindTharen: 100 and 110 are both "completed"). Layer 1 takes the first completing index, so
the quest's last index shifts, the path to it changes - and with it the verdict. All 22 quests had their last index changed:

| Quest | Index | Current result |
|---|---|---|
| FG_DissaplaMine, FG_Telasero, FG_Vas, HR_CowardDisgrace, IL_Damsel, IL_RescueHermit, IL_RescueRagash | 105-200 -> 100 | MISSING: AI, combat, positioning |
| HH_DisguisedArmor, TT_MaarGan | 110-200 -> 100 | MISSING: combat |
| HH_GuardMerchant | 200 -> 100 | MISSING: AI, positioning |
| IL_GnisisBlight, TT_Assarnibibi, TT_Compassion, TT_CuringTouch, TT_MinistryHeathen | 110-200 -> 100 | MISSING: magic (TT_MinistryHeathen and combat) |
| HH_BankFraud | 110 -> 100 | MISSING: variables |
| TG_BalmoraDefenses, TG_EbonyStaff | 110 -> 100 | MISSING: factions and crimes |
| HR_OldFlame, IL_Courtesy | 110 -> 100 | NOT_ROUTABLE: an earlier topic line answers first |
| EB_Shipment, town_Sadrith | 50 -> 30, 110 -> 50 | NOT_ROUTABLE: no path to the last index |

### New Morrowind PASS (22)

9 - by the same shift of the last index (the path to an earlier completion does not require the missing system, for example
MS_WhiteGuar 80 -> 40, MV_RichTrader 120 -> 25); 13 - a `Function_Local` / `Function_NotLocal` condition on three
files that layer 1 considers answered (HH_ReplaceDocs, MG_ReturnBook, town_ald_ienas and others; on Morrowind.esm alone -
"variables"). Why the condition became answered was not investigated separately: all 13 pass in the game.

### FAIL (3)

- **B7_DrathaHort** - as in step 28: the greeting performs `ModDisposition -25`, the simulator does not apply it.
- **HR_FindTharen, MV_ParalyzedBarbarian** - on Morrowind.esm alone they were MISSING (magic); in the full version the path
  is shorter and the quests became "ready". In the game a local NPC script (`fedrisTharenScript`: `GetCommonDisease == 0`,
  `hisin_deep_raed`: `GetSpell "WitchWither" == 0`) moves the journal to 70 / 65 before the conversation: the actor's disease and
  spell functions are not implemented in the game and return 0, i.e. "healthy". The fix is reading NPC spells (the
  magic system); layer 1 does not see such speaker scripts on the path.

### SIM_FAIL (3)

BM_Airship, BM_Morale (`choice_not_offered`), MS_BattleBots1 (`filter_picked_another_info`) - simulator
discrepancies, as in step 28 before portions 2-25; before fix b9940c3 the report showed them as "not in the set".

### Missing systems (195)

| System | Quests affected | Only this |
|---|---|---|
| combat | 77 | 22 |
| magic | 66 | 22 |
| AI | 45 | 7 |
| variables | 45 | 11 |
| positioning | 37 | 3 |
| menus and controls | 28 | 13 |
| factions and crimes | 19 | 8 |
| skills and progress | 4 | 3 |
| services | 1 | 1 |

## Final checks

| Check | Result |
|---|---|
| build, `checks.py ue` | build 0; 104 tests, 0 failed (the 2 previous failures ObjectSurvey / ResultScripts were fixed by 021961b) |
| pytest | portion 2: 85 + 1016 passed; portion 3: 22 + 920 passed; after the merge: `test_quest_routes.py` + `test_quests_report.py` + `test_load_order.py` 105 passed (after the stub fix 3556bc7), `test_quests_report.py` + `test_game.py` 51 passed |
| loading three ESM | `content_ms=1437.8 files=3 exteriors=1559 interiors=1328`, `scene_ms=416.9 cells=1404` |
| start, ring, journal | `start_test`, `ring_quest_test`, `journal_test` PASS (portion 1) |
| Mournhold | `--start "Mournhold, Armory"`: cells=1 failed_cells=0, placed=98 |
| first set (ring + 20 quests) | 21/21 after b5df5f2 |
| `game.py quests` | 359 PASS out of the 362-quest set; 3 FAIL above |

## What remains open

- Memory: the peak working set in a quest batch grew from ~2000 to ~3100 MB (data of the three ESM). The measurement was taken while
  virtual machines were running; it was not repeated on a quiet machine. The `game.py run` watchdog is still 3000 MB - ordinary scene
  runs fit into it, quest batches run with 4000.
- The actor's disease and spell functions (`GetCommonDisease`, `GetBlightDisease`, `GetSpell`, `GetSpellEffects`) - part of the
  magic system; until then HR_FindTharen and MV_ParalyzedBarbarian remain FAIL.
- Layer 1: which local speaker scripts on the path can move the journal themselves (as above) - it does not see them.
- Solstheim exterior - discussion with the owner after the step (decision 1 of the specification).