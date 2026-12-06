# Step 33, M1: model for normal and roughness maps (10.11.2026)

Decisions - Opus (owner on 10.11: "go, M1. first we figure everything out, then we'll deal with the licensing question"). Basis: the
roadmap `2026-11-08-materials-retro-roadmap.md`, section 5; M3 (`2026-11-09-runtime-step33-m3-design.md`) delivered the BC5 cache,
baking, and normals on people.

## Why

Normals from brightness are almost flat: on characters the average per-frame difference is 1-2 out of 255. M1 picks a trained model that
gives visible relief, and finds out whether roughness from the model is needed. The DeepBump licensing question (GPL-3) is settled after
the comparison, only if it wins.

## Candidates

| Model | License | What it gives | How we run it |
|---|---|---|---|
| DeepBump | GPL-3 | normal | `tools/deepbump_bake.py`, separate program, `<cache>/materials/db` |
| PBRify_Remix (Kim2091, SPAN, ONNX from fernandotonon/QtMeshEditor-models) | CC0 | normal, roughness, height | `tools/pbrify_bake.py`, `<cache>/materials/pb` |

Both via onnxruntime on CPU in the venv `vendor/deepbump/venv`; the PBRify models live in `vendor/pbrify/models` (not in git, unlike
`vendor/deepbump`).

## Investigated outside the game (10.11)

- PBRify returns the normal in the DirectX convention: the green channel across all 6 probes correlates negatively with DeepBump (-0.11..-0.73).
  The tool flips it to OpenGL, the way the material reads it.
- On mod textures (1024 instead of Morrowind's 256) PBRify at full size sees only fine detail. A second pass at
  1/4 size gives the shape of bricks and stones; the tool combines the slopes of the two passes (weights 1.5 and 2.0), and wraps
  the edges (textures tile).
- Map frames (brickwork, cobblestone, carving, cloth, armor): PBRify has crisp seams and separate stones, DeepBump has large blobs and
  invented shapes. PBRify speed: 6 textures in 7 s.
- PBRify roughness almost mirrors color brightness (correlation 0.92 across 80 textures) and does not distinguish classes: averages
  of 0.44 for metal, 0.53 for stone, 0.45 for cloth. A separate roughness map is not needed; the model only implies a sign: light
  is rougher, dark is smoother, which is the opposite of our rule. The remaster currently keeps classic roughness
  (`bMaterialShading` is off "until M1").

## Portions

| # | What | Acceptance |
|---|---|---|
| M1a | `mw.gfx.normal_source` / `-MWNormalSource=`: 0 brightness, 1 DeepBump (`db`, preset), 2 PBRify (`pb`); cache fingerprint version 4 for PBRify (executor) | ue 0 failures; changing the source rebuilds the cache |
| M1b | baking the whole set with both models; frames from three sources: street by day and under low sun, interior, characters up close | frames to the owner; numbers: baking time, size, video memory |
| M1c | roughness: the model-sign rule vs classic on frames with the chosen normal | frames to the owner |

After the choice - a source preset, baking in `game.py materials`, and the licensing decision if DeepBump wins.

## Outcome (10.11)

- M1b, frames from three sources (Balmora, sun from the side): average difference from brightness is 1.1-2.5 for DeepBump and 1.8-4.3 for PBRify out of
  255; PBRify shows the relief of plaster and cobblestone, DeepBump shows blobs and seams on the ground. Owner: "PBRify, keep the relief as
  is". Remaster preset `NormalSource` 2.
- M1c, roughness on PBRify normals (`mw.gfx.rough_sign`, `-MWRoughSign=`): the rules give soft highlights on stone and
  metal (difference from classic 1.8-4.3), the sign is barely visible (street 3.1 vs 3.9). Owner: "the rules with the
  PBRify sign". Remaster preset: `bMaterialShading` enabled, `RoughSign` -1 (lighter - rougher).
- `game.py materials --learned pbrify` (default; `deepbump`, `none`): baking, `tools/pbrify_bake.py`, second
  bake. Run on 10.11: 64 s with ready PNGs, the first bake rebuilt 3952 normals, the second took 4693 from the cache;
  168 M3b failures - ProjectAtlas textures in the `textures/atl/` subfolder: the bake stripped `textures/`, while `MwLoadTexture` takes the name with the folder
  as is; fixed, rerun: 0 failures, PBRify baked 135 more textures. The DeepBump license is not needed: it stays only as the `--learned deepbump` option.
