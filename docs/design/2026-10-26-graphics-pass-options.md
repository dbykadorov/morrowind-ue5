# Graphics and visual approach: options (draft)

Date: 2026-10-26. Status: direction chosen by the owner on 2026-10-26 (see "Owner decisions"); step specifications - one at a time.

Basis: roadmap, section 3.4 (after quest verification automation - graphics); backlog, sections 1-3 (visuals, mods, AI upscalers).

## What we already have

Lumen (global illumination, reflections), virtual shadow maps (VSM, 164 m ring), MegaLights in interiors (step 16),
sky, weather, day/night cycle (step 11), TSR. Assets are the original Morrowind textures and meshes from the player's
files. The owner's machine: RX 7600 XT 16 GB, Threadripper 7970X; a short flight currently costs 16.8 ms per frame.

Conditions that do not change: Bethesda assets are not redistributed in modified form - improvements are built on the
player's machine from their own files or from mods the player installs themselves; no DLSS (TSR).

## Options (estimates in steps of the previous scale)

| # | What | What the player sees | Cost | Risk |
|---|---|---|---|---|
| A | Mods as a base: reading `openmw.cfg` (data folders, plugins), a trial run on popular mesh and texture packs | The community's "modded" Morrowind right away: clean meshes, high-resolution textures | 1-2 | pack formats (BC7, normals `_n`, new NIF blocks); the player installs mods themselves |
| B | Long-range view: distant cells simplified (HLOD / World Partition), like MGE XE | An island to the horizon instead of fog | 3-4 | memory and load time; generating distant meshes on the player's machine |
| C | Light and atmosphere: volumetric clouds and fog, sun rays, ash storms as particles | Mood: dawns, storms, fog over the Bitter Coast | 2-3 | frame cost on the 7600 XT |
| D | Materials from textures: normal and roughness maps, upscaling with open models at install time | Depth under Lumen, surface sharpness | 2-3 | processing time at install; generation quality; overlaps with A |
| E | Grass and vegetation procedurally (PCG from ground textures), tree wind | Living Ascadian meadows, swaying trees | 2 | looking "not like Morrowind"; frame cost |
| F | Water: reflections, refraction, foam, waves | Seas and lakes | 1-2 | UE water plugin and distant cells |
| G | Post-processing: color grading to the Morrowind palette, depth of field in dialogs | A consistent image tone | 1 | taste |

## Opus's proposal on ordering

1. **A (mods) - first:** the biggest image gain for the least work; also validates data reading.
2. **C + G** - cheap "mood", noticeable right away.
3. **B (long-range view)** - the strongest and most expensive change; after memory measurements with mods.
4. **D, E, F** - at the owner's discretion after the first three.

Acceptance for each step: frames from the same spots before and after (Seyda Neen by day, Balmora by night, the coast
in a storm) for the owner's evaluation; frame budget on the owner's machine; no new stutters during flight.

## Questions for the owner

1. Visual goal: "Morrowind as remembered, but cleaner" (close to the original, like OpenMW with mods) or a "next-gen
   remaster" (freer departure from the original)?
2. Where to start (one or two directions from A-G)?
3. Mods as the base layer - yes (the player installs them, we read `openmw.cfg`) or only our improvements from the
   original?
4. Frame budget on the RX 7600 XT: 60 frames per second at 1080p, 1440p, or "as many as we get"?

## Owner decisions (2026-10-26)

1. **Visual goal:** next-gen remaster, but with a "classic / remaster" switch, if it does not add much work.
   Opus's proposal: every improvement is a separate setting (cvar / settings item), plus a shared "classic" preset
   (everything off, original assets) and "remaster" (everything on); mods get their own data-folder list.
   This adds almost no work if the switch is built in from the first step.
2. **Directions:** all four - A (mods as a base), C+G (light, atmosphere, color), B (long-range view), D (materials
   and AI upscaling). Order per Opus's proposal: A -> C+G -> D -> B (long-range view last: the most expensive, and it
   depends on memory with mods and new materials).
3. **Mods as the base layer** - yes (A was chosen): the player installs mods themselves, the game reads `openmw.cfg`.
4. **Frame budget:** 30-45 frames per second on the RX 7600 XT; the image matters more than smoothness. Every
   improvement is measured separately so the preset can be lightened.

## Starter mod set for step A (2026-10-26)

Links were found via search; the pages were not opened; verify versions and requirements on the mod's page. Each mod
goes in its own folder (for example `D:\Games\MorrowindMods\<name>\`) so that `openmw.cfg` can be assembled with
`data=` lines and enabled one at a time. First trial for step A: Patch for Purists, MOP, Intelligent Textures.

Tier 1 - the foundation:

| Mod | Link | Note |
|---|---|---|
| Patch for Purists | https://www.nexusmods.com/morrowind/mods/45096 | data, dialog, and script fixes; first; conflicts with Morrowind Patch Project |
| Morrowind Optimization Patch (MOP) | https://www.nexusmods.com/morrowind/mods/45384 | fixed and optimized meshes |
| Project Atlas | https://www.nexusmods.com/morrowind/mods/45399 | texture atlases; requires MOP, last in the group |

Tier 2 - textures (pick one):

| Mod | Link | Note |
|---|---|---|
| Intelligent Textures | https://www.nexusmods.com/morrowind/mods/47469 | AI upscaling in the original's style; replaces `_land_default.dds` (OpenMW or MCP) |
| Morrowind Enhanced Textures | https://www.nexusmods.com/morrowind/mods/46221 | alternative (ESRGAN) |
| Intelligent Textures Addendum - Hlaalu Unblurred | https://www.nexusmods.com/morrowind/mods/54763 | addendum to IT or MET |

Tier 3 - later, needs engine work:

| Mod | Link | Note |
|---|---|---|
| Remiros' Groundcover | https://www.nexusmods.com/morrowind/mods/46733 | grass; OpenMW's `groundcover=` mechanism |
| Aesthesia Groundcover Reworked | https://www.nexusmods.com/morrowind/mods/57815 | Aesthesia grass (original page not found) |
| Vurt's Ascadian Isles Trees Replacer II | https://www.nexusmods.com/morrowind/mods/37249 | Ascadian trees |
| Remiros' Ascadian Isles Trees 2 | https://www.nexusmods.com/morrowind/mods/45779 | alternative; a review reports an FPS drop at Pelagiad |
| Skies .IV | https://nexusmods.com/morrowind/mods/43311 | sky and weather; page number unconfirmed |
| Better Bodies + Westly's (pluginless) | https://www.nexusmods.com/morrowind/mods/48005 | bodies and heads; the riskiest for skinning, last |
