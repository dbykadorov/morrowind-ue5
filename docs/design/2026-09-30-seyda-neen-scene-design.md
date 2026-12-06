# Seyda Neen Scene in UE5: First-Step Specification

Date: 2026-09-30. Status: stages 1 and 2 are implemented and accepted by the owner on 2026-09-30. The decision
"convert to UE assets rather than load at runtime" (section 2) was revised by
[ADR 0002](../decisions/0002-runtime-loading.md); stages 3 and 4 were moved to the runtime plan
(`ai/plans/00-master.md`, steps 2 and 5).

Sections 2, 6.3, 6.4, and 7 were revised by the runtime step 2 specification: docs/design/2026-10-03-runtime-step2-skeleton-design.md

## 1. Goal and Scope

**The project's end goal** is a full Morrowind client on UE5 with the entire world and gameplay. It sets the direction but is not part of this step.

**The goal of this step** is a single exterior scene, Seyda Neen (cell -2, -9), assembled from the original Data Files without manual actions in the editor and brought to a state where "you can walk through it". The work proceeds in four stages, each ending with a visible result:

1. scene geometry without textures;
2. the same scene with textures;
3. free flight through the scene;
4. walking through the scene with collisions.

This is a personal project. Distributing builds and assets is not planned and is not part of the requirements.

**Out of scope for this step:** NPCs and creatures (the cliff racer stands as a static model), animation, interiors and transitions through doors, light sources from lanterns, sound, interface, dialogues, scripts, saves, swimming, neighboring cells, world streaming, mods and load order of multiple ESMs, smoothing transitions between terrain textures, exact Morrowind movement formulas.

## 2. Accepted Decisions

- **Assets are converted to UE assets, not loaded at runtime.** Reasons: full support for Nanite, Lumen, collisions, and the built-in animation system; faster first result. Runtime loading was considered and deferred.
- **No manual steps.** The entire chain from Data Files to an openable level is launched by a single command and is repeatable. Manual drag-and-drop import and assembling the scene with an actor on `BeginPlay` are cancelled: those are exactly what caused the desynchronization between code and assets.
- **Derived data does not go into git.** Everything obtained from the game files (cache, UE assets, generated level) lives in ignored directories and is recreated by the command. Only code, configuration, and documentation go into git.
- **UE engine 5.8**, working machine - this host.
- **Hooks for future runtime loading are data contracts** (the cell cache and the mesh manifest, section 5), not interfaces in C++. A separate abstraction layer is not being built now.
- **Python tools are kept** as the foundation: reading ESM and BSA, extracting cells, generating terrain, batch NIF conversion via Blender with the `io_scene_mw` addon.

## 3. What Is Removed from Circulation

- The actor `ATES3CellLoader` and the `TES3Runtime` plugin entirely.
- The empty plugins `TES3Importer` and `TES3UI`.
- `tools/tes3tool/convert_nif.py` (the PyFFI route does not work with Morrowind NIF) and the PyFFI dependency.
- `test.py` in the root, debug `*.debug.cell.json` files.
- Documents describing the old scheme: `docs/formats/mesh-cache.md`, `docs/scene-visual-improvements-steps.md`, `ai/plans/30-m1-first-cell.md`. They are replaced by this specification and the plan derived from it.

The current uncommitted state is recorded as an archive in a separate commit before work begins. The commit is made only with the owner's explicit permission.

## 4. Architecture

A pipeline of four stages. Each stage reads only the result of the previous one and the configuration, writes to its own directory, and can be rerun independently.

```
Data Files (runtime/mw)
   |  1. extract   (Python)           -> runtime/cache/cells, land, model and texture lists
   |  2. convert   (Python + Blender) -> runtime/cache/meshes (GLB + material descriptions),
   |                                     runtime/cache/textures
   |  3. import    (Python in the UE editor, headless) -> /Game/TES3Cache + manifest
   |  4. assemble  (Python in the UE editor, headless) -> level /Game/TES3Cache/Maps/SeydaNeen
   v
The level is opened in the editor and launched via Play
```

**Entry point** - a single script `tools/pipeline.py` with stage subcommands and a combined command `build --scene seyda_neen`. It runs stages 3 and 4 via `UnrealEditor-Cmd.exe` executing a Python script. Per the project rule, all entry points are Python only.

**Scene description** - `config/scenes/seyda_neen.json`: scene name, list of cells (currently one: -2, -9), player start point. Extending the scene to neighboring cells is an edit of this file, not of code.

**Directory layout:**

| Directory | Contents | In git |
|---|---|---|
| `tools/tes3tool/` | ESM/BSA reading, extraction, conversion | yes |
| `tools/ue/` | stage 3 and 4 scripts, executed inside the editor | yes |
| `tools/pipeline.py` | orchestrator | yes |
| `config/scenes/` | scene descriptions | yes |
| `unreal/Source/MorrowindUE/` | game module: game mode, flight and walking pawns | yes |
| `runtime/cache/` | cell cache, GLB, textures, manifests, reports | no |
| `unreal/Content/TES3Cache/` | imported assets and the generated level | no (add to `.gitignore`) |

The **UE project** after the rebuild contains a single module `MorrowindUE` and the enabled engine plugins for Python editor scripts. There are no proprietary binary assets in git: the parent materials are also created by the script.

**Rendering** (addition after acceptance of stage 2): the project runs on DX12 with SM6, global illumination and reflections - software Lumen, shadows - virtual shadow maps, static lighting is disabled (`unreal/Config/DefaultEngine.ini`). Nanite is off: for Morrowind meshes with about a hundred triangles it gives nothing and does not accept translucent materials (sail, lantern glass). Hardware Lumen with ray tracing was tested and showed no difference from software on exteriors; it will be needed if meshes are built at runtime without distance fields.

## 5. Data Contracts

### 5.1. Cell Cache, Version 1

File `runtime/cache/cells/<grid_x>_<grid_y>.cell.json`. Differences from version 0:

- `format_version: 1`;
- `grid: {x, y}` is required for exteriors, the file name is built from the coordinates, not from the name;
- each reference has a `record_type` field (STAT, DOOR, CONT, ACTI, LIGH, NPC_, and so on);
- `source_esms` lists only the files actually read (at this step, `Morrowind.esm`);
- the terrain is supplemented with texture indices (16x16 grid) and an "index - texture file" table.

Coordinates and angles in the cache remain in the Morrowind system: game units, Euler angles in degrees. Conversion to the UE system is done only by stage 4.

### 5.2. Coordinate Transformation Contract

Morrowind: right-handed system, X east, Y north, Z up. UE: left-handed system, Z up.

- **Position:** `UE = (X, -Y, Z) * S`, where `S = 1.42875` cm per Morrowind unit (21.333 units per foot, as adopted in OpenMW).
- **Rotation:** the Morrowind rotation matrix `R` is transformed as `M * R * M`, where `M = diag(1, -1, 1)`. The order and sign of Euler angles follow OpenMW behavior and are pinned down by a test.
- **Mesh geometry** obeys the same formula: a vertex in NIF local coordinates after import into UE equals `(x, -y, z) * S`. Scale and axes are baked into the asset at stage 3; the actor in the level carries no correction scale beyond the reference's own scale from the ESM.

The transformation is implemented as a single function in a single module and is used for both objects and terrain. The old loader moved axes without flipping the sign and thereby mirrored the world; the contract rules this out.

### 5.3. Mesh Manifest

File `runtime/cache/manifests/meshes.json`, written by stage 3. For each `model_path` it stores the actual path of the created UE asset, the hash of the source GLB, and the list of material slots. Stage 4 takes paths only from the manifest and never computes them from the model name. This eliminates the cause of today's "cubes": the code looked for assets by guessed names.

### 5.4. Model Material Description

Next to each GLB the converter writes a JSON: for each material slot, the texture file name, the transparency mode (none, cutout, blend), and a two-sidedness flag. Stage 3 builds material instances from it.

## 6. Pipeline Stages

### 6.1. Extract

Reads `Morrowind.esm`, writes the version 1 cell cache and two lists for the scene: unique models and terrain textures. The model texture list appears at stage 2 from the material descriptions. Editor marker models (`EditorMarker*`, `Marker_*`) are not in the list and are not shown in the scene. References without a model (NPCs, light sources without a mesh) remain in the cache but are not used at this step.

### 6.2. Convert

- **Meshes:** NIF is extracted from the BSA and converted to GLB via Blender from `vendor/blender` in background mode. The geometry of the NIF collision node does not enter the visible mesh. Textures are not embedded in the GLB.
- **Textures:** files named in the material descriptions and in the terrain texture table are extracted from the BSA, once per file, into `runtime/cache/textures`. The format for import into UE (original DDS or PNG after re-encoding) is chosen in the plan based on the import check result.
- **Terrain:** for each scene cell, a mesh of 65x65 vertices with vertex colors is built, split into sections by textures (16x16 grid), into `runtime/cache/meshes/terrain`.

The stage skips already converted items if the source has not changed.

### 6.3. Import

Script in the editor, headless:

- imports GLB into `/Game/TES3Cache/Meshes/...` with axes and scale baked per contract 5.2, with collision from the visible geometry;
- imports textures into `/Game/TES3Cache/Textures/`, one asset per file, shared by all models;
- creates three parent materials (opaque, cutout, translucent) and the terrain material, then material instances per the descriptions in 5.4 and assigns them to slots;
- saves all packages and writes the manifest 5.3.

At stage 1, textures and material instances are not created; a single neutral material is assigned to all slots.

### 6.4. Assemble

A headless script in the editor recreates the level on every run:

- one static mesh actor per reference with a model, named from `base_id` and the reference id, in the cell folder;
- the terrain mesh at the cell position;
- lighting: directional light, sky atmosphere, skylight, fog, clouds;
- from stage 2 - a water plane at sea level (Z = 0);
- the player start point from the scene description.

The level is saved and set as the start map for the editor and the game.

## 7. Game Part (C++)

Module `MorrowindUE`, without Blueprint assets:

- **Game mode** selects the default pawn.
- **Flight pawn** (stage 3): free camera without collisions, keyboard and mouse control, speed change with the wheel.
- **Character** (stage 4): capsule, first-person view, walking, running, jumping, collisions with terrain and objects. Capsule dimensions and speeds are approximate, tuned by eye to match the feel of the original.
- **Switching** flight - walking with a single key during play.

## 8. Errors and Reporting

- Each stage exits with a nonzero code if it failed to do its work, and writes a report to `runtime/cache/reports/`: what was processed, what was skipped and why.
- A model that could not be obtained is replaced in the level with a conspicuous bright-colored placeholder and appears in the report. There are no silent substitutions.
- Acceptable skips are defined by an explicit list in the scene description. A skip outside the list is a build error.
- Stage 4 does not run if the manifest does not cover the scene's models, except for acceptable skips.

## 9. Verification

**Automatically (Python, `pytest`):**

- coordinate transformation: position and rotation of control references, including the cliff racer and the ship;
- cell extraction: number of references, grid coordinates, presence of terrain, composition of record types;
- completeness: every scene model is in the manifest or in the list of acceptable skips.

**Automatically (inside the editor):**

- every path from the manifest points to an existing asset;
- the bounding box of the imported asymmetric mesh (the ship) matches the bounding box from the GLB recomputed per contract 5.2;
- the number of actors in the level equals the number of references with models minus markers.

**Owner acceptance by stage:**

| Stage | Criterion |
|---|---|
| 1. Geometry | The level opens in the editor without Play. Terrain, houses, dock, ship, cliff racer are visible. Not a single placeholder outside the acceptable list. The scene is not mirrored and matches the layout of three control views from OpenMW |
| 2. Textures | All models and terrain have textures, foliage and grilles have transparency, water is present. The same three views are comparable with OpenMW |
| 3. Flight | Play, free flyover of the entire cell. Frame rate is measured and recorded in the stage report |
| 4. Walking | Start at the ship, walk to the cliff racer. The character does not fall through the ground and does not pass through walls, climbs the dock and the platform |

Control views are captured in OpenMW from `vendor/OpenMW` on the same Data Files.

## 10. Risks

- **Headless import in UE 5.8.** Managing asset names and structure when importing GLB via script is unverified. Mitigated by a trial at the start of stage 1; manifest 5.3 makes the result independent of the naming scheme.
- **Axes and scale through the Blender - GLB - UE chain.** Each link changes the coordinate system in its own way. Mitigated by the bounding box test from section 9.
- **Material data from Blender.** It is unknown how completely `io_scene_mw` provides texture names and transparency modes without the texture files themselves. Fallback path - place the extracted textures where the addon will find them.
- **DDS import.** Support for compressed DDS when importing into UE 5.8 is unverified; fallback path - re-encoding to PNG.
- **Collision from visible geometry.** Morrowind's steps and narrow passages may be impassable for the UE capsule. If so, stage 4 will add using the collision geometry from the NIF.
- **Blender on this host.** `vendor/blender` was moved by copying and has not been run here.
- **A single cell.** The world ends at the cell boundary. This is a conscious decision; neighboring cells are added by editing the scene description in the next step.

## 11. Preparatory Work (before stage 1)

1. Archive commit of the current state (with the owner's permission).
2. `.gitignore`: add `unreal/Content/TES3Cache/` and the Blender archive in `vendor/`.
3. Bind the project to UE 5.8, enable the editor script plugins, remove the plugins and files taken out of circulation (section 3).
4. New `venv`, `requirements.txt` without PyFFI, `pytest` in the development dependencies.
5. `config/paths.json` points to the data in `runtime/mw`.

## 12. What Comes Next

After acceptance of stage 4, the next step is decided separately: neighboring cells, Balmora as a pipeline check at a new location, or interiors. This is outside the current specification.
