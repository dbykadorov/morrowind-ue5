# Runtime plan step 4: report

Date: 2026-10-05. Specification: [2026-10-04-runtime-step4-interiors-design.md](../design/2026-10-04-runtime-step4-interiors-design.md).
Plan: 90-runtime-step4-interiors.md. Branch: `runtime/step4`.
Status: step done, awaiting owner acceptance. The flight criterion (item 6 of section 6.2) is not met - the
"Flight with lanterns" section; item 8 (owner walks through doors personally) was not performed.

## Interior cache

Commands: `tools/pipeline.py build --scene vvardenfell` (config `interiors: "all"`), then `build --scene seyda_neen`.
Full vvardenfell build time: 4 min 46 s (extract, convert, verify). Some models, textures, and the entire terrain
were already in the cache from previous steps, so the time is below a cold build.

### Results

| Metric | Value |
|---|---|
| Interiors | 1134 (files in `cells/interior/`) |
| Exterior cells | 1404 |
| Scene models (unique) | 3672 |
| Models: converted / from cache / not found / errors | 2240 / 1432 / 0 / 0 |
| Textures: converted / from cache / not found / errors | 998 / 1011 / 0 / 0 |
| Terrain | 1292 cells, 0 written (from cache) |
| `runtime/cache` size | 1.6 GB (cells 450 MB, meshes 540 MB, nif 119 MB, textures 98 MB) |
| Exceptions (`allowed_missing_models`, `allowed_missing_textures`) | none: 0 failures out of 3672 models (5% threshold untouched), no missing textures |

`verify`: 10 passed. The artifact test (`tests/test_artifacts.py`) did not need changes.
`seyda_neen` build: passed (1 interior, 584 references, 34 light sources, 23 doors, 179 models, 0 failures; verify 10 passed).

### Island and interiors separately

The `extract.json` totals mix the island and interiors. The breakdown was computed from the `runtime/cache/cells`
files using the same pipeline functions (`skip_reason`, `scene_models`) and the scene config.

| Metric | Island (1404 cells) | Interiors (1134) | Total (extract.json) |
|---|---|---|---|
| References | 143147 | 172969 | 316116 |
| Of which placed in the scene | 136923 | 165587 | 302510 |
| Light sources | 2974 | 15837 | 18811 |
| Doors | 1108 | 2025 | 3133 |
| Models (unique) | 1402 | 2957 | 3672 |

Models: 687 shared between island and interiors, 2270 only in interiors (1402 + 2270 = 3672).
13606 references not placed in the scene (316116 - 302510): actors, markers, and the `skip_models` list.

Note: after the `seyda_neen` build, the files `runtime/cache/reports/extract.json` and `convert.json` belong to
`seyda_neen`; the vvardenfell figures above were taken from the build output and the cell files.

## Lighting

Task 10 of the plan. Packaged build, 1280x720, `-MWStart` for interiors. GPU time is the average
`RHIGetGPUFrameCycles` over 60 frames before the shot (`shot <view> gpu_ms=`). Frames:
`runtime/cache/reports/step4_t10/` (folders below), logs: `runtime/cache/reports/game/t10_*.log`.

### MegaLights probe

MegaLights is enabled by the `r.MegaLights.EnableForProject` variable (`MegaLights.cpp` in the engine). It is read
every frame (`SceneView.cpp`), so the probe ran on a single build: the "MegaLights" variant -
`r.MegaLights.EnableForProject 1` with shadows on all sources (`mw.Light.MaxShadowed -1`), the "8 shadows" variant -
without MegaLights, shadows on the 8 sources nearest the pawn, and the "no shadows" variant - for reference.

Interiors, averages by view (start, three views per source, plus an underwater view in the grotto), two runs, GPU ms:

| Cell | 8 shadows | MegaLights | no shadows |
|---|---|---|---|
| Seyda Neen, Census and Excise Office (26 sources) | 4.39 / 3.90 | 4.70 / 3.94 | 2.95 / 2.69 |
| Vassamsi Grotto (6 sources) | 3.64 / 3.45 | 4.58 / 4.24 | 2.89 / 2.76 |

MegaLights vs 8 shadows difference: +0.2 ms in the office, +0.9 ms in the grotto. Frames: `probe/<o|g>_<s8|ml|s0>_r<1|2>`.

`mw.fly` flight (1500 cm/s), stutters (ring-buffer counter, frame over 50 ms) and GPU per segment (average, ms):

Three groups of runs: "8 shadows" (no MegaLights; runs 1 - 2 on the probe build, 3 - 5 with `r.MegaLights.EnableForProject 0`
in the console on top of an ini with MegaLights), "MegaLights, console" (build without MegaLights in the ini, enabled by command) and
"MegaLights, ini" (build with `r.MegaLights.EnableForProject=1` in the ini).

| Group, run | Stutters | GPU Seyda Neen - Vivec / - Red Mountain / - Ald'ruhn / - Seyda Neen |
|---|---|---|
| 8 shadows, 1 | 2 | 9.16 / 8.62 / 8.08 / 8.91 |
| 8 shadows, 2 | 1 | 10.77 / 9.22 / 8.82 / 8.79 |
| 8 shadows, 3 | 1 | 10.19 / 7.79 / 7.97 / 8.51 |
| 8 shadows, 4 | 6 | 8.38 / 9.92 / 12.67 / 12.93 |
| 8 shadows, 5 | 3 | 8.93 / 9.27 / 9.70 / 11.13 |
| MegaLights, console, 1 | 0 | 9.02 / 7.99 / 7.90 / 9.33 |
| MegaLights, console, 2 | 0 | 9.17 / 8.15 / 8.07 / 8.77 |
| MegaLights, ini, 1 | 14 | 10.01 / 9.63 / 10.27 / 11.59 |
| MegaLights, ini, 2 | 14 | 13.52 / 11.13 / 11.94 / 11.24 |
| MegaLights, ini, 3 | 0 | 9.27 / 8.20 / 8.08 / 8.69 |
| MegaLights, ini, 4 | 0 | 8.95 / 7.98 / 7.97 / 8.58 |
| MegaLights, ini, 5 | 4 | 14.17 / 12.37 / 12.35 / 12.30 |

Step 3 for comparison: 0 - 3 stutters up to 55 ms, GPU per segment 8 - 15 ms.

What is visible:

- Runs split into fast (frame 9 - 11 ms) and slow (frame 14 - 18 ms) in both groups; stutters are almost
  all in the slow ones. The same spread between runs was noted in step 3.
- In the "MegaLights, ini, 2" run, eight stutters at -2,-7 up to 1.6 s with the game thread up to 947 ms: in the stutter
  frames the GPU is 8 - 10 ms. In the "ini, 1" run, stutters at 3,-8 and 3,5 with GPU 12 - 48 ms.
- Unverified hypothesis: in the runs with MegaLights from the ini, some stutters are PSO and MegaLights shader compilation in
  the first frames. "ini, 1" is the first flight after packaging; the PSO cache was not inspected.
- Shadows are visible in both groups: on the wall sconce and the office tapestries (`probe/o_s8_r1/light3.png`,
  `probe/o_ml_r1/light3.png`). With MegaLights the candles are darker: the Morrowind source sits inside its own model
  (candle, sconce), and the model partially shadows its own light.

Decision: **the criterion is not met by any variant.** GPU: MegaLights is not more than 2 ms above the "8 shadows" variant -
yes (interiors +0.2 - 0.9 ms, island at the same level or lower). Stutters no more than in step 3 (0 - 3): MegaLights
from the ini - 14, 14, 0, 0, 4; MegaLights from the console - 0, 0; 8 shadows - up to 6. Shadows visible - yes. Per the task, the
default value is **without MegaLights**: `DefaultEngine.ini` `r.MegaLights.EnableForProject=0`, shadows on the nearest
`mw.Light.MaxShadowed` (8) sources to the pawn. Recomputation on pawn cell change, on pawn movement over 10 m,
on cell load or unload, and on variable change. MegaLights is enabled from the console
(`r.MegaLights.EnableForProject 1`, then shadows on all sources); whether to enable it by default is the owner's decision
(specification, section 7).

Flight with the final default value (without MegaLights, 8 shadows), the first after packaging
(`t10_fly_fix1.log`): **27 stutters** (15 / 5 / 0 / 7 per segment, up to 77.7 ms), GPU per segment
17.93 / 9.11 / 10.14 / 15.29 ms - a slow run, worse than step 3. The stutters on the Seyda Neen - Vivec segment come
consecutively in frames with GPU 12 - 42 ms and render thread up to 69 ms, i.e. on the GPU side, not from cell loading.
Repeat runs were not made (the fix task: one run).

### Brightness, `mw.Light.Scale`

Selection - three attempts out of five, on the office and grotto frames with constant exposure (see below):

| Attempt | `mw.Light.Scale` | Frames | Result |
|---|---|---|---|
| 1 | 1 | `o_m1`, `g_m1` | source light almost invisible |
| 2 | pi | `o_pi`, `g_pi` | light pools at the candles visible, ambient not black, no overexposure |
| 3 | 2 pi | `o_2pi`, `g_2pi` | pools brighter, no overexposure; ratio to ambient twice as high as in OpenMW |

**pi** was chosen (the default value). This is not a fit: a UE source without inverse squares has diffuse light
equal to albedo / pi * Intensity, while OpenMW uses albedo * brightness. The interior sun (pi lux) and
ambient (skylight) were converted the same way, so the source-to-ambient ratio matches OpenMW (with the color fix below). Final
frames: `final_office`, `final_grotto`, `final2_grotto`, island `final_island`.

**Color space (fix after the final review).** OpenMW converts the source record color, ambient, and
cell sun identically: byte / 255 (`colourFromRGB`, `components/sceneutil/util.cpp`; calls in
`lightutil.cpp` `configureLight` and in `renderingmanager.cpp` for `mAmbi`), without gamma conversion. Before the fix, the source
color was written into `LightColor` as sRGB bytes (linear color about (byte/255)^2.2), while ambient, sun, and
fog were linear byte / 255 (`SetLightColor`, `SetFogInscatteringColor`). The "sources to ambient"
ratio then did not hold: a 0.5 channel on a candle became 0.21. Now all four colors are linear byte / 255
(`AMwCell::AddLight`: `ToFColor(true)`, as inside `SetLightColor`), and the `MwInteriorTest` test checks the linear
source color. Repeat frames with pi: `step4/fix_office`, `step4/fix_grotto` vs `step4/office`,
`step4/grotto`. The average frame brightness is almost the same (the office `light3` view, average RGB 18.2/8.5/3.5 ->
18.1/10.3/4.1; grotto `water` 5.9/20.7/19.5 -> 6.7/24.8/22.5): source light slightly brighter and less orange,
no overexposure, frames still dominated by ambient. The selection was not redone: pi kept, now the ratio to
ambient is correct in color as well.

Comparison with the step 1 P5 probe (`runtime/cache/reports/step1/p5_probe_interior_cd40_*`; the task path
says `step1_shots`, the files are in `step1`): in P5 everything outside source radii is black, and the 40 cd were chosen by eye and give
overexposed turquoise vaults near the source. Now the cell ambient and fog are visible, the vaults near sources glow
faintly, without overexposure. No OpenMW frames were provided by the owner.

### Interior environment (review notes for task 7)

**(a) Lumen and ambient - yes, it darkens, fixed.** In the office with Lumen GI, everything outside the sources is almost black
(`o_s1/start.png`); without GI the same view is lit by the cell ambient (`o_s1_nogi/start.png`). Lumen blocks the skylight
with the room geometry, while OpenMW ambient lights everything uniformly. Probes: the Lumen skylight leak
(`LumenSkylightLeaking` 1) gave the same view as without GI, but +2 - 3 ms GPU (`o_a1`, `g_a1`); without GI - 1 ms
cheaper than with Lumen (`o_a2`, `g_a2`). Accepted: `MwInteriorEnvironment::Apply` sets an unbounded post-process
volume `MwInteriorLook` without Lumen GI (OpenMW has no indirect light) and with constant exposure 1
(manual, no physical camera). Auto-exposure lifted the dark interior 2 - 3 times, and the fog and ambient
came out brighter than in OpenMW. The underwater map volume still switches as before; the `MwInteriorLook` volume does not touch water.

**(b) Fog 0.80 beyond view distance - acceptable.** In the grotto (density 1.09, fog from the camera) the distance -
fog color, slightly darker than in OpenMW (`g_pi/start.png`, `final_grotto/start.png`). The difference is 20% against a black
background beyond the geometry; it is not noticeable in the frames. Not fixed.

**(c) Underwater view in Vassamsi Grotto - only a tint, not fixed.** The `water` view (camera 1 m below the water
at the start point): post-processing adds a turquoise tint over the cell fog (`g_pi/water.png`). In the grotto the fog is
already camera-based, so the view is close to fog. Without fog (`g_nofog/water.png`) the underwater rocks are visible just as
as above it: there is no underwater fog (specification 4.4). A fix - changing fog density and distance underwater -
touches the game mode tick and saving fog settings; that is more than an environment fix, left open.
Also noted: the water plane in the no-fog frames is bright, almost white (`g_nofog/start.png`): reflection at
a shallow angle. This is the `M_InteriorWater` material from task 7, not fixed.

### Console

- `mw.Light.Scale` (pi), `mw.Light.MaxShadowed` (8, active without MegaLights), `mw.Light.Exterior` (1; 0 -
  new island cells without sources, shown in the load summary as `exterior_light_off=`; verified: `lights=0
  exterior_light_off=140` at Seyda Neen).
- `mw.stats` writes a line `lights=<n> shadowed=<n> cell=<name>`; the same line is in every `mw.shots` snapshot. Cell
  name: for an interior - its name, for the island - the cell name under the pawn and `x,y` (or only `x,y`).
- `mw.shots` in an interior (start via `-MWStart`): views `start`, `light1..3` (three cell sources, camera 3 m
  from the source toward the cell center) and `water`, if there is water. Task 11 extends these frames.
- `mw.coc` with a name containing spaces or commas in `-ExecCmds` - only in single quotes:
  `game.py run "mw.coc 'Vassamsi Grotto'"`. The engine wraps double quotes inside its own and breaks parsing at
  the inner quote (the name is lost, and the following commands too); the `-ExecCmds` parser itself turns single quotes into
  double ones. For starting in a cell, `game.py run --start <name>` is simpler.
- Interior skylight: color = cell ambient, intensity = 1 / 0.7734375 (about 1.293). The engine has no
  white cube; `GrayLightTextureCube` has every value 0.7734375; cube x intensity = ambient. The multiplier
  cannot be moved into the color: the source color is 8-bit, ambient above 0.77 would be clipped.

## Acceptance run

Task 12 of the plan, run on 2026-10-05 in the packaged Win64 Development build: AMD Radeon RX 7600 XT, UE 5.8,
DX12 SM6, 1280x720. The cache was read from `runtime/cache`. Logs: `runtime/cache/reports/game/t12_*.log`.

Before the run, the exit code was fixed (commit `24f0c77`): `AMwGameMode::Fail` under `-MWExitOnError` and
`mw.door_test quit` with an error called `RequestExitWithStatus(false, 1)`, while a normal exit on Windows loses the code
(found in task 11). Now the exit is forced, as in `mw.crawl`: the log is flushed by the engine before exit.
Check: before the fix `-MWScene=nonexistent -MWExitOnError` - code 0 (`t12_fail_red.log`), after - code 1
(`t12_fail_green.log`); `mw.door_test quit` with success - code 0. `game.py run` gained the `--start <name>` parameter
(commit `2cf58d1`): `-MWStart=<name>` goes as a single argument; the quotes are added by Windows and the engine, so names with
spaces and commas arrive intact (frames below, not a single `unknown cell`).

| Command | Result |
|---|---|
| `tools/pipeline.py build --scene vvardenfell` | code 0, 89 s. `extract`: 1404 cells, 1134 interiors, 316116 references, 18811 light sources, 3133 doors, 3672 models, 302510 placed. `convert`: 0 models converted, 3672 from cache, 0 errors; 2009 textures from cache, 0 errors; 1292 terrain tiles. `verify`: 11 passed |
| `pytest -q` | 201 passed |
| `scripts/game.py test` | 20 `MorrowindUE` tests, 0 failed |
| `scripts/game.py package` | code 0, 95 s; no `TES3Cache` in `package.log` |
| `game.py run "mw.crawl quit"` | code 0, 271 s; 1134 interiors, 0 errors |
| `game.py run "mw.door_test quit"` | code 0, `door_test passed` |
| `game.py run --start <name> "mw.shots quit dir=step4/<key>"` | six runs, code 0 |
| `game.py run "mw.fly quit"` | two runs, code 0; 117 and 8 stutters |
| `game.py run "mw.Light.Exterior 0" "mw.fly quit"` | two runs, code 0; 11 and 11 stutters |

No exceptions: 0 failed models and textures. Cold build and cache size - the "Interior cache" section.

## Interior traversal

`mw.crawl quit` (`t12_crawl.log`):

```
crawl start interiors=1134 from=0 to=1134
crawl done cells=1134 failed=0 median_ms=232 max_ms=431
```

- All 1134 interiors from the pointer loaded without errors: no `crawl failed` lines, not a single
  `LogMw: Error` or `LogMw: Warning` line in the log, all have `failed=0`, `dropped=0`, `dropped_doors=0`.
- Traversal step time (map switch, cell build, check) - median 232 ms, maximum 431 ms
  (`Omaren Ancestral Tomb`; then `Nissintu` 418, `Pudai Egg Mine, Queen's Lair` 403 ms). The cell build itself
  (`wall_ms` on the `interior ... ready` line) - median 104 ms, maximum 205 ms.
- Light sources across all interiors: 15379, doors 2025. The most sources are at `Falasmaryon, Upper Level`
  (95) and `Telasero, Upper Level` (87).
- 322 negative sources skipped in 142 interiors (`negative_light=` in the load summary; see
  "Deviations from the specification").

## Doors

`mw.door_test quit` (`t12_door.log`): island near the office (-2,-9) - door - office - door - island.

| Step | Cell | Pawn | Expected | Distance | Transition time |
|---|---|---|---|---|---|
| entry | `Seyda Neen, Census and Excise Office` (Interior) | -68.922, 192.580, 505.849 | -68.922, 192.580, 505.849 | 0.0 cm | 0.27 s |
| exit | `-2,-9` (Exterior) | -14112.810, 103471.191, 413.954 | -14112.810, 103471.191, 413.954 | 0.0 cm | 1.04 s |

Both position checks passed (tolerance 50 cm). The door label in the office is `-2,-9` (the cell has no name, see
"Deviations"). No transitions longer than 3 s: the exit to the island is longer than the entry because of the 5x5 ring (25 cells, 943 ms
wall clock).

## Frames of six interiors

`game.py run --start "<name>" "mw.shots quit dir=step4/<key>"`, frames in `runtime/cache/reports/step4/<key>/`.
Views: `start` (start point - center of the cell object bounds), `light1..3` (at three sources), `water` (camera under
the water, if the cell has water). GPU time is the average over 60 frames before the shot.

| Key | Cell | Sources (shadowed) | GPU by view, ms | Average |
|---|---|---|---|---|
| `grotto` | Vassamsi Grotto | 6 (6) | start 6.80, light1 5.59, light2 7.24, light3 7.54, water 5.44 | 6.52 |
| `office` | Seyda Neen, Census and Excise Office | 26 (8) | 4.37 / 5.70 / 6.11 / 5.95 | 5.53 |
| `daedric` | Ashalmawia, Shrine | 13 (8) | 4.43 / 5.64 / 5.32 / 4.00, water 2.77 | 4.43 |
| `tomb` | Andrano Ancestral Tomb | 32 (8) | 4.96 / 3.81 / 5.69 / 6.07 | 5.13 |
| `dwemer` | Arkngthand, Hall of Centrifuge | 27 (8) | 5.09 / 6.07 / 6.00 / 5.75 | 5.73 |
| `vivec` | Vivec, Foreign Quarter Canalworks | 40 (8) | 5.50 / 6.45 / 7.08 / 7.29 | 6.58 |

Names chosen from the pointer: daedric ruins - `Ashalmawia, Shrine` (there is no `Ashalmawia` name in the pointer, there are
`Ashalmawia, Shrine` and `Ashalmawia, Shrine, Sunken Vaults`), tomb - `Andrano Ancestral Tomb`, dwemer
ruins - `Arkngthand, Hall of Centrifuge`, Vivec quarter - `Vivec, Foreign Quarter Canalworks`.

By eye:

- **Vassamsi Grotto.** `start` - camera outside the cave (task 11 decision: the bounds center in this cell is behind the geometry),
  the frame shows fog and rock silhouettes. `light1` - passage to the door, walls faintly lit, ambient turquoise, not black.
  `light3` - source point above the water, a faint light pool; the water plane is light gray. `water` - turquoise
  tint, rocks dark. No overexposure; source light is weak.
- **Seyda Neen office.** `start` - camera pressed right against a tapestry, frame almost black (unsuccessful view).
  `light1` - table, candles, carpet, the room ambient visible; on the left, gray fog behind the wall (camera at the room edge).
  `light3` - candelabrum and tapestries in warm light, shadows present. No overexposure.
- **Ashalmawia, Shrine.** `start` - view from below between platforms, lots of fog. `light1` - candles on the altar, stone
  lit, ambient visible. `water` - even green tint, nothing visible (no underwater fog, only
  the tint). No overexposure.
- **Andrano Ancestral Tomb.** `start` - camera between tiers, frame flooded with the cell's yellow fog (fog color
  40,25,0). `light2` - lantern by the door casts a warm pool on the wall, the rest is dark: cell ambient 10/255.
  No overexposure.
- **Arkngthand, Hall of Centrifuge.** The darkest: cell ambient 10,10,15 out of 255. `start` and `light3` almost
  black; `light1` - lantern and reddish reflections. This is how the data says it should be, but darker than expected; only the owner
  can compare with OpenMW.
- **Vivec, Foreign Quarter Canalworks.** `start` - the whole hall visible: ambient, candles, fountains. In the canals, instead of water
  a light gray fog background: the cell has no water flag (`water_height` = `null` in the cell document, the neighboring
  `Underworks` has water). `light2` - fountain and sconces, floor lit. No overexposure.

Summary: in all six cells the ambient is not black (except the data-dark dwemer ruins), source light is visible on the
`light*` views, no overexposure. The `start` views in four cells are unsuccessful: the center of the object bounds falls outside
the room or into a wall.

GPU comparison with task 10: there the office was 3.90 - 4.39 ms, the grotto 3.45 - 3.64 ms; now 5.53 and 6.52 ms. The
`light*` views after task 11 are placed differently (camera from the source toward the center with an obstacle check), so the
numbers are not directly comparable; the cause of the increase was not investigated.

## Flight with lanterns

`mw.fly quit` (1500 cm/s), the step 3 route. Default value: without MegaLights, shadows on the 8 nearest sources
(task 10 decision). Stutters - frames longer than 50 ms by the ring-buffer counter; GPU - average per segment, ms.

| Run | Stutters per segment (total) | Longest | GPU Vivec / Red Mountain / Ald'ruhn / Seyda Neen |
|---|---|---|---|
| with lanterns, 1 (`t12_fly_1.log`) | 35 / 31 / 12 / 39 (117) | 86.8 ms | 13.31 / 11.02 / 10.08 / 10.32 |
| with lanterns, 2 (`t12_fly_2.log`) | 2 / 6 / 0 / 0 (8) | 58.2 ms | 9.51 / 9.79 / 9.32 / 10.42 |
| `mw.Light.Exterior 0`, 1 (`t12_fly_ext0_1.log`) | 0 / 5 / 2 / 4 (11) | 56.7 ms | 11.02 / 11.36 / 11.93 / 13.58 |
| `mw.Light.Exterior 0`, 2 (`t12_fly_ext0_2.log`) | 1 / 1 / 4 / 5 (11) | 61.2 ms | 14.08 / 12.67 / 12.59 / 14.02 |

For reference: the first task 10 run with the same default value - 27 stutters up to 77.7 ms. Step 3: 0 - 3 stutters
up to 55 ms, GPU per segment 8 - 15 ms. With `mw.Light.Exterior 0` the island lanterns are off (`exterior_light_off=140` at
start).

What is visible:

- **The criterion is not met** with or without lanterns. GPU per segment is in the 8 - 15 ms band in all runs;
  more than 3 stutters in all runs, and there are frames longer than 55 ms.
- Without lanterns the stutters are no fewer than in the best run with lanterns (11 and 11 vs 8), and the GPU is higher. So the lanterns
  are not the only cause; the spread between runs (8 vs 117 on the same build) is larger than the difference between variants.
- In the "with lanterns, 1" run the game thread averages 5 - 5.7 ms (2.2 - 3.3 in the others), stutters occur in frames with
  GPU 7 - 40 ms and render thread up to 82 ms. The cause of the slow run was not found; the same spread was noted in
  task 10 and in step 3.
- The decision is the owner's: accept as is, turn off the island lanterns (`mw.Light.Exterior 0`), enable MegaLights,
  or analyze the frames with a profiler.

## Step acceptance (section 6.2 of the specification)

| Item | Status |
|---|---|
| 1. `vvardenfell` cache build with interiors; time, size, models, exceptions | done: cold build 4 min 46 s, repeat 89 s; cache 1.6 GB; 3672 models, 0 failures; no exceptions |
| 2. MegaLights probe and decision | done (the "MegaLights probe" section): the criterion is not met by any variant, default without MegaLights, 8 shadows; whether to enable MegaLights is the owner's decision |
| 3. Frames of six interiors, source light and ambient; underwater view in Vassamsi Grotto | done with notes: light and ambient visible, no overexposure; `start` views in four cells unsuccessful; underwater only a tint, no underwater fog |
| 4. `mw.crawl` over all interiors without errors; median, maximum, error list | done: 1134 of 1134, 0 errors, median 232 ms, maximum 431 ms |
| 5. `mw.door_test`: both cells and coordinates, pawn twice at the destination | done: 0.0 cm both times; transitions 0.27 and 1.04 s |
| 6. `mw.fly` with lanterns no worse than step 3 | not met: 117 and 8 stutters (without lanterns 11 and 11), up to 86.8 ms; GPU 9.3 - 13.3 ms within the step 3 band. Owner's decision |
| 7. Python and C++ tests | done: pytest 201, UE 20, `verify` 11 |
| 8. Owner walks through doors personally and looks at the interiors | not performed: awaiting the owner |

## Deviations from the specification

| What | In the specification | What was done and why |
|---|---|---|
| Reference for the interior file key | section 3.3: Python references for rules shared with C++ | reference only in Python: the file path is in the pointer, C++ does not compute the key (plan decision) |
| MegaLights probe | section 4.2: at the start of the step | after the sources are already built (task 10): without sources there is nothing to probe (plan decision) |
| Attenuation radius | section 4.2: attenuation radius = `radius` in cm | `AttenuationRadius` = 2 x record radius: the light boundary in the OpenMW shader is 2 radii (`lightutil.cpp`, linear attenuation 3.0/radius). If wrong - light reaches twice as far, fixed by one constant (task 6 decision) |
| Negative light | section 4.2: cancels out, as in OpenMW | not created: UE does not render negative light (`FColor` color, intensity <= 0 disables the source). The skip is counted as `negative_light` in the load summary: 322 sources in 142 interiors |
| Brightness | section 4.2: coefficient selected on frames | `mw.Light.Scale` = pi, derived from the formulas (UE diffuse light albedo / pi * Intensity), confirmed by frames (the "Lighting" section) |
| Interior environment | section 4.1: skylight = ambient | interior without Lumen GI and with constant exposure 1: Lumen darkened closed rooms, auto-exposure brightened them (task 10) |
| Interior fog | section 4.1: by the OpenMW formula | OpenMW formula (start = V x (1 - density), end = V, linear, V = 7168 units), but UE fog beyond the distance holds at 0.80 opacity, not 1.0; accepted on frames |
| Water underwater | section 4.4: underwater fog post-processing | only a turquoise tint over the cell fog, no underwater fog (tasks 7 and 10, not fixed) |
| E key | section 4.3: E - transition through a door | E also remains as pawn flight ascent: at a door one press both transitions and lifts a frame (task 8 decision; rebinding is the owner's decision) |
| Door label to the island | section 4.3: island cell name at the destination | if the cell has no name - `x,y` (the office door is `-2,-9`; Seyda Neen is -2,-10). Morrowind shows the region name, regions are not in the cache (task 8 decision) |
| Start point in an interior | section 4.5: center of the object bounds | done per specification, but in Vassamsi Grotto, the office, Ashalmawia, and Andrano the point is outside the room or in a wall (`start` frames). Alternative - the destination point of the first door into the cell; owner's decision (task 11) |
| Exit code on error | section 5: a scene error with `-MWExitOnError` ends the game | forced exit (`RequestExitWithStatus(true, 1)`) in `AMwGameMode::Fail` and `mw.door_test quit`: a normal exit on Windows lost the code and gave 0 (commit `24f0c77`, `t12_fail_red.log` / `t12_fail_green.log`). The log is flushed by the engine before exit, the rest of the cleanup on exit is skipped |
| `mw.crawl` and build errors | section 5: a scene error with `-MWExitOnError` ends the game | during traversal a cell build error is recorded in a list and traversal continues (needed for the complete error list of item 6.2.4; task 11 decision) |
| `extract.json` totals | section 6.2.1: build numbers | totals mix the island and interiors; the breakdown is given in the "Interior cache" section (task 2 decision) |
| `x,y` targets | section 4.5: `mw.coc x y` into an island cell | an `x,y` target is allowed if the cell exists in the scene (not only named ones); `999,999` is an unknown cell (plan decision R3) |

## Owner acceptance

The step was accepted by the owner on 2026-10-06 after an in-game traversal (transitions through the office doors and Arrille's Tradehouse).
The open items below move to the following steps.

## What remains open

Owner decisions:

- Flight (item 6.2.6): stutters above the step 3 norm with and without lanterns (the "Flight with lanterns" section); MegaLights is
  off by default. Decide: accept the criterion as is or investigate. Stutters occur with `mw.Light.Exterior 0` too,
  so it is not only the lanterns; a candidate for a single profiler capture - shadow recomputation on the move
  (`SetCastShadows` on moving sources during flight), a capture with the shadow policy frozen.
- Underwater fog (item 4.4): currently only a tint over the cell fog. Decide whether real underwater
  fog is needed (changing fog density and distance underwater in the game mode tick) or whether the tint is enough.
- Interior start point (`mw.coc`, `-MWStart`, F2): the center of the object bounds per section 4.5 is outside the room or in a wall
  in 4 of the 6 acceptance cells (Vassamsi Grotto, the office, Ashalmawia, Andrano). Alternative as in OpenMW
  (`World::findInteriorPosition` for `coc`): the destination point of the first door leading into the cell, otherwise the bounds center.
  This requires a pointer of doors into the cell (via reverse doors), which is not in the cache yet.
- Source color: after the final review all colors (sources, ambient, sun, fog) are linear byte / 255,
  as OpenMW multipliers (the "Brightness" section); `mw.Light.Scale` = pi confirmed by frames. Cross-check with OpenMW frames
  when they are available.
- E key for door and ascent; door labels `x,y` instead of the region name.
- Acceptance item 8: the owner's walking through doors. Not covered by automation: re-entering the same cell twice
  (`mw.door_test` makes one round) and the F2 window (focus, input, Esc, Enter, double click, held keys,
  transition to another cell with the window open).
- Data-dark interiors (Arkngthand) and the `Vivec, Foreign Quarter Canalworks` canals without water (the cell has no water
  flag) - compare with OpenMW.

Not fixed in this step:

- The water plane is almost white at a shallow angle (`M_InteriorWater`).
- Candles and sconces partially shadow their own light with the model.
- The `start` and `light*` views in `mw.shots` may end up outside the room: there is no "inside" check; with a zero
  "from center" vector the view is undefined; `LightViewFrom` does not account for hits closer than 30 cm (a wall-mounted source may
  look through the wall).
- GPU time of interior frames is above the task 10 numbers (the views are different), no profile was captured.

Minor review notes that can wait (from the execution log and the final review):

- Pipeline: the `AMBI` fog density is unbounded and unitless in `cell-cache-v3.md` (C++ `Fog()` clamps to 1);
  the build output is not quoted in the report, `runtime/cache/reports` holds the `seyda_neen` reports, the vvardenfell totals are not
  reproducible from the files.
- Pointer and cell plan (C++): interiors differing only in case overwrite each other (no collisions in the Morrowind
  data, matters for mods); the name in `ExteriorNames` is not cross-checked against `ExteriorGrids`; a door without
  a `cell` key is treated as a door to the island; a document with both a grid and an interior silently loses the interior.
- Loading: `GetPhysicsTriMeshData` warnings in the test output are not compared with
  the baseline; source skips (`negative_light`, `exterior_light_off`) fall into the general `skipped:[...]` reference list,
  although some of those references are placed by a model - name the difference in the load line description or add separate
  counters.
- Environment: fog beyond the distance is 0.80, not 1.0 (accepted on frames); there is no separate test for start point selection.
- Doors and transitions: `MwTravelFromDoor` is computed twice on door change; the 50 cm check uses the same
  `MwPawnAt` as placement; `UMwGameInstance::Pending` is not cleared if `OpenLevel` fails.
- F2 window: the request is truncated at both ends; `GoTo`, Enter, and double click have no autotests (checked by the owner).
- `mw.crawl`: only dropped references, doors, and wrong cells count as cell errors; failed textures and
  models without a dropped reference are not counted (currently "0 errors" is confirmed by a log search).
- Trivia: an extra "Reference:" comment above `Brightness` in `MwLight.h`; the task 10 environment tests were written
  after the fix (a process note).

Closed after the report: `scan_interiors` reads only the cell name (`get_cell_name`), without parsing references; a full pass over
the interiors takes about 1 s, not the 90 s that was recorded; pipeline tests for `interiors: "all"` and for
`ExtractError` on a missing interior; `MwInteriorEnvironment::Apply` is idempotent (a repeat call replaces the volume and the
water plane), the test checks the water center on X and Y; `Prioritize` puts interior jobs first; the flickering
source is stored as a weak reference.

Closed: source pointer keys in lowercase (lookup also in lowercase); different flicker phases per
source (`PhaseOf`); the `PlacePawn` duplicate. Fixed after the final review: source color (above); a stale scene description
without `index` - now `PipelineError` "run pipeline.py extract" instead of `KeyError`; the F2 window closes when its world is
unloaded and always removes itself and the input mode via the window client, the cell pointer is copied;
`mw.door_test` does not start during `mw.crawl`.
