# Runtime plan step 32: sky, light, and color (graphics pass, step C+G, part 2)

Date: 06.11.2026. Status: decisions 1-7 were adopted by the owner in the 06.11.2026 discussion (based on Opus's proposals), 8-9 are Opus's proposals;
the specification is awaiting the owner's review.

Basis: [graphics pass options](2026-10-26-graphics-pass-options.md) - order A -> C+G -> D -> B; the owner's decision of
03.11.2026 - C+G is split into step 31 (precipitation and particles) and step 32 (volumetric clouds, volumetric fog, light shafts, color).
Step 31 was accepted and merged on 05.11.2026 (91b75a9); the owner's verdict on its frames: "no wow effect, but I like the direction".
This wow is the goal of the step.

## 1. What already exists

- **Sky** (`World/MwSky.cpp`): a dome from `sky_atmosphere.nif` with a 6 km radius, stars, two layers of flat cloud planes
  `sky_clouds_01.nif` at 0.9 of the radius with weather textures and a transition between them, sun and moons as flat planes. All of them
  are drawn with the `M_MW_Sky` material with its own sort order.
- **UE Sky Atmosphere and Volumetric Cloud are removed**: `AMwSky::BeginPlay` deletes them from the map, the sun has
  `SetAtmosphereSunLight(false)`. Volumetric Cloud can work without Sky Atmosphere: the planet radius is taken from the component itself
  (`VolumetricCloudRendering.cpp:1749`).
- **Colors**: `Data/MwWeather` computes sky, fog, ambient, and sun colors from weather tables and OpenMW formulas, with
  sunrise, day, sunset, night phases and a weather transition. Sunset: `Weather_Sunset_Time` 18, duration 2 hours. Clear weather at sunset: fog
  255,189,157, sun 255,114,79, sky 56,89,129. Morrow at daytime: fog 128,19,19, sky 90,35,35.
- **Sun** (`MwWeather::SunOf`): moves from east to west, the disc and the light direction are computed from a single point
  `Sun.Position`, so they match; no trajectory fix is needed. Day lasts from 6:00 to `NightStart`, sun altitude at sunset:
  18:00 - about 25 degrees, 19:00 - about 13, 19:30 - about 6, 20:00 - horizon; at dawn it mirrors the same way, 6:30 - about 6.
  So a low sun means 19:00-20:00 and 6:00-7:00. Light of constant intensity `pi`, color from the tables.
- **Outdoor post-processing**: `APostProcessVolume` from `MwSky` - manual exposure 1, no Lumen (`GI None`), no color grading.
- **Presets**: `World/MwGfx` - `FSettings`, `ForPreset`, `Current`, console `mw.gfx.*`, `-MWPreset`; volumetric fog is enabled
  only in the storm (`MwWeatherEffects.cpp`). Effect measurement - `mw.gfx_ab`.

## 2. Goal and boundaries

In the remaster preset, sunrise and sunset deliver a wow: a low sun shines through volumetric clouds, shafts and air are visible, the color
is dense and contrasty, while it is still the strange Morrowind sky, not an Earth one. During the day, at night, and in bad weather the same
system runs, but the tuning and acceptance there are softer; the main thing is no breakage and smooth transitions.

The classic preset is not changed: no new components or settings in it.

Out of scope: depth of field in dialogs; Lumen outdoors (step D); new particle textures; the waterfall; blizzard and Solstheim;
water reflections (step F), except a check that the water is not broken; clouds in quasi-exterior locations (there is no sky there).

## 3. Owner's decisions (06.11.2026)

| # | Question | Decision |
|---|---|---|
| 1 | Main scene | sunrise and sunset, they get priority in tuning and acceptance |
| 2 | Sky color | Morrowind table colors, boosted by color grading; UE physical atmosphere is not enabled |
| 3 | Classic | not changed |
| 4 | Clouds | stock UE Volumetric Cloud, color and density from our weather |
| 5 | Order | first a probe of a single sunset, the rest only after the owner's wow |
| 6 | Budget | 30-45 fps, picture matters more than smoothness |
| 7 | Morrow | the redness is fixed in the remaster together with the color, tables and classic are not changed |
| 8 | Where to take the picture | dense stylization, not photorealism: a saturated, contrasty sunset in the table colors, without Earthly blueness |
| 9 | Ground lighting | can be changed in the remaster: cloud shadows on the ground are enabled, sun intensity and color go through `FMwSkyLook` |

## 4. Structure

- **Settings** (`World/MwGfx`): new fields `bVolumetricClouds`, `bLightShafts`, `bWorldFog`, `bGrade` and console
  `mw.gfx.clouds`, `mw.gfx.shafts`, `mw.gfx.world_fog`, `mw.gfx.grade` with values -1, 0, 1 following the step 31 pattern, so that
  `mw.gfx_ab` measures each effect separately. In classic all four are off.
- **Rules without drawing** (`Data/MwSkyLook.*`, new, no world dependency): by weather, its transition, and time of day
  returns `FMwSkyLook`: cloud coverage and density, their ambient color, sun intensity multiplier, shaft intensity, air fog density,
  color grading parameters. The table is defined for 10 weathers and 4 phases, values are blended with the same weights as the colors
  in `MwWeather`, so the weather and sunset transitions are smooth by construction. This is covered by tests.
- **Clouds** (`World/MwClouds.*`, new actor): creates a `UVolumetricCloudComponent` only when `bVolumetricClouds` is on and only
  outdoors, passes `FMwSkyLook` and the wind offset into the material parameters every frame. The sun becomes
  `SetAtmosphereSunLight(true)` only in the remaster: without this the clouds do not receive its light. Cloud shadows on the ground are enabled
  (`bCastCloudShadows`), this is part of the sunset picture.
- **Material and noise**: `M_MW_VolumetricCloud` is built by the script `tools/ue/cloud_material.py` following the pattern of
  `particle_material.py`. The noise is our own: `tools/ue/cloud_noise.py` computes a seamless volumetric texture (Perlin-Worley)
  and a 2D coverage map, the files are imported as assets. No third-party assets are taken.
- **Dome**: when clouds are enabled, the flat `Clouds` and `NextClouds` layers are not drawn, everything else stays as before.
- **Air and shafts**: the map's volumetric fog is enabled outside the storm too, with density from `FMwSkyLook`; the step 31 storm fog stays
  and gets the same rules. Shafts - sun scattering in the volumetric fog with cloud shadows; screen-space shafts
  (`bEnableLightShaftBloom`) are added only if the first one is not enough in the probe.
- **Color** (`World/MwSky.cpp`, post-processing): `FMwSkyLook` sets saturation, contrast, gamma, boost, color
  temperature, and glow on the same volume. Interiors are not changed.
- **Checks**: the `mw.sky_look` command logs the `FMwSkyLook` values and component state; `mw.npc_shot` gives frames,
  `mw.gfx_ab` gives cost, `mw.fly` gives movement.

### Risks the probe closes

1. **Translucency order.** The dome, sun, and moons are drawn translucent and may end up on top of the clouds. If so, in the remaster
   the dome is drawn as an opaque unlit surface, and the sun and moons are dimmed by the cloud density in their direction.
2. **Dome is close.** It is at 6 km, and clouds may extend beyond it. The clouds must be visible in front of the dome up to the horizon.
3. **Cloud lighting without atmosphere.** The color of a low sun is not computed on its own without Sky Atmosphere; the tables provide the color. The sunset must
   come from the table, not from physics. Verified on a frame.
4. **Ambient.** The Sky Light is a fixed cube, without real-time capture, because that is expensive. The cloud shadow
   is tinted with the color from `FMwSkyLook`.
5. **Water.** It may reflect the flat layers. If the disappearance of the layers is visible on the sea, it is recorded and handled at step F.
6. **Cost.** The estimate of clouds, shafts, and fog together at 3-6 ms GPU is an assumption, there is no measurement yet.

## 5. Portions

0. **Sunset probe.** A working branch, not for acceptance into code: clouds, shafts, and color grading with manual values via
   console variables, one location, clear weather. The Seyda Nin shore facing the sun, the start point is refined on the first
   frames. The owner gets 2560x1440 frames at full size: 18:00, 19:00, 19:30, 19:50, 6:30, with a comparison against the current
   sky, and the cost via `mw.gfx_ab`. No more than three rounds of frames for tuning.
   **Gate:** we proceed only on the owner's wow. If there is no wow, the step is revised together with the owner; one portion is lost.
1. **Clouds for all weathers.** `Data/MwSkyLook`, the actor, material, noise, dome, full day and weather transitions; tests of the rules.
2. **Air and shafts.** Volumetric fog outside the storm, shafts, seam with the storm fog.
3. **Color.** Color grading for all phases and weathers, Morrow.
4. **Acceptance.** Frames, measurements, fly-throughs, quests, report `docs/probes/2026-11-runtime-step32.md`.

## 6. Acceptance

- **Main**: the owner's wow on full-size sunset and sunrise frames and in motion: two frames a minute apart, the clouds
  have shifted. Green tests and numbers do not replace this item.
- Classic / remaster frames 2560x1440: sunset and sunrise at Seyda Nin, sunset at Balmora, day and night in clear weather, rain,
  thunderstorm, ash storm, Morrow. Accepted by the owner.
- Classic: `ForPreset` turns all four effects off, a test pins this; when launched in classic there is no cloud component
  (check `mw.sky_look`).
- Transitions: weather and sunset transitions are smooth within one run, no jumps in consecutive frames or in the `mw.sky_look` values.
- Level change: `mw.start_test` and outdoor - interior - outdoor transitions without crashes. In interiors there is no cloud component.
- Motion: clouds do not flicker and leave no trails on `mw.fly short`.
- Cost: each effect measured with `mw.gfx_ab`, the remaster in a sunset fly-through and in an ash storm is no lower than 30 fps in the worst 2 s.
  The 45 fps target of step 31 does not apply here per decision 6. Video card memory no higher than 16 GB, check it first.
- `game.py quests` (classic) - the same 359 PASS and 3 FAIL, a full run may be accepted by accepting this specification;
  UE tests and pytest without failures.
