# Changelog

## Maintenance

- Add new changes at the top of the timeline.
- Use one `YYYY-MM-DD` heading per date. Put the newest date and the newest entry for each date first.
- Lead each bullet with a concise commit-style description.
- Add an indented paragraph only for useful context.
- Combine closely related commits into one bullet and keep historical references as short commit hashes.
- Use the merge date when an integration commit exists. For a direct change, use its commit date.

Historical entries summarize selected milestones from the development history. Entries predating the public integration use revision IDs from the original development repository.

## 2026-12-20

- Complete the main quest on Classic MSI Intel and record the close evidence.

  The earlier complete main-quest playthrough verified 19/19 main-quest milestones across checkpoints, including Falura's actual escort, the Heart of Lorkhan ritual (`HeartDestroyed=1`), and Dagoth Ur's endgame. After the manual `mw.levitation_move swim` extension was excluded (patch kept locally), the targeted post-exclusion checks passed: the swim route with 3/3 water legs, the boat paid-travel follow-up, and one final save reload. In that last check on a clean MSI Intel build, Continue/save `quest59-stage45-release-smoke` from the authentic final Azura checkpoint succeeded (exit 0, 12.2 s) with `C3_DestroyDagoth` index 50 finished true, `DestroyBlight=-1`, Wraithguard, Sunder, Keening, and the Ring of Azura present, and player health 53/53. See the [playthrough note](docs/notes/2026-12-20-main-quest-playthrough.md) for the full evidence.

- Support timed Restore Health potions and persist active doses (`5e8c79c`).
- Apply timed levitation from supported player-targeted script casts (`3300873`) and preserve MSI levitation movement and inventory input integration (`8f0fa24`).
- Keep scripted activatable collision aligned with rotation (`9a8a215`) and initialize cell identity even without activatable references (`fb3d81f`).
- Restore saved player capsule coordinates without altitude drift (`ea5b1ab`).
- Let stationary friendly NPCs yield to a blocked player (`f3ac9c5`).
- Keep decorative cobwebs from blocking player movement (`ae85675`) and allow movement on steep original interior ramps (`6126561`).
- Implement `GetDeadCount` in the script runtime (`75820bc`) and register explicit script targets without local scripts (`13a8761`); the live script-target regression gate entry and exit were validated, with no Editor automation suite run claimed.
- Extend the gameplay QA driver: close-range melee input with wall steering (`25417a8`), ordinary swim ascent during stalled routes (`58a2a27`), precise waypoint arrival (`97b6ae1`), collision blocker reports (`f0c7dd6`) naming mesh assets (`01aede0`), apostrophes in dialogue topics (`371213d`), guarded deferred look diagnostics (`dd6f687`), and rejected QA progression and saves after death (`7e9e1a5`).

## 2026-12-19

- Improve indoor and underwater follower travel: submerged followers swim horizontally under overhangs (`30c029d`), indoor followers climb supported stair risers (`893c1cd`) and descend stair edges with poses kept on Continue (`d8b1572`), and player following is indefinite without false proximity on missing targets (`dc20788`).
- Respect NIF camera-only collision markers on static mesh groups (`00e6c2e`).
- Extend QA instrumentation: measure collision body separation for paid travel with followers (`903fac4`), wait for a tracked companion (`2c7298e`), wider intermediate waypoints for trek runs (`174103e`), Slate-click single-stack looting and container close (`2177189`), and the open book's Take button through the existing UI handler (`65efa6e`).

## 2026-12-16

- Match companion swim depth to the player during deep-water following (`767028b`).

  Classic on MSI Intel confirmed that Falura crossed the deep section and stayed within 1.75 m horizontally. Boat boarding and recovery onto dry land were verified in the 2026-12-20 run (see the entry above).

## 2026-12-12

- Preserve script-controlled object rotation across Continue.

  Holamayan's timed cover retained its angle after reloading and the player passed its exit. The UE 5.9 Save automation suite passed all 21 tests.

- Restore running quest scripts and keep the script calendar in sync after Continue.

  Verify Mehra's relocation after the first real transition and reconcile stale GameHour, Day, and Month values in older saves. Classic on MSI Intel confirmed the relocation, and all 20 UE 5.9 Save automation tests passed.

- Support timed single-effect levitation potions through the inventory.

  A Classic MSI Intel test consumed one real quest dose, confirmed ascent, continued mid-effect, and returned to normal movement after expiry. The UE 5.9 Save automation suite passed all 19 tests.

- Synchronize player level on Continue and preserve companion placement and follow state across interior transitions and saves.

  The Huleeya escort and the full Vivec assignment passed in Classic on MSI Intel UHD Graphics. The UE 5.9 Save automation suite passed all 18 tests.

## 2026-12-11

- Upgrade to Unreal Engine 5.9.

  Classic passed the OneWorld door smoke check on MSI Intel UHD Graphics over DX11/SM5. Holding forward showed the progress ring and opened the transition door, and Space activated it directly. Both flags remain opt-in.

- Prepare Classic for main-quest playtesting with opt-in melee combat, companion travel, and quest script fixes.

  Isolated MSI checks cover combat and recovery, companion movement across doors and water, Mehra Milo's relocation, the Corprus event, and the final quest journal. The [stage 45 plan and verification notes](docs/design/2026-12-11-runtime-step45-main-quest-readiness-plan.md) describe the package and the scope of the later playthrough.

## 2026-12-09

- Ground walking characters before the view appears after door travel and add opt-in hold-to-enter (`8ba4d41`).

  Launch with `-MWDoorHold` to enter a transition door by holding forward for 325 ms. The progress ring clears on release, and Space activates the door immediately. Grounding covers entry, exit, and travel between interiors when a walkable surface is within 200 cm. `-MWOneWorld` independently enables same-world travel. See the [step 44 verification report](docs/probes/2026-11-runtime-step44.md).

- Add opt-in OneWorld door transitions for supported interiors (`703347e`).

  Standard map travel remains the default. Launch with `-MWOneWorld` to keep the exterior loaded and reuse recently visited interiors. The option supports saving and loading both inside and outside.

## 2026-11-27

- Add merchant barter and paid travel, including service refusal, merchant gold, and ownership checks (`0ebf6a7`).
- Add stat-driven movement, fatigue, skill progression, rest, level-ups, books, scrolls, and trainers (`6af1bed`).

## 2026-11-26

- Add player and creature stats, NPC stat calculation, HUD bars, the Tab stats panel, and script functions for stats (`2f513fd`).

## 2026-11-21

- Add the start screen and validate the first playable scene (`7355be2`).

## 2026-11-19

- Add save and load (`31b445d`).

## 2026-11-18

- Run builds and game checks on a second Windows machine over SSH, with worktree sync and result retrieval (`31c839b`).

## 2026-11-17

- Add wind for trees and grass via MPC_MW_Wind, groundcover with fade, and motion blur in the remaster (`64eb01a`).

## 2026-11-15

- Refine Remaster water absorption, wind-driven waves, shoreline foam, and underwater fog and distortion (`1bdcbe4`).

## 2026-11-12

- Match brightness at the distant-land seam and skip the hidden distant layer in Classic (`3ebfffd`).
- Extend Remaster draw distance with hazed terrain and silhouettes for large objects (`73ed8e0`).

## 2026-11-11

- Add parallax of stone, masonry and pavement (`877cae8`).

## 2026-11-10

- Render volumetric clouds at half resolution with four samples by default (`d0dd80e`, `9f5895f`).
- Support swimming without a water volume and honor disabled doors (`8bf4700`).
- Add Remaster materials with PBRify normals, a BC5 cache, and outdoor Lumen lighting (`6d7abcc`).

## 2026-11-08

- Add sky, light and colour of the remaster (`58e5f1e`).

## 2026-11-05

- Add visible weather and environmental particles for both graphics presets, including rain, snow, ash, fire, smoke, steam, and mist (`91b75a9`).

## 2026-11-03

- Add mod data paths and presets, support more NIF blocks, and merge cell environment settings across plugins (`235cbe9`).
- Load Tribunal and Bloodmoon by default. The in-game quest batch passed 359 of 362 routes (`112facc`).

## 2026-11-02

- Expand the quest set to 341 routes. An earlier run that day passed all 335 routes in its set (`4787fe3`, `3ae1acd`).

## 2026-11-01

- Grow the simulated quest set to 294 quests with creature talk, strict compares and skipped branch indices (`528d8f2`, `9c2ca60`).

## 2026-10-26

- Define the Remaster graphics plan, including separate Classic and Remaster presets and support for mods (`838e857`).

## 2026-10-25

- Add the journal, quest progression, and the first quest survey (`a19a3d0`).
- Start the game with the post-character-creation state (`c2892c5`).

## 2026-10-24

- Add object and global scripts (`a65f471`).

## 2026-10-23

- Execute script results from dialogue (`47e2d05`).

## 2026-10-22

- Add dialogue (`9050dae`).

## 2026-10-21

- Add items and containers (`e557e33`).

## 2026-10-20

- Add the runtime UI foundation (`e31337f`).
- Integrate runtime performance improvements (`350f970`).

## 2026-10-19

- Dress NPCs (`b03529e`).

## 2026-10-18

- Add idle animation on every actor of every cell, with update rate by screen size and no update when not drawn (`4e570fb`).
- Load KF animation keys and text keys, and evaluate actor poses using OpenMW's rules (`6a631fb`).
- Add MegaLights in interiors with every light shadowed (`07b5d2b`).

## 2026-10-17

- Light interiors with Lumen GI and use the cell's ambient color for fill lighting (`b0e21e4`).
- Spawn creatures through the phased build queue and add pawn collision (`f40f2b9`).

## 2026-10-16

- Spawn NPCs with a resource-budgeted skeletal mesh queue and race-based scale (`bcbf718`).
- Resolve RACE records and NPC_ references of a cell after OpenMW, so every NPC of Morrowind.esm resolves (`3395911`).

## 2026-10-13

- Add regional and weather ambience, thunder, door and light sounds, footsteps, and music (`ba1fb8a`).
- Render the sky dome, stars, clouds, sun, and moons using game data (`da6253f`).

## 2026-10-10

- Add solid swing doors that rotate when activated (`88aa663`).
- Build scene and terrain from the repository and Data Files by default, so the game needs no cache folder (`1a1fd59`).

## 2026-10-09

- Add mesh from NIF as the Blender pipeline makes it (MwNifMesh) and a NIF 4.0.0.2 reader in C++ (`1ed77bd`, `98775f1`).
- Load textures from Data Files by default (`c916b18`).

## 2026-10-08

- Build cells from the ESM with `-MWCellSource=esm` (`f20538c`).

## 2026-10-07

- Merge plugin load order in C++ (`fd5eb25`).
- Parse ESM objects, lights, cells, references, terrain, and terrain textures in C++ (`644f496`).
- Read BSA archives and data files in C++ (`87ad250`).

## 2026-10-06

- Add walking with Morrowind movement numbers, flight toggle, swimming at the water level and fall recovery (`9f6c48b`, `219400c`).
- Start travel by name into an interior at its entry door (`487345c`).

## 2026-10-05

- Use consistent linear color for interior lights, ambient light, and fog (`c0fba6b`).

## 2026-10-04

- Add flight timings for GPU, game, and render threads (`382cd60`).
- Use height fog to hide the exterior streaming boundary (`35971fb`).

## 2026-10-03

- Add game mode, fly pawn and loading screen (`9245743`).

## 2026-09-30

- Rebuild rendering with DX12/SM6, Lumen and virtual shadow maps (`d20c059`).
- Make the sea the engine ocean (Water plugin) with waves, shore and underwater view (`dc51f94`).

## 2026-02-09

- Prototype BSA reading (`9b95eb9`, `defde66`).

## 2026-02-08

- Start the project with the initial commit (`6d5c608`).