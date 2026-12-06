# Runtime plan step 15: report

Date: 2026-10-17. Status: accepted by the owner on 2026-10-17. Specification: [2026-10-17-runtime-step15-creatures-design.md](../design/2026-10-17-runtime-step15-creatures-design.md). Plan: 210-runtime-step15-creatures.md.

Commits for runtime/step15: e9b41ed spec and plan, creature survey; 10ea8b4 Ashstorm and Blight settings (tech debt of steps 11-12); 4485560 the collision box of an actor; 7b09492 merge of the box task; 7cd0d08 CREA flags, LEVC records, the leveled rule, creature references of a cell; 3460e86 merge of the ESM task; f40f2b9 creatures in the cells, one box collider per actor, mw.creatures, mw.bump; 1b8a9d6 actors kept out of ray tracing, interior loads without the per-frame limit; 45890cd mw.npc_shot frames creatures.

Every creature of Morrowind.esm now stands in its cell (leveled lists allowed at player level 1), and the player bumps into NPCs and creatures; the "Bodies" stage is closed by features, frame hitches during flight remain an open question.

## Owner decisions

The owner's answers to the four questions (2026-10-17) - the recommended options were chosen.

- 1a: player level 1 for leveled lists, a seed per reference.
- 2a: OpenMW box collider from NiBoxBV, rotates together with the actor.
- 3a: actors at the reference position, without falling.
- 4a: the full run set with the step 14 thresholds.
- Later the same day: the memory limit was raised to the 2.5 GB peak; the flight hitches were accepted by the owner as an open question.

## Data

- Morrowind.esm survey: 260 CREA, 116 LEVC; 7215 creature references (5415 outside, 1800 in interiors), of which 6352 go through leveled lists; creatures in 1444 cells, no more than 20 per cell, median 5; 58 references on the Seyda Neen island; 51 creature models needed.
- CREA flags per OpenMW loadcrea.hpp: Bipedal 0x01, Respawn 0x02, Weapon 0x04, Swims 0x10, Flies 0x20, Walks 0x40, Essential 0x80. The first survey mixed them up (the slaughterfish showed as essential); fixed.
- The leveled list rule per OpenMW levelledlist.hpp; CreatureLevList::AllLevels = 0x01 (OpenMW loadlevlist.hpp). The first run took 0x02 - fixed, the count at level 1 did not change. At level 1: 3864 references give a creature, 3326 - nobody, 25 name an NPC (the cows of the vampire logs, made NPCs just like in OpenMW), 0 failures.
- The actor box per OpenMW bulletnifloader.cpp: the NiBoxBV center and half-extents in the saved form, the default shape is Aabb (settings-default.cfg, the actor collision shape type = 0). No creature model has a RootCollisionNode. 54 models (51 creatures and 3 NPC skeletons), 54 boxes, 42 stand on the ground; the other 12 have offsets in their meshes (the cliff racer hangs 1.4 m above the ground, fish and dreugh are half in the ground, 9 of them within about 1 cm).
- OpenMW 0.48 sources downloaded for this step: actor.cpp, levelledlist.hpp, loadcrea.hpp, bulletnifloader.cpp, loadlevlist.hpp.

## World

- Creatures go through the step 14 phase queue (the mesh is cached by model); the load summary: creatures=, creatures_built=, failed_creatures=, leveled_none=; the commands mw.creatures and mw.bump.
- One box collider per NPC and per creature, blocks only the pawn, without body physics.
- Actors are invisible to ray tracing (the flag is set per component; the global setting was not touched).
- Interior loading builds all of its actors at once; exterior cells keep spawning one actor per frame.
- Seyda Neen and the surroundings (mw.creatures): 20 cells, 135 creature references, 62 shown, 73 leveled none, failed 0.
- mw.bump at -2,-9: the player reached the Imperial Guard and bumped into its box (94 cm from the actor, 42 cm from the box - this is the capsule radius).

## Closed tech debt

- Ashstorm and Blight from steps 11-12: the 55 settings of the vanilla Morrowind.ini (pastebin.com/fQDVQapY; its other 287 weather values match ours) were added to config/fallback.cfg, the Overcast stub was removed.
- The Blight loop sound exists only in Bloodmoon.esm, so Blight stays silent while the game loads only Morrowind.esm.
- UESP and the preset modding-openmw were checked first - not used (empty sections; a modified preset).

## Frames

- mudcrab.png: a crab on the shore in Seyda Neen; guar.png: a guar near Seyda Neen; cave.png: a nix-hound in the Adanumuran cave (the first cave frame came out black - interiors render dark; the second frame was taken near the cave light).
- Actors cast shadows (the nix-hound's shadow is visible on the floor). The original Morrowind has no dynamic shadows; these shadows come from the sun and the Unreal lamps.

## Runs

- mw.walk: passed (on the build before the last fix, which does not touch the player or collision).
- mw.fly x3 (first build): hitches 1, 2, 1; mem_peak_mb 1950, 2176, 1948.
- A check with the skeletal-mesh ray tracing console variable turned off gave hitches 0, 0 in two flights; with the per-component fix the acceptance flights gave hitches 3, 3, 1 - the two clean runs were luck.
- mw.fly x3 (final build): hitches 3, 3, 1; mem_peak_mb 1964, 1980, 1953 (limit 2500). The starting hitch at -2,-9 (82.4 ms): in this frame new graphics pipeline states are compiled (PSOPrecacheState: Missed). The six others, from 50.2 to 62.9 ms, come 3-7 s after a batch of loaded cells; the game thread 9-15 ms, the render thread 9-39 ms, GPU 5-10 ms - the time is spent outside the measured threads, the cause is not established. Step 14 without creatures gave 0, 0, 1.
- mw.crawl (first build): median 353 ms, maximum 1752 ms (Rotheran, Arena). After the interior fix: cells 1134, failed 2 (ken's test hole, Magas Volar - the same two), median 236 ms, maximum 471 ms; failed_creatures 0 in all 2268 summaries.
- Heavy interiors in the 15-cell sweep after the fix: Rotheran, Arena 266 ms; Ald-ruhn, The Rat In The Pot from 388 to 414 ms; Sadrith Mora, Gateway Inn from 316 to 328 ms.
- mw.fly short (Muse, during the tasks): hitches 0 in most runs.
- Tests: pytest 462 passed; UE tests 63, 0 failed.

## Execution

- Muse, all tasks with a journal: the survey; task A (the ESM side, 2 runs - the flag was fixed after the controller downloaded the OpenMW sources); task B (the box, 2 runs - the center was fixed after the same); the weather tech debt (the first run did not find Morrowind.ini anywhere on this machine - 40 minutes, a poorly set up controller task; the second run already with the values from the controller); task C (creatures in the world); task D (two fixes; the first measurement of the owner's local output counters, verdict pass); the creature frames.
- Controller: the specification, the plan, the task texts, downloading the sources, reviews, merges, acceptance runs, hitch analysis.
- Interim journal checks every 10 minutes (owner, 2026-10-17).

## Step acceptance (section 5.2 of the specification)

| Item | State |
|---|---|
| 1. Sweep of all cells, failed_creatures 0 | done: 0 in all 2268 summaries |
| 2. mw.creatures on the Seyda Neen island, the crab and the guar in place | done: 62 shown, failed 0 |
| 3. The player does not pass through an NPC or a creature | done: mw.bump bumped into the box |
| 4. Frames of the crab, the guar, and the cave | taken: runtime/cache/reports/s15_shots/mudcrab.png, guar.png, cave.png (nix-hound in the Adanumuran cave); the owner looked, the step was accepted on 2026-10-17 |
| 5. The run set | mw.walk passed; the sweep median 236 is within 300; memory within 2.5 GB; flight hitches 3, 3, 1 against 0 - the owner accepted them as an open question |
| 6. Tests pass | done |

## What remains open

- Flight hitches of 50-83 ms: the starting one (graphics pipeline state compilation - a pipeline state cache would close this) and the middle ones (cause outside the measured threads; candidates: garbage collection with a much larger number of objects, cell unload with destruction of skeletal meshes, a blocking asset load). For the performance step.
- Actors do not take part in ray tracing (no reflections and reflected light from actors); return to this with animation and visuals.
- Blight is silent without Bloodmoon.esm.
- 25 leveled list references to NPCs were counted as creatures in the summary.
- The hasBBoxCollision flag from OpenMW node.hpp was taken on trust (it does not affect the box).
- Clothing, armor, animation, AI: stage 2.

## Tech debt

- No open items from steps 11-12 (Ashstorm and Blight are closed above).
