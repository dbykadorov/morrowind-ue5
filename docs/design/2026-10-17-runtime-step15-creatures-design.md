# Runtime plan step 15: creatures and actor collision

Date: 2026-10-17. Status: approved by the owner on 2026-10-17.

Basis: roadmap, stage 1 "Bodies", final step. Steps 13 and
14 ([report](../probes/2026-10-runtime-step14.md)) delivered skinning for all models and all NPCs in cells. The
reference behavior is OpenMW 0.48 (`mwphysics/actor.cpp`, `mwmechanics/levelledlist.hpp`, `esm3/loadcrea.hpp`).

## 1. Goal and scope

After step 15, all Morrowind.esm creatures are present in cells, and the player collides with NPCs and creatures
instead of passing through them. Stage 1 is closed with this step.

In scope:

- creatures in cells: the same path as NPCs in step 14 (budgeted queue, mesh cache per model); a creature model is
  its own skeleton (`MwNifToSkinned`, step 13); reference scale;
- creature leveled lists (LEVC): creature selection by the OpenMW rule (see question 1);
- actor collision: one collider per NPC and per creature by the OpenMW rule (see question 2);
- load summary: `creatures=`, `creatures_built=`, `failed_creatures=`, `leveled_none=`; `skipped:[actor=]`
  disappears; `mw.creatures` mirrors `mw.npcs`;
- inventory fix: CREA flags (Bipedal 0x01, Respawn 0x02, Weapon 0x04, Swims 0x10, Flies 0x20, Walks 0x40,
  Essential 0x80 - `loadcrea.hpp`).

Out of scope: AI, movement, animation (stage 2), clothing and weapons (stage 2), Tribunal and Bloodmoon (the game
loads only Morrowind.esm), combat.

## 2. Inventory (Muse, verified by Opus)

Morrowind.esm: 260 CREA, 116 LEVC; 7215 creature references (5415 outside, 1800 in interiors), of which 6352 point
to leveled lists; creatures in 1444 cells, up to 20 per cell, median 5; 58 references on the island of Seyda Neen;
51 models needed, all cross-checked against the step 13 reference.

Collision: no creature model has a `RootCollisionNode`; each has exactly one `NiBoxBV` on the "Bounding Box" node
(center and half-extents). OpenMW (`actor.cpp:7`) takes the actor collider from exactly this box
(`mCollisionBox`); if there is no box - from the bounds of the mesh's collision shape (`actor.cpp:20-34`). Shape:
a box whose x and y half-extents are nearly equal (difference less than 2.2) - by configuration (axis-aligned box,
oriented box, or cylinder); otherwise an oriented box (`actor.cpp:41-66`).

Leveled list (`levelledlist.hpp`): with probability ChanceNone - nobody; otherwise candidates are entries whose
level is not above the player's level (only the highest such level, unless the "all levels" flag is set); selection
is random; a nested list is expanded by the same rule.

## 3. Owner decisions (2026-10-17)

| # | Question | Decision |
|---|---|---|
| 1 | Player level for leveled lists | 1, as in a new game; seed per reference - the same creatures on repeated loads |
| 2 | Actor collider shape | box by the OpenMW rule from NiBoxBV, rotates with the actor |
| 3 | Where the actor stands vertically | as-is per the reference, no falling; gravity and movement are stage 2 |
| 4 | Acceptance runs and thresholds | full set (walk, crawl, fly x3): 0 hitches, memory: peak up to 2.5 GB (owner 2026-10-17; was +15 % over step 14), traversal median up to 300 ms |

## 4. Design

### 4.1. Data

- CREA: model, flags, scale (available since step 13; flags per `loadcrea.hpp`); LEVC: ChanceNone, flags, entries
  (id, level) - Python reference, fixture, C++.
- Cell CREA references - as a separate list in the cell document, like NPC_ in step 14.
- The leveled-list rule - a function with an explicit random number generator (seed per reference, so a cell yields
  the same creatures on repeated loads); Python reference.
- Model collision box: `NiBoxBV` of the "Bounding Box" node (for NPCs - the `base_anim` skeleton), fallback path -
  mesh bounds.

### 4.2. World

- A creature in a cell - like an NPC in step 14: phase queue, mesh cache per model (creatures share one model among
  many - the cache works), one shown per frame.
- Actor collider - a collision component of the same actor; a channel that blocks the player; no rigid-body physics.

## 5. Verification

### 5.1. Automated tests

- LEVC and the selection rule - C++ against Python via fixtures (ChanceNone, levels, all-levels flag, nested
  list, same seed - same creature).
- Collision box - against the inventory for all 51 models and NPC skeletons.

### 5.2. Acceptance run

1. Traversal of all cells: `failed_creatures=0` (or a list of reasons).
2. `mw.creatures` on the island of Seyda Neen: a crab and a guar in place.
3. The player does not pass through NPCs and creatures (check command: a player step into an actor is blocked).
4. Frames: crab and guar in Seyda Neen, creatures in an Interior (cave); evaluated by the owner.
5. Runs per the answer to question 4.
6. Python and C++ tests pass.

## 6. Risks

- 7215 creatures and about 1500 actors with collision during a fly-through: load on physics and on hitches.
  Mitigation: the collider is a simple box, no rigid-body physics; measured with a short fly-through on every change.
- Leveled lists depend on the player's level, which does not exist in the game yet. Mitigation: question 1.

## 7. Execution

Muse with a journal: tasks - data (CREA, LEVC, references, rule, fixtures), world (creatures in the queue), actor
collision; every change - tests and no more than 3 short fly-throughs (`mw.fly short`). Opus - specification,
tasks, diff review, acceptance. The full set of runs - only with the owner's permission.
