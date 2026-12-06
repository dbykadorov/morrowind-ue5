# Runtime plan step 35: distant view (B) and memory

Date: 11.11.2026. Status: Opus draft; the owner said "go" on 11.11.2026 to the proposal: step 35 - distant view,
first portion - investigating memory spikes.

Basis: [graphics options](2026-10-26-graphics-pass-options.md), direction B, owner's order A -> C+G -> D -> B.

## 1. Goal

Island to the horizon instead of fog: distant cells simplified, like Distant Land in MGE XE and OpenMW. The classic
is unchanged (toggle `mw.gfx.distant`, classic preset 0).

## 2. Why memory first

At step 34 the working memory of the same scene jumps from run to run:

| Scene | Preset | Working memory peak, MB | Video memory peak, MB |
|---|---|---|---|
| Balmora wall, 16:00, six runs | remaster | 5292-7705 | 3322-3497 |
| Balmora hill, four runs | remaster | 8489-9250 | 3537-3582 |
| Seyda Neen, sunset and day | classic | 5124-5244 | 2871-2903 |
| Balmora and the storm | classic | 5987-6389 | 2984-2999 |

Video memory is stable; the process memory jumps. The distant view will add meshes and textures for distant cells.
While the spread is over 2 GB, its cost cannot be measured.

## 3. Portions

1. **P1. Memory investigation** (executor - measurements, Opus - conclusions). One scene (Balmora wall), 5 runs each
   of the remaster and the classic. In each run, `memreport -full` snapshots at 20 s and 60 s after load, plus an LLM
   breakdown (`-LLM -LLMCSV`) if the Development package provides it. Summary by tags: what changes between runs.
   Outcome: the cause of the spread and, if it is ours, a fix portion.
2. **P2. Distant view trial.** Research and measurement. How many cells are visible from Balmora hill and from Red
   Mountain.
   - Ground of distant cells as a single low-resolution mesh (we have LAND heights).
   - Large statics: simplified meshes or impostors.
   - Cost in memory and in frame time on the 7600 XT.
   Outcome: the approach and the budget, the owner's decision.
3. **Owner decisions 11.11.2026 after P2.**
   - Fog is part of the game's atmosphere. The ring of full cells is 3 (7x7) in the remaster, 2 in the classic.
     Portion P2c.
   - Beyond the fog - a haze with silhouettes of distant mountains (Red Mountain, the ridges), not a white wall.
4. **P3a. Distant land.**
   - The tool bakes from `runtime/cache/cells/*.cell.json` (`land.heights` 65x65, `colors`, `textures`) a distant
     land file: heights at a step of 8 vertices (9x9 per cell). Vertex color = average color of the ground texture
     multiplied by VCLR.
   - The game builds the island mesh from it in chunks of 8x8 cells. No collisions, no shadows, one simple material
     with vertex colors.
   - Inside the ring of full cells the distant land is not drawn: the material discards pixels closer than the ring
     edge, the mesh is lowered by 2 m to avoid jitter at the seam.
   - Toggle `mw.gfx.distant` (remaster 1, classic 0).
5. **P3b. Haze.**
   - The fog beyond the ring edge is not solid: maximum opacity below 1, or a second, sparse haze out to the far edge
     of the land. Mountains in the distance turn bluish and lighten toward the weather fog color.
   - The owner picks the per-frame density.
6. **P3c (based on results).** Large distant statics: rocks and buildings as silhouettes.

## 4. Acceptance criteria

- The spread of the working memory peak of one scene is explained; if the cause is ours - narrowed.
- Distant view: the horizon is visible from Balmora hill; the worst 2 s of the flight no lower than 30 fps; video
  memory within 16 GB with headroom (threshold set based on P2 results).
- Classic: frames match step 34.
- UE tests 0 failures; quests: 359 PASS and the same 3 FAIL.

## 5. Process

The executor (Strata via the delegation agent) does the code, builds, game runs and measurement series per exact
assignments. Opus writes the assignments, picks the camera angles and verifies the result.
