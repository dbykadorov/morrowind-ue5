# Runtime plan step 18: idle for all actors

Date: 2026-10-18. Status: approved by the owner on 2026-10-18.

Basis: roadmap, stage 2; step 17
([report](../probes/2026-10-runtime-step17.md)) made idle work on the probe (actors of the starting cells). Reference -
OpenMW 0.48 (`npcanimation.cpp`, `animation.cpp`, `mwmechanics/character.cpp` - downloaded).

## 1. What we learned from step 17

- Animation is cheap for the game thread: 100 copies +1 - 1.5 ms.
- 100 Fargots - 24 ms per frame: NPCs have 27 mesh sections (about 2700 draw calls per 100 NPCs), bottlenecked on the
  render thread.
- Idle for all loaded actors caused hitches 3, 5, 7 of 50 - 107 ms in `mw.fly short`: compilation of graphics pipelines
  (PSO) for animated skeletal meshes when a cell appears. The note `docs/notes/2026-10-pso-cache.md` describes
  a PSO file cache that fixes this.
- Women had no idle. The cause was found in OpenMW (`npcanimation.cpp:515-524`): NPCs take animations in layers -
  first always `xbase_anim.kf`, then the KF of their skeleton (`base_anim_female`, `base_animkna`), then their own
  model; a later source overrides the groups of an earlier one. A woman gets `idle` from `xbase_anim.kf`. Step 17 took
  only one file.
- Idle in OpenMW: the `idle` group looping (`character.cpp:676-744`); idle2-9 variety is provided by the AI (AiWander) -
  later.

## 2. Goal and scope

All NPCs and creatures in all cells stand idle (layered animation sources as in OpenMW), without new hitches and with
an acceptable frame cost during the flyover. Out of scope: clothes (step 19), AI and idle2-9, walking.

## 3. Owner decisions (2026-10-18)

| # | Question | Decision |
|---|---|---|
| 1 | How to save on animation updates | less often at distance (frequency by distance, engine URO), actors outside the frame are not updated |
| 2 | NPC sections (render thread) | merge sections with the same material in the mesh builder; measure before/after |
| 3 | Hitches from animated mesh pipelines | PSO file cache in this step per the note docs/notes/2026-10-pso-cache.md (also fixes the startup hitch) |
| 4 | Acceptance runs | at the end fly x3 and crawl: no more hitches than step 15 (3, 3, 1), memory up to 2.5 GB, traversal median up to 300 ms; walk not needed |

## 4. Portions for Muse (owner's rule: small tasks, one big run at the end)

1. Layered animation sources per OpenMW (Python reference + C++), idle for women and beast races; verification
   `mw.verify_anim` on a female NPC.
2. Idle for all cell actors + the chosen update-saving option (question 1); a short flyover.
3. Sections (question 2), if chosen; measurement of 100 Fargots.
4. Hitches (question 3), if chosen; short flyovers.
5. Opus: the big run per the answer to question 4, frames, report.
