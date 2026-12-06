# Step 33: remaster materials and light, report (10.11.2026)

Specification: [2026-11-08-runtime-step33-materials-design.md](../design/2026-11-08-runtime-step33-materials-design.md). After the probe the step followed the new
roadmap [2026-11-08-materials-retro-roadmap.md](../design/2026-11-08-materials-retro-roadmap.md); batches M3 and M1
are described in [M3](../design/2026-11-09-runtime-step33-m3-design.md) and [M1](../design/2026-11-10-runtime-step33-m1-design.md).

## What was done

- **Probe (08.11).** Parents `M_MW_Opaque_Pbr`, `M_MW_Masked_Pbr`, normal from brightness (`Data/MwNormalMap`), rules by
  texture name (`Data/MwMaterialRules`), `mw.gfx.materials`. The owner saw no difference; the cause was that the meshes had no
  tangents, so the normal never reached the frame. Retrospective and a new roadmap.
- **M0.** UV tangents for statics and terrain (`Data/MwTangents`), basis test; switches `mw.gfx.material_shading`
  and `mw.gfx.normal_test` (stripes) for A/B of a single normal.
- **M2.** Remaster lighting: Lumen outdoors, sun x4, sky light x0.6, haze x0.5, sky light leak 0.25 on a clear day;
  night and storms take the classic light (`Boost` in `Data/MwSkyLook`). Owner 08.11: "the new light really brings the
  picture to life".
- **M3.** Normals in BC5 (852 -> 220 MB), cache `<cache>/materials/bc5` with a source fingerprint, baking
  `mw.materials_bake` and `game.py materials`; tangents for skeletal meshes and PBR for people and creatures; a mod's
  `_n` map is taken only if it looks like a normal (in Morrowind `_N` is a neck).
- **M1.** Learned normals: PBRify_Remix (CC0) vs DeepBump (GPL-3) on Balmora frames. Owner 10.11: "PBRify,
  leave the relief as is", "rules with the PBRify sign". Remaster preset: `NormalSource` 2, roughness and gloss per
  rules, sign -1 (brighter - rougher). `game.py materials --learned pbrify` (default) bakes everything itself.
- **Baking fix.** 168 M3b failures - ProjectAtlas textures in `textures/atl/`: baking dropped `textures/`.
  Now 0 failures.

Classic is unchanged: materials, normals, and light are the same.

## Frames

`runtime/cache/reports/s33_acc/` (2560x1440, `c_` classic, `r_` remaster): sunset, day, night, rain in Seyda Neen,
sunset and ash storm in Balmora. Summary `frames.jpg`: step 32 remaster, classic and step 33 remaster. Visible: the relief
of the tower's masonry, the shore sand at sunset, the cobbles of the road. Comparisons along the way: `s33m1b/`, `s33m1c/` (normal
sources), `s33m1c2/` (roughness).

Step 33 classic vs step 32 classic, mean difference out of 255: sunset 0.46, day 0.2, Balmora 0.22, night 0.3; rain
1.75 and storm 9.3 - weather particles are random. Classic logs show `normals=0 pbr=0`.

## Cost

Materials on/off in alternating processes, full remaster, 2560x1440, sunset in Seyda Neen, 3 laps:

| Lap | GPU without materials, ms | GPU with materials, ms | Video memory without / with, MB |
|---|---|---|---|
| 1 | 20.7 | 20.6 | 3937 / 4087 |
| 2 | 18.5 | 22.1 | 3582 / 4163 |
| 3 | 15.1 | 15.6 | 4326 / 3835 |

The difference between laps (15-22 ms) is larger than the on/off difference: the machine is not quiet, the owner's virtual machine windows are on the GPU.
Median difference +0.4 ms; the 09.11 series gave 0 ms. Video memory on average +80 MB. The M2 light (Lumen) costs 1.9-2.5 ms of GPU
(09.11 series, in-process).

Flyover `mw.fly short`, remaster, 2560x1440 without a frame cap:

| Weather | Average frame, ms | GPU, ms | Worst 2 s, fps | Video memory, MB | Step 32: fps, MB |
|---|---|---|---|---|---|
| clear, 19:30 | 19.5 | 16.6 | 50.5 | 4731 | 68.4, 3668 |
| ash storm, 12:00 | 20.0 | 17.2 | 37.0 | 4728 | 63.6, 3720 |

The specification criteria are met: no lower than 30 fps, video memory growth 1.06 GB (threshold 1.5). The frame drop vs step 32
is mostly Lumen M2 and machine load; the spike at the start of the flyover (max 1.2 s) as before.

## Loading and cache

- `mw.travel_stress count=10`: failed=0, median 1191 ms (step 32: 1188), max 5491.
- `mw.start_test` PASS, `mw.door_test` exit code 0.
- `game.py materials` again: 4861 textures, 4861 from cache, 0 built, 0 failures, 4.3 s. Cold baking
  of the set: normals from brightness 113 s, PBRify about 3100 s on CPU (once at install; finished PNGs are not re-baked).
- Cache on disk: `bc5` 2.6 GB, `pb` 3.9 GB, `src` 3.7 GB; `db` 3.7 GB is left over from the DeepBump probe and is not needed by the preset.
- The game works without the cache: normals are built in the texture-loading task (219 per Seyda Neen scene), from PBRify PNGs if they
  exist, otherwise from brightness.

## Tests and quests

- `checks.py ue`: 161 tests, 0 failures.
- pytest `tests/test_game.py`: 41 passed.
- `game.py quests`, classic, set of 362: 359 PASS, 3 FAIL the same ones (`B7_DrathaHort`, `HR_FindTharen`,
  `MV_ParalyzedBarbarian`), 0 new.

## Open questions

- Remaster memory jumps from run to run: the working set on a single scene is 2.3-9 GB since 08.11 (M2, Lumen), classic
  is steadily 2 GB. The watchdog killed four acceptance frames at the 8 GB threshold; a retry with a 14 GB threshold: 3.0-7.6 GB. It jumps even with
  materials off; the suspicion is that the driver moves GPU resources into system memory when video memory is occupied
  by virtual machines. Not verified on a quiet machine.
- The owner's verdict on the M2 light frames vs step 32 (`s33m2e/old_new.png`) has not been received; the light was accepted verbally on 08.11.
- Not done per the roadmap: M4 height (parallax or tessellation) and M5 model upscaling (specification decision 7,
  Real-ESRGAN probe). Deferred to the next step.
- PBRify roughness mirrors brightness and does not distinguish classes; classes are set by the rules table over name substrings, which
  can be wrong (`wall` on fabric, etc.) - fixed via the table from frames.
- PBRify needs onnxruntime in the venv `vendor/deepbump/venv` and models in `vendor/pbrify/models` (not in git); installing them
  for the player is not documented.
- The flyover in the ash storm at 37 fps for the worst 2 s leaves only a small margin to the threshold of 30.
