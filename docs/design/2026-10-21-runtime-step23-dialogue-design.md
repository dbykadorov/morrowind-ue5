# Runtime Plan Step 23: Dialogue (Stage 4)

Date: 2026-10-21. Status: approved by the owner on 2026-10-21.

Basis: roadmap, stage 4: "You can talk to a resident, topics depend
on state". Stage 7 is needed here in a reduced form (the player character for conditions). Reference - OpenMW 0.48.

## 1. What already exists

- **Data and filter.**
  - `Data/MwDialogue` - DIAL and INFO in C++, line order by `readInfo` (`merge` flag by file number), filter by
    speaker and player. Checked against `tools/tes3tool/dialogue.py`, with a check on Morrowind.esm (2358 topics,
    23693 lines).
  - `Data/MwHypertext` - topic links in text (longest match, `@topic#`, `%PCName` and other variables).
- **Python references** for comparison: `dialogue.py` (Fargoth's greeting for the first scene), `hypertext.py`,
  `mwinterp.py` (the ring quest passes in the test).
- **Interface** from steps 21-22: windows, buttons, lists, text in the game font, MessageBox, HUD.
- **World** from step 22: Space activates a reference; actors are found by the gaze ray; world state `UMwWorldState`.
- **There is no in-game journal:** the journal index is 0 everywhere (stages 5-6).

## 2. Goal and scope

Space on an NPC opens a dialogue window. There:
- a greeting by the OpenMW filter;
- topics this NPC can discuss and that the player knows;
- a response on clicking a topic;
- topic links in text, new topics become known;
- response choice buttons (Choice);
- "Goodbye".

Out of scope:
- result scripts, except Choice, Goodbye, AddTopic: Journal, AddItem/RemoveItem, ModDisposition - stage 5; until
  then the script text is written to the log;
- the quest journal - stage 6;
- voiced greetings - later;
- persuasion, barter, services;
- the full character - stage 7.

## 3. Owner decisions (2026-10-21)

| # | Question | Decision |
|---|---|---|
| 1 | Window | like the original and OpenMW: conversation history with topic links on the left, topic list on the right, name and disposition on top, "Goodbye" |
| 2 | Player character | fixed from the settings file: name, race (dark elf by default), gender, class, level 1, no factions; the full character - stage 7 |
| 3 | Line scripts | dialogue-only: Choice (response buttons), Goodbye, AddTopic; the rest - stage 5 |
| 4 | Acceptance | `mw.talk_test` (talking to Fargoth with Space: the greeting matches the reference, topic ring gives a line and choice buttons) + window screenshots (evaluated by the owner) + short flight without new stutter |

## 4. Architecture (draft)

- **Player.** `config/player.json`: name, race, gender, class, level, factions. If the file is missing, default
  values are used. In C++ - `FMwPlayer` in the world state: known topics, NPC disposition (base value from the
  NPC_ record).
- **Data.** The dialogue store is built during content loading (file order - load order, `merge` flag).
- **Logic** (`World/MwDialogueSession`):
  - greeting - the first matching line of Greeting-type topics;
  - topic list - topics for which the NPC has a matching line, among those the player knows;
  - response to a topic;
  - new topics from the response text become known (`MwHypertext`);
  - Choice shows buttons, the choice moves to the line with the condition `Choice == n`;
  - Goodbye closes the window.

  Compared against the Python reference on the fixture.
- **Mini result-script executor.** Line by line it finds in the script text `Choice "text" n ...`, `Goodbye`,
  `AddTopic "topic"`, handling quotes and commas like OpenMW. Other lines are written to the log as
  "not executed (stage 5)".
- **Window** (`UI/MwDialogueWindow`): scrollable history, links in a different color and clickable, topic list, name,
  disposition bar, choice buttons, "Goodbye". Opens with Space on an NPC.
- **Commands.**
  - `mw.talk <npc>` - open a conversation;
  - `mw.talk_test [quit]` - scenario with PASS and FAIL per step, like `mw.ring_test`;
  - `mw.ui_shot window=dialogue`.

## 5. Batches for Muse

1. Player from settings, dialogue store at load, `MwDialogueSession` with the mini executor, comparison against the
   reference (fixture from `dialogue.py`). Without launching the game.
2. Dialogue window, Space on an NPC, `mw.talk`, screenshots. Runs after batch 1: the window needs its API.
3. `mw.talk_test`, `measure` checks, screenshots for the owner. Report - Opus.

## 6. Acceptance

- `mw.talk_test` passes:
  - Space on Fargoth opens the window;
  - the greeting matches the `dialogue.py` reference (Greeting record 5, ID 31191105114705102, refers to topic ring);
  - "ring" - a link and a topic in the list;
  - clicking ring gives the quest line and choice buttons;
  - choosing a response and "Goodbye" work.
- The logic matches the reference on the fixture (UE test).
- Dialogue window screenshots (evaluated by the owner).
- Short flight without new stutter, memory up to 2.5 GB, tests pass.
