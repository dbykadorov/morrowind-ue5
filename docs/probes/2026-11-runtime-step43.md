# Step 43: Trade and Travel

Date: 27.11.2026. Specification: `docs/design/2026-11-27-runtime-step43-trade-travel-design.md`.

## Summary

Accepted by the owner on 27.11.2026. Tests 218/0, quests 359/3 (broke 0, fixed 0). Checks with real clicks: `mw.trade_input_test barter arrille` and `mw.trade_input_test travel darvame_hleran` - PASS on the final package.

## What was done

1. **ESM data**: destination entries `DODT`/`DNAM` on NPCs and creatures, `AIDT` services and gold `NPDT` on creatures.
2. **`Data/MwTrade` module** (C++ tests `Trade.Price`, `Trade.Deal`, `Trade.Travel`): what the merchant takes based on service flags (`canSell`), stack price with a 75% cap (`updateOffer`), `haggle` with an injectable roll, "Offer" checks, relation change, gold and goods restocking with a negative number, price and travel hours.
3. **Dialogue**: Barter, Travel, Training lines (order via `updateTopics`); `Service Refusal` via `Function_Choice` before any service window, including training.
4. **Merchant gold reserve**: restocked to the record when a conversation starts (and when trade is opened without a conversation) once every `fBarterGoldResetDelay` hours; persisted in the save.
5. **Trade window**: filters, goods grid, player and merchant gold, total, -/+, "Max. sale", "Offer", "Cancel"; the inventory window sits next to it in sale mode. A selection moves into the other side's window, a repeated click returns it (like `TradeItemModel` borrowed). A quantity window for stacks.
6. **Goods**: merchant inventory without worn items and gold, containers and cell items owned by a merchant; purchased items are taken from pockets first, then from containers, then from shelves (an item from a shelf disappears from the world).
7. **Travel window**: destinations with a price, greyed out - if gold is insufficient; destination name - cell name, otherwise region name. Travel: gold goes into the NPC's reserve, sleep for the travel hours, relocation, dialogue closes; from an interior (Mages Guild) - `fMagesGuildTravel` via `getBarterOffer`, time does not pass.
8. **Save format 4**: merchant table (gold, restock hour); formats 1-3 are read.
9. **Commands**: `mw.barter <npc> [buy=] [sell=] [adjust=] [max] [offer=]`, `mw.travel <npc> [to=]`, `mw.trade_input_test barter|travel <npc> [quit]`, `ui_shot window=barter|count|travel`.

**Found along the way:**
- In OpenMW the Mages Guild guide's price also goes through `getBarterOffer` (the specification said "fixed").
- The Balmora siltstrider dock - cell (-3,-3), not (-2,-3).
- Without a conversation goods were not restocked (73 instead of 87 for Arille) - restocking also happens when the window is opened.

## Differences and open items

- The -/+ buttons do not repeat while held; the quantity window is button-only, without a slider or input field; keyboard entry of the haggling amount is not implemented.
- The fade-out during travel - the map-change loading screen.
- Creature-merchant goods: creatures have no inventory in the world state, a creature only buys (barter - always refused, as in OpenMW).
- Candidates for the next steps (owner, 27.11): visible siltstrider rides, loading screens at doors.