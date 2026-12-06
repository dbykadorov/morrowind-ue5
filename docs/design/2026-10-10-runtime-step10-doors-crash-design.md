# Runtime plan step 10: swing doors and the crash on map change

Date: 2026-10-10. Status: approved by the owner on 2026-10-10.

Basis: open items from the step 4 and step 5 reports ([step 5](../probes/2026-10-runtime-step5.md): "doors do not
open", "Crash on map change"). Reference behavior for doors - the original game and OpenMW (`World::processDoors`).

## 1. Goal and scope

Two independent parts.

**A. Swing doors.** A DOOR record without a cell transition (interior doors, trapdoors, hatches) currently stands
without collision and does not open: you walk through it (step 5 decision, so rooms are not walled off). After this
step such a door is solid, opens and closes with E.

**B. Crash on map change.** An access violation immediately after `UWorld::CleanupWorld` of the old map, twice in
`mw.crawl` (2026-10-05 and 2026-10-07); the stack was not decoded (only addresses in the log). Since then, full
walkthroughs of steps 6-9 completed without a crash. The goal - make the crash diagnosable and check whether it
reproduces.

In scope for this step:

- a door without a transition - a separate component with collision instead of a no-collision instance;
- on E the door smoothly rotates 90 degrees around its vertical axis (the model origin is the hinge) at a speed of
  90 degrees per second and stays open; a second E closes it; E during motion reverses it;
- a door that hits a pedestrian during motion reverses back (as in OpenMW) and does not crush the pedestrian;
- a HUD label when looking at a door: "Open" or "Close" (transition doors keep the previous label - where it leads);
- the door state lives while the cell is loaded; after unloading and a new load the door is closed;
- `mw.door_swing_test`: an automated check of opening, passing through, and closing on the Seyda Neen office door
  (an interior door);
- `mw.crawl` counts interior swing doors (the `swing_doors` field in the interior line);
- PDB in the packaged build: the crash stack is readable in `run.log`;
- `mw.travel_stress count=<n> seed=<n>`: n transitions in a row between interiors and the island in random order,
  with a final `travel_stress done travels=<n>` summary.

Not in scope for this step: locks, keys, and lockpicking (a locked door opens like a normal one), sound, door
scripts, door animation from NIF (Morrowind doors do not have it), saving door state between cell loads, transition
doors (behavior unchanged).

## 2. Owner decisions (2026-10-10)

| Question | Decision |
|---|---|
| Door behavior | As in Morrowind: solid, on E a smooth 90-degree rotation, stays open, a second E closes it |
| Locks and sound | Out of scope: locked doors open like normal ones, no sound |
| Crash | Stress test and symbols: if it reproduces - fix the cause; if not - close as non-reproducible with a record of the number of transitions |
| Crash criterion | To start, one full interior walkthrough (1134 transitions) on a build with PDB |

## 3. Doors

### 3.1. Data

- Cell plan (`MwCellPlan`): a DOOR without `door` (no destination point) goes into a new swing-door list (mesh key,
  transform, reference id) instead of no-collision instances. `Marker_*.nif` markers and models from
  `no_collision_models` - as before.
- The source does not matter: records from ESM and from the JSON cache are identical.

### 3.2. Behavior

- The door component is a separate `UStaticMeshComponent` with collision (the body is prepared as for transition
  doors).
- States: closed, opening, open, closing. Angle from 0 to 90 degrees around the local Z axis, rotation sign - as in
  OpenMW (positive rotation around Z in Morrowind coordinates).
- Motion - component rotation with sweep: on hitting a pedestrian the state flips to the opposite one.
- Gaze and E - via the existing `MwTraceDoor`/`MwUseDoor`: the swing-door component responds to the same ray.

### 3.3. Performance

Currently swing doors are instances in shared groups. A separate component per door increases the cell's component
count (in interiors, up to dozens). The door's tick is enabled only during motion.

## 4. Crash

- `game.py package` places the game's PDB next to the exe (currently the stack has no symbols).
- `mw.travel_stress`: random transitions over the list of interiors and named island cells, with a seed; after each
  arrival - waiting for cell readiness, as in `mw.crawl`, without a floor check.
- Run: one full `mw.crawl` and `mw.travel_stress count=1134`. Crash - stack analysis, cause, fix, repeat.
  Without a crash - a report entry: how many transitions passed, the item closed as non-reproducible; the commands
  remain.

## 5. Errors and reporting

- Load summary: `swing_doors` (number of swing doors built).
- A door whose mesh failed to load is discarded with a warning (as for a transition door).

## 6. Verification

### 6.1. Automated tests

- Cell plan: a DOOR without a transition lands in the swing list, a DOOR with a transition - in transition doors, a
  marker - nowhere; plan fixtures are extended (reference - the Python rules in `scene.py`; where needed, a new rule
  in Python and C++ at once).
- Door states: the angle-step function (angle, state, dt, hit) - pure, covered by a test.

### 6.2. Acceptance run

1. `mw.door_swing_test`: door closed - the pedestrian cannot pass; E - the door opens within 1 s; the pedestrian
   passes; E - it closes.
2. `mw.walk` (step 5 route) passes: the route has the office door; the route is extended with opening the door if it
   now blocks the way.
3. `mw.crawl`: no worse than step 9 (the same 2 interiors), without a crash; `mw.travel_stress count=1134`: without
   a crash.
4. `mw.fly`: jank, GPU, and memory no worse than step 9, accounting for variance.
5. Python and C++ tests pass.
6. The owner opens doors in the game himself.

## 7. Risks

- For some doors the hinge is not at the model origin (hatches, double doors): the door will rotate in the wrong
  place. Mitigation: behavior as in the original (it also rotates around the origin); notable cases - in the report.
- A solid door will block the `mw.walk` route and interior entry points. Mitigation: `mw.crawl` will show new
  failures; the `mw.walk` route gets an opening step.
- The crash will not reproduce. Mitigation: close by the owner's criterion; PDB and the stress test remain for the
  future.

## 8. Execution

| Part | Executor |
|---|---|
| Cell plan: swing-door list, fixtures, and test | Muse, review by Opus |
| Pure door-state function and its test | Muse, review by Opus |
| Door component, gaze and E, HUD, `mw.door_swing_test`, `mw.walk` route | Opus |
| PDB in the build, `mw.travel_stress` | Opus |
| Runs and crash analysis | Opus (tooling); report - Muse based on facts, review by Opus |
