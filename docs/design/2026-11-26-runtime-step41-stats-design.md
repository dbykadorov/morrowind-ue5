# Step 41: character stats

Basis: the order agreed with the owner on 26.11.2026 after the first scene: stats -> movement AI -> melee -> magic -> character creation (settings if needed, credits at the end). Reference is OpenMW 0.48 (`vendor/OpenMW-src`, tag openmw-0.48.0; missing files are downloaded there as well, not into git).

## 1. Why

The player, NPCs, and creatures must get real attributes, skills, health, magicka, and fatigue. Combat, magic, and character creation rest on this. Without it, dialogue filters that check the player's skills and attributes compare against zeros, and script functions like `GetHealth` and `ModSkill` are unsupported.

Owner decisions of 26.11:
- option B "show and grow", split into two steps;
- step 41 - stats;
- step 42 - growth: rest and waiting with level increase, book reading window, training at a trainer;
- the path is porting OpenMW logic into a data module with a Python reference;
- default character - Dunmer, class Battlemage, birthsign The Mage.

## 2. Goals, non-goals, anti-goals

Goals:
1. `CLAS`, `BSGN`, `SKIL`, `SPEL`, `MGEF` records are read. From `RACE` and `GMST` we take what the stats need.
2. Player: class and birthsign in `config/player.json`. Starting attributes, skills, health, magicka, and fatigue are computed as in OpenMW's `MechanicsManager::buildPlayer`.
3. NPCs: values from the record; with the auto-calc flag - `autoCalculateAttributes`/`autoCalculateSkills` and dynamics. Creatures - values from `NPDT`.
4. Permanent race and birthsign abilities (`SPEL` of type Ability) with Fortify Attribute, Fortify Skill, and Fortify Maximum Magicka effects change the displayed values. Other ability effects are recorded and visible in the window but do not apply (that is the magic step).
5. HUD: three bars (health, magicka, fatigue) at the bottom left, like `openmw_hud.layout`.
6. Stats window: opens together with the inventory on Tab, like the stats window in the original's menu mode. In the window: name, level, race, class, birthsign, level progress, three bars, 8 attributes, skills by group (major, minor, misc), factions with rank, reputation, bounty.
7. Scripts: `Get/Set/Mod` for the 8 attributes and 27 skills; `Get/Set/Mod` Health/Magicka/Fatigue; `ModCurrent*`; `GetHealthGetRatio`; `GetLevel`/`SetLevel`. They work for the player and for references (`"Fargoth"->GetHealth`).
8. Dialogues: `Function_PcAttribute`, `Function_PcSkill`, `Function_PcDynamicStat`, `Function_PcLevel`, and checks on the interlocutor's level and skills are computed from the real values.
9. Saving: format 2. It includes the player's stats and the stats of actors that changed relative to the computed values.
10. The module contains skill growth and level progress (`NpcStats::increaseSkill`, `getLevelProgress`, attribute multipliers), tested, but without calling windows. Windows are step 42.

Non-goals:
- rest, level increase, books, trainers (step 42);
- skill growth from use (combat and magic steps);
- active spells, effects other than the three listed, magicka regeneration, health recovery;
- character creation;
- skill and attribute tooltips with descriptions: fine if cheap, otherwise in step 42.

Anti-goals:
- at least one NPC from the ESM whose stats diverge from the reference without explanation;
- quests falling below 359/3 or a broke appearing because a filter or script started behaving differently, and this is not investigated;
- old format 1 saves stop loading;
- HUD bars or the window cover the crosshair, caption, or messages.

## 3. Approaches

- **1. Port OpenMW into the `Data/MwStats` module with a Python reference (chosen by the owner).** Pure functions over records and GMST. State lives in `MwWorldState`. `tools/tes3tool/stats.py` computes the same from the ESM, and a C++ test checks all NPCs. This is how dialogues, the journal, and the end of character creation were done.
- **2. UE Gameplay Ability System.** Rejected: heavy machinery, fits Morrowind's rules poorly, nothing similar exists in the project.
- **3. Simplified: no NPC auto-calculation.** Rejected: a large share of NPCs has the auto-calc flag; they would get zeros and break dialogues and combat.

## 4. Data and formulas

- Formula sources:
  - `mwclass_npc.cpp` (`autoCalculateAttributes`, `autoCalculateSkills`, NPC dynamics);
  - `mwmechanics_npcstats.cpp` (skill growth, level progress, `getLevelupAttributeMultiplier`);
  - to download: `mechanicsmanagerimp.cpp` (`buildPlayer`), `creaturestats.cpp`, `actors.cpp` (computing the maximums of health, magicka, and fatigue), `loadclas`, `loadrace`, `loadbsgn`, `loadspel`.
- GMST numbers are taken from the loaded content, not from constants. Mods can change them, as in step 30.
- Load order - the same as for the rest of the content: Morrowind + Tribunal + Bloodmoon + mods.
- `config/player.json` gets the fields `"class"` (class id, default `"Battlemage"`) and `"birthsign"` (sign id, default `"Mage"` - verify the id in the ESM). An empty class in an existing file is an error with a clear message, not zeros. Player stat shifts from scripts are stored in state, not in the file.
- Value model: base, modifier from abilities, current for dynamics. Mirrors OpenMW's `AttributeValue`, `SkillValue`, `DynamicStat`, without extra fields.

## 5. Interface

```
 [stats window]                [inventory from step 22]
 Terun Marbrus        Lvl 1
 Dunmer / Battlemage / Mage
 Health  [####----]
 Magicka [######--]
 Fatigue [########]
 Level progress 0/10
 Strength 40  ...    | Major skills ...
                     | Minor ...
                     | Misc ...
                     | Factions, reputation

 [H][M][F] bars at the bottom left of the HUD
```

- Window and bar layout - per `openmw_stats_window.layout` (to download) and `openmw_hud.layout`/`openmw_hud_energybar.skin.xml` (already in vendor). Textures - from the BSA, like the other windows of step 21.
- The window opens and closes together with the inventory on Tab. Position - to the left of the inventory. (My choice: this is how it is in the original's menu mode, no separate key needed.)
- HUD bars are always visible when the game is visible; not on the start screen and in splash windows.
- Texts for attribute, skill, and label names - from GMST (`sAttributeStrength`, `sSkillBlock`, `sHealth`, etc.), as OpenMW does.

## 6. Saving

- Format 2: adds the player's stats (base of all values, current dynamics, level, level progress, per-attribute growth counters) and an "actor -> changes" map for NPCs and creatures affected by scripts.
- A format 1 slot loads: stats are recomputed from `player.json` and the records, and one line about this is written to the game journal.

## 7. Verification

- C++ tests:
  - comparison against the `stats.py` reference for all NPCs (with and without auto-calc) and all ESM creatures;
  - starting character (Battlemage, Mage, Dunmer) - exact values from the reference;
  - skill growth and level progress formulas on selected cases;
  - script functions on the player and on a reference;
  - dialogue filters with skill and attribute;
  - saving and loading format 2 and loading format 1.
- Python tests for `stats.py`: 3-5 cases computed by hand from the OpenMW formulas, in the spirit of the existing `tools/tes3tool` tests.
- Runs: tests, quests (359/3, broke 0, and any change is investigated), frames of the stats window and HUD.
- Owner acceptance: Tab - window next to the inventory, values plausible for a Battlemage; bars in the HUD; saving and loading do not change values.

## 8. What is left to the implementer

- Exactly where to store the stats in `MwWorldState` and how to name the types.
- How to compute NPC stats: upfront when the cell loads or lazily on first access.
- How to obtain the reference for all NPCs: run `stats.py` over the ESM into a JSON fixture or compare in a test over a sample. All records must be covered.
- Choosing the bar textures from the BSA if `openmw_hud_energybar` references several variants.
