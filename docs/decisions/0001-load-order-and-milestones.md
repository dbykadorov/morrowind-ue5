# ADR 0001: ESM load order and milestones (M0 → M0.5 → M1)

## Context

- We have a "honest world base": `runtime/mw` → Data Files, 3 BSA (assets are packed), 3 ESM (GOTY).
- Meshes/textures are taken from the BSA, not from Meshes/Textures folders (their absence is normal).
- The ESM load order determines which records "win"; getting the order wrong = "a world with an alternate reality".

## Decision

### Load order

The classic order for Morrowind (GOTY):

1. Morrowind.esm  
2. Tribunal.esm  
3. Bloodmoon.esm  

Later ESMs can override records from earlier ones. This order is recorded in `config/paths.example.json` as `source_esms`, so both the tools and UE read it the same way. Locally the same field is set in `config/paths.json`.

### Cache contract

In `runtime/cache/cells/*.cell.json` (and the `first.cell.json` stub), the `source_esms` field repeats the ESM order used when generating the cache. This way UE and the tools know which data set a cell came from.

### Milestones

- **M0 — environment ready**: `runtime/mw` on Data Files, scan (ESM/BSA) OK, config and load order fixed.
- **M0.5 — we can read BSA**: `tes3tool bsa-list`, `tes3tool bsa-extract`; we extract real files from the archive.
- **M1 — extract-cell → cell.json → UE cubes**: parse the ESM, write cell.json, UE loads and shows a placeholder (cubes).

The first binary after installing VS is a small tes3tool with BSA commands (list / extract), not UE and not an ESM parser. This quickly proves we can resolve `model_path` to mesh bytes, and after that extract-cell becomes meaningful.

## Consequences

- All scripts and the future tes3tool must take `source_esms` from the config into account when working with ESM.
- The cell.json cache always contains `source_esms` in the same order.
