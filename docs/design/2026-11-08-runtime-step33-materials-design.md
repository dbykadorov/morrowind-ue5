# Runtime plan step 33: materials from textures (graphics pass, step D)

Date: 08.11.2026. Status: Opus draft; the owner declined questions on 08.11.2026 ("no questions, write the
specification yourself"), all decisions below are Opus's decisions, the owner can adjust any of them.

Basis: [graphics pass options](2026-10-26-graphics-pass-options.md), owner decisions of 26.10.2026:
remaster with a "classic / remaster" switch, order A -> C+G -> D -> B, budget 30-45 frames per second on RX 7600
XT, image quality matters more than smoothness, every improvement is measured separately. Steps 30 (mods), 31 and 32
(weather, sky, light, color) are accepted.

## 1. What already exists

- **Textures** are read in C++ from data files (`MwLoadTexture`): DDS DXT1/3/5 blocks as-is, everything else to BGRA.
  Not streamed, sRGB. Loading runs as tasks off the game thread (`UMwWorldSubsystem::LaunchTexture`).
- **Materials**: three parents `M_MW_Opaque`, `M_MW_Masked`, `M_MW_Translucent` with parameters `BaseTexture` and
  `UseVertexColor`; one dynamic instance per key (`FMwMaterialLibrary::FindOrCreate`). Statics, ground, doors, NPCs
  and creatures all go through the same library.
- **Normal maps are almost absent from the data**: mods have 48 `_n.dds` files (race bodies, Vivec, a couple of
  creatures in IT and MET). Materials do not use normals, roughness or metallic: Lumen sees flat surfaces.
- **Remaster mods** (`config/mods.cfg`): Patch for Purists, MOP, Intelligent Textures, Project Atlas. Intelligent
  Textures is already an AI upscale of the original textures, large textures up to 2048.
- **Presets** `MwGfx`: `mw.gfx.preset`, `FSettings` fields, switches `mw.gfx.*` (-1 per preset, 0, 1), measurement
  `mw.gfx_ab`.
- Video memory during the step 32 remaster flythrough: about 3.7 GB out of 16.

## 2. Goal and boundaries

Remaster surfaces get volume and varied sheen: stone is rough, wood has grain, metal and glass shine,
skin and fabric are matte; Lumen and the step 32 sun draw the relief. A normal map is built from the color texture
if the mod did not provide its own; roughness comes from rules by texture name and from the texture itself. Classic
does not change.

Not included:
- parallax and height maps (`_nh` is taken only as a normal);
- metallic (0 everywhere, decision 4);
- removing baked light from textures (de-lighting);
- translucent materials (`M_MW_Translucent`), particles, sky, water;
- AI upscaling as a mandatory part: only a trial and a decision based on its results (section 5, portion 4).

## 3. Opus decisions

| # | Question | Decision | Why |
|---|---|---|---|
| 1 | Where to build normals | In the C++ runtime with the same code that reads textures: on a cache miss in the texture loading task; the result goes to a disk cache. The `game.py materials` command builds the cache for all textures of the set in advance ("at install time") | One codebase and one set of tests; the game works without a prebuild; player mods are picked up automatically |
| 2 | Normal format | BC5 (two channels X, Y; Z in the shader), not sRGB, full mip chain | 1 byte per pixel, like the DXT5 color texture; DDS with FourCC `ATI2` is written and read by our `MwDds` |
| 3 | Roughness | No separate map: in the shader from a rule by texture name (base and range) and from the texture's brightness detail (difference from its low mip) | Zero video memory; a map derived from a single color texture would give the same thing |
| 4 | Metallic | 0 everywhere | Metal color in Morrowind is dark and baked: metal 1 without reflections gives black spots. Metal sheen comes from low roughness |
| 5 | Mod normals | `<name>_n.dds` and `<name>_nh.dds` next to the texture (OpenMW convention) take precedence over the built one; the green channel is flipped (OpenGL -> DirectX) | Like OpenMW; the author's manual work beats the generated one |
| 6 | Enabling | `mw.gfx.materials` (-1 per preset, 0, 1); remaster 1, classic 0. Separate parents `M_MW_Opaque_Pbr`, `M_MW_Masked_Pbr` (script `tools/ue/pbr_material.py`), instance key with the `_pbr` suffix | Classic pays neither memory nor shader instructions; the classic parents are untouched |
| 7 | AI upscaling | Trial: how many visible textures of the remaster set after mods are below 512; for 10-20 such - Real-ESRGAN (ncnn-vulkan, works on AMD) with "before / after" frames. Integration into `game.py materials` only if the trial shows a noticeable difference and the owner says "yes" | Intelligent Textures already upscales; our own on top of it may add nothing for a large install cost |

## 4. Structure

### 4.1 Normal building (`Data/MwNormalMap`)

- Input: the top mip of the color texture in BGRA (DXT blocks are unpacked, as `MwDds` already does for incomplete
  chains).
- Height = brightness; a heavily blurred brightness is subtracted from it (radius about 1/8 of the texture side):
  this removes large baked-light blotches and leaves the relief.
- Normal = height slopes (Sobel) at three scales (1, 2, 4 pixels), combined with weights; strength comes from the
  rule by texture name (section 4.3). The texture tiles: edges take neighbors from the other side.
- Pixels with alpha below the mask threshold do not contribute height (neighbors are taken), so a leaf edge does not
  become a cliff.
- Mip chain: downsampling of XY with vector normalization, down to 1x1.
- BC5 encoding: two independent channels, 4x4 block, min/max endpoints, 8 levels. Test check: the encoding error on
  a test image is within the given bounds.
- Speed: a 2048 texture is built in no longer than 0.5 s in a single thread (a timing test check - report only, not
  in CI).

### 4.2 Cache

- Path `runtime/cache/materials/<texture key>-<16 hex hash of the source file bytes>-v<builder version>_n.dds`.
  The hash is over the bytes of the file found in the data set: a mod change yields a new file. The builder version
  is a constant in the code, changed when the algorithm or rules are edited.
- Writing is atomic (temporary name, then rename): two tasks with the same key do not corrupt the file.
- A build or write failure - a warning in the log once per texture and a material without a normal (as now).
- `game.py materials [--preset remaster]` launches the packaged game with the command `mw.bake_materials`: it walks
  all textures of the data set (folders and BSA), builds the missing ones, prints the number built, taken from mods,
  from the cache, failures and time. A rerun without changes builds nothing.

### 4.3 Rules (`Data/MwMaterialRules`)

A table of classes by texture name, like `MwSkyLook` for the sky: class -> normal strength, roughness base, roughness
range from detail. Rule order matters, the first match wins; the default is "misc".

| Class | Name examples (substring, case-insensitive) | Normal strength | Roughness, base | Range |
|---|---|---|---|---|
| metal | `metal`, `iron`, `steel`, `silver`, `gold`, `brass`, `dwrv`, `dwemer`, `ebony`, `daedric` | 0.5 | 0.35 | 0.15 |
| stone | `stone`, `rock`, `brick`, `cliff`, `wall`, `mh_`, `vivec`, `velothi`, `ruin` | 1.0 | 0.85 | 0.15 |
| wood | `wood`, `bark`, `plank`, `crate`, `barrel`, `tree` | 0.8 | 0.7 | 0.2 |
| ground | ground textures (`LTEX`) | 0.7 | 0.9 | 0.1 |
| skin and bodies | `tx_b_n_`, `skin`, `head`, `hair` | 0.3 | 0.6 | 0.1 |
| fabric | `cloth`, `rug`, `banner`, `tapestry`, `robe` | 0.5 | 0.9 | 0.05 |
| plants | `leaf`, `leaves`, `grass`, `bush`, `flora`, `fern` | 0.4 | 0.75 | 0.1 |
| misc | everything else | 0.6 | 0.75 | 0.15 |

Substrings and numbers are initial; they are adjusted from trial frames. The test checks order, matches and default
values.

### 4.4 Material

- `M_MW_Opaque_Pbr`, `M_MW_Masked_Pbr`: everything the classic parents do (color, vertex color, mask), plus
  `NormalTexture` (BC5, Z = sqrt(1 - X^2 - Y^2)), `NormalStrength` (multiplies XY), `RoughBase`, `RoughRange`.
- Roughness = clamp(RoughBase + RoughRange x (low-mip brightness - pixel brightness) x 4, 0.05, 1): dark crevices
  are rougher, raised areas are smoother.
- No normal (failure, disabled) - the instance takes the default flat texture, roughness remains.
- `FMwMaterialLibrary::FindOrCreate` receives the normal and the class; with `mw.gfx.materials 0` - everything as
  now.
- Ground: the same scheme for each ground texture (class "ground").

### 4.5 Verification and measurement

- `mw.materials`: how many instances have a built normal, from a mod, without a normal; video memory of normals.
- `mw.gfx_ab` gets `materials`: switching rebuilds the materials of the cells around the player (like a level change
  in place), measurement after the rebuild in the same process.

## 5. Portions

0. **Trial** (the owner's "wow" gate, as in step 32): the normal builder and rules in minimal form, the parent
   `M_MW_Opaque_Pbr`, no cache (built at load time). Frames at 2560x1440 "classic / remaster / remaster with
   materials": Seyda Neen in daylight, Balmora at sunset, the Census and Excise Office interior, close-ups of a wall,
   cobblestones, an NPC. Only proceed on a wow; without a wow the step is revisited together with the owner.
1. **Full builder**: mask, mip, BC5, mod normals, rules, tests (Strata per TASK, Opus reviews).
2. **Cache and `game.py materials`**: BC5 DDS writing and reading, hash, atomic write, the walk command, time to
   build the whole set.
3. **Full materials**: `M_MW_Masked_Pbr`, ground, NPCs, `mw.materials`, `mw.gfx_ab materials`; rule tuning from
   frames.
4. **AI upscaling trial**: counting small textures, 10-20 textures through Real-ESRGAN (the binary is downloaded
   with a declaration, into `vendor/`, not into git), "before / after" frames for the owner. Integration is a
   separate owner decision.
5. **Acceptance and report.**

## 6. Acceptance

- Remaster: relief and varied sheen are visible in the section 5 frames and in motion; no "plastic" look and no
  cliffs at the edges of foliage and grates; the owner accepted the frames.
- Classic: materials and instances are the same as before the step (`mw.materials` reports 0); `game.py quests` as
  before the step (359 PASS, the same 3 FAIL).
- Cost: `mw.gfx_ab materials` in the remaster at 2560x1440 - no more than 2 ms GPU; the `mw.fly short` flythrough -
  the worst 2 s not below 30 fps; video memory during the flythrough - growth no more than 1.5 GB, total within
  16 GB with headroom.
- Loading: with a ready cache the level-change time (`mw.travel_stress count=10`, median) grows no more than 10%;
  without a cache the game works, slower, and this is recorded in the report.
- `game.py materials` on the remaster set: 0 failures, a rerun builds 0; cache size and time in the report.
- `mw.start_test`, `mw.door_test`, `checks.py ue` - no new failures.

## 7. Risks

- Normals from brightness draw relief where there is none (painted inscriptions, baked shadows). The remedy is high
  frequencies and per-class strength; what cannot be cured is recorded in the open questions.
- Rules by name substrings can err (`glass` on windows, `wall` on fabric): visible from frames, fixed in the table.
- First-load time without a cache: with a large mod set it grows noticeably; `game.py materials` removes this.
- Real-ESRGAN on top of Intelligent Textures may give a soapy look or artifacts; hence trial only.
