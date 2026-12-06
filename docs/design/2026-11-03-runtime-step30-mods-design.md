# Runtime plan step 30: mods as the base (graphics pass, step A)

Date: 03.11.2026. Status: approved by the owner on 03.11.2026 (decisions 1-5 on the Opus proposals); work starts
after the acceptance of step 29.

Basis: [graphics pass options](2026-10-26-graphics-pass-options.md) - owner decisions of 26.10.2026: a remaster with
a "classic / remaster" switch, order A (mods) -> C+G -> D -> B, the player installs mods themselves, a budget of
30-45 frames per second on an RX 7600 XT. Step 29 (Tribunal and Bloodmoon by default) is a prerequisite: the mods are
built for the full version. Reference: OpenMW 0.48 (VFS, `openmw.cfg`).

## 1. What already exists

- **Load order** of ESM/ESP (`-MWContent`, step 6) and the three full-version ESMs by default (step 29).
- **Data files** (`Data/MwDataFiles.cpp`): a single `-MWData` folder (a loose file beats an archive) and a BSA list
  `-MWArchives` (a later archive wins). Meshes (NIF), textures (DDS) and sound are read from here in C++ (steps 7-9).
- **The owner's mods** are unpacked into `runtime/mods/<name>/` (not in git), verified on 03.11.2026:
  - Patch for Purists 5.0.7 (`Patch for Purists.esm`, meshes, textures), MOP 1.18 (`00 Core` - 3044 meshes; variants
    01-05), Project Atlas 0.7.5 (atlases; textures for Vanilla / Intelligent Textures / MET), Intelligent Textures 2.0
    (4544 textures, 276 of them 2048), Morrowind Enhanced Textures 6.1 (4474 textures, 720 at 2048);
  - formats: DDS only DXT1/3/5 and uncompressed 24/32-bit, NIF only 4.0.0.2 - our loaders read them;
  - almost no normal maps (24 in IT and MET) - materials remain step D.

What is missing: multiple data folders, ESM/ESP outside the game folder, a mods settings file, presets.

## 2. Goal and boundaries

The player lists mod folders and their plugins in a settings file in `openmw.cfg` syntax; the game assembles data
files from the Morrowind folder and the mod folders following the OpenMW rules and loads the mods' plugins. The
"classic" preset - without mods, the "remaster" preset - with them; switching without a rebuild. First trial: Patch
for Purists + MOP + Intelligent Textures (+ Project Atlas).

Out of scope: normal and roughness maps (step D), mod grass and trees (`groundcover=`, set tier 3), light and
atmosphere (C+G), long view distance (B), mods with MWSE / Lua scripts.

## 3. Questions for the owner

| # | Question | Opus proposal |
|---|---|---|
| 1 | Settings file | `config/mods.cfg` (not in git; example `config/mods.example.cfg` in git) in `openmw.cfg` syntax: `data=` lines (folders in order, later wins), `content=` (plugins after the three ESMs), `fallback-archive=`. The `--openmw-cfg <path>` option - to use the player's real `openmw.cfg` |
| 2 | Presets | `game.py run --preset classic` (only the Morrowind folder and the three ESMs) and `--preset remaster` (default: everything from `mods.cfg`); in-game - a switch in the settings later, together with the rest of the graphics |
| 3 | First trial set | Patch for Purists; MOP `00 Core` (+ `04 Better Vanilla Textures`; `01` Lake Fjalding ESP); Intelligent Textures `00 Core` + `01 Atlas Textures`; Project Atlas `00 Core` + `01 Textures - Intelligent Textures`; patches for mods that are not present (Graphic Herbalism, Glow in the Dahrk, ILFAS) are not taken; MET - a second trial instead of IT |
| 4 | Quests and checks | The quest check (`game.py quests`) - on the "classic" preset (routes are built from data without mods); the remaster is checked by loading, interior crawl, flight and frames. Patch for Purists edits dialogues and scripts: quests on the remaster - later, as a separate decision |
| 5 | Picture acceptance | "Classic / remaster" frames from the same spots: Seyda Neen by day, Balmora at night, the coast in a storm, an interior (Census and Excise Office) - for the owner's evaluation; memory (VRAM, working set), load time, flight without new stutters, 30-45 frames per second |

## 4. Design

- **Data files**: `FMwDataFiles` receives a folder list (`-MWDataDirs=a;b;c`, the Morrowind folder first). Lookup:
  loose files in the folders from last to first, then BSAs from last to first (OpenMW VFS: loose files beat archives,
  a later folder wins); the folder-name index is built once at startup (case-insensitive).
- **Plugins**: `content=` is searched across all folders (later wins), the full path goes into `-MWContent`; the
  plugin's master files are checked against the load order (an error naming the missing master).
- **Settings**: `game.py` reads `config/mods.cfg` (or `--openmw-cfg`), builds `-MWDataDirs` and `-MWContent`; the
  "classic" preset passes none of them. The game package (`game.py package`) ships `mods.example.cfg`.
- **Content verification**: the `mw.data_sources` command - how many files each folder and each archive provided,
  which names a mod overrode (for acceptance and for analyzing "why is this texture wrong").

## 5. Batches (tentative)

1. Multiple data folders and mod plugins: `FMwDataFiles`, `-MWDataDirs`, `mods.cfg`, presets, `mw.data_sources`;
   tests for the override rules.
2. Trial with the set from section 3: loading, interior crawl, flight, memory, "classic / remaster" frames.
3. Fixes from the trial (what does not load, what looks wrong) - scope based on the results of batch 2.
4. Step report, frames for the owner.

## 6. Acceptance

- The "remaster" preset loads the trial set without errors; `mw.data_sources` shows the mod files on top of the
  original.
- Interior crawl and flight without new errors and stutters; frame budget 30-45 frames per second; VRAM within
  16 GB with headroom.
- The "classic" preset - as before the step: `game.py quests` unchanged.
- The "classic / remaster" frames accepted by the owner.
