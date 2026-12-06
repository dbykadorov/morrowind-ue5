# Runtime Plan Step 5: Walking, Collisions, Swimming

Date: 2026-10-06. Status: implemented, accepted by the owner on 2026-10-07 (report [2026-10-runtime-step5.md](../probes/2026-10-runtime-step5.md)).

Basis: [ADR 0002](../decisions/0002-runtime-loading.md), step 5 in the master plan,
probe P1 in the [step 1 report](../probes/2026-10-runtime-step1.md), the [step 4 specification](2026-10-04-runtime-step4-interiors-design.md),
open items from the [step 4 report](../probes/2026-10-runtime-step4.md).

## 1. Goal and Scope

The island and interiors can be walked on foot: the character stands on the ground and floors, bumps into walls,
passes through doors with the E key, swims in water. Flight remains a debug mode.

Included in the step:

- world collision from mesh and landscape triangles;
- first-person character with a capsule, walking, running, jumping;
- walking - flight switching;
- simple swimming in the ocean and in interior water;
- interior start point via doors leading into a cell (like `coc` in OpenMW);
- the `mw.walk` automroute and collision checks in `mw.crawl`.

Not included in the step:

- actors and creatures, the player model, third person, animations;
- fall damage, underwater breathing, fatigue;
- collision from NIF (`RootCollisionNode`) - a separate task, if triangles are not enough;
- locks and door scripts.

## 2. Owner Decisions (2026-10-06)

| Question | Decision |
|---|---|
| Collision shape | Mesh triangles (as in probe P1) |
| Character | UE `ACharacter`: capsule and `CharacterMovement`, numbers as in Morrowind |
| Swimming | Included, simple: surfacing and submerging, no breathing or damage |
| Mode | Start on foot; F toggles flight |
| Camera | First person only |
| Small stuff and grass | No collision by record type and by model list |
| Interior start point | Like OpenMW: destination point of the first door leading into the cell, otherwise the center |
| Acceptance | `mw.walk`, flight no worse than step 4, `mw.crawl` with floor checks |

## 3. Data

### 3.1. Which references get collision

- Collision exists for the landscape and for references of types `STAT`, `DOOR`, `ACTI`, `CONT`.
- Without collision: all other types (`MISC`, `WEAP`, `ARMO`, `CLOT`, `BOOK`, `INGR`, `ALCH`, `APPA`, `LOCK`,
  `PROB`, `REPA`, `LIGH` and other items).
- Models from the `no_collision_models` list in the scene config also have no collision (grass and small flora). The
  list is built from the model catalog (`f\flora_grass_*` and similar) and is written into the config explicitly,
  without patterns in code.
- The rule lives in Python (`scene.py`) and in C++ (`MwSceneRules`) and is checked against a Python reference, like
  the step 2 skip rules.
- The flag goes into the cell plan, not into the cell document: the cell document format does not change (stays 3).

### 3.2. Doors into a cell

- The pipeline collects for each interior a list of destination points of doors leading into it (the `door.cell`
  field of references from all scene cells).
- The scene description (format 3) gets an `entry` field in `index.interiors`: `{"pos", "rot"}` of the first such
  door in cell traversal order (the island by grid sort, then interiors by name) or `null`.
- A pointer of the old version (2) is an error "run pipeline.py extract", as with previous format changes.

## 4. Architecture

### 4.1. Mesh collision

- The collision body is built once per mesh (`UBodySetup` with `CTF_UseComplexAsSimple`), not per instance.
  `ISM` instances with collision share the common body.
- Cooking is asynchronous (`UBodySetup::CreatePhysicsMeshesAsync` or the UE 5.8 equivalent). A cell is considered
  ready for walking when the bodies of all its colliding meshes are ready. Until then the cell is visible but not
  solid.
- Meshes with and without collision are different `ISM` groups (one model in one cell can be both only through
  different record types; the group is chosen by the plan flag).
- Landscape: collision from the landscape component's triangles, via the same asynchronous path.
- Door: the door component gets the mesh collision (a closed door is a wall); the view box stays.
- The loading summary line gets `collision_ms=` (cooking time) and `solid_cells=`.
- The step 3 sweep frees the bodies together with the meshes.

### 4.2. Character

- A new pawn `AMwWalkPawn` (derived from `ACharacter`): capsule, `CharacterMovement`, camera at eye height.
- The numbers (capsule height and radius, walking and running speed, step height, jump, maximum slope, swimming
  speed) are taken from Morrowind: GMST entries of `Morrowind.esm` (`fWalkSpeedBase`, `fJumpAcrobaticsBase` and
  similar) and OpenMW 0.48 rules (`apps/openmw/mwmechanics`, `mwphysics`) for a character with average
  attributes. In the plan this is a task that writes the numbers with their source (file and lines, GMST name) into
  a specification table; the code takes them from one place (`MwWalkRules` in C++, a Python reference).
- While the cell under the character is not solid, movement is disabled (`MOVE_None`) and the character does not
  fall. As soon as the cell is solid - `MOVE_Walking`, and the character settles onto the floor.
- Controls: WASD, mouse, Space - jump, Shift - run (toggle as in Morrowind: hold), E - door, F - flight,
  F2 - cell list. There is no E pickup while walking.

### 4.3. Walking - flight switching

- F replaces the pawn with the flying pawn (`AMwFlyPawn` from steps 2-4) at the same position and rotation, and
  back again.
- From flight to walking: the character is placed at the current point; if there is collision there - 50 cm above
  the nearest floor found by a downward ray; if there is no floor within 10 000 cm - flight is kept, a message goes
  to the log.
- `mw.fly`, `mw.shots`, `mw.door_test`, `mw.crawl` work in flight (they enable it themselves) - their numbers are
  comparable with steps 3-4.

### 4.4. Swimming

- Water level: on the island - the scene's ocean level; in an interior - the cell's `water_height`.
- Capsule center below the water level - `MOVE_Swimming`; Space - up, C - down; at the surface the character keeps
  its head above water.
- The underwater tint and fog - as in step 4 (camera-based).

### 4.5. Start point

- `mw.coc`, `-MWStart`, F2: an interior with `entry` - the character goes to the `entry` point and rotation;
  without `entry` - the center of the bounds (as in step 4). The island - the cell center above the landscape, as
  now.
- Travel through a door does not change: the door's destination point.

## 5. Errors and Reporting

- The collision body failed to build (mesh without triangles, cooking error): the cell is still solid without that
  mesh, a warning goes to the log, a `failed_collision=` counter in the summary line.
- The character fell through (more than 2000 cm below the cell bounds or below the ocean floor): return to the last
  stable point, a warning to the log, a counter in `mw.stats`.
- `mw.stats` prints the mode (`walk`, `fly`, `swim`) and whether the cell under the character is solid.

## 6. Verification

### 6.1. Automated tests

- Python: the collision rule by type and model list; interior `entry` on game data (the Seyda Neen office,
  Vassamsi Grotto); character numbers from GMST.
- C++: references for the collision rule and character numbers; a cell from fixtures becomes solid after cooking, a
  downward ray hits the floor, a ray at an item without collision does not; the pawn does not fall before solidity
  and settles after it; the F switch preserves position; entering swimming by water level.

### 6.2. Acceptance run

On the owner's machine in a packaged build:

1. The `vvardenfell` cache build passes; the report shows the time and the number of models without collision by
   the list.
2. `mw.walk`: route Seyda Neen - the pier, two streets, the office door (E), the office, exit, entering the water
   until swimming. At each point: reached (within 100 cm), did not fall through, time. Exit code 0.
3. `mw.fly` with collision: hitches and GPU no worse than accepted in step 4 (step 4 report, "Flight with lanterns").
4. `mw.crawl`: all 1134 interiors; in each the character stands at the start point, and after 2 s of walking stands
   no lower than the cell bounds. A list of exceptions with reasons.
5. Python and C++ tests pass.

## 7. Risks

- Cooking triangles for a 5x5 ring may cause hitches during flight. Mitigation: asynchronous cooking, one body per
  mesh; if not enough - a collision body cache on disk (a separate owner decision).
- Triangles of fine geometry (fences, steps) may snag the capsule. Mitigation: step height from Morrowind; the
  remainder goes into the report, treatment via collision from NIF in a separate step.
- Doors whose destination points lie inside a wall or above the floor: while walking the character gets stuck or
  falls. This is game data; `mw.crawl` and `mw.walk` will show it, exceptions go into the report.

## 8. Execution

The plan is split so that bounded template-based tasks go to the local model (Muse), while task setup, integration,
and review go to the paid one:

- Muse: GMST numbers and references (Python, tests), the `no_collision_models` list, the collision rule in Python
  and C++ following the skip-rule template, the pointer's `entry` field and its tests, `mw.stats`.
- Paid executor: asynchronous cooking and cell readiness, the walking pawn and switching, swimming, `mw.walk`,
  acceptance.
- Every Muse result is checked by the controller: diff, tests, review by the paid model at the task boundary.
