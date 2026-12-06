# Step 35: distant view and remaster memory, report (12.11.2026)

Specification: [2026-11-11-runtime-step35-distant-view-design.md](../design/2026-11-11-runtime-step35-distant-view-design.md).

## P1. Memory spread

Scene: Balmora wall, 16:00, 2560x1440. `memreport -full` snapshots at 20 and 60 s, LLM breakdown (`-LLM -LLMCSV`). 23 runs.

| Set | Runs | Peak working set, MB | LLM: engine-tracked, MB | LLM: untracked, MB |
|---|---|---|---|---|
| remaster, DX12 | 6 | 7478-9778 | 4490-4550 | 6559-8635 |
| classic, DX12 | 7 | 5178-9441 | 2894-2997 | 4829-8895 |
| classic, no rendering (`-nullrhi`) | 2 | 798-992 | 675 | 50-52 |
| classic, DX11 | 2 | 1371-1488 | 2146-2148 | 380-483 |
| classic, DX12, no PSO precompilation | 3 | 5495-6398 | 2828-2837 | 5152-6441 |
| remaster, DX12, no PSO precompilation | 2 | 6278-7266 | 4402-4421 | 5527-6318 |

Conclusions:

- **Engine memory is stable.** What the engine tracks (objects, textures, meshes, shaders, RHI resources) differs by
  less than 60 MB between runs of the same scene. No leaks or spikes in our code.
- **The spread and the extra 5-7 GB come from the graphics card driver's DX12 path.** Without rendering, untracked
  memory is 51 MB; on DX11 it is 0.4 GB; on DX12 it is about 7 GB. The DX11 frame is the same.
- **UE5 PSO precompilation accounts for about 1.5 GB of this.** The remaining 5-6 GB and the spread stay in the
  driver; the engine sees only a few MB for PSOs.
- **Video memory is stable:** 3.3-3.6 GB in the remaster.

What this means for step 35:
- the cost of the distant view is measured with LLM-tracked memory (TrackedTotal) and video memory, not the process
  working set;
- the memory watchdog in runs keeps its margin.

I do not propose disabling PSO precompilation to save 1.5 GB of RAM: the owner's machine has enough (256 GB), and
without it the risk of stutter when material first appears grows.

## P2a. Brute force: wider ring of full cells

Balmora hill, 16:00, remaster, `mw.Ring.Radius` 2, 4 and 6 (5x5, 9x9, 13x13 cells), fog pushed back together with the
ring. 9 runs. The machine was
not idle at the time: the owner's virtual machine windows occupy the GPU (about 20%), so the flight at radius 2 gave
19.9 fps instead of 38 in the morning. Comparisons are only valid within a series.

| Flight | GPU, ms | Worst 2 s, fps | Stutters | Peak video memory, MB | LLM tracked, MB |
|---|---|---|---|---|---|
| radius 2 | 25.9 | 19.9 | 53 | 5141 | 5244 |
| radius 4 | 27.4 | 11.3 | 81 | 5696 | 6399 |
| radius 6 | 27.7 | 0.4 | 97 | 7479 | 7212 |

- Frame cost grows little (+1.9 ms GPU), but memory and streaming grow a lot: video memory +2.3 GB, tracked memory
  +2 GB, stutters almost double. A full cell carries NPCs, lights, scripts, collisions and small statics; from afar
  they are not needed.
- Static measurements at startup are invalid: the initial load is always 5x5, and the frame was captured before the
  ring finished loading. But the frame at radius 6 shows what pushed-back fog gives: the valley is visible deeper.

Conclusion: brute force does not work. A separate distant layer is needed: the ground of distant cells as one
simplified mesh and only large statics, without NPCs, lights, scripts and collisions.

## P2b. Fog at 3 and 4 cells

Balmora hill, remaster, frames captured after the ring finished loading; flights on an idle machine within one hour.

| Flight | Worst 2 s, fps | Stutters | Peak video memory, MB | LLM tracked, MB |
|---|---|---|---|---|
| radius 2 | 44.3 | 9 | 4882 | 5315 |
| radius 3 | 37.6 | 11 | 5455 | 6069 |
| radius 4 | 36.3 | 12 | 5563 | 6298 |

- At radius 3 the fog thins out and the next strip of ground is visible; at 4 the fog wall disappears entirely.
- Fog remains part of the game's mood (owner decision 11.11). Radius 3 was chosen: the cost is +0.6 GB of video
  memory and -7 fps in the worst 2 s, within the 30 fps criterion.

## P2c. Ring radius per preset

`MwGfx::FSettings::RingRadius`: classic 2 (5x5 cells, as before), remaster 3 (7x7). `mw.Ring.Radius` and
`mw.Ring.KeepRadius` default to -1 and take the preset value; an explicit value remains an override. The fog ends at
the ring edge in both presets. Verification: the remaster loads 49 cells, classic 25.

## P3a. Distant land

The whole island beyond the ring as one simplified mesh: LAND records, 9x9 vertices per cell, chunks of 8x8 cells
(34 chunks, 116k vertices, build 0.3-0.7 s at world load). Vertex color = average ground texture color x VCLR color.
No collisions, shadows or distance field; 2 m below the full ground; hidden inside the ring by a material mask
(`M_MW_DistantLand`); hidden in interiors. Enabled by `mw.gfx.distant` (remaster yes, classic no).
Flight: with land 41.9, without 39.2 fps in the worst 2 s - the cost is within noise.

## P3b. Haze over distant mountains

- First attempt, a fog density cap (`mw.sky.fog_max_opacity`), gives an even veil over the whole frame: from the hill
  it changes almost nothing, and from above everything turns milky. Rejected.
- Accepted approach: the distant land material is transparent and without fog, and computes the haze itself. At the
  ring edge `mw.distant.haze_min` (0.6, owner choice 12.11), growing further to `mw.distant.haze_max` (0.9) by
  `mw.distant.haze_end_cells` (30) cells; haze color = fog color x `mw.distant.haze_gain`.
- The white strip under the mountains in the top-down frames is fog over the near ground of the ring, not haze; it is
  not visible from the ground.

## P3c. Large statics in the distance

- Count via cache: the island has 111k STAT/ACTI/DOOR references; within a radius
  of 20 m - 3525 references, 99 models, 2.1 million triangles; from 10 m - 27k (many small clutter items), not taken.
- In game: models are loaded through the same path as full cells (`UMwWorldSubsystem::LoadMeshForDistant`, in the
  background), one instanced mesh per model, flat color (average color of the first texture), the same haze as the
  ground (`M_MW_DistantStatic`). The ring mask is per reference cell, not per pixel: a building from a loaded cell is
  not duplicated as a silhouette. Threshold - `mw.distant.static_min_m` (20). Result: 108 models, 3543 references,
  build 1.4 s at world load.
- Cost: four flights mixed, with silhouettes 33.9 and 34.4, without 33.2 and 33.1 fps in the worst 2 s - within
  noise; tracked memory +67-131 MB. The first version set the haze parameters on 109 materials every frame; now only
  on change.
- The silhouettes are thin: haze 0.6 dims them the same as the ground. The Vivec cantons from the sea (about 6 cells)
  read as gray silhouettes.

## Acceptance

- UE tests: 168, 0 failures.
- Remaster flight: worst 2 s 33-34 fps (criterion 30); video memory up to 5.5 GB out of 16.
- Classic vs the step 34 build: from the hill, average difference 0.7-0.8 per channel, 1.8% of pixels differ by more
  than 8 - all in the animated water of the canal; from above 0.2 per channel, 1 pixel. Frames are the same.
- Quests (8 GB memory watchdog): 359 PASS out of 362, the same 3 FAIL (`B7_DrathaHort`, `HR_FindTharen`,
  `MV_ParalyzedBarbarian`), 0 broken.

Left for later:
- in classic the distant land and silhouettes are built (about 1-1.5 s at load and about 0.1 GB of memory) but
  hidden: they could be skipped until the preset enables them;
- the distant land is darker than the near one;
- the silhouettes could be given weaker haze than the ground, if you want them to read more strongly.