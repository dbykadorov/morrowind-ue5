# Runtime plan step 17: animation, idle probe

Date: 2026-10-18. Status: approved by the owner on 2026-10-18.

Basis: roadmap, stage 2 "Animation" (inhabitants breathe and stand in
an idle pose, dressed). Stage 1 was closed by steps 13-15: all actors stand in the bind pose on skeletal meshes built
at runtime. Behavior reference - OpenMW 0.48 (`mwrender/animation.cpp`, `npcanimation.cpp`, `creatureanimation.cpp`,
`nifosg/controller.cpp`, `nif/data.cpp`, `nif/controller.cpp` - downloaded into `vendor/OpenMW-src`).

## 1. How animation works in Morrowind

- Animations are stored separately from the model: for a model `x.nif` OpenMW looks for `x.kf` (`Animation::addAnimSource`,
  `animation.cpp:617`). NPCs take skeleton animations (`base_anim.nif` -> `xbase_anim.kf`; women and beast races have
  their own files, `npcanimation.cpp:519-535`); a creature uses its own model.
- A KF is a NIF with `NiKeyframeController` on bones (rotation, position, and scale keys in `NiKeyframeData`) and
  `NiTextKeyExtraData` with a list of text keys: `Idle: Start`, `Idle: Stop`, `Idle2: Start` ... An animation group is
  the time segment between `Start` and `Stop` of one name; idle is the `Idle` group, looping around.
- Our `MwNif` currently reads `NiKeyframeData` and `NiTextKeyExtraData` but discards the data.

## 2. Goal and scope of step 17

A probe, like step 13 for bodies: the crab and Fargot in Seyda Neen play idle (`Idle`) from the keys of their KFs, with
correct interpolation (linear, quadratic/TCB, as in OpenMW). Cost measurement on 1, 10, 100 copies. Step 18 - idle for
all actors with performance in mind; step 19 - clothes and armor.

Out of scope: walking and combat, AI-driven animation selection, footstep sounds via text keys (later), clothes (step 19).

## 3. Owner decisions (2026-10-18)

| # | Question | Decision |
|---|---|---|
| 1 | How to play bones | our own KF key evaluator following the OpenMW rule, the pose is handed to the engine via our own AnimInstance node; no UAnimSequence |
| 2 | Scope of step 17 | probe: the crab and Fargot; all actors - step 18 |
| 3 | Idle variety | the Idle group looping with a random phase (seed by reference); Idle2-9 driven by AI data - together with the AI |
| 4 | Acceptance criteria | bone pose matches the reference; idle storyboard and in-game viewing; measurement on 1/10/100 copies; three mw.fly short; full runs not needed |

## 4. Architecture (draft)

- Data: `MwNif` stores the keys (`NiKeyframeController` -> bone, `NiKeyframeData` -> keys with interpolation type) and
  the text keys; `Data/MwAnim`: groups by text keys, bone pose sampling over time following the OpenMW rule
  (`nifosg/controller.cpp`); a Python reference over es3 and fixtures, as in step 13.
- World: our own AnimInstance node (or an equivalent) takes the pose from `MwAnim` every frame; one instance of KF data
  per model, the actor holds only time and phase.
- Commands: `mw.anim_probe` (actor, copies, group), `mw.verify_anim` (bone pose at time moments against the reference).

## 5. Verification (draft)

- C++ bone pose against the Python reference at several moments of the `Idle` group for the crab and the NPC.
- Storyboard: several frames across the Idle cycle of the crab and Fargot; in-game viewing by the owner.
- `mw.anim_probe` measurement on 1, 10, 100 copies: frame, game thread, GPU; three `mw.fly short`.

## 6. Execution

Muse with a journal and intermediate checks; OpenMW sources downloaded in advance; frames are evaluated by Opus and the
owner (Muse cannot see images). The full set of runs - only with the owner's permission.
