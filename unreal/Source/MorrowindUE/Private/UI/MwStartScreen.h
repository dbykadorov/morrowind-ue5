// Copyright (c) Morrowind Contributors. See LICENSE.

// Roadmap stage 10, runtime step 40 (docs/design/2026-11-20-runtime-step40-first-scene-design.md 4 and 5): the
// start screen the game shows when a player launches it - a Splash/ picture of the game over the whole screen and
// four buttons on it, Continue, New Game, Load, Exit, with the title music of Music/Special behind them. The
// buttons are the same widget as the main menu of step 39 (UI/MwMainMenu.h), so the two menus share their size and
// their look; the load and save dialogs opened from the screen are the dialogs of step 39 (UI/MwSaveLoadWindow.h).

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "World/MwSaveGame.h"

class UWorld;
class UTexture2D;
class FMwUiTheme;
class FMwDataFiles;

namespace MwStart
{
	/* One button of the start screen. `Name` is what mw.start_menu press=<name> and a test use, `Caption` the text
	   of a button Data Files has no texture for, `Texture` the name MwUiTheme loads from Data Files. */
	struct FStartButtonDef
	{
		FString Name;
		FString Caption;
		FString Texture;
	};

	// The four buttons of spec 4, top to bottom.
	const TArray<FStartButtonDef>& Buttons();

	/* Spec 5: the screen is shown when the launch carries no start cell, no console commands and no -MWNoMenu;
	   -MWMenu shows it whatever the rest of the command line says. A quest run, a test and a scripted run all come
	   with -ExecCmds, so automation still starts in the world. */
	bool ShouldShowMenu(const TCHAR* CommandLine);

	/* The slot Continue loads: the first of ListSlots, which is the newest by the real clock of the save
	   (World/MwSaveGame.cpp ListSlots), quicksave included. Empty when there is no slot at all - then the button is
	   not built at all (spec 4: no slots, no button). */
	FString ContinueSlot(const TArray<MwSaveGame::FSlotInfo>& Slots);
	FString ContinueSlot();

	// The title music of Data Files, as FMwDataFiles::Read takes it; empty when Data Files has none.
	FString TitleMusicFile(const FMwDataFiles& Files);

	/* What a button does: Continue loads the newest slot, New Game starts the world at the cell character creation
	   leaves, Load opens the load dialog of step 39 over the screen, Exit closes the game without asking.
	   mw.start_menu press=<name> uses it, so the acceptance walks the screen without a pointer. */
	bool Press(UWorld* World, const FString& Name);

	// The screen goes away and the title music with it: the path every button that leaves the screen takes.
	void CloseScreen(UWorld* World);

	/* The load of a slot that starts while the start screen is still up. The screen goes away before the world of the
	   slot is put on, and comes back when the load fails, so the player is left where they were with the reason on
	   the screen. The Continue button, the Load button of the load dialog and the Load anyway of the plugin warning
	   all reach the load through this one function: the flag of the screen is closed in one place (runtime step 40,
	   Review Focus 1 and 2). Returns false when the slot did not load, Message carries why. */
	bool LoadSlotWithScreen(UWorld* World, const MwSaveGame::FSlotCheck& Check, FString& Message);
}

/* The screen itself (spec 4): the Splash/ picture covering the viewport, the buttons stacked in the middle of it,
   no window frame around them. It is a layer of the interface, not a window: the stack of windows stays empty, so
   Esc does not take the screen away (spec 4: Esc does nothing here) and the dialogs opened from it sit on top of it
   as ordinary windows. */
class SMwStartScreen : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SMwStartScreen) {}
		SLATE_ARGUMENT(TSharedPtr<const FMwUiTheme>, Theme)
		SLATE_ARGUMENT(UTexture2D*, Splash)
		SLATE_ARGUMENT(FString, SplashName)
		SLATE_ARGUMENT(UWorld*, World)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	// The buttons the screen built: Continue is missing when there is no save to continue.
	int32 ButtonCount() const { return BuiltButtons; }
	// The picture drawn behind the buttons, for the log and for the frame of the acceptance.
	const FString& SplashName() const { return Splash; }

private:
	TSharedPtr<const FMwUiTheme> Theme;
	FString Splash;
	int32 BuiltButtons = 0;
};
