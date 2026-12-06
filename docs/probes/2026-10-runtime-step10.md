# Runtime plan step 10: report

Date: 2026-10-10. Status: accepted by the owner on 2026-10-10. Specification: [2026-10-10-runtime-step10-doors-crash-design.md](../design/2026-10-10-runtime-step10-doors-crash-design.md). Plan: 150-runtime-step10-doors-crash.md.

Commits for runtime/step10: d15dafa specification and plan; 3c845ae mw.travel_stress; f383240 MwDoorSwing (door state function); c63b15e fix for the map-change crash; 88aa663 swing doors (SwingDoors list in the cell plan, door component, HUD label, mw.walk opens doors, mw.door_swing_test).

Doors without a transition became solid and open with E; the cause of the map-change crash was found and fixed.

## Swing doors

A DOOR reference without a teleport is now a separate solid component (previously - an instance without collision). E opens it 90 degrees around its own Z axis in 1 second, it stays open, E closes it again; E during motion swings it; a door that would touch the player while moving swings back (as in OpenMW). HUD label "Open" / "Close". After the cell is unloaded and loaded again the door is closed. Locks, sound, and saved door state are out of scope for this step.

mw.door_swing_test in "Seyda Neen, Census and Excise Office" (interior door, 192 cm wide): the closed door held the pawn for 3 s (the pawn stopped 47 cm in front of the door plane); opened in 1.00 s; the pawn passed in 1.83 s; closed in 1.00 s; test passed.

mw.walk: passed; it now opens a swing door on the path (before this change the route stalled at the office_hall_door step for more than 60 s - a closed door is a wall).

mw.crawl with solid doors: cells=1134 failed=2 (ken's test hole, Magas Volar - same as in steps 5-9), median_ms=209 max_ms=377 (step 9: 176 / 312). 734 interiors have swing doors, at most 20 in a single interior. No new crashes caused by solid doors.

Note for the owner: a 192 cm wide door opens in one direction; a player standing on that side closer than about 2 m gets touched by the door, which swings back and closes. The test backs off 2.6 m before opening. In the original Morrowind a moving door passes through the player; OpenMW swings it back. The decision is up to the owner after testing in the game.

## Map-change crash

Cause: on map unload the garbage collector waits for the render thread to release resources of destroyed objects, up to 10 s; when the render thread lags (first frames of the game, a loaded machine) the engine aborts: log lines "Spent more than 10.00s on routing FinishDestroy to objects" and "UObject::AbortInsideMemberFunction called on object ...", then EXCEPTION_ACCESS_VIOLATION from IncrementalPurgeGarbage under UEngine::LoadMap. The same signature is in the 2026-10-05 crash log; the 2026-10-07 crash log ends before this point.

Found: the crash reappeared by chance in mw.travel_stress (2nd transition, frame 16) while Muse builds were loading the machine; then it was reproduced on demand with the command mw.travel_stress count=3 stall_ms=12000 (the render thread sleeps 12 s before each transition): exit code 3 with the same lines.

Fix: FlushRenderingCommands on FCoreUObjectDelegates::PreLoadMap (the game waits for the render thread before loading the map). With the fix the same command passes: 3 transitions, each 12.2 s, exit 0.

Owner criterion (one full pass over the interiors): mw.travel_stress count=1134 seed=1: travels=1134 failed=0, median_ms=193 max_ms=1140; full mw.crawl (1134 transitions): no crash; crash folders before and after: 5 and 5. Before the fix, without delay, 1350 additional stress transitions (seeds 2, 3, 5 with delay_ms 0/30/80) also passed - the crash is a rare race, the delay makes it deterministic.

The PDBs were already in the packaged build (MorrowindUE.pdb next to the exe): no separate work was needed.

## Other

mw.fly, 3 runs, hitches: 2, 0, 7; GPU averaged per segment 7.3-14.6 ms (step 9: 7.1-12.1); mem_peak_mb 1786-1804 (step 9: 1780-1804); failed_meshes=0; 6 swing doors in the last ring. The third run was slow overall (GPU 11.3-14.6 ms on every segment).

pytest: 227 passed. UE tests for MorrowindUE: 38 tests, 0 failed (new: MorrowindUE.Data.DoorSwing; a swing door opened and closed in MorrowindUE.World.Interior). Execution: both Muse tasks accepted - the cell plan rule with the Python reference in fixtures and MwDoorSwing with its test; the Muse reports matched the runs.

## Step acceptance (section 6.2 of the specification)

| Item | Status |
|---|---|
| 1. mw.door_swing_test: door closed - pawn cannot pass; E - door opens in 1 s; pawn passes; E - closes | done - the closed door held the pawn for 3 s, opened in 1.00 s, the pawn passed in 1.83 s, closed in 1.00 s |
| 2. mw.walk (the step 5 route) passes: the route has an office door; the route is extended with opening the door if it now blocks the path | done - mw.walk passed, the door opens on the path |
| 3. mw.crawl: no worse than step 9 (same 2 interiors), no crash; mw.travel_stress count=1134: no crash | done - cells=1134 failed=2, median_ms=209 max_ms=377, travel_stress without a crash |
| 4. mw.fly: hitches, GPU and memory no worse than step 9 given the spread | done with a caveat - hitches 2, 0, 7; the third run was slow overall (GPU 11.3-14.6 ms on every segment), memory in the previous range |
| 5. Python and C++ tests pass | done - pytest 227 passed, UE tests 38 tests 0 failed |
| 6. The owner opens the doors in the game personally | awaiting the owner |

## What remains open

- Acceptance item 6: the owner opens the doors in the game personally.
- Door and player: a wide door opening into a player closer than about 2 m swings back; keep it as is or let the door pass through the player - the owner's decision.
- Locks, keys, sound; door state is not saved between cell loads.
