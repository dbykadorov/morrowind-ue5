// Copyright (c) Morrowind Contributors. See LICENSE.

// Roadmap stage 9, portion S5 (docs/design/2026-11-17-runtime-step39-save-design.md 6.2 point 2, 6.3, 6.4): the
// two dialogs the main menu opens - the one that writes a slot and the one that reads one back - and the window
// that asks what to do with a slot made with a different list of content files. They are built on the elements of
// runtime step 21 (UI/MwUiWidgets.h: SMwList, SMwButton, SMwPieceFrame) and the slots come from
// World/MwSaveGame.h (ListSlots, WriteSlot, LoadSlot, SlotPath).

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SWidget.h"
#include "World/MwSaveGame.h"

class UWorld;
class SMwWindow;
class SMwList;
class SEditableTextBox;
class FMwUiTheme;

/* The save dialog and the load dialog of spec 6.4, one class with two modes: the list of the slots of
   Saved/MwSaves (newest first), the field of the name (save only), and the buttons Save / Delete / Cancel or
   Load / Delete / Cancel. The dialog holds its own widgets so mw.ui_shot and a test can read the list back. */
class FMwUiSaveLoadDialog
{
public:
	enum class EMode : uint8 { Save, Load };

	FMwUiSaveLoadDialog(UWorld* InWorld, EMode InMode);

	// The slots of the folder, newest first, as the list shows them.
	void RefreshSlots();
	int32 NumSlots() const { return Slots.Num(); }
	// One row of the list: the name, then for the load dialog the cell, the game date and the real time.
	static FString RowText(const MwSaveGame::FSlotInfo& Info, EMode Mode);
	/* The cell of a slot as the load list writes it: the name of the cell when the content files give one and it
	 is not the key of the cell, the key otherwise. RowText keeps both for the log and the tests of S5.
	 The rows the player sees are DisplayRow, cut to the width of the list by RefreshSlots. */
	static FString CellLabel(const MwSaveGame::FSlotInfo& Info);
	static FString DisplayRow(const MwSaveGame::FSlotInfo& Info, EMode Mode);
	// The content of the window: the list, the field of the name, the three buttons.
	TSharedRef<SWidget> BuildContent();

	// What the buttons do.
	void OnSave();
	void OnLoad();
	void OnDelete();
	void OnCancel();

	/* The name the player is working with: the text of the field. Choosing a row of the list puts the name of that
	 slot into the field (spec 6.4: "selecting a slot overwrites it after confirmation"). */
	FString SlotName() const;
	void SetSlotName(const FString& Name);

	// The row the player picked, -1 when none.
	int32 SelectedRow() const { return Selected; }

	TSharedPtr<SMwWindow> Window;
	TSharedPtr<SMwList> List;
	TSharedPtr<SEditableTextBox> NameField;
	TArray<MwSaveGame::FSlotInfo> Slots;
	TArray<TSharedPtr<FString>> Rows;
	/* The width of the text area of the list of this window, set by the opener before the content is built. 0
	 means the width is not known yet and the rows are kept whole. */
	float ListAreaWidth = 0.0f;

private:
	void AskDelete();

	UWorld* World;
	EMode Mode;
	TSharedPtr<const FMwUiTheme> Theme;
	int32 Selected = INDEX_NONE;
	// The slot the player picked: the text of the field of the save dialog, the row of the list in the load one.
	FString ChosenSlot;
};

namespace MwSaveLoad
{
	/* The save dialog. Spec 6.3 says when the game will not save: the window does not open at all and the reason
	 goes to the screen. */
	bool OpenSaveWindow(UWorld* World);
	// The load dialog: the same list with the cell, the game date and the real time of each slot.
	bool OpenLoadWindow(UWorld* World);
	/* Spec 6.2 point 2: a slot whose list of content files is not the one this game loaded. The window asks
	 "Load anyway" or "Cancel"; Cancel leaves the world exactly as it was, because nothing of it was
	 touched by the check. */
	TSharedPtr<SMwWindow> OpenPluginWarning(UWorld* World, const FString& Slot);
	// The dialog of the window that is open now, null when neither is.
	FMwUiSaveLoadDialog* Current();
	// The window of that dialog, for mw.ui_shot window=save|load.
	TSharedPtr<SMwWindow> CurrentWindow();
}
