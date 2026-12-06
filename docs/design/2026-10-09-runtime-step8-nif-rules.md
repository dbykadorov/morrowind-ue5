# Step 8: NIF rules per the Blender pipeline (task 1)

Date: 2026-10-09. Sources: `vendor/blender/3.6/scripts/addons/io_scene_mw/nif_import.py` (import with
`ignore_collision_nodes`, `ignore_animations`, `discard_root_transforms`, `scale_correction=0.01`),
`tools/tes3tool/blender_nif_to_glb.py`, block inventory across 3672 NIF from the cache (all read by the `es3`
library).

## Blocks present in the data

Present (file counts): NiTriShape/NiTriShapeData (all), NiNode 3543, NiTexturingProperty/NiSourceTexture (all),
NiMaterialProperty, RootCollisionNode 2246, NiAlphaProperty 439, NiStringExtraData 417, NiZBufferProperty 137,
NiVertexColorProperty 131, particles (NiBSParticleNode, NiRotatingParticles, etc.) 126, NiKeyframeController 86,
NiBSAnimationNode 82, NiSkinInstance/NiSkinData 55, NiTextKeyExtraData 47, NiTextureEffect 23, NiUVController 17,
NiGeomMorpherController 8, AvoidNode 6, NiAlphaController 2, NiVisController 1.
Absent: NiTriStrips, NiStencilProperty, NiSwitchNode, NiLODNode - strips and two-sidedness are not needed in this step
(in the cache `two_sided` is false everywhere, `alpha: test` never occurs).

## Traversal

- The root transform (if the root is an NiNode) is replaced by identity. All positions and translations are multiplied
  by 0.01.
- Traversal from the root: NiNode, NiBSAnimationNode, NiLODNode, NiSwitchNode, NiCollisionSwitch - a node, ALL children
  are traversed; NiTriShape - a shape. Any other type (RootCollisionNode, NiBSParticleNode, AvoidNode, NiTextureEffect,
  NiRotatingParticles, ...) is not handled, its subtree is discarded entirely.
- A shape is discarded if it or any ancestor has flag 0x1, and shapes whose name starts with `tri shadow`
  (case-insensitive).
- The shape's world matrix is the product of the node matrices (translation, 3x3 rotation, uniform scale); vertices and
  normals are transformed to world space (normals - by rotation, then normalized). Skinning: the shape in the bind
  pose (frame 0) - to be confirmed by verification (55 files).

## Shape geometry

- NIF normals are normalized; without normals Blender computes its own (verification will show whether such cases
  exist).
- UV: the first set (GLB provides TEXCOORD_0 unchanged).
- Vertex colors - from NiTriShapeData; in GLB they go through the glTF export (possibly an sRGB-to-linear conversion -
  to be confirmed by verification).
- Vertex order and duplication do not matter: verification is by triangles.

## Slot material (material_record)

Shape properties - its own and inherited from ancestors (nearest wins, `merge_properties`).

- Not a single property - a textureless slot: `{texture "", alpha opaque, alpha_threshold null, vertex_colors false,
  two_sided false}`.
- `texture`: the `base_texture` file from NiTexturingProperty, path in lowercase, without the `data files/` and
  `textures/` prefixes, then `textures/` + path with the original extension (`textures/tx_sand_02.tga`); if absent - "".
- `alpha`: `blend` if NiAlphaProperty has the blending flag (bit 0x1); otherwise `test` if the test flag is set
  (bit 0x200), with threshold `round(test_ref / 255, 4)`; otherwise `opaque`.
- `vertex_colors`: true if the shape has vertex colors (and has at least one property).
- `two_sided`: false.
- Slot name - `mw_` + the first 12 hex chars of SHA1 of `json.dumps(record, sort_keys=True)` (Python format: `", "`,
  `": "`, `null`, `true`/`false`, threshold as a Python float).
