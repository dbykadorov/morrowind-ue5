# Runtime plan step 34: surface height and an upscale trial (M4, M5)

Date: 11.11.2026. Status: Opus draft; the owner on 11.11.2026 said "go" to the proposal to start with M4 and M5.
The decisions below are Opus's decisions; the owner can adjust any of them.

Basis: [materials roadmap](2026-11-08-materials-retro-roadmap.md), rows M4 and M5;
[step 33 report](../probes/2026-11-runtime-step33.md), section "Open questions". Budget unchanged: 30-45 frames per
second on the RX 7600 XT, image quality matters more than smoothness, every improvement is measured separately.

## 1. What already exists

- The remaster draws statics, ground, doors, NPCs, and creatures with the parents `M_MW_Opaque_Pbr` and `M_MW_Masked_Pbr`
  (`tools/ue/pbr_material.py`): BC5 normal from the cache (`<cache>/materials/pb`, PBRify NormalV3), roughness by
  name and brightness rules.
- `game.py materials` bakes the cache at install time; `tools/pbrify_bake.py` runs the ONNX model on CPU.
- `vendor/pbrify/models` contains `1x-PBRify_Height.onnx` (CC0); the 11.11 trial rejected it (decision 2).
- Player mods may provide `<name>_nh.dds` (normal with height in alpha, OpenMW convention); step 33 takes only the
  normal from it.

## 2. Goal and boundaries

Up close, stone, brickwork, and cobblestone show depth in the seams: looking along a wall, the stones protrude rather than being painted.
Plus the upscale decision: whether the remaster set has small textures that a model noticeably improves.

Out of scope: Nanite tessellation (only if parallax does not give depth, as a separate step); NPCs and creatures (skin and
cloth do not need relief); transparent materials, water, sky; classic (unchanged).

## 3. Opus decisions

| # | Question | Decision | Why |
|---|---|---|---|
| 1 | Parallax or tessellation | Parallax (POM) in the remaster material | Cheaper than tessellation on the 7600 XT, does not touch VSM shadows or Nanite; the roadmap puts tessellation after |
| 2 | Height source | Integrating the PBRify normal (cache `pb`) via FFT (textures tile, so the periodic solution is exact), minus a wide blur; the `_nh` mod alpha matters more | The 11.11 trial on 6 textures (`runtime/cache/reports/s34`): the PBRify Height model mirrors brightness (light brick mortar convex, a baked stain on a Hlaalu wall - a bump); height from the normal gives the shape of stones, dark seams and cracks on cobblestone, rock, and chainmail; the normal is already accepted by the owner |
| 3 | Format | BC4 (single channel), not sRGB, full mip chain, `<cache>/materials/ph` | Half a byte per pixel; the cache format and DDS writer already exist from step 33 |
| 4 | Where parallax | Only the stone, brickwork, cobblestone, and ground rule classes (`MwMaterialRules` rule table); height is not loaded for the rest | Height is not needed everywhere (RTX Remix experience); less memory and shader cost |
| 5 | Cost | POM with a step count by angle (8-24) and distance falloff: beyond 15-20 m parallax is off | The main cost is on close full-screen surfaces |
| 6 | Enabling | `mw.gfx.height` (-1 by preset, 0, 1); remaster 1, classic 0; a separate parent `M_MW_Opaque_Pom` for the classes from decision 4 | Like `mw.gfx.materials`: classic pays nothing, A/B via one switch |
| 7 | Upscale (M5) | Trial without embedding: count remaster textures below 512 that are visible; 10-20 of them via Real-ESRGAN (ncnn-vulkan, works on AMD; the binary is downloaded with a declaration); "before / after" frames in game | Intelligent Textures already upscales; embedding only by the owner's decision |

## 4. Portions

1. **M4a. Height into the cache and off-game verification.** `tools/height_bake.py` (integrating the `pb` normal into `ph`) and BC4 writing; reading `_nh`; cache
   test (like `MwNormalCacheTest`). Verification: a height map on 5 textures (Balmora brickwork, cobblestone, rock, wood,
   cloth) - images do not go to the owner, only engineering checks: seams dark, stones light.
2. **M4b. Parallax in the material.** Parent `M_MW_Opaque_Pom`, switch `mw.gfx.height`, distance
   falloff. Engineering check: one wall, low sun, height 0 vs 1, per-frame difference in numbers. Then
   frames to the owner: Balmora wall, cobblestone, rock up close, along a wall.
3. **M4c. Cost.** `mw.gfx_ab mw.gfx.height 0 1` at three locations (city near walls, street, view from a hill); sunset and storm flyovers.
4. **M5. Upscale trial.** Counting, 10-20 textures, "before / after" frames to the owner, owner's decision.
5. **Acceptance.** Report `docs/probes/2026-11-runtime-step34.md`.

## 5. Acceptance criteria

- Classic: frames match step 33 (difference within the noise of weather particles).
- Remaster: parallax visible in close-up frames; no "swimming" textures and tears at UV seams in the frames for the owner.
- Cost of `mw.gfx.height` in the city near walls no more than 1.5 ms GPU; flyovers: worst 2 s not below 30 fps.
- Video memory in the flyover grows by no more than 0.5 GB.
- `game.py materials`: rerunning rebuilds nothing, 0 failures.
- UE tests 0 failures; quests: 359 PASS and the same 3 FAIL.

## 6. Risks

- Height from the normal is noisy on smooth walls (the Hlaalu wall in the trial): parallax strength by class rules, weak
  for smooth classes.
- POM on the ground: the ground blends several textures by weights; if blending breaks parallax, the ground drops out of M4.
- Remaster memory measurements fluctuate (2.3-9 GB since step 33): the video-memory criterion is measured by `vram_used_mb`, not by
  the working set.
