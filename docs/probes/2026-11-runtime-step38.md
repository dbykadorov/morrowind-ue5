# Step 38: Grass and Wind

Date: 15-17.11.2026. Specification: `docs/design/2026-11-12-runtime-steps36-38-graphics-finish-design.md`, section 6.

Everything new is only in the remaster. The classic (`--preset classic`) does not read groundcover from `mods.cfg`, does not download plants, and does not blur motion.

## What was done

1. **Wind for trees and shrubs** (`World/MwWind.*`, `tools/ue/sway_material.py`, `tools/ue/wind_collection.py`):
   - parent copies of the plants `M_MW_{Masked,Masked_Pbr,Opaque,Opaque_Pbr}_Sway` with vertex offset; MID is created with `CopyParameterOverrides`, the original's textures are preserved;
   - sway height - from LocalPosition inside the mesh box, the lower 25% are static (trunks do not move);
   - phase - per instance (PerInstanceRandom / object position), not per vertex;
   - wind strength and direction from the weather, smoothing `mw.wind.smooth` 2 s, passed via `MPC_MW_Wind` (3 entries per frame instead of about 6000 MID parameters);
   - `bWorldPositionOffsetWritesVelocity`, so motion blur and TSR do not smear the foliage.
2. **Grass from the Remiros' Groundcover mod** (`World/MwGroundcover.*`, `MwCell.cpp`, `M_MW_Grass_Sway`, `tools/ue/grass_material.py`):
   - `groundcover=` key in `mods.cfg` (as in OpenMW 0.48), `game.py` passes `-MWGroundcover=` with full paths; example in `config/mods.example.cfg`;
   - references from groundcover plugins - a separate instance group per mesh per cell: no collision, no shadows (four flags 0), outside ray tracing, not an occluder;
   - own material: color from the texture (the mod's vertex colors R=G=0 are not used), alpha mask 0.33, normal up, two-sided, wind from MPC;
   - distance fade to the vertex with dither from PerInstanceRandom: from `GrassNear` = 0.4 to `GrassFar` = `mw.grass.distance` (6500 cm);
   - `InstanceEndCullDistance` = GrassFar, component cull distance = GrassFar + cell diagonal 16552;
   - enabled by `mw.gfx.grass`.
3. **Motion blur:** was the default motion blur 0.5. Now `mw.gfx.motion_blur` - 0.25 in the remaster (owner's choice "Weaker"), 0 in the classic.
4. **The VSM "Non-Nanite Marking Job Queue overflow" message** is disabled on screen (`mw.gfx.shadow_overflow_messages` 0). It is produced by 5240 terrain and cell shadow groups, not by grass; the log has a `vsm:` counter instead of it.

## Checks

- Build, tests 178/0, packaging - successful, 0 "Default Material will be used".
- Remaster flyover with grass 6500 and wind: worst 2 s 34.3 fps (norm 28), avg 22.4 ms. Only `GrassNear` was changed after that.
- Quests: 359 completed / 3 not (HR_FindTharen, MV_ParalyzedBarbarian, B7_DrathaHort) - the same list as before. Run with `--mem-limit-mb 8000`: at 4000 the memory watchdog killed parts 01-04 (5.0-5.4 GB).
- Final frames: Ascadian Isles, Grazland, Ashlands with and without grass. Grass is present in the first three; in the Ashlands the mod gives a sparse cover, the difference is small.
- Classic: Grazland frame without grass, wind, and blur.
- The owner watched the game several times (Grazland 12,11, Abecean Coast -5,0 in a storm): "this is already a worthy result".

## Decisions

- **Own procedural grass shelved**: "linear", correlated scatter, the look the owner called "scary". The mod's grass was taken instead.
- **The material texture must be saved to disk.** `T_MW_Grass_Base` lived only in memory after Interchange, and when cooking `M_MW_Grass_Sway` it was replaced by Default Material - the grass was black.
- **ObjectPositionWS on ISM is the component position (the cell), not the instance.** Fading from it killed the cell's grass entirely, in patches while moving. Distance is taken from the vertex, dither from PerInstanceRandom.
- **An empty material slot** in cell groups crashed `mw.coc`: slots without a material are skipped, `MwMakeSwayMaterialFrom` returns null.
- **The mod's grass normals point down** - the material normal is set up.

## Not done / open

- Grass popping at the range edge in motion is visible; the owner accepted it: "we won't get rid of this entirely".
- In off-frames (`mw.gfx.grass 0` via ExecCmds) the log has 48-51 grass group lines from cells loaded before the command; the frame has no grass.
- Grass trampled by the player, and grass in interiors - out of scope for this step.
