# Runtime plan step 2: skeleton on the cache

Date: 2026-10-03. Status: accepted by the owner; the step is implemented and accepted on 2026-10-04 (report `docs/probes/2026-10-runtime-step2.md`).

Basis: [ADR 0002](../decisions/0002-runtime-loading.md), step 2 in the master plan,
probe results in the [step 1 report](../probes/2026-10-runtime-step1.md). This specification revises
sections 2 (conversion into UE assets), 6.3 (Import), 6.4 (Assemble) and 7 (game part) of the scene
specification [2026-09-30-seyda-neen-scene-design.md](2026-09-30-seyda-neen-scene-design.md). Its stage 3 (flight) is included here.

## 1. Goal and boundaries

The packaged game builds Seyda Neen itself from the pipeline cache. You can fly around the scene on a flight pawn. The scene
looks the same as the stage 2 level. Import through the editor is removed from the project.

Included in the step:

- a C++ cell loader: background reading and parsing of the cache, assembly on the game thread within the frame budget;
- a shared cell model: objects, optional terrain, environment from the starting map. Interiors of step 4
  use the same loader;
- the exterior starting map with environment and water, and parent materials, all in git;
- a flight pawn and a loading screen;
- removal of `tools/ue`, the `import`, `materials`, `assemble` stages, and the generated assets `/Game/TES3Cache`.

Not included in the step (these are the next steps of the master plan):

- the ring of cells around the player, cell unloading, distant fog (step 3);
- interiors, cell lighting, doors, ambient (step 4);
- walking and a character (step 5);
- reading ESM, BSA, DDS and NIF in C++ (steps 6-8);
- locating the cache on other machines: the path is passed as an argument.

## 2. Accepted decisions

Owner decisions of 2026-10-03:

1. The runtime reads the version 2 cell cache (`docs/formats/cell-cache-v2.md`) in Morrowind coordinates. Coordinate
   conversion and reference selection rules are ported from Python to C++ and cross-checked against Python tests. There is no intermediate
   scene task in UE coordinates.
2. Assets that cannot be created at runtime (parent materials, the map with the water zone and ocean,
   ocean material instances) are built once by the current scripts and committed. The scripts are removed
   together with `tools/ue`. Afterwards these assets are edited by hand in the editor.
3. The pipeline puts the scene description into the cache. The game takes the cache path from `-MWCache=`, by default
   `runtime/cache` of the project, and the scene name from `-MWScene=`, by default `seyda_neen`.
4. The starting map contains all exterior environment: lighting, sky, fog, clouds, water, seabed. The runtime
   only adds cells.
5. The loader is asynchronous from day one (option 1 from the discussion): background tasks and assembly in parts
   within the frame budget.

From the step 1 report, the following technical conditions were accepted:

- the mesh is created inside the game world, so Chaos builds collision from triangles;
- the texture is uncompressed RGBA8 with mips computed on the CPU;
- material instances are created as `MID`, one per texture + mode + vertex color combination;
- hardware Lumen is enabled;
- the ocean is built by the editor and stored in the map; the cell terrain becomes its seabed at runtime.

## 3. Data

### 3.1. Scene description in the cache

The file `cache/scenes/<name>.json` is written by the `extract` stage from `config/scenes/<name>.json`. The game reads only this
file and does not depend on the sources folder.

```json
{"format_version": 1, "name": "seyda_neen", "cells": [[-2, -9]],
 "player_start": {"x": -9295.8, "y": -72851.8, "z": 250.0, "rot_z": 300.0},
 "skip_models": ["chimney_smoke02.nif"]}
```

The start point coordinates are in Morrowind units, the angle in degrees. The format description is added to
`docs/formats/pipeline-cache.md`.

### 3.2. What the runtime reads

| Cache file | Read by |
|---|---|
| `scenes/<name>.json` | `MwScene` |
| `cells/<x>_<y>.cell.json` | `MwCellDoc` |
| `meshes/<key>.glb`, `meshes/terrain/terrain_<x>_<y>.glb` | `MwGlb` |
| `meshes/<key>.materials.json` | `MwMaterialDesc` |
| `textures/<key>.png`, `textures/<key>.json` | `MwImage`, `MwMaterialDesc` |

The runtime does not read the manifests (`manifests/`): they described editor assets and are removed together with the stages.

### 3.3. Porting rules from Python

The logic is ported one to one; until step 6 the source of truth is Python:

| Python | C++ | What |
|---|---|---|
| `coords.py` | `MwCoords` | position in cm, rotation (OpenMW axis order), model key to GLB path |
| `placement.py` | `MwCoords` | scale clamp 0.5-2.0; terrain is placed at the cell corner |
| `scene.py` | `MwSceneRules` | skip reason: unknown object, actor, no model, marker, skip list |
| `textures.py` | `MwMaterialDesc` | texture key from the name in the NIF |
| `materials.py` | `MwMaterialDesc` | alpha mode (`opaque`, `mask`, `blend`, the 5% rule for cutout foliage), instance key |

## 4. Architecture

### 4.1. Module and layers

All code is in the `MorrowindUE` module, in three layers. Each layer depends only on the previous ones.

**Data layer.** Pure C++, depends only on `Core` and `Json`. No `UObject`, callable from any thread.

| Unit | What it does |
|---|---|
| `MwCachePaths` | parsing `-MWCache` and `-MWScene`, paths to cache files |
| `MwScene` | reading the scene description |
| `MwCellDoc` | reading the v2 cell cache into reference and terrain structures |
| `MwCoords` | Morrowind to UE conversion: `FTransform` of a reference, terrain placement |
| `MwSceneRules` | reference selection with skip reason |
| `MwGlb` | parsing GLB into CPU arrays: sections with slot names, positions, normals, UV, colors, indices |
| `MwImage` | decoding PNG into BGRA8 and the mip chain |
| `MwMaterialDesc` | model slot descriptions and texture statistics yield instance keys |

**Assembly layer.** Game thread only; creates engine objects from ready data of the data layer.

| Unit | What it does |
|---|---|
| `FMwMeshBuilder` | turns GLB data into a `UStaticMesh` inside the world: fast build, `UVChannelData`, CPU access, `CTF_UseComplexAsSimple` collision |
| `FMwTextureBuilder` | turns an image with mips into a `UTexture2D` (sRGB, no streaming) |
| `FMwMaterialLibrary` | holds the parents and the `MID` cache by instance key |

**World layer.**

| Unit | What it does |
|---|---|
| `UMwWorldSubsystem` | cell queue, background tasks, frame budget, caches of meshes, textures and instances, statistics |
| `AMwCell` | cell actor: an `UInstancedStaticMeshComponent` per mesh, terrain as a separate `UStaticMeshComponent` with `UWaterTerrainComponent` |
| `AMwGameMode` | requests the scene cells, places the pawn at the start point when the scene is ready |
| `AMwFlyPawn` | free camera without collision: keyboard and mouse, speed changes with the wheel |
| `AMwHUD` | loading screen and error text drawn on the HUD canvas, without UMG |
| `mw.shots`, `mw.stats` | console commands: checkpoint views with GPU frame time; loading summary |

### 4.2. Assets in git

| Asset | Origin |
|---|---|
| `/Game/World/Exterior` (map) | built once from stage 2 `spawn_lighting` and `spawn_sea`: sun, skylight, atmosphere, fog, clouds, water zone, ocean, seabed |
| `/Game/World/Materials/M_MW_Opaque`, `M_MW_Masked`, `M_MW_Translucent`, `M_Neutral` | stage 2 parents with parameters `BaseTexture` and `UseVertexColor` |
| `/Game/World/Materials/MI_Ocean`, `MI_Ocean_LOD`, `MI_Ocean_Far`, `M_Seabed` | stage 2 water and seabed materials |

The water zone sits above Seyda Neen, as in stage 2. How the zone follows the player is decided by step 3.

Changes in `unreal/Config`:

- `DefaultEngine.ini`: game and editor starting map `/Game/World/Exterior`, `r.RayTracing=True`,
  `r.Lumen.HardwareRayTracing=True`, default game mode `AMwGameMode`;
- `DefaultGame.ini`: `/Game/World` and `/Water/Materials` always go into cooking. The water information
  material is needed at runtime, and there may be no asset references to it.

`MorrowindUE.cpp` declares the module via `IMPLEMENT_PRIMARY_GAME_MODULE`, otherwise the monolithic build does not
link.

### 4.3. Python after the step

- `pipeline.py build` = `extract` + `convert`; `extract` additionally writes the scene description (section 3.1).
- `pipeline.py verify` checks the cache: scene cells, GLB and the slot description of each scene model, PNG and
  statistics of each texture, the scene description.
- Removed: `tools/ue/`, the `import`, `materials`, `assemble`, `build-editor` stages; the modules `import_job.py`,
  `material_job.py`, `texture_job.py`, `placement.py`, `ue_run.py` and their tests. The rules from `placement.py`
  are ported to C++ (section 3.3); whatever Python still needs afterwards moves into `coords.py`.
- `scripts/game.py` - building the game and running the packaged game with the cache (from `probes_package.py` of the probes branch):
  `package`, `run [--level] [commands]`. The module build for the editor moves here from `pipeline.py`.

## 5. Data flow

### 5.1. Cell loading

1. `UMwWorldSubsystem::RequestCell(x, y)` puts the cell into the queue.
2. A background task (`UE::Tasks`) reads and parses the cell file, applies `MwSceneRules` and `MwCoords`.
   This produces a cell plan: groups of "mesh key + list of `FTransform`", the terrain flag, skip counters by
   reason.
3. For each mesh key that is not in the cache and not currently loading, a background task is queued:
   read the GLB and the slot description. For each new texture: decode the PNG, compute mips, read the
   alpha statistics. A dependency shared by several cells is loaded once.
4. The subsystem ticker on the game thread takes ready results in this order: textures, material
   instances, meshes, then cells whose dependencies are all ready. A cell is assembled in parts: one mesh
   with its `ISM` is one item. Terrain is a separate item.
5. The finished cell broadcasts an event. If it has terrain, that gets `UWaterTerrainComponent`, and the map's water zone gets
   `MarkForRebuild(All)`.

### 5.2. Frame budget

- `mw.Load.BudgetMs` (default 6) - game thread time for assembly in a normal frame;
- `mw.Load.StartupBudgetMs` (default 50) - the same while the loading screen is up;
- the ticker takes items until the budget is spent, but at least one item per frame: an item is indivisible.

According to the probes, a cold Seyda Neen costs about 180 ms of game thread time, which is 4-5 loading screen frames.

### 5.3. Game start

1. `AMwGameMode` reads the scene description, requests its cells, and shows the loading screen.
2. When all scene cells are ready, the screen is dismissed and `AMwFlyPawn` is placed at the start point with its angle.
3. Where the player looks at zero angle `rot_z` is determined in this step: this is an item of the "Deferred" section
   of the master plan. The result is checked with the `strider` view and recorded in `docs/formats/pipeline-cache.md`.

### 5.4. Lifetime

Meshes, textures and instances live until the game exits. Unloading and reference counters are added by step 3. Collision
is built together with the mesh on the game thread. Moving it to the background is a step 3 question: mesh build is already a separate
queue item.

## 6. Errors and reporting

The game does not crash because of data: a bad reference is dropped from the scene, the reason is written to the log (`LogMw`).

| Case | Behavior |
|---|---|
| no cache or scene description | the loading screen shows the error text with the path, the same text in the log; the world is not built |
| cell file not found or not parseable | the cell is skipped with an error in the log, the rest are built |
| no model GLB or the GLB does not parse | references to the model are dropped; one log entry per model |
| no texture, its statistics, or the slot description | the slot gets `M_Neutral`, as in stage 2 |
| a mesh has no triangles | mesh without collision, warning |

When the scene is ready, a summary line is written to the log: cells, references, meshes, textures, instances, dropped
references by reason, background and game thread time. The `mw.stats` command prints it at any moment.

## 7. Verification

**Python.**

- The `extract` and `convert` tests remain. Tests for the scene description in the cache are added. Tests of the removed stages
  are deleted.
- The reference generator (`tests/runtime_fixtures.py`) writes `tests/fixtures/runtime/*.json` from `coords.py`,
  `scene.py`, `textures.py` and `materials.py` on synthetic inputs. The synthetic GLB for `MwGlb` is written
  by `glb_write.py`. The references contain no game data. The test checks that the references in git match what
  Python currently produces.

**C++.**

- The UE automation tests `MorrowindUE.Data.*` cross-check the data layer against the references: coordinate and
  rotation conversion, reference selection, texture keys, alpha modes, GLB parsing, PNG mips.
- Run: `UnrealEditor-Cmd <uproject> -ExecCmds="Automation RunTests MorrowindUE.Data; Quit" -nullrhi -unattended`
  from `scripts/game.py test`.

**World.**

- `scripts/game.py run mw.shots` packages the game and runs it. `mw.shots` captures the seven stage 2 views into
  `runtime/cache/reports/step2/` with the GPU frame time of each view.

**Owner acceptance on the packaged build:**

1. the game starts directly in Seyda Neen, the loading screen is replaced by the scene;
2. free flight around the whole cell, frame rate recorded in the step report;
3. the seven `mw.shots` views match `stage2_shots/lumen_hw`: geometry, materials, foliage, water, view from under
   the water;
4. the repository has no `tools/ue`, the project has no `/Game/TES3Cache`, `pipeline.py build` performs `extract` and
   `convert`;
5. the Python and C++ tests pass.

## 8. Risks

- **Stage 2 script assets reference `/Game/TES3Cache`.** The map and materials are moved to
  `/Game/World` before the folder is deleted. Check: `/Game/World` has no references to `/Game/TES3Cache`.
- **The under-water view and shallows require the water zone to see the terrain.** Probe P4 confirmed this for
  one cell and one `MarkForRebuild`. If rebuilding the zone after every cell turns out to be expensive, in
  step 2 the zone is rebuilt once, when the scene is ready.
- **Divergence between C++ and Python in rotation conversion.** Rotation is the most fragile spot: the OpenMW
  axis order, Y axis reflection. The references cover rotations along each axis and their combinations.
- **The loading screen drawn on the HUD canvas without UMG** may turn out to be inconvenient. Then UMG is added by a separate
  decision; this does not affect the loader.