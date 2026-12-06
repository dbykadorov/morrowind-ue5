# Runtime plan Step 20: report

Date: 2026-10-20. Status: accepted by the owner on 2026-10-20. Specification: [2026-10-19-runtime-step20-performance-design.md](../design/2026-10-19-runtime-step20-performance-design.md). Plan: 260-runtime-step20-performance.md.

Commits for runtime/step20: f74f94b spec and plan, baseline; e278c2b / 2c836dc VSM queue, hitch line; this report.

The full flight runs without hitches, without VSM queue overflow, and with memory within 2.2 GB, both with a window and without one.

## Owner decisions

- 1: scope - full flight and hitches, VSM overflow.
- 2: VSM - first a queue limit, otherwise shadows of distant meshes are not in VSM.
- 3: startup hitch - loading screen, together with the UI base (not in this step).
- 4: acceptance - fly x3 and crawl: no more than 3 hitches per flight, memory up to 2.5 GB, traversal median up to 300 ms, no
  VSM message; measurement of 100 Argonians with a window.
- Based on the initial measurement (0 hitches), the owner reduced the step to a single Muse task; the new shadows were accepted from frames.

## Initial measurement

Full `mw.fly` with the step 19 build and a 60 frames-per-second cap:
- 0 hitches;
- peak memory 1914 MB;
- video memory 2.7 GB;
- VSM message 1 time.

The full-flight hitches went away together with the step 19 memory fix.

## VSM queue

- The queue for marking non-Nanite meshes is a shader-side array of 128 slots per thread group
  (`VirtualShadowMapBuildPerPageDrawCommands.usf:90`). The size is fixed at compile time, there is no variable.
- Our one-cell-wide static groups (82 m) take a slot at every sun clipmap level they reach.
  The engine does not do its own small-shadow culling for VSM (`ShadowSetup.cpp:2135`).
- Fix:
  - `r.Shadow.Virtual.Clipmap.LastLevel=13` in `DefaultEngine.ini`. Sun shadows are drawn up to 164 m - that is the ring
    of loaded cells. The default was 8 km, where there are no cells.
  - `mw.Shadow.Cells 1`: statics, ground, and cell doors do not cast shadows farther than one ring (about 82 m).
    The value -1 restores shadows for all cells.
- Frames of Balmora in clear weather at 14:00, old shadows against new, differ in less than 0.06% of pixels: the distance
  is covered by fog. The frames are in `runtime/cache/reports/s20_shots/`. The owner accepted the new shadows.

## Hitch line

Added to the previous fields `gpu_ms`, `gt_ms`, `rt_ms` and the NPC counters:

| Field | What it means |
|---|---|
| `gc` | whether a garbage collection ran in the frame: running, frame or none |
| `gc_ms` | garbage collection time |
| `cells_unloaded` | how many cells were unloaded in the frame |
| `cell_destroy_ms` | time to destroy those cells |
| `rt_wait_ms` | render thread wait |
| `gt_wait_ms` | game thread wait |
| `present_ms` | frame presentation time |

The hitch threshold is set by `mw.HitchMs`. The small hitches at startup (26-34 ms with a threshold of 20) come from waits between threads, not from garbage collection or unloading.

## Final runs

| Run | Result | Threshold |
|---|---|---|
| UE tests | 71, 0 failed | - |
| pytest | 611 passed | - |
| mw.fly x3 without window, hitches | 0, 0, 0 | no more than 3 |
| mw.fly x3 without window, peak memory | 1925, 1913, 2145 MB (video memory 2.7-2.8 GB) | up to 2.5 GB |
| mw.fly x3 without window, VSM messages | 0, 0, 0 | none |
| mw.fly with window, no frame-rate cap | 0 hitches, peak 1943 MB, VSM 0 | - |
| mw.crawl | 1134 cells, 2 errors (ken's test hole, Magas Volar - as in steps 18-19), median 222 ms, max 502 ms, memory up to 1650 MB, VSM 0 | median up to 300 ms |
| 100 clothed Argonians with window, frame | 11.1 / 11.0 ms (step 18, unclothed: 15.5 ms) | - |
| 100 clothed Argonians, game thread | 3.4 ms (step 18: 5.0 ms) | - |
| 100 clothed Argonians, GPU | 9.7-9.8 ms (step 18: 10.6-10.9 ms) | - |

## Execution

- Initial measurement, review of the edits, runs and report - the controller.
- The Muse task (VSM and the hitch line) was stopped by the controller after about 90 minutes: it was not updating the report.
  The code was reviewed by the controller and accepted. The Muse checked the `DefaultEngine.ini` setting without packaging (only the
  exe changed), so its result was re-verified on the packaged build.
- While the runs were going, Muse did groundwork for stages 3-5 and the UI. The branches are not merged:
  - muse/g-items-cpp - item records in C++, contains muse/g-items;
  - muse/g-dialogue - dialogue;
  - muse/g-scripts - MWScript, including an argument fix: 69 scripts with commas are parsed, 18370 of 18375 in total;
  - muse/g-ui - UI resource inventory.

## Step acceptance

| Item | Status |
|---|---|
| No more than 3 hitches per flight | 0, 0, 0 (and 0 with a window) |
| Memory up to 2.5 GB | 2145 MB maximum |
| Traversal median up to 300 ms | 222 ms |
| No VSM message | never |
| 100-Argonian measurement with window | 11.0-11.1 ms frame |

## What remains open

- Startup RTPSO Lumen hitch - loading screen, UI base.
- URO per cell, not per actor.
- Building clothed NPCs on the game thread: about 600 ms per full flight, causes no hitches.
- Distant shadows in clear weather without fog were not verified.
