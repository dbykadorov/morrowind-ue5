# Runtime plan step 23: report (dialogues, stage 4)

Date: 2026-10-21. Status: accepted by the owner on 2026-10-22. Specification: [2026-10-21-runtime-step23-dialogue-design.md](../design/2026-10-21-runtime-step23-dialogue-design.md). Plan: 290-runtime-step23-dialogue.md.

Commits for runtime/step23:
- 4e37773 / f53cb00 - specification, plan, and the `World/MwDialogueView.h` contract;
- a932846 - dialogue logic;
- 08ce372 - dialogue window;
- 21ee0a0 - spacebar on an NPC and `mw.talk`;
- e400a53 - global and local variables, `mw.talk_test`;
- db91666 - test reads the example settings;
- d92e1f3 - this report;
- b748948 - fixes after the owner's play session: Goodbye from a script, `;` as a comment, NPC on the ground;
- 575d06d - `mw.npc_shot` understands `_` instead of a space;
- cfb2d07 - cursor no longer intercepts clicks, faction rank without membership is -1, `mw.talk_input_test`.

You can talk to a resident: the spacebar on an NPC opens a conversation window in the Morrowind style. The OpenMW
filter picks the greeting and responses, topic links in the text become known, and there are response choice buttons
and "Goodbye". Fargoth greets the player with the ring quest line.

## Owner decisions

- 1: window like the original and OpenMW.
- 2: fixed player from the settings file; full character is stage 7.
- 3: from scripts only the Choice, Goodbye, and AddTopic lines; the rest is stage 5.
- 4: acceptance - `mw.talk_test`, screenshots, short flight.

## What was done

- **Player.**
  - `config/player.json` (local, not in git) and `config/player.example.json`: name, race, gender, class, level,
    factions.
  - Without a file, the default character is used: a dark elf from the first scene.
  - Known topics and variables are stored in `UMwWorldState`.
- **Dialogue storage.** Built once from the load order. The `merge` flag by file number, as in
  `esmstore.cpp`. The storage also holds the local variables of every script (SCPT).
- **Conversation session** (`World/MwDialogueSession`, per the `MwDialogueView.h` contract):
  - greeting - like `startDialogue`;
  - topics the NPC knows and topics the player knows;
  - response to a topic;
  - topics from the response text become known;
  - Choice moves to the line with `Function_Choice`;
  - Goodbye closes the window.

  The mini-executor of script lines runs Choice, Goodbye, and AddTopic. The remaining lines are written to the log as
  "not done (stage 5)".
- **Filter** now also answers script conditions, as in `filter.cpp`:
  - `Function_Global` - GLOB record values; `Random100` - a random 0..99, pinned in tests;
  - `Function_Local` and `Function_NotLocal` - the NPC script's local variables. For Fargoth this is `LocalState`
    with the `state` variable.

  The `dialogue.py` reference knows the same. If variables are not passed in, the condition stays unanswered (the
  `bGlobalsKnown` and `bLocalsKnown` flags).
- **Window** (`UI/MwDialogueWindow`):
  - name and relationship bar;
  - history with links in a different color, clicking a link sets the topic;
  - topic list;
  - choice buttons;
  - "Goodbye" and Esc.
- **Spacebar on an NPC** (`Game/MwActivate`) opens the conversation. The content stores NPC_ records for the speaker
  data.
- **Commands:**
  - `mw.talk <npc>`;
  - `mw.talk_test` - scenario matching the spacebar code;
  - `mw.dialogue_demo` and `mw.ui_shot window=dialogue` - on a stand-in controller.

## Screenshots

`runtime/cache/reports/`:
- `s23_talk_fargoth.png` - a real conversation: quest greeting, "ring" link, ring topic;
- `s23_p2_dialogue_ring_choices_720.png` - window on stand-in data: a response and two choice buttons.

## Final checks (controller, merged branch, free machine)

| Check | Result |
|---|---|
| Build | passed |
| UE tests | 87, 0 failed (after db91666) |
| pytest | 940 passed |
| Packaging | passed |
| Short flight | 1 hitch, peak 2038 MB, video memory 2.7 GB |
| `mw.ring_test` | PASS |

`mw.talk_test` - PASS:
1. world ready;
2. spacebar on Fargoth opened the window, the greeting matches the reference (Greeting record 5, ID 31191105114705102, links to the ring topic);
3. "ring" - a link and a topic;
4. response to ring with two buttons;
5. choice 2 recorded "not done (stage 5): moddisposition -5";
6. "Goodbye" closed the window.

## Owner's play session and fixes (2026-10-21 - 2026-10-22)

| Finding | Cause | Fix |
|---|---|---|
| Conversation window opens and closes immediately | Goodbye in the dialogue script closed the window; in OpenMW `goodbye()` leaves the window with a single "Goodbye" link | `bGoodbyeOnly`: topics and links are blocked, only "Goodbye" responds |
| Script comment line in the history | `;` outside a string was not treated as the start of a comment | script scanner, Python, and C++ |
| NPCs and creatures hover above the ground | reference position without dropping to collision | `GroundActors()`, like `World::adjustPosition`: trace downward once the cell and neighbors are ready; flying and swimming actors are left alone |
| Window buttons and Esc do not work | the programmatic cursor was `Visible` and intercepted clicks over the whole screen, then focus left the window; affected all windows | cursor `SelfHitTestInvisible` |
| Guard on the ship: "You're out of uniform" | `FPlayer::RankIn` returned rank 0 in a faction without membership; the reference is -1 | `Find` instead of `FindRef` |

Checks after the fixes: build, UE tests 87 / 0 failed, pytest 941 passed / 1 skipped, packaging; short flight 0
hitches, 2019 MB, video memory 2.76 GB; `mw.talk_test` PASS; the new `mw.talk_input_test` - real spacebar, click, and
Esc through Slate - FAIL on the old code, PASS after the fix. Second owner play session: buttons work, the guard
answers with a normal line, Fargoth gives the quest and answers "You found it!" with the ring; line actions (Journal,
RemoveItem, ModDisposition, etc.) are stage 5.

## Execution

- **The `MwDialogueView.h` contract was written by the controller.** That is why the logic (without the game) and the
  window (with the game) proceeded in parallel without conflicts: both tasks worked in different files.
- **Logic and window.** Both parts ran for about 90 minutes at first, after the build the pace dropped to 3-4 moves
  per 10 minutes: long context. Restarting with a clean context from the same point restored the pace and finished
  both parts in 20-30 minutes.
- **Portion 3.** The first run broke off in the middle of a response. The second ran in circles on one test for about
  two hours and was stopped. The controller found the cause: the meaning of "unknown" differed between the reference
  and C++.
- **Found:** `FString::Find` in UE 5.8 takes the search case before the starting position. This is the second string
  trap after case in comparison.

## Acceptance

| Item | Status |
|---|---|
| `mw.talk_test` passes | PASS |
| Logic matches the reference on the fixture | UE tests `DialogueSession`, `Dialogue` |
| Window screenshots | sent to the owner |
| Flight without new hitches, memory up to 2.5 GB, tests | 0 hitches, 2.02 GB, tests pass (after the fixes) |
| Owner's play session | accepted 2026-10-22 |

## What remains open

- The cell for the ANAM condition is taken by cell key; the exterior cell name ("Seyda Neen") is not substituted.
- The service string "known topic" in the history is a development message; OpenMW has no such line.
- The first short flight after packaging sometimes fails at startup on the 3000 MB memory limit: ray tracing shaders
  are being compiled (the PSO cache does not cover them). The second run passes. The owner's decision has not been
  made.
- In strict mode the filter drops lines with conditions it cannot yet answer (Function_Alarmed,
  Function_Detected, local variables of some scripts), so the first greeting may differ from
  the original (guard on the ship).
- Journal (quest index always 0) is stage 6; Journal, AddItem, RemoveItem, ModDisposition are stage 5.
