# Runtime plan step 5: report

Date: 2026-10-07. Specification: [2026-10-06-runtime-step5-walking-design.md](../design/2026-10-06-runtime-step5-walking-design.md).
Status: accepted by the owner on 2026-10-07. Triangle collision for STAT/DOOR/ACTI/CONT, first-person ACharacter pawn, walking start, F toggles flight, simple swimming, interior start via the entrance door.

## Cache

Command `pipeline.py build --scene vvardenfell` rebuild: 95 s, exit code 0. Cache size 1.8 GB.
1134 interiors, 1128 with an entry point, 6 without an entry point (no door leading inside). 13 models without collision per the `no_collision_models` list (grass and kelp).

## Walking (mw.walk)

Route through Seyda Neen like the first minutes of the game. All recoveries=0, result `walk passed`, exit code 0.

| Step | Point | Distance cm | Time s |
|---|---|---|---|
| 0 | start | 0 | 0.8 |
| 1 | pier | 98 | 2.7 |
| 2 | office_door (door, E) | 0 | 2.8 |
| 3 | office_room | 98 | 0.4 |
| 4 | office_hall_door | 98 | 2.6 |
| 5 | office_hall | 100 | 3.9 |
| 6 | office_back_room | 98 | 2.2 |
| 7 | office_to_yard (door) | 0 | 2.9 |
| 8 | yard_door (door) | 0 | 3.4 |
| 9 | office_side_room | 100 | 0.4 |
| 10 | office_to_town (door) | 0 | 3.0 |
| 11 | street_1 | 97 | 5.2 |
| 12 | street_2 | 98 | 5.3 |
| 13 | street_3 | 97 | 6.5 |
| 14 | shore | 100 | 5.6 |
| 15 | sea (before swimming) | 818 | 13.8 |

Note: distance is 0 for steps with a door by design (the step ends upon arrival after the door). For `sea` the step ends when the pawn starts swimming, 818 cm to the point. Route points were chosen over 8 game runs and from a top-down snapshot: the office's back door leads into a fenced yard, as in the original.

## Doors (mw.door_test)

Passed. Office: distance 0.0 cm, 0.32 s. Back to -2,-9: distance 0.0 cm, 1.48 s.

## Flight (mw.fly)

| Segment | Frames | Mean ms | Max ms | GPU mean ms | Janks |
|---|---|---|---|---|---|
| vivec | 3241 | 12.28 | 41.45 | 9.35 | 0 |
| red_mountain | 9601 | 15.55 | 53.55 | 11.05 | 2 |
| ald_ruhn | 3544 | 12.84 | 53.55 | 9.59 | 2 |
| seyda_neen | 7246 | 16.23 | 56.81 | 11.90 | 3 |

Total janks: 7. After flight: collision_ms=4967.7, collision_step_max_ms=0.82, failed_collision=0, cpu_meshes=1671, mem_peak_mb=1728.

Comparison with step 4, the "Flight with lanterns" section of the step 4 report: 117 / 8 / 11 / 11 janks, up to 86.8 ms, GPU 9.3 - 14.1. Conclusion: no worse than step 4.

## Interior crawl (mw.crawl)

Floor check by walking for 2 s, not below the cell's lower Z minus 100 cm, without fall recovery.

Full run in two parts, the first part crashed: 0 - 649 (median 304 ms, max 584 ms) and 650 - 1133 (median 356 ms, max 565 ms, 0 errors). 1134 of 1134 visited, 2 errors, both expected:
`ken's test hole` (developers' test cell) and `Magas Volar` - no door inside, spawn in the center of the cell, the pawn falls (`fell: z=19667 min_z=21254`, `fell: z=15701 min_z=16139`).

The first full attempt produced 8 errors, 6 fixed during acceptance:
- 3 x `no_walk_pawn` and falls after switching flight-walking: the pawn's feet were placed 57 cm below the floor (flight eye 120 cm above the ground minus only the eye-center); now the feet are at floor + 2 cm, the spawn is corrected from geometry.
- Seyda Neen Census and Excise Office, Ebonheart Hawkmoth Legion Garrison, Sadrith Mora Wolverine Hall Fighter's Guild: the entry point came from the prison marker (`Marker_Prison.nif`: a DOOR record that nobody passes through); `Marker_*.nif` markers no longer provide an entry point.

## Crash on map change

The crawl run 0 - 649 crashed on the transition to `Pelagiad, Guard Tower` (index 650): EXCEPTION_ACCESS_VIOLATION reading 0x258 in the game thread right after `UWorld::CleanupWorld` of the old world.
The same crash (write to 0x0 during an mw.crawl transition) exists in the crash folder since 2026-10-05, step 4, before collision. Two repeat runs of interiors 600 - 699 passed.
Not symbolized: no cdb/WinDbg debugger on the machine; minidump and pdb saved (`runtime/game_build/Windows/MorrowindUE/Saved/Crashes/UECC-Windows-7BAD72184F005E236DB80D8AA046C18E_0000`).

## Tests

pytest 216 passed; UE tests: 23, 0 failed.

## Step acceptance (specification section 6.2)

| Item | Status |
|---|---|
| 1. vvardenfell cache build; time, number of models without collision per the list | done |
| 2. mw.walk Seyda Neen route, reached the end, did not fall through, exit code 0 | done |
| 3. mw.fly with collision no worse than step 4 | done |
| 4. mw.crawl all 1134 interiors, 2 s, not below cell bounds | done with exceptions |
| 5. Python and C++ tests pass | done |

## Deviations from the specification

| What | In the specification | What was done and why |
|---|---|---|
| Recovery after failure | not described | the pawn is returned when it falls more than 20000 cm below the last stable point (`Recoveries()`), not in the specification |
| Eye height | not specified | 124 units by controller decision |
| Doors without transition | collision at DOOR | doors without teleport have no collision: in the game they open, opening is not built; a solid interior door blocked the office corridor |
| Markers | section 3.2: entrance - first door into the interior | `Marker_*.nif` markers do not provide an entry point (see "Interior crawl") |
| `mw.walk` route | pier, two streets, office door, office, exit, water | through the office, its yard and back into the building, exit into town (the game's real path), three street points and the shore |

## Owner acceptance

The owner accepted the step result on 2026-10-07.

## What remains open

- crash on map change;
- doors do not open;
- walking start yaw (`rot_z - 90`) not re-verified;
- 2 interiors without a door.