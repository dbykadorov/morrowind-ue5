# Runtime Plan Step 7: Textures from Data Files in C++

Date: 2026-10-09. Status: approved by the owner on 2026-10-09.

Basis: [ADR 0002](../decisions/0002-runtime-loading.md), step 7 in the master plan,
[step 6 report](../probes/2026-10-runtime-step6.md) (BSA and file lookup in C++ already exist: `FMwBsa`, `FMwDataFiles`).
The behavioral reference is the Python pipeline (`tools/tes3tool/textures.py`) and OpenMW.

## 1. Goal and Scope

The game takes textures from `Data Files` (loose files and BSA) without a PNG cache: DDS go straight into video
memory as-is, without re-encoding; rare TGA and BMP are decoded on the CPU. The PNG cache remains the reference for
verification and the rollback path.

In scope for this step:

- texture lookup by name from the material, like `textures.read_texture` (`textures/` folder, fallback extensions);
- DDS: BC1 (DXT1), BC2 (DXT3), BC3 (DXT5), uncompressed RGB/RGBA/BGRA (8 bits per channel); mip chain from the file;
- TGA (uncompressed and RLE, 24/32-bit) and BMP (24/32-bit) - CPU decoding, mips as currently done for PNG;
- mip generation if the DDS has none or the chain is incomplete;
- texture transparency statistics (`opaque`, `clear`, `partial`, as in the `.json` next to the PNG) - computed in C++;
- the `-MWTextureSource=cache|data` switch; default `cache` until acceptance, `data` afterwards;
- `mw.verify_textures`: verification against the PNG cache.

Out of scope for this step: meshes and materials (GLB and slot descriptions stay from the cache, step 8), DDS with
cube maps and arrays, BC4-BC7 (Morrowind has none; if encountered - texture error, as now for broken PNG).

## 2. Owner Decisions (2026-10-09)

| Question | Decision |
|---|---|
| Formats | DDS (BC1/BC2/BC3 and uncompressed) without re-encoding; TGA/BMP - on the CPU |
| Mips | As in the file; if missing or the chain is incomplete - generate on the CPU. Clarified 2026-10-09: incomplete BCn chain - as in the file; only DDS without mips are generated |
| Acceptance | Pixel comparison of the top mip against the PNG cache with tolerance + reference screenshots + flight and GPU memory |
| Switch | `-MWTextureSource=cache|data`, default `data` after acceptance |

## 3. Data

### 3.1. File Lookup

- The texture name from the slot description (`texture`) is looked up the same way as `textures.read_texture`:
  `textures/` prefix, original extension, then fallbacks (`FALLBACK_EXTENSIONS` in Python, in the same order).
- The source is `FMwDataFiles` from step 6: a loose file in `Data Files` takes precedence over archives; the archive
  list comes from the `archives` config (default `Morrowind.bsa`, plus the Tribunal and Bloodmoon archives), passed to
  the game as `-MWArchives=` with full paths, like `-MWContent`.
- The texture key for the loader cache remains the existing `MwTextureKey`.

### 3.2. What the Loader Receives

Currently a texture task yields `FMwImage` (BGRA and mips) and `FMwTextureInfo` (size and transparency statistics).
This step introduces two kinds of texture:

- uncompressed (TGA, BMP, uncompressed DDS): the existing `FMwImage`, the UE texture creation path is unchanged;
- compressed (BCn): the blocks of each mip as-is and the pixel format (`PF_DXT1`, `PF_DXT3`, `PF_DXT5`); the UE
  texture is created with this format, mip data is copied without re-encoding.

`FMwTextureInfo` for both kinds is computed by C++: for BCn - from the top mip unpacked on the CPU (unpacking is
needed only for statistics and verification; the original blocks go into video memory).

### 3.3. Mips

- Mips from the file are used as-is.
- A chain that stops before 1x1 goes into video memory as-is for BCn (owner decision 2026-10-09: this is the case for
  almost all Morrowind DDS - of 3000 checked, 2869 stop early, as in the original and OpenMW).
- DDS without mips (a single level): unpacking and mip generation, as for PNG; such textures are counted at the end of
  loading (`textures_unpacked`). Uncompressed DDS without mips - generated the same way.
- BCn sizes not divisible by 4: as in the DDS (the block is padded), UE receives the size of the top mip.

## 4. Architecture

- `Data/MwDds` - DDS header parsing (including `DX10` - only for recognition and errors), mips, unpacking
  BC1/BC2/BC3 to BGRA.
- `Data/MwTga`, `Data/MwBmp` - decoding to BGRA (can be a single `MwLegacyImage` module).
- `Data/MwTextureSource` - file lookup and decoder selection, transparency statistics; no UObject, for worker threads.
- `Build/MwTextureBuilder` - creating the UE texture from compressed mips (format `PF_DXTn`) alongside the existing path.
- `UMwWorldSubsystem::LaunchTexture`: with `-MWTextureSource=data` the task reads via `FMwDataFiles` (shared,
  read-only; opened once in the game instance, like `MwContent`).

## 5. Errors and Reporting

- No file under any extension, unknown DDS format, corrupted file - texture error with the name and reason;
  the slot gets a neutral material, as now.
- Loading summary: `textures_bc`, `textures_rgba`, `textures_unpacked`, `failed_textures`.

## 6. Verification

### 6.1. Automated Tests

- Python writes mini-files: DDS BC1/BC2/BC3 with and without mips, uncompressed DDS, TGA (RLE and non-RLE), BMP; the
  reference is Python unpacking (Pillow for TGA/BMP/DDS DXT) of the top mip and transparency statistics per the
  `textures.py` rules.
- C++: BCn unpacking matches the reference within a tolerance of 1 per channel (interpolation rounding); TGA/BMP -
  exact; transparency statistics - exact; mips - number of levels and sizes.

### 6.2. Acceptance Run

On the owner's machine in a packaged build:

1. `mw.verify_textures`: every `vvardenfell` scene texture from `Data Files` against the PNG cache: size matches,
   top mip matches within tolerance (mean per-channel deviation no more than 2, maximum no more than 8 - the PNG
   reference was made by Pillow from the same DDS), transparency statistics match the cache `.json`. List of
   discrepancies.
2. Step 2 reference screenshots (`mw.shots`) on `data` and on `cache`: no visible differences.
3. `mw.fly`: hitches and GPU no worse than step 6; GPU memory (`mem_peak_mb` and texture memory per `stat`) no more
   than with the cache (BCn is 4-8x more compact than BGRA).
4. `mw.walk`, `mw.crawl` - as in step 6.
5. Python and C++ tests pass.

## 7. Risks

- Some Morrowind DDS have incomplete mip chains or non-power-of-two sizes. Mitigation: conversion to uncompressed,
  the `textures_unpacked` counter.
- Pillow and our BC1 unpacking with transparency (mode 3 colors + transparent) may round differently. Mitigation:
  tolerance in verification, separate cases as the reference in tests.
- Creating a compressed UE texture at runtime: the format must be supported by the RHI (D3D12 - yes). Mitigation: a
  probe in the first task on a single texture.

## 8. Execution

| Part | Executor |
|---|---|
| Mini-files and references in fixtures | Muse |
| `MwDds` (header, mips, BCn unpacking) per the format description and reference | Muse, review by Opus |
| `MwTga` / `MwBmp` | Muse |
| Compressed UE texture creation, loader path, `FMwDataFiles` in the game instance | Opus |
| `MwTextureSource` (lookup, statistics) | Muse following `textures.py` |
| `mw.verify_textures` | Muse following `mw.verify_content` |
| Acceptance runs | tooling; report - Muse based on facts, review - Opus |
