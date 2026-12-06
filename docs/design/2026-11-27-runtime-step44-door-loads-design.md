# Step 44: Door loads (experiment)

Basis: step 43 (trading and caravans) was accepted by the owner on 27.11.2026, main 0d37870. The candidate is recorded in `.vault/decisions/2026-11-27_20-30-00_step-candidates.md`.

## 1. Why

Every door is currently a map change (`UMwGameInstance::Travel` -> `OpenLevel` to `/Game/World/Interior` or `/Game/World/Exterior`) and a full cell rebuild. The owner wants to see how a transition without a long load could look.

Owner decision on 27.11: step 44 is an **experiment**. The result may be deferred: it lands in main only disabled by default, or not at all. The decision comes after the demo to the owner.

Measurements from step 43 logs (MSI, windowless, 1280x720):

| Transition | `OpenLevel` | Build | Total loading screen |
|---|---|---|---|
| Door into interior (Arrille's Tradehouse, 1 cell, 197 objects) | 0.23 s | ~0.25 s | ~1.2 s |
| Outside or a trip (25 cells, ~4100 objects, 28 NPCs) | 0.4-0.5 s | ~6.5 s (`wall_ms` 5485, game thread 1563) | ~7.5-8 s |

The main loss is exiting outside: the exterior world is rebuilt entirely. Preloading does not cure this; only keeping the exterior from being unloaded while the player is inside cures it.

## 2. Goals, non-goals, anti-goals

Goals:
1. **Measurement.** Time of each transition by phase: map change, scene read, build (terrain, objects, NPCs, creatures, collisions), wait after build (`wall_ms` minus game thread), loading screen hold. A `door timing` log line per transition; a table in the report for four transitions: into interior, out of interior, interior-interior, trip. Measurement on MSI and, as a separate run, on the owner's machine with a window.
2. **One world (behind a switch).** With `-MWOneWorld` (or `mw.one_world 1` before entering), a door from exterior to interior does not change the map: the interior is built in the current world far from the island, and the player is moved there; the exterior stays in memory but is not rendered and does not tick (terrain, objects, NPCs, water, distant landscape, particles, ambient sounds). Exiting means moving back and showing the exterior, without a rebuild.
3. **Interior environment.** Inside - interior lighting, fog and environment (`MwInteriorEnvironment::Apply`), without sky, sun, clouds, rain and island water; outside - everything as before entering (weather, time, water). The same rules that the separate map gives today.
4. **Interior-interior and re-entry.** A transition between two interiors also happens without a map change. The last 3 interiors stay built (hidden); re-entry happens without a build. Memory limit: the cache is reset if the VRAM budget `--vram-limit-mb` is close.
5. **No loading screen when it is not needed.** A transition that is already built gets a short fade (0.2-0.3 s) instead of a loading screen; a transition with a build gets a loading screen as today.
6. **Saving and loading, quests.** Saving inside with the switch enabled writes the same save file as today; loading a slot works as today (a map change is acceptable). Quests and tests with the switch disabled are unchanged; with it enabled - a quest run as a separate check.
7. **Comparison command.** `mw.door_timing <door ref or cell> [n=<repeats>]` - there and back n times, a `door timing` line per transition and a summary (average, maximum).

Non-goals:
- trips, slot loading, game start - remain a map change;
- streaming exterior loading while walking - not touched;
- exterior-exterior transition (trip, `coc`) - measurement only;
- a general World Partition or rework of the `/Game/World/*` maps.

Anti-goals:
- anything changed with the switch disabled (tests, quests 359/3, visuals, load times);
- sky, sun, rain, water or distant island landscape visible inside; interior lighting or fog outside after exiting;
- exterior NPCs and creatures moving, talking or making sound while the player is inside; exterior scripts breaking because its cells remain;
- the player not at the door after exiting, falling through, or standing in a wall;
- memory growing with every entry (cache leak) or VRAM exceeding 16 GB.

## 3. Approaches

- **1. One world, interior next to the built exterior (controller's decision; the owner asked to see how this could be).** Eliminates the 6.5 s exit; the interior is built by the same loader (`RequestInterior`/`FindInterior`) that already exists.
- **2. Preloading ahead during the map change.** Rejected for exiting outside: the new map still builds the exterior from scratch; it only helps entering (1.2 s), which is already short.
- **3. Sub-levels (`ULevelStreaming`) for interiors.** Rejected: cells are built by code at runtime, there are no ready `.umap` files; it adds serialization with no gain.

## 4. How the player will see it

```
outside --(door)--> 0.2 s fade --> inside (first time: loading screen ~1 s)
inside  --(door)--> 0.2 s fade --> outside at the same door, world as it was
```

## 5. Verification

- C++ tests: interior cache (limit 3, eviction of the oldest), interior offset (does not intersect the island and distant landscape), parsing of `-MWOneWorld`.
- Runs: `mw.door_timing` in Seyda Neen (Arrille's Tradehouse, Census and Excise Office) 5 times there and back with the switch and without; frames inside and outside after 5 transitions (no sky inside, no fog outside); memory and VRAM in `load summary mem` before and after; saving inside and outside, loading.
- Tests 218+/0, quests 359/3 with the switch disabled; quests with it enabled - separately, with a review of differences.
- Demo to the owner: building with the switch, Seyda Neen, entries and exits; a before/after timing table.

## 6. Implementer (controller) decisions, the owner may adjust

- The experiment goes in its own branch; after the demo the owner decides: merge disabled, merge enabled, or defer (the branch and report remain).
- The interior is placed far below the island (e.g., Z -1,000,000 cm) - the distant landscape and sky do not see it; the exact spot is up to the implementer's measurement.
- The exterior inside is hidden and frozen entirely (visibility and actor ticking of the cells), not unloaded.
- The cache is 3 interiors.

## 7. What remains for the implementer

- How the `Interior` and `Exterior` maps differ (sky actors, lighting, post-process, fog) and how to switch this within one world.
- Where the boundary between "hidden" and "unloaded" is for exterior NPCs (AI, sounds, `OnPCEnter` and similar scripts).
- What GC and resource unloading do when hiding (lesson from step 39: map change and static UObjects).
