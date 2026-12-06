# Runtime Plan Step 22: Items and Containers (Stage 3)

Date: 2026-10-20. Status: approved by the owner on 2026-10-20.

Basis: roadmap, stage 3: "You can open a barrel, take a ring, and see
it in the inventory". Reference - OpenMW 0.48.

## 1. What already exists

- **Records.**
  - Python: `tools/tes3tool/items.py` - 12 item types, containers with contents via leveled lists, reference fields
    in cells (owner, lock, key, trap, charge).
  - C++: `Data/MwEsmParse`, `Data/MwContent` (`Items`, `Containers`), `Data/MwItems` (container contents with a
    reference seed).
  - The ring `ring_keley` lies in the barrel `chargen barrel fatigue`, cell (-2,-9), reference 0x02a333.
- **Tooltips and labels.** `tools/tes3tool/tooltips.py` based on `tooltips.cpp` and OpenMW classes: strings, GMST
    strings, Seyda Neen inventory list.
- **Step 21 interface.** Windows, list, tooltip, HUD with a label under the crosshair (currently doors only),
    MessageBox, messages.
- **World.** Cell statics are grouped into instanced meshes by model. An individual instance has no reference to an
    ESM record, and items need one.
- **Keys currently.** The walking pawn jumps on Space, uses a door on E.

## 2. Goal and scope

The player looks at an item, container, door, or NPC and sees a label like in the game. With Space the player:
- takes an item - it disappears from the world and appears in the inventory;
- opens a container - a contents window next to the inventory, items move in both directions.

The player's inventory is a window with an icon grid.

World changes - a taken item and new container contents - are stored in one place, the world state. Saving
(stage 9) will write exactly that.

Out of scope:
- equipment and the character doll (stage 7);
- choosing a number from a stack, dragging, dropping into the world;
- lockpicks and traps;
- crimes;
- barter;
- object scripts `OnActivate` (stage 5).

## 3. Owner decisions (2026-10-20)

| # | Question | Decision |
|---|---|---|
| 1 | Activation key | Space, as in the original; jump moves to E (as in the original) |
| 2 | Inventory screen | icon grid with counts, filters by type (all, weapons, clothing, magic, misc), tooltip on hover, total weight; no doll and no equipment |
| 3 | Container | window next to the inventory, a click moves an item in both directions (whole stack), "Take All" and "Close" buttons |
| 4 | Owned and locked | owned is marked (red label or crosshair, as in OpenMW), taking is allowed without consequences; a locked container does not open, message "Locked" (GMST string) |

## 4. Architecture (draft)

- **References in the world.** Activatable references (items, containers, activators) are built as separate
  components with a reference number. Statics stay in groups. The gaze trace finds a reference the way it currently
  finds a door.
- **Label under the crosshair.** Tooltip strings following the rules of `tooltips.py`, ported to C++ and checked
  against the fixture. Owned is highlighted with color.
- **World state** (`UMwWorldState`):
  - taken references - not built on a fresh cell load;
  - container contents after the first opening;
  - the player's inventory.

  Container contents are resolved on first opening with the reference seed (`Data/MwItems`).
- **Windows.**
  - The inventory opens with the Tab key, like the original's menu mode: a 42x42 grid with icon and count.
  - Container window: title - container name, grid, "Take All" and "Close" buttons.
  - Tooltip on hover - the same strings as the label.
  - Icons are taken from `icons/` via `MwUiAssets`.
- **Commands for verification.**
  - `mw.activate [ref=<number>]` - activate what we are looking at, or a reference by number.
  - `mw.inv` - dump the inventory to the log.
  - `mw.ui_shot window=inventory|container`.
  - Ring scenario - a single command `mw.ring_test`: go to the barrel, open, take the ring, check the inventory.

## 5. Batches for Muse

1. World state, porting tooltips to C++ with the fixture from `tooltips.py`, `mw.inv`; tests.
2. Activatable references as separate components, gaze trace, label under the crosshair, Space and E, take item;
   short flight - the cost of separate components.
3. Inventory and container windows, icons, filters, item transfer, locked containers; screenshots; `mw.ring_test`.
4. Opus: screenshots for the owner, in-game review, report.

## 6. Acceptance

- The ring scenario passes both by command and live: approach the barrel, Space, take the ring, Tab - the ring is in
  the inventory.
- Labels and tooltips match the `tooltips.py` reference (test).
- A taken item does not come back on unload and a fresh cell load.
- Screenshots of the inventory, container, and label (evaluated by the owner).
- Short flight without new stutter; memory up to 2.5 GB; tests pass.
