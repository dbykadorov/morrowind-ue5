# Step 32: sky, light, and remaster color, report (08.11.2026)

Specification: [2026-11-06-runtime-step32-sky-light-color-design.md](../design/2026-11-06-runtime-step32-sky-light-color-design.md).
The owner's approval of the sunset frames was given on 08.11.2026 after the probe; the final acceptance frames below are still awaiting the owner's review.

## What was done

- Volumetric clouds `World/MwClouds` with their own material and noise, only in the remaster and only outdoors.
- Rules in `Data/MwSkyLook`: a table of 10 weather types across 4 phases of the day; values are blended by hour and by weather transition with the same
  weights as `MwWeather` colors. Fields: coverage, density, cloud ambient light, sunset tint, air haze,
  ray strength, saturation, contrast, gamma, white balance, glow.
- Cloud tinting by a low sun: sun color from the tables raised to the power of 3, from 20 degrees above the horizon to 6 below it.
- Sun, moons, and stars go behind the clouds (`M_MW_SkyCloudFog`); at night clouds take 0.2 light.
- Air haze outside storms per weather, and the step 31 storm fog: the larger of the two is taken, so the storm grows out of the haze without a jump.
- Rays: sun scattering in volumetric fog, twice as weak at night.
- Color grading by phase and weather; gray weather loses color and warmth, the ash storm in the remaster is grayer and colder.
- Console `mw.sky.*` only overrides the table; `mw.gfx.clouds|shafts|world_fog|grade` enable the effects one by one.
  Classic takes none of it.

## Frames

`runtime/cache/reports/s32_acc/` (2560x1440, `c_` classic, `r_` remaster): sunset and sunrise in Seyda Neen, sunset in
Balmora, clear-weather day and night, rain, thunderstorm, ash storm, blight. Summaries `frames.png`, `balmora.png`.
Two sunset frames one minute apart: `r_minute0.png`, `r_minute1.png`, summary `minute.png`, the clouds moved.
Tuning along the way: `runtime/cache/reports/s32/cmp*.png`.

## Cost of the effects

`mw.gfx_ab`, remaster, 2560x1440, sunset 19:30, Seyda Neen, 10 cycles. Measured before the tables: haze 0.1 unchanged,
rays were 3, now 2.36 at 19:30 per the table, table-based color grading is close to the probe values:

| Effect | GPU, ms |
|---|---|
| clouds | 1.00 |
| air haze | 2.21 |
| rays | 1.08 |
| color grading | 0.54 |

All together: GPU about 19.8 ms, frame 23 ms, about 43 fps at this spot. The machine is not quiet: the owner's virtual machine windows are on the GPU.

## Flyover

`mw.fly short`, remaster, 2560x1440 without a frame cap (`t.MaxFPS 0`), one lap per weather:

| Weather | Average frame, ms | GPU, ms | Worst 2 s, fps | Video memory, MB |
|---|---|---|---|---|
| clear, 19:30 | 13.7 | 11.8 | 68.4 | 3668 |
| ash storm, 12:00 | 14.8 | 12.8 | 63.6 | 3720 |

The specification criterion (no lower than 30 fps, video memory up to 16 GB) is met. The render spike at the start of the flyover remains
(max 0.5-0.8 s), as in step 31.

## Level changes

- `mw.start_test` in the remaster: PASS.
- `mw.door_test` (outdoor - interior - outdoor, Seyda Neen): exit code 0.
- `mw.travel_stress count=10`: failed=0, median 1188 ms.
- Interior (`Arrille's Tradehouse`): `mw.sky_look` writes `clouds=0`. Classic outdoors: `clouds=0 shafts=0 world_fog=0 grade=0`.

## Tests

- `checks.py ue`: 133 tests, 0 failures.
- pytest `-m "not data"`: 1054 passed, 2 failed in `tests/test_artifacts.py` (the converted model
  `chimney_smoke02.nif` is missing from the scene cache). Full pytest: 2 more data failures (`test_scene_selection_counts` 288 vs 285,
  `test_extract_report_lists_skip_reasons`). Step 32 does not change the checked Python; the failures depend on cache contents
  and on data after the step 30 mods; they were not investigated in this step.

## Quests

`game.py quests`, classic, set of 362. Result as before the step: 359 PASS, 3 FAIL (the same `B7_DrathaHort`, `HR_FindTharen`,
`MV_ParalyzedBarbarian`), 0 new. In the full run 329 PASS: part 12 was killed by the memory watchdog for the first time (4276 MB at
a threshold of 4000); the retry ended 9 s after loading with no summary line and no crash dump. The same 30 quests separately:
30 PASS, peak 2194 MB. Peaks of the other parts are 1920-2623 MB. The memory spike in a single part is the same open question as in step 31,
only in a different part. Full-run report: `runtime/cache/reports/s32_acc/quest_runs.txt`, part 12 log `part_12_full.log`.

## Open questions

- Cloud flicker while moving on `mw.fly short` was not eyeballed: the flyover runs without a window, there is no video. A pair of frames
  one minute apart shows the shift without trails.
- Grain on close-up clouds and flat clouds in overcast weather.
- The red band of the night sky is Morrowind's own sky color.
- A weather transition over time within a single run was not captured on frames (the time was frozen); smoothness is guaranteed by the construction and
  by the table-step test.
- The memory spike up to 4.3 GB in one quest part and the early exit of its retry, cause not established.
- Blight stays red: color grading removes the sharpness, but the fog color is set by the game's tables.
