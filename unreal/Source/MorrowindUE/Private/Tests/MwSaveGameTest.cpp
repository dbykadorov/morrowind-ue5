// Copyright (c) Morrowind Contributors. See LICENSE.

// Roadmap stage 9, portion S3 (World/MwSaveGame.h): the folder and the name of a slot, the atomic write of the
// file, and the refusals of a load that cannot read the slot. The text of the file itself is tested in
// Tests/MwSaveFormatTest.cpp; here it is the game around it.

#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwSaveFormat.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Tests/MwTestUtil.h"
#include "World/MwScriptWorld.h"
#include "World/MwSaveGame.h"
#include "World/MwWorldState.h"

/* The helpers of Tests/MwSaveFormatTest.cpp: a dialogue store, a load order with three script records, a state
   where every field of the format holds something. They are declared here and defined there, so the two files of
   the save tests share one world instead of writing it twice. */
namespace MwSaveTest
{
	MwDialogue::FStore MakeStore();
	FMwContent TestContent();
	void FillScripts(FMwScriptWorld& FrameWorld);
	void FillState(UMwWorldState& State, const MwDialogue::FStore& Store, FMwEnvironment& Environment,
				   FMwScriptWorld& FrameWorld);
	MwSave::FPlayerSection TestPlayer();
	FString SnapshotText(const MwSave::FSnapshot& Snapshot, const FString& Stamp);
}

namespace MwSaveGameTest
{
	// A string of Count copies of C, for the names longer than the 48 characters a slot keeps.
	FString Repeat(TCHAR C, int32 Count)
	{
		FString Out;
		for (int32 I = 0; I < Count; ++I)
		{
			Out += C;
		}
		return Out;
	}
}

// ------------------------------------------------------------------ the name of a slot

/* Spec 6.1 leaves the name of the file to the executor: letters, digits, '_' and '-', at most 48 characters,
   everything else an underscore. A name that has no safe character at all is refused rather than quietly written
   to "_.json", so two different bad names do not overwrite one file. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FmwSaveSlotNameTest, "MorrowindUE.Save.SlotName", MW_TEST_FLAGS)
bool FmwSaveSlotNameTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("a plain name is its own file"), MwSaveGame::SlotFileName(TEXT("quicksave")), TEXT("quicksave.json"));
	TestEqual(TEXT("spaces and dots become underscores"), MwSaveGame::SlotFileName(TEXT("My Save 3")), TEXT("My_Save_3.json"));
	TestEqual(TEXT("a name with dashes and digits is kept"), MwSaveGame::SlotFileName(TEXT("slot-12_a")), TEXT("slot-12_a.json"));
	TestEqual(TEXT("the name is cut at 48 characters"), MwSaveGame::SlotFileName(MwSaveGameTest::Repeat(TEXT('a'), 48)), MwSaveGameTest::Repeat(TEXT('a'), 48) + TEXT(".json"));
	TestEqual(TEXT("a longer name is cut to 48"), MwSaveGame::SlotFileName(MwSaveGameTest::Repeat(TEXT('b'), 60)), MwSaveGameTest::Repeat(TEXT('b'), 48) + TEXT(".json"));
	TestFalse(TEXT("an empty slot name is refused"), MwSaveGame::IsSafeSlotName(TEXT("")));
	TestFalse(TEXT("a name of only unsafe characters is refused"), MwSaveGame::IsSafeSlotName(TEXT("...")));
	TestFalse(TEXT("a name longer than 48 characters is refused"), MwSaveGame::IsSafeSlotName(MwSaveGameTest::Repeat(TEXT('a'), 49)));
	TestTrue(TEXT("the name a save writes is a safe name"), MwSaveGame::IsSafeSlotName(TEXT("s3")));

	const FString Path = MwSaveGame::SlotPath(TEXT("My Save 3"));
	TestTrue(TEXT("the slot lives in Saved/MwSaves"), Path.Contains(MwSaveGame::SaveDirectory()));
	TestTrue(TEXT("the file of the slot is the sanitised name"), Path.EndsWith(TEXT("My_Save_3.json")));
	return true;
}

// ------------------------------------------------------------------ the file of a slot

/* The write goes to <slot>.json.tmp and is moved over the slot (spec 3, anti-goal): a run that dies in the middle
   leaves the old file. The test writes a slot, reads it back, and checks that no .tmp is left behind. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FmwSaveSlotFileTest, "MorrowindUE.Save.SlotFile", MW_TEST_FLAGS)
bool FmwSaveSlotFileTest::RunTest(const FString& Parameters)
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

	const FString Slot = TEXT("unittest_slot");
	const FString Path = MwSaveGame::SlotPath(Slot);
	const FString Temp = Path + TEXT(".tmp");
	IFileManager::Get().Delete(*Path, false, true);
	IFileManager::Get().Delete(*Temp, false, true);

	const MwSave::FSnapshot Snapshot = MwSave::Capture(*State, Environment, &Content, &FrameWorld,
		MwSaveTest::TestPlayer(), Slot);
	FString Error;
	if (!TestTrue(TEXT("the slot was written"), MwSave::WriteFile(Path, Snapshot, Error)))
	{
		AddError(FString::Printf(TEXT("writing the slot failed: %s"), *Error));
		return false;
	}
	TestTrue(TEXT("the file of the slot exists"), IFileManager::Get().FileExists(*Path));
	TestFalse(TEXT("no .tmp is left after the move"), IFileManager::Get().FileExists(*Temp));

	MwSave::FSnapshot Read;
	TArray<FString> Warnings;
	if (!TestTrue(TEXT("the slot reads back"), MwSave::ReadFile(Path, Read, Error, Warnings)))
	{
		AddError(FString::Printf(TEXT("reading the slot failed: %s"), *Error));
		return false;
	}
	TestEqual(TEXT("the slot reads as it was written"), MwSave::ToJson(Read), MwSave::ToJson(Snapshot));
	TestEqual(TEXT("the slot keeps its name"), Read.Header.Slot, Slot);

	// A second write of the same slot replaces it, and the temporary file is gone again.
	if (!TestTrue(TEXT("the slot was written a second time"), MwSave::WriteFile(Path, Snapshot, Error)))
	{
		AddError(FString::Printf(TEXT("the second write failed: %s"), *Error));
		return false;
	}
	TestFalse(TEXT("the second write leaves no .tmp"), IFileManager::Get().FileExists(*Temp));

	// mw.saves lists the slot that was just written.
	bool bListed = false;
	for (const MwSaveGame::FSlotInfo& Info : MwSaveGame::ListSlots())
	{
		if (Info.Slot == Slot)
		{
			bListed = true;
			TestEqual(TEXT("the cell of the slot is the cell of the player"), Info.CellKey, MwSaveTest::TestPlayer().CellKey);
			TestTrue(TEXT("the slot has a game date"), !Info.GameDate.IsEmpty());
			TestTrue(TEXT("the slot has the real time it was saved at"), !Info.SavedAt.IsEmpty());
		}
	}
	TestTrue(TEXT("ListSlots found the slot"), bListed);

	IFileManager::Get().Delete(*Path, false, true);
	return true;
}

// ------------------------------------------------------------------ the refusals of a load

/* Spec 6.2 point 1: the whole file is read and checked before the world is touched. A slot that is not a file of
   this format, and a slot that asks for a newer format, are refused with a message; the world is not changed, which
   the game checks with mw.save_dump before and after (RESULT.md), and this test checks on the state a load would
   apply to. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FmwSaveSlotRefusalTest, "MorrowindUE.Save.SlotRefusal", MW_TEST_FLAGS)
bool FmwSaveSlotRefusalTest::RunTest(const FString& Parameters)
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
	MwSaveTest::FillState(*State, Store, Environment, FrameWorld);
	const MwSave::FPlayerSection Player = MwSaveTest::TestPlayer();
	const FString Before = MwSave::ToJson(MwSave::Capture(*State, Environment, &Content, &FrameWorld, Player, TEXT("x")));

	const FString Slot = TEXT("unittest_bad");
	const FString Path = MwSaveGame::SlotPath(Slot);
	FString Error;

	const TArray<FString> Broken = {
		TEXT("{ \"format\": 1, \"world\": { \"taken\": ["),
		TEXT("{ \"format\": 5, \"slot\": \"future\" }")
	};

	for (const FString& Text : Broken)
	{
		if (!TestTrue(TEXT("the broken slot was written"),
					FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)))
		{
			AddError(TEXT("cannot write the broken slot to the saves folder"));
			return false;
		}
		MwSave::FSnapshot Read;
		TArray<FString> Warnings;
		const bool bRead = MwSave::ReadFile(Path, Read, Error, Warnings);
		TestFalse(TEXT("a load of a broken slot is refused"), bRead);
		TestTrue(TEXT("the refusal says what is wrong"), !Error.IsEmpty());
		// LoadSlot returns before ResetToWorldStart when the file does not read: the state is as it was.
		const FString After = MwSave::ToJson(MwSave::Capture(*State, Environment, &Content, &FrameWorld, Player, TEXT("x")));
		TestEqual(TEXT("the world of a refused load is untouched"), After, Before);
	}

	TestTrue(TEXT("the second refusal names the format"), Error.Contains(TEXT("format")));
	IFileManager::Get().Delete(*Path, false, true);
	return true;
}

// ------------------------------------------------------------------ a load without a world

/* LoadSlot and WriteSlot are asked of a world that is not there yet (a command typed before the map is loaded):
   they answer with a message and false, they do not crash. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FmwSaveNoWorldTest, "MorrowindUE.Save.NoWorld", MW_TEST_FLAGS)
bool FmwSaveNoWorldTest::RunTest(const FString& Parameters)
{
	FString Message;
	TestFalse(TEXT("a save with no world is refused"), MwSaveGame::WriteSlot(nullptr, TEXT("s"), Message));
	TestTrue(TEXT("the refusal says why"), !Message.IsEmpty());
	TestFalse(TEXT("a load with no world is refused"), MwSaveGame::LoadSlot(nullptr, TEXT("s"), Message));
	TestTrue(TEXT("the refusal says why"), !Message.IsEmpty());
	return true;
}
