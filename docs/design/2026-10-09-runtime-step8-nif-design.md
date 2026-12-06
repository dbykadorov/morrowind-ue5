# Runtime plan step 8: NIF in C++

Date: 2026-10-09. Status: approved by the owner on 2026-10-09.

Basis: [ADR 0002](../decisions/0002-runtime-loading.md), step 8 in the master plan,
[step 7 report](../probes/2026-10-runtime-step7.md) (textures already come from Data Files). The behavior reference is
the current pipeline: `tools/tes3tool/blender_nif_to_glb.py` on top of the `io_scene_mw` addon
(`vendor/blender/3.6/scripts/addons/io_scene_mw`) and the GLB with `.materials.json` in the cache.

## 1. Goal and scope

The game reads models from `Data Files` (loose files and BSA) without Blender and without the GLB cache: NIF is parsed
in C++ and turned into the same data GLB currently provides (`FMwGlbMesh`: sections per material slot, positions,
normals, UV, vertex colors, indices) and the same slot descriptions (`FMwSlotDesc`). The GLB cache remains the
reference for verification and the rollback path.

In scope for the step (matching what Blender does today):

- parsing Morrowind-version NIF (4.0.0.2): header, blocks by type, references between blocks;
- `NiTriShape` geometry (`NiTriShapeData`) and `NiTriStrips` (`NiTriStripsData`, strips into triangles);
- `NiNode` hierarchy: node transforms are folded into the vertices; the root transform is discarded
  (`discard_root_transforms`); scale 0.01 and axes - same as the GLB cache (`tools/tes3tool/coords.py`);
- discarded: hidden nodes (flag 0x1 on the node or an ancestor), shapes named `tri shadow`, `RootCollisionNode`
  and everything under it, animations;
- skinning (`NiSkinInstance`/`NiSkinData`): the shape is baked into the pose, like `bake_skinning`;
- slot material - like `material_record`: `Base Texture` texture (`NiTexturingProperty`/`NiSourceTexture`),
  transparency mode (`NiAlphaProperty`: blend / test with threshold / opaque), vertex colors
  (`NiVertexColorProperty` and presence of colors), two-sidedness (`NiStencilProperty`); identical descriptions are
  merged into one slot named `mw_<sha1[:12]>`;
- the `-MWMeshSource=cache|data` switch; default `cache` until acceptance, `data` - after;
- `mw.verify_meshes`: verification against the GLB cache.

Not in scope for the step: controllers and animations (rotation, UV, flickering), particle systems, switches
(`NiSwitchNode` - like Blender, the first child; to be clarified in addon task 1), collision from `RootCollisionNode`
(collision is still built from visible geometry), removing Blender from the cache build pipeline (it stays the
reference).

## 2. Owner decisions (2026-10-09)

| Question | Decision |
|---|---|
| NIF scope | Like Blender today: visible statics, strips, skinning baked into the pose, materials by the same rules; animations and particles later |
| Collision | As now - from visible geometry |
| Acceptance | `mw.verify_meshes` against the GLB cache + `mw.shots`, `mw.fly`, `mw.walk`, `mw.crawl`, as in step 7 |
| Switch | `-MWMeshSource=cache|data`, default `data` after acceptance; Blender and the cache are the reference |

## 3. Data

### 3.1. File lookup

The model name comes from the ESM record (`MODL`), as the mesh key today (`BaseMeshKey`); the file is looked up in
`FMwDataFiles` from step 6 under `meshes/` (a loose file takes precedence over archives).

### 3.2. What the loader receives

The mesh task returns the usual `FMwGlbMesh` and `TMap<FName, FMwSlotDesc>`; the UE mesh creation path
(`MwMeshBuilder`), materials, and collision do not change.

### 3.3. Section and vertex order

Blender joins shapes (`join`) and exports glTF: the section and vertex order in GLB may differ from the order in
NIF. Verification therefore does not require matching order: sections are matched by slot name, triangles - as sets
(triangle vertices within tolerance), see 6.2.

## 4. Architecture

- `Data/MwNif` - NIF parsing: blocks of the needed types, the rest skipped by size where it is known; an unknown
  block type without which parsing cannot continue - a model error naming the type.
- `Data/MwNifMesh` - from the parsed NIF to `FMwGlbMesh` and slot descriptions: node traversal, transforms, filtering,
  strips, skinning, materials.
- `UMwWorldSubsystem::LaunchMesh`: with `-MWMeshSource=data` the task reads NIF via `FMwDataFiles` (shared from the
  game instance, like the step 7 textures).

## 5. Errors and reporting

- Missing file, corrupt NIF, unknown required block, model without visible geometry - a mesh error with the name and
  the reason, as today for a corrupt GLB.
- Load summary: the usual `meshes`, `failed_meshes`, and a new `meshes_nif` (built from NIF).

## 6. Verification

### 6.1. Automated tests

- Python writes mini-NIF fixtures (shape, strips, nested nodes with transforms, hidden node, `tri shadow`,
  `RootCollisionNode`, skinning, material properties); the reference is what the current Blender pipeline makes from
  them (GLB and `.materials.json`), saved into the fixtures.
- C++: number of sections, slot names and descriptions - exact; vertices, normals, UV, colors - within tolerance;
  triangles - as sets.

### 6.2. Acceptance run

On the owner's machine in a packaged build:

1. `mw.verify_meshes`: every model of the `vvardenfell` scene cache from `Data Files` against the GLB cache: same slots
   and descriptions, same number of triangles per slot, vertices match within tolerance (position 0.01 cm, normal 0.01,
   UV 1e-4, color 1/255), triangles match as sets. List of discrepancies.
2. Control frames (`mw.shots`) on `data` and `cache`: no visible difference.
3. `mw.fly`: no stuttering, GPU and memory no worse than step 7 (accounting for run-to-run variance).
4. `mw.walk`, `mw.crawl` - as in step 7.
5. Python and C++ tests pass.

## 7. Risks

- The Blender addon does something implicit (normals, vertex splitting by UV, color order, `NiSwitchNode`, LOD).
  Mitigation: in task 1 go through the addon item by item per section 1; discrepancies are found by `mw.verify_meshes`.
- Normals: the glTF export may recompute or split vertices. Mitigation: verification with tolerance and matching
  triangles, not indices.
- Diversity of NIF blocks in the Morrowind data. Mitigation: an inventory of block types across all scene models
  (tool) before writing the parser.

## 8. Execution

| Part | Executor |
|---|---|
| Block-type inventory across scene models, analysis of the addon behavior | Opus (tools) |
| Mini-NIF fixtures and reference via Blender | Muse, checked by Opus |
| `MwNif` (block parsing) per the format description | Muse, checked by Opus |
| `MwNifMesh` (nodes, transforms, strips, skinning, materials) | Opus with Muse by parts |
| Loader path, `-MWMeshSource` | Opus |
| `mw.verify_meshes` | Muse modeled on `mw.verify_textures`, checked by Opus |
| Acceptance runs | tools; report - Muse from the facts, checked by Opus |
