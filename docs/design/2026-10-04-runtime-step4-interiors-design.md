# Runtime plan step 4: interiors, light, doors

Date: 2026-10-04. Status: approved by the owner; implementation - report `docs/probes/2026-10-runtime-step4.md`.

Basis: [ADR 0002](../decisions/0002-runtime-loading.md), step 4 in the master plan,
probe P5 in the [step 1 report](../probes/2026-10-runtime-step1.md), [step 3 specification](2026-10-04-runtime-step3-exterior-design.md).

## 1. Goal and scope

Through a door you can enter any `Morrowind.esm` interior and exit back. An interior has the cell's light and its
sources' light, and water in flooded cells. Any cell can be reached by name. The island's lanterns also shine.

In scope for the step:

- cache of all 1134 interiors;
- interior map with environment from cell data: ambient, sunlight, fog;
- source light (`LIGH`) in interiors and on the island: radius, color, flicker, pulse;
- doors: gaze targeting, label, transition with the E key;
- water in interiors;
- transition by name: `mw.coc`, argument `-MWStart`, window with list and search.

Out of scope for the step:

- walking and collision (step 5); collision exists only for doors, for gaze targeting;
- locks, keys, traps, and door scripts;
- day/night cycle, weather;
- sounds, particles, mesh animation (fire, water in meshes);
- actors and creatures.

## 2. Owner decisions (2026-10-04)

| Question | Decision |
|---|---|
| Where the interior is built | Separate map `/Game/World/Interior`; transition through a door - map change under a loading screen |
| How to pass through a door | A door under the crosshair within 3 m is labeled, E key - transition |
| Light | As in OpenMW: radius and color from the record, falloff and brightness by its formulas, cell ambient, cell fog; flicker and pulse included |
| Island lanterns | In scope for the step |
| Water in an interior | Its own plane with a water material; the Water plugin is not created at runtime (probe P4) |
| Transition by name | `mw.coc`, argument `-MWStart`, window with list and search |
| Acceptance | Six interiors on screenshots and by eye, automatic traversal of all interiors |

## 3. Data

### 3.1. Cell document v3

The cell format is raised to 3. The v2 fields remain. New fields:

| Field | Where | Description |
|---|---|---|
| `interior` | cell | `null` for an island cell. For an interior - an object: `name`, `ambient` (RGB 0-1), `sunlight` (RGB), `fog_color` (RGB), `fog_density`, `water_height` (Morrowind units) or `null` |
| `light` | reference | only for a reference to `LIGH`: `radius` (Morrowind units), `color` (RGB 0-1), `flags`: `negative`, `flicker`, `flicker_slow`, `pulse`, `pulse_slow`, `off_by_default` |
| `door` | reference | only for a reference with a destination point: `pos`, `rot` (as for a reference), `cell` - interior name or `null` for the island |

- For an interior, `grid` equals `null`, `land` equals `null`.
- A reference to `LIGH` without a model is no longer skipped: it provides only light. The `no_model` skip rule
  remains for the other types.
- `LIGH` flags are taken from the `LHDT` record; color - from its RGBA, alpha is not used.
- The interior environment is taken from the cell's `AMBI` and `WHGT` (or `INTV`). The cell's water flag (`DATA`,
  bit 0x02) decides whether there is water: without the flag `water_height` equals `null`.

### 3.2. Files and index

- An interior lives in `cells/interior/<key>.cell.json`. The key - the cell name in lowercase, characters outside
  `[a-z0-9]` replaced with `_`, plus the first 8 characters of the SHA-1 of the original name: names with commas
  and spaces will not collide.
- The scene description (`scenes/<name>.json`) gets an `index` field:
  - `interiors` - list of `{"name", "file"}` for all interiors;
  - `exterior_names` - list of `{"name", "grid"}` for named island cells; for a name spanning several cells the
    first one by grid order is taken, just as `coc` in the original places the player at the first one found.
- The `vvardenfell` scene takes all interiors (`"interiors": "all"` in the scene config). The `seyda_neen` scene -
  without interiors, except those listed explicitly (for quick tests: Census and Excise Office).
- Interior models and textures are converted with the same pipeline. Expected around 3000 models; exact numbers -
  in the report.

### 3.3. Porting rules from Python

As in steps 2 and 3: rules that exist in both Python and C++ are checked against Python reference values:
interior file key, light color and radius conversion, door destination point conversion to UE coordinates.

## 4. Architecture

### 4.1. Interior map

- The `/Game/World/Interior` map in git: no sky, sun, atmosphere, clouds, ocean, or height fog of the island.
  It has a directional light, uniform skylight (`SkyLight` of constant color), and height fog, all three without
  values from data: they are set by code.
- On entry the code sets:
  - skylight color = cell ambient;
  - directional light = cell `sunlight` (in Morrowind interiors it shines from above, as in OpenMW);
  - fog = `fog_color`, density from `fog_density` by the OpenMW formula, converted to UE fog parameters.
- Both maps use one game mode, cell loader, and pawn. The game mode decides from the start data what to load:
  the island ring (step 3) or a single interior cell.

### 4.2. Light

- A Morrowind source - `UPointLightComponent` in the cell actor, at the reference position.
- Falloff radius = `radius` in cm. Brightness and falloff - by the OpenMW formula (`components/sceneutil/lightmanager`,
  default falloff settings), the conversion coefficient to UE units is tuned once on screenshots of Vassamsi Grotto
  and the Seyda Neen office and recorded in the report. Negative light dims, as in OpenMW.
- Flicker and pulse - by the OpenMW formulas (`components/sceneutil/lightcontroller`): one brightness function of
  time, called by the cell tick for its sources.
- `off_by_default` - the source is not created.
- Shadows:
  - probe at the start of the step: MegaLights UE 5.8 on Vassamsi Grotto and on the island ring with lanterns;
  - if the probe is positive - shadows for all sources via MegaLights;
  - otherwise shadows only for the nearest 8 sources, the rest without shadows. The number - a console variable.
- Island lanterns: the same code in the ring cells. By day they are barely visible; frame cost is checked on the
  flyover.

### 4.3. Doors

- A door mesh with a `door` field is placed as a separate component, not in the shared `ISM` of the mesh. It has
  simple collision: a box over the mesh bounds, trace channel "queries only". No Chaos cooking.
- The pawn traces a ray from the camera 3 m every frame. If it hits a door - the HUD labels the target: the
  interior name or the island cell name at the destination.
- E key: the game mode saves the target (map, cell, position, rotation) in `UMwGameInstance` and opens the
  needed map. The new game mode reads the target from there, loads the cell or ring, and places the pawn at the
  destination point.
- A door without a destination point (interior room doors) is not labeled and does not open.

### 4.4. Water in an interior

- If `water_height` is not `null`, the cell gets a plane at that height sized to the cell bounds with a margin,
  with the `M_InteriorWater` material (in git): color and transparency like the island ocean, highlights, no waves.
- Camera below the water level - underwater fog post-processing (`PostProcessVolume` of the interior map,
  enabled by code).

### 4.5. Transition by name

- `mw.coc <name>` and `mw.coc <x> <y>`: the name is searched in the index case-insensitively, interiors first,
  then island names; further as a door transition. The pawn stands at the cell center: in an interior - at the
  center of its objects' bounds, on the island - at the cell center at a height above the landscape.
- `-MWStart=<name>` or `-MWStart=<x>,<y>`: the same at game launch.
- F2 opens a window (Slate, no assets): a search field and a cell list, filtered by substring;
  Enter or double-click - transition. Esc closes the window.

### 4.6. Lifetime

- On a map change the world is destroyed entirely. The loader and ring are created anew, the mesh and texture
  cache does not survive a map change. Re-entering the same cell builds it again (ADR 0002: a cell is built on
  every entry).

## 5. Errors and reporting

- Unknown name in `mw.coc` or `-MWStart`: message to the console and log, the game stays in place (at startup -
  Seyda Neen).
- Door to a cell not in the index: label "unknown cell", E does nothing, warning to the log.
- The loading summary line gets `lights=` and `doors=`.
- `mw.stats` prints the number of sources, shadows, and the current cell name.

## 6. Verification

### 6.1. Automated tests

- Python: v3 document (environment, light, door) on cells from the game data, including Vassamsi Grotto and the
  Seyda Neen office; interior file key; index; a light reference without a model is not skipped.
- C++: v3 parsing; key, light, door reference values; flicker and pulse formula (values from the Python
  reference); loading an interior cell from fixtures with a source and a door; search in the index.

### 6.2. Acceptance run

On the owner's machine in a packaged build:

1. The `vvardenfell` cache build with interiors passes. The report has time, size, model count, exceptions.
2. The MegaLights probe and its decision (section 4.2).
3. Screenshots of six interiors:
   - Vassamsi Grotto (water, light);
   - Seyda Neen, Census and Excise Office;
   - a daedric ruin;
   - a tomb;
   - a dwemer ruin;
   - a Vivec canton.

   Each shows source light and ambient. For Vassamsi Grotto - a view from under the water.
4. The `mw.crawl` command traverses all interiors in the index. Each loads without errors. The report has load
   time (median, maximum) and the error list.
5. The `mw.door_test` command: island near the office - door - office - door - island. The pawn stands twice at
   the destination point; the log has both cells and coordinates.
6. The step 3 `mw.fly` flyover with lanterns: hitches and GPU time no worse than step 3 (0-3 hitches up to 55 ms,
   GPU 8-15 ms per segment).
7. Python and C++ tests pass.
8. The owner walks through doors and looks at interiors himself.

## 7. Risks

- Hundreds of sources on the island ring may raise frame time. Mitigation: MegaLights or a shadow limit;
  if that does not help - the island lanterns are disabled by a console variable, the decision is the owner's.
- The OpenMW brightness formula in UE units may produce interiors that are too dark or overexposed. The
  coefficient is tuned on two interiors; if it does not fit the rest - that goes in the report, not per-cell
  fitting.
- Around 3000 interior models - more than on the island. The conversion threshold is the same: more than 5%
  errors - stop for the owner's decision.
- A map change at every door costs map load time. If a transition takes longer than 3 s, it goes in the report.
