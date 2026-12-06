# Runtime plan step 24: dialogue result scripts (stage 5, part 1)

Date: 2026-10-22. Status: approved by the owner on 2026-10-22 (decisions 1-7 - per the proposals in section 3).

Basis: roadmap, stage 5: "A dialogue line changes the world: it takes the
ring, writes to the journal". The stage is split into two steps: 24 - dialogue result scripts, 25 - local object scripts
and global scripts. Reference - OpenMW 0.48 (`vendor/OpenMW-src`).

## 1. What already exists

- **Python reference.**
  - `tools/tes3tool/mwscript.py` - tokenizer and MWScript parser following the OpenMW compiler.
  - `tools/tes3tool/mwinterp.py` - tree-walking interpreter for the subset: set, if/elseif/else, while, return,
    Journal, GetJournalIndex, AddItem, RemoveItem, GetItemCount, AddTopic, MessageBox, Choice, ModDisposition,
    GetDisposition, Goodbye, explicit references `player->RemoveItem`. The ring quest passes the test.
  - Survey of all Morrowind.esm dialogue scripts (`mwinterp_survey.txt`):
    - 12799 scripts, 12798 parse;
    - 10904 (85%) run using only supported commands;
    - 1894 scripts use at least one unsupported command, 45 distinct ones in total.

    The most frequent unsupported ones: ModPCFacRep 520, ShowMap 515, ModReputation 216, SetFight 199,
    StartCombat 176, ModFight 92, StartScript 83, SetDisposition 81, PCRaiseRank 74.
- **C++.**
  - The mini-executor in `World/MwDialogueSession` knows Choice, Goodbye and AddTopic. The remaining lines go into the
    history as "not done (stage 5)".
  - `UMwWorldState`: player inventory, NPC dispositions (`NpcDispositions`), known topics, global and local
    variables (step 23).
  - MessageBox window with buttons (step 21).
- **Missing:**
  - NPC inventories (AddItem and RemoveItem on the speaker);
  - journal index: it is 0 everywhere;
  - expression parsing in C++.

## 2. Goal and boundaries

A dialogue line changes the world. After the player gives the ring to Fargoth:
- the ring has moved from the player's inventory to Fargoth;
- the quest index `MS_FargothRing` equals 100, and subsequent dialogue lines see it;
- Fargoth's disposition rose by 50, Arile's by 40;
- Fargoth's local `state` equals -1.

All of this is done by the shared interpreter, not by quest-specific code.

Out of scope:
- local object scripts, Begin/End every frame, OnActivate, StartScript, global scripts - step 25;
- the journal screen and entry texts - stage 6; here only the index and a message about a new entry;
- combat, AI, spells, faction reputation, map.

Their commands (StartCombat, AiFollow, AddSpell, ModPCFacRep, ShowMap, etc.) are written to the development log and
skipped; the script continues.

## 3. Owner decisions (2026-10-22)

| # | Question | Decision (Opus proposal, accepted) |
|---|---|---|
| 1 | How to execute | Parse to a tree and walk the tree, like `mwinterp.py`; compiling to bytecode like OpenMW is not needed. The tree is parsed once per script and cached. Python remains the reference |
| 2 | Unsupported commands | To the development log, the script continues. Remove the "not done" lines from the dialogue window: they currently get in the way of reading. Show them only with `mw.dialogue_debug 1` |
| 3 | NPC inventory | Add it: initial set from the NPC_ record's NPCO (without leveled lists), changes stored in the world state by NPC reference. Do not change worn clothing on the body |
| 4 | Journal | Quest index and entry list in the world state, message "Your journal has been updated." (GMST), like OpenMW; the screen is stage 6 |
| 5 | Disposition | ModDisposition and SetDisposition change the NPC's base disposition, like `dialogueextensions.cpp`; the full formula with race, faction and personality is stage 7 |
| 6 | First unsupported commands | Beyond the `mwinterp.py` subset: SetDisposition, ModReputation, PCRaiseRank, PCJoinFaction, ModPCFacRep (in the player's state); Enable/Disable (reference visibility). ShowMap, combat and AI - later |
| 7 | Acceptance | `mw.ring_quest_test` with real input (take the ring from the barrel, give it to Fargoth, check inventory, index, disposition, `state`); C++ on all dialogue scripts gives the same numbers as the Python survey; a short flight; the owner's playthrough |

## 4. Architecture

- **Parsing** (`Data/MwScript`): tokens and tree, following `mwscript.py` and the OpenMW compiler
  (`components/compiler`). The tree does not depend on the world. A parse error - a line in the log, the script does
  not run.
- **Executor** (`World/MwScriptRunner`): tree walk, typed values (short, long, float) as in
  `interp_runtime.cpp`. An explicit `id->` reference finds the actor in loaded cells or the player. There is a step
  limit against infinite loops.
- **World for scripts** - an interface of commands over `UMwWorldState`:
  - player and NPC inventories;
  - journal;
  - disposition;
  - global variables and local variables by reference;
  - MessageBox.

  Tests replace it with a fake, like `MwDialogueFake`.
- **Dialogue.** `MwDialogueSession::ApplyScript` calls the executor, while Choice, Goodbye and AddTopic remain
  session commands.
- **Comparison with the reference.** A UE test runs all Morrowind.esm dialogue scripts. The numbers (parsed, clean,
  with unsupported commands, errors) match `mwinterp.py survey`. On the ring quest fixture the action log matches.

## 5. Batches for the Muse (preliminary)

1. Parsing in C++ and the test "all dialogue scripts parse as in Python".
2. Executor and world for scripts on a fake, comparing the action log with `mwinterp.py`.
3. NPC inventory, journal, disposition in `UMwWorldState`; wiring into dialogue; remove "not done" from the window.
4. Commands from question 6, `mw.ring_quest_test`, acceptance runs.

Each batch is estimated at 30-60 minutes. Tasks that build the game run one at a time.
