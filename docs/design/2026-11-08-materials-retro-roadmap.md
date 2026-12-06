# Remaster materials: step 33 retrospective and new plan (08.11.2026)

Basis: the owner's request of 08.11.2026 after the step 33 trial ("variant 4"): a retrospective, research, and a new plan
for materials with a large payoff. Step specification: [2026-11-08-runtime-step33-materials-design.md](2026-11-08-runtime-step33-materials-design.md).
Branch `runtime/step33`, frames in `runtime/cache/reports/s33/`.

## 1. The result in one line

Normals in the game never worked once: our meshes are built without tangents, so the normal map is zeroed out in
the shader. All frames of the trial showed only changes in gloss and roughness. The normal-construction methods in the game
are unverified; outside the game DeepBump gave strong relief, the brightness-based method is weak.

## 2. What was done

| What | Result |
|---|---|
| Step 33 specification and plan | `4c45f55`, `8010152` |
| Parents `M_MW_Opaque_Pbr`, `M_MW_Masked_Pbr` (`tools/ue/pbr_material.py`) | working, compile; the Y normal is flipped for UE |
| `Data/MwNormalMap` and `Data/MwMaterialRules` (Strata, 9 min 45 s, accepted without edits) | tests 141/0; the builder is correct, but the method is weak (section 4) |
| Wiring: `mw.gfx.materials`, `-MWMaterials=`, `mw.gfx.normal_gain`, normal in the texture load task, counters `normals`, `normal_mb`, `pbr` | working: 219 maps, 233 instances in Seyda Neen |
| Source for the external model: the game writes texture colors to `<cache>/materials/src` and takes the normal from `<cache>/materials/db` | working |
| `tools/deepbump_bake.py` + `vendor/deepbump` (own venv, onnxruntime on CPU) | 364 textures in 308 s, 0 failures |

## 3. What worked and what did not

**Worked:**
- The framework: preset switch, PBR parents, name-based rules, the "game -> external model -> game" pipeline.
  All of this will be useful once tangents work.
- A quick out-of-game check (relighting a texture with low light in Python) shows within minutes what the
  method is capable of. It should have been done first.
- The pure C++ Strata with tests came out without edits.

**Did not work:**
- The "wow" at the gate: the owner saw no difference at strength 1-3, at strength 8, or with DeepBump.
- The Balmora cobblestone with materials became flatter and murkier. The cause is the new gloss (specular 0.35) and roughness from
  brightness, not the normals.

**Why, in order of importance:**
1. **No tangents** (`Build/MwMeshBuilder.cpp`): `BuildFromMeshDescriptions` with `bFastBuild = true` copies
   tangents from the mesh description as-is, and we do not set them, so they are zero (engine, `StaticMesh.cpp`: `TangentX =
   VertexInstanceTangents[...]`). With a zero X and Y basis, normal maps multiply by zero. Skeletal meshes build
   tangents themselves, but no NPC was hooked up in the trial.
2. **Process mistake:** no test checked that the normal reaches the frame. The "frames to the owner" gate came before
   the simple engineering check "one tile with an explicit normal map under low sun". Three rounds of screenshots and strength
   picking went into an effect that did not exist.
3. **The remaster's light is flat, like in OpenMW:** the sun is `pi` lux (`World/MwSky.cpp`, ApplyLights) under the rule "the
   sun rotated toward the surface equals the ambient light of the same color", plus sky light and the step 32 haze. Even with working
   normals the relief will be weaker than in a modern game. The check with `mw.sky.sun_scale 4` made the frame brighter, but
   the normals did not work yet (item 1), so the light's contribution is not measured yet.
4. **The brightness-based method is weak on its own:** out of game, on the rock and the wall the relief is barely visible; in Morrowind
   and Intelligent Textures textures the light and shadows are already painted in. DeepBump out of game gives large stone forms and seams.
5. **Mixing two changes in one frame:** gloss and normals were enabled together, so the difference could not be
   attributed to either one.

**Cost:** normals without compression (4 bytes per pixel) are 839 MB of video memory for 219 textures; BC5 would give about 210 MB. The GPU
cost was not measured.

## 4. Research: what delivers a payoff

| Tool | What it gives | License | For us |
|---|---|---|---|
| [DeepBump](https://www.github.com/HugoTini/DeepBump) | normals and height from a single texture, ONNX, 256 tiles | GPL-3 | verified out of game: strong relief, 0.85 s per texture on CPU; GPL - only as a separate program at install time |
| [PBRify_Remix](https://gh.hhj520.top/Kim2091/PBRify_Remix) | normals, roughness, height from old-game textures (RTX Remix community) | CC0 | main candidate: same task, free license, ONNX available ([rebuild](https://huggingface.co/fernandotonon/QtMeshEditor-models)) |
| [PBRFusion](https://huggingface.co/NightRaven109/PBRFusion) / [PBRFusion 4](https://huggingface.co/9I11/PBRFusion4) | 4x upscale and maps; diffusion-based, heavy | 3 - not found, 4 - Apache 2.0 (normals and depth only) | later, if PBRify is not enough |
| [RTX Remix tools](https://docs.omniverse.nvidia.com/kit/docs/rtx_remix/1.2.4/docs/howto/learning-aitexturetools.html) | albedo, normal, roughness, 4x upscale | NVIDIA, tied to Remix | as a sample of the approach; the [Painkiller RTX](https://developer.nvidia.com/blog/how-painkiller-rtx-uses-generative-ai-to-modernize-game-assets-at-scale) experience: the model's roughness is wrong, metal requires manual work, height is not needed everywhere |
| Mods with ready normals and parallax for OpenMW: [Imperial Towns](https://modding-openmw.com/mods/imperial-towns-normal-mapped-for-openmw), [Hlaalu](https://modding-openmw.com/lists/one-day-morrowind-modernization-architecture/8/), [Glow in the Dahrk PBR](https://modding-openmw.com/mods/glow-in-the-dahrk-normal-specular-pbr-maps) | manual `_n`, `_nh`, `_spec` ([OpenMW convention](https://openmw-vr.readthedocs.io/en/latest/reference/modding/texture-modding/convert-bump-mapped-mods.html)) | mods, installed by the player | cheap: read `_n`/`_nh` next to the texture (already in the step 33 specification) |
| [Nanite tessellation with a height map](https://forums.unrealengine.com/t/community-tutorial-new-in-unreal-5-3-tessellation-displacement-in-nanite-meshes-tutorial/1291403) | real volume for stone and cobblestone | engine | expensive and experimental ([cost](https://forums.unrealengine.com/t/nanite-tessellation-performance-considerations/2688900), VSM shadows); after normals, targeted |
| Parallax (POM) in the material | seam depth without geometry | own shader | cheaper than tessellation on walls and cobblestone; by height model |

Research conclusion: the payoff comes from (1) a working normal from a trained model, (2) roughness from the same model instead of
brightness-based rules, (3) light with strong direct sun, (4) height - targeted. Upscaling is secondary: Intelligent Textures
is already upscaled.

## 5. New materials plan

Every step - with a gate. Before frames to the owner - an engineering check (section 6).

| # | Step | Payoff | Cost | Gate |
|---|---|---|---|---|
| M0 | **Mesh tangents**: UV-based basis for statics and terrain (`MwMeshBuilder`), test "the normal reaches the frame"; repeat of the step 33 trial A/B (DeepBump and brightness), classic gloss, only the normal changes | verifies everything done so far; without it the rest is pointless | 1 portion | engineering check + frames to the owner |
| M1 | **Model for maps**: PBRify_Remix (CC0) vs DeepBump on the same frames; roughness from the model; pick one | relief and varied gloss without manual work | 1 portion | frames to the owner |
| M2 | **Remaster lighting**: measure direct and diffuse light on a surface; stronger sun, less sky light, exposure and color adjustments from step 32 | scene contrast and relief visibility; touches the accepted step 32 look | 1-2 portions | frames to the owner (wow) |
| M3 | **Production**: BC5 and BC4, on-disk cache, `game.py materials` (baking at install, GPU via DirectML), `_n`/`_nh` mods, NPCs and creatures, masked materials | 4x less memory, all surfaces | 2 portions | acceptance by cost and memory |
| M4 | **Height**: parallax on walls and cobblestone or Nanite tessellation on large architecture, decided by measurement on the 7600 XT | depth up close | 1-2 portions, optional | frames and cost |
| M5 | Upscale with a model where mods did not provide large textures | sharpness of rare textures | per M3 results | owner's decision |

The order M0 -> M1 -> M2 can be swapped to M0 -> M2 -> M1 if after M0 the relief is only visible in the sun.

## 6. What we change in the process

- Before frames to the owner - an engineering check of the effect: one surface, an explicit test map (e.g., stripes),
  low sun, the frame difference in numbers. No difference - we hunt for the cause and do not show the owner.
- One change - one A/B. Gloss, roughness, normals, and light - as separate switches and separate frames.
- The method is first verified out of game (minutes), then in game.
- A test on the data path: a unit test that the built mesh has non-zero tangents consistent with the UVs.

## 7. Open questions for the owner

1. Start with M0 (tangents and repeating the trial)?
2. The step 33 code is on a branch: keep the branch until M0 or merge it now with `mw.gfx.materials` disabled in the remaster?
3. DeepBump under GPL-3: if it beats PBRify_Remix, is it acceptable as a separate program at install time?
