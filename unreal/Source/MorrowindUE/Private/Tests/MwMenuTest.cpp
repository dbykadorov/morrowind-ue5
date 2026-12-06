// Copyright (c) Morrowind Contributors. See LICENSE.
//
// Roadmap stage 9, portion S5 (UI/MwMainMenu.h, UI/MwSaveLoadWindow.h, World/MwSaveGame.h): the layout of the
// main menu, the check of a slot before it is applied, the deletion of a slot, the pause of the world while the
// menu is open, and the text of a row of the load list. The windows themselves need a viewport, so what a test
// can reach is the data behind them: the five buttons, the answer of the check, the file the delete removes and
// the hour the clock of the game holds when TickEnvironment is called with the pause flag set.

#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwSaveFormat.h"
#include "Game/MwGameInstance.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "World/MwScriptWorld.h"
#include "Tests/MwTestUtil.h"
#include "UI/MwMainMenu.h"
#include "UI/MwSaveLoadWindow.h"
#include "World/MwSaveGame.h"
#include "World/MwWorldState.h"

/* The helpers of Tests/MwSaveFormatTest.cpp: a load order, a dialogue store and a state where every field the
   format writes holds something. They are declared here and defined there, so the save tests share one world. */
namespace MwSaveTest
{
	MwDialogue::FStore MakeStore();
	FMwContent TestContent();
	void FillScripts(class FMwScriptWorld& FrameWorld);
	void FillState(UMwWorldState& State, const MwDialogue::FStore& Store, FMwEnvironment& Environment,
				   class FMwScriptWorld& FrameWorld);
	MwSave::FPlayerSection TestPlayer();
	FString SnapshotText(const MwSave::FSnapshot& Snapshot, const FString& Stamp);
}

// ------------------------------------------------------------------ the buttons of the menu

/* Spec 6.4 lists the five buttons in this order, and the textures are the files of Morrowind.bsa that OpenMW's
   main menu names. A button with no texture of the game falls back to the text button of step 21, so the caption
   has to be there for every one of them. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FmwMenuButtonsTest, "MorrowindUE.Menu.Buttons", MW_TEST_FLAGS)
bool FmwMenuButtonsTest::RunTest(const FString& Parameters)
{
	const TArray<MwMenu::FButtonDef>& Buttons = MwMenu::Buttons();
	TestEqual(TEXT("the menu has five buttons"), Buttons.Num(), 5);
	const FString ExpectedNames[] = { TEXT("return"), TEXT("newgame"), TEXT("save"), TEXT("load"), TEXT("exit") };
	const FString ExpectedTextures[] = { TEXT("menu_return"), TEXT("menu_newgame"), TEXT("menu_savegame"),
		TEXT("menu_loadgame"), TEXT("menu_exitgame") };
	for (int32 I = 0; I < Buttons.Num(); ++I)
	{
		TestEqual(FString::Printf(TEXT("button %d is named %s"), I, *ExpectedNames[I]), Buttons[I].Name, ExpectedNames[I]);
		TestEqual(FString::Printf(TEXT("button %d reads the texture %s"), I, *ExpectedTextures[I]),
			Buttons[I].Texture, ExpectedTextures[I]);
		TestFalse(FString::Printf(TEXT("button %d has a caption for the fallback"), I), Buttons[I].Caption.IsEmpty());
	}
	TestNotNull(TEXT("the save button is found by name"), MwMenu::FindButton(TEXT("Save")));
	TestNotNull(TEXT("the names are case-insensitive"), MwMenu::FindButton(TEXT("NEWGAME")));
	TestNull(TEXT("there is no sixth button"), MwMenu::FindButton(TEXT("options")));
	return true;
}

// ------------------------------------------------------------------ the check of a slot

/* Spec 6.2 points 1 and 2, split for the window of S5: reading and comparing a slot touches nothing of the world,
   so the answer of the check can be shown to the player and Cancel leaves the game exactly as it was. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FmwMenuSlotCheckTest, "MorrowindUE.Menu.SlotCheck", MW_TEST_FLAGS)
bool FmwMenuSlotCheckTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GetTransientPackage());
	UMwWorldState* State = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	if (!TestNotNull(TEXT("the world state"), State))
	{
		return false;
	}
	MwDialogue::FStore Store = MwSaveTest::MakeStore();
	FMwContent Content = MwSaveTest::TestContent();
	FMwEnvironment Environment;
	FMwScriptWorld FrameWorld(*State, Content, &Store);
	MwSaveTest::FillScripts(FrameWorld);
	MwSaveTest::FillState(*State, Store, Environment, FrameWorld);

	const FString Slot = TEXT("unittest_menu_slot");
	const FString Fake = TEXT("unittest_menu_slot_fake");
	const FString Path = MwSaveGame::SlotPath(Slot);
	const FString FakePath = MwSaveGame::SlotPath(Fake);
	IFileManager::Get().Delete(*Path, false, true);
	IFileManager::Get().Delete(*FakePath, false, true);

	const MwSave::FSnapshot Snapshot = MwSave::Capture(*State, Environment, &Content, &FrameWorld,
		MwSaveTest::TestPlayer(), Slot);
	FString Error;
	if (!TestTrue(TEXT("the slot was written"), MwSave::WriteFile(Path, Snapshot, Error)))
	{
		AddError(FString::Printf(TEXT("writing the slot failed: %s"), *Error));
		return false;
	}

	// The state of the world before the check, as the format would write it.
	const FString Before = MwSaveTest::SnapshotText(MwSave::Capture(*State, Environment, &Content, &FrameWorld,
		MwSaveTest::TestPlayer(), Slot), TEXT("2026-11-17 08:00:00"));

	const MwSaveGame::FSlotCheck Ok = MwSaveGame::CheckSlotWithContent(Slot, &Content);
	TestEqual(TEXT("a slot of this load order reads"), int32(Ok.Result), int32(MwSaveGame::ESlotCheck::Ok));
	TestEqual(TEXT("no difference is named"), Ok.Differences.Num(), 0);
	TestEqual(TEXT("the slot of the game keeps its name"), Ok.Snapshot.Header.Slot, Slot);

	// The same file with one content file more: the check says so and names the file.
	MwSave::FSnapshot Changed = Snapshot;
	Changed.Header.ContentFiles.Add(TEXT("s5_fake_plugin.esp"));
	if (!TestTrue(TEXT("the fake slot was written"), MwSave::WriteFile(FakePath, Changed, Error)))
	{
		AddError(FString::Printf(TEXT("writing the fake slot failed: %s"), *Error));
		return false;
	}
	const MwSaveGame::FSlotCheck Mismatch = MwSaveGame::CheckSlotWithContent(Fake, &Content);
	TestEqual(TEXT("a slot of another load order is a mismatch"), int32(Mismatch.Result),
		int32(MwSaveGame::ESlotCheck::Mismatch));
	TestEqual(TEXT("one file is named as different"), Mismatch.Differences.Num(), 1);
	TestTrue(TEXT("the difference names the extra file"), Mismatch.Differences[0].Contains(TEXT("s5_fake_plugin.esp")));
	TestTrue(TEXT("the world of the file is still read whole"), Mismatch.Snapshot.World.Taken.Num() > 0);

	// A file that does not read is refused by the check, not by the applying of it.
	const FString Broken = MwSaveGame::SlotPath(TEXT("unittest_menu_broken"));
	IFileManager::Get().Delete(*Broken, false, true);
	FFileHelper::SaveStringToFile(FString(TEXT("{ \"format\": 5, \"slot\": \"x\" }")), *Broken);
	const MwSaveGame::FSlotCheck Refused = MwSaveGame::CheckSlotWithContent(TEXT("unittest_menu_broken"), &Content);
	TestEqual(TEXT("a format this build does not know is unreadable"), int32(Refused.Result),
		int32(MwSaveGame::ESlotCheck::Unreadable));
	TestFalse(TEXT("the refusal says why"), Refused.Error.IsEmpty());

	/* Nothing of the above touched the state: the check only read files. The state reads as it did before it, so
	 the Cancel button of the window has nothing to undo. */
	const FString After = MwSaveTest::SnapshotText(MwSave::Capture(*State, Environment, &Content, &FrameWorld,
		MwSaveTest::TestPlayer(), Slot), TEXT("2026-11-17 08:00:00"));
	TestEqual(TEXT("the check of a slot leaves the world as it was"), Before, After);

	IFileManager::Get().Delete(*Path, false, true);
	IFileManager::Get().Delete(*FakePath, false, true);
	IFileManager::Get().Delete(*Broken, false, true);
	return true;
}

// ------------------------------------------------------------------ deleting a slot

/* Spec 6.4: the save and the load dialogs have a Delete button. The file goes, and so does its row of the list the
   player is looking at. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FmwMenuDeleteSlotTest, "MorrowindUE.Menu.DeleteSlot", MW_TEST_FLAGS)
bool FmwMenuDeleteSlotTest::RunTest(const FString& Parameters)
{
	const FString Slot = TEXT("unittest_menu_delete");
	const FString Path = MwSaveGame::SlotPath(Slot);
	IFileManager::Get().Delete(*Path, false, true);
	IFileManager::Get().MakeDirectory(*MwSaveGame::SaveDirectory(), true);

	UGameInstance* Instance = NewObject<UGameInstance>(GetTransientPackage());
	UMwWorldState* State = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	if (!TestNotNull(TEXT("the world state"), State))
	{
		return false;
	}
	MwDialogue::FStore Store = MwSaveTest::MakeStore();
	FMwContent Content = MwSaveTest::TestContent();
	FMwEnvironment Environment;
	FMwScriptWorld FrameWorld(*State, Content, &Store);
	FString Error;
	if (!TestTrue(TEXT("the slot was written"), MwSave::WriteFile(Path, MwSave::Capture(*State, Environment, &Content,
		&FrameWorld, MwSaveTest::TestPlayer(), Slot), Error)))
	{
		AddError(FString::Printf(TEXT("writing the slot failed: %s"), *Error));
		return false;
	}
	TestTrue(TEXT("the file of the slot exists"), IFileManager::Get().FileExists(*Path));

	bool bListed = false;
	for (const MwSaveGame::FSlotInfo& Info : MwSaveGame::ListSlots())
	{
		if (Info.Slot == Slot)
		{
			bListed = true;
		}
	}
	TestTrue(TEXT("the list of slots shows it"), bListed);

	FString Message;
	TestTrue(TEXT("the slot was deleted"), MwSaveGame::DeleteSlot(Slot, Message));
	TestFalse(TEXT("the file is gone"), IFileManager::Get().FileExists(*Path));

	bool bStillListed = false;
	for (const MwSaveGame::FSlotInfo& Info : MwSaveGame::ListSlots())
	{
		if (Info.Slot == Slot)
		{
			bStillListed = true;
		}
	}
	TestFalse(TEXT("the list has no row for it any more"), bStillListed);
	TestTrue(TEXT("the message names the slot"), Message.Contains(Slot));

	// Deleting a slot that is not there is refused with a reason, not a crash.
	TestFalse(TEXT("a slot that does not exist cannot be deleted"), MwSaveGame::DeleteSlot(Slot, Message));
	TestFalse(TEXT("an unsafe name is refused before the folder is looked at"),
		MwSaveGame::DeleteSlot(TEXT("..."), Message));
	return true;
}

// ------------------------------------------------------------------ the pause of the menu

/* Spec 6.4 and 9 point 7: while the menu is open the clock of the world, the weather and the scripts stand, and
   when it closes they go on from the same value. The flag lives in the game instance next to the pause of a load;
   this test runs the ticker of the clock with the flag set and reads the hour back. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FmwMenuPauseTest, "MorrowindUE.Menu.Pause", MW_TEST_FLAGS)
bool FmwMenuPauseTest::RunTest(const FString& Parameters)
{
	UMwGameInstance* Game = NewObject<UMwGameInstance>(GetTransientPackage());
	if (!TestNotNull(TEXT("the game instance"), Game))
	{
		return false;
	}
	Game->Environment.bReady = true;
	Game->Environment.Time.Hour = 10.0;
	Game->Environment.Time.Day = 16;
	Game->Environment.Time.Month = 1;
	Game->Environment.Time.Year = 2026;
	Game->Environment.Timescale = 30.0;
	Game->Content = MakeShared<FMwContent>(MwSaveTest::TestContent());

	TestFalse(TEXT("the world moves when nothing is paused"), Game->WorldStanding());
	Game->BeginMenuPause();
	TestTrue(TEXT("the menu pause is set"), Game->MenuPaused());
	TestTrue(TEXT("the world stands while the menu is open"), Game->WorldStanding());
	Game->TickEnvironment(1.0);
	TestEqual(TEXT("the hour did not move while the menu was open"), Game->Environment.Time.Hour, 10.0);

	Game->EndMenuPause();
	TestFalse(TEXT("the pause is gone when the menu closes"), Game->WorldStanding());
	Game->TickEnvironment(1.0);
	TestTrue(TEXT("the hour goes on after the menu closed"), Game->Environment.Time.Hour > 10.0);

	// The pause of a load and the pause of the menu are two flags, and either of them holds the world.
	Game->BeginLoadPause(nullptr);
	Game->BeginMenuPause();
	TestTrue(TEXT("both flags hold the world"), Game->WorldStanding());
	Game->EndMenuPause();
	TestTrue(TEXT("the load pause alone still holds it"), Game->WorldStanding());
	return true;
}

// ------------------------------------------------------------------ the rows of the list

/* Spec 6.4: the row of the load list carries the name of the slot, its cell, the game date and the real time of
   the save. The save list needs the name above all, so it keeps the cell and the date and not the real clock. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FmwMenuSlotRowTest, "MorrowindUE.Menu.SlotRow", MW_TEST_FLAGS)
bool FmwMenuSlotRowTest::RunTest(const FString& Parameters)
{
	MwSaveGame::FSlotInfo Info;
	Info.Slot = TEXT("s5a");
	Info.CellKey = TEXT("-5,0");
	Info.CellName = TEXT("Seyda Neen");
	Info.GameDate = TEXT("16/1/2026 10:30");
	Info.SavedAt = TEXT("2026-11-17 08:00:00");
	Info.PlayerName = TEXT("Player");

	const FString LoadRow = FMwUiSaveLoadDialog::RowText(Info, FMwUiSaveLoadDialog::EMode::Load);
	const FString SaveRow = FMwUiSaveLoadDialog::RowText(Info, FMwUiSaveLoadDialog::EMode::Save);
	TestTrue(TEXT("the load row names the slot"), LoadRow.Contains(TEXT("s5a")));
	TestTrue(TEXT("the load row names the cell"), LoadRow.Contains(TEXT("-5,0")));
	TestTrue(TEXT("the load row names the cell"), LoadRow.Contains(TEXT("Seyda Neen")));
	TestTrue(TEXT("the load row names the game date"), LoadRow.Contains(TEXT("16/1/2026")));
	TestTrue(TEXT("the load row names the real time"), LoadRow.Contains(TEXT("2026-11-17 08:00:00")));
	TestTrue(TEXT("the save row names the slot"), SaveRow.Contains(TEXT("s5a")));
	TestFalse(TEXT("the save row does not carry the real clock"), SaveRow.Contains(TEXT("2026-11-17")));
	return true;
}
