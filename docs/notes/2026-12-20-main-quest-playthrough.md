# Note: Main-quest playthrough close (stage 45)

Date: 2026-12-20. Status: complete for the Classic MSI route; the post-exclusion smoke check was
verified the same day (see §4). Scope: the 30 commits `f8be539..13a8761` (2026-12-16 to 2026-12-20). This note
maps every commit in the range to a gameplay correction or a QA instrument, and records the
evidence from the closing playthrough. Build context: the Stage 45 package from the
[step 45 readiness plan](../design/2026-12-11-runtime-step45-main-quest-readiness-plan.md).

## 1. Evidence

Classic UE 5.9 on Intel MSI, launched sequentially with `-MWOneWorld -MWDoorHold -MWCombatPilot`.
The earlier complete main-quest playthrough verified 19/19 main-quest milestones across
checkpoints, including the `quest59-zainab-falura-dock-depth` route evidence; it was not replayed
after the manual command exclusion, which was followed by targeted checks only (see §4).

Quest state at close:

- Falura: `B3_ZainabBride=50` finished, reached through the actual escort and a real Kaushad
  conversation, not a scripted jump.
- `B8_All_Hortator=50` and `B8_All_Nerevarine=50`; `B8_MeetVivec=55` finished.
- Dagoth Ur killed in both forms. Wraithguard worn; Sunder and Keening recovered through play.
- Heart of Lorkhan: one actual Sunder hit plus five Keening hits registered
  (`HeartDestroyed=1`, `countHits=5`).
- `EndGame`: `DestroyBlight=-1`, `C3_DestroyDagoth=50` finished. Azura's ring acquired normally
  after the ritual; final health 53/53. Final checkpoint slot:
  `quest59-main-quest-complete-azura-ring`.
- Live script-target regression gate: both entry and exit conditions validated during the run.

No Editor automation suite run is claimed for the tests added in this range
(`5e8c79c`, `75820bc`, `13a8761`); validation was the MSI build plus the live route above.

## 2. Gameplay fixes by feature

### Companion (follower) travel and following

- `767028b` Preserve main quest debugging and companion swim depth: match the follower swim
  depth to the player during deep-water following; also carries the Stage 45 debug tooling base.
- `30c029d` Allow submerged followers to swim horizontally under overhangs when ascent is blocked.
- `dc20788` Support indefinite player following and avoid false proximity when the tracked target
  is missing.
- `893c1cd` Allow indoor followers to climb supported stair risers with capsule sweeps.
- `d8b1572` Keep supported follower poses on Continue and let followers descend indoor stair edges.

### Player movement and collision

- `00e6c2e` Respect NIF camera-only collision markers on static mesh groups.
- `ae85675` Keep decorative cobwebs from blocking player movement (scene config exclusions).
- `6126561` Allow player movement on steep original interior ramps.
- `9a8a215` Keep scripted activatable collision aligned with rotation.
- `f3ac9c5` Let stationary friendly NPCs yield to a blocked player.
- `fb3d81f` Initialize cell identity even without activatable references.

### Levitation and potions

- `8f0fa24` Preserve MSI levitation movement and inventory input integration.
- `3300873` Apply timed levitation from supported player-targeted script casts.
- `5e8c79c` Support timed Restore Health potions and persist active doses across saves.

### Script runtime, dialogue, content, saves

- `75820bc` Implement `GetDeadCount` in the TES3 script runtime.
- `13a8761` Register explicit script targets without local scripts; live regression gate entry
  and exit validated on MSI.
- `ea5b1ab` Restore saved player capsule coordinates without altitude drift.

## 3. QA tools and instrumentation

- `903fac4` Measure collision body separation for paid travel with followers at the waterline.
- `2c7298e` Wait for a tracked companion during opt-in walk route checks.
- `174103e` Allow wider intermediate waypoints for opt-in trek runs.
- `97b6ae1` Allow precise waypoint arrival in gameplay QA routes.
- `25417a8` Keep melee QA input active at close range and steer around walls.
- `58a2a27` Use ordinary swim ascent input during stalled quest routes (route E ascent; see §4).
- `f0c7dd6` Report the collision blocker during stalled gameplay QA routes.
- `01aede0` Identify colliding mesh assets in QA blocker traces.
- `371213d` Allow apostrophes in scripted dialogue topic selection.
- `dd6f687` Guard deferred look diagnostics across world travel.
- `7e9e1a5` Reject gameplay QA progression and saves after player death.
- `2177189` Exercise single-stack looting and container close through Slate clicks.
- `65efa6e` Exercise the open book's Take button through the existing UI handler.

## 4. Exclusions, limits, and post-exclusion verification

- The unused manual `mw.levitation_move swim` extension was excluded from this close; its patch is
  retained locally only. The committed ordinary swim ascent input (`58a2a27`, route E) remains in
  the shipped route logic, and the playthrough above passed without the manual extension.
- After the exclusion, only targeted checks were run, not a full replay: the swim route, the
  boat paid-travel follow-up, and one final save reload. All passed:
  - The UE 5.9 Development rebuild succeeded after the exclusion (3 actions, 38.61 s).
  - The Intel UHD Classic baseline continued the authentic `quest59-zainab-falura-dock-depth`
    checkpoint: all 3/3 water-route legs completed, ending at the valid save
    `quest59-zainab-falura-dock-daynas` with player health 53/53. Falura followed in the same cell
    (15,4) with 175 cm horizontal separation (log) and matching swim depth.
  - A direct attempt to activate the boatman while swimming missed its ray and did not board; this
    was not the boarding verification. The successful follow-up replayed an ordinary levitation
    potion with ascent, approach, and descent, faced and activated Daynas Darys, and completed the
    paid travel row 0.
  - The final `quest59-falura-vos-arrival-clean` save confirmed both player and Falura in Vos cell
    (12,13) with `following=true`, player health 53/53, and runner exit 0.
  - For reference, the full previous Falura escort run reached `B3_ZainabBride=50`.
- The final save reload was verified on a clean MSI Intel build: Continue/save
  `quest59-stage45-release-smoke` from the authentic final Azura checkpoint succeeded (runner exit
  0, 12.2 s), with `C3_DestroyDagoth` index 50 finished true, `HeartDestroyed=1`,
  `DestroyBlight=-1`, Wraithguard, Sunder, Keening, and the Ring of Azura all present, and player
  health 53/53.
- The Editor automation suites were not run for the tests introduced in this range; they remain
  covered by build compilation and will re-run with the next full suite pass.