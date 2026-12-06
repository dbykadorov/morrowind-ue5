# Runtime plan step 3: the entire Vvardenfell exterior

Date: 2026-10-04. Status: approved by the owner; implementation - report `docs/probes/2026-10-runtime-step3.md`.

Basis: [ADR 0002](../decisions/0002-runtime-loading.md), step 3 in the master plan,
the [step 2 specification](2026-10-03-runtime-step2-skeleton-design.md), the section "What remains open for step 3"
of the [step 2 report](../probes/2026-10-runtime-step2.md).

## 1. Goal and scope

With the flying pawn you can reach any point on the island from Seyda Neen. No loading screen appears
along the way. Cells around the player load and unload on their own, and fog closes the horizon.

In scope for the step:

- cache of all exterior cells of `Morrowind.esm`;
- a ring of cells around the player and cell unloading;
- releasing meshes, textures, and materials that are no longer needed;
- sea covering the whole island;
- fog at the edge of the ring;
- step 2 leftovers: writing the cell record when the actor is destroyed, the hang of `game.py run`.

Out of scope for the step:

- interiors, doors, transitions to a cell by name (step 4);
- collision, walking (step 5);
- distant landscape, Solstheim, Vvardenhold;
- game start not from Seyda Neen.

## 2. Owner decisions (2026-10-04)

| Question | Decision |
|---|---|
| Acceptance criterion | Fly-through without a loading screen. Jerks at cell borders are acceptable as long as no frame is longer than 50 ms |
| Sea | One water zone for the whole island in the map `/Game/World/Exterior`, not moving. A probe verifies it before implementation |
| Ring | 5x5 cells around the player's cell |
| Collision | Not built until step 5 |
| Cache | A new scene `vvardenfell` with all exterior cells; the pipeline builds it in advance |
| Memory | Reference counters from cells. A mesh, texture, or material is released when no cell uses it anymore |
| Ring edge | Fog fully closes the view up to the edge of the ring |
| Start | Seyda Neen, as in step 2 |

A cell is 8192 Morrowind units, about 117 m. With a 5x5 ring, visibility extends to about 230 m before the fog.

## 3. Data

### 3.1. Scene `vvardenfell`

File `config/scenes/vvardenfell.json`:

```json
{
  "name": "vvardenfell",
  "level_name": "Vvardenfell",
  "cells": "all_exterior",
  "player_start": {"x": -9295.8, "y": -72851.8, "z": 250.0, "rot_z": 300.0},
  "skip_models": ["chimney_smoke02.nif"],
  "allowed_missing_models": [],
  "allowed_missing_textures": []
}
```

- The `cells` field accepts a list of pairs, as in step 2, or the string `"all_exterior"`. The string means
  all exterior cells of `Morrowind.esm` listed in the `CELL` records.
- In the cached scene description (`scenes/vvardenfell.json`) the `cells` field always stores an explicit
  list of pairs. From this list the runtime knows which cells exist and does not request the rest.
- Models and textures that could not be converted will appear in the `convert.json` report on the first
  build. The `allowed_missing_*` lists are filled in based on the results of that build. Every exception in
  the step report gets a reason.
- The `seyda_neen` scene remains: fast tests and the step 2 comparison frames run on it.

### 3.2. Pipeline

- Extraction walks the ESM once for the whole scene: object index, landscape texture index, all exterior
  `CELL` and `LAND` in a single pass. Currently each cell reads the file again.
- The slope in the sea (`terrain.py`, `open_sides`) appears only on the side that has no neighboring cell
  in the scene. For `vvardenfell` this is the map edge. Neighbors are determined from the scene's cell
  list, as now.
- Model conversion works the same way as in step 2. Already converted models are skipped via `meta.json`.
- Entries for models that no longer exist in any scene are removed from the mesh manifest.
- Expected cache size: about 1.2 GB, 1408 models, about 1400 landscape GLBs. Exact numbers go into the report.

### 3.3. Cache format

The cell v2 format and the scene description format do not change. `docs/formats/pipeline-cache.md` gains
the value `"all_exterior"` for the `cells` field in the scene config.

## 4. Architecture

### 4.1. Ring

A new class `UMwCellStreamer` (`World/`) - a world subsystem on top of `UMwWorldSubsystem`.

- Every frame it takes the pawn's position and converts it to a grid cell: `floor(x / 8192)`,
  `floor(y / 8192)` in Morrowind units. The function converting UE coordinates back to Morrowind is added
  to `MwCoords`. Its Python reference lives in fixtures.
- If the player's cell changed, it computes the needed set: the 5x5 ring cells that exist in the scene.
- Cells of the needed set that are not yet loaded and not loading are requested in order of distance to
  the player: nearest first.
- Cells outside the 7x7 square around the player are unloaded. The one-cell margin keeps cells from
  flickering when the player flies along a border.
- The ring logic (needed set, ordering, what to unload) is a pure function without the engine in
  `Data/MwRing`. It is covered by automated tests.

### 4.2. Loader

Changes in `UMwWorldSubsystem`:

- `CancelCell(Grid)` cancels a cell task that has not been assembled yet. The background task runs to
  completion; its result is discarded.
- `UnloadCell(Grid)` destroys the cell's actor, removes its record from `Cells`, and decrements the
  resource counters.
- The cell record is also removed when the actor is destroyed without going through `UnloadCell`. This is
  a step 2 leftover.
- The frame budget stays: 6 ms in game, 50 ms at startup.
- Work on the game thread proceeds from the cell closest to the player.
- Collision on cell components is disabled (`NoCollision`). Chaos cooking is not run.

### 4.3. Resource counters

- A cell remembers which meshes it uses. A mesh remembers its textures and material instances.
- The loader maintains the counters. A resource whose counter reaches zero is removed from the loader's
  dictionaries and from the material library. No references to the object remain; the garbage collector
  will collect it.
- Meshes and textures that failed to load stay in the error lists until the end of the game. They are not
  retried.
- Garbage collection is triggered by the engine as usual. A separate call is not needed unless measurements
  show otherwise.

### 4.4. Sea

- The map `/Game/World/Exterior` has one water zone and one ocean. They cover the island borders with a
  one-cell margin.
- First a probe on the step branch: a zone for the whole island. The probe answers the questions:
  - does the water near Seyda Neen look like it did in step 2;
  - is the stepped grid visible in the distance;
  - what does a frame cost;
  - what does rebuilding the zone after a cell load cost.
- If the probe is negative, work stops and the owner chooses between water behind the player and multiple
  zones. The probe result goes into the step report.
- The base for water is still only the landscape (`UMwTerrainGroundComponent`).

### 4.5. Fog

- Height fog (`ExponentialHeightFog`) in the map is tuned so the view is fully closed by the distance of
  two cells from the player.
- The camera's draw distance is no greater than this distance.
- Frames from above the sea and above land go into the report: the edge of the ring is not visible.

### 4.6. Start

- The game starts with the `vvardenfell` scene. The scene is selected by the argument `-MWScene=<name>`
  (default `vvardenfell`); `seyda_neen` remains for tests.
- The loading screen waits for the entire 5x5 ring around the start point.

## 5. Errors and reporting

- A cell that failed to assemble does not stop the others. The log gets a line with the reason; the summary
  gets `failed_cells`.
- A load summary line is printed at startup. The `mw.stats` command prints the current state:
  - how many cells are loaded;
  - how many meshes, textures, and material instances are in memory;
  - how many cells have been loaded and unloaded since the game started;
  - how many frames were longer than 50 ms after startup.
- `game.py run` without `--frames` exits with an error if the scene reported an error. This is a step 2
  leftover.

## 6. Verification

### 6.1. Automated tests

- Python:
  - the `"all_exterior"` scene;
  - one pass over the ESM yields the same cell documents as the previous per-cell extraction. The comparison
    runs on several cells, including Seyda Neen;
  - slopes only at the scene edge;
  - fixtures references for `MwRing` and the coordinate back-conversion.
- C++:
  - `MwRing`: needed set, distance ordering, unloading beyond 7x7, cells outside the scene;
  - coordinate back-conversion;
  - loader test on fixtures: load a cell, unload it, resource counters return to zero.

### 6.2. Acceptance run

On the owner's machine with a packaged build:

1. `tools/pipeline.py build --scene vvardenfell` passes. The report contains build time, cache size, and
   the exception list.
2. Fly-through Seyda Neen - Vivec - Red Mountain - Ald'ruhn - Seyda Neen. The agent performs it with the
   `mw.fly` command: the pawn flies through the route points at a constant flight speed. In the log:
   - frames longer than 50 ms: none after the loading screen is dismissed;
   - GPU and game-thread frame times per route segment;
   - meshes and textures in memory at the start and after returning to Seyda Neen. The difference is no
     more than 10%.
3. Frames from above land and above the sea. The edge of the ring is covered by fog.
4. The step 2 frames in Seyda Neen match the previous ones. Acceptable differences: fog and clouds.
5. Python and C++ tests pass.
6. The owner flies around the island personally.

## 7. Risks

- A water zone for the whole island may produce a poor grid or an expensive frame. The probe at the start
  of the step checks this (section 4.4).
- Some of the 1408 models may fail to convert with the Blender plugin. Exceptions are recorded in the scene
  with a reason. If more than 5% of such models appear, work stops for an owner decision.
- 6 ms per frame may not be enough to keep up with the flying pawn. Then the report will state the speed at
  which the ring keeps up. The owner chooses between flight speed and the budget.
- The garbage collector may cause jerks during unloading. The counter of frames longer than 50 ms will show
  this.
- Without collision, ray tracing across cells does not work. It is not needed until step 5.