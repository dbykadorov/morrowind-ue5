# Runtime step 45 main quest playtest readiness

> **For agentic workers:** Use subagent-driven development. The controller delegates bounded changes through the local inference MCP and owns MSI builds and acceptance runs.

**Goal:** Deliver a Win64 candidate suitable for a later main-quest playthrough, with independent checks of the game systems needed for progression.

**Scope:** Validate sampled gameplay and the systems behind it. The full main-quest playthrough belongs to a later QA pass. Use the existing Classic behavior as the initial baseline, with the step 44 optional flags covered separately. Keep Remaster lighting experiments on their own branch.

## Work items

- [x] Build and stage the step 44 baseline with the normal post-character-creation start. Verify the starting inventory and journal, plus one interior and one exterior save/load case.
- [x] Verify the actual opening package handoff through the runtime dialogue UI controller in an isolated scenario. Use real new-game state. Check inventory and journal outcomes, without seeding quest advances. Treat the quest survey's orphan journal indices as audit leads until reproduced in gameplay.
- [x] Implement and verify the combat path in small slices. Start with persistent per-reference damage and an exactly-once base-record death count, then connect a real input action, script death events, hostile actor behavior, and save/load. Cover two references of the same actor record so a hit or a death cannot change the other one.
- [x] Verify representative scripted movement and effects with independent scenarios. Include an escort across cells, scripted travel or relocation, timed actor interactions, quest-relevant magic, and the final quest mechanisms. Prefer existing runtime systems and game data over quest-specific state injection.
- [x] Stage the candidate on MSI, run targeted regressions serially on Intel, and deliver an English tester handoff with the launch and the evidence. Treat unresolved hard progression blockers as failures of readiness.

## First evidence

Step 44 closed the transition and save/load work. Its quest batch resets world state for each route and may seed a dead count or another prerequisite. It provides regression evidence for those isolated routes. The runtime has no player combat or hostile movement at this baseline. The existing quest survey also reports missing script events and actor movement in middle and late main-quest scenarios. Its report of an orphan journal index does not establish that the normal branch is blocked.

## 2026-12-11 verified combat checkpoint

- Built and packaged Win64 Development on MSI. The packaged Classic checks ran serially on Intel UHD Graphics. The RTX remained available for inference.
- The start screen accepted New Game. The post-character-creation test verified the starter state and activation of Sellus through player input. The probe now finds a position where the player capsule fits before requesting that activation.
- The Caius scenario starts in his house with ordinary new-game state. It opens the runtime dialogue, turns over the package, checks the journal at 14 and 18, and checks the 200 gold from Orders. It does not cover the journey to Balmora.
- The OneWorld interior and exterior save/load probes passed with zero position and yaw delta. The tests enabled the optional OneWorld and door hold switches.
- The combat input probe bound a left mouse strike and reduced the target's health from 41 to 29. The actor save automation passed for two references of the same record, a single death count, an OnDeath notification consumed once after save/load, and partial contents of a looted corpse surviving the same save/load.
- The copied checkpoint is in the workspace under `runtime/game_build/step45-combat-checkpoint`. `Launch Classic.cmd` opens the start screen in Classic with `-MWCombatPilot` and an isolated user directory. The launcher checks the local installation and the package uses that installation for original TES3 content. It is an intermediate build. SHA-256 of the Win64 game binary is `9b92aac9a2aef58385a9185b673d238c85007976f451aacae604ef2370230828`.

## 2026-12-11 verified escort checkpoint

- Sixteen save and script automation tests passed. The spellbook test applied and removed a disease through the runtime interpreter, round-tripped it through a save, and checked that the dialogue filter changed both ways.
- In the Addamasartus scenario, the hostile NPC struck the player, defeat opened the recovery dialog, and the previous save loaded through the dialog. The test also verified the player's own strike on the same actor.
- In Vivec, an isolated AiFollowCell script brought Huleeya through the Black Shalk Cornerclub exit into the Foreign Quarter Lower Waistworks with the same reference number. Both parameter configurations used regular map travel for this interior-to-interior door. The direct OneWorld escort path requires a separate exterior/interior scenario. The probe never advanced the journal.
- The copied package is under `runtime/game_build/step45-escort-checkpoint`. The launcher is `Launch Classic.cmd`. SHA-256 of the Win64 game binary is `f39520c2cd207d85aca467c21761b721093d5d0fdf735e5159e63f5380ee7ece`.

## 2026-12-11 OneWorld playtest preview

- The Arrille scenario crossed the Tradehouse door in both directions with OneWorld active. Both transition records reported `one_world=1` and `open_level=0.0`. The follower was rebuilt in the exterior under the same reference number. This covers the no-map-change door path separately from Huleeya's map travel.
- The copied package and checked launcher are under `runtime/game_build/step45-playtest-preview`. Optional launcher arguments are `-MWOneWorld` and `-MWDoorHold`. The Win64 binary SHA-256 is `1912200e8772a16c50720afd7fa687b3586e7715b581eef91d40b521e44149e2`. This is a runnable checkpoint. The final progression checks continue on the worktree.

## 2026-12-11 late quest checks

- The Mehra Milo relocation probe starts an isolated new game in Caius's house with Mehra's original cell unloaded. It uses the original Holding Cells destination and position through the runtime script parser, then moves the player there with a second script command. The loaded NPC keeps her original reference identity. This covers the relocation used by the prison rescue dialogue.
- The Heart of Lorkhan is a stationary creature. Its authored position is preserved instead of snapping it to the bottom of the chamber when actors are grounded. The strike probe checks walkable footing, capsule clearance, and real melee input. Its pass condition is the original Heart script setting the destruction global after Sunder and Keening.
- The chamber bridge and statue are large activators. Their collision now uses shared cooked mesh triangles while preserving their reference identity. Combat acceptance found that swapping a weapon left the old slot occupant live. The replacement now removes the displaced slot entry, leaving its item in the inventory.
- On MSI, real melee input landed a Sunder strike and five Keening strikes. The original Lorkhan Heart script set the destruction global. The original chamber detector advanced the journal to 20, and the chamber door opened into the Facility Cavern. The diagnostic covering Azura must enter through the Facility Cavern first so her script performs its normal initialization.
- An isolated new game in Ilunibi verified that killing the placed Dagoth Gares with runtime damage runs the original death script. The spellbook gained Corprus and the quest journal reached 50. The probe also identified a missing script message on the UI. Its display and dismissal are checked separately.
- A repeat of the six start, melee and door/save cases passed on Intel. The two save checks reported zero position and yaw drift. The Classic checkpoints enable combat through the launcher. MSI acceptance uses the Intel UHD, and inference keeps the RTX.

## 2026-12-11 Classic playtest candidate

- The accepted Win64 Classic package is available under `runtime/game_build/step45-main-quest-candidate` in the primary workspace. Its game binary SHA-256 is `fd7c8baea72c33f9d4ab6732cbfda9f67e0ed08a217a4926dd0a394babe87fc1`. The launcher passed its dependency check, uses local installed TES3 data and keeps the build's saves in its own user directory.
- MSI packaging and all 16 save and script automation tests passed for this package, including replacement of a weapon in the same hand.
- The ending probe began in Facility Cavern. The original Azura script initialized there, the chamber door loaded the Heart, and real melee input delivered one Sunder strike and five Keening strikes. The original scripts set the destruction global, advanced the journal from 20 to 50, and locked and released player controls. The original ending video is unsupported.
- The original Dagoth Gares death script granted Corprus, advanced the journal to 50, and opened its dismissible message. The Mehra Milo prison probe transferred a previously unloaded NPC and preserved her original reference number.
- The installed tester launcher opens Classic at the normal New Game menu, enables the combat and quest-playtest path, and accepts `-MWOneWorld` and `-MWDoorHold` as optional flags. The six baseline game checks were run on the preceding build. No end-to-end quest playthrough was performed.

## Final MSI acceptance

- The final local package is `runtime/game_build/step45-main-quest-playtest`. The Win64 game binary SHA-256 is `3f4d6e8951b85ff51dd9c8853671c9abd50bd10e30a31057d64b264d477f65a6`. The packaged launcher verifies the installed plugins and configured archives. Original game data is loaded from the local installation.
- MSI rebuilt and packaged Win64 Development. The 16 save and script automation tests passed. The packaged Intel UHD runs passed the Heart and final journal sequence, the Corprus message and journal, and Mehra's relocation. An exterior companion also swam across the boundary from cell -2,-9 to -3,-9 and rebuilt under the same identity.
- The final packaged New Game menu was exercised on MSI with the same binary. The accepted run logs are in `runtime/cache/reports/step45-main-quest-acceptance`. The package includes an English `PLAYTEST.md` handoff.

## Later playthrough coverage

- Run the full quest from New Game in a new slot. Confirm the original Corprus cure dialogue, the full original Ahemmusa route and Huleeya's arrival, and follower persistence through a save in transit. The acceptance trials cover the underlying spell and escort systems in isolation.
- Combat starts with the melee pilot. Ranged attacks, full spell effects, and playback of the original ending video remain outside this build's coverage. The ending journal and control return work without the video.
