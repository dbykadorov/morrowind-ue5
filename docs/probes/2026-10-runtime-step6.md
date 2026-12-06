# Runtime plan step 6: report

Date: 2026-10-08. Status: accepted by the owner on 2026-10-09. Specification: [2026-10-07-runtime-step6-esm-bsa-design.md](../design/2026-10-07-runtime-step6-esm-bsa-design.md).

The game reads cells and objects from ESM/ESP in load order (after acceptance, by default; `game.py run --cache` / `-MWCellSource=cache` - from the cache; config `content_files`). BSA files are read in C++ (index, lookup, bytes) for steps 7-8. Meshes, textures, terrain still come from the cache.

## Comparison against the reference (mw.verify_content)

Morrowind.esm: exteriors 1404, interiors 1134, differ 0, missing_in_esm 0, bad_cache 0, exit 0.

The first full run found 1326 differing cells of three kinds: light flags in 14762 refs, interior Sunlight 1032, FogColor 1002. AMBI colors are RGBA (4 bytes each), the parser took 3; the cell document stores 6 light flags, the record has more bits. Both defects fixed.

## BSA (mw.verify_bsa)

Morrowind.bsa: names game 11090, bsatool 11090, missing 0, extra 0. 100 random files, 0 differ.

The first run showed 452 differing names: the script truncated bsatool names at spaces; fixed.

## ESM load time

content_ms: Morrowind.esm 0.87 - 0.99 s (packed build, step runs), target 3 s. Morrowind + Tribunal + Bloodmoon 1.15 - 1.20 s, 1559 exteriors, 1328 interiors.

## Game on ESM

`-MWCellSource=esm`: mw.walk passed; mw.door_test passed. mw.fly per segment (GPU mean ms / janks):
vivec 12.06/1, red_mountain 9.86/0, ald_ruhn 9.91/0, seyda_neen 9.29/2, total 3 (step 5: 7).

mw.crawl 1134 interiors, failed 2 (the same two as in step 5: ken's test hole, Magas Volar - no door inside), median 199 ms, max 380 ms. Earlier run of 60 interiors: 0 failed.

## Load order Morrowind, Tribunal, Bloodmoon

The game starts in Seyda Neen, mw.walk passed. mw.crawl over the scene's 1134 interiors: failed 3 = the two above + Dagoth Ur, Facility Cavern: dropped=2 (Tribunal places objects with model box.glb, not in the Morrowind cache - dropped by design, specification section 1). The number of cells changed by Tribunal and Bloodmoon was not measured.

Note: the first run used only Morrowind.esm: `-MWContent` was parsed only up to the first comma; fixed.

## Tests

pytest 227 passed. UE automation 29 tests, 0 failed.

## Step acceptance (specification section 6.2)

| Item | Status |
|---|---|
| 1. mw.verify_content for Morrowind.esm, cells and interiors match the JSON cache | done |
| 2. mw.verify_bsa, list and bytes match bsatool | done |
| 3. Game on -MWCellSource=esm: mw.walk, mw.door_test, mw.crawl, mw.fly no worse than step 5 | done |
| 4. Load order Morrowind.esm, Tribunal.esm, Bloodmoon.esm, start in Seyda Neen, crawl without new errors | done with an explained exception |
| 5. Python and C++ tests pass | done |

## Deviations from the specification

| What | Deviation |
|---|---|
| Scene index | The scene (cells, interiors, entry points) still comes from the cache scene description, not from ESM (specification 4.2). verify_content checked cell documents, not the index |
| MwContent construction | Built synchronously at game start (about 1 s), not in the background behind the loading screen |
| -MWCellSource default value | `esm` after owner acceptance on 2026-10-09, as in the specification |
| Parsing mini-fixture | Does not cover the interior environment and land arrays - covered by the full verify_content |

## Owner acceptance

The owner accepted the step on 2026-10-09 and decided to switch the default cell source to ESM.

## What remains open

Index from ESM. Background content construction. Tribunal/Bloodmoon models require a pipeline cache (or steps 7-8). The map-change crash from step 4 remains open.