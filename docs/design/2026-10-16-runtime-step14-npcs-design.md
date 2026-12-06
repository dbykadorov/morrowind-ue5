# Runtime plan step 14: all NPCs

Date: 2026-10-16. Status: approved by the owner on 2026-10-16.

Basis: roadmap, stage 1 "Bodies"; step 13
([report](../probes/2026-10-runtime-step13.md)) chose the skeletal mesh assembled at runtime (GPU) and verified
skinning for all 1125 creature and body-part models. Behavior reference - OpenMW (`npcanimation.cpp`,
`actors.cpp`); no OpenMW frames, the owner judges the appearance.

## 1. Goal and scope

Currently NPC_ references in cells are skipped (`skipped:[actor=...]` in the loading summary). After step 14 every
NPC stands in its place in the cell - outside and in interiors - with a body made of parts for its race and
gender, with its own head and hair, in the bind pose, without clothing (step 13 decision).

Included:

- an NPC actor in the cell: a component, like the doors from step 10; reference position and rotation; appears and
  unloads with the cell;
- body per the step 13 rule (`MwBodies`), skeleton `base_anim.nif` / `base_anim_female.nif`; for beast races
  (Argonian, Khajiit) - their parts (tail, feet) per the OpenMW rule;
- NPCs with their own model in the record (MODL not empty, e.g. Vivec): the model instead of the default skeleton,
  as in OpenMW;
- cache of assembled meshes and stutter-free assembly (see question 1);
- loading summary: `npcs=`, `npc_build_ms=`, `failed_npcs=`; `skipped:[actor=]` counts only creatures;
- `mw.npcs` - list of NPCs in the current cells (id, race, gender, parts, whether built);
- open questions from step 13: probe spawn point on land; BoneOffset; up to 8 influences per vertex, if needed.

Not included: creatures and actor collision (step 15), clothing, armor, weapons, animation (stage 2), AI,
dialogue, names.

## 2. Owner decisions (2026-10-16)

Answered for all four questions - the recommended options: 1a, 2a, 3a, 4a.

| # | Question | Options | Recommendation |
|---|---|---|---|
| 1 | How to assemble the NPC body | a) one skeletal mesh per NPC from all parts, cache by part set (1 draw call per NPC; build 11-18 ms, each NPC has its own head - the cache helps little); b) a skeletal mesh per body part, shared by all NPCs, parts follow the leading skeleton (built once per part, but about 20 draw calls per NPC) | a), building in batches across frames to avoid stutter; b) - the fallback if the build measurement during flight is bad |
| 2 | Height and build by race | a) scale by race height and weight (RACE: height, weight), like OpenMW; b) all the same size | a) |
| 3 | Where to verify | a) Seyda Neen and Balmora (frames), flight and walk-through as before; b) Seyda Neen only | a) |
| 4 | Performance threshold | a) flight: 0 stutters, memory peak no more than 15 % above step 13, walk-through median no higher than 300 ms; b) a different threshold | a) |

## 3. Design

### 3.1. Data

- RACE in `MwEsmParse` and `MwContent` (height and weight by gender, if question 2a); Python reference and fixture.
- Cell NPC_ references in `MwCellSource`: id, position, rotation, reference scale.
- The `MwBodies` part rule (step 13) - unchanged, plus beast races and the NPC's own model; Python reference
  `bodies.py` based on OpenMW.

### 3.2. World

- `UMwNpcComponent` (or actor): assembles `FMwSkinnedMesh` from parts (`MwPartsToSkinned`) and
  `MwSkeletalMeshBuilder`; part meshes are cached by path, assembled NPCs by part set.
- Building in a queue with a per-frame budget (like the collision from step 7); the NPC appears once built.
- Materials - the same MI_ as for statics (the skeletal mesh flag has been in place since step 13).

## 4. Verification

### 4.1. Automated tests

- RACE and NPC_ references - C++ against Python via fixtures.
- Beast-race parts and NPCs with their own model - against the `bodies.py` reference.
- NPC build from a fixture: bone count, sections, vertices.

### 4.2. Acceptance run

1. `mw.npcs` in Seyda Neen: all 32 NPCs built, `failed_npcs=0`.
2. Walk-through of all cells: all Morrowind.esm NPCs assemble without errors (`failed_npcs` across all cells = 0
   or a list of reasons).
3. Frames of Seyda Neen and Balmora with NPCs; judged by the owner.
4. `mw.walk`, `mw.crawl`, `mw.fly` within the threshold from question 4.
5. Python and C++ tests pass.
6. The owner looks in the game.

## 5. Risks

- Build time: about 1500 actors per flight at 11-18 ms each - up to 20 s of work. Mitigation: queue with a budget,
  part cache; if insufficient - option 1b.
- Memory: a separate mesh per NPC. Mitigation: measurement during flight, unloading with the cell.
- Beast races and special NPCs - parts not covered by the probe. Mitigation: the Python reference and a
  walk-through check.

## 6. Execution

Muse - 256K profile, 4 slots: large tasks (code, fixture, test, command). Opus - specification, tasks, diff
review, runs.

| Part | Executor |
|---|---|
| RACE, NPC_ references, Python reference and fixtures | Muse, checked by Opus |
| Beast races and the own model in `bodies.py` and `MwBodies` | Muse, checked by Opus |
| `UMwNpcComponent`, build queue, cache, summary, `mw.npcs` | Muse, checked by Opus |
| Runs, frames, facts; report - Muse | Opus / Muse |
