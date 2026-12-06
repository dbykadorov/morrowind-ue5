# Runtime plan step 3: report

Date: 2026-10-04. Specification: [2026-10-04-runtime-step3-exterior-design.md](../design/2026-10-04-runtime-step3-exterior-design.md).
Branch: `runtime/step3`. Status: the step was accepted by the owner on 2026-10-04 after his flight over the island; the 50 - 55 ms hitches and the item 4 differences were accepted as is.
The flight criterion (not a single frame longer than 50 ms) was not met: see the "Flight" section. After the final review fixes
("Final review fixes" section), one run at 1500 cm/s passed without hitches, the second produced 3.

## Probe: water covering the whole island

Specification, section 4.4. Packaged Win64 Development build, AMD Radeon RX 7600 XT, UE 5.8, DX12 SM6,
1280x720, hardware Lumen. Frames are kept outside git: before the probe - `runtime/cache/reports/step3/before_water/`
(copy of the step 2 frames), after - `runtime/cache/reports/step3/probe_water/`.

### What changed on the map `/Game/World/Exterior`

The probe script was run with the `game.py editor-script` command (editor commandlet, the script is not in git).
Island bounds per `Morrowind.esm`: cells x -18..23, y -19..27, plus one spare cell; a cell is 11704 cm.

| Property | Value |
|---|---|
| `water_zone`: position | island center (35112.96, -52669.44), height unchanged |
| `water_zone.zone_extent` | 514990.08 x 573511.68 cm |
| `water_zone.render_target_resolution` | 2048 x 2048 |
| `sea` (ocean): position | island center, height unchanged |
| `WaterBodyOceanComponent.ocean_extents` | 514990.08 x 573511.68 cm (was 29260.8 x 29260.8) |
| `WaterBodyOceanComponent.collision_extents` | 257495.04 x 286755.84 x 10000 cm (was 14630.4 x 14630.4 x 10000) |
| `seabed`: scale and position | scale 11470.23 x 11470.23 x 1, island center |

Property names in UE 5.8:

- `ocean_extents` lives on the `WaterBodyOceanComponent` component, not on the `WaterBodyOcean` actor.
  Accessing the actor gives the error `Failed to find property 'ocean_extents'`.
- `collision_extents` (same component) - half-extents. It was not in the plan. Without it the ocean
  collision box stayed the size of the old zone (±146 m around the new island center), the `under`
  camera at Seyda Neen ended up outside it, and the view from under the water lost its underwater post-process: instead of the
  blue water body you saw a light bottom without fog. After setting `collision_extents` the `under` view matches step 2.

The resolution was chosen as 2048: the shore at it is no worse than step 2, a retry with 4096 was not needed.

### Views and GPU time

GPU "before" - the step 2 report table. GPU "after" - three consecutive `mw.shots` runs of the final map.

| View | GPU before, ms | GPU after, ms (3 runs) | Difference (worst run) | Comparison |
|---|---|---|---|---|
| strider | 9.71 | 8.26 / 7.93 / 8.05 | -1.45 | matches: shore, shallows by the strider, foam. Difference: clouds, wave pattern |
| lagoon | 10.79 | 8.69 / 8.51 / 8.80 | -1.99 | matches: shallows shape, transition to sand, reflections of the houses (compared zoomed in) |
| over_sw | 11.90 | 9.76 / 9.83 / 10.05 | -1.85 | matches: shallows and foam around the island; no steps or mesh seams in the distance |
| over_ne | 10.92 | 10.28 / 10.36 / 10.24 | -0.56 | matches: ship, shallows, foam; no steps or seams in the distance |
| horizon | 8.06 | 8.79 / 9.71 / 9.21 | +1.65 | matches: horizon line, fog. No steps or mesh seams (compared zoomed in); a faint repeat of the wave texture in the distance was there before the probe too |
| under | 9.65 | 9.00 / 9.01 / 8.85 | -0.64 | matches: blue water body, reflection of the shore on the surface, bottom |
| town | 6.98 | 7.98 / 7.92 / 8.12 | +1.14 | matches: buildings, shadows, strips of water behind the houses |
| start | 8.28 | 7.12 / 7.84 / 7.16 | -0.44 | not part of the seven views of step 2 |

All views are no more than 2 ms above step 2: worst case `horizon`, +1.65 ms.

### Measurement noise

GPU time in `mw.shots` is the `RHIGetGPUFrameCycles` average over the 60 frames before the view capture
(`MwDevCommands.cpp`); one run gives one such average per view. That day it jumped strongly from run
to run. For control,
the original map was packaged and captured in the same session (five runs): for example, `over_ne` 14.77 / 20.33 / 11.02 /
10.01 / 13.92 ms, `under` 16.06 / 20.46 / 12.50 / 9.19 / 13.58 ms. The first probe variant (without
`collision_extents`, seven runs) showed the same spread: `over_ne` from 10.03 to 22.05 ms. The minimums of both
series matched within 1.1 ms for all views. The three runs of the final map went smoothly (spread up to 0.9 ms).
So the jumps are most likely the state of the graphics card in those minutes, not the water zone. Medians over many
runs were not computed.

### Not measured

- The cost of rebuilding the zone after a cell loads (question 4 of section 4.4): in step 2 there is a single rebuild for
  the finished scene, with no separate timestamp. Measure it while working on the ring.
- Frames only at Seyda Neen: water at other shores of the island was not captured (there are no cells there yet).
- The cost of the ocean collision box: it now covers the whole island (5.15 x 5.73 km). Its price for
  physics and overlaps was not measured.

### Conclusion

The probe is positive: one water zone 2048 x 2048 and one ocean covering the whole island give the same shore,
shallows, foam and view from under the water at Seyda Neen as step 2, without steps or seams in the distance. The step continues
with a single zone.

The GPU time criterion is only weakly confirmed. It is met by the three smooth runs of the final map. But the session was
noisy: the original map in the same session gave from 9 to 20 ms on the same view. Every number is one
average over the capture window in one run. On the worst run `horizon` is 1.65 ms above step 2, with a margin to the
threshold of 0.35 ms. The acceptance run (Task 10) re-measures the GPU time of each view with the `mw.shots` command,
that is, as an average over the capture window (60 frames).


## Island cache

Scene `vvardenfell` (`config/scenes/vvardenfell.json`, `"cells": "all_exterior"`), build
`tools/pipeline.py build --scene vvardenfell`. Model conversion runs in batches of 200 (`BATCH_SIZE`),
one Blender process per batch.

- Build time: 3 min 37 s (wall). The cache already had 86 finished models and 128 textures; they were skipped.
- Cells: 1404 (explicit list in `runtime/cache/scenes/vvardenfell.json`). References 143147, placed 134639.
- Models: 1402 (1316 converted, 86 finished ones skipped, 0 missing from data, 0 errors). 4 were
  excluded from the scene via `skip_models`.
- Textures: 1003 (875 converted, 128 finished ones skipped, 0 missing, 0 errors).
- Terrain tiles: 1292.
- `runtime/cache` size: cells 400M, meshes 469M, nif 45M, textures 52M, reports 213M, scenes 37K, jobs 64K.
- Exclusions: none. `allowed_missing_models` and `allowed_missing_textures` are empty, error share 0% (threshold 5%).
- Check: `build --scene seyda_neen` passes (verify: 10 passed), the full test suite 158 passed.

## Fog

The exponential height fog of the map `/Game/World/Exterior` hides the edge of the 5 x 5 cell ring (two cells,
about 23 400 cm from the player). The `ExponentialHeightFogComponent` component properties were set by an editor
commandlet script (`game.py editor-script`, the script is not in git); the property names in UE 5.8 matched the plan. Packaged
Win64 Development build, 1280x720, frames `mw.shots quit dir=step3`. Frames are kept outside git:
`runtime/cache/reports/step3/fog_try3/` (they are also in `runtime/cache/reports/step3/`), comparison -
against `runtime/cache/reports/step3/before_water/` (step 2 frames).

| Property | Was | Now |
|---|---|---|
| `fog_density` | 0.02 | 0.4 |
| `fog_height_falloff` | 0.2 | 0.0005 |
| `start_distance` | 0 cm | 11 700 cm (one cell) |
| `fog_max_opacity` | 1.0 | 1.0 |

### Where the ring edge is

The ring is the cells within two of the player's cell (`mw.Ring.Radius` 2). So the ring edge along an axis
lies two cells beyond the player's cell boundary: from 2 cells (23 408 cm, player right at the boundary) to 2.5 cells
(29 260 cm, player at the cell center). The edge is closest when the player is at the boundary of his cell.

Estimate by the plan's formula, light beyond the fog `exp(-fog_density / 1000 * (d - start_distance))`:

- edge at 2 cells (`d` = 23 408 cm): `exp(-0.4 / 1000 * 11 708)` = `exp(-4.68)`, about 0.9%;
- edge at 2.1 cells (`d` = 24 579 cm, player 0.1 cell from the boundary): `exp(-0.4 / 1000 * 12 879)` =
  `exp(-5.15)`, about 0.6%.

### Views of the ring edge

The `high_land` and `high_sea` views were originally (plan) placed at height 30 000 cm. That is beyond the full
obscuration distance, the frames came out empty under any fog and proved nothing. The views were replaced
(`MwDevCommands.cpp`): height 5000 cm above sea level, player (ring center) 0.1 cell from the boundary of his
cell, camera looking outward across that boundary, pitch -10 degrees. The near ring edge (2.1 cells,
24 579 cm) is in the frame, slightly below its center.

| View | Cell, boundary | UE position, cm | Rotation (pitch, yaw) |
|---|---|---|---|
| high_land | -3,-1 (north of Balmora), southern | (-31602, 10534, 5000) | (-10, 90) |
| high_sea | -8,-12 (sea west of Seyda Neen), western | (-92464, 134600, 5000) | (-10, 180) |

For land, the Balmora cell -3,-2 was taken first with a view east across its eastern boundary. There the camera
ran into a nearby ridge, and the ground at the ring edge was hidden. Cell -3,-1 was chosen by the terrain heights from
the cache (`land.heights`): from it the ground at the ring edge is not blocked.

The tuning took a single fog setting: the plan's initial values met both criteria on all view variants.

| Attempt | Fog | Edge views | What is in the edge frames |
|---|---|---|---|
| 1 | plan values | plan, 30 000 cm | even fog over the whole frame, nothing visible |
| 2 | same | 5000 cm; land -3,-2, east | land: a nearby ridge hides the ground at the edge, distant hills fade into fog without a break. Sea: water fades smoothly into even fog, no edge |
| 3 | same | 5000 cm; land -3,-1, south | land: Balmora and the Odai river in the foreground, further on hills and valley fade smoothly into even fog, no landscape break or cut-off objects (checked with boosted contrast). Sea: as in attempt 2 |

Seyda Neen views (fog the same in all attempts):

| View | What is in the frame |
|---|---|
| over_sw | near shore, trees and rocks sharp; the town is visible but hazy; the far right part of the frame (lagoon and sea) is covered by fog |
| over_ne | ship, pier and houses sharp; distant trees and the hill on the right are hazy |
| town | houses, shadows, trees sharp; distant trees slightly hazy |
| lagoon, strider, start | no noticeable fog, as in step 2 |
| horizon | ship and near island sharp; distant islands hazy, horizon covered by fog |
| under | the underwater camera runs into the geometry of the neighboring cell (it was not there in step 2); unrelated to fog |

Limitations:

- Over the sea at the ring edge there is neither land nor objects: the `high_sea` frame shows that the fog is even, but there is no
  break that could be visible there.
- The top-down view `over_sw` is now noticeably foggier than step 2: the town is at a distance of about 13 600 cm from the camera, right
  after the fog start.
- GPU time of the runs (10 - 20 ms per view) was not compared: the runs are single. The acceptance run (Task 10)
  measures the time again.

## Acceptance run

Run on 2026-10-04 in a packaged Win64 Development build: AMD Radeon RX 7600 XT, UE 5.8, DX12 SM6, 1280x720,
hardware Lumen. The cache was read from disk from `runtime/cache`. The island cache was already built by the start of the run
("Island cache" section), so `extract` ran again, while `convert` skipped finished models and textures.

| Command | Result |
|---|---|
| `tools/pipeline.py build --scene vvardenfell` | exit code 0, 83 s. `extract`: 1404 cells, 143147 references, 134639 placed, 1402 models, 4 excluded via `skip_models`. `convert`: 0 models converted, 1402 skipped, 0 errors; 1003 textures skipped, 0 errors; 1292 terrain tiles. `verify`: 10 tests |
| `pytest -q` | 161 passed |
| `scripts/game.py test` | 13 `MorrowindUE` tests, 0 failed (among them `Ring`, `Streamer`, `Unload`) |
| `scripts/game.py package` | exit code 0, 100 s; no `TES3Cache` in `package.log` |
| `scripts/game.py run "mw.fly quit"` | exit code 0, 300 s; 2 frames longer than 50 ms ("Flight" section) |
| `scripts/game.py run "mw.fly quit speed=750"` | exit code 0, 595 s; 4 frames longer than 50 ms |
| `scripts/game.py run "mw.shots quit dir=step3"` | three runs, exit code 0, ten frames in each |

Cache size (without `reports`): cells 400M, meshes 469M, nif 45M, textures 52M, scenes 37K, jobs 64K, about
0.97 GB total (the specification expected about 1.2 GB). No exclusions: `allowed_missing_models` and
`allowed_missing_textures` are empty. Full island cache build time - 3 min 37 s ("Island cache" section).

Startup load summary:

```
scene vvardenfell ready: cells=25 failed_cells=0 placed=3857 dropped=0 meshes=306 failed_meshes=0 textures=282 failed_textures=0 instances=303 neutral_slots=1 skipped:[actor=160 marker=36 no_model=118 skip_list=3 ] game_thread_ms=627.4 wall_ms=1425.2
```

- The 5x5 ring around Seyda Neen is assembled in 1425 ms wall clock, of which 627 ms on the game thread
  (step 2: one cell, 503 and 181 ms).
- From the first log line to `scene vvardenfell ready` is about 3.0 s (12:01:00.649 - 12:01:03.670 by log
  time; 2.85 s in the second run). The loading screen is dismissed at this moment. It was not checked by eye.

## Flight

This section is the acceptance run before the final review fixes (old route). New numbers are in the
"Final review fixes" section.

The `mw.fly` command: the pawn flies at height 6000 Morrowind units through the cell centers Seyda Neen (-2,-9) - Vivec
(3,-10) - Red Mountain (2,2, near Ghostgate) - Ald'ruhn (-2,6) - Seyda Neen. Speed is constant. The first
point is the start, so there are four legs in the log, each named after its destination. For each leg the
wall-clock frame time (`avg_ms`, `max_ms`) and the number of frames longer than 50 ms by the ring counter
(`hitches`) are written. The command does not write GPU and game thread time separately (see "Deviations from the specification").

### Speed 1500 cm/s (default)

| Leg | Frames | avg_ms | max_ms | hitches |
|---|---|---|---|---|
| Seyda Neen - Vivec | 2328 | 17.09 | 46.07 | 0 |
| Vivec - Red Mountain | 5936 | 15.83 | 42.17 | 1 |
| Red Mountain - Ald'ruhn | 2839 | 15.55 | 44.62 | 1 |
| Ald'ruhn - Seyda Neen | 7178 | 16.31 | 44.91 | 0 |

Hitches: 50.4 ms at cell 3,-4 (leg to Red Mountain) and 50.7 ms at cell 0,4 (leg to Ald'ruhn).

### Speed 750 cm/s

| Leg | Frames | avg_ms | max_ms | hitches |
|---|---|---|---|---|
| Seyda Neen - Vivec | 4753 | 16.74 | 44.73 | 0 |
| Vivec - Red Mountain | 11877 | 15.82 | 43.79 | 0 |
| Red Mountain - Ald'ruhn | 5716 | 15.45 | 48.62 | 0 |
| Ald'ruhn - Seyda Neen | 14438 | 16.21 | 52.49 | 4 |

Hitches: 52.5 ms at cell -2,-4, 56.8 ms at -2,-5, 51.4 and 50.2 ms at -2,-8 (all on the last leg).

### Hitches

The criterion "not a single frame longer than 50 ms after the loading screen" was not met at either 1500 or 750 cm/s.
No speed without hitches was found. What the logs show:

- All hitches are just above the threshold: 50.2 - 56.8 ms. An early run at 5000 cm/s during the step's execution produced 36
  hitches of 50 - 70 ms; this is confirmed by the log `runtime/cache/reports/game/run-backup-2026.10.04-11.40.10.log`
  (`-ExecCmds="mw.fly speed=5000 quit"`, line `fly done ... hitches=36`).
- At 750 cm/s there are more hitches than at 1500 (4 vs 2), and they are in different places. The hitch count does not drop with
  lower speed. So it is not the case that the ring cannot keep up with the pawn (risk 3 of section 7), but rather
  individual expensive frames.
- Four of the six hitches fell on a frame 0.1 - 0.5 s before a `load summary` line, that is, on the completion
  of a batch of cell loads. Two hitches at cell -2,-8 (750 cm/s) did not coincide with a batch completion. What exactly
  is in those frames (cell assembly, resource release, garbage collection, water zone rebuild) was not
  investigated.
- The leg's `max_ms` and the hitch counter measure a frame in different places (the command ticker and the ring tick), so
  a leg with a 50.4 ms hitch shows `max_ms` 42.17. The criterion is taken by the ring counter.
- Average frame time on all legs is 15.5 - 17.1 ms, about 60 frames per second. Whether the frame rate is
  capped (vsync) was not checked.

This is a risk of section 7 of the specification. No code was changed: the decision is the owner's.

### Memory

| Moment | Cells | Meshes | Textures | Material instances |
|---|---|---|---|---|
| `fly start` (Seyda Neen, after the loading screen) | 25 | 306 | 282 | 303 |
| `fly done` (back at Seyda Neen, loader idle) | 30 | 327 | 291 | 313 |
| Difference | +5 | +6.9% | +3.2% | +3.3% |

The numbers are identical in both runs. The criterion (no more than 10%) is met. The extra 5 cells at the end are the
approach cells: only cells outside the 7x7 ring are unloaded (`mw.Ring.KeepRadius` 3). The `loaded=224` counter in the
`fly done` line includes the 25 start cells: for the flight itself 199 cells were loaded, 194 unloaded, 0 cancelled,
`failed_cells` 0 in all summary lines.

## Frames

Command `mw.shots quit dir=step3`, three consecutive runs; the frames of the last one are in
`runtime/cache/reports/step3/` (outside git). The step 2 reference is `runtime/cache/reports/step3/before_water/`:
these are the step 2 acceptance frames (2026-10-03). The folder `runtime/cache/reports/step2/` was overwritten on 2026-10-04 at 13:57
(`mw.shots` used to default to `step2`), so it is not usable for comparison. The default folder is now
`shots`.

### Comparison with step 2

Compared by eye, step 2 and step 3 frames one under the other; no pixel-level comparison was done.

| View | Comparison |
|---|---|
| strider | house, strider, shallows, shadows match. Differences: instead of the sea on the right there is the neighboring cell (tree, rocks, mountain in the distance), clouds |
| lagoon | houses, piers, shallows, foliage match. Differences: behind the lagoon there are trees and the shore of neighboring cells in haze instead of the sea, clouds |
| over_sw | near shore, rocks, foliage match. Differences: no pyramid slope at the cell edge, instead of the sea - land of neighboring cells; the far part of the frame and the town are in fog |
| over_ne | ship, pier, houses match. Differences: around them land and shallows of neighboring cells instead of the sea, no pyramid slope; distant trees and hill in fog |
| horizon | ship and angle match. Differences: on the right the island of the neighboring cell with a tree, on the left islands in haze; there is no open horizon, it is covered by fog |
| under | does not match: the underwater camera is at the boundary with cell -2,-10 and looks into the neighboring cell's geometry (a black wedge from inside the mesh on the left, supports and hull bottom visible). The underwater post-process is present. In step 2 there was no neighbor |
| town | buildings, shadows, trees match. Differences: instead of the sea behind the houses - the shore and trees of neighboring cells, distant trees in haze |
| start | matches (door, pier, wall). Differences: clouds, sky in the upper left corner |

Ring edge views ("Fog" section):

| View | What is in the frame |
|---|---|
| high_land | Balmora and the Odai river in the foreground, further on hills fade smoothly into fog, no landscape break or cut-off objects |
| high_sea | water fades smoothly into even fog, no edge |

### GPU time

GPU time is the average over the 60 frames before the view capture (`shot <view> gpu_ms=`). Scene `vvardenfell` was captured
five times: three `game.py run` runs and two runs alternating with the single-cell scene (see below).

| View | Step 2, ms | Island, 5 runs, ms | Island with `mw.Ring.Radius` 1, 2 runs, ms | Scene `seyda_neen`, 4 runs, ms |
|---|---|---|---|---|
| start | 8.28 | 10.09 - 11.87 | 11.56 / 12.85 | 7.03 - 12.32 |
| strider | 9.71 | 11.11 - 13.45 | 12.47 / 11.28 | 7.47 - 13.82 |
| lagoon | 10.79 | 12.34 - 13.23 | 12.07 / 12.19 | 7.79 - 15.56 |
| over_sw | 11.90 | 12.81 - 13.87 | 12.69 / 13.67 | 9.75 - 17.50 |
| over_ne | 10.92 | 12.92 - 15.10 | 13.54 / 12.87 | 10.02 - 16.28 |
| horizon | 8.06 | 13.24 - 14.81 | 13.67 / 12.27 | 8.57 - 13.49 |
| under | 9.65 | 11.87 - 13.30 | 13.94 / 11.63 | 14.40 - 16.93 |
| town | 6.98 | 11.40 - 12.28 | 11.35 / 10.86 | 11.02 - 11.96 |
| high_land | - | 10.84 - 11.75 | 12.19 / 11.32 | 13.12 - 14.30 |
| high_sea | - | 13.48 - 14.20 | 13.49 / 12.88 | 13.41 - 14.58 |

On the island the GPU time is 10.1 - 15.1 ms per view, which is 0.9 - 6.8 ms above the step 2 table (most of all at
`horizon` and `town`, where neighboring cells ended up in the frame). An attempt to find the cause (runs of the packaged game
directly, with the same arguments as `game.py run`):

- 3x3 ring instead of 5x5 (`-dpcvars=mw.Ring.Radius=1,mw.Ring.KeepRadius=1`, 9 cells at start): the same
  11 - 14 ms. The number of loaded cells does not noticeably change GPU time.
- The step 2 scene `seyda_neen` (one cell, `-MWScene=seyda_neen`) in the same build and in the same session:
  7.0 - 17.5 ms. The first run gave 7.0 - 10.0 ms on the Seyda Neen views (as in step 2), the next three -
  9.9 - 17.5 ms, no less than the island. The `high_land` and `high_sea` views in this scene look at an empty sea in
  fog and cost 13 - 14 ms.
- The island and single-cell runs alternated; the difference between them is smaller than the spread of one
  scene.

Conclusion: the GPU time growth versus step 2 is not explained by the number of ring cells. It is present even with one cell on
the current map, and the spread between runs (as in the water probe) is larger than the difference. What is new on the map that costs
time (fog, water zone covering the whole island) or whether it is the state of the graphics card was not determined: a GPU
profile is needed (`stat gpu` or Unreal Insights). The `stat` counters were not captured.

In all `mw.shots` runs there is a 96 - 195 ms frame after each capture (a `hitch` line with the view's cell). These
are the capture and camera-move frames, unrelated to the flight; they were not analyzed separately.

## Final review fixes

Runs on 2026-10-04 after the fixes, same machine and build (packaged Win64 Development, 1280x720).

| Fix | What was done |
|---|---|
| Water zone rebuild | removed the `MarkForRebuild(EWaterZoneRebuildFlags::All)` call for each zone after each landscape (`MwWorldSubsystem.cpp`). The water texture for landscape borders is marked by `UWaterTerrainComponent::OnRegister` itself, when `UMwTerrainGroundComponent` registers |
| `mw.fly` route | Red Mountain point - cell 3,9: the highest land (18952) in the square x 1..3, y 6..9 by `land.heights` of the cache (3,8 is of the same height, 3,9 has a higher average). Each point has its own height, the pawn flies in a straight line between points and on each leg stays no lower than 1500 units above the highest land point of each cell below it. Heights (Morrowind units): Seyda Neen 3800, Vivec 3800, Red Mountain 21900, Ald'ruhn 20500, Seyda Neen 8600 |
| Per-leg time | the `fly leg` line writes the average and maximum frame time, GPU (`RHIGetGPUFrameCycles`), game (`GGameThreadTime`) and render-thread (`GRenderThreadTime`) time; the `hitch` line - the same three values for the hitch frame (the last completed frame, GPU lags by a frame or two) |
| `mw.shots` folder | defaults to `shots`, not `step2` |

The new route is longer (Red Mountain is 7 cells further north), so the frame numbers are not comparable with the
"Flight" section.

### Flight at 1500 cm/s

Times in ms: frame (wall clock), GPU, game thread (GT), render thread (RT), average / maximum.

| Run | Leg | Frames | Frame | GPU | GT | RT | hitches |
|---|---|---|---|---|---|---|---|
| 1 | Seyda Neen - Vivec | 3285 | 12.11 / 42.92 | 9.63 / 23.01 | 2.08 / 29.03 | 11.98 / 35.37 | 0 |
| 1 | Vivec - Red Mountain | 14100 | 10.59 / 37.75 | 8.52 / 36.31 | 2.29 / 27.19 | 10.48 / 45.85 | 0 |
| 1 | Red Mountain - Ald'ruhn | 4491 | 10.14 / 30.76 | 8.26 / 17.20 | 2.67 / 25.44 | 10.01 / 30.76 | 0 |
| 1 | Ald'ruhn - Seyda Neen | 10640 | 11.05 / 33.75 | 9.08 / 23.43 | 2.65 / 24.14 | 10.94 / 36.96 | 0 |
| 2 | Seyda Neen - Vivec | 2065 | 19.27 / 46.61 | 14.25 / 35.27 | 3.35 / 26.02 | 19.18 / 46.56 | 0 |
| 2 | Vivec - Red Mountain | 8111 | 18.40 / 45.35 | 13.40 / 30.20 | 3.57 / 26.72 | 18.30 / 53.98 | 0 |
| 2 | Red Mountain - Ald'ruhn | 2472 | 18.42 / 51.29 | 13.47 / 33.37 | 3.41 / 28.80 | 18.23 / 54.32 | 1 |
| 2 | Ald'ruhn - Seyda Neen | 5936 | 19.81 / 48.25 | 14.71 / 35.66 | 3.33 / 34.14 | 19.69 / 64.20 | 2 |
| 3, `mw.Load.BudgetMs 3` | Seyda Neen - Vivec | 1982 | 20.08 / 43.93 | 14.75 / 35.07 | 2.86 / 27.62 | 20.06 / 44.69 | 3 |
| 3, `mw.Load.BudgetMs 3` | Vivec - Red Mountain | 9212 | 16.20 / 42.61 | 12.05 / 37.06 | 2.48 / 22.87 | 16.12 / 59.26 | 0 |
| 3, `mw.Load.BudgetMs 3` | Red Mountain - Ald'ruhn | 2976 | 15.30 / 41.69 | 11.60 / 27.13 | 2.46 / 22.90 | 15.17 / 41.67 | 1 |
| 3, `mw.Load.BudgetMs 3` | Ald'ruhn - Seyda Neen | 7118 | 16.52 / 50.63 | 12.69 / 30.91 | 2.43 / 23.66 | 16.45 / 56.78 | 1 |

Hitches (frame, GPU / GT / RT in ms):

- run 1: none;
- run 2: 50.2 at 0,7 (24.24 / 3.45 / 21.50), 54.7 at -2,0 (16.11 / 3.99 / 41.79), 55.0 at -2,-1
  (20.73 / 2.30 / 21.44);
- run 3: three in a row at 2,-10 - 54.0 (19.74 / 3.54 / 17.09), 54.0 (19.67 / 5.16 / 14.22), 51.5
  (9.20 / 8.44 / 44.69); 54.6 at 1,8 (14.16 / 2.42 / 16.34); 51.2 at -2,1 (16.08 / 2.43 / 56.78).

What is visible:

- Run 1 passed without hitches, run 2 with the same command produced 3. Run 1 was generally faster (frame 10 - 12 ms
  vs 18 - 20 ms): the same spread between runs as in the view GPU measurements. The frame rate is not
  capped at 60 per second: run 1 had about 90 frames per second.
- In the hitch frames the game thread is busy 2 - 8 ms, while the GPU and render thread are up to 25 and 57 ms. The hitches are not cell
  assembly on the game thread. The 3 ms load budget (run 3) did not remove them: 5 hitches.
- `GRenderThreadTime` is close to the frame time on all legs; whether the render thread waits for the GPU inside this
  time was not investigated.
- Removing the full water zone rebuild is visible on the average frame of run 1 (10 - 12 ms vs 15.5 - 17 ms
  before the fixes), but runs 2 and 3 went back to 15 - 20 ms, so the connection is not proven.

### Memory

| Moment | Cells | Meshes | Textures | Material instances |
|---|---|---|---|---|
| `fly start` | 25 | 306 | 282 | 303 |
| `fly done` (all three runs) | 30 | 327 | 291 | 313 |
| Difference | +5 | +6.9% | +3.2% | +3.3% |

The `loaded=257` counter includes the 25 start cells: for the flight 232 cells were loaded, 227 unloaded, 0 cancelled.

### Water after removing the rebuild

`mw.shots quit dir=step3`, frames before the fixes copied to `runtime/cache/reports/step3/before_final_fix/`.
`under`, `over_sw` and `lagoon` compared by eye: shore, shallows, foam and the underwater view with the blue water body and
reflection are the same, only the wave pattern differs. Pixel-level (mean brightness difference 0 - 255 / share
of pixels with a difference greater than 32): `under` 0.29 / 0.14%, `over_sw` 0.62 / 0.01%, `lagoon` 1.57 / 0.76%,
the remaining views up to 3.00 / 1.86% (`horizon`, waves). GPU time of the views 7.7 - 10.4 ms (one run).

## Step acceptance (section 6.2 of the specification)

| Item | Status |
|---|---|
| 1. `tools/pipeline.py build --scene vvardenfell` passes; build time, cache size, exclusions | done: full build 3 min 37 s, repeat 83 s; cache about 0.97 GB; no exclusions |
| 2. Flight `mw.fly`: not a single frame longer than 50 ms; frame time per leg; memory at start and end no more than +10% | not met on hitches. Before the fixes: 2 hitches at 1500 cm/s, 4 at 750 cm/s. After the fixes (new route): 0 and 3 hitches in two runs at 1500 cm/s, 5 with `mw.Load.BudgetMs 3`; all 50.2 - 55.0 ms. Memory - met: meshes +6.9%, textures +3.2%. Frame time per leg now includes GPU, game and render thread. Accepted by the owner on 2026-10-04 as is |
| 3. Frames from above land and above sea, ring edge hidden by fog | done (`high_land`, `high_sea`). The views stand at height 5000 cm at the cell boundary, not at 30 000 cm as in the specification and plan: at 30 000 cm the frame is entirely in fog ("Fog" section) |
| 4. Step 2 frames match; fog and clouds are acceptable | done partially: 7 of 8 views match in geometry, materials, shadows and water; differences - fog, clouds and neighboring cells instead of the slope in the sea. Not met: the `under` view (camera looks into the neighboring cell's geometry) and GPU time (0.9 - 6.8 ms above step 2, cause not found). Accepted by the owner on 2026-10-04 as is; the cause of the GPU growth remains open |
| 5. Python and C++ tests pass | done: 161 and 13, `verify` 10 |
| 6. The owner flies over the island himself | done on 2026-10-04: flight in the editor, no remarks |

## Deviations from the specification

| What | In the specification | What was done and why |
|---|---|---|
| Mesh manifest | section 3.2: entries for models that are in no scene are removed from the manifest | item dropped: the mesh manifest no longer exists in the pipeline, it was removed in step 2 (plan decision) |
| Resource counters | section 4.3: reference counters from cells | building of unused resources while the loader is idle: a mesh lives as long as it is in the list of at least one loaded cell; a texture and material instance - as long as at least one live mesh uses them. Behavior is the same, but there are no races with background tasks (plan decision) |
| Draw distance | section 4.5: no more than the distance to the ring edge | not limited: there are no objects beyond the ring, fog hides the landscape (plan decision) |
| `MwRing` reference | section 6.1: fixtures from Python | case table in the C++ test: there is no ring in Python (plan decision) |
| Model conversion | section 3.2: as in step 2 | in batches of 200 models in one Blender process: one batch of 1408 models may not fit the timeout (plan decision) |
| Step 2 frames | section 6.2: match the previous ones | captured on scene `vvardenfell`: Seyda Neen has neighbors, the slope into the sea at the cell edges disappears. Expected difference (plan decision) |
| LAND extraction | section 3.2: all `LAND` in one pass | the ESM pass is single, but `ExteriorScan` stores the raw `LAND` bytes and decodes them when writing the cell document, not all at once. Peak Python memory allocation during island extraction is about 164 MB |
| Number of terrain tiles | section 3.2: about 1400 landscape GLBs | 1292: height data exists for 1292 of the 1390 `LAND` entries |
| Ocean collision | section 4.4 and plan: only `ocean_extents` | the ocean's `collision_extents` is also stretched to the island: without it the view from under the water loses the underwater post-process. The cost for physics was not measured |
| Flight legs | section 6.2: GPU and game thread time per leg | `mw.fly` writes four legs (the first route point is the start). After the final review fixes GPU, game and render thread time is written per leg; before them - only wall-clock frame time |
| Slopes in the sea | section 3.2: slope neighbors are determined by the scene's cell list | neighbors are scene cells with landscape (`land_cells` in `tools/pipeline.py`): the slope is also built on the side where the neighboring cell is in the scene but without `LAND` |
| Ring edge views | section 4.5, plan: height 30 000 cm | 5000 cm above sea level at the cell boundary (`high_land` - cell -3,-1, view south over land; `high_sea` - west of Seyda Neen over the sea): at 30 000 cm the frame is entirely in fog and proves nothing |
| Distance to the ring edge | section 2: "visible through the fog for roughly 230 m" | the near ring edge is 2.0 - 2.5 cells from the player (radius 2 around the player's cell), 234 - 293 m; fog is tuned for the worst case of 2.0 cells |

## What remains open

Step 3:

- Hitches of 50 - 57 ms during the flight ("Flight" and "Final review fixes" sections). In the hitch frames the game
  thread is busy 2 - 8 ms, GPU and render thread up to 57 ms; the 3 ms load budget did not remove the hitches. Owner's
  decision: speed, or analysis of the GPU and render thread frames (GPU profile, Unreal Insights).
- View GPU time 10 - 15 ms vs 7 - 12 ms in step 2; it does not depend on the number of cells. A GPU profile is needed.
- The `under` view now looks into the neighboring cell's geometry: move the camera or accept the new view.
- The cost of the ocean collision box covering the whole island is not measured.
- Water frames only at Seyda Neen; other shores were not captured, the owner sees them during the flight.

Carried over from the master plan (not closed in step 3):

- Extraction still decodes all `LAND` entries of the scene (now one at a time when writing the cell document).
- Editor Python plugins are still enabled (`PythonScriptPlugin` in `MorrowindUE.uproject`).
- The loading screen was not checked by eye. It now lasts about 3 s from the start of the log until the scene is ready; the owner may
  see it during the flight.
- Minor remarks from step 2 (second `mw.shots` ticker, `nullptr` checks, negative GLB and PNG tests,
  configuration tests, `WITH_DEV_AUTOMATION_TESTS`, PNG references) - list in the step 2 report.
- Unresolved since step 1: ambient and light brightness of interiors, water in interiors (step 4).
