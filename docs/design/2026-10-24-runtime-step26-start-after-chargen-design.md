# Runtime plan step 26: start as after character creation (part of stage 7)

Date: 2026-10-24. Status: approved by the owner on 2026-10-24 (decision below).

Basis: roadmap, stage 7 ("ready character without creation");
the owner's game at step 25.

## Problem

The game starts with `CharGenState = -1` (step 25), but the world remains in the pre-character-creation state:
- Cellus Gravius waits for the `CharGen StatsSheet` paper ("Who are you? Where are your papers?"), which the player does not have;
- the papers are handed out by the creation chain (`CharGenClassNPC` disables and enables them), which we skip;
- the door out of Cellus's room (`CharGenDoorExitCaptain`) does not open without the package for Caius Cosades.

The main quest cannot be started, and the office cannot be left.

## Owner's decision (2026-10-24)

The ready character starts in the state of the original right after character creation: outside the office exit,
with what the creation chain hands out, and with the creation scripts completed.

## Design

- **End-of-creation state** is derived from data, not invented: the `CharGen*` scripts and the chain's dialogue lines
  (Cellus on the "duties" topic, the response to the papers, etc.) in Morrowind.esm. It includes:
  - items that remain with the player (the `bk_a1_1_caiuspackage` package, the `bk_A1_1_DirectionsCaiusCosades` note,
    87 gold, and everything the chain hands out and does not take back);
  - the journal (`A1_1_FindSpymaster` 1 and other chain entries);
  - global variables (`CharGenState` -1 and everything the chain leaves behind);
  - creation script local variables at their final values (doors' `done` 1, Cellus's `state` -1, etc.);
  - topics added by the chain's scripts (AddTopic);
  - disabled and enabled objects in their final form;
  - the start location - where the office exit door leads.
- **Storage:** a data file (e.g. `config/start_after_chargen.json`) with references to the script or dialogue line
  each value was taken from. A Python test checks the file against the ESM: items, topics, journal indices, global and
  local variables exist.
- **Application:** on a new game the world state is seeded from the file before the first frame of scripts.

## Acceptance

- A new `mw.start_test` check with real input: the player stands outside the office; the inventory has the package,
  the note, and the gold; journal `A1_1_FindSpymaster` 1; talking to Cellus (the door into the office) does not ask
  for papers; the door out of his room opens.
- The ring quest and the other in-game checks pass; the Python cross-checks do not shift; a short flight without new
  jerks.
- The owner's game.
