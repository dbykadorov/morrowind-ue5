# Runtime plan step 29: the Tribunal and Bloodmoon expansions

Date: 03.11.2026. Status: approved by the owner on 03.11.2026 (decisions 1-4 on the Opus proposals).

Basis: the graphics pass ([options](2026-10-26-graphics-pass-options.md), step A "mods as the base"). Community mods
are built for the full version: `Patch for Purists.esm` and `Lake Fjalding Anti-Suck.ESP` from MOP require the master
files Morrowind.esm + Tribunal.esm + Bloodmoon.esm. Owner decision 03.11.2026: the expansions come as a separate
step before the mods; Solstheim is discussed after this step. Reference: OpenMW 0.48.

## 1. What already exists

- **Loading multiple ESMs** (step 6): `-MWContent` with load order; in step 6 the game started in Seyda Neen on
  Morrowind + Tribunal + Bloodmoon and completed an interior crawl (1559 cells of the island, 1328 interiors). Meshes
  and textures of the expansions are read from their BSAs (steps 7-8).
- **Dialogue merging** following the OpenMW rules (PNAM/NNAM chains, `esmstore.cpp`): in C++ (`Data/MwDialogue.cpp`)
  and in the Python reference (`tools/tes3tool/dialogue.py`, `DialogueStore.from_esms`).
- **Global scripts** (`StartScript`, steps 24-25) - present.

What is missing:
- `config/paths.json` without `content_files`: by default the game loads only Morrowind.esm; everything after step 6
  (dialogues, journal, start after character creation, 340 PASS quests) was verified on a single file.
- The game does not run the expansions' startup scripts (SSCR records): Tribunal - `TribunalMain`, `MarkTRStartScript`,
  `TribFabAttackCheck`; Bloodmoon - `BMStartUpScript`. Morrowind.esm has no SSCR records.
- The quest tools and the Python reference (`quest_survey.py`, `quest_routes.py`, `mwinterp.py`, etc.) read the first
  ESM from `source_esms`.
- The `vvardenfell` scene (`cells: all_exterior`) with three ESMs would also capture the Solstheim island cells
  (150 LAND records from Bloodmoon).

Expansion size: Tribunal - 121 cells (Mournhold - interiors), 893 topics, 6757 lines, 263 scripts; Bloodmoon -
276 cells, 150 LAND (Solstheim), 860 topics, 6504 lines, 336 scripts. The expansions also modify shared Morrowind
topics.

## 2. Goal and boundaries

By default the game loads Morrowind + Tribunal + Bloodmoon, like the full version in OpenMW: dialogues, journal,
scripts and quests work on the merged data; Mournhold is accessible (interiors). The "Morrowind only" preset remains
(config); it is the comparison baseline.

Out of scope: Solstheim exterior (separate discussion after the step), mods (step A of the graphics pass), new game
systems for the expansion quests (combat, AI, etc. - quests missing them stay in the table with the reason).

## 3. Questions for the owner

| # | Question | Opus proposal |
|---|---|---|
| 1 | Solstheim cells in the scene before its step | Do not include: `all_exterior` takes only cells that Bloodmoon does not have as new ones (the Vvardenfell grid); teleport / `coc` to Solstheim reports "not in scene" |
| 2 | Expansion startup scripts | Run them, like OpenMW (SSCR on a new game): the Dark Brotherhood attacks while sleeping, joining Bloodmoon - this is full-version behavior |
| 3 | Quests | Layer 1 survey and routes on the three ESMs; `game.py quests` on the full version - a new baseline. Acceptance: every Morrowind quest that was PASS and became not PASS is explained by a change in the expansion data; expansion quests - in the table |
| 4 | "Morrowind only" preset | `content_files` in the config; three ESMs by default; a "Morrowind only" quest run - on request, not in every acceptance |

## 4. Design

- **Config**: `content_files: ["Morrowind.esm", "Tribunal.esm", "Bloodmoon.esm"]` by default (`paths.example.json`,
  `game.py`); archives - the BSAs of these files, as now.
- **Startup scripts**: on a new game (and after a world reset via `mw.quest_batch`) the global scripts from the SSCR
  records of all files in load order are started (OpenMW `MWScript::GlobalScripts::addStartup`, `esmstore`).
- **Scene**: island cell filter per decision 1; the interior index - all interiors of all files (Mournhold).
- **Python**: a shared load-order loader for the tools (all of `source_esms`), a reference for dialogues and scripts
  on the three files; the layer 1 survey and routes are rebuilt.
- **Checks**: loading and load time of the three ESMs, start after character creation, interior crawl (`mw.crawl`),
  journal (`mw.journal_test`), ring quest (`mw.ring_quest_test`), Mournhold by name, `game.py quests`.

## 5. Batches (tentative)

1. Default config, Solstheim cell filter, SSCR startup scripts; checks for loading, start, crawl, journal, ring,
   Mournhold.
2. Python: load order for the tools, reference for dialogues and scripts on the three files; tests.
3. Layer 1 survey and routes on the three files; `game.py quests`; analysis of every Morrowind quest that changed
   PASS.
4. Step report.

## 6. Acceptance

- Default game on the three ESMs: start, interior crawl and journal without new errors; Mournhold opens.
- The expansions' startup scripts are run (a line in the game journal); their actions do not break the start.
- `game.py quests` on the three ESMs: table, every lost Morrowind PASS explained.
- Frame rate and flight no worse than step 28 (the expansions add no Vvardenfell cells, apart from edits).
