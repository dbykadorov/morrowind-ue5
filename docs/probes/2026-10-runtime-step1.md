# Runtime plan step 1: probe results

Date: 2026-10-03. Plan: ai/plans/60-runtime-step1-probes.md.
Decision: [ADR 0002](../decisions/0002-runtime-loading.md). Status: probes done, report awaiting the owner's decision.

All probes were run in a packaged Win64 Development build on a single machine: AMD Radeon RX 7600 XT,
UE 5.8, DX12 SM6, resolution 1280x720. The cache was read from disk out of `runtime/cache`, with the
`-MWCache=` argument. The probe code lives in the `runtime/probes` branch, commits from `e8b7e77` to
`7dacbf6`. It is not merged into `main`. The frames are stored in `runtime/cache/reports/step1/`,
outside git. The reference stage-2 level frames are stored in
`runtime/cache/reports/stage2_shots/lumen_hw/`.

## Summary

| Probe | Answer | Key point |
|---|---|---|
| P1. Mesh from GLB with complex collision | yes | custom GLB parsing; Chaos builds collision from triangles if the mesh is created inside the game world |
| P2. Texture from PNG | yes | custom CPU mipmaps; 111 cell textures come to about 20 MB uncompressed |
| P3. Material instance from an asset parent | yes | cooking the parents is enough; an instance costs about 0.03 ms |
| P4. Water-plugin ocean created at runtime | no, but here is how | the ocean is assembled by the editor in a small map, and the cell is built on top of it at runtime |
| P5. Hardware Lumen on runtime meshes | yes | exterior 8.5-10.4 ms GPU, cave 4.2-6.3 ms; interior ambient is unresolved |
| P6. Cell build time | here is how | cold cell about 0.33-0.38 s, warm about 30 ms with `ISM` |

The runtime frames match the stage-2 level frames in geometry, materials, foliage, shadows, water, and
the underwater view (`p4_mapsea_*` vs `SeydaNeen_*_0`).

## P1. Mesh from GLB with complex collision

- The cache GLB is simple: one node, one mesh, one primitive per section, float, ushort, and uint32 types.
  The custom parser takes about 100 lines; no third-party library is needed.
- Axis conversion: `glTF (x, y, z) -> UE (x, z, y) * 142.875`. Orientation and vertex order come out
  correct; triangles do not need to be flipped.
- `UStaticMesh::BuildFromMeshDescriptions` with fast build works in a packaged game: sections, UVs, and
  vertex colors are all in place.
- Slots must have `FStaticMaterial::UVChannelData.bInitialized = true` set. Otherwise texture streaming
  trips an ensure.
- The `FStaticMaterial` constructor with a third argument (`ImportedSlotName`) exists only in the editor.
- Chaos builds triangle collision at runtime on its own (`RuntimeCookPhysics_Chaos`). The condition: the
  mesh object's outer belongs to the game world, i.e. `NewObject<UStaticMesh>(World)`. For a mesh in a
  transient package, `IsRuntime` in `BodySetup.cpp` is false, and the mesh silently stays without
  collision. `bAllowCPUAccess` and `CTF_UseComplexAsSimple` are also required.
- Measurements on the `ex_de_ship` ship (23 sections, 5908 triangles): GLB parsing 9 ms, build 5 ms,
  collision 15 ms. 25 out of 25 rays hit triangles.

## P2. Texture from PNG

- `FImageUtils::CreateTexture2DFromImage` does not build mipmaps. The working path: `UTexture2D::CreateTransient`,
  a mipmap chain computed on the CPU (2x2 averaging), `NeverStream`, sRGB.
- All 111 cell textures: PNG decoding 120 ms, texture creation with mips 35 ms, about 20 MB of video
  memory uncompressed (RGBA8).
- PNG decoding is the main cost, about 1 ms per 256x256. It does not depend on the engine and goes to a
  background thread.
- Not verified: how the averaged mips of cut-out foliage look at a distance. In the P6 frames there is no
  obvious foliage "melting".

## P3. Material instance from an asset parent

- `UMaterialInstanceDynamic::Create` from `M_MW_Opaque`, `M_MW_Masked`, and `M_MW_Translucent` with the
  `BaseTexture` and `UseVertexColor` parameters gives all three alpha modes. No warnings about missing
  shaders.
- To get the shader variants into the build, cooking the parents themselves is enough
  (`DirectoriesToAlwaysCook`). Instances are not needed at cook time.
- The scheme "one instance per texture + mode + vertex-color combination, shared across all meshes" is
  carried over from stage 2 as is. 118 instances per cell are created in under 5 ms.
- As `.uasset` files in git, step 2 takes over `M_MW_Opaque`, `M_MW_Masked`, `M_MW_Translucent`, and
  `M_Neutral`. What to do with water is decided by P4.

## P4. Water-plugin ocean

An ocean created at runtime does not render in a packaged game:

- The zone, the ocean body, waves, spline, and `OceanExtents` are set, the body is attached to the zone,
  `UpdateAll` runs. `OceanExtents` can only be set via reflection: `SetOceanExtent` exists only in the
  editor.
- The water zone takes its tiles from the body's helper meshes (`WaterInfoMeshComponent`). Only the
  editor's `UpdateWaterBodyRenderData` (`FWaterBodyMeshBuilder`, `WITH_EDITOR`) builds them. I built them
  myself (a square covering the whole zone) and added the material
  `/Water/Materials/WaterInfo/DrawWaterInfo` to cooking. After that, diagnostics showed the water mesh
  enabled, with a scene proxy and 8x8 tiles, no errors in the log, yet still no water in the frame.
  What other state the editor builds was not found.

Another path works: the zone and ocean are assembled by the editor and saved into a map.

- The stage-2 level, cooked whole, renders the sea, waves, shallows, and the underwater view in a packaged
  game (`level_*`).
- The `/Game/Probes/Ocean` map: only the zone, ocean, and seabed, assembled by the stage-2 `spawn_sea`
  commandlet code with `-AllowCommandletRendering`, without a window (`scripts/probes_ocean_map.py` in the
  probe branch). The cell is built on top of it at runtime. The cell landscape gets a
  `UWaterTerrainComponent`, and the zone gets `MarkForRebuild(All)`. The result matches the stage-2 level,
  including shallows shaped by the runtime landscape and the underwater view (`p4_mapsea_*`).

The ocean map contains no game data, so per the ADR 0002 rule it can be stored in git.

Open for step 3: the zone in the map is static, about 290 m around Seyda Neen. Whether a built zone can
move at runtime with the player without losing water, or whether several zones are needed, the probe did
not check.

## P5. Hardware Lumen on runtime meshes

- Enabled with two lines in `DefaultEngine.ini`: `r.RayTracing=True` and `r.Lumen.HardwareRayTracing=True`.
  Without them, software Lumen does not see runtime meshes, because they have no distance fields (ADR 0002).
- Seyda Neen exterior with the ocean: 8.5-10.4 ms GPU across seven views.
- Vassamsi Grotto interior. It was extracted by a one-off script `scripts/probes_interior.py` in the probe
  branch; the models and textures were converted losslessly by the stage-2 functions. The cell has 749
  objects, 37 models, and 6 "blue water ref" light sources with radii 366-1097 cm. GPU time: 4.2-6.3 ms
  with shadows from the sources, 4.2-5.0 ms without them. Light, shadows, and bounced light on the vaults
  are visible (`p5_probe_interior_cd40_*`).
- Unresolved:
  - the cell's ambient (`AMBI`). For Vassamsi Grotto it is (0.067, 0.067, 0.106), fog (0.149, 0.259, 0.267),
    density 1.09. Everything outside the source radii is currently black.
  - converting Morrowind source brightness to UE units: 40 cd was chosen by eye;
  - flicker and pulse (`flicker`, `pulse`);
  - water in the cave. The cell's water level exists (`48`), but that is step 4.

## P6. Cell build time

Cell `-2_-9`: 285 objects, 80 meshes, 41,770 triangles, 111 textures, 118 instances. Positions were taken
from the stage-2 level manifest. Averages over two runs are given; spread is about 3%.

| Phase | Cold cell | Warm (meshes and textures already loaded) |
|---|---|---|
| Manifest read (JSON) | 4 ms | 4 ms |
| Meshes: read / GLB parse / build / collision | 6 / 69 / 31 / 73 ms | 0 |
| Textures (PNG and mips) | 94 ms | 0 |
| Materials without textures | 70 ms | 48 ms |
| Spawn: actor per object / `ISM` per mesh | 21 / 8 ms | 19 / 6 ms |
| **Total: actors / `ISM`** | **375 / 328 ms** | **72 / 27 ms** |

100 vertical rays across the cell hit in 100 out of 100 cases. The Vassamsi Grotto interior (749 objects)
builds in 214 ms cold and 105 ms warm; this is the actor mode.

Conclusions for the loader:

- Background thread takes the read and GLB parsing, PNG decoding and mips, and JSON parsing. That is about
  half of the cold cell.
- The game thread keeps mesh building, texture creation, instances, and components. Collision cooking
  (73 ms) also stays here for now: whether it can be moved to a background thread was not checked.
- An `ISM` per mesh is cheaper than an actor per object, especially on a warm cell.
- On a warm cell, materials are the most expensive: the slot description is re-read for every object. A
  per-mesh description cache removes that.
- For the ring of cells in step 3, a game-thread budget of 5-8 ms per frame is proposed, with the cell
  build split across several frames. The final budget is fixed by the step 2 specification.

## Incidental findings

- A packaged game needs the primary game module: `IMPLEMENT_PRIMARY_GAME_MODULE` in `MorrowindUE.cpp`
  instead of `IMPLEMENT_MODULE`. Without it, the monolithic build fails at link time
  (`GInternalProjectName`). The change must be carried into `main` together with step 2.
- `tools/ue/assemble_level.py` runs `main` when the module is imported. If step 2 reuses its code
  (for example, for the ocean map), the call needs to be wrapped in `if __name__`.
- The stage-2 level references material instances from `TES3Cache/Materials/Instances`. That folder can be
  excluded from cooking only once the stage-2 level is not part of the build.
- The stage-2 seabed (the `M_Seabed` plane at depth 29 m) is invisible without water due to height fog,
  whose density grows exponentially below zero. With water this does not matter.
- In Git Bash, `/Game/...` level paths in arguments get turned into Windows paths, and the game crashes at
  startup. It must be launched with `MSYS_NO_PATHCONV=1`.

## What is proposed for the step 2 specification

1. A C++ cell loader reads the stage-2 cache (cell JSON, GLB, PNG, material descriptions) following the
   P1-P3 scheme: background read and parsing, build on the game thread in parts.
2. The parent materials and the ocean map (zone, ocean, seabed) go into git as `.uasset`. The map is
   assembled by a script in a commandlet.
3. Hardware Lumen is enabled in `DefaultEngine.ini`.
4. Questions for the specification:
   - moving the water zone with the player;
   - collision on a background thread;
   - interior ambient and light brightness (step 4).
