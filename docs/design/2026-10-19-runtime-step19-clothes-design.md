# Runtime plan step 19: clothes and armor on NPCs

Date: 2026-10-19. Status: approved by the owner on 2026-10-19; the step was accepted by the owner on 2026-10-19
([report](../probes/2026-10-runtime-step19.md)).

Basis: roadmap, stage 2 (inhabitants are dressed); steps 17-18 gave
idle to all actors. Reference - OpenMW 0.48 (`npcanimation.cpp` updateParts and part priorities,
`inventorystore.cpp` autoEquip, `loadclot.hpp`, `loadarmo.hpp`, `levelledlist.hpp` - downloaded).

## 1. What is already done (groundwork, steps 17-18)

- Python rule `tools/tes3tool/equipment.py`: CLOT and ARMO records with references to body parts (BNAM - male,
  CNAM - female BODY part), NPC inventories (NPCO), selection of worn items per OpenMW autoEquip (without skills), final
  body parts by slots with the priorities from `npcanimation.cpp`. Morrowind.esm inventory: 2675 NPCs, 2652 dressed,
  12018 items, 0 missing BODY records and models; Fargot - shirt, pants, shoes, ring.
- In progress (Muse, without launching the game): porting the rule to C++ (`Data/MwEquipment`) and levelled items (LEVI)
  in inventories - 1493 inventory rows reference levelled lists.

## 2. Goal and scope

Every NPC stands idle in its own clothes and armor from its inventory, assembled into the same skeletal mesh as the body
(clothing parts replace body parts by slots). Out of scope: weapons and shields in hands (see question 3), changing
clothes during gameplay, the player's inventory.

## 3. Owner decisions (2026-10-19)

| # | Question | Decision |
|---|---|---|
| 1 | What the NPC wears | per OpenMW autoEquip from the inventory; levelled lists (LEVI) at level 1 with a seed by reference |
| 2 | Armor and skills | skills are not taken into account for now (guards in armor); skills - with stage 7 |
| 3 | Weapons and shields | do not show (in the original, sheathed weapons are invisible); in hands - together with combat |
| 4 | Acceptance and runs | frames of Fargot, a guard, and a Balmora street (evaluated by the owner), in-game viewing; at the end fly x3 and crawl (owner 2026-10-19: three short flyovers instead of full fly) with the step 18 thresholds (hitches - open question, memory up to 2.5 GB (owner 2026-10-19: the limit was raised to 5 and 7 GB while memory growth was considered the price of dressed NPCs; the cause turned out to be runs without a window and without a frame-rate cap; after the fix the limit was returned to the step 18 value of 2.5 GB), traversal median up to 300 ms) |

## 4. Portions for Muse (small tasks, one big run at the end)

1. (done, c450613) The equipment rule in C++ against the Python fixture.
2. (done) Levelled items LEVI: records, rule, inventory recount (2655 NPCs dressed, 12127 items).
3. Assembling NPCs with clothes: clothing parts in `MwPartsToSkinned` instead of body parts by slots, model cache key
  with equipment; frames of Fargot and a guard.
4. Verification across all NPCs: traversal without assembly failures, measurement of 100 dressed Fargots (the number of
  sections will grow - the step 18 merge).
5. Opus: the big run, frames, report.
