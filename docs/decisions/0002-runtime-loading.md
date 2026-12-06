# ADR 0002: The world is built at runtime, not imported through the editor

Date: 2026-09-30. Status: approved by the owner.

## Context

- The Seyda Neen scene specification (`docs/design/2026-09-30-seyda-neen-scene-design.md`, section 2)
  decided to convert the game's assets into UE assets through the editor and deferred runtime loading.
  Stages 1 and 2 were done this way and accepted by the owner on 2026-09-30.
- The owner's goals in priority order: the whole world; the editor does not participate in the build; mods and ESP without
  rebuilding; running on other machines; the ability to rely on OpenMW and rethink
  its decisions.
- `Morrowind.esm` contains 1404 exterior cells (143 thousand objects) and 1134 interior
  cells (173 thousand objects). Importing through the editor turns every cell into assets and a level:
  the editor stays in the chain, building the whole world takes hours, and a mod requires a rebuild.
- What is lost without the editor (probe of 2026-09-30, frames in `runtime/cache/reports/stage2_shots/`):
  - Nanite: it gives nothing to Morrowind meshes with 70–90 triangles;
  - distance fields: a mesh from `UStaticMesh::BuildFromMeshDescriptions` gets data for
    ray tracing, but no distance fields, so software Lumen does not see it, while
    hardware Lumen does. On the Seyda Neen exterior, hardware and software Lumen are visually
    indistinguishable.

## Decision

- The game builds the world at runtime: meshes, textures, material instances, landscape, objects,
  light, water.
- A two-stage path. First, the runtime reads the pipeline cache (`docs/formats/cell-cache-v2.md`,
  `docs/formats/pipeline-cache.md`): GLB, PNG, cell JSON. Then the sources are replaced one by one
  with reading the originals in C++: ESM and BSA, DDS, NIF. After each replacement
  the Python pipeline remains the reference for tests.
- Importing through the editor (`tools/ue`, the `import`, `materials`, `assemble` stages) is removed
  once the runtime shows Seyda Neen matching the current level by the control frames.
- On the runtime path, Lumen is hardware.
- Parent materials (opaque, masked, translucent, landscape, water) are stored
  in git as `.uasset` assets: a material cannot be built at runtime. The rule "no
  binary assets in git" is replaced by the rule "no assets derived from the game's data in git".
- OpenMW is the reference for behavior and a source of knowledge about the formats. Its code is not ported into the project.
- Scope: Vvardenfell from `Morrowind.esm`. Tribunal, Bloodmoon, and the load order of several
  ESMs (ADR 0001) come later.

## Consequences

- The work steps, their order, and their criteria are recorded in `ai/plans/00-master.md`.
- The scene specification's decision about converting to UE assets has been revised. Its stages 3 (flying)
  and 4 (walking) move into steps 2 and 5 of the plan.
- Each step is accepted on a packed build of the game, not only in the editor: some engine
  code behaves differently without the editor (for example, only fast mesh building is available).
- A cell is built on every entry into it; the cell build time and the speed of building
  collisions at runtime are the subject of the first step's probes.
- Until NIF is replaced in C++, Python and Blender are still needed to build the cache; after that
  the client needs only the Data Files.
