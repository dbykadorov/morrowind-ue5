#pragma once

#include "CoreMinimal.h"
#include "Data/MwScene.h"
#include "Widgets/SCompoundWidget.h"

class APlayerController;
class UMwUiSubsystem;
class SMwList;
class SEditableTextBox;

// Interior and island names whose text contains Query (case-insensitive; empty matches all), alphabetical, at most
// MwMaxListedCells. Names are as written in the ESM.
inline constexpr int32 MwMaxListedCells = 500;
TArray<FString> MwFilterCells(const FMwCellIndex& Index, const FString& Query);

// The F2 window: a search box over a list of the scene's cells. Enter or a double click travels to the cell, Esc
// closes. The window itself - the frame, the stack, the input mode, Esc, the drag - is UI/MwUiSubsystem; this is
// the content of it, built from UI/MwUiWidgets (the list with the scrollbar of the game).
class SMwCellList : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SMwCellList) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, APlayerController* InController, const FMwCellIndex& InIndex);

	// Opens the window on the controller's viewport through the ui subsystem; does nothing when one is open.
	static void Open(APlayerController* Controller, const FMwCellIndex& Index);
	// The window of the cell list, when it is open (F2 closes it).
	static TSharedPtr<class SMwWindow> Current;

	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& KeyEvent) override;

private:
	void OnQueryChanged(const FText& Text);
	void GoToSelected();
	void GoTo(const FString& Name);

	APlayerController* Controller = nullptr;
	// A copy: the game mode's scene goes away with its world.
	FMwCellIndex Index;
	TArray<TSharedPtr<FString>> Items;
	TSharedPtr<SEditableTextBox> Search;
	// The style of the search box, kept alive: SEditableTextBox holds the pointer it is given.
	TSharedPtr<FEditableTextBoxStyle> SearchStyle;
	TSharedPtr<SMwList> List;
};
