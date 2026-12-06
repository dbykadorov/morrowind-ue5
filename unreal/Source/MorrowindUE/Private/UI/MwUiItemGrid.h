#pragma once

#include "CoreMinimal.h"
#include "Input/Reply.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SLeafWidget.h"
#include "Data/MwTooltip.h"

struct FMwContent;
class FMwUiTheme;
class SMwTooltip;
class UMwWorldState;
struct FSlateBrush;

/* The grid of item icons the inventory and the container window are built on (spec 3.2 and 3.3 of the step 22
   design): the ItemView of OpenMW (apps/openmw/mwgui/itemview.cpp) and the model in front of it
   (sortfilteritemmodel.cpp).

   The model is kept out of the widget, in MwItemGrid, so a test can check the filtering, the ordering and the
   moving of stacks without a viewport to draw on - the same split portion 2 made for the arithmetic of the list
   and the bar (MwVisibleRows, MwThumbRect).

   The rules this copies:

   * the cell is 42x42 and the layout steps by 42 (the IntCoord(0,0,42,42) of every MW_ItemIcon and the
     `y += 42; x += 42` of ItemView::layoutWidgets). The cells fill a column before the next one: rows =
     height/42, and item i sits at column i/rows, row i%rows;
   * the count of a stack is drawn in the bottom right of the cell when it is more than one (ItemWidget::setCount
     and the Count child of the MW_ItemIcon skin, a 24x18 box at 25,24 aligned bottom right);
   * the icon is the ITEX of the record under icons/ (ESM::Record::calculateIconPath: "icons\\" plus the field of
     the record, lower cased). Morrowind.esm names the file with its extension ("m\\Tx_Gold_001.tga"), but a
     record of an ESP can name it without one, and then OpenMW's SceneManager::findIcon tries .dds and .tga;
   * the tabs of the inventory are the categories of SortFilterItemModel (Category_Weapon 1<<1,
     Category_Apparel 1<<2, Category_Misc 1<<3, Category_Magic 1<<4, Category_All 255), and an enchanted thing
     belongs to Magic as well as to its own category;
   * the order of the cells is the Compare of sortfilteritemmodel.cpp: by record type, then by name, then by
     enchantment charge, then by condition, then by remaining time, then by value, then by weight, then by id. */
namespace MwItemGrid
{
	// ItemView: every cell is 42x42 and the layout steps by 42.
	inline constexpr float CellSize = 42.0f;

	// SortFilterItemModel::Category of sortfilteritemmodel.hpp, with the same numbers.
	enum ECategory : uint32
	{
		Weapon = 1u << 1,
		Apparel = 1u << 2,
		Misc = 1u << 3,
		Magic = 1u << 4,
		All = 255u,
	};

	// One stack of a store: the id of the base record and how many of it the store holds.
	struct FStack
	{
		FString Id;
		int32 Count = 0;
	};

	// One cell of the grid: the stack, what the record says about it, and its tooltip.
	struct FCell
	{
		FString Id;
		FString Name;		// Class::getName: the FNAM of the record, else its id
		FString Icon;		// the ITEX of the record, as the record names it
		FString Record;		// "WEAP", "ARMO", "CLOT", "MISC", ...
		int32 Count = 0;
		// The category bits of the record; an enchanted thing also has Magic.
		uint32 Category = 0;
		bool bEnchanted = false;
		// The keys of Compare, in the order Compare reads them.
		int32 TypeOrder = 0;
		int32 ChargePercent = -1;	// -1 for a thing with no enchantment, 101 for a constant effect
		int32 Health = -1;		// -1 for a thing that has no condition
		int32 UsageTime = 0;	// the remaining time of a light, 0 for everything else
		int32 Value = 0;
		double Weight = 0.0;
		// The lines of Data/MwTooltip.h joined with newlines: what the hover of the cell shows.
		FString ToolTip;
	};

	/* The icon of a record as a Data Files name: "icons/" and the ITEX field lower cased, the way
	 ESM::Record::calculateIconPath builds it. Empty for a record that names no icon. */
	FString IconPath(const FString& Icon);

	/* The first icon the theme can draw for a record: the path of the record, and when that is not there the
	 same name with .dds and with .tga, which is what OpenMW's SceneManager::findIcon falls back to. Null when
	 none of them is in Data Files. */
	const FSlateBrush* FindIconBrush(const FMwUiTheme& Theme, const FString& Icon);

	// getTypeOrder of sortfilteritemmodel.cpp; 0 for a type the switch does not name.
	int32 TypeOrder(const FString& RecordType);

	// The category bits of a record: the switch of SortFilterItemModel::filterAccepts.
	uint32 CategoryOf(const FString& RecordType, bool bEnchanted);

	/* The Compare of sortfilteritemmodel.cpp over two cells: true when Left comes first. The cells of one grid
	 are built by Build, which fills the keys from the records of the content. */
	bool CompareCells(const FCell& Left, const FCell& Right);

	/* One cell for one stack: the record of the id (Data/MwTooltip.h reads the same record for the look label),
	 the tooltip of the stack and the keys of the order. False when the content has no record for the id - a
	 stack of an unknown id is not drawn, the way an NPCO line of an id the store does not have adds nothing. */
	bool CellFor(const FString& Id, int32 Count, const FMwContent& Content, const MwTooltip::FSettings& Settings,
		FCell& Out);

	/* The cells to show: the stacks of the store, without the ones the category rejects, in the order of
	 CompareCells. `Category` is one of ECategory (All shows everything). */
	TArray<FCell> Build(const TArray<FStack>& Stacks, const FMwContent& Content, uint32 Category,
		const MwTooltip::FSettings& Settings);

	// The rows of the layout: ItemView's `rows = maxHeight/42`, never less than one.
	int32 RowsFor(float Height);
	// The column and the row of item Index, and the number of columns the items of N need.
	FIntPoint CellPosition(int32 Index, int32 Rows);
	int32 ColumnsFor(int32 NumItems, int32 Rows);

	/* The two moves of the windows, over the state of the world (World/MwWorldState.h): the click of a cell of
	 the container window takes the whole stack to the player, the click of a cell of the inventory while a
	 container is open puts the whole stack into it. Both answer false when the move is not possible. */
	bool TakeStack(UMwWorldState& State, const FString& CellKey, uint32 RefNum, const FString& Id);
	bool PutStack(UMwWorldState& State, const FString& CellKey, uint32 RefNum, const FString& Id);
}

/* The grid widget: the cells of the model painted by hand, the way SMwList paints its rows. It takes the mouse
   - a click answers the id of the stack that was clicked and the window decides what to do with it - and shows
   the tooltip of the hovered cell next to it. */
DECLARE_DELEGATE_OneParam(FOnMwItemClicked, const FString& /*Id*/);

class SMwItemGrid : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SMwItemGrid)
		: _CellSize(MwItemGrid::CellSize)
		, _TextScale(1)
	{}
		SLATE_ARGUMENT(TSharedPtr<const FMwUiTheme>, Theme)
		SLATE_ARGUMENT(float, CellSize)
		SLATE_ARGUMENT(int32, TextScale)
		SLATE_EVENT(FOnMwItemClicked, OnClicked)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	// The cells to show; the scroll is kept when the new list is long enough for it.
	void SetItems(const TArray<MwItemGrid::FCell>& InItems);
	int32 NumItems() const { return Items.Num(); }
	const TArray<MwItemGrid::FCell>& ItemsRef() const { return Items; }
	// The cell the pointer is over, INDEX_NONE when it is over nothing.
	int32 HoveredIndex() const { return Hovered; }
	/* The tooltip of the window, if it has one: the grid writes its text when the pointer moves over a cell and
	 hides it when the pointer leaves. It is not a child of the grid, because the box of MW_Box has to reach past
	 the edge of the window the way the tooltip of the game does. */
	void SetToolTip(const TSharedPtr<SMwTooltip>& InToolTip);
	// Where the top left of that tooltip goes, in the units of the grid: beside the hovered cell, on the side
	// that has room for it.
	FVector2D ToolTipOffset() const;
	// The scroll: the grid moves a whole column at a time, the way the columns of the view are filled.
	int32 FirstColumn() const { return FirstVisibleColumn; }
	void SetFirstColumn(int32 InColumn);
	// The rows and columns of the size of the last paint (the layout of ItemView needs the height it has).
	int32 Rows() const;
	int32 Columns() const;
	// The cell a point of the widget is in, INDEX_NONE when it is in none of them.
	int32 CellAt(const FVector2D& Local) const;
	/* The index of the cell that holds that item id, INDEX_NONE when the grid shows none. The order is the order
	   of Build, which the player sees as the order of the cells (mw.ring_quest_test, step 24 portion 4). */
	int32 IndexOfItem(const FString& ItemId) const;
	/* The centre of one cell in the screen pixels of its Slate window: the point a real click goes to, the same
	   way FMwUiDialogueWindow names the centre of its buttons. */
	bool CellCenter(int32 Index, FVector2D& OutCenter) const;

	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual void OnMouseLeave(const FPointerEvent& Event) override;
	virtual FReply OnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event) override;

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;

private:
	// The tooltip of the hovered cell: the box of MW_Box over the dark ground, drawn outside the grid.
	int32 PaintToolTip(const FGeometry& AllottedGeometry, FSlateWindowElementList& OutDrawElements, int32 Layer,
		const FLinearColor& Tint) const;

	TSharedPtr<const FMwUiTheme> Theme;
	TArray<MwItemGrid::FCell> Items;
	FOnMwItemClicked OnClicked;
	float Cell = MwItemGrid::CellSize;
	int32 TextScale = 1;
	// The paint clamps it to what fits the width it has this frame, the way SMwList clamps its first row.
	mutable int32 FirstVisibleColumn = 0;
	int32 Hovered = INDEX_NONE;
	TWeakPtr<SMwTooltip> ToolTip;
	// The height of the last paint: the rows of the layout depend on it.
	mutable float LastHeight = 0.0f;
	mutable float LastWidth = 0.0f;
};
