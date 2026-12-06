# Runtime plan step 14: report

Date: 2026-10-17. Status: accepted by the owner on 2026-10-17. Specification: [2026-10-16-runtime-step14-npcs-design.md](../design/2026-10-16-runtime-step14-npcs-design.md). Plan: 200-runtime-step14-npcs.md.

Commits for runtime/step14: 124802e spec and plan; 3395911 RACE records, NPC_ references of a cell, skeleton and race scale of an NPC; bcbf718 the people of the cells, budgeted build queue, race scale, mw.npcs, mw.npc_shot, probe on land; c1ceed3 NPCs built in phases across frames; cac2483 mw.fly short and legs=<n>.

Every NPC of a loaded cell now stands in its place - a body of its own race and sex made of parts on its own skeleton, with its race's scale, in the bind pose and without clothing (stage 2); creatures are still skipped (step 15).

## Owner decisions

The owner's answers to four questions (2026-10-16) - the recommended options were chosen.

- 1a: one skeletal mesh per NPC, built in a budgeted queue.
- 2a: scale by the race's height and weight, as in OpenMW.
- 3a: verify on frames of Seyda Neen and Balmora.
- 4a: thresholds - 0 hitches in the flight, memory peak no more than 15 % above step 13, traversal median no higher than 300 ms.
- Clothing stays on stage 2 (owner, 2026-10-16).

## Data

- RACE: height and weight by sex, playable and beast flags; 10 races, of which 2 beast races (Argonian, Khajiit).
- A cell's NPC_ references - its own list in the cell document; creature references remain skipped.
- Skeleton by OpenMW's rule: a beast race uses base_animkna.nif; an NPC with its own MODL uses that model; otherwise base_anim.nif or base_anim_female.nif.
- Per Morrowind.esm: 2675 NPC records, 2675 parsed, 0 errors, 56418 parts, 489 models; skeletons: base_anim.nif 1459, base_anim_female.nif 969, base_animkna.nif 243, anim_dancinggirl.nif 4.
- Race scale (OpenMW, npc.cpp adjustScale): weight scales x and y, height scales z; everything is multiplied by the reference's scale.

## World

- One skeletal mesh per NPC; built meshes are cached by skeleton plus part set, parsed NIFs by path.
- Building goes in phases across frames: parts are attached to the skeleton on the worker thread; then at most one texture, one mesh and one person per frame; budget mw.Load.NpcBudgetMs 8 ms. The first version built for 20 ms at once - the flight came out with hitches 4, 4, 2.
- Load summary: npcs=, npcs_built=, failed_npcs=, npc_build_ms=, npc_show_ms=; commands mw.npcs and mw.npc_shot.
- mw.fly short: one segment of about a minute (68 s of real time, 73 cells loaded, 39 unloaded, 83 NPCs, 0 hitches).

## Runs

- mw.npcs at -2,-9 (7 outer cells loaded around the start): shown 25, failed 0, npc_build_ms 45.4. The Seyda Neen interiors are not counted by this command.
- Start in Balmora, -3,-2: npcs 26, built 26, failed 0.
- mw.crawl (on the first world build, before the phase fix): cells 1134, failed 2 (ken's test hole, Magas Volar - the same two as before), median 274 ms, maximum 590 ms; failed_npcs 0 in all 2268 summaries.
- mw.walk (first world build): passed.
- mw.fly, 3 runs after the phase fix, on a quiet machine: hitches 0, 0, 1; mem_peak_mb 1895, 1903, 1904 (limit 2095). The single hitch: 50.9 ms on the starting cell -2,-9, render thread 58 ms, no NPC work in that frame; the owner on 2026-10-17 deemed it acceptable and moved it to the open questions.
- An earlier trio of flights (hitches 1, 2, 1, none with NPC work) was spoiled by a parallel C++ build and is not counted.
- Tests: pytest 384 passed; UE tests 60, 0 failed.
- Frames: runtime/cache/reports/s14_shots/seyda_neen_fargoth.png and balmora.png.

## Execution

- Muse: the data task; the world task (about 3 hours, stopped by the controller on the owner's word - it kept taking frames from under the water because mw.npc_shot did not set its own camera transform; the controller fixed that and a compilation error); the hitch fix (stopped by the controller after 11 flight runs, the fix taken as is); the short flight mode.
- Controller: specification, plan, reviews, merges, acceptance runs, frames.
- Owner's rule from 2026-10-17: for each fix - short checks, the full run set only with the owner's permission and with a reason.

## Step acceptance (specification section 4.2)

| Item | Status |
|---|---|
| 1. mw.npcs in Seyda Neen | done for the 25 NPCs of the loaded outer cells, failed 0; interiors not counted |
| 2. All Morrowind.esm NPCs build without errors | done: 2675 of 2675 parsed; during traversal failed_npcs 0 in all 2268 summaries |
| 3. Frames of Seyda Neen and Balmora with NPCs | taken; the owner looked |
| 4. mw.walk, mw.crawl, mw.fly within threshold | mw.walk passed; traversal median 274 ms within 300; flight - hitches 0, 0, 1 (the single one on the starting cell was moved by the owner to the open questions); memory peak within tolerance |
| 5. Python and C++ tests pass | done - pytest 384 passed, UE tests 60, 0 failed |
| 6. Owner looks in the game | the owner accepted the step on 2026-10-17 based on the frames, without a separate in-game viewing |

## What remains open

- The hitch at the start of the flight on cell -2,-9 (render thread), unrelated to NPCs.
- Creatures and actor collision: step 15. Clothing, armor, animation: stage 2.
- mw.crawl and mw.walk were not rerun after the phase fix.

## Tech debt

- From step 12: Ashstorm and Blight look like Overcast.
