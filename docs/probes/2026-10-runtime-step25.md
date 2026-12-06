# Runtime plan step 25: report (object scripts and global scripts, phase 5, part 2)

Date: 2026-10-24. Status: accepted by the owner on 2026-10-24. Specification:
[2026-10-23-runtime-step25-object-scripts-design.md](../design/2026-10-23-runtime-step25-object-scripts-design.md).

Commits for runtime/step25:
- 4ee0729 / 5e7f9cb - specification, approved by the owner on 2026-10-23; dfbf2aa - script time budget raised to
  1 ms (owner, 2026-10-24);
- batch 1 (merge bd319ab) - frame model in the Python reference, survey of 632 scripts;
- batch 2 (fb6683f) - frame model in C++, three parsing fixes based on OpenMW;
- batch 3 (dd989e6) - scripts in the game, `CharGenState = -1`, activation via OnActivate;
- batch 4a (9bb42b2) - Disable for shared geometry, `mw.script_test`;
- batch 4b (b657612) - script speedup 2.63 -> 0.73 ms;
- batch 4c (64840d0) - sounds, Say, rotations;
- e592c12 - this report; batch 4d (11e5085) - fix from the owner's play session: re-turning in the ring.

Object scripts and global scripts run every frame, as in OpenMW: references of active cells (the player's cell and
the 3x3 neighbors, or the current interior) and the global `Main`. The game starts without character creation
(`CharGenState = -1`).

## What was done

- **Reference** (`mwinterp.py`): frame model - references, world clock, `run_frame`, OnActivate/Activate, MenuMode,
  CellChanged, GetDistance, GetSecondsPassed, StartScript/StopScript/ScriptRunning, sounds, Say, rotations; AI, menus
  and player control are written to the log once and respond neutrally.
- **C++** (`World/MwScriptFrame`, `World/MwScriptGameWorld`): the same model; across all 632 Morrowind.esm scripts
  and 25 Seyda Neen scripts the action log matches the reference.
- **Parsing fixes based on OpenMW:** the `Rotate`/`SetAngle` axis is a string argument; after the 'c' argument the
  scanner does not wait for a name (`scanner.cpp:590-594`); the volume and pitch of `PlayLoopSound3DVP` are read as
  numbers; global scripts run in `std::map` order.
- **Game:**
  - activation as in OpenMW (`refdata.cpp:266-277`): an object whose script reads OnActivate performs no default
    action until the script calls `Activate`;
  - Disable/Enable also reach instances of shared geometry (together with physics); a cell built later honors the
    flag;
  - script sounds via the step 12 sound system: the boats' script plays at the boats and goes away with the cells;
    `Say` plays the voice file, `SayDone` tracks it; text still goes to the log;
  - `Rotate`/`SetAngle` rotate the component or the instance: lanterns and signs sway.

## Coverage

| | Object and global scripts (632) | Seyda Neen scripts (25) |
|---|---|---|
| Run 3 frames without errors | 632 | 25 |
| Only known commands | 417 | 16 |
| With unknown commands | 215 | 9 (character creation, falling Tarra, sign) |

The step 24 dialogue scripts did not change: 11619 clean, 1179 with unknowns, 0 errors.

## Final checks (batch 4c)

| Check | Result |
|---|---|
| Build | passed |
| UE tests | 97, 0 failed; all started tests finished, the end-of-run line is present |
| pytest | 1007 passed, 1 skipped |
| Short flight | 0 jolts, peak 2018 MB, video memory 2.72 GB |
| Script time during the flight (10 s segments) | 0.17 / 0.26 / 0.23 / 0.47 / 0.74 / 0.71 ms, all under 1 ms |
| `mw.script_test` | PASS: the boats' script plays, the lantern sways and returns, the stump writes log 40 on OnActivate, the disabled rock passes through and holds again |
| `mw.talk_input_test` | PASS: space on the ship guard does not open a conversation (its script reads OnActivate), Erene Llenim, Fargoth + Esc |
| `mw.ring_quest_test`, `mw.talk_test`, `mw.ring_test` | PASS |

## Owner decisions during the step

- 2026-10-24: `mw.talk_input_test` - a different NPC for the first round and a separate check for the ship guard.
- 2026-10-24: Disable for shared geometry.
- 2026-10-24: script time budget 1 ms instead of 0.5 ms (measured 0.68-0.72 ms in the most loaded segments, including
  after raising the thermal cap to 75 C); the bytecode is a reserve for later.

## Owner's play session (2026-10-24)

- The script at the dock is audible; the swaying of lanterns and signs is nearly invisible - that is the amplitude of
  the `SignRotate` script (2 degrees per second, about +-2 degrees), as in OpenMW.
- The exit from Cellus Gravius's room is closed by the `CharGenDoorExitCaptain` door script until the player has the
  package for Kay Kadasys (Cellus's "duties" topic) - as in the original.
- A bug was found: after handing in the ring, Fargoth offered to take it again. The dialogue read Fargoth's variables
  by reference number, scripts wrote by record id. Fixed in batch 4d: the world state is the single owner of
  variables; `mw.ring_quest_test` asks for the ring again in the same and in a new conversation. The owner's replay:
  works. Accepted.

## Execution

- Seven Muse batches of 1-1.5 hours each; batch 3 broke off mid-fix and was finished by a continuation with a clean
  context.
- Checks with real input caught the Fargoth variables regression twice (batches 3 and 4b).
- Lesson: `game.py run` launches the packaged game; after fixes a repackage is needed, otherwise the checks run the
  old build.
- The 4b measurements were taken with virtual machines running; the owner's re-measurement with the 75 C cap gave the
  same numbers.

## What remains open

- 22 `CharGenCollision - extra` barriers - editor markers, we do not build them; the script disables them, the result
  matches OpenMW.
- Interpreter bytecode - a reserve if scripts grow (large cities).
- `Say` plays the file with no distance rule (no SOUN record); no subtitles. In OpenMW `Say` also looks up the
  dialogue topic.
- The instance index for rotation is cached; if one record is both disabled and rotated, the wrong instance would
  rotate (no such case in the data).
- Deferred activation (OpenMW's `Flag_ActivationBuffered`) is not implemented: a script that reads OnActivate without
  `Activate` simply swallows the activation.
- AI, rest and creation menus, player control - go to the log; combat, spells, weather from scripts - later.
- Script variables are stored by record id, not by reference: identical NPCs with a script would share one copy (in
  OpenMW each reference has its own). Seyda Neen has none of these.
- The copy of variables in the frame instance is written back after the frame; a write between the start and the end
  of a frame could theoretically be overwritten (the window never opens in the game).
