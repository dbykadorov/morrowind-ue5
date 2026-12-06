# Runtime plan step 27: journal and quest (stage 6)

Date: 2026-10-25. Status: approved by the owner on 2026-10-25 (decisions in section 3).

Basis: roadmap, stage 6: "The player's journal and its screen; the
Fargoth's Ring quest is completed end to end; automatic playthrough check by command". The step builds on step 26
(start after character creation), which awaits its final check. Reference - OpenMW 0.48 (`vendor/OpenMW-src`:
journalimp.cpp, journalentry.cpp, quest.cpp, journalviewmodel.cpp, journalwindow.cpp, bookpage.cpp).

## 1. What already exists

- World state (step 24): each quest's index and list of entries (topic, index, actor), the message "Your journal
  has been updated." (sJournalEntry). Entry text and dates are missing.
- `Data/MwHypertext::JournalRuns` - journal text markup with topic links, like `JournalViewModelImpl`.
- The dialogue storage knows journal-type topics and their INFO with an index; the INFO flags for quest name,
  completion, and restart (QSTN / QSTF / QSTR) are not read yet.
- The interface from steps 21-23: windows, buttons, lists, text in the game font; the journal book textures
  `tx_menubook*` are in the interface resource review.
- The game clock (step 11): day, month, year.

## 2. Goal and boundaries

The J key opens the journal - an open book, as in the original and OpenMW. Quest entries are ordered by days with a
date ("16 Last Seed (Day 1)"), text with topic links; page turning; a topic index by letters and entries by topic.
The ring quest is completed end to end: find the ring, hand it in, see the entries; the `mw.journal_test` check does
this with real input.

Not included: journal saving (stage 9), Tribunal and Bloodmoon content (Tribunal.esm is not connected), the map,
player notes.

## 3. Owner's decisions (2026-10-25)

| # | Question | Decision |
|---|---|---|
| 1 | Window look | An open book as in the original and OpenMW (`tx_menubook`, two pages, "Back", "Forward", "Topics", "Close" buttons), not a plain list |
| 2 | Quest list | Like with Tribunal (owner's choice): "Options" / "Quests" buttons, list of active and all quests, quest pages (journalwindow.cpp). The `tx_menubook_options*` / `tx_menubook_quests*` textures exist in the owner's installation Morrowind.bsa |
| 3 | Entries by topics | Do it: a response to a topic is written to the journal, like `Journal::addTopic` (dialoguemanagerimp.cpp:327); A-Z topic index and topic pages. Without this the "Topics" section is empty |
| 4 | Quest flags | Read QSTN / QSTF / QSTR: quest name, completed, restarted (quest.cpp) - needed for the quest list (decision 2) |
| 5 | Key (default, as in the original) | J opens and closes, Esc closes; during a conversation the journal does not open, as in OpenMW |
| 6 | Acceptance | `mw.journal_test` with real input: ring from the barrel -> Fargoth -> J -> MS_FargothRing entries 10 and 100 with the reference date and text; a topic link leads to the topics section; book frames to the owner; the owner's game |

## 4. Design

- **Data.** Journal like in `MWDialogue::Journal`: quest entries (topic, index, INFO, day), topic entries (topic,
  INFO, speaker), quests (name, completed). Entry date - the game clock day at the moment of writing.
- **Python reference.** `tools/tes3tool/journal.py`: for a set of events (Journal, topic responses) it builds the
  entries and page text the way `JournalViewModelImpl` and `BookPage` do; C++ is checked against it.
- **Window** (`UI/MwJournalWindow`): book pages, text layout to the page width in the game font, links,
  page turning, topic index.
- **Input.** J in the controller; the window in the step 21 interface stack.

## 5. Portions for the Muse (preliminary)

1. Journal data and the Python reference: quest and topic entries, quest flags, dates, page text; tests on Morrowind.esm.
2. C++ data: porting, writing topic responses to the journal from dialogue, checking against the reference.
3. Book window: pages, page turning, links, topic index, quest list; the J key; frames.
4. `mw.journal_test` with real input, acceptance runs, measurements.

Portions of 60-90 minutes, one at a time. Heavy runs (build, game) - only when the machine is stable.
