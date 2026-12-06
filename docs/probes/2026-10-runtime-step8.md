# Runtime plan step 8: report

Date: 2026-10-10. Status: accepted by the owner on 2026-10-10. Specification: [2026-10-09-runtime-step8-nif-design.md](../design/2026-10-09-runtime-step8-nif-design.md).

The game reads models from Data Files (loose files and BSA) without Blender and without the GLB cache: NIF is parsed in C++ and turned into the same data the GLB cache provides. Switch -MWMeshSource=cache|data, default cache until acceptance. mw.verify_meshes compares meshes from NIF against the GLB cache.

## NIF verification (mw.verify_nif)

mw.verify_nif (C++ reading vs the es3 library of the Blender add-on, tools/tes3tool/nif_reference.py): files=3672 blocks=88351 failed=0 differ=0.

Block inventory: 3672 NIF in the cache, 37 block types; the data contains no NiTriStrips, NiStencilProperty, NiSwitchNode, NiLODNode.

## Mesh comparison (mw.verify_meshes)

mw.verify_meshes (mesh from NIF in Data Files vs GLB cache; GLB terrain excluded - the 1292 files created by terrain.py remain in the cache): meshes=3672 differ=90 missing=0 failed=0 bad_cache=0 max_pos_cm=0.0089 max_normal=0.0099 max_uv=0.00000 max_color=0.0000.

Material slots and descriptions are equal for all 3672. Ignoring normals (normal_tol=3): differ=1 (w/w_longbow_bonemold.nif: 424 triangles in GLB, 416 from NIF in one slot).

90: only normals differ. Cause: Blender merges NIF vertices closer than 0.1 NIF units; where merged vertices had different normals, Blender gives the corners a single normal, while the C++ mesh keeps the normal of each NIF vertex (closer to the original data). This Blender behavior is not replicated.

Blender behaviors replicated: remove doubles (float32 rounding, -0 equals 0), Mesh.validate (degenerate faces removed, then Blender normals), copies for duplicate faces, vertex colors sRGB byte -> linear, color layer and auto smooth taken from the first shape by name, UV (0,1) for a shape without UV.

Time to build all 3672 meshes from NIF: 2.5-2.7 s total.

## Reference frames (mw.shots)

mw.shots cache vs NIF, 10 views: mean absolute deviation 0.19-1.27 out of 255, pixels with deviation greater than 16: 0.00-1.13%. Directories runtime/cache/reports/shots_s8_cache, shots_s8_nif. Indistinguishable to the eye (town and horizon compared side by side).

## mw.fly

mw.fly whole route, 5 pairs (NIF / cache), stutters: 1/0, 1/6, 35/14, 4/0, 0/3. In pair 3 both were slow (GPU mean 12.4-14.0 ms NIF, 12.2-13.6 cache; in the other pairs 7.0-9.2 NIF, 6.9-13.4 cache): machine load, not the mesh source. mem_peak_mb: NIF 1816-1832, cache 1778-1841. failed_meshes=0, meshes_nif=1513 per flight (the rest is terrain from the cache).

## Game on data-meshes

mw.walk --data-meshes: passed. Loading meshes=306 failed_meshes=0 meshes_nif=281 (25 terrain meshes from the cache).

mw.crawl --data-meshes: cells=1134 failed=2 (ken's test hole, Magas Volar - the same as in steps 5-7) median_ms=243 max_ms=547 (step 7: 210 / 450).

## Tests

pytest 227 passed. UE tests MorrowindUE: 36 tests, 0 failed.

Found during the step: UBT does not pick up new source files until Build.cs is touched (a new test silently does not run).

## Step acceptance (specification section 6.2)

| Item | Status |
|---|---|
| 1. mw.verify_meshes: slots and descriptions equal, triangle count matches, vertices match within tolerance (position 0.01 cm, normal 0.01, UV 1e-4, color 1/255), triangles match as sets | done with a caveat: slots and descriptions matched for all 3672; 90 meshes differ only in normals (Blender gives one normal to welded vertices, the mesh from NIF keeps the originals); w_longbow_bonemold has 416 triangles vs 424 in one slot, cause not investigated |
| 2. Step 8 reference frames on data and cache: indistinguishable to the eye | done |
| 3. mw.fly: stutters, GPU and memory no worse than step 7 (accounting for run-to-run spread) | done with a caveat: stutters per NIF/cache pair 1/0, 1/6, 35/14, 4/0, 0/3; in pair 3 both paths were slow; memory in the same range |
| 4. mw.walk, mw.crawl - same as in step 7 | done; interior loading slower: median 243 ms vs 210, max 547 vs 450 |
| 5. Python and C++ tests pass | done |

## What remains open

- `-MWMeshSource` default `data` after acceptance (`-MWMeshSource=cache`, `game.py run --cache-meshes` - GLB cache).
- The 90 meshes with different normals and w_longbow_bonemold accepted by the owner as-is (2026-10-10).
- Terrain meshes with their material descriptions and the scene index still come from the cache.
- Animations, particles, and collision from RootCollisionNode - out of scope for this step.
- Blender remains the reference.