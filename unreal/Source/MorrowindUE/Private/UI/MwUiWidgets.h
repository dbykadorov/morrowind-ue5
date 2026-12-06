#pragma once

#include "CoreMinimal.h"
#include "Input/Reply.h"
#include "Styling/SlateBrush.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SLeafWidget.h"
#include "Data/MwBitmapFont.h"

class FMwUiTheme;
class SVerticalBox;

/* The pieces of a MyGUI skin (spec 4 of runtime step 21): four corners drawn at their own size, four edges
   stretched between them, and an optional fill in the middle. openmw_windows.skin.xml builds MW_Window out of
   menu_thick_border_* this way (TB_T/TB_L/... and the four corners), openmw_box.skin.xml builds MW_Box out of
   menu_thin_border_*, openmw_button.skin.xml the button out of menu_button_frame_*, and the head block of the
   title (HB_ALL) adds menu_head_block_middle as the fill.

   A leaf widget so it can be the background of an SOverlay slot and stretch with the element it frames.

   It names its pieces and asks the theme for them in every paint: a widget that kept a raw FSlateBrush*
   from the theme would keep a pointer that is null while the render thread has not taken the texture, and
   dangling when the theme goes away. The theme is held by shared pointer, so the brushes it hands out stay
   alive as long as any widget draws with them. */
/* The arithmetic of the elements, kept out of the widgets so a test can check it.

   MwVisibleRows: how many rows of RowHeight fit in ClientHeight. SMwList works this out in every paint, so a
   list built before its first paint is not stuck with one row (the defect of portion 2: the demo list showed
   "Seyda Neen, cell 03" alone and the F2 list looked empty).
   MwThumbRect: the thumb of the scrollbar, as long as the part of the list that is visible.
   MwBarFillWidth: the fill of SMwBar inside the box, the track less the inset of MW_Box. */
int32 MwVisibleRows(float ClientHeight, float RowHeight);
struct FMwThumbRect { float Y = 0.0f; float Height = 0.0f; };
FMwThumbRect MwThumbRect(float TrackHeight, int32 Visible, int32 Total, int32 FirstVisible);
float MwBarFillWidth(float WidgetWidth, float Inset, float Fraction);

class SMwPieceFrame : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SMwPieceFrame)
		: _Tint(FLinearColor::White)
	{}
		SLATE_ARGUMENT(TSharedPtr<const FMwUiTheme>, Theme)
		SLATE_ARGUMENT(FString, TopLeft)
		SLATE_ARGUMENT(FString, TopRight)
		SLATE_ARGUMENT(FString, BottomLeft)
		SLATE_ARGUMENT(FString, BottomRight)
		// The edges: their thickness is the size of the corner of the same skin (4 px for the thick border,
		// 2 px for the thin one and the head block).
		SLATE_ARGUMENT(FString, Left)
		SLATE_ARGUMENT(FString, Top)
		SLATE_ARGUMENT(FString, Right)
		SLATE_ARGUMENT(FString, Bottom)
		// The middle, stretched to what is left between the edges.
		SLATE_ARGUMENT(FString, Fill)
		// Multiplied into the tint of every piece (the states of a button).
		SLATE_ARGUMENT(FLinearColor, Tint)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	void SetTint(const FLinearColor& InTint);

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;

	// The size the pieces ask for: the corners plus one edge thickness on each side.
	FVector2D MinimumSize() const;

private:
	// The brush of one piece by name: null when the theme has none or its texture has no render resource.
	const FSlateBrush* PieceBrush(int32 Index) const;

	TSharedPtr<const FMwUiTheme> Theme;
	// 0..3 the corners, 4..7 left/top/right/bottom, 8 the fill.
	FString Pieces_[9];
	FLinearColor Tint = FLinearColor::White;
	// A piece is still waiting for its texture: ask for a repaint and a relayout when it arrives.
	mutable bool bWaitingForTexture = false;
};

/* A button of the game (openmw_button.skin.xml MW_Button): the menu_button_frame_* pieces around the label, the
   three states of the skin - normal, highlighted, pushed - carried by the colour of the ink
   (fontcolour=normal / normal_over / normal_pressed) and a darker frame when pushed. */
class SMwButton : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SMwButton)
		: _Height(24.0f)
		, _MinWidth(48.0f)
		, _TextScale(1)
	{}
		SLATE_ARGUMENT(FText, Text)
		SLATE_ARGUMENT(TSharedPtr<const FMwUiTheme>, Theme)
		SLATE_ARGUMENT(float, Height)
		SLATE_ARGUMENT(float, MinWidth)
		SLATE_ARGUMENT(int32, TextScale)
		SLATE_EVENT(FSimpleDelegate, OnClicked)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SetEnabled(bool bInEnabled);
	bool IsEnabled() const { return bEnabled; }
	void SetText(const FText& InText);
	/* The "selected" state of the skin (MyGUI::Button::setStateSelected, which is how OpenMW marks the filter tab
	 that is on): the ink of fontcolour=active and the frame of the pushed state. */
	void SetSelected(bool bInSelected);
	bool IsSelected() const { return bSelected; }

	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual void OnMouseLeave(const FPointerEvent& Event) override;
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	// The size of MW_Button: at least 136x24 in the skin, here the label plus the frame, never smaller than
	// the height and the width the caller asked for.
	virtual FVector2D ComputeDesiredSize(float) const override;

private:
	void RepaintState();

	TSharedPtr<const FMwUiTheme> Theme;
	TSharedPtr<class SMwText> Label;
	TSharedPtr<class SMwPieceFrame> Frame;
	FSimpleDelegate OnClicked;
	float MinWidth = 48.0f;
	float MinHeight = 24.0f;
	bool bEnabled = true;
	bool bHovered = false;
	bool bPressed = false;
	bool bSelected = false;
};

/* A bar of the game (openmw_hud_energybar.skin.xml): the thin box, the track of menu_bar_gray and the fill of
   menu_bar_red/green/blue stretched to a fraction. */
class SMwBar : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SMwBar)
		: _Fraction(1.0f)
		, _TrackHeight(8.0f)
	{}
		SLATE_ARGUMENT(TSharedPtr<const FMwUiTheme>, Theme)
		SLATE_ARGUMENT(FLinearColor, FillColor)
		SLATE_ARGUMENT(float, Fraction)
		SLATE_ARGUMENT(float, TrackHeight)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	void SetFraction(float InFraction);
	float GetFraction() const { return Fraction; }

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;

private:
	TSharedPtr<const FMwUiTheme> Theme;
	FLinearColor FillColor = FLinearColor::White;
	float Fraction = 1.0f;
	float TrackHeight = 8.0f;
	// The geometry of the bar is logged once per bar, not once per process: the loading screen and a window
	// bar exist in the same run and the frame of one of them had to be explained.
	mutable bool bLoggedGeometry = false;
};

/* The tooltip of the game: the thin box of openmw_box.skin.xml over a dark ground, the text of the game's font
   inside (the shape MW_Tooltip takes in OpenMW's layouts). */
class SMwTooltip : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SMwTooltip)
		: _Padding(6.0f)
		, _MaxWidth(0.0f)
	{}
		SLATE_ARGUMENT(FText, Text)
		SLATE_ARGUMENT(TSharedPtr<const FMwUiTheme>, Theme)
		SLATE_ARGUMENT(float, Padding)
		SLATE_ARGUMENT(float, MaxWidth)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	void SetText(const FText& InText);

private:
	TSharedPtr<SMwText> Label;
	float Padding = 6.0f;
};

/* The software cursor of the interface: tx_cursor (the "arrow" pointer of openmw_pointer.xml) at the pointer of
   Slate, drawn over the whole UI while a window is open. The hardware cursor is off then, so the game shows the
   pointer the original game drew. */
class SMwCursor : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SMwCursor) {}
		SLATE_ARGUMENT(TSharedPtr<const FMwUiTheme>, Theme)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override;
	// The cursor follows the pointer, it asks for no room of its own.
	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override { return FVector2D::ZeroVector; }

private:
	TSharedPtr<const FMwUiTheme> Theme;
};

/* A list with the scrollbar of the game (openmw_list.skin.xml MW_List and MW_VScroll): the thin box around it,
   the rows of the bitmap font drawn in the paint itself (MW_ListLine: the ink of the selected line is
   fontcolour=active), and on the right the bar of menu_scroll_vertbar_* with the thumb of
   menu_scroll_scroller_top/middle/bottom and the 20x20 arrows of menu_scroll_up / menu_scroll_down. */
class SMwList : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SMwList)
		: _TextScale(1)
	{}
		SLATE_ARGUMENT(TSharedPtr<const FMwUiTheme>, Theme)
		SLATE_ARGUMENT(int32, TextScale)
		SLATE_ARGUMENT(TArray<TSharedPtr<FString>>, Items)
		// Enter or a double click on a row.
		SLATE_EVENT(FSimpleDelegate, OnActivate)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SetItems(const TArray<TSharedPtr<FString>>& InItems);
	int32 NumItems() const { return Items.Num(); }
	void SetSelection(int32 Index);
	int32 GetSelection() const { return Selection; }
	void ScrollIntoView(int32 Index);
	/* The centre of one row in the screen pixels of its Slate window: the point a real click goes to
	   (mw.ring_quest_test, runtime step 24 portion 4). False when the row is not on screen. */
	bool RowCenter(int32 Index, FVector2D& OutCenter) const;
	// What the frame of a dev command logs.
	int32 FirstVisible() const { return FirstVisibleRow; }
	int32 VisibleRows() const;
	float RowHeight() const { return RowHeightPx; }

	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply OnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& Event) override;

protected:
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override;

private:
	// The box of the list: the client area and the scrollbar column inside it.
	FVector2D ListSize(const FGeometry& AllottedGeometry) const;
	// The part of the scrollbar column a point is in: -1 the list, 0 the up arrow, 1 the track, 2 the down arrow.
	int32 HitScrollbar(const FVector2D& Local, FVector2D ListSizeOut) const;

	TSharedPtr<const FMwUiTheme> Theme;
	TArray<TSharedPtr<FString>> Items;
	FSimpleDelegate OnActivate;
	int32 Selection = INDEX_NONE;
	// The paint clamps it to what fits the height it has this frame.
	mutable int32 FirstVisibleRow = 0;
	int32 TextScale = 1;
	float RowHeightPx = 18.0f;
	// The height of the client area of the last paint: how many rows fit (the handlers need it too).
	mutable float ClientHeight = 0.0f;
	// The scrollbar: dragging the thumb keeps the point it was grabbed at, in rows.
	bool bDraggingThumb = false;
	float DragRowOffset = 0.0f;
};
