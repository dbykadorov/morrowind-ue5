# Runtime plan step 17: report

Date: 2026-10-18. Status: accepted by the owner 2026-10-18. Specification: [2026-10-18-runtime-step17-animation-design.md](../design/2026-10-18-runtime-step17-animation-design.md). Plan: 230-runtime-step17-animation.md.

Commits for runtime/step17: 8ad031b spec and plan; 6a631fb animation data, Data/MwAnim, mw.verify_anim; 2074379 note on the PSO cache; 05ee244 Morrowind font reader; 03bdbf8 survey and rule of clothes and armour; 9620786 backlog NICE TO HAVE; 7e676df idle animation in the world, mw.anim_probe.

Mudcrabs, fartgots and the other actors of the starting cells now stand in their idle animation, read from the game's KF files and computed by the OpenMW rule, instead of the bind pose; the remaining actors and their cost are step 18.

## Owner decisions

The owner's answers to four questions (2026-10-18).

- 1: our own KF key evaluator following the OpenMW rule, with the pose handed to the engine by our own AnimInstance node, without UAnimSequence.
- 2: the probe on the mudcrab and the fartgot, all actors in step 18.
- 3: the Idle group on a loop, the phase set by a reference to the actor; Idle2-9 later, from AI data.
- 4: acceptance (item 4 of the specification) by bone poses equal to the reference ones, the cycle frames and the look in the game, the cost at 1/10/100 copies, three short mw.fly runs; no full runs.
- Later: large tasks for Muse in parts, one big run at the end.

## Data

- A KF is a NIF with an NiSequenceStreamHelper root, key controllers bound to bones by name, keys are textual; the mudcrab's KF is meshes\r\xcavemudcrab.kf, the NPC skeleton is meshes\xbase_anim.kf (130 groups).
- Key types per OpenMW: 1 linear, 2 quadratic (hermite), 3 TCB (read, then interpolated linearly, as OpenMW 0.48 does), 4 XYZ rotation, 5 constant; rotations via slerp. A group loops between "loop start" and "loop stop".
- The OpenMW headers with interpolation (nifkey.hpp, nifosg/controller.hpp) were taken by Muse from the tag openmw-48-rc12.1; the controller verified that they are byte-for-byte equal to 0.48.0.
- mw.verify_anim: kfs=2 bones=63 poses=504 bad=0 max_quat=0.00000051 max_dist=0.000004 max_scale=0.

## World

- MwAnimSource: the model's KF is read once and shared, bones are matched by name, the group time wraps between its cyclic keys; reading happens on a worker that places the body parts.
- UMwAnimInstance: our own animation node without Blueprint writes the local pose of every bone each frame; a bone without a channel stays in the bind pose. In step 17 this is Idle for the actors of the starting cells (mw.Anim.Idle).
- xbase_anim_female.kf has no "idle" group (only idle4, idle5, walkforward): female NPCs stay in the bind pose in step 17; OpenMW picks at random between idle and idle1-8 - that is step 18.
- Idle on each incoming cell gave 3, 5 and 7 hitches of 50-107 ms in a short mw.fly (render thread, graphics pipeline states of animated skeletal meshes); for step 17 this is limited to the starting cells.
- Note: the console value must be written as "mw.Anim.Idle 0", not "=0".

## Cost

mw.anim_probe measurements (ms: frame / game thread / GPU), with animation.

- Mudcrab: 1 copy 9.9 / 3.6 / 8.2; 10 copies 9.5 / 3.5 / 5.4-5.6; 100 copies 13.0 / 4.2-4.9 / 10.6-10.7.
- Fartgot: 1 copy 10.7-11.1 / 3.6-3.9 / 8.8-9.2; 10 copies 10.3-10.7 / 3.4-3.8 / 5.4; 100 copies 24.2-24.5 / 4.7-5.3 / 12.0-12.4. The game thread at 100 copies grows by 1-1.5 ms; 100 fartgots stand on the render thread (27 sections per NPC, about 2700 draw calls) - that is step 18.
- Short mw.fly with idle in the starting cells: hitches 0, 1, 1, mem_peak_mb 1974, 1975, 1991; with idle disabled: 0, 1.

## Frames and review

- runtime/cache/reports/s17_frames/: 6 frames of the mudcrab and fartgot idle cycles; the fartgot stands in the idle pose (arms lowered), not in the bind pose; frames of one cycle differ little (idle is a slight breathing motion). The owner reviewed the result in the game on 2026-10-18.
- Tests: pytest 554 passed; UE tests 66, 0 failed.

## Side work

Done during task B, Python and read-only.

- Rule of clothes and armour (for step 19): 2675 NPCs, 2652 dressed, 12018 items, missing BODY 0, missing models 0; the fartgot has: shirt, pants, boots, ring.
- Font reader: four game fonts read the same way OpenMW's fontloader reads them; there are no Cyrillic glyphs.
- Note docs/notes/2026-10-pso-cache.md on the graphics pipeline state cache: the bundled pipeline cache removes the start hitch and applies to our runtime's materials.
- ai/backlog-nice-to-have.md and the UI section in the roadmap (owner's notes).

## Execution

- Muse, with logs and intermediate checks every 10 minutes: task A (about 260 tool calls), task B (about 3 hours, two context compactions; after them it rewrote its own files and took them for records of another process - no other task wrote there), three side tasks in free slots.
- Controller: specification, plan, source loading, reviews, merges, frames.

## Step acceptance

| Item | Status |
|---|---|
| 1. Bone poses equal to the reference ones | done (504 poses, bad 0) |
| 2. Cycle frames and the look in the game | done; the owner reviewed in the game |
| 3. Cost at 1/10/100 copies | measured (with animation) |
| 4. Three short mw.fly runs and tests | hitches 0, 1, 1; tests pass |

## What remains open

- Idle for all actors and its cost, graphics pipeline states of animated meshes, idle groups for female NPCs: step 18.
- A measurement without animation at 1/10/100 copies for comparison has not been reported.
- Clothes and armour: step 19.