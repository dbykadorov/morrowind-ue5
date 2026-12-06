# Runtime plan step 30: report (mods as a base, graphics pass portion A)

Date: 03.11.2026. Status: accepted by the owner on 03.11.2026. Specification:
[2026-11-03-runtime-step30-mods-design.md](../design/2026-11-03-runtime-step30-mods-design.md).

Commits for runtime/step30 (on top of main 112facc):
- 9a4123e - acceptance note for step 29;
- b656a08 (merge of b4d3700) - portion 1a: multiple data folders `-MWDataDirs`, command `mw.data_sources`;
- 9d83069 (merge of ffc55c9) - portion 1b: `config/mods.cfg`, presets `classic` / `remaster`, `--openmw-cfg`;
- e80a7e8 (merge of b15d20a) - portion 3a: mod NIF blocks, command `mw.verify_data_nifs`;
- be3e3ba (merge of 482ff41) - portion 3b: merging cell lighting, fog and water in load order;
- this report.

## What was done

- **Data folders**: `-MWDataDirs=<Morrowind folder>;<mod 1>;...` - the game builds an index of all names in all
  folders once at startup (case-insensitive, `\` = `/`); a standalone file beats an archive, a later folder beats an
  earlier one, a later archive beats an earlier one (OpenMW VFS). Indexing 9 folders (15059 files) takes 105 ms, the
  Morrowind folder alone takes 64 ms. Without `-MWDataDirs` everything works as before.
- **`mw.data_sources`**: how many files each folder and each archive contributed, and how many of them are overridden
  by a later source; with a file name - the source chain for that file.
- **Mod settings**: `config/mods.cfg` (not in git; example `config/mods.example.cfg` with the first probe set, shipped
  in the game package too) in `openmw.cfg` syntax: `data=`, `content=`, `fallback-archive=`, quotes and `&`
  escaping, paths relative to `config/`. `game.py run --preset classic|remaster` (default remaster; without `mods.cfg` -
  classic with a single warning line), `--openmw-cfg <path>` - the player's real `openmw.cfg`. A plugin or archive
  found in no folder stops the launch before the game starts (code 2). `game.py quests` always runs on
  classic (decision 4).
- **Mod NIF blocks**: NiLODNode (the mesh takes the nearest, most detailed level; distant levels - portion B), NiSwitchNode,
  NiCollisionSwitch, NiStencilProperty (mode 3 - two-sided material), NiDitherProperty, NiSpecularProperty,
  NiParticleRotation, NiPlanarCollider, NiPathController, NiCamera, NiPixelData. `mw.verify_data_nifs` reads every
  NIF from all data sources: remaster 7321 files, 7 unreadable (was 275); classic 7319 / 7 (was 64 - some blocks
  were unreadable in the original too).
- **Cell merging**: Patch for Purists rewrites cells (e.g. "Seyda Neen, Census and Excise Office") without
  re-recording AMBI; the game took the whole cell header from the last file, and the interior was left without shared lighting and
  fog (on the remaster - almost black). Now it works like OpenMW (`store.cpp`, `loadcell.cpp`): a later file replaces only
  those parts (AMBI, WHGT / INTV, DATA flags) that it actually contains.

## First probe (decision 3)

Set: Patch for Purists 5.0.7; MOP 1.18 `00 Core`, `01 Lake Fjalding Anti-Suck`, `04 Better Vanilla Textures`;
Intelligent Textures 2.0 `00 Core`, `01 Atlas Textures`; Project Atlas 0.7.5 `00 Core`,
`01 Textures - Intelligent Textures`. 9 data folders, 5 content files (3 ESM + `Patch for Purists.esm` +
`Lake Fjalding Anti-Suck.ESP`), no master-file errors.

| Check | classic | remaster |
|---|---|---|
| `mw.start_test` | PASS, failed_meshes=0, dropped=0 | PASS, failed_meshes=0, dropped=0 (before portion 3a: 22 / 423) |
| content reading (content_ms) | 1401 ms, 3 files | 1541 ms, 5 files |
| data folder index (data_files_ms) | 64 ms, 1 folder | 105 ms, 9 folders |
| short flight 1280x720, 60 fps | 0 stutters, textures 10 MB, peak 2089 MB | 1 stutter, textures 154 MB, peak 2523 MB |
| flight 2560x1440 without frame cap | 112 fps on average, 86 in the worst 2 s, 1 stutter | 91 fps on average, 51 in the worst 2 s, 2 stutters |
| video memory | up to 2.7 GB | up to 3.0 GB |

The 30-45 fps frame budget on the RX 7600 XT is met with headroom. The remaster's stutter at the start of the flight - 62 ms in cell
-2,-9 (the first unload of high-resolution textures).

### Frames

`runtime/cache/reports/s30_hi/` (2560x1440, `--engine-arg=-ForceRes`): Seyda Neen in daylight, Census and Excise Office,
Balmora at night; 1:1 crops `zoom_stone_wall.png`, `zoom_house_front.png`, `zoom_roof.png`. The coastline in a thunderstorm and
the remaining 1280x720 views - `runtime/cache/reports/s30_shots/`. Owner, 03.11.2026: "the difference is visible, the textures became sharper".
Lighting and color are identical on both presets: this set changes only meshes and textures.

## Quests on classic (decision 4)

`game.py quests` (classic, set `quest_set_all.json`, 362 quests, 13 parts, 03.11.2026 after all portions): PASS 359,
FAIL 3, SIM_FAIL 3, NOT_ROUTABLE 48, MISSING 195, BROKEN 150 - exactly as in step 29; comparison with the step 29 run:
0 broken, 0 fixed, 0 new. No repeated parts and no guard kills, peak working set 2259 MB (threshold 4000).
The step's changes (NIF reading, cell merging, data folders) did not affect classic quests.

## Final checks

| Check | Result |
|---|---|
| build, `checks.py ue` | build 0; 107 tests, 0 failed (new: DataFiles, NifModBlocks, NifMesh LOD / stencil, CellEnvMerge) |
| pytest | `test_game.py` + `test_mods_cfg.py` 49 passed; `-m "not data"` 1039 passed (portion 1b); `test_ui_assets.py` 76 passed in the main copy |
| `mw.verify_data_nifs` | remaster 7321 / 7 failed, classic 7319 / 7 failed (NiPixelData) |
| `mw.start_test` | PASS on both presets |
| `game.py quests` (classic) | 359 PASS out of 362, as in step 29 (0 broken, 0 fixed) |
| Census and Excise Office interior | the environment line is identical on classic and remaster (before 3b, on the remaster - zeros and garbage) |

## What remains open

- **NiPixelData** (7 files: `i/tx_crystal_02.nif`, `tx_crystal_03.nif`, five `*.1st.nif` first-person views) -
  the block layout did not match expectations; the scene does not use these meshes.
- **Memory**: working-set peaks during screenshotting and flights jump from run to run regardless of the preset
  (1.6-4.3 GB at 60 fps; up to 5.6 GB without a frame cap - the known off-screen driver memory growth, step 19).
  Screenshotting and flights ran with the 8000 MB guard; the owner's virtual machines were running - not measured on a quiet machine.
- **Second probe** - Morrowind Enhanced Textures instead of Intelligent Textures (decision 3): not done.
- **Quests on the remaster** - a separate decision (Patch for Purists edits dialogs and scripts).
- The `mw.npc_shot` camera can end up behind a wall in an interior (a gray edge in the frame) - interior shots need a point
  inside the room.