# Runtime plan step 11: time, sky, and weather

Date: 2026-10-13. Status: approved by the owner on 2026-10-13.

Basis: roadmap, stage 8, owner decision "sound and sky
first". Stage 8 is split into two steps: step 11 - time, sky, weather (this document); step 12 - sound (a separate
specification). The behavior reference is OpenMW (`apps/openmw/mwworld/weather.cpp`, `mwrender/sky.cpp`).

## 1. Goal and scope

Right now the island map (`/Game/World/Exterior`) keeps Unreal's static sky: the sun stands still, time does not
advance, there is one weather type, and fog is configured once (step 3). After this step, in-game time runs, the sun
and moons move, the colors of the sky, fog, sun, and ambient light change with time of day and weather, and weather
is chosen per cell region.

In scope for this step:

- game time: hour, day, month, year, and time scale from GLOB records (`GameHour`, `Day`, `Month`, `Year`,
  `Timescale`); time runs both on the island and in interiors;
- weather settings (in the original - the `[Weather]` section of `Morrowind.ini`, which does not exist in
  `runtime/mw`) - from a settings file in the repository;
- cell region (the cell's RGNN subrecord) and the region's weather probabilities (REGN record);
- 10 weather types: sky, fog, ambient light, and sun colors for dawn, day, dusk, and night, with smooth
  transitions across time of day and between weather types;
- sky: a dome colored from the table, a cloud layer with the weather texture (`tx_sky_*.dds`), a sun disc, two moons
  with phases, stars at night;
- fog range per weather (`Land_Fog_Day_Depth`, `Land_Fog_Night_Depth`) within the ring of loaded cells;
- commands: `mw.time hour=<h>` (set the hour), `mw.timescale <n>`, `mw.weather <type>` (switch weather immediately),
  `mw.verify_weather` (cross-check tables and calculation against the reference);
- a status line in the log on weather change: `weather region=<id> from=<type> to=<type> hour=<h>`.

Not in scope for this step: weather and ambient sounds (step 12), rain, snow, ash, and blight particles, lightning
and thunder, weather effects on characters and speed, sleeping and waiting, a calendar in the interface, saving time
and weather (stage 9), sky in interiors (their light and fog still come from the cell record).

## 2. Owner decisions (2026-10-13)

| Question | Decision |
|---|---|
| Order within stage 8 | Sky and time first (step 11), then sound (step 12) |
| How to draw the sky | Like Morrowind and OpenMW: dome, clouds, sun, moons, and stars from game data, colors from the weather tables; the Unreal sky (atmosphere, volumetric clouds) is removed |
| Weather scope | All 10 types with region probabilities and transitions, without precipitation particles |
| Weather settings | A file in the repository, `config/fallback.cfg`, with Morrowind default values (from `vendor/OpenMW/openmw.cfg`); a `Morrowind.ini` in `runtime/mw`, if the owner places one there, takes precedence |
| Start time | As in the ESM (GLOB records), time scale from GLOB |

## 3. Structure

### 3.1. Data

- `MwEsmParse`: GLOB records (name, type, value) and REGN (identifier, 8 or 10 weather probabilities); the island
  cell's RGNN subrecord.
- `Data/MwFallback`: reading `fallback=<key>,<value>` lines and the `[Weather]` section from `Morrowind.ini`.
- `Data/MwWeather`: pure functions - weather table from settings; share of dawn, day, dusk, and night by hour; colors
  by hour; blending two weather types; choosing the next region weather by probabilities and a random number; sun and
  moon positions, moon phase by day.
- `Data/MwGameTime`: hour, day, month, year; time step by real seconds and scale.

### 3.2. World

- Time and weather live in `UMwGameInstance` (they survive map changes).
- Sky actor on the island map: dome, clouds, sun, moons, stars - meshes from NIF (`meshes/sky_*.nif`) and textures
  from data, unlit materials. Each frame it sets colors, direction, and color of the sun (`DirectionalLight`), the
  ambient light color (`SkyLight`), and fog color and range.
- Interiors: time runs, sky and weather are not shown.

### 3.3. Performance

The sky is a few meshes and a material parameter update once per frame. The `mw.fly` flyover must not get worse.

## 4. Verification

### 4.1. Automated tests

- Reference - a port of the `weather.cpp` calculations to Python (`tools/tes3tool/weather.py`), fixtures derived from
  it (`tests/runtime_fixtures.py`): colors and fog range for each weather type at 8 points of the day, blending,
  sun position, moon phases, weather choice by probabilities.
- GLOB, REGN, RGNN, and the settings file - cross-check C++ against Python on the owner's data (`mw.verify_weather`)
  and on fixtures.

### 4.2. Acceptance run

1. `mw.verify_weather`: no discrepancies.
2. Frames of Seyda Neen at 6, 12, 18, and 24 o'clock in clear weather, plus one frame of each weather type at noon;
   comparison with OpenMW frames at the same hours and weather (done by the owner, or by Opus if OpenMW runs without
   involvement).
3. Accelerated day (`mw.timescale`): the sun and moons cross the sky, weather changes are visible in the log.
4. `mw.walk`, `mw.crawl`, `mw.fly`: no worse than step 10, accounting for variance.
5. Python and C++ tests pass.
6. The owner personally watches a full day and the weather in game.

## 5. Risks

- Brightness. Unreal lighting and Morrowind colors are on different scales; interiors were already tuned (step 4).
  Mitigation: the same agreement as for interior light; cross-check by frames, discrepancies go into the report.
- Shadows and night. At night there is no sun; light comes from the moons and ambient light; sun shadows at dawn are
  long. Mitigation: as in OpenMW (one directional source, at night its color is `Sun_Night_Color`).
- Sky materials. So far materials were taken from the library (`MwMaterialLibrary`); the sky needs transparent,
  unlit materials. Mitigation: add them to the library, verify in the packaged build.
- The step 3 fog covered the edge of the cell ring. Per-weather fog range must not reveal the edge. Mitigation: the
  range is limited by the ring, as it is now.

## 6. Execution

The local model's window is currently 32768 tokens, response up to 8192: Muse tasks are one file with a test each.

| Part | Executor |
|---|---|
| Inventory of SOUN, SNDG, REGN records (Python) - groundwork for steps 11 and 12 | Muse, checked by Opus |
| `MwFallback`: settings reading and test | Muse, checked by Opus |
| GLOB, REGN, RGNN in `MwEsmParse` and tests | Muse, checked by Opus |
| `weather.py` (reference) and `MwWeather`, `MwGameTime` | Opus; separate pure functions - Muse |
| Sky actor, materials, light, fog, commands | Opus |
| Runs; report - Muse based on facts, checked by Opus | Opus |

## 7. Tech debt

- **Ash storm and blight without settings** (owner decision 2026-10-13). `config/fallback.cfg` has no
  `Weather_Ashstorm_*` or `Weather_Blight_*` sections (they are not in `openmw.cfg` from `vendor/OpenMW`). Until the
  owner's `Morrowind.ini` appears in `runtime/mw`, weather without settings looks like Overcast under its own name;
  the substitution is visible in the log and in the `Substitute` field of the weather table. Affected regions:
  Ashlands, Molag Mar, Red Mountain. Resolve: place `Morrowind.ini` in `runtime/mw` (it takes precedence over the
  repository file) or add these sections to `config/fallback.cfg`.
