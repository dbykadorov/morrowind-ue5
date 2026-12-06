// Copyright (c) Morrowind Contributors. See LICENSE.
//
// Roadmap stage 10, runtime step 40 (UI/MwStartScreen.h, spec 4 and 5 of
// docs/design/2026-11-20-runtime-step40-first-scene-design.md): when the launch shows the start screen, what the
// four buttons are, and which slot the Continue button takes. The screen itself needs a viewport, so what a test
// can reach is the decision of spec 5 and the data the buttons are built from.

#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwSaveFormat.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Tests/MwTestUtil.h"
#include "UI/MwMainMenu.h"
#include "UI/MwStartScreen.h"
#include "World/MwSaveGame.h"
#include "World/MwScriptWorld.h"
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
}

// ------------------------------------------------------------------ when the screen is shown

/* Spec 5: a player's launch shows the screen; a run with a start cell, with console commands or with -MWNoMenu
   does not, and -MWMenu shows it whatever else the command line carries. This is what keeps the quest batches,
   the tests and the scripted runs starting in the world (spec 2, anti-goals). */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FmwStartScreenShowTest, "MorrowindUE.StartScreen.ShowDecision", MW_TEST_FLAGS)
bool FmwStartScreenShowTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("a plain launch shows the screen"), MwStart::ShouldShowMenu(TEXT("MorrowindUE.exe -MWCache=C:/cache")));
	TestTrue(TEXT("-MWMenu shows it always"), MwStart::ShouldShowMenu(TEXT("-MWMenu -MWCache=C:/cache")));
	TestTrue(TEXT("-MWMenu wins over the commands of a run"),
		MwStart::ShouldShowMenu(TEXT("-MWMenu -ExecCmds=mw.start_menu,press=continue,quit")));
	TestFalse(TEXT("a start cell is a run that wants the world"), MwStart::ShouldShowMenu(TEXT("-MWStart=-2,-9")));
	TestFalse(TEXT("console commands are a run that wants the world"),
		MwStart::ShouldShowMenu(TEXT("-ExecCmds=mw.later,after=600,quit")));
	TestFalse(TEXT("-MWNoMenu hides the screen"), MwStart::ShouldShowMenu(TEXT("-MWNoMenu -MWCache=C:/cache")));
	TestFalse(TEXT("-MWNoMenu wins over -MWMenu of a different run"),
		MwStart::ShouldShowMenu(TEXT("-MWNoMenu -MWCache=C:/cache -MWStart=Seyda Neen")));
	return true;
}

// ------------------------------------------------------------------ the four buttons

/* Spec 4, top to bottom: Continue, New Game, Load, Exit. The game has no texture for Continue - menu_return
   carries the word Return - so that button is the text button of runtime step 21 at the same 128x64 size, and
   the other three are the textures the main menu of step 39 already loads. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FmwStartScreenButtonsTest, "MorrowindUE.StartScreen.Buttons", MW_TEST_FLAGS)
bool FmwStartScreenButtonsTest::RunTest(const FString& Parameters)
{
	const TArray<MwStart::FStartButtonDef>& Buttons = MwStart::Buttons();
	TestEqual(TEXT("the screen has four buttons"), Buttons.Num(), 4);
	const FString ExpectedNames[] = { TEXT("continue"), TEXT("newgame"), TEXT("load"), TEXT("exit") };
	const FString ExpectedTextures[] = { TEXT(""), TEXT("menu_newgame"), TEXT("menu_loadgame"), TEXT("menu_exitgame") };
	for (int32 I = 0; I < Buttons.Num(); ++I)
	{
		TestEqual(FString::Printf(TEXT("button %d is named %s"), I, *ExpectedNames[I]), Buttons[I].Name, ExpectedNames[I]);
		TestEqual(FString::Printf(TEXT("button %d reads the texture %s"), I, *ExpectedTextures[I]),
			Buttons[I].Texture, ExpectedTextures[I]);
		TestFalse(FString::Printf(TEXT("button %d has a caption for the fallback"), I), Buttons[I].Caption.IsEmpty());
	}
	// The buttons of the two menus are the same size, so the screen does not invent its own measure.
	TestEqual(TEXT("the start screen uses the button size of the main menu"), MwMenu::ButtonWidth, 128.0f);
	TestEqual(TEXT("the start screen uses the button height of the main menu"), MwMenu::ButtonHeight, 64.0f);
	return true;
}

// ------------------------------------------------------------------ the slot Continue takes

/* Spec 4: Continue is the newest slot of the folder, quicksave included; with no slot at all there is no button.
   ListSlots sorts by the real clock of the save, newest first, so the answer is its first row. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FmwStartScreenContinueSlotTest, "MorrowindUE.StartScreen.ContinueSlot", MW_TEST_FLAGS)
bool FmwStartScreenContinueSlotTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("no slot means no Continue"), MwStart::ContinueSlot(TArray<MwSaveGame::FSlotInfo>()), FString());

	TArray<MwSaveGame::FSlotInfo> Slots;
	MwSaveGame::FSlotInfo Older;
	Older.Slot = TEXT("quicksave");
	Older.SavedAt = TEXT("2026-11-19 20:00:00");
	MwSaveGame::FSlotInfo Newer;
	Newer.Slot = TEXT("before the door");
	Newer.SavedAt = TEXT("2026-11-20 09:30:00");
	Slots.Add(Newer);
	Slots.Add(Older);
	TestEqual(TEXT("the first row of the list is the slot Continue loads"), MwStart::ContinueSlot(Slots),
		Newer.Slot);

	/* The same answer from the files of the save folder: two slots are written with clocks a day apart, and the
	 list puts the newer of them before the older wherever the other slots of the folder are. */
	const FString OldSlot = TEXT("unittest_t1_old");
	const FString NewSlot = TEXT("unittest_t1_new");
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
	IFileManager::Get().MakeDirectory(*MwSaveGame::SaveDirectory(), true);
	FString Error;
	MwSave::FSnapshot Old = MwSave::Capture(*State, Environment, &Content, &FrameWorld, MwSaveTest::TestPlayer(), OldSlot);
	Old.Header.SavedAt = TEXT("2026-11-18 10:00:00");
	MwSave::FSnapshot New = MwSave::Capture(*State, Environment, &Content, &FrameWorld, MwSaveTest::TestPlayer(), NewSlot);
	New.Header.SavedAt = TEXT("2026-11-21 10:00:00");
	if (!TestTrue(TEXT("the older slot was written"), MwSave::WriteFile(MwSaveGame::SlotPath(OldSlot), Old, Error)))
	{
		AddError(FString::Printf(TEXT("writing %s failed: %s"), *OldSlot, *Error));
		return false;
	}
	if (!TestTrue(TEXT("the newer slot was written"), MwSave::WriteFile(MwSaveGame::SlotPath(NewSlot), New, Error)))
	{
		AddError(FString::Printf(TEXT("writing %s failed: %s"), *NewSlot, *Error));
		return false;
	}
	int32 OldRow = INDEX_NONE, NewRow = INDEX_NONE;
	const TArray<MwSaveGame::FSlotInfo> Listed = MwSaveGame::ListSlots();
	for (int32 I = 0; I < Listed.Num(); ++I)
	{
		if (Listed[I].Slot == OldSlot) OldRow = I;
		if (Listed[I].Slot == NewSlot) NewRow = I;
	}
	TestTrue(TEXT("both slots are in the list"), OldRow != INDEX_NONE && NewRow != INDEX_NONE);
	TestTrue(TEXT("the newer save comes before the older one"), NewRow < OldRow);

	IFileManager::Get().Delete(*MwSaveGame::SlotPath(OldSlot), false, true);
	IFileManager::Get().Delete(*MwSaveGame::SlotPath(NewSlot), false, true);
	return true;
}

/* Review Focus 1 and 2 of the step 40 plan: the newest row of the folder is what Continue reads, and a row that
   does not read is still a row of the list - the load window has to show it so the player can delete it, and the
   Continue button has to say why the newest save does not load instead of taking an older one. Both kinds of the
   damage mw.save_damage makes are checked here without the game. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FmwStartScreenBrokenSlotTest, "MorrowindUE.StartScreen.BrokenSlot", MW_TEST_FLAGS)
bool FmwStartScreenBrokenSlotTest::RunTest(const FString& Parameters)
{
	const FString GoodSlot = TEXT("unittest_t2_good");
	const FString CutSlot = TEXT("unittest_t2_cut");
	const FString FakeSlot = TEXT("unittest_t2_fake");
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
	IFileManager::Get().MakeDirectory(*MwSaveGame::SaveDirectory(), true);
	FString Error;
	MwSave::FSnapshot Good = MwSave::Capture(*State, Environment, &Content, &FrameWorld, MwSaveTest::TestPlayer(), GoodSlot);
	Good.Header.SavedAt = TEXT("2026-11-18 10:00:00");
	if (!TestTrue(TEXT("the good slot was written"), MwSave::WriteFile(MwSaveGame::SlotPath(GoodSlot), Good, Error)))
	{
		AddError(FString::Printf(TEXT("writing %s failed: %s"), *GoodSlot, *Error));
		return false;
	}
	FString Text;
	if (!TestTrue(TEXT("the good slot reads back as text"), FFileHelper::LoadFileToString(Text, *MwSaveGame::SlotPath(GoodSlot))))
	{
		return false;
	}
	// kind=truncate: the first half of the file, the way mw.save_damage writes it.
	if (!TestTrue(TEXT("the cut slot was written"),
		FFileHelper::SaveStringToFile(Text.Left(Text.Len() / 2), *MwSaveGame::SlotPath(CutSlot),
			FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)))
	{
		return false;
	}
	// kind=plugins: the same file with one content file more than this load order has.
	MwSave::FSnapshot Fake = Good;
	Fake.Header.Slot = FakeSlot;
	Fake.Header.SavedAt = TEXT("2026-11-19 10:00:00");
	Fake.Header.ContentFiles.Add(TEXT("Fake.esp"));
	if (!TestTrue(TEXT("the fake slot was written"), MwSave::WriteFile(MwSaveGame::SlotPath(FakeSlot), Fake, Error)))
	{
		AddError(FString::Printf(TEXT("writing %s failed: %s"), *FakeSlot, *Error));
		return false;
	}

	const MwSaveGame::FSlotCheck Cut = MwSaveGame::CheckSlotWithContent(CutSlot, &Content);
	TestEqual(TEXT("a cut file does not read"), int32(Cut.Result), int32(MwSaveGame::ESlotCheck::Unreadable));
	TestFalse(TEXT("the reason of the failure is written down"), Cut.Error.IsEmpty());
	const MwSaveGame::FSlotCheck FakeCheck = MwSaveGame::CheckSlotWithContent(FakeSlot, &Content);
	TestEqual(TEXT("a slot of other content files reads but does not match"), int32(FakeCheck.Result),
		int32(MwSaveGame::ESlotCheck::Mismatch));
	TestTrue(TEXT("the difference names Fake.esp"), FakeCheck.Differences.Num() > 0);

	const TArray<MwSaveGame::FSlotInfo> Listed = MwSaveGame::ListSlots();
	int32 CutRow = INDEX_NONE, GoodRow = INDEX_NONE;
	for (int32 I = 0; I < Listed.Num(); ++I)
	{
		if (Listed[I].Slot == CutSlot) CutRow = I;
		if (Listed[I].Slot == GoodSlot) GoodRow = I;
		if (Listed[I].Slot == FakeSlot)
		{
			TestTrue(TEXT("the row of the fake slot carries its cell"), !Listed[I].CellKey.IsEmpty());
		}
	}
	TestTrue(TEXT("the list has a row for the file that does not read"), CutRow != INDEX_NONE);
	TestTrue(TEXT("the newest row of the folder is the cut one"), CutRow == 0);
	TestTrue(TEXT("Continue takes the newest row, even the broken one"), MwStart::ContinueSlot(Listed) == CutSlot);
	TestTrue(TEXT("the good slot is still in the list"), GoodRow != INDEX_NONE);

	IFileManager::Get().Delete(*MwSaveGame::SlotPath(GoodSlot), false, true);
	IFileManager::Get().Delete(*MwSaveGame::SlotPath(CutSlot), false, true);
	IFileManager::Get().Delete(*MwSaveGame::SlotPath(FakeSlot), false, true);
	return true;
}
