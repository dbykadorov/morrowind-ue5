# Runtime plan step 9: report

Date: 2026-10-10. Status: accepted by the owner on 2026-10-10. Specification: [2026-10-10-runtime-step9-no-cache-design.md](../design/2026-10-10-runtime-step9-no-cache-design.md).

The game starts and runs without the cache folder: terrain is built in C++ from LAND and LTEX records, the scene description is read from config/scenes/<name>.json, and the cell list and interior index are taken from the ESM.

Commits for runtime/step9: f639890 specification and plan; 0826ffc scene from config/scenes and ESM (-MWSceneSource=data, -MWSceneFile, game.py run --data-scene), mw.verify_scene; eeadcae terrain from LAND (-MWTerrainSource=data, game.py run --data-terrain), mw.verify_terrain, terrain_built in the loading summary, game.py run --no-cache.

## Scene verification (mw.verify_scene)

mw.verify_scene (scene built from config/scenes/vvardenfell.json and ESM vs <cache>/scenes/vvardenfell.json): cells=1404 interiors=1134 exterior_names=82 entries=1128, differ=0. Built once per process: scene_ms 256-294 ms (content_ms 830 ms, same as before).

## Terrain verification (mw.verify_terrain)

mw.verify_terrain (terrain built from LAND vs GLB cache, MwCompareMeshes with step 8 tolerances): cells=1292 no_land=112 differ=0 failed=0 bad_cache=0 max_pos_cm=0.0024 max_normal=0.0000 max_uv=0.00000 max_color=0.0000; all 1292 built in 814-854 ms total.

Finding: 98 LAND records in Morrowind.esm have no heights; the Python pipeline treats such cells as no-terrain cells, and the game now does the same (otherwise neighbor skirts differed: 72 cells before the fix).

## Game without the cache

Game without the cache (game.py run --data-scene --data-terrain --no-cache: -MWCache points to a folder that does not exist):

mw.walk: passed; loading summary meshes=306 failed_meshes=0 failed_textures=0 textures_bc=282 meshes_nif=281 terrain_built=25.

mw.crawl: cells=1134 failed=2 (ken's test hole, Magas Volar - the same as in steps 5-8) median_ms=176 max_ms=312 (step 8: 243 / 547).

mw.fly, 3 pairs (no cache / cache), stutters: 2/2, 0/0, 0/0; GPU mean per segment 7.1-12.1 ms without the cache, 7.0-11.4 with it; mem_peak_mb 1780-1804 without the cache, 1775-1802 with it; failed_meshes=0, terrain_built=257 per flight.

mw.shots cache vs no cache, 10 views: mean absolute deviation 0.29-2.89 out of 255, pixels with deviation >16: 0.00-4.90%; the largest (horizon) - only animated water waves - verified side by side with a difference map; high_land compared side by side. No-cache snapshots written to <cache>/_no_cache_/reports.

## Tests

pytest: 227 passed. UE tests MorrowindUE: 37 tests, 0 failed.

## Step acceptance (specification section 6.2)

| Item | Status |
|---|---|
| 1. mw.verify_terrain: every vvardenfell scene terrain vs GLB cache via MwCompareMeshes (step 8 tolerances), slot descriptions equal | done - differ=0, max_pos_cm=0.0024 |
| 2. mw.verify_scene: cells, start, model lists, and index equal to the cache | done - cells=1404 interiors=1134 differ=0 |
| 3. Game with an empty -MWCache (non-existent folder): start in Seyda Neen, mw.walk, mw.crawl, mw.fly - no worse than step 8 (accounting for spread); reference frames indistinguishable to the eye | done - mw.walk passed, median_ms=176 max_ms=312, stutters 2/2 0/0 0/0 |
| 4. Python and C++ tests pass | done - pytest 227 passed, UE tests 37 tests, 0 failed |

## What remains open

- `-MWSceneSource` and `-MWTerrainSource` default `data` after acceptance (`=cache`, `game.py run --cache-scene --cache-terrain` - cache).
- With all sources on data the game does not need the cache folder; the cache and the Python pipeline remain the reference and fallback.
- Reports (logs, snapshots) are still written under the cache folder.
- Ground texture blending, distant terrain, Solstheim, and Mornhold - out of scope for this step.