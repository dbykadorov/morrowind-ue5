# Runtime plan step 27: report (journal and quest, stage 6)

Date: 2026-10-25. Status: accepted by the owner on 2026-10-25. Specification:
[2026-10-25-runtime-step27-journal-design.md](../design/2026-10-25-runtime-step27-journal-design.md).

Commits for runtime/step27 (on top of step 26):
- ea5f4df / e0ebe35 - specification, approved by the owner on 2026-10-25;
- 57dc735 - layer 1 of automatic quest verification (`tools/tes3tool/quest_survey.py`, roadmap section 3.3);
- portion 1 (merge 24d7ef7) - journal model and book pages in the Python reference;
- portion 2 (17a6515) - journal model in C++, topic entries from dialogue;
- portion 3 (d5a5def) - book window, page splitting in C++, J key, `mw.journal_test`;
- portion 4 (merge after d5a5def) - book images and bookmark scaled to the layout, clipped to the window;
- this report.

The J key opens the journal - an open book, like in OpenMW: quest entries by day with a date ("16 Last Seed (Day 1)"),
topic links in the text, page turning, an A-Z topic index and topic pages with dialogue lines, an Options bookmark with
the quest list.

## What was done

- **Model** (`tools/tes3tool/journal.py` and `Data/MwJournal`, per `MWDialogue::Journal`): quest entries with the game
  hour/day, quests (index, QSTN/QSTF/QSTR flags), re-entry and restart rules, topic entries (answering a topic
  writes an entry, like `dialoguemanagerimp.cpp:327`; `AddTopic` - no). Quest and topic ordering is like OpenMW's
  `std::map`.
- **Pages**: text layout (`BookTypesetter`, bookpage.cpp) in Python and C++ with the game font, sections as in
  `journalbooks.cpp` (indent 30 between entries, index 92x260 in two columns of 13 letters). The C++ matches the
  reference page by page (UE test `MwJournal.Reference`).
- **Window** (`UI/MwJournalWindow`, layout `openmw_journal.layout`): book without a window frame, `tx_menubook` and
  `tx_menubook_bookmark` images scaled to the layout with clipping to the 565x390 window, two pages, page turning,
  links, Options -> Topics / Quests / Cancel, index, letter topic lists, topic page; J opens and closes it.
- Found and fixed along the way: every new topic entry was counted as "already heard"; layout service boxes intercepted
  clicks; the letter topic list was sized 4x4; overflow past a letter row of the index.

## Data

- Morrowind.esm has no QSTN/QSTF/QSTR flags: quests have no names, the quest list is empty (like OpenMW without names),
  entry 100 of the ring quest does not mark it completed. Names will appear with data where they exist (Tribunal.esm is
  not connected).

## Final checks (portion 4)

| Check | Result |
|---|---|
| Build | passed |
| UE tests | 99, 0 failed |
| pytest | 1038 passed, 1 skipped |
| `mw.journal_test` | PASS, 31 steps with real input |
| `mw.ring_quest_test`, `mw.talk_input_test`, `mw.start_test` | PASS (portion 3), `mw.ring_quest_test` PASS (portion 4) |

Frames in `runtime/cache/reports/ui/`: `journal_last_page.png`, `journal_topic_index.png`, `journal_topic_ring.png`.

## Owner's play session (2026-10-25)

Journal, links, topic index and closing work. Accepted.

## Execution

- Portion 3 went in four parts: two parts were cut off (the Muse's turn ended with a progress message), two required
  frame review; the task's ban on "ending the turn for the sake of the report" helped.
- On 25.10 the owner's machine was unstable (undervolt); a stuck game process held 3.3 GB until it disappeared on its
  own.

## What remains open

- The quest list is empty without quest names (Morrowind.esm data).
- End-of-session line: the short flight in this step was not measured (the journal window does not take part in the
  flight).
- Layer 2 of automatic quest verification - next on the roadmap (section 3.4).
