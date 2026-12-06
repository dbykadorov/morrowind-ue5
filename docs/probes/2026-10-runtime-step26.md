# Runtime plan step 26: report (start as after character creation, part of phase 7)

Date: 2026-10-25. Status: accepted by the owner on 2026-10-25. Specification:
[2026-10-24-runtime-step26-start-after-chargen-design.md](../design/2026-10-24-runtime-step26-start-after-chargen-design.md).

Commits for runtime/step26:
- be56507 - specification (owner decision 2026-10-24);
- batch 1 (merge 6f6fb6e) - end state of character creation from data, new-game start, `mw.start_test`;
- batch 2 (merge 7f1a5ab) - `Enable` returns the instance to the script, scripted objects are movable;
- this report.

A new game starts the way Morrowind leaves the world after character creation: the player is outside by the door of
the Seyda Neen office, with the package for Kay Kadasys, a note and 87 gold, journal entry `A1_1_FindSpymaster` 1,
`CharGenState` -1.

## What was done

- **End state from data** (`tools/tes3tool/chargen_end.py` -> `config/start_after_chargen.json`): a walk of the
  `CharGen*` script and dialogue chain in Morrowind.esm, with a source for every value (script and line, or INFO):
  3 items, 1 journal entry, 2 globals, 13 local variables, 10 topics, 18 disabled and 1 enabled reference, start
  location - the DODT of the exit door. The "duties" topic is known because Cellus's answer about Morrowind names it
  (`addTopicsFromText`, dialoguemanagerimp.cpp:106). A Python test compares the file against the ESM.
- **Start** (`Data/MwStartState`, `UMwWorldState::SeedAfterCharGen`, `AMwGameMode::PickTarget`): on a new game the
  state is seeded before the first script frame, the pawn is placed by the door; `-MWStart` is stronger for checks.
- **Enable** returns to the object script the instance that was disabled during cell construction (`InstanceStamp`);
  scripted objects are built movable, otherwise Unreal does not rotate them (the tavern's `SignRotate` sign).
- Fargoth's ring is left in the barrel (in the original the player has it after creation): the quest starts with
  searching for the ring, no duplicate.

## Final checks (after two machine restarts, 2026-10-25)

| Check | Result |
|---|---|
| Build | passed |
| UE tests | 97, 0 failed |
| pytest | 1017 passed, 1 skipped |
| Packaging | passed |
| `mw.start_test` | PASS (13 steps): start by the office, items and journal, Cellus does not ask for papers, the door lets you out |
| `mw.script_test` | PASS: the tavern sign sways (2.3 -> 3.6 -> 1.6 -> -0.4 degrees), the lantern enabled after cell construction sways |
| `mw.ring_quest_test`, `mw.talk_input_test`, `mw.talk_test`, `mw.ring_test` | PASS |
| Short flight (batch 1) | 0 jolts, 2092 MB |

The first runs after packaging hit the 3000 MB memory watchdog (3.0-3.7 GB, shader compilation); on a warmed-up build
`mw.ring_test` is 1763 MB. Known first-run instability (see step 23).

## Owner's play session (2026-10-25)

Start by the office, items, Cellus and the door work. The sign's sway was not confirmed by eye (amplitude about 2
degrees, the check sees the angle); the owner considered it unimportant for now. Accepted.

## Execution

- Two Muse batches; the final check of the second batch was interrupted by machine restarts (the owner's undervolt
  tuning) and was repeated by the controller.
- Batch 1 found that `mw.talk_input_test` and `mw.script_test` were written for the pre-character-creation world, and
  adapted them to the new start.

## What remains open

- The state is what the chain's data leaves; optional storeroom items and the player's choice are not included.
- Saving will have to carry this state itself (phase 9).
- A rotated sign keeps the collision of its original position.
