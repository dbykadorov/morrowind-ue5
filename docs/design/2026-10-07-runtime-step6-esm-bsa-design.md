# Runtime plan step 6: ESM and BSA in C++

Date: 2026-10-07. Status: approved by the owner on 2026-10-07; implemented, accepted by the owner on 2026-10-09 (report [2026-10-runtime-step6.md](../probes/2026-10-runtime-step6.md)).

Basis: [ADR 0002](../decisions/0002-runtime-loading.md), step 6 in the master plan,
[step 5 report](../probes/2026-10-runtime-step5.md). Reference behavior - OpenMW (`components/esm3`, `components/bsa`),
its code is not ported into the project.

## 1. Goal and scope

The game reads cells and objects directly from ESM and ESP in load order, without JSON cells from the cache. The Python extraction
remains the reference: a full comparison of C++ against it for `Morrowind.esm` is the main acceptance criterion. BSA files are read in C++
(index, lookup, extraction), but in this step nobody uses them for rendering yet - this is groundwork for steps 7-8.

Included in the step:

- reading ESM/ESP records in C++: island cells and interiors, references, objects (model and type by ID), light,
  doors, landscape (heights, normals, colors, textures), landscape textures `LTEX`, interior environment;
- load order from a dedicated list in the config, merging records by Morrowind rules;
- the scene index (cells, interiors, entry points) is built from ESM at game start;
- reading BSA: archive index, file lookup by path with `Data Files` priority, byte extraction;
- a command for the full comparison of C++ against the JSON cache and comparison of BSA against `bsatool`.

Not included in the step:

- meshes, textures, and the landscape grid: still GLB and PNG from the cache (steps 7 and 8). A model that is not in the cache
  is discarded and counted as it is now;
- NPCs, creatures, items as game objects, scripts, dialogues: records are read only as far as
  needed for the model and the reference type (as in Python);
- Solstheim and Mournhold as part of the scene: if they are in the load order, their cells are read, but only cells
  from its own list end up in the `vvardenfell` scene;
- `openmw.cfg` and `Morrowind.ini`.

## 2. Owner decisions (2026-10-07)

| Question | Decision |
|---|---|
| What is taken from ESM | Cells and objects: what currently arrives from the JSON cells; models and textures still from the cache |
| Load order | A dedicated list in the config; merging records by Morrowind rules |
| BSA | Reading and file lookup, comparison with `bsatool`; usage - in steps 7-8 |
| Reference | Full comparison of all cells and interiors against the JSON cache |

## 3. Data

### 3.1. Load order

- `config/paths.json` already has `source_esms` (currently `Morrowind.esm`, `Tribunal.esm`, `Bloodmoon.esm`). The step
  introduces a separate key `content_files` - a list of ESM and ESP in order, defaulting to `["Morrowind.esm"]`, so
  the comparison against the reference (only `Morrowind.esm`) runs on the default value. `source_esms` remains for the pipeline.
- Files are looked up in `morrowind_data_path` (`Data Files`). If a file is missing or is not TES3 - a scene error with the file name.
- The game receives the list via the `-MWContent=a.esm,b.esp` argument (for probes) or from the config passed
  by the pipeline into the cache directory (`<cache>/content.json`, written by `game.py run` and the build). The argument takes precedence.
- ESP masters (`MAST`) are checked: the master must appear earlier in the list, otherwise a scene error.

### 3.2. Record merging

By Morrowind and OpenMW rules (`ESMStore`, `CellStore`):

- Objects (`STAT`, `DOOR`, `LIGH`, and all `OBJECT_RECORD_TYPES` types in Python) - by ID case-insensitively: a later
  file replaces the record entirely; the deletion flag (`DELE`) removes it.
- `LTEX` - by index within the file: the landscape's `VTEX` index refers to the `LTEX` of the same file that
  wrote `LAND` (as in OpenMW: the landscape's `plugin index`).
- `LAND` - by grid, a later file replaces it entirely.
- Island `CELL` - by grid, interior - by name case-insensitively. Cell fields (name, environment) - from
  the last file. Cell references are merged: a reference is identified by the pair (source file, `FRMR`); an ESP with a master
  modifies the master's reference by specifying its number (the high byte of `FRMR` - the master's index in the ESP's `MAST` list), `DELE`
  removes it, a new reference is added. Moving a reference between cells (`MVRF`/`CNDT`) is supported.
- Reference order in a cell after merging: master references in file order, then new ones in ESP order. The Python reference
  reads a single file - for `Morrowind.esm` the order matches.

### 3.3. What the loader receives

Exactly what `MwParseCellDoc` currently parses from JSON (`FMwCellDoc`): name, grid, interior flag, environment,
references (ID, base ID, record type, model, position, rotation, scale, light, door), landscape. The JSON cell format
does not change; the pipeline writes it as before: it is needed for the comparison and for model conversion.

The scene index (`FMwCellIndex`): island cells with names, interiors with files and entry points - from ESM by the same
rules as `pipeline.interior_entries` (the first door into an interior, `Marker_*.nif` markers do not provide an entrance).
Scene rules (`skip_models`, `no_collision_models`, the scene cell list) still come from the scene description.

### 3.4. BSA

- Archives - all `*.bsa` from `Data Files`, listed in the config's `archives` (default `Morrowind.bsa`); later
  in the list - higher priority. A loose file in `Data Files` takes precedence over any archive (as in Morrowind).
- Lookup by path is case-insensitive, `\` and `/` are equivalent. Reading - the file's bytes into memory; there is no compression in TES3 BSA.
- The index is built once at game start, without reading the contents.

## 4. Architecture

### 4.1. Modules

- `Data/MwEsmReader` - reading the file's records and subrecords (streaming, without loading the whole file into memory more than
  once), like `esm_reader.py`. Without UObject, suitable for worker threads.
- `Data/MwContent` - load order and merging: objects by ID, `LTEX`, `LAND`, cells with reference merging.
  Built in the background at game start; the result is an immutable structure shared across threads (`TSharedRef<const>`).
- `Data/MwCellSource` - provides the `FMwCellDoc` for a cell by grid or name from `MwContent` (what the JSON reading
  in the cell plan task `MwWorldSubsystem` currently does).
- `Data/MwBsa` - archive index and lookup; `Data/MwDataFiles` - file lookup: loose file first, then archives.

### 4.2. Game start

- The game mode currently reads `scenes/<scene>.json`. New path: the scene description (rules and cell list) - from
  the scene config, the index - from `MwContent`. While `MwContent` is being built, the step 3 loading screen is shown.
- The `MwContent` build time for `Morrowind.esm` is logged (`content_ms`, size, record count).
  The goal - no more than 3 s on the owner's machine; if more - an index cache in the cache directory (decision by measurement).
- The `-MWCellSource=cache|esm` switch (default `esm` after acceptance): the cache path remains for the comparison and
  in case of a rollback.

### 4.3. Threads and lifetime

- `MwContent` is immutable after building; cell plan tasks receive a `TSharedRef` and read without locks.
- References into file data (subrecord bytes) do not outlive the build: everything a cell needs is copied into
  `MwContent` structures.

## 5. Errors and reporting

- A file from the list is missing, not TES3, or a master is not found or comes later - a scene error (with `-MWExitOnError` - exit code 1).
- A broken record (length beyond the end of the file) - a scene error with the file name and offset.
- Unknown record types are skipped silently; an unknown object type on a reference - skipped as `unknown_object`, as
  now.
- The load summary gets `content_ms`, `content_files`, `content_records`, `content_cells`.

## 6. Verification

### 6.1. Automated tests

- Python writes reference mini ESM/ESP files (`tests/runtime_fixtures.py`): a master with a cell, references, light,
  a door, landscape; an ESP that modifies, deletes, adds, and moves a reference, replaces an object and `LAND`.
  C++ compares the result against the JSON reference that Python writes by the same merging rules (the merging rules
  are also implemented in Python - `tools/tes3tool/content.py` - as the reference).
- BSA: a mini archive from Python (`bsa_reader.py` already reads; writing is added) and comparison of the list and bytes.
- The errors from section 5 - one test each.

### 6.2. Acceptance run

In the packaged build on the owner's machine:

1. `mw.verify_content`: for `Morrowind.esm` all 1404 island cells and 1134 interiors from ESM match the JSON
   cache on all `FMwCellDoc` fields (numbers - exactly, as in JSON); the index and entry points match the scene description.
   The list of discrepancies is empty or each one is explained.
2. `mw.verify_bsa`: the file list of `Morrowind.bsa` and the bytes of 100 random files match `bsatool`.
3. The game with `-MWCellSource=esm`: `mw.walk`, `mw.door_test`, `mw.crawl` pass, as in step 5; `mw.fly` no worse
   than step 5; start time and `content_ms` in the report.
4. Load order `Morrowind.esm, Tribunal.esm, Bloodmoon.esm`: the game starts in Seyda Neen, `mw.crawl` over
   Vvardenfell interiors without new errors; the number of modified Tribunal and Bloodmoon scene cells in the report.
5. Python and C++ tests pass.

## 7. Risks

- The ESP reference merging rules (`FRMR` with the master index, `MVRF`) are harder than they seem; there is no Python
  reference for them until one is written. Mitigation: the rules first in Python with tests based on the OpenMW description, then C++ is compared against it.
- `MwContent` build time at start. Mitigation: measurement at the beginning of the step, an index cache - only if needed.
- String encoding: ESM is in Windows-1252, Python reads `latin-1`; names with characters 0x80-0x9F will diverge. Mitigation:
  the comparison will show it; the rule is the same for both.

## 8. Execution

Work follows the quota rules: deterministic - to the tools, sample-bounded - to the local model
(Muse) in a separate copy with an exact assignment, architecture, threads, and lifetime - Opus.

| Part | Executor |
|---|---|
| Merging rules in Python (`content.py`) and tests | Opus writes the rules and tests, Muse - the code following them |
| Mini ESM/ESP and mini BSA in the fixtures | Muse |
| `MwEsmReader` (subrecords, like `esm_reader.py`) | Muse following the Python sample |
| `MwContent` (merging, shared structure for threads), `MwCellSource` | Opus |
| `MwBsa`, `MwDataFiles` | Muse following the `bsa_reader.py` sample |
| Game start from ESM, the switch, the loading screen | Opus |
| `mw.verify_content`, `mw.verify_bsa` | Muse following the `mw.crawl` sample |
| Acceptance runs | tools; report - Muse based on facts, verification - Opus |
