# Runtime step 44 C5 — OneWorld door transitions

## Scope

The Windows package was built from the C4 experiment branch. Classic rendered on Intel UHD through D3D12 adapter 1. The RTX remained assigned to inference. MSI packaging, tests, quest parts and measurements ran serially.

## Regression

- Win64 packaging succeeded. With the GOTY data path configured and reference reports regenerated, all 220 UE automation tests passed.
- The full Classic quest set ran with OneWorld off at 640×360. All 13 parts completed. The results match the reference for every one of the 362 quest IDs.
- The total is 359 PASS and 3 historical FAIL. The failure messages match for `B7_DrathaHort`, `HR_FindTharen` and `MV_ParalyzedBarbarian`. The report found zero newly broken quests.
- The targeted Python tests for quest reports and remote orchestration passed 22 of 22. The adapter argument reached every quest part.

The approach and the enabled-mode quest and save/load checks are documented in the [C4 acceptance report](2026-12-runtime-step44-c4.md).

## Door measurements

The same package, adapter, Classic preset, 960×540 resolution, game time and weather were used for both modes. Each route ran five complete door cycles. Times are end-to-end from the door request until the view is shown. The first entry is one observation. The repeat-entry median is based on four observations and the exit median on five.

| Location | Mode | First entry (ms) | Repeat entry median (ms) | Exit median (ms) | Slowest exit (ms) |
| --- | --- | ---: | ---: | ---: | ---: |
| Arrille's Tradehouse | Standard | 2,414.7 | 2,430.6 | 30,465.6 | 30,564.9 |
| Arrille's Tradehouse | OneWorld | 805.9 | 297.3 | 329.9 | 365.0 |
| Census and Excise Office | Standard | 2,519.9 | 2,658.5 | 30,533.7 | 30,723.7 |
| Census and Excise Office | OneWorld | 798.2 | 286.5 | 337.3 | 339.2 |

All 20 OneWorld legs stayed in their original game world. All eight cached entries had zero build time. The ten measured OneWorld exits took 281.0–365.0 ms.

| Location | Mode | Process memory at legs 5 and 10 (MiB) | Adapter memory at legs 5 and 10 (MiB) | Cached interiors at leg 10 |
| --- | --- | --- | --- | ---: |
| Tradehouse | Standard | 1,826 → 2,161 | 568 → 882 | 0 |
| Tradehouse | OneWorld | 2,583 → 2,590 | 1,245 → 1,299 | 1 |
| Census Office | Standard | 1,894 → 2,149 | 533 → 859 | 0 |
| Census Office | OneWorld | 2,563 → 2,538 | 1,220 → 1,287 | 1 |

Leg 5 finishes inside and leg 10 outside. These samples cover both render states over five loops. OneWorld retains the exterior and therefore uses more memory than the standard map path.

## Visual review

The four final exterior captures agree on the camera framing and the restored rain, outdoor geometry and water where it is visible. Rain streaks vary between frames. The paired Tradehouse interior captures show the same framing and indoor lighting, with dry surfaces in both modes.

### Remaster on MSI RTX

On 2026-12-09, eight sequential off-screen Remaster runs on the NVIDIA RTX 5000 Ada Generation Laptop GPU produced four pairs at 1280×720. The runs used the same package, noon with the game clock stopped, and Rain weather. Every log confirmed D3D12 adapter 0, ray tracing enabled, and `r.Lumen.HardwareRayTracing=1`. At both doors, the interior pairs were captured on the second entry and the exterior pairs after five full cycles. All 26 OneWorld transitions in the four enabled runs stayed in their original world. The second entry in each interior run was served from cache.

The interior pairs match in framing, candle lighting, shadows, and geometry. No outdoor rain or sky is visible inside. After five exits, the Tradehouse frames show restored rain, fog, shoreline foam, and water reflections. The Census Office frames show restored rain, outdoor lighting, and the same view of the wall and vegetation. Rain streaks, water ripples, and moving foliage vary between runs. Visual review passed for both locations.

Original PNGs, paired comparison sheets, and run logs are in `runtime/cache/reports/s44/remaster-rtx/`. The comparison sheets are `tradehouse-comparison.png` and `office-comparison.png`.

## Integration and door follow-up

The public source integrates OneWorld in `703347e` and the grounding and hold-to-enter follow-up in `8ba4d41`. Before integration, the owner confirmed both follow-up changes in Terurise Girvayne's House on the Radeon RX 7600 XT. The tested development package was built from revision `284880a`.

- Standard map travel and immediate Space activation are the defaults. `-MWOneWorld` enables same-world door travel where the destination is supported. `-MWDoorHold` independently enables a 325 ms forward hold at a transition door, with a progress ring and cancellation on release.
- Walking door arrivals check for a walkable surface within 200 cm before the view appears. The check applies to entry, exit, and interior-to-interior travel. When there is no suitable surface, normal falling or swimming takes over.
- Targeted follow-up checks ran in Classic on MSI Intel UHD. Terurise Girvayne's House passed entry and exit with standard travel and OneWorld, including cached re-entry. Fort Pelagiad to South Wall passed with both paths. The original interior gap at Terurise Girvayne's House was about 110 cm. The final capsule clearance was 2.15 cm, with walking active before reveal.
- The hold, release, and Space probes passed. A separate swing-door smoke and a run with the hold flag omitted confirmed the rollout boundary. The 325 ms value is a threshold checked per frame. The timed Intel run activated after 391 ms.

The timings and full quest counts above describe the original C5 package. The follow-up used the targeted checks listed here. Its logs are under `runtime/cache/reports/door-hold/` in the verification worktree.

## Reproduction

Run `scripts/game.py quests --part 30 --mem-limit-mb 8000 --res 640x360 --engine-arg=-graphicsadapter=1` for the default-path quest comparison.

Use `scripts/game.py run` with `--preset classic --start=-2,-9 --res 960x540 --hour 12 --timescale 0 --weather Rain --engine-arg=-graphicsadapter=1` for the measurements. The console command is `t.MaxFPS 30,mw.door_timing <interior> n=5 shot expect=0 quit`. For OneWorld, pass `--engine-arg=-MWOneWorld` and set `expect=1`. The measured interior selectors were `Tradehouse` and `Census_and_Excise_Office`.

For the follow-up, use the same Classic command with `--engine-arg=-MWDoorGroundProbe`. Run `mw.door_timing Terurise_Girvayne n=2 expect=1 quit` with `-MWOneWorld` and repeat with `expect=0` and the flag omitted. For the interior-to-interior route, start at `0,-7` and run `mw.door_timing route=Fort_Pelagiad+South_Wall expect=1 quit`. With `-MWDoorHold`, run `mw.door_hold_probe hold quit`, then repeat with `release` and `space` instead of `hold`.

The original C5 logs, frames, and quest reports are stored under the local runtime reports directory. The hardware visual check passed, and both door options were integrated into `main` as opt-in features.
