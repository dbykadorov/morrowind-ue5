# Morrowind UE5

**An independent project by Dmitry Bykadorov**

Independent Windows C++ runtime that loads user-provided Morrowind GOTY Data Files directly (ESM/BSA, NIF/DDS), with Classic and enhanced Remaster modes and optional local mods. Not a standalone game download; no commercial Data Files, assets or mod packs are shipped. Source and build scripts are available.

![Seyda Neen at sunset in Remaster, with warm light over the lagoon and the village roofs](docs/media/remaster-seyda-neen.jpg)

## Requirements

- Windows x64
- Unreal Engine 5.8 with matching Visual Studio 2022 Build Tools (Windows SDK)
- Python 3.13

## Quick start

See [docs/runbooks/classic.md](docs/runbooks/classic.md) (clean clone, presets, commands) and [docs/runbooks/remaster.md](docs/runbooks/remaster.md) (local mods).

## Classic and Remaster in motion

The same view of Pelagiad in both UE5 presets. Remaster uses volumetric clouds and adds grass when Remiros' Groundcover is enabled.

| Classic | Remaster |
| --- | --- |
| ![Pelagiad in Classic, looking across the hillside toward the fort](docs/media/classic-pelagiad.jpg) | ![Pelagiad in Remaster, with grass in the foreground and volumetric clouds above the fort](docs/media/remaster-pelagiad.jpg) |

Each timelapse shows one in-game day with changing weather in a 24-second loop.

| Ald'ruhn · Classic | Vivec · Classic | Seyda Neen · Remaster |
| --- | --- | --- |
| ![Ald'ruhn from morning through an ashstorm, sunset and night](docs/media/classic-ald-ruhn-loop.gif) | ![A Vivec canton in daylight, under clouds and at night](docs/media/classic-vivec-loop.gif) | ![Remaster timelapse of Seyda Neen with grass, rain, sunset and volumetric clouds](docs/media/remaster-seyda-neen-loop.gif) |
| [MP4 (1080p)](docs/media/classic-ald-ruhn-loop.mp4) | [MP4 (1080p)](docs/media/classic-vivec-loop.mp4) | [MP4 (1080p)](docs/media/remaster-seyda-neen-loop.mp4) |

## Repo layout

- `tools/` — CLI converters and parsers (legacy optional tooling)
- `unreal/` — UE5 project; the runtime loads Data Files directly
- `config/` — paths and profiles
- `runtime/` — local only (not committed): Data Files symlink, generated cache, logs

The conversion pipeline and Blender are legacy optional tooling; the runtime does not require them.

The optional statistics reference (`tests/fixtures/stats_reference.json`) is locally generated from installed ESMs with `.\venv\Scripts\python.exe tools\tes3tool\stats.py` before running the UE stats automation test.

## Roadmap

### Runtime history (steps 1–43)

Step 43 is the latest accepted runtime milestone. Done marks completed runtime work. The historical status also records any outstanding review or sign-off. Classic and Remaster were smoke-tested in sequence on the Windows release candidate before this README update.

<details>
<summary>All 43 runtime steps</summary>

| Step and report | Result | Historical status |
|---:|---|---|
| [1](docs/probes/2026-10-runtime-step1.md) | Runtime probes for GLB, collision, PNG, materials and ocean rendering | ✅ Done (Probes completed) |
| [2](docs/probes/2026-10-runtime-step2.md) | Packaged runtime skeleton, cached scene loading and timing | ✅ Done (Run recorded) |
| [3](docs/probes/2026-10-runtime-step3.md) | Island exterior, terrain, ocean, fog and flythrough | ✅ Done (Accepted) |
| [4](docs/probes/2026-10-runtime-step4.md) | Interior loading, caching, lighting and door transitions | ✅ Done (Implemented, manual sign-off open) |
| [5](docs/probes/2026-10-runtime-step5.md) | First-person movement, collision and flight toggle | ✅ Done (Accepted) |
| [6](docs/probes/2026-10-runtime-step6.md) | ESM and BSA loading and expansion load order | ✅ Done (Accepted) |
| [7](docs/probes/2026-10-runtime-step7.md) | DDS decoding and texture comparison | ✅ Done (Accepted) |
| [8](docs/probes/2026-10-runtime-step8.md) | NIF decoding and mesh construction | ✅ Done (Accepted) |
| [9](docs/probes/2026-10-runtime-step9.md) | Cold start from Data Files | ✅ Done (Accepted) |
| [10](docs/probes/2026-10-runtime-step10.md) | Hinged doors and map-transition crash fix | ✅ Done (Accepted) |
| [11](docs/probes/2026-10-runtime-step11.md) | Time of day, sky and weather | ✅ Done (Accepted) |
| [12](docs/probes/2026-10-runtime-step12.md) | Footsteps, doors, ambience, music and voices | ✅ Done (Accepted) |
| [13](docs/probes/2026-10-runtime-step13.md) | NPC bodies, BODY records and skeleton assembly | ✅ Done (Accepted) |
| [14](docs/probes/2026-10-runtime-step14.md) | NPC placement, collision and loading | ✅ Done (Accepted) |
| [15](docs/probes/2026-10-runtime-step15.md) | Creature placement and leveled lists | ✅ Done (Accepted) |
| [16](docs/probes/2026-10-runtime-step16.md) | Interior lighting and shadows | ✅ Done (Accepted) |
| [17](docs/probes/2026-10-runtime-step17.md) | KF animation loading and animation groups | ✅ Done (Accepted) |
| [18](docs/probes/2026-10-runtime-step18.md) | NPC idle animation, mesh section and PSO optimization | ✅ Done (Accepted) |
| [19](docs/probes/2026-10-runtime-step19.md) | Clothing, armor and equipped appearance | ✅ Done (Accepted) |
| [20](docs/probes/2026-10-runtime-step20.md) | Performance, VSM, stutter and flythrough measurements | ✅ Done (Accepted) |
| [21](docs/probes/2026-10-runtime-step21.md) | HUD, windows and UI scaling | ✅ Done (Accepted) |
| [22](docs/probes/2026-10-runtime-step22.md) | Items, containers and inventory | ✅ Done (Accepted) |
| [23](docs/probes/2026-10-runtime-step23.md) | Dialogue topics, conditions and conversation UI | ✅ Done (Accepted) |
| [24](docs/probes/2026-10-runtime-step24.md) | MWScript in dialogue results | ✅ Done (Accepted) |
| [25](docs/probes/2026-10-runtime-step25.md) | Local object scripts and global scripts | ✅ Done (Accepted) |
| [26](docs/probes/2026-10-runtime-step26.md) | Start with a pre-created character | ✅ Done (Accepted) |
| [27](docs/probes/2026-10-runtime-step27.md) | Journal and Fargoth's Ring quest | ✅ Done (Accepted) |
| [28](docs/probes/2026-11-runtime-step28.md) | Quest routes and automated quest runs | ✅ Done (Accepted) |
| [29](docs/probes/2026-11-runtime-step29.md) | Tribunal and Bloodmoon data loading and checks | ✅ Done (Accepted) |
| [30](docs/probes/2026-11-runtime-step30.md) | Mods and the tested Remaster setup | ✅ Done (Accepted) |
| [31](docs/probes/2026-11-runtime-step31.md) | Weather and world particles | ✅ Done (Merged, sign-off unrecorded) |
| [32](docs/probes/2026-11-runtime-step32.md) | Remaster sky, lighting, color and volumetric clouds | ✅ Done (Merged, final visual review open) |
| [33](docs/probes/2026-11-runtime-step33.md) | Remaster PBR materials, normal maps, BC5 and Lumen | ✅ Done (Merged) |
| [34](docs/probes/2026-11-runtime-step34.md) | Parallax and texture upscaling trial | ✅ Done (Accepted, upscaling remained a trial) |
| [35](docs/probes/2026-11-runtime-step35.md) | Distant terrain and objects, memory measurements | ✅ Done (Merged) |
| [36](docs/probes/2026-11-runtime-step36.md) | Distant-view seams, haze and Classic toggle | ✅ Done (Merged) |
| [37](docs/probes/2026-11-runtime-step37.md) | Remaster waves, foam and underwater rendering | ✅ Done (Merged) |
| [38](docs/probes/2026-11-runtime-step38.md) | Groundcover and wind | ✅ Done (Merged, procedural grass deferred) |
| [39](docs/probes/2026-11-runtime-step39.md) | Save slots, loading and save UI | ✅ Done (Merged) |
| [40](docs/probes/2026-11-runtime-step40.md) | Start screen and manual first-scene acceptance | ✅ Done (Accepted with quest, save and reload) |
| [41](docs/probes/2026-11-runtime-step41.md) | Player and NPC attributes, HUD and stats panel | ✅ Done (Accepted) |
| [42](docs/probes/2026-11-runtime-step42.md) | Character progression, fatigue, rest, books and training | ✅ Done (Accepted) |
| [43](docs/probes/2026-11-runtime-step43.md) | Trading, transport and persistent merchant state | ✅ Done (Accepted) |

</details>

### Approved plan (step 44) — In progress

The door-transition experiment reached **C3** in a separate branch. The [step 44 door-loads design](docs/design/2026-11-27-runtime-step44-door-loads-design.md) defines the remaining acceptance checks.

| Work | Status | Result or exit criteria |
|---|---|---|
| D1 | ✅ Done | Feature switch, timing helpers and bounded interior cache. |
| C1 | ✅ Done | Baseline timings broken down by transition phase. |
| C2 | ✅ Done | Enter an interior without changing maps under `-MWOneWorld`. |
| C3 | ✅ Done | The test run confirmed exterior restoration and reuse of cached interiors on repeat visits. |
| C4 | Planned | Verify save and load inside and outside, dialogue and MWScript cell context, and quest behavior with the switch enabled. |
| C5 | Planned | Compare timings, check the standard path for regressions and review a playable build before deciding whether to merge or enable the mode. |

### Before GitHub publication

| Status | Work | Completion criteria |
|---|---|---|
| ✅ Done | [Classic onboarding](docs/runbooks/classic.md) | A fresh Windows checkout can build and launch using the documented prerequisites, GOTY Data Files and commands. Verified with a fresh source archive and venv, existing local GOTY data and previously installed mods, and no fresh third-party downloads; BuildCookRun Win64 exited 0. |
| ✅ Done | [Remaster onboarding](docs/runbooks/remaster.md) | Specify the tested mod versions, download sources, installation paths and load order, and verify the documented launch. Verified with a fresh source archive and venv, existing local GOTY data and previously installed mods, and no fresh third-party downloads; BuildCookRun Win64 exited 0 and start_test PASSed with data folders 9, plugins 5 and archives 3. |
| ✅ Done | Session timeout | The one-hour limit on interactive launches is documented explicitly in both runbooks. |
| ✅ Done | Repository contents | Tracked files reviewed for local paths, generated output, development logs, unused experiments and data or assets without publication clearance. License and third-party notices rechecked against the final tree. |
| ✅ Done | Release verification | Once the items above are closed, build and run Classic and Remaster in sequence from the final snapshot. Verified with a fresh source archive and venv, existing local GOTY data and previously installed mods, and no fresh third-party downloads; BuildCookRun Win64 exited 0, Classic then Remaster ran with start_test PASS (data folders 9, plugins 5, archives 3 for Remaster). |
| Planned | Boat audio | Follow up on the known extended boat-audio test failure after publication. |

### Backlog ideas

These items have no approved implementation order or milestone numbers.

| Status | Area | Ideas |
|---|---|---|
| Idea | Gameplay and full playthrough | Character creation, NPC movement and schedules, combat, magic and enchanting, crime and guards, and remaining base-game and expansion playthrough gaps. |
| Idea | Visible travel | Prototype a visible silt strider trip from Seyda Neen to Balmora, then assess boat trips. Measure world streaming and video memory along the route. |
| Idea | Remaster and mods | Broader mod compatibility, atmospheric effects, procedural vegetation, material and animation improvements, and spatial audio. |
| Idea | Localization and optional tools | Cyrillic fonts and Russian UI, selective texture upscaling, and local speech synthesis for unvoiced lines. |

## About the project

I built this project to run Morrowind GOTY directly in Unreal Engine 5 using the player's own Data Files, with a choice between a Classic mode and an enhanced Remaster mode.

## License

See [LICENSE](LICENSE). File-level third-party provenance is recorded in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md), which also lists the project-authored files (`config/fallback.cfg`, the generated cloud textures, the grass placeholder) and the terms that cover each third-party component. The bundled minimp3 is CC0 — see [unreal/Source/MorrowindUE/ThirdParty/minimp3/LICENSE](unreal/Source/MorrowindUE/ThirdParty/minimp3/LICENSE). Morrowind assets and data remain property of their owners.
