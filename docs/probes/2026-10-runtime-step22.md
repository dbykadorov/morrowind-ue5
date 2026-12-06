# Runtime plan Step 22: report (items and containers, stage 3)

Date: 2026-10-21. Status: accepted by the owner on 2026-10-21. Specification: [2026-10-20-runtime-step22-items-design.md](../design/2026-10-20-runtime-step22-items-design.md). Plan: 280-runtime-step22-items.md.

Commits for runtime/step22:
- abf99f3 / 358137f - specification and plan;
- d926e73 - GMST, C++ tooltips, world state;
- afffed9 - activatable references, gaze, space and E, taking an item;
- ccc3606 - inventory and container windows;
- 2caae37 - Tab and space wired to the windows, label under the crosshair;
- a30be75 - `mw.ring_test`, `SMwText` fix;
- 746cba7 - checks manifest `.pi/checks.json`;
- e78129e - fixture repair after my merge;
- groundwork, merged into this step:
  - 9939591 - tooltips (Python);
  - a53c230 / b7de53c - theme references (Python, C++);
  - ddc4c1c - dialogs in C++;
  - b70f266 - MWScript interpreter in Python;
  - 5e5eab4 / 603414a - reply ordering.

The stage 3 scenario works: the player looks at an item and sees its label, and takes it with space. The barrel with
the Fargoth ring opens a window next to the inventory, and the ring is moved into the inventory with a click. Taken
items do not come back after leaving the cell and returning.

## Owner decisions

- 1: activation with space, jump on E, as in the original.
- 2: inventory - a grid of icons with counts, filters, tooltips, total weight; no doll and no equipment.
- 3: container - a window next to the inventory, stack transfer with a click in both directions, "Take All" and "Close".
- 4: owned items are marked red and can be taken without consequences; a locked container does not open.

## What was done

**Data.**
- Reading GMST, DOOR, ACTI, STAT, ENCH records.
- Labels and tooltips in C++ based on the `tooltips.py` reference, verified on 53 fixture cases: weight, price,
  condition, charge, armor, damage, lock, door destination, owned marker.

**World state** (`UMwWorldState`, lives for the whole game):
- taken references;
- container contents, rolled once on first open with the reference as the seed;
- player inventory with weight;
- change log. It will be written by saving (stage 9).

**World.**
- Items, containers, and activators with a name are built as separate objects with their own reference number;
  statics stay in groups.
- A taken reference is not built on a new cell load. Verified: after leaving to -2,-13 and returning to -2,-9 the
  log shows "25 activatable components (1 taken, not built)".
- The gaze ray finds items, containers, activators, doors, and actors. The actor collider now intercepts the gaze
  ray; the creature test was changed to match this behavior.

**Input.**
- Space activates:
  - the item goes into the inventory with a GMST message, e.g. "Travel Lantern has been added to your inventory.";
  - an unlocked container opens its window;
  - a locked container shows the lock level (Morrowind.esm has no "locked" string; OpenMW only plays a sound).
- E - jump.
- Tab - inventory; closed with Esc.

**Windows.**
- Inventory:
  - a grid of 42x42 icons with a count in the corner;
  - tabs All, Weapon, Apparel, Magic, Misc (the `sortfilteritemmodel` categories of OpenMW);
  - tooltip on hover;
  - weight line.
- Container: title from the record name, contents grid, "Take All" and "Close". A click transfers a stack in either
  direction.

**HUD.**
- Label under the crosshair - tooltip lines, centered, below the crosshair, owned in red.
- The label was not drawn since step 21: the `SMwText` layout cache was not reset when the font, text, and alignment
  changed. Fixed at the root (portion 4).

**Commands.**
- `mw.look`, `mw.activate`, `mw.goto`, `mw.activatables`, `mw.inv`, `mw.give`, `mw.inventory`, `mw.container`.
- `mw.ui_shot window=inventory|container`.
- `mw.ring_test` runs the ring scenario through the same code paths as space, a click in the window, and the Close
  button.

**Checks for the agent.** `.pi/checks.json`:
- `verify`: build, ue, pytest;
- `measure`: package, short-fly.

The `scripts/checks.py` wrapper validates the result:
- the packaged game must be newer than the sources;
- the short fly counts only if it completes, and then it reports stutters and peak memory.

## Frames

`runtime/cache/reports/`:
- label: `s22_label_centred.png`;
- taking with message: `s22_take_lantern.png`;
- space on the barrel: `s22_space_barrel.png`;
- inventory: `s22_p3_inventory_720.png`;
- container: `s22_p3_container_720.png`, `s22_p3_container_1440.png`.

## Final checks (controller, build a938751, on an idle machine)

| Check | Result | Threshold |
|---|---|---|
| Build | passed | - |
| UE tests | 83, 0 failed | - |
| pytest | 940 passed | - |
| Packaging | passed | - |
| Short fly x2 | 0 and 0 stutters; peak memory 1965 and 1971 MB; video memory 2.7 GB | up to 2.5 GB |
| `mw.ring_test` | world, activate, take, close - all PASS, overall PASS | passes |

## Execution

**Muse:**
- portion 1 - about 80 minutes, after three failed runs due to proxy accounting;
- portion 2 - about 2.5 hours, stopped; portion 2c - about 3 hours, stopped, the controller finished the in-game
  verification;
- windows - about 3 hours, in parallel with 2c;
- portion 4 - about an hour, alone;
- groundwork - five tasks, all accepted.

**Owner, 2026-10-21:** parallelize only when it is genuinely needed. Windows next to portion 2c is an example of
parallelism for parallelism's sake:
- both tasks built and launched the game and queued up for packaging;
- they interfered with memory measurements;
- they edited the same file.

One task made about 67 turns in 10 minutes; four parallel ones made about 10 each. Rule: tasks involving the game are
not run side by side.

**Memory.**
- While a second game was running from a neighboring worktree, loading reached 5.6-6.5 GB. Probable cause -
  competition for video memory, not proven.
- On an idle machine, standing at the start is 1.7-2.3 GB, short fly - 1.97 GB.

**Controller mistakes:**
- broken fixture merge (99c48a2): I suppressed the regeneration error by sending output to /dev/null; fixed in e78129e;
- during acceptance of step 21 I mistook the missing label for "crosshair on a guard".

**Found while working:**
- `FString` in UE 5.8 compares case-insensitively by default;
- reply ordering: the `merge` flag in `readInfo` is set by file number (`esmstore.cpp:176`). Python and C++ now
  agree.

## Acceptance

| Specification item | Status |
|---|---|
| Ring scenario by command and live | by command - PASS; live with the keyboard not verified: runs go without a window |
| Labels and tooltips match the reference | UE test `Tooltips`: 53 cases |
| Taken items do not return after cell reload | verified in game |
| Frames of inventory, container, and label | sent to the owner |
| Short fly without new stutters, memory up to 2.5 GB, tests | 0 stutters, 1.97 GB, tests pass |

## What remains open

- Keyboard verification (Tab, space, Esc) in the game window.
- The VSM overflow message when standing at the start is visible in the frames.
- Tooltips in the windows were not captured in the frames: during the scenario run the mouse hovers over nothing.
- `game.py run` does not pass the item id with space: quotes break `-ExecCmds`.
- The loader does not store the count of items in a stack lying in the world: it takes 1.
