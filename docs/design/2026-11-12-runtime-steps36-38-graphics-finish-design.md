# Steps 36-38: graphics to the end (distant view polish, water, grass and wind)

Date: 12.11.2026. Status: draft for the owner's approval.

## 1. Why

The graphics plan of 26.10 (`2026-10-26-graphics-pass-options.md`) is almost done: mods (A), lighting and atmosphere
(C+G), materials and parallax (D), distant view (B). The owner wants to close graphics entirely so we do not return
to it in the near term and move on to the gameplay side (magic, combat, saves). Remaining: the tails of step 35,
water (F) and vegetation (E).

## 2. Owner decisions (12.11.2026)

- Distant view polish: all three items.
- Water: everything matters - reflections, waves and foam at the shore, transparency and the bottom, the underwater
  view.
- Grass: dense, modern; our own, procedural (grass mods are not needed).
- Wind: trees and bushes sway slightly, stronger in a storm, driven by the weather.
- Frame budget: the picture matters more; the remaster flight no lower than 25 fps in the worst 2 s (was 30).
- Order: distant view polish, then water, then grass with wind.

## 3. General rules

- Everything new - only in the remaster preset. The classic stays as in step 35 (frames the same), except item 4.1,
  which only speeds the classic up.
- Each new thing is enabled by its own `mw.gfx.*` setting (-1 = follow the preset) and tuned by its own `mw.*`
  variables so the owner can choose from the frames.
- The executor (Strata) does the code, builds, runs and measurements per exact assignments in portions of 30-60
  minutes; Opus writes the assignments, checks the code and the frames.
- Before the frames - an engineering check for the owner that the effect actually reaches the frame (the lesson of
  step 33).
- One change - one A/B comparison on the same camera angles.

## 4. Step 36: distant view polish

1. **The classic does not build the distant layer.** Right now the distant land and silhouettes are built in the
   classic too (about 1-1.5 s of load time and 0.1 GB of memory), then hidden. Build them only when the preset or
   `mw.gfx.distant` enables them; if enabled later - build on the next entry into the outer world.
2. **Distant land brighter.** It is darker than the near one: the vertex color is the average texture color (which is
   below the frame average because of gamma and dark details) times VCLR, and the lighting of a transparent material
   is different. First measure: the average brightness of the near and distant land at the ring seam in one frame,
   without fog; then a correction (a multiplier or a color recalculation in linear space) so the difference at the
   seam is no more than 10%.
3. **Silhouette haze separately.** Variables `mw.distant.static_haze_scale` (silhouette haze multiplier relative to
   the land, default 1). Frames from the sea toward Vivec and from above at 1.0 / 0.7 / 0.5 - for the owner to pick.

Step acceptance: the classic is faster on load and the frames are the same; the seam between near and distant land
without a visible step; the chosen silhouette haze. Tests 0 failures.

## 5. Step 37: water

First an **inventory (W0)**: what currently draws the sea, the Balmora and Vivec canals, the lakes and interior water
(animatic water from the Water plugin of stage 2, `MI_Ocean*`, `M_InteriorWater`, underwater view
`MwInteriorEnvironment::SetUnderwater`), which of the items below already exist and are disabled, and what they cost.
Portions based on the inventory:

- **Reflections:** sky, shore and buildings in the water (Lumen reflections or screen-space for water, whichever is
  cheaper for the same look).
- **Transparency and bottom:** the bottom is visible near the shore, water darkens and changes color with depth; the
  canals are transparent.
- **Waves and foam:** foam along the shoreline and around the pilings; waves stronger in a storm and a thunderstorm
  (the weather wind of step 31), calmer in clear weather; almost no waves in the canals.
- **Underwater view:** color, fog and slight distortion underwater; no flash at the boundary when diving.

Not included: item buoyancy, currents, wave run-up breaking on the shore, rain ripples on the water.

Acceptance: frames of the sea, the Balmora canal, Vivec from the sea and underwater - for the owner; flight no lower
than 25 fps in the worst 2 s; classic unchanged.

## 6. Step 38: grass and wind

- **Procedural grass:** our own tufts (a few simple meshes with a transparent texture, made by us), placed on cell
  load according to the ground textures (LTEX): dense on green lands (Ascadian Island, the Broken Coast of the
  title), sparse or none on ash, rock, sand, roads and underwater. The "ground texture - grass look and density"
  table is a data file, edited without a build.
- The grass color adapts to the color of the ground under it so there are no green patches on brown ground.
- Grass only in the cells of the ring, fading out smoothly with distance (default about 60 m, configurable), no
  collisions, shadows depending on the measured cost.
- **Wind:** grass, trees and bushes sway via vertex displacement in the material; the strength comes from the weather
  (weak when clear, stronger in a storm and a thunderstorm), one shared wind variable per world. Trees and bushes are
  identified by model names (flora_*, plants), only the foliage and the top, the trunk near the ground stays still.
- Density and distance are the main budget levers: tuned so the flight stays no lower than 25 fps.

Not included: grass that the player tramples; flowers and mushrooms as pickable plants (those are game objects);
grass in the distant layer.

Acceptance: frames of Ascadian Island, the Broken Coast, Grazland and the ashlands with and without grass - for the
owner; wind on video or in a frame series; flight no lower than 25 fps; classic unchanged; when closing step 38 -
quests (359/3).

## 7. What the executor decides

The concrete engine techniques (water systems, the way grass is laid out - instanced meshes per cell or the engine's
procedural vegetation), the shape of the grass meshes and their textures, file names - decided on the spot, with a
justification in the portion report.
