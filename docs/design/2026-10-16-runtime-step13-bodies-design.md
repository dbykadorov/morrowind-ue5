# Runtime plan step 13: bodies, skinning probe

Date: 2026-10-16. Status: approved by the owner on 2026-10-16.

Basis: roadmap, stage 1 "Bodies" (estimated 3-4 steps).
Behavior reference - OpenMW (`components/nifosg`, `apps/openmw/mwrender/npcanimation.cpp`,
`creatureanimation.cpp`); no OpenMW frames (owner decision), the owner judges the appearance.

## 1. Goal and scope

Currently NPC_ and CREA records are skipped during cell loading (about 1500 actors per `mw.fly` flight). After
stage 1 the inhabitants and creatures stand in their places in the bind pose, with collision. The stage is split
into steps:

- **step 13 (this document): probe.** Skeleton and skinning from NIF at runtime on one creature and one NPC in
  Seyda Neen; choosing the skinning method by measurements; NPC_, CREA and BODY records in content;
- step 14: all NPCs - body assembly from parts by race and gender, head and hair from the NPC_ record;
- step 15: all creatures, actor collision, performance (flight and walk-through).

Included in step 13:

- NPC_ records (race, gender, head, hair, model), CREA (model), BODY (body part, race, gender, model) in
  `MwContent` and the Python reference;
- skeleton from NIF: `NiNode` nodes with transforms, bones from `NiSkinInstance` and `NiSkinData` (already read
  by step 8, data currently discarded);
- skinning: vertices and weights from `NiSkinData`, bound to the skeleton bones;
- two implementations for the probe (see question 1) and measurements: build time, frame, memory at 1, 10 and 100
  copies;
- in Seyda Neen in their places: one creature (from the inventory - e.g. a mudcrab) and one NPC (body from race
  parts, head, hair) in the bind pose;
- the `mw.actor_probe <id> count=<n>` command: places n copies of the actor in front of the camera, writes
  measurements to the log;
- probe frames (mudcrab and NPC in Seyda Neen) for the owner.

Not in this step: all other actors (steps 14-15), animation and idle pose (stage 2), clothing, armor and weapons
on the body (stage 2), AI, dialogue, names above the head, actor collision (step 15).

## 2. Owner decisions (2026-10-16)

| Question | Decision |
|---|---|
| Skinning method | Probe two methods and choose by measurements: an Unreal skeletal mesh assembled at runtime (target), and CPU skinning in a procedural mesh (fallback); measurements at 1, 10 and 100 copies |
| Where actors appear after stage 1 | Everywhere the world is built; performance is verified by flight and walk-through |
| Clothing before stage 2 | Stage 1 shows bodies from race parts without clothing; clothing and armor are stage 2 |
| Comparison with OpenMW | No OpenMW frames: the owner judges it himself in the game |

## 3. Design

### 3.1. Data

- `MwEsmParse` and `MwContent`: NPC_, CREA, BODY; the rule for selecting body parts by race and gender - Python
  reference (`tools/tes3tool/bodies.py`) based on OpenMW `npcanimation.cpp` (which body parts a race has, what is
  taken from the NPC_ record).
- `Data/MwNifSkeleton`: NIF node tree with transforms in the bind pose, skin bone list, vertex weights; reference -
  Python on top of the es3 library (like `nif_reference.py` from step 8) and, where needed, OpenMW.
- Axes and units - the same as for static meshes (`MwCoords`), cross-checking bind-pose vertex positions against
  the static mesh of the same NIF.

### 3.2. World

- An actor is a separate cell component (like the doors from step 10), with a mesh built by the chosen method.
- Creature and body-part models are cached by key, like static meshes.

### 3.3. Performance

The goal of the probe is numbers for the choice: building one actor (ms), frame (GPU, game thread) and memory at
1, 10 and 100 copies for each method.

## 4. Verification

### 4.1. Automated tests

- NPC_, CREA, BODY - C++ against Python via fixtures.
- Skeleton and weights - C++ against the Python reference via fixtures; bind-pose vertex positions of the skinned
  mesh equal the positions of the static mesh of the same NIF (step 8) within tolerance.

### 4.2. Acceptance run

1. `mw.verify_skeletons`: for all creature and body-part models in Morrowind.esm the skeleton and weights match
   the reference.
2. `mw.actor_probe` for a creature and an NPC: measurements of both methods at 1, 10, 100 copies in the report;
   the method is chosen.
3. Frames of the mudcrab and the NPC in Seyda Neen; judged by the owner (no OpenMW frames).
4. `mw.walk`, `mw.crawl`, `mw.fly`: no worse than step 12.
5. Python and C++ tests pass.
6. The owner looks at the probe in the game.

## 5. Risks

- Skeletal mesh without the editor. In Unreal, assembling a skeletal mesh from source data is editor code; at
  runtime only manual filling of render buffers is available (`AllocateResourceForRendering`, `InitResources`).
  Mitigation: the probe tests exactly this; the fallback path is CPU skinning.
- Bone axis and scale. NIF stores node transforms and bind matrices in its own way. Mitigation: cross-check the
  bind pose against the already verified static mesh of the same NIF.
- Body parts. An NPC is assembled from about ten parts on the shared `base_anim.nif` skeleton. Mitigation: step 13
  has one NPC; the part-selection rules follow the Python reference based on OpenMW.

## 6. Inventory (Muse, checked by Opus)

All three ESMs: 3041 NPC_ records, 396 CREA, 1387 BODY. Seyda Neen and surroundings (9 island cells from -3,-10 to
-1,-8 and 13 interiors "Seyda Neen..."): 34 actors - 32 NPCs of eight races (Argonian, Breton, Dark Elf, High Elf,
Imperial, Nord, Redguard, Wood Elf) and 2 creatures (Mudcrab - `r\CaveMudcrab.NIF` in cell -2,-9, Guar -
`r\Guar.NIF` in -1,-8). They need 54 models (heads, hair, creatures); all heads and hair have BODY records.
Cell -2,-9 contains, among others, Fargoth, Vodunius Nuccius and the guards.

Probe candidates: Mudcrab (-2,-9) and Fargoth (Wood Elf, -2,-9).

## 7. Execution

The local model window is 32768 tokens: Muse tasks are one file with a test each, Python first, then C++.

| Part | Executor |
|---|---|
| Inventory of Seyda Neen actors (NPC_, CREA, BODY, models) | Muse, checked by Opus |
| NPC_, CREA, BODY: Python, then C++ via fixtures | Muse, checked by Opus |
| Skeleton and weights reference (Python on top of es3) and fixtures | Opus; individual functions - Muse |
| `Data/MwNifSkeleton` in C++ | Muse via fixtures, checked by Opus |
| Skeletal mesh at runtime, CPU skinning, actor in the cell, `mw.actor_probe`, `mw.verify_skeletons` | Opus |
| Runs; report - Muse based on facts, checked by Opus | Opus |
