# Runtime plan step 18: report

Date: 2026-10-19. Status: accepted by the owner 2026-10-19. Specification: [2026-10-18-runtime-step18-idle-all-design.md](../design/2026-10-18-runtime-step18-idle-all-design.md). Plan: 240-runtime-step18-idle-all.md.

Commits for runtime/step18: aedf3ac spec and plan; c47833a sections with the same material merged; e0d03fc layered animation sources; 4e570fb idle on every actor, update rate by screen size; 5a747c5 roadmap, the performance step; 2368206 bundled PSO cache; f611198 roadmap, the start hitch is the ray tracing pipeline state of Lumen.

Every NPC and every creature of every cell now stands in its idle animation, female and beast NPCs included, with fewer draw calls, update rate by screen size and the bundled PSO cache; hitches during fly-throughs remain an open question of the performance step.

## Owner decisions

The owner's answers to four questions (2026-10-18).

- 1: update rate by screen size (the engine's URO), no update when the actor is not rendered.
- 2: merging sections with the same material.
- 3: the bundled PSO cache in this step.
- 4: at the end, fly-throughs x3 and a walk: hitches no higher than step 15 (3, 3, 1), memory up to 2.5 GB, walk median up to 300 ms; an on-foot pass is not needed.
- Work in small parts for Muse, one big run at the end.

## Animation layers

- As in OpenMW (npcanimation.cpp:515-524): first xbase_anim.kf, then the skeleton's KF (female, beast), then the NPC's own model; the last layer that has the group wins.
- Female NPCs take idle from xbase_anim.kf: xbase_anim_female.kf has only idle4, idle5, walkforward; mw.verify_anim checks the idle of a female NPC.
- Bipedal creatures get xbase_anim.kf first (creatureanimation.cpp:38); this was added in part 2.

## Idle everywhere and update rate

- Idle for every NPC and every creature of every cell (mw.Anim.Idle 0 turns it off).
- The engine's URO with OnlyTickPoseWhenRendered: the game thread at 100 fartgots is 4.9-5.5 ms with URO versus 6.0-6.3 ms without; the GPU is noisy, 14.5-20 ms. The URO parameters are shared per owner (AMwCell), so in the world the rate resolves per cell; "not rendered, not updated" stays per actor.
- Short fly-throughs with idle everywhere: hitches 1, 0, 0 (step 17 with idle everywhere: 3, 5, 7).

## Section merging

Skeletal mesh sections with the same material are merged before building.

- Fartgot: 27 -> 14 sections; on a short fly-through of 70 actor models 1761 -> 912 sections.
- 100 fartgots (frame / game thread / GPU, ms): 23.4 -> 15.5, 4.8-5.1 -> 5.0, 11.2 -> 10.6-10.9.

## PSO cache

- game.py run --record-pso records, game.py pso-merge merges, the packaging puts the cache into the package (127 entries).
- At startup: "PSOPrecacheState: Missed" 77 -> 0, new PSO lines 78 -> 0.
- The start hitch remained: the D3D12 ray tracing graphics pipeline state of Lumen is built in 124-155 ms and is not covered by the PSO cache. The note docs/notes/2026-10-pso-cache.md was corrected (the -Sort value on the merge).

## Final runs

- UE tests 68, 0 failed; pytest 569 passed.
- mw.fly x3: hitches 1, 2, 5; mem_peak_mb 1975, 1974, 1961. Most hitches are 50-77 ms with low threads (the same as in steps 15-16); the start hitches are at -2,-9, one of them has the game thread at 76.8 ms.
- mw.crawl: 1134 cells, 2 errors (ken's test hole, Magas Volar), median 248 ms, maximum 540 ms; failed_npcs 0 and failed_creatures 0 in all 2268 summaries.

## Execution

- Muse in four parts with logs and intermediate checks every 10 minutes: part 3 about 45 minutes, part 1 about an hour, part 2 about an hour, part 4 about an hour and a half.
- Controller: specification, plan, source loading (character.cpp), reviews, merges, final runs.
- During the step the owner saw the engine message "[VSM] Non-Nanite Marking Job Queue overflow" on screen; it went into the performance step as the first item.

## Step acceptance

Item 4 of the specification.

| Item | Status |
|---|---|
| 1. Idle for every actor, female and beast NPCs included | done |
| 2. mw.fly x3 hitches no higher than step 15 (3, 3, 1) | 1, 2, 5: the third run is higher; the hitches remain an open question |
| 3. Memory up to 2.5 GB and walk median up to 300 ms | done (1975 MB, 248 ms) |
| 4. Tests pass | done |

## What remains open

- The performance step (roadmap section 3.2): VSM Non-Nanite Marking job queue overflow, hitches in the middle of fly-throughs, the start hitch of the Lumen ray tracing graphics pipeline state, URO per cell.
- Idle2-9 from AI data; clothes and armour (step 19).