# Runtime plan step 31: on-screen weather - precipitation and particles (graphics pass, step C, part 1)

Date: 03.11.2026. Status: decisions 1-6 approved by the owner in the 03.11.2026 discussion (based on Opus's proposals);
specification - pending owner review.

Basis: [graphics pass options](2026-10-26-graphics-pass-options.md) - order A -> C+G -> D -> B; step A
(mods as the base) - step 30, accepted 03.11.2026. Owner decision 03.11.2026: C+G is split into two steps - 31 (weather
precipitation and particles) and 32 (volumetric clouds, volumetric fog, god rays, color). Reference - OpenMW 0.48 (`sky.cpp`, `weather.cpp`,
`components/nifosg/particle.cpp`, `nifloader.cpp`).

## 1. What already exists

- **Sky and weather** (step 11): dome, stars, cloud layer with weather texture, sun, two moons; region weather
  (rolls by probabilities, transitions), light and fog colors per OpenMW formulas; lightning flashes and thunder sound, rain sound
  (`rain_loop_sound_id`). `Data/MwWeather.h` states explicitly: precipitation, wind, and storm direction are not ported.
- **NIF particle reading** (`Data/MwNif.cpp`): NiParticleSystemController, NiBSPArrayController, NiAutoNormalParticles,
  NiRotatingParticles and their data, NiGravity, NiParticleGrowFade, NiParticleColorModifier, NiParticleRotation,
  NiPlanarCollider are read, but no mesh is built from them: the world has no weather particles, no fire, no smoke (chimney smoke
  in the scene is explicitly skipped: `skip_models` in `config/scenes/vvardenfell.json`).
- **Weather settings** (`config/fallback.cfg`): `Weather_<weather>_Wind_Speed`, `_Using_Precip`, `_Max_Raindrops`,
  `_Rain_Diameter`, `_Rain_Entrance_Speed`, `_Rain_Threshold`, `_Rain_Height_Min/Max`, `_Storm_Threshold`;
  drop speed - `Weather_Precip_Gravity` (575). OpenMW's effect meshes are set in code (`weather.cpp` addWeather):
  Ashstorm - `meshes/ashcloud.nif`, Blight - `meshes/blightcloud.nif`, Snow - `meshes/snow.nif`, Blizzard -
  `meshes/blizzard.nif`.
- **Effect meshes** (Morrowind.bsa): `meshes/ashcloud.nif`, `meshes/blightcloud.nif` - 7 particle systems each
  (NiParticleSystemController + NiAutoNormalParticles + NiGravity + NiParticleGrowFade); `meshes/raindrop.nif` and
  `textures/tx_raindrop_01.dds` - a raindrop. Snow and blizzard (`snow.nif`, `blizzard.nif`) - Bloodmoon.

## 2. Goal and boundaries

In rain, thunderstorms, ash storms, blight, snow, and blizzard, precipitation is visible outdoors, as in OpenMW: drops at the wind angle,
ash clouds along the storm direction; they fade in and out smoothly with the weather transition. The "classic" preset - like
OpenMW 0.48; "remaster" - denser, softer, and with shelter under roofs.

Out of scope: volumetric clouds, volumetric fog outside storms, god rays, color (step 32); rain ripples on water (water step F);
the "cover your face from the storm" NPC animation (together with AI); trees swaying in the wind.

## 3. Owner decisions (03.11.2026)

| # | Question | Decision |
|---|---|---|
| 1 | What to draw particles with | own system: particles are simulated per NIF / OpenMW rules, drawn as camera-facing plane instances; one system for both presets, no Niagara |
| 2 | Scope | base - weather; world particles (fire, chimney smoke, steam) - as the last batch, if the system fits without rework, otherwise as a separate step |
| 3 | Classic | like OpenMW 0.48: drops pass through roofs, no water ripples, no face-covering |
| 4 | Remaster | more particles, soft edges near the ground and walls, in storms - volumetric fog density with the storm color; no rain under a roof (top-down height map of shelters) |
| 5 | Snow and blizzard | implement; verify with the `mw.weather snow` / `blizzard` commands on Vvardenfell, without acceptance screenshots |
| 6 | Acceptance | classic / remaster screenshots at 2560x1440: rain in Seyda Neen, thunderstorm on the coast, ash storm near Balmora, blight; flyover in rain and in an ash storm on remaster no lower than 45 fps in the worst 2 s; weather transition smooth |

## 4. Design

- **Particle system** (`World/MwParticles.*`, new): a component on the actor; stores particles (position, velocity, age,
  lifetime, size, color, rotation) and simulates them on the game thread per OpenMW `particle.cpp` rules: emitter
  NiParticleSystemController (birth rate, direction speed and spread, lifetime, birth volume),
  modifiers NiGravity (point and directional), NiParticleGrowFade, NiParticleColorModifier, NiParticleRotation,
  NiPlanarCollider; initial state from NiAutoNormalParticlesData. Rendering - one instanced plane mesh
  per system with a material rotated to face the camera (texture and transparency from NIF properties), no shadow.
- **Building from NIF**: the mesh builder, upon encountering NiBSParticleNode / NiParticleSystemController, creates a particle
  system instead of the (currently skipped) mesh; node transforms as for regular meshes.
- **Rain** (`sky.cpp` OpenMW): procedural emitter around the camera - a cylinder of diameter `Rain_Diameter`, height
  `Rain_Height_Min..Max`, `Max_Raindrops / Rain_Entrance_Speed * 20` drops per second, speed `Weather_Precip_Gravity`, tilt
  `atan(Wind_Speed / 50)`; a drop is the `raindrop.nif` mesh.
- **Storms and snow**: the weather effect mesh (`ashcloud.nif`, `blightcloud.nif`, `snow.nif`, `blizzard.nif`) follows the
  camera; in a storm it is rotated by the storm direction (`weather.cpp` calculateStormDirection: for ash and blight - from Red Mountain (25000,
  70000) toward the player in the ground plane), blizzard
  rotated as in Morrowind. Effect strength follows the weather transition factor (`Rain_Threshold`,
  `Storm_Threshold`), as in OpenMW.
- **Outdoors only**: no precipitation in interiors (and in quasi-exteriors - as in OpenMW).
- **Remaster**: particle count multiplier, soft particles (fade near scene depth), volumetric fog density in storms
  (color - the weather fog color); shelter: top-down height map around the camera (the scene is rendered top-down into a height texture as
  the camera moves), a particle below a roof is not drawn.
- **Toggles**: `mw.gfx.preset classic|remaster` (sets `game.py --preset`) and console variables per
  effect (`mw.gfx.rain`, `mw.gfx.storm`, `mw.gfx.particle_density`, `mw.gfx.soft_particles`, `mw.gfx.rain_occlusion`,
  `mw.gfx.storm_fog`) - for measuring per-effect cost individually.
- **Checks**: the `mw.particles` command (systems in the world, live particles, spawned per second, simulation time per frame);
  UE tests: emitter, modifiers, and initial state against numbers computed per OpenMW formulas for a fixture;
  rain - drops per second and tilt for the Rain and Thunderstorm weather settings.

## 5. Batches (preliminary)

1. Particle system: simulation per NIF / OpenMW rules, instanced rendering, building from NIF; `mw.particles`; tests.
   Trial on `ashcloud.nif` placed in Seyda Neen via the command.
2. Weather: rain (procedural emitter), storm and snow meshes behind the camera, storm direction, strength by weather transition,
   outdoors only; classic is done.
3. Remaster: density, soft particles, storm fog, shelter under roofs; `mw.gfx.*` toggles.
4. World particles (fire, smoke, steam) - if the system fits without rework (decision 2).
5. Screenshots, measurements, report.

## 6. Acceptance

- Classic: rain, thunderstorm, ash storm, blight, snow, blizzard visible outdoors and not visible in interiors; drops at the wind angle;
  storm clouds along the storm direction; weather transition smooth.
- Classic / remaster screenshots at 2560x1440 (rain in Seyda Neen, thunderstorm on the coast, ash storm near Balmora, blight)
  accepted by the owner.
- Flyover at 2560x1440 in rain and in an ash storm on remaster: no lower than 45 fps in the worst 2 s; the cost of each remaster effect
  measured separately.
- `game.py quests` (classic) - unchanged; UE tests and pytest pass without failures.
