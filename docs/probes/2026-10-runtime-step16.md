# Runtime plan step 16: report

Date: 2026-10-18. Status: accepted by the owner on 2026-10-18. Specification: [2026-10-18-runtime-step16-interior-light-design.md](../design/2026-10-18-runtime-step16-interior-light-design.md). Plan: 220-runtime-step16-interior-light.md.

Commits for runtime/step16: 4ff6cb7 spec and plan; b0e21e4 mw.Light.Look, interiors under Lumen GI with an ambient cubemap fill, mw.light_views; 07b5d2b MegaLights in interiors, the model of a light casts no shadow and stays out of ray tracing; affb196 actors back in ray tracing.

Interiors are now rendered with reflected Lumen light, with a cell environment that holds the fill light not darkened by Lumen, and with shadows from every light source (MegaLights), while dark places stay dark by the ESM's intent; actors take part in ray tracing for the first time; the OpenMW look remains in a single console variable.

## Owner decisions

The owner's answers to four questions (2026-10-18).

- 1: look - Unreal with a Morrowind mood (Lumen GI, cell environment colors and fog preserved), the OpenMW look as a toggle.
- 2: shadows - MegaLights again, only in interiors, with a candle fix, falling back to the 8 nearest if worse than the threshold.
- 3: actors back in ray tracing everywhere.
- 4: acceptance (section 4 of the specification) by before/after frames of six interiors, GPU within +3 ms, three short mw.fly, no full runs.
- After task P: the fill light scale stays at 1.6 - tombs and Dwemer ruins deliberately keep their dark ESM environment (0.039); light sources provide the effect in dark places.

## Why interiors were dark

This was chosen at step 4: Lumen GI in interiors is off (with GI everything outside source radii became black, Lumen overrides the sky light carried by the environment), exposure fixed at 1, brightness as in OpenMW; shadows from the 8 nearest sources, MegaLights off after the delays when they were enabled from ini.

## Look

- mw.Light.Look 0 = the OpenMW look of step 4, 1 = the Unreal look (default). Fill solutions tried: Lumen sky light leak, ambient cubemap (post-process ambient cubemap tinted by the cell environment), shadowless fill light; auto-exposure was also tried. Chosen: ambient cubemap x1.6, exposure fixed at 1, sky light preserved. The leak and the fill light made dark cells even darker; auto-exposure made Adanumuran darker (mean 20.4 versus 26.2).
- mw.light_views: six interiors x two cameras (start, light), frames and GPU for each look: Seyda Neen, Census and Excise Office; Vassamsi Grotto; Adanumuran; Balmora, Eight Plates; Arkngthand, Cells of Hollow Hand; Andrano Ancestral Tomb.
- Muse did 8 rounds against a limit of 4, and it cannot see images: it evaluated frames by brightness statistics; the visual assessment was given by the controller and the owner.

## Shadows

- MegaLights are enabled when applying an interior with look 1, off outside (there the 8 nearest); mw.Light.InteriorMegaLights 0 gives the 8 nearest in interiors too.
- The model of a light source (candle, lantern, brazier) casts no shadow and is excluded from ray tracing: MegaLights shadows go through ray tracing, which ignores the casts-shadow flag. Cost: a small item is not visible in Lumen reflections.
- MegaLights GPU versus the 8 nearest: worst +0.83 ms (Vassamsi start), mean +0.34 ms. Short flights 0, 0, 0; no delays when entering interiors and when leaving them.

## Actors in ray tracing

- The runtime skeletal mesh builder since step 13 put all sections out of ray tracing, so actors were never in the ray tracing geometry: the step 15 component fix (1b8a9d6) changed nothing, and therefore the flight stutters did not depend on it. Now both flags are enabled.
- Short flights: stutters 2, 0, 2 (a 308.6 ms stutter at the start of the first run of a fresh package - graphics pipeline state compilation; two stutters of 52.9 and 54.1 ms of the same shape as the unexplained stutters of step 15).

## Frames and GPU

- GPU of the final build (mw.light_views, look 0 versus look 1, ms): office start 4.35 -> 5.48; office light 3.64 -> 5.14; vassamsi start 3.17 -> 5.84; vassamsi light 3.14 -> 5.50; adanumuran start 3.11 -> 5.29; adanumuran light 3.09 -> 5.59; eight_plates start 2.92 -> 4.88. All within +3 ms.
- Frames: runtime/cache/reports/s16_r/<view>_<shot>_0.png (OpenMW look) and _1m1.png (final look). By eye (controller): the office and Adanumuran read better (stone and wood, more contrast), in the tomb real shadows are visible on the walls from its braziers, dark places stay dark; the change is moderate, not dramatic. The owner accepted the frames on 2026-10-18.
- Tests: pytest 462 passed; UE tests 63, 0 failed.

## Execution

- Muse, with logs and intermediate checks every 10 minutes: task P, task M, task R. Counter measurements from the owner's local output: P sample-04 partial (rounds above the limit), M sample-05 pass.
- Controller: specification, plan, task texts, reviews, merges, frames and their assessment.

## Step acceptance

| Item | State |
|---|---|
| 1. Before/after frames of six interiors | done; the owner accepted the frames |
| 2. Interior GPU within +3 ms | met (worst +2.67 ms) |
| 3. Three short mw.fly | stutters 2, 0, 2 (the start one - graphics pipeline state compilation; the middle stutters are of the same kind as on step 15, open) |
| 4. Tests pass | met |

## What remains open

- Flight stutters (medium priority): the start one (graphics pipeline state cache) and the middle ones (cause not established); whether actors taking part in ray tracing adds its own stutters is not proven (task M short flights 0, 0, 0 versus 2, 0, 2).
- Brighter interiors in the Unreal look would require brighter and warmer sources and soft exposure - this departs from the OpenMW look; not done.
- Light source items are not visible in Lumen reflections.
- Blight is silent without Bloodmoon.esm (low priority).
