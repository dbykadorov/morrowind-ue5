# Runtime plan step 19: report

Date: 2026-10-19. Status: accepted by the owner on 2026-10-19. Specification: [2026-10-19-runtime-step19-clothes-design.md](../design/2026-10-19-runtime-step19-clothes-design.md). Plan: 250-runtime-step19-clothes.md.

Commits for runtime/step19: fc35f5b spec and plan; e6b29d9 game.py renders off screen; 2bb4ff1 / 2455db1 clothes and armour rule in C++; 4062db2 / c450613 leveled items (LEVI); 0aa2116 ARMO value int32, leveled line count; 7dd04f4 UDP messaging off; 8cbc006 / 83395ed NPCs dressed in the world; a1f370a / ec8a0b1 the NPC builder releases what a cell unload frees, memory and video memory guards; 0c777ed off-screen runs capped at 60 fps; docs: fb5ca02, e5c2b71, cfbdf0d and this report.

Every NPC stands idle in its own clothes and armour from its inventory. Clothing parts replace body parts on the same skeletal mesh by OpenMW slots and priorities.

## Owner decisions

- 1: what to wear - per OpenMW autoEquip from the inventory; leveled lists (LEVI) at level 1, seed by reference.
- 2: skills are not taken into account yet (guards in armour); skills come with step 7.
- 3: weapons and shields are not shown.
- 4: shots of Fargoth, the guard, and a Balmora street, reviewed in the game. At the end, fly x3 and crawl with the step 18 thresholds. During the step (2026-10-19) the owner replaced the full flights with three short ones. The memory limit was first raised to 5 and 7 GB, then returned to 2.5 GB.
- Game runs go without a window (`game.py run`; `--window` shows the game).

## Clothes and armour

- The rule exists in Python (`tools/tes3tool/equipment.py`) and in C++ (`Data/MwEquipment`):
  - CLOT and ARMO records: BNAM - male part, CNAM - female part;
  - the NPC inventory (NPCO);
  - the worn-item choice per autoEquip in inventorystore.cpp;
  - parts by slots with the priorities from npcanimation.cpp.
- Leveled items (LEVI) per containerstore.cpp:
  - a line with the number 0 yields nothing;
  - Each is rolled for every unit;
  - the sign of the number is preserved.

  After recounting the inventory, 2655 NPCs are dressed, with 12145 items worn.
- The ARMO value is read as int32 (it used to be read as float).
- In the world, an NPC's model key includes the worn parts, so identically dressed NPCs share a model.
- The log records the worn items and the final parts for each NPC.
- Fargoth: shirt, vest, trousers, shoes, ring. Hlaalu guard: bone plate armour (helmet, cuirass, pauldrons).
- Shots: `runtime/cache/reports/s19_shots/fargoth.png`, `balmora_guard.png`, `balmora_street.png`.

## Memory

Dressed NPCs initially looked like the cause of memory growing to 9-10 GB. In fact there were two causes.

1. **The NPC builder's caches were not freed.** Textures, material instances, and parsed NIFs accumulated with every cell. The materials array was a UPROPERTY and held on to everything the builder had ever created.
   - Now every key has a counter of the models using it. When the last model goes away, the key goes away too.
   - A build waiting on a freed texture restarts its load, so it cannot hang.
2. **The main growth came from the windowless runs.** With `-RenderOffScreen` frames were not throttled at all: about 175 frames per second in a light scene. The D3D12 driver kept about 6 MB of system memory per frame for itself (`d3d_sys_mb`).
   - In the Alas Ancestral Tomb the growth continued even when it was empty: no creatures, no light, no statics, no doors.
   - Measurements in this tomb, process memory:

     | Mode | Process memory |
     |---|---|
     | without a window | 1.4 -> 6-8.7 GB |
     | with a window | 1.27 -> 1.42 GB |
     | without a window, 60 frames per second | 1.34 -> 1.41 GB |

     `game.py run` without a window now sets `t.MaxFPS 60`. Frame cost measurements must be done with `--window`.

Video memory in all runs was 1.6-3.5 GB out of the 15.5 GB budget. Ray tracing does not affect memory.

Added for control:
- in `game.py run`, limiters: system memory `--mem-limit-mb` (default 3000, exit code 1) and video memory `--vram-limit-mb` (default 12000, exit code 3);
- `--engine-arg=` - an engine argument for a single run;
- in the game memory line, builder counters, live object counts, and video memory (`vram_used_mb`, `vram_peak_mb`, `vram_budget_mb`, `rhi_tex_mb`);
- the `memreport 1` command.

## Final runs

Packaged build with the frame rate cap (0c777ed).

- mw.crawl: 1134 cells, 2 errors (ken's test hole, Magas Volar - same as in step 18), median 239 ms, maximum 513 ms; memory no higher than 1631 MB, video memory 1.6 GB.
- mw.fly short x3: stutters 0, 0, 0; mem_peak_mb 1885, 1907, 1871; video memory 2.7 GB.
- UE tests 71, 0 failed. pytest 609 passed, 1 skipped (part 7). Only `game.py` was changed after that: 29 tests passed.

## Execution

- Muse, eight parts with logs and checks every 10 minutes.
  - Parts 1-4 (the rule, LEVI, data, clothes in the world) accepted.
  - Part 5 stopped by the owner's rule: the memory cause was not found quickly.
  - Parts 6-7 accepted: cache leak, race, video memory, the experiment with ray tracing disabled.
  - Part 8 (leak in the traversal) stopped by the controller twice: Muse was drifting into the engine sources. A useful finding of part 8: growth in a single interior while standing still, on the D3D12 side.
  - The halving and the cause (the windowless runs) were worked out by the controller.
- The first final run of the step (before the fixes) froze the owner's computer during a full flight: 10.3 GB of system memory.
- The Windows firewall window during the runs:
  - UDP messaging is disabled;
  - TCP 1985 (TraceLog in the Development build) cannot be turned off without rebuilding the engine;
  - firewall notifications are the owner's setting.
- In parallel, while debugging and running tests, Muse prepared groundwork for stages 3-5 (branches muse/g-items, muse/g-dialogue, muse/g-scripts, not merged).

## Step acceptance

Item 4 of the specification.

| Item | Status |
|---|---|
| Shots of Fargoth, the guard, a Balmora street | done, the owner accepted the step |
| Stutters (step 15 threshold: 3, 3, 1) | short flights 0, 0, 0 |
| Memory up to 2.5 GB | 1907 MB (short flight), 1631 MB (traversal) |
| Traversal median up to 300 ms | 239 ms |
| Tests pass | done |

## What remains open

- The full `mw.fly` with the frame rate cap has not been run.
- Weapons and shields in hands - with combat. The shield slot is filled but not drawn.
- Skills in armour selection - step 7.
- Building dressed NPCs runs on the game thread: 253.9 ms for 83 NPCs during a short flight (part 4).
- The performance step (roadmap section 3.2) is unchanged, except for the closed memory item.
