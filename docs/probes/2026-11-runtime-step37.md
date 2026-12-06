# Step 37: Water

Date: 13-15.11.2026. Specification: `docs/design/2026-11-12-runtime-steps36-38-graphics-finish-design.md`, section 5.

Everything new is only in the remaster, behind `mw.gfx.water`. The classic reads the map's water but writes nothing.

## What was done

1. **Transparency and color by depth** (`World/MwWaterLook.*`):
   - Absorption and Scattering of the ocean water body are multiplied by `mw.water.absorption_scale` (default 0.5, owner's choice) and `mw.water.scatter_scale` (1);
   - water near the shore is more transparent, the bottom is visible.
2. **Waves driven by weather wind**:
   - Gerstner amplitude changes from `mw.water.wave_calm` 0.6 (clear) to `mw.water.wave_storm` 1.8 (storm), owner's choice;
   - wind is computed in `MwWeatherEffects` (step 31).
3. **Shore foam** (`World/MwShoreFoam.*`, material `M_MW_ShoreFoam`):
   - the Water plugin's foam is unreachable for us, details in the "Decisions" section;
   - our own foam: isoline of the LAND mesh at water level, stitched into chains with seamless joints;
   - a band 220 cm into the water and 60 cm onto the shore, animated broken-up foam;
   - settings: `mw.water.shore_foam`, `mw.water.foam_breakup` (0.55, owner's choice), `mw.water.foam_sharp`.
4. **Underwater view**:
   - underwater post process fog body `mw.water.under_fog`, default 0.0008, owner's choice;
   - color `mw.water.under_tint_scale`;
   - soft boundary when diving `mw.water.under_blend` 50;
   - screen distortion `M_MW_UnderwaterDistort` (`tools/ue/underwater_distort_material.py`), strength `mw.water.under_distort` 0.006;
   - outside, the distortion hangs on an unbound post process component of the weather actor; in interiors - on underwater volumes (`MwInteriorEnvironment::SetUnderwater`).
5. **Reflections:** were already present before the step (Lumen, `MSM_SingleLayerWater`) in both presets. No changes were needed.

## Checks

- Build, tests 170/0, packaging - successful on the final code.
- Remaster flyover with all the water: worst 2 s.
  - spread across runs 36.3-48.1 fps; norm 25;
  - final: avg 18.6 ms, GPU 14.8 ms, 13 hitches, VRAM 5213 MB.
- Classic with the same channel frame as before the step: difference 0.60 out of 255 per channel. No foam or underwater lines in the log; there is one ocean read line (read only).
- Final frames:
  - Top row: foam in the lagoon, the sea and islands from Vivec's side in the remaster and in the classic.
  - Bottom row: Balmora canal, underwater in the canal (fog 0.0008), water in the Vassamsi Grotto interior.
  - No black or broken frames.
  - Dark gaps are visible on the crests of open-sea waves. They exist in the classic too, i.e. this is a wave artifact of the plugin, not a change from step 37. Left for later.

## Decisions

- **The Water plugin's foam is unreachable for our world.**
  - The water info depth pass only takes meshes with `bUseForWaterInfoTextureDepth`, and only Landscape sets it. Our terrain is runtime meshes.
  - DF-foam requires mesh distance fields, which runtime meshes do not have.
  - The attempt to mark our terrain gave depth but not foam. Patch shelved.
- **The darkness underwater came from our distortion material:** it output the picture into Base Color. A post process material takes its result only from Emissive Color, so the layer wrote black, and the plugin's fog was drawn over black.
  - Fixed by outputting to Emissive, layer before tonemapping (`BL_SceneColorBeforeDOF`).
  - Lesson: for any new post process material, check that the frame with weight 1 contains the scene textures, not just the average color.
- **Underwater snapshot:** needs a `settle=600` frame exposure after the camera move. Auto-exposure does not catch up from a bright sky within 120 frames.

## Not done / open

- Foam around pillars and along quay walls: foam only follows the terrain isoline.
- "Canals have almost no waves": canals are the same ocean at Z=0, waves are shared. In the early frames the canal is nearly flat, there is no separate setting.
- Distortion in a still frame is not confirmed; needs video or an A/B of `mw.water.under_distort 0` against 0.006.
- Project `pytest`: 4 failures in the asset pipeline tests (`test_artifacts`, `test_extract_cell`, `test_pipeline`), unrelated to water.
