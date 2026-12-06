# Runtime plan step 13: report

Date: 2026-10-16. Status: accepted by the owner on 2026-10-16. Specification: [2026-10-16-runtime-step13-bodies-design.md](../design/2026-10-16-runtime-step13-bodies-design.md).

The game now assembles a skinned actor from its own files - a creature from its own NIF, an NPC from body parts on the base_anim.nif skeleton - and draws it in two ways; the probe picked the skeletal mesh on the GPU. Actors are not yet placed into cells (step 14).

## Data

- Morrowind.esm survey (merged): 3041 NPC_ records, 396 CREA, 1387 BODY. Seyda Neen (cell -2,-9 and surroundings): 34 actors, 32 NPCs and 2 creatures (a crab r\CaveMudcrab.NIF in -2,-9, a guar in -1,-8).
- Skinning by OpenMW's rule (riggeometry.cpp): a vertex is the sum over bones of weight times the bone's world transform times the bone's inverse bind matrix; NiSkinData's global transform is ignored; the file's node pose is the bind pose.
- Body parts by OpenMW's rule (npcanimation.cpp): the part type determines the bone; skinned parts take the shape whose name matches the filter or "tri " plus the filter; rigid parts hang on a bone, mirrored on x for bones with "Left"; hair hangs on "Head" with the filter "hair". The skeleton is meshes/base_anim.nif (base_anim_female.nif for the female body). Fargoth has 21 body parts.
- No clothing or armor (stage 2, owner's decision).

## Differences from OpenMW and simplifications

- The skeletal mesh is assembled at runtime.
- MwSkeletalMeshBuilder stores at most 4 influences per vertex; BoneOffset is not handled.
- Clothing and armor deferred to stage 2 (owner's decision).

## Comparison against the reference

- Reference: the skinning rule and the body-part rule from the OpenMW sources (riggeometry.cpp, npcanimation.cpp); for mw.verify_skeletons the reference is built on top of es3 (the OpenMW rule on top of reading es3 files).
- mw.verify_skeletons: models=6 shapes=30 points=5345 bad=0 max_dist 0.
- Full comparison: all creature and body-part models of Morrowind.esm and both base_anim skeletons - models=1125 shapes=3251 points=354510 bad=0 max_dist 0. Before that, 12 creature models the game could not read: 6 NIF block types (NiBillboardNode, NiBSPArrayController, NiMaterialColorController, NiVertWeightsExtraData, NiPosData, NiShadeProperty) added, test NifBillboard.
- 242 shapes the game does not place by its own rule are not compared: 191 Tri Shadow, 45 hidden, 6 under NiBillboardNode (heart_akulakhan.nif). Vertices are compared, not bone lists and weights as data. Tribunal and Bloodmoon records are not included: the game loads only Morrowind.esm.
- The "skinned equals static" comparison is wrong; the rule is confirmed by plausibility: the crab stands on the ground (min z -5 instead of -35 in the original form), the elf's body comes out in a T-pose.

## Probe

Command mw.actor_probe, crab; figures are frame ms / game-thread ms.

| Copies | GPU | CPU |
|---|---|---|
| 1 | 9.0 / 3.5 | 8.7 / 3.3 |
| 10 | 8.3 / 3.5 | 8.4 / 4.3 |
| 100 | 9.5 / 4.3 | 26.9 / 15.6 |

- Fargoth on the GPU: 21 parts, 61 bones, 27 sections, 2194 vertices, frame 11-18 ms.
- Choice: the skeletal mesh assembled at runtime (GPU); CPU skinning remains the fallback path.
- Frames: runtime/cache/reports/s13_shots/ (*_gpu2.png are GPU frames with textures). The probe's spawn point is in the water.
- The GPU frames were gray until the five world materials were given the used_with_skeletal_mesh flag.

## Runs

- mw.walk: passed.
- mw.fly, 3 runs: hitches 0, 0, 0; mem_peak_mb 1822, 1815, 1808 (step 12: 1795-1804).
- mw.crawl: cells=1134 failed=2 (ken's test hole, Magas Volar - the same two as before), median_ms=227 max_ms=461 (step 12: 239 / 484).
- pytest: 371 passed. UE tests: 56, 0 failed (after the full comparison).

## Step acceptance (specification section 4.2)

| Item | Status |
|---|---|
| 1. mw.verify_skeletons for all creature and body-part models | done - 1125 models, bad=0, max_dist 0; 242 shapes the game does not place are not compared |
| 2. Probe both methods at 1, 10, 100 copies, choose the method | done for the crab; Fargoth only on the GPU; GPU chosen |
| 3. Frames of the crab and the NPC | taken; the owner looked |
| 4. mw.walk, mw.crawl, mw.fly no worse than step 12 | done |
| 5. Python and C++ tests pass | done - pytest 371 passed, UE tests 56, 0 failed |
| 6. Owner looks at the probe in the game | done - the owner looked at the probe on 2026-10-16 |

## What remains open

- Actors are not placed into cells (step 14); creatures and actor collision - step 15.
- 6 shapes under NiBillboardNode are not placed by the game (billboard not done); Tribunal and Bloodmoon not compared.
- The probe's spawn point is in the water.
- MwSkeletalMeshBuilder stores at most 4 influences per vertex; BoneOffset is not handled.

## Tech debt

- From step 12, unchanged: Ashstorm and Blight look like Overcast.
