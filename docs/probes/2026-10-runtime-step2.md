# Runtime plan step 2: game skeleton report

Date: 2026-10-03. Specification: [2026-10-03-runtime-step2-skeleton-design.md](../design/2026-10-03-runtime-step2-skeleton-design.md).
Branch: `runtime/step2`. Status: implementation and acceptance run completed; step acceptance remains with the owner.

The run was performed in a packaged Win64 Development build: AMD Radeon RX 7600 XT, UE 5.8, DX12 SM6, resolution
1280x720, hardware Lumen. The cache was read from disk from `runtime/cache`. Frames are stored in
`runtime/cache/reports/step2/`, outside git. The stage 2 reference shots are stored in `runtime/cache/reports/stage2_shots/lumen_hw/`.

## Acceptance run

The pipeline cache was already built by the start of the run, so `extract` and `convert` skipped the existing files
(79 models, one landscape GLB, 111 textures). A from-scratch build was not part of this run.

| Command | Result |
|---|---|
| `tools/pipeline.py build` | `extract`, `convert`, `verify` passed; `verify` has 10 tests |
| `scripts/game.py test` | 10 `MorrowindUE` tests, 0 failures |
| `pytest -q` | 140 passed |
| `scripts/game.py package` | exit code 0; no `TES3Cache` in `package.log` |
| `scripts/game.py run "mw.shots quit"` | exit code 0; summary line and eight frames |

## Load summary

```
load summary: cells=1 failed_cells=0 placed=284 dropped=0 meshes=80 failed_meshes=0 textures=111 failed_textures=0 instances=118 neutral_slots=0 skipped:[actor=13 marker=15 no_model=1 skip_list=3 ] game_thread_ms=181.1 wall_ms=503.1
```

- The cell loads in 503 ms wall-clock, of which 181 ms on the game thread (frame budget 6 ms, 50 ms at startup).
- The first log line is timestamped 18:36:07.008, the message `scene seyda_neen ready` appears at 18:36:08.845, that is
  about 1.8 s from the start of the log to the ready scene, and the loading screen is dismissed at that moment. The moment
  of the loading screen dismissal was not measured separately.
- 284 objects placed, as required by stage 2 (the 285 stage 2 actors include the landscape). 0 dropped. Skipped
  by the rules: 13 actors, 15 markers, 1 reference without a model, 3 skip-list entries.

## Seven views and GPU time

GPU time is taken from the `mw.shots` log (lines `shot <view> gpu_ms=`). The `start` view is captured by the pawn camera,
the remaining seven by the stage 2 camera. For each view, the image `step2/<view>.png` was compared by eye with
`stage2_shots/lumen_hw/SeydaNeen_<view>_0.png`.

| View | GPU, ms | Comparison with stage 2 |
|---|---|---|
| strider | 9.71 | matches: geometry, materials, shadows, strider, water at the shore. Difference: different clouds, the wall in shadow is slightly brighter |
| lagoon | 10.79 | matches: houses, foliage, piers, shallows following the landscape shape. Difference: clouds, the pattern of glints on the water |
| over_sw | 11.90 | matches: island shape, foliage, shallows and foam. Difference: water slightly more saturated and darker, the wave pattern differs |
| over_ne | 10.92 | matches: ship, buildings, shadows. Difference: the same as over_sw |
| horizon | 8.06 | matches: ship, horizon line, fog. Difference: clouds and the ripple pattern |
| under | 9.65 | matches: view from under the water, reflection of the shore on the surface, the bottom. Difference: the wave pattern |
| town | 6.98 | matches: buildings, textures, foliage, shadows. Difference: sky slightly darker, shadow contrast slightly higher |
| start | 8.28 | no stage 2 reference |

The discrepancies concern only dynamic elements and the sky: clouds and waves depend on the moment of the frame, not on the cell data.
Geometry, materials, foliage, shadows, shallows and the under-water view match. No per-pixel comparison was performed.

GPU time across all eight views: 6.98-11.90 ms (about 9.5 ms on average). For comparison, the exterior in the P5 probe
of step 1: 8.5-10.4 ms.

## Start view and the player angle rule

The `start` view: the pawn camera on the pier, looking at a closed building door (the door is close, the pier posts,
the stone wall and a tree on the left are visible). Textures and shadows are in place.

The player angle at startup follows the `rot_z - 90` degrees rule (the rule is described in
`docs/formats/pipeline-cache.md`). Whether this rule is correct has not been verified: the `start` view shows the door up close from the pier,
and the owner decides at acceptance whether that is where the player should look. The rule remains unverified.

## Frame rate

The fly-around of the whole cell with `stat fps` (step 2, task 15) was performed by the owner on 2026-10-04: the frame rate
is acceptable, the numbers were not recorded. The numeric evidence is the GPU time of the eight views above.

## Deviations from the specification

| What | As specified | What was done and why |
|---|---|---|
| Mesh without triangles | section 6: kept without collision, with a warning | dropped with a warning, its references count as dropped: an empty mesh has nothing to draw and nothing to collide with, building from an empty description is pointless |
| Water ground | section 5.1: stage 2 behavior | only the landscape is set as water ground via `UMwTerrainGroundComponent`. Marking the whole cell actor would make the depth and foam around objects differ from stage 2 |
| Load completion | `OnCellReady` counter | the loader is polled until idle; cells with an error do not hang the loading screen, and if none is ready, the scene reports the error. Data must not hang the game (section 6) |
| `r.SkinCache.CompileShaders` | not mentioned | enabled in `DefaultEngine.ini`: without it hardware ray tracing does not work (it was present in the probes) |
| Use of parent materials | not mentioned | `M_MW_Opaque`, `M_MW_Masked`, `M_MW_Translucent` and `M_Neutral` have the `InstancedStaticMeshes` flag enabled. Without it the packaged game draws all objects with the default material. The test pins the flag |
| Material instance names | uniqueness not specified | names are unique (`MakeUniqueObjectName`), `FindOrCreate` returns `nullptr` when there is no parent |
| `game.py test` log | not specified | the old `tests.log` is deleted before the run, otherwise the analysis could mistake a previous green result for the current one (decision of tasks 3-4) |
| Data parsing | not explicitly specified | the JSON and GLB parsers do not crash on structurally invalid data (missing members, wrong types), they return an error instead |
| Cell component mobility | `Movable` is possible | components remain `Static`; hardware Lumen lights them, this is visible in the frames |

## Step acceptance (section 7 of the specification)

| Item | Status |
|---|---|
| 1. The game starts directly in Seyda Neen, the loading screen is replaced by the scene | the scene is ready 1.8 s from the start of the log, `failed_*` = 0 in the load summary. The owner did not see the loading screen: the cell load takes about 0.5 s. The screen display was verified only from the log, repeat in step 3 |
| 2. Cell fly-around, frame rate in the report | accepted by the owner on 2026-10-04 (see "Frame rate") |
| 3. The seven views match `lumen_hw` | they match in geometry, materials, foliage, water and the under-water view; differences only in clouds and waves. Accepted by the owner on 2026-10-04 |
| 4. No `tools/ue` and `/Game/TES3Cache`; `pipeline.py build` performs `extract` and `convert` | done; `tools/ue` is neither in git nor on disk, `TES3Cache` count in the packaging log is 0 |
| 5. Python and C++ tests pass | 140 and 10, all green |

On 2026-10-04 the owner accepted the frame match, the fly-around, the flying pawn controls and the start angle `rot_z - 90`
(the `start.png` frame and the game launch).

## What remains open for step 3

- Water zone: currently static, built into the map around Seyda Neen. It needs to move with the player or
  use several zones.
- Collision: triangle cooking runs on the game thread. Moving it to a background thread has not been verified.
- Cell unloading: the cell loader only loads. There is no unloading, nor any ring of cells.
- Rebuilding the water zone after each cell has not been verified: in step 2 there is a single one for the ready scene.

Minor remarks worth taking into account:

- A second run of `mw.shots` will create a second ticker; the frame camera is not destroyed.
- `GetFirstPlayerController` and `GEngine->GetLargeFont` are not checked for `nullptr`.
- The parser tests do not cover GLB negative cases (out of bounds of BIN, stride, truncated data, wrong
  `componentType`) and PNG (zero and oversized dimensions).
- The configuration tests do not check `EditorStartupMap`, the game mode, or the packaging paths.
- The automation tests are not wrapped in `WITH_DEV_AUTOMATION_TESTS` and are intended only for Development builds.
- Data-layer reference shots: the check compares PNGs byte-for-byte, the result depends on the Pillow and zlib versions.
- Unresolved since step 1: ambient and interior light brightness, water in interiors (step 4).
