# Runtime plan step 28: report (quest auto-run, quest verification layer 2)

Date: 03.11.2026. Status: accepted by the owner on 03.11.2026. Specification:
[2026-10-25-runtime-step28-quest-routes-design.md](../design/2026-10-25-runtime-step28-quest-routes-design.md).

Commits for runtime/step28 (on top of step 27):
- 8e30b70 / 3121cee - specification, owner decisions of 25.10.2026;
- f3a4c8c - data-driven routes and a Python simulator (`tools/tes3tool/quest_routes.py`): 316 routes, 195 pass
  the simulator;
- ee98b04 - in-game executor `mw.quest_run` / `mw.quest_batch` (`World/MwQuestRun.cpp`);
- 3ea1055 - batch of all routes that passed the simulator (`config/quest_set_all.json`);
- merges up to 80fd3f0, data 4787fe3 - the planner and simulator were aligned with the OpenMW dialogue
  filter and with the in-game executor; the number of quests passing in-game grew from 204 to 340;
- merge 12ea92d - the `game.py quests` report;
- this report.

## What was done

- **Routes** (`quest_routes.py`): for every ready layer-1 quest - a journal path to the last index (search in the
  index graph, skipping the branch that closes off the rest of the path), steps: teleport to a reference, talk, topic,
  answer choice, activation, sit requirement (item, relation, rank, index of another quest, global variable, death,
  player gender / race / faction), expected journal index. Every route is replayed by the simulator on the Python
  reference; a quest without a route gets an exact reason with the line (INFO) number and the condition.
- **Executor** (`mw.quest_run <id>`, `mw.quest_batch <file>`): reset the world to a new-game start before each quest,
  Random100 = 0, seeds, steps through the dialogue and activation logic, journal index check after each step, a
  PASS / FAIL line per quest. The answer choice only presses the button that the last line actually showed.
- **Report** (`scripts/game.py quests`): the batch runs in chunks of 30 quests (one long batch hits the memory watchdog
  when video memory is occupied by other processes), a chunk is retried if the game crashed or was killed; the table
  `runtime/cache/reports/quest_runs.json` / `.txt` - one line per layer-1 quest, reason groups, comparison with the
  previous run (broken / fixed / new).

## Run results of 03.11.2026

`venv/Scripts/python.exe scripts/game.py quests`, set `config/quest_set_all.json` (341 quests), 12 chunks, 08:00-08:17
(about 17 minutes, the "no longer than one night" condition met with margin). No game crashes and no chunk retries; the
peak working set was 1892-2082 MB against a 3000 threshold.

| Result | Quests | What it means |
|---|---|---|
| PASS | 340 | quest completed in-game up to the last index |
| FAIL | 1 | B7_DrathaHort, reason below |
| NOT_ROUTABLE | 15 | no route can be built from the data, each has a reason |
| MISSING | 145 | the quest needs a system that does not exist in the game yet |
| BROKEN | 131 | layer 1 did not find what writes one of the quest's indexes |
| total | 632 | all Morrowind.esm quests |

Ready layer-1 quests: 356 - of these 340 pass (95.5%), 1 FAIL, 15 without a route.

### FAIL

- **B7_DrathaHort**, step 8: button 1 is not shown. Dratha's greeting (INFO 6982233912908919046) performs
  `ModDisposition -25`: the relation set by the seed (80) drops to 55, and a different line of the same text answers
  the topic, without buttons. The simulator does not apply the greeting's result script to the relation - a divergence
  between simulator and game, the simulator fix is deferred.

### Without a route (15)

| Group | Quests | Reason |
|---|---|---|
| script without an available action | DA_Boethiah, DA_MolagBal, DA_Sheogorath, HT_EddieAmulet, HT_EddieRing, IC4_scrib_A | the index is written by an object or creature script that the executor cannot activate or call |
| greeting says goodbye immediately | IC0_ImperialCult, IC_guide, MV_CultistVictim | an unconditional greeting ends the conversation with `Goodbye` |
| an earlier topic line answers first | B6_CurioHort, HR_MudcrabNest, town_Tel_Vos_ashur | its condition cannot be turned off: a previous journal index cannot be reverted, a death cannot be undone |
| filter function without support | MT_WritOran | index 10 requires `RankRequirement` (not implemented in dialogue) |
| needs a worn item | TG_SS_Generosity1 | the global TGglove is written by a script when the gloves are worn; the executor does not wear items |
| no reference to the speaker | MV_InnocentAshlanders | a line for any speaker; no suitable reference exists in the cells |

### Missing systems (145)

A quest may wait on several systems. "Only this" - the quest will open as soon as that one system appears.

| System | Quests affected | Only this |
|---|---|---|
| magic | 51 | 15 |
| variables (scripts writing variables outside dialogue) | 46 | 17 |
| combat | 44 | 10 |
| AI | 31 | 5 |
| menus and controls | 24 | 15 |
| positioning | 21 | 2 |
| factions and crimes | 15 | 7 |
| skills and progress | 5 | 3 |
| services | 1 | 1 |

### "Broken" for layer 1 (131)

For one or more of the quest's indexes, layer 1 did not find what writes it (`no_advancer_for_index`; 5 quests have no
indexes at all). In 96 of 131 an intermediate index was not found, the last one is reachable; in 35 the last one is
unreachable. Almost the entire main quest falls here. Usually the index is written by a script that layer 1's analysis
does not link to the quest.

## Final checks

| Check | Result |
|---|---|
| pytest | 1008 passed, 8 skipped (without `data`); `tests/test_quest_routes.py` 77 passed; `tests/test_quests_report.py` + `tests/test_game.py` 47 passed |
| `game.py quests`, 341 quests | 340 PASS, 1 FAIL (B7_DrathaHort) |
| first set (ring + 20 Seida Nin and Balmora quests) | 21/21 (02.11.2026) |

## What remains open

- B7_DrathaHort: the simulator must apply the greeting's result script (ModDisposition) before the next line.
- Render crash in `FDeferredShadingSceneRenderer::SetupRayTracingRenderingData` (02.11.2026, once, did not recur).
- Layer 1: 131 quests with indexes written by a script - link such scripts to quests so the quests move to ready; some
  of them will also require new systems.
- 145 quests wait on systems (table above) - the map for the next steps: magic, script variables, and combat affect the
  most quests.
- The sample check with real input (owner decision 4) exists for the ring quest (`mw.ring_quest_test`); a sample of
  10-20 quests with real input has not been done.