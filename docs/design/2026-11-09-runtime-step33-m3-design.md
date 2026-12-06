# Step 33, M3: normal map production (09.11.2026)

Decisions - Opus (owner: "go, M3"). Basis: the roadmap `2026-11-08-materials-retro-roadmap.md`, section 5, and the
09.11 cost measurement (`runtime/cache/reports/s33cost`).

## Why

09.11 measurement: normals by speed are free (0 ms GPU), but uncompressed BGRA takes 750-850 MB of video memory
versus 210 MB for color; remaster video memory standing is 3.9 GB versus 3.1 GB at step 32. The normal is rebuilt on
every launch, and it is missing on humans and creatures. M3 makes normals cheap in memory, persistent between
launches, and full in coverage.

## Goals

1. Normal video memory 4x smaller: BC5 (the material restores the two channels X, Y, Z), 1 byte per texel.
2. The normal is built once: BC5 cache on disk, the second launch builds no normals at all.
3. Baking the whole set up front: a command that walks all textures from Data Files and mods and writes the cache,
   with a source choice (brightness or a trained model via `<cache>/materials/db`).
4. Humans and creatures: tangents for skeletal meshes by UV and a PBR material; ready-made mod maps `_n` / `_nh` go
   first if they look like normal maps (see the finding: `_N` in Morrowind names is also the body neck).

## Non-goals

- Choosing a trained model (PBRify versus DeepBump) and roughness from a model - that is M1. M3 takes any PNG in
  `<cache>/materials/db` as is.
- BC4 for roughness: while roughness is computed in the material from the lowest mip, there is no separate map. It
  will appear in M1.
- Classic is not changed: everything is under `mw.gfx.materials` of the remaster.

## Portions

| # | What | Acceptance |
|---|---|---|
| M3a | BC5 encoder (`Data/MwBc5`, unit tests), `FMwTextureBuilder::BuildCompressed` accepts linear `PF_BC5`; the texture task encodes the normal to BC5 on the worker thread; `mw.gfx.normal_bc5` (-1 preset = 1, 0 keeps BGRA for A/B) and `-MWNormalBc5=` | ue 0 failures; `normal_mb` in the live line about 4x smaller; standing video memory about 3.3 GB; BC5 versus BGRA frames: mean difference below 1/255, visual check by the implementer |
| M3b | Cache `<cache>/materials/bc5/<key>.dds` (FourCC `ATI2`, all mips) with a source fingerprint (size and color CRC, normal source, encoder version); `MwParseDds` reads `ATI2`; the texture task takes the cache first; baking commands `mw.materials_bake` and `game.py materials` (with `--deepbump` - src export, `tools/deepbump_bake.py`, baking) | second launch: 0 normals built, cell load time no worse than step 32; baking the whole set fits a reasonable time and writes a report |
| M3c | Skeletal meshes: tangents `MwComputeTangents` by UV instead of a normal-based basis; NPCs and creatures get the PBR material; a `<name>_n` / `_nh` map from Data Files and mods goes before the cache and brightness (`_nh`: alpha - height, not used) | skeletal mesh basis test; close-up frames of humans and an ash slave with and without normals: mean difference above 1/255, visual check by the implementer and the owner |

Interior frame for checks: a camera point inside a tavern (on 09.11 the implementer noticed that `npc_shot` without
`at=` puts the camera behind a wall).

## Opus decisions

- BC5, not BC3 with XY in alpha and green: the UE format `PF_BC5` is supported by D3D12 directly, quality per channel
  is better.
- Our own simple BC4 encoder (min/max endpoints, 8-value mode, nearest index), not a library: a few dozen lines, no
  new dependencies, error no more than 1/14 of the block range; quality is lower than ISPC's, but normals tolerate
  it. If A/B shows banding - search for better endpoints.
- Encoding on the texture task's worker thread, the main thread only creates the texture.
- A mod `_n` map in OpenMW is a normal in RGB in the OpenGL convention (Y up), like ours; the material flips Y the
  same way.

## Result (09.11.2026)

| Portion | Commit | Result |
|---|---|---|
| M3a | 9a47172 | normals 852 -> 220 MB, standing video memory 3.64 -> 3.05 GB (step 32: 3.1); BC5 and BGRA frames are equal within noise |
| M3b | fc30108 | warm launch: 219 normals from cache, 0 built; baking 4861 textures in 113 s (3.4 GB on disk), repeat 4 s; 168 textures do not build, reasons are written to the log |
| M3c | 21554ed | skeletal mesh tangents by UV, PBR for humans and creatures; test stripes are visible on armor; human textures 53 -> 158 MB (BC5 is twice as large as DXT1 color) |

M3c finding: `_N` in Morrowind names is part of the body (neck: `TX_B_N_Breton_M_N`, average skin color 168, 124,
101), not a normal map; that is why OpenMW keeps automatic `_n` pickup disabled. A mod map is taken only if its
average color is close to (128, 128, 255). Among the installed mods there are no real `_n` maps.

The BC5 and cache encoders were written by the local implementer (delegation agent 0.9.0), Opus verified and wired
them in.
