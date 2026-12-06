# Runtime plan step 9: game without cache (landscape and scene in C++)

Date: 2026-10-10. Status: approved by the owner on 2026-10-10.

Basis: [ADR 0002](../decisions/0002-runtime-loading.md), [step 8 report](../probes/2026-10-runtime-step8.md): the game
already reads cells, textures, and models from `Data Files`; the cache still holds the landscape (GLB and material
descriptions from `tools/tes3tool/terrain.py`) and the scene description with the cell index
(`<cache>/scenes/<name>.json`). The behavioral reference is the Python pipeline (`terrain.py`, `scene.py`,
`pipeline.py`) and the cache.

## 1. Goal and scope

The game starts and runs without the cache folder: the landscape is built in C++ from LAND and LTEX records, the scene
description is read from `config/scenes/<name>.json`, and the cell list and interior index are taken from the ESM.

In scope for the step:

- cell landscape from LAND, like `terrain.build_terrain_primitives`: 65x65 grid, square triangles as in OpenMW
  (`quad_triangles`), vertex normals and colors from LAND, sections by ground textures (slot `land_<texture key>`),
  skirts along sides that have no cell in the scene (`open_sides`, `_add_skirt`);
- landscape slot descriptions, like `terrain_materials`;
- scene description from `config/scenes/<name>.json` (`-MWSceneFile=<path>`, passed by `game.py`): `cells` (a list or
  `all_exterior`), `interiors` (a list or `all`), `player_start`, `skip_models`, `no_collision_models`;
- `all_exterior` and `all` are expanded from the ESM the same way `pipeline.py` does when building the cache; the cell
  index (interior names and island cells) is built from the ESM;
- switches `-MWTerrainSource=cache|data` and `-MWSceneSource=cache|data`; default is `cache` until acceptance,
  `data` afterwards;
- `mw.verify_terrain` (landscape against the GLB cache) and `mw.verify_scene` (scene description and index against the
  cache);
- game start without the cache folder: with `data` sources, a missing cache is not an error.

Not in scope for the step: blending ground textures (smooth transitions, as in the original and OpenMW), distant
landscape, Solstheim and Mournhold, removing the Python pipeline and cache paths from the game (they remain the
reference and the fallback).

## 2. Owner decisions (2026-10-10)

| Question | Decision |
|---|---|
| Scene description | `config/scenes/<name>.json` from the repository; `all_exterior`, `all`, and the index - from the ESM |
| Landscape | As `terrain.py` does now: same geometry, sections by textures, skirts; comparison against the GLB cache |
| Cache after acceptance | Game without cache by default; switches to the cache and `mw.verify_*` remain, cache and Python are the reference |

## 3. Data

### 3.1. Scene

- `FMwSceneDesc` stays as is; the new source fills it from the scene file and from `FMwContent` of step 6.
- The cell list `all_exterior` - the same cells that end up in the cache `cells` (the `pipeline.py` rule);
  `interiors: all` - all ESM interiors. The index's interior file names are only needed for cache paths; with `data`
  the interior is looked up by name.
- `allowed_missing_models`, `allowed_missing_textures`, and `level_name` of the scene file are not needed by the game
  (cache-build rules).

### 3.2. Landscape

- Source - `FMwContent::Lands` and `LandTextures` (the last file in load order wins, as in step 6).
- Result - the same `FMwGlbMesh` and slot descriptions under the same key `terrain/terrain_<x>_<y>.glb`: the mesh,
  material, and collision creation path does not change.
- A cell without LAND landscape has none, as now.

## 4. Architecture

- `Data/MwTerrain` - LAND as `FMwGlbMesh` and slots (no UObject, for worker threads).
- `Data/MwSceneSource` - `FMwSceneDesc` from the scene file and `FMwContent`.
- `UMwWorldSubsystem::LaunchMesh`: the `terrain/...` key with `-MWTerrainSource=data` is built from `FMwContent`.
- `AMwGameMode`: with `-MWSceneSource=data` the scene comes from `MwSceneSource`; the cache is not opened.

## 5. Errors and reporting

- Missing scene file, broken JSON, empty cell list - startup error with a reason, as now.
- Load summary: new counter `terrain_built` (landscapes built from LAND).

## 6. Verification

### 6.1. Automated tests

- Fixtures: LAND and LTEX mini-ESM (already in the step 6 fixtures or to be added), reference - `terrain.py` and
  `scene.py`.
- C++: sections, slots, and descriptions - exact; vertices, normals, UV, colors - within tolerance; scene description
  and index - exact.

### 6.2. Acceptance run

On the owner's machine in a packaged build:

1. `mw.verify_terrain`: every landscape of the `vvardenfell` scene against the GLB cache via `MwCompareMeshes` (step 8
   tolerances), slot descriptions equal. List of discrepancies.
2. `mw.verify_scene`: cells, start, model lists, and index equal to the cache.
3. Game with an empty `-MWCache` (nonexistent folder): start in Seyda Neen, `mw.walk`, `mw.crawl`, `mw.fly` - no worse
   than step 8 (accounting for variance); reference frames do not differ to the eye.
4. Python and C++ tests pass.

## 7. Risks

- The `all_exterior` rule in `pipeline.py` may depend on cache data (cells with LAND, with objects). Mitigation:
  analyze the rule in the first task; `mw.verify_scene` checks the result.
- The landscape is built for each cell at load time (65x65 vertices, skirts): game-thread time does not grow (worker
  thread), but CPU work grows during fly-through. Mitigation: `mw.fly` in acceptance.
- Commands and tests that read the cache directly (reference frames, reports, `mw.verify_*`) must still write reports
  to `<cache>/reports`. Mitigation: the reports folder is created when needed.

## 8. Execution

| Part | Executor |
|---|---|
| Analyzing scene and landscape rules in Python (task 1) | Opus |
| `MwTerrain` modeled on `terrain.py`, fixtures | Muse, verified by Opus with its own runs and `mw.verify_terrain` |
| `MwSceneSource`, startup without cache, switches | Opus |
| `mw.verify_terrain`, `mw.verify_scene` | Opus (small scope, modeled on `mw.verify_meshes`) |
| Acceptance runs | tooling; report - Muse based on facts, verified by Opus |
