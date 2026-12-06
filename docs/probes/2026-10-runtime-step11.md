# Runtime plan step 11: report

Date: 2026-10-13. Status: accepted by the owner on 2026-10-13. Specification: [2026-10-13-runtime-step11-sky-time-design.md](../design/2026-10-13-runtime-step11-sky-time-design.md).

On the island, game time now advances, the sun and two moons move, the sky, fog, sunlight and ambient light change with the time of day and the weather, and the weather is chosen by the cell's region; the sky is rendered from the game's own data the way OpenMW renders it.

## Time and weather

The starting values are taken from the ESM global variables: hour 9.00, day 16, month 7 (counting from zero, Last Seed), year 427, time scale 30 (30 game seconds per real second). Time advances on both maps (the island and interiors).

Settings: config/fallback.cfg, 492 settings (the "fallback=" lines from the OpenMW configuration, default values from Morrowind.ini). Morrowind.ini in runtime/mw or next to this folder takes precedence over the repository file; the owner's folder does not have one (log: ini=none).

Regions: 9 in Morrowind.esm (no other content in this run). A region's weather is chosen by a roll of 1..100 against its probabilities; every 20 game hours (the Hours_Between_Weather_Changes setting) regions pick again. A weather change is a transition in real seconds (1 / Transition_Delta: 66.7 s for Clear, 33.3 s for Thunderstorm and Blizzard).

A deliberate difference from OpenMW: the game starts in the weather of its first region right away (OpenMW starts with clear weather and transitions into the region's weather).

Log line on a change, example run: "weather region=bitter coast region from=Clear to=Cloudy hour=9.00".

There are ten weather types. Not part of this step: precipitation particles, thunder and lightning, wind, weather sounds.

Console commands: mw.time [hour=<h>], mw.timescale <n>, mw.weather [<id or name>], mw.verify_weather. Switches for verification runs: -MWHour, -MWTimescale, -MWWeather (game.py run --hour, --timescale, --weather).

## The sky

The Unreal sky on the island map (atmosphere, volumetric clouds) is removed at startup; Lumen GI is disabled on the island, and exposure is fixed at 1, as in the interiors from step 4 (the table colors reach the screen without corrections).

Built from Data Files: meshes/sky_atmosphere.nif (1 mesh, 32 vertices, 46 triangles), meshes/sky_night_01.nif (7 meshes, 186 vertices, 188 triangles), meshes/sky_clouds_01.nif twice (1 mesh, 65 vertices, 112 triangles; the second layer shows the upcoming weather during a transition), a quad for the sun (tx_sun_05.dds) and one quad for each moon (8 phase textures each, disc mask tx_mooncircle_full_m/s.dds). The startup log shows 10 textures loaded.

One material: /Game/World/Materials/M_MW_Sky (unlit, translucent, no fog), created by the editor script tools/ue/sky_material.py.

Rules ported from OpenMW (skyutil.cpp): vertex alpha of the dome, clouds and stars; cloud color = fog color + 0.13; cloud scrolling; rotation of the star dome; sun quad 450 units at distance 1000; moon size = 450 * size setting / 125; moon direction from its angle and axis offset; moon phase textures.

The sky follows the camera and is drawn behind the world (the domes are stretched to 6 km, the sun and moons stand at 5 km).

Fog: OpenMW's linear ground fog from View * (1 - depth) to View is approached with the same formula as the interior fog; View is the edge of the ring of loaded cells (2 cells, 234 m), not OpenMW's view distance. At fog depth 0.69 (Clear) the fog starts at 73 m.

Not done: sun glare and flare, cloud direction during a storm, sky underwater, sky in interiors.

## Comparison with the reference

Reference: tools/tes3tool/weather.py and sky_rules.py, written from the OpenMW sources (tag openmw-0.48.0, weather.cpp, sky.cpp, skyutil.cpp, skyutil.hpp). weather.py has 12 tests with values computed by hand.

C++ against Python on the fixtures, tolerance 1e-9: MwFallback, MwWeather (150 results: 10 weathers x 15 hours; 5 transitions; 16 sun states; 40 weather rolls; 13 transition steps), MwMoon (112 states), MwGameTime (7 cases), MwSkyRules (10 groups), MwWeatherDump, EsmWeather (GLOB, REGN, RGNN).

mw.verify_weather on the owner's settings: the game recorded a dump of its C++ calculations (492 settings); tools/tes3tool/weather_dump.py --compare: "weather dump: 0 differences".

Not verified: frame-by-frame comparison against OpenMW at the same hours and weathers (nobody ran OpenMW in this step).

## Frames

Frames are in runtime/cache/reports/s11c/<run>/, 14 camera angles per run: the 10 previous ones plus sky_east, sky_west, sky_up, sky_north. Runs with time stopped (--timescale 0): h0_Clear, h6.5_Clear, h12_Clear, h18_Clear, h22_Clear, and at 12 o'clock: Cloudy, Foggy, Overcast, Rain, Thunderstorm, Snow, Blizzard, Ashstorm, Blight.

What is visible in them:

- h12_Clear sky_up: blue sky, thin clouds, the sun's disc south of the zenith.
- h6.5_Clear sky_east: the sun low in the east, warm horizon, blue above.
- h19 (an earlier run) sky_west: the sun low in the west, warm fog color near the horizon.
- h0_Clear sky_north: stars, clouds, Masser (reddish, larger) and Secunda (smaller, brighter).
- h22_Clear town: dark, bluish light.
- h12_Rain town: darker and foggier than h12_Clear.
- The Ashstorm and Blight frames look like Overcast (see tech debt).

## Other

mw.walk: completed (15 steps of the route).

mw.fly, 3 runs: jerks 0, 1, 0; GPU averaged over the segment 5.5-9.8 ms (step 10: 7.3-14.6); mem_peak_mb 1782-1800 (step 10: 1786-1804); failed_cells=0, failed_meshes=0, failed_textures=0.

mw.crawl: cells=1134 failed=2 (ken's test hole, Magas Volar - the same two as in steps 5-10), no crash; median_ms=257 max_ms=475 (step 10: 209 / 377). The transition time is higher than in step 10; the cause has not been investigated (the sky is not built in interiors; machine load during the run was not checked).

Accelerated day: a run with --timescale 3000 (a game day in 28.8 real seconds), 9000 frames, about 100 real seconds: 5 weather-change lines in the log, one every 24 real seconds (20 game hours): Clear to Cloudy at hour 9.02, to Clear at 5.01, to Cloudy at 1.02, to Foggy at 21.00, to Cloudy at 17.02; exit code 0. The transition takes real seconds (66.7 s for Clear), so at such a time scale a new change arrives before the previous one finishes and gets queued. Nobody watched the movement of the sun and moons in this run: it is verified only by frames at fixed hours and by the fixtures.

pytest: 292 passed. UE MorrowindUE tests: 46 tests, 0 failed (new in this step: Fallback, Weather, EsmWeather, Moon, GameTime, WeatherArgs, SkyRules, WeatherDump).

## Step acceptance (section 4.2 of the specification)

| Item | Status |
|---|---|
| 1. mw.verify_weather: no discrepancies | done - 0 differences |
| 2. Frames of Seyda Neen at 6, 12, 18, 24 o'clock in clear weather and one frame of each weather at noon; comparison with OpenMW frames | done partially - frames captured (6.5, 12, 18, 22, 0 o'clock; all ten weathers at noon); 6.5 instead of 6 o'clock, 0 instead of 24; the comparison with OpenMW was not done |
| 3. Accelerated day: the sun and moons cross the sky, weather changes in the log | done partially - weather changes in the log every 20 game hours (5 changes in the run); nobody watched the movement of the sun and moons, only frames at fixed hours exist |
| 4. mw.walk, mw.crawl, mw.fly no worse than step 10 | done with a caveat - mw.walk completed; mw.fly jerks 0, 1, 0, GPU and memory no worse; mw.crawl: the same 2 failed interiors, no crash, but the median transition time is 257 ms against 209 ms (max 475 against 377), the cause has not been investigated |
| 5. Python and C++ tests pass | done - pytest 292 passed, UE tests 46 tests 0 failed |
| 6. The owner watches a full day and the weather in the game himself | accepted by the owner on 2026-10-13 |

## What remains open

- Acceptance item 6 is closed: the step was accepted by the owner on 2026-10-13.
- The comparison with OpenMW frames was not done.
- The fog is thick in every weather (it is supposed to hide the edge of the ring at 234 m); whether this is acceptable is for the owner to decide from the frames.
- The transition time in mw.crawl is higher than in step 10 (median 257 ms against 209 ms); the cause has not been investigated.
- The daytime sky in the frames looks paler than the sky color from the Clear weather table during the day (95, 135, 203); not investigated.
- Precipitation, thunder, wind, weather sounds (step 12 for sounds), sun glare, sky underwater: not done.
- Time and weather are not saved (roadmap stage 9).
- The run's content is only Morrowind.esm: 9 regions (Tribunal and Bloodmoon add 7 more - per the ESM inventory, not verified in the run).

## Tech debt

- Ashstorm and Blight have no settings in config/fallback.cfg (they are not in the OpenMW configuration). By the owner's decision of 2026-10-13, weather without settings looks like Overcast under its own name; the log warns "environment: no settings for Ashstorm, shown as Overcast" (and the same for Blight). Affected regions: Ashlands, Molag Mar, Red Mountain. To remove this: put Morrowind.ini in runtime/mw or add the sections to config/fallback.cfg.