# Step 43: Trade and Travel

Basis: step 42 (character growth) was accepted by the owner on 27.11.2026, main 6af1bed. Reference - OpenMW 0.48 (`vendor/OpenMW-src`, tag openmw-0.48.0; the step's files are downloaded into `vendor/OpenMW-src/s43/`, not into git).

## 1. Why

After step 42 the player has gold and skills, but gold is only spent on trainers, and between cities the only option is walking. In this step gold starts to work: merchants can be bought from and sold to with haggling, and caravaneers, boatmen, and guild guides let you travel to another city for money and time. Trading raises the Mercantile skill, and haggling changes the merchant's disposition.

Owner decisions of 27.11:
- step 43 - trade and paid travel (out of the five proposed options);
- character creation, combat, magic, and debt collection - later.

## 2. Goals, non-goals, anti-goals

Goals:
1. **Services in dialogue.** Above the topics, like the Training line of step 42, "Barter" (`sBarter`) appears if the NPC has at least one goods flag (`AIDT` services & `AllItems` = 0x27FF, plus `MagicItems` 0x1000 for enchanted items), and "Travel" (`sTravel`) if the record has destinations (`DODT`). Line order - as in `DialogueWindow::updateTopics`: Barter, Travel, Training.
2. **Service refusal.** Before opening the service window, the `Service Refusal` topic is checked with a `Function_Choice` filter = service type (`DialogueManager::checkServiceRefused`; types - from `mwbase/dialoguemanager.hpp`, to be downloaded). If a line is found - it is shown in the dialogue with the `sServiceRefusal` header, its result script is executed, and the window does not open. The check also applies to step 42 training.
3. **Merchant gold pool.** The merchant has its own pool (`GoldPool`), initially the record's `Gold` (`NPDT`). When the dialogue opens, if at least `fBarterGoldResetDelay` game hours have passed since the last restock, the pool is reset to the record's `Gold` (`DialogueWindow::restock`).
4. **Merchant goods.** The window shows the NPC's inventory (without equipped items and gold), the contents of containers in its cell whose owner is this NPC, and items lying in the cell with this owner (`getContainersOwnedBy`, `getItemsOwnedBy`). Service filter - `canSell` of item classes (`mwclass_*.cpp`: weapons, armor, clothing, books, ingredients, probes, marks, lights, apparatus, repair, misc (not keys), potions; enchanted - also via `MagicItems`). Purchases come first from the NPC's pockets, then from containers (order of `itemSources`).
5. **Trade window.** Layout per `openmw_trade_window.layout`: title - merchant name, filters (All, Weapons, Clothing, Magic, Misc), goods grid, "Your gold" (`sYourGold`) and "Merchant gold" (`sSellerGold`) lines, deal total with "Buy/Sell" sign (`sTotalCost`/`sTotalSold`), and buttons -/+ for haggling (with hold, like `onIncreaseButtonPressed`), "Offer" (`sBarterDialog8`), "Max sale" (`sMaxSale`), "Cancel". The player's inventory window opens alongside: a click on an item in it puts it "up for sale", a click on a good puts it "into the purchase"; a repeated click returns it. For a stack larger than 1 - a quantity window (`countdialog.cpp`).
6. **Prices and haggling.** Item price - `getEffectiveValue` (value * condition fraction; for items without condition - value) via step 42's `BarterOffer`, capped at 75% of base (`updateOffer`). "Offer": checks for "nothing selected" (`sBarterDialog11`), "you don't have enough gold" (`sBarterDialog1`), "the merchant doesn't have enough" (`sBarterDialog2`); then `Trading::haggle` (formula and dice roll - as in `mwmechanics/trading.cpp`). Success: items and gold are exchanged, the merchant's pool changes, sound `Item Gold Up`, Mercantile growth via `skillUsageSucceeded(Mercantile, 0, skillGain)`. Both success and refusal change disposition (`iBarterSuccessDisposition` / `iBarterFailDisposition`, `applyBarterDispositionChange`); refusal - message `sNotifyMessage9`. Creatures only trade without haggling (an offer worse than base - refusal).
7. **Creature merchants.** For `CREA`, `AIDT` services and `DODT` are read; creatures with goods flags (Creeper, mudcrab merchant) trade the same way, but haggling always fails and disposition does not change.
8. **Goods restock.** Items in `NPCO`/`CNTO` with a negative count are restocked to the absolute value of the count, like `ContainerStore::restock` (when - per `cellstore.cpp`/`mwworld_worldimp.cpp` 0.48, to be downloaded; see section 9).
9. **Travel window.** Per `openmw_travel_window.layout`: title `sTravelServiceTitle`, list caption `sServiceTravelTitle`, list of lines "City - N gold" (`#{sCell=...}`, `sgp`), "Your gold", "Cancel". A line the player cannot afford is grayed out and not clickable.
10. **Trip price and time.** From an interior cell (Mages Guild) the price = `fMagesGuildTravel`, time does not pass, sound `mysticism cast`. Otherwise the distance d from the player to the destination (3D for price, 2D for time), price = max(1, d / `fTravelMult`), then `BarterOffer` (purchase); hours = int(d2D / `fTravelTimeMult`), rest by sleeping for those hours (`RestHours(..., bSleep=true)`) and time advancement (`AdvanceHours`) as in step 42's rest. Gold goes from the player's pocket into the NPC's pool. Screen fade-out, player teleport (`UMwGameInstance::Travel`) to the destination: into the interior by name `DNAM`, outside - into the cell by coordinates, with rotation from `DODT`. After the trip the dialogue is closed.
11. **Save format 4.** Adds the gold pool and last restock time of each merchant traded with, and what has already been restocked. Format 1-3 slots load: pools - from the records.
12. **Verification commands.** `mw.barter <npc> [buy=<item>[:<n>]] [sell=<item>[:<n>]] [offer=<gold>]` and `mw.travel <npc> [to=<n>]`, `ui_shot window=barter|travel` (check names for collisions); verification with real clicks in the spirit of `mw.train_input_test`: trading (select, Offer, Cancel, Goodbye) and a trip with saving and loading after it.

Non-goals:
- stealing, stolen items and their confiscation (`isItemStolenFrom`) - no crimes;
- companions on the trip (`getFollowers`) - no companions; price x1;
- services "Spells", "Create Spell", "Enchant", "Repair", "Persuasion" - separate steps;
- item condition: for now items are always in perfect condition (no combat), condition fraction = 1;
- buying at prices above 75% and other original-vs-OpenMW differences - we take OpenMW behavior;
- travel on silph striders as a visible journey - only teleport with fade-out.

Anti-goals:
- gold or items appear or disappear during a deal (the sum of player and merchant gold before and after the deal differs by something other than zero; an item is duplicated);
- a purchased item stays in the merchant's container or in the world;
- the trip puts the player into a wall, underground, or into water instead of the destination;
- quests below 359/3 or a broke state appear, and this is not analyzed;
- save formats 1-3 fail to load;
- the trade and travel windows lose the mouse or Esc, and the window beneath them does not accept input after closing (lesson of step 42).

## 3. Approaches

- **1. OpenMW rules in a data module (new `Data/MwTrade` for prices, haggling, goods filter, and travel price) with C++ tests on numbers computed per OpenMW, then the windows and hookup to the game (controller decision: steps 41 and 42 were done this way, the owner chose this approach for step 42).**
- **2. Rules directly in the windows.** Rejected: haggling and prices cannot be verified without the windows, formula errors are not visible by eye.
- **3. Trading through step 22's chest window with prices.** Rejected: in OpenMW the deal is assembled entirely and confirmed by "Offer" with haggling; per-item exchange on click changes the rules and provides no haggling.

## 4. Data and formulas

- Sources (downloaded into `vendor/OpenMW-src/s43/`): `tradewindow.cpp`, `tradeitemmodel.cpp`, `travelwindow.cpp`, `countdialog.cpp`, `mwmechanics/trading.cpp`, `mwworld/containerstore.cpp`, layouts `openmw_trade_window.layout`, `openmw_travel_window.layout`. Already in vendor: `mwgui_dialogue.cpp` (service lines, `restock`), `dialoguemanagerimp.cpp` (`checkServiceRefused`), `filter.cpp` (`Function_Choice`), `loadnpc.cpp/.hpp` (service flags, `DODT`/`DNAM`), `mwclass_*.cpp` (`canSell`, `getValue`).
- To download: `mwbase/dialoguemanager.hpp` (service types), `mwworld/cellstore.cpp` and `worldimp.cpp` 0.48 (`getContainersOwnedBy`, `getItemsOwnedBy`, when `restock` is called), `components/esm3/transport.cpp` (`DODT` format), `openmw_count_window.layout`.
- `DODT`: 6 floats (position x, y, z and rotation x, y, z in radians), followed by an optional `DNAM` - the name of the interior cell. The destination's exterior cell - by coordinates (8192 per cell), name - as for the cell on the map (the `CELL` name, otherwise the region name).
- All numbers - content GMSTs. The NPC `AIDT` flags are already read (`FMwEsmNpc::Services`); for `CREA` - add it.

## 5. Interface

```
 Trade: Arrille                                Player inventory
 +------------------------------------------+      +-------------------+
 | [All][Weapons][Clothing][Magic][Misc]    |      | (click = sell)    |
 | [sword 25] [boots 12] [potion 8] ...     |      |                   |
 |                                          |      +-------------------+
 | Your gold: 87       Merchant gold: 450   |
 | Buy for: [ 37 ] [-][+]                   |
 | [Max sale]        [Offer]      [Cancel]  |
 +------------------------------------------+

 Travel
 +------------------------------+
 | Destinations                 |
 |  Balmora  -   20 gold        |
 |  Vivec    -   45 gold (gray) |
 | Your gold: 30    [Cancel]    |
 +------------------------------+
```

- The windows are modal over the dialogue; Esc and "Cancel" close the service window and return to the dialogue (trading - without a deal, selected items are put back). After the trip the dialogue is closed.
- The inventory window in trading - the same window as step 22, in sell mode (a click puts an item up for sale, not uses it).
- Messages - via HUD and dialogue messages, as in OpenMW.

## 6. Saving

- Format 4: format 3 plus a merchant table (id -> gold pool, last restock time, goods restock mark) if they differ from the record. NPC inventories, containers, and items removed from the world are already saved (steps 22 and 39). Raise `WorldStateFieldSize` if not enough, with the same `static_assert`.
- Format 1-3 slots load: merchants - as in the records.

## 7. Verification

- C++ tests:
  - goods filter by service flags (each item class, keys, gold, enchanted with `MagicItems`);
  - buy and sell price with the 75% cap on 3-4 sets of stats and disposition computed per OpenMW;
  - `haggle`: acceptance on a favorable offer, creature refusal, chance formula and Mercantile growth on a given roll (roll - via an injectable generator);
  - deal: the sum of player and merchant gold is preserved, items transfer, the pool changes, insufficient gold on either side;
  - pool restock via `fBarterGoldResetDelay` and goods restock for negative counts;
  - parsing `DODT`/`DNAM`, trip price and hours for interior and exterior;
  - `Service Refusal` by `Function_Choice` for Barter, Travel, Training;
  - save format 4, loading 1-3.
- Runs: tests, quests (359/3, broke 0, changes analyzed), window frames, verification with real clicks (trading and a trip with saving and loading).
- Owner acceptance: buy and sell from Arrille, haggle (+/-), see Mercantile growth and disposition change; travel from Seyda Neen on a silph strider to Balmora and back; check that Esc and Cancel in the windows do not break the dialogue.

## 8. Implementer (controller) decisions, the owner may adjust

- The merchant for acceptance - Arrille (Seyda Neen, Arrille's Tradehouse); the caravaneer - the Seyda Neen silph strider (the implementer verifies via `DODT` and names it in the report).
- The quantity window is made right away; without it trading in stacks is inconvenient.
- Items lying in a cell owned by a merchant are sold (as in OpenMW); purchased items are removed from the world by the same mechanism as pickup.
- The service refusal check is extended to step 42 training.
- The haggling roll - via a generator that tests substitute.

## 9. What remains for the implementer

- When goods with a negative count are restocked: per 0.48 (the downloaded `cellstore.cpp`/`worldimp.cpp`); if there it is tied to mechanisms that do not exist - at dialogue opening together with gold, and record this in the report.
- Keyboard entry of the haggling amount in the total field - if cheap; otherwise only -/+.
- Fade-out during the trip - whether step 33/39's loading screen has something ready, otherwise the loading screen.
- Module `Data/MwTrade` or an extension of `MwGrowth` - depending on size.
