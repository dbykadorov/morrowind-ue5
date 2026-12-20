#pragma once

#include "CoreMinimal.h"
#include "Templates/SharedPointer.h"
#include "UI/MwUiItemGrid.h"

class SMwButton;
class SMwItemGrid;
class SMwText;
class SMwWindow;
class UMwUiSubsystem;

/* The two windows of roadmap stage 3 (spec 3.2 and 3.3 of the step 22 design): the inventory of the player and
   the contents of a container, both built on the icon grid of UI/MwUiItemGrid.h.

   The inventory window is the title, the five filter tabs of OpenMW's inventory, the grid of the stacks the
   player carries, and the weight line under it. The container window is the title (the name of the container),
   its grid, and the two buttons of the game - "Take all" (GMST sTakeAll) and "Close" (GMST sClose).

   A click moves a whole stack (spec 3.3: no count dialog and no dragging yet): in the container window it goes
   to the player, and while the container window is open a click in the inventory goes the other way. OpenMW
   opens the inventory with a container (mwgui/container.cpp and WindowManager::pushGuiMode), so OpenContainer
   opens both and closing the container closes both with it.

   The windows are not modal: a modal window would make the window under it HitTestInvisible (the rule of the
   stack in UI/MwUiSubsystem.cpp), and the two of them have to take clicks at the same time for the transfer to
   work.

   Everything the windows show is read from World/MwWorldState.h, which is the one place the changes of the
   player live; the windows never touch a cell or a record of their own. */
class FMwUiItemWindows
{
public:
	explicit FMwUiItemWindows(UMwUiSubsystem* InOwner);

	// ------------------------------------------------------------------ the inventory

	bool OpenInventory();
	bool ToggleInventory();
	void CloseInventory();
	bool IsInventoryOpen() const;
	/* Clicks the cell of one item of the open inventory through the same path a real click takes
	 (OnInventoryCellClicked). False when the inventory is closed or the grid holds no such item. */
	bool ClickVisibleInventoryItem(const FString& ItemId);

	// ------------------------------------------------------------------ the container

	/* Opens the contents of one container reference beside the inventory. The contents are rolled through
	 UMwWorldState::OpenContainer, so the same barrel holds the same things every time. False when the content
	 has no CONT record for the base id, or when the game has no viewport to open a window on. */
	bool OpenContainer(const FString& CellKey, uint32 RefNum, const FString& BaseId);
	bool IsContainerOpen() const;
	void CloseContainer();

	TSharedPtr<SMwWindow> InventoryWidget() const { return InventoryWindow; }
	TSharedPtr<SMwWindow> ContainerWidget() const { return ContainerWindow; }

	// The tab of the inventory that is on (MwItemGrid::ECategory), for a test and for the log of a command.
	uint32 FilterCategory() const { return Category; }
	void SetFilterCategory(uint32 InCategory);

	// Rebuilds both grids and the weight line from the state of the world.
	void Refresh();
	/* Runtime step 43: while the barter window is open, a click on a cell of the inventory goes to the trade
	   (TradeClick: offer the stack for sale, or take back a good chosen to buy; false when nothing moved), and
	   the stacks of the grid are what the trade makes of them (TradeAdjust: less what is offered, plus what is
	   chosen to buy - the items borrowed of tradeitemmodel.cpp). Unset otherwise. */
	TFunction<bool(const FString&)> TradeClick;
	TFunction<void(TArray<MwItemGrid::FStack>&)> TradeAdjust;

	/* The size of the two windows, and where they go when both are open: the pair centred on the screen, the
	 container on the left and the inventory on the right, as the window settings of OpenMW put them. */
	static constexpr float WindowWidth = 320.0f;
	static constexpr float WindowHeight = 420.0f;

private:
	// The world state and the records of the game instance, or null while the game has none.
	class UMwWorldState* WorldState() const;
	const struct FMwContent* Content() const;

	void BuildInventory();
	void BuildContainer();
	// The row of the five tabs of the inventory (openmw_inventory_window.layout: AllButton, WeaponButton, ...).
	TSharedRef<SHorizontalBox> BuildTabs();

	void OnInventoryCellClicked(const FString& Id);
	void OnContainerCellClicked(const FString& Id);

public:
	/* The centre of the cell that holds that item and of the Close button, in the screen pixels of the Slate
	   window: the points a real click goes to (mw.ring_quest_test, runtime step 24 portion 4). */
	bool ContainerCellCenter(const FString& ItemId, FVector2D& OutCenter) const;
	bool ContainerCloseButtonCenter(FVector2D& OutCenter) const;
	// How many cells of the open container hold that id, INDEX_NONE when none does.
	int32 ContainerCellIndex(const FString& ItemId) const;
	void OnTakeAll();

	// The two windows side by side: the position of each, in the units of the interface.
	FVector2D InventoryPosition() const;
	FVector2D ContainerPosition() const;

	UMwUiSubsystem* Owner;
	TSharedPtr<SMwWindow> InventoryWindow;
	TSharedPtr<SMwWindow> ContainerWindow;
	TSharedPtr<SMwItemGrid> InventoryGrid;
	TSharedPtr<SMwItemGrid> ContainerGrid;
	TSharedPtr<SMwText> WeightLine;
	TArray<TSharedPtr<SMwButton>> Tabs;
	// The Close button of the container window (sClose), whose centre a dev command clicks.
	TSharedPtr<SMwButton> ContainerClose;
	uint32 Category = MwItemGrid::All;

	// Which container the container window shows; empty while it is closed.
	FString ContainerCellKey;
	uint32 ContainerRefNum = 0;
	FString ContainerBaseId;
};
