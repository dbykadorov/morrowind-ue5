# Runtime plan step 28: automatic quest playthrough in the game (quest verification layer 2)

Date: 2026-10-25. Status: approved by the owner on 2026-10-25 (decisions 1-4 and 6 per the proposals; 5 by default).

Basis: roadmap, sections 3.3 (three quest verification layers) and
3.4 (order: after the journal - layer 2, then graphics). Reference - OpenMW 0.48.

## 1. What already exists

- **Layer 1** (`tools/tes3tool/quest_survey.py`, step 27): 632 quests of Morrowind.esm; for each one the journal
  indices, reachability from the start, "what moves the index" (a dialogue line: topic, speaker, conditions; or an
  object script) and a verdict. 356 are ready for our systems; in them 1359 places where a dialogue line moves the
  index, and 56 - an object script.
- **Game**: dialogue with dialogue-line scripts (steps 23-24), object scripts and activation via OnActivate (step 25),
  start after character creation (step 26), journal (step 27); checks with real input (`mw.ring_quest_test`,
  `mw.journal_test`); `game.py run` - a game without a window, 60 frames per second, a memory watchdog.

## 2. Goal and boundaries

For each ready quest a route is built from data and played through in the game without a human; the result is a
PASS / FAIL table (at which step and why) for all quests, which can be run overnight and compared with the previous
run.

Not included: quests that lack systems (combat, AI, magic, etc.) - they stay in the layer 1 table with a reason;
routes that require walking on foot or pathfinding (we have no AI for moving the player).

## 3. Owner's decisions (2026-10-25)

| # | Question | Decision |
|---|---|---|
| 1 | How to reach NPCs and objects | Teleport to the reference (cell and position from data); no walking or pathfinding |
| 2 | Items the quest asks to bring | Hand them into the inventory before the step and mark in the report "item granted by the check"; finding the item's source - later |
| 3 | Conditions outside the route (relation, faction rank, other quests) | Set before the quest whatever layer 1 listed as requirements, and mark it in the report; a quest that needs more - FAIL with a reason |
| 4 | Input level | A batch - directly through the dialogue and activation logic (fast, without a window); a sample of 10-20 quests - with real input, like `mw.ring_quest_test`, to also check the interface |
| 5 | Quest isolation (default) | One game per batch, the world state is reset to the start before each quest; randomness (Random100) with a fixed seed |
| 6 | First goal and acceptance | First the ring quest and 20 quests of Seyda Neen and Balmora; then all 356 in one overnight run; acceptance - a table for all 356 with FAIL reasons, broken down by groups, and a run no longer than one night |

## 4. Design

- **Routes** (Python, `tools/tes3tool/quest_routes.py`): from `quest_survey.json` and ESM data for the quest's path
  to the last index - steps: stand at the reference (cell, position), talk, ask the topic, pick a response, activate
  the object, have the item, the expected journal index after the step. References and positions - from the ESM
  cells. The result - `quest_routes.json`; a quest for which no route can be built gets a reason.
- **Executor** (C++, `mw.quest_run <id>` and `mw.quest_batch <file>`): world reset, requirements, route steps,
  journal index check after each step; one result line per quest.
- **Report** (`game.py quests`): launches a batch, collects the lines into `quest_runs.json` and `quest_runs.txt`,
  compares with the previous run (what broke, what got fixed).

## 5. Portions for the Muse (preliminary)

1. Routes in Python and tests (the ring quest yields a known route).
2. Executor in C++ and the ring quest along its route.
3. A batch of 20 quests, the report, analysis of FAIL reasons.
4. All 356 quests in an overnight run, the final table.

Portions of 60-90 minutes. Heavy runs - when the machine is stable.
