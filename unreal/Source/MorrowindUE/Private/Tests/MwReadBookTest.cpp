/* Runtime step 42: the player reads a book in the world state (Data/MwGrowth.h and
   World/MwWorldState.h). The player is the default character of config/player.json (Dark Elf, male,
   Battlemage, Fay, level 1); a book with a skill raises it once, by one, and is kept by its lower-case
   id; a book without a skill is not read, and the clear empties the books read. The three ESMs are
   read the way Tests/MwStatsStateTest.cpp reads them. */

#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Engine/GameInstance.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "World/MwWorldState.h"
#include "Tests/MwTestUtil.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwReadBookTest, "MorrowindUE.World.ReadBook", MW_TEST_FLAGS)

static FString C3aEsmPath(const FString& Name)
{
	// the same way MwStatsStateTest finds the three ESMs
	const FString Repo = FPaths::Combine(FPaths::ProjectDir(), TEXT(".."));
	const FString Direct = FPaths::Combine(Repo, TEXT("runtime"), TEXT("mw"), Name);
	if (FPaths::FileExists(Direct))
	{
		return Direct;
	}
	FString Text;
	TSharedPtr<FJsonObject> Json;
	if (FFileHelper::LoadFileToString(Text, *FPaths::Combine(Repo, TEXT("config"), TEXT("paths.json")))
		&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) && Json.IsValid())
	{
		const FString Other = FPaths::Combine(Json->GetStringField(TEXT("morrowind_data_path")), Name);
		if (FPaths::FileExists(Other))
		{
			return Other;
		}
	}
	return FString();
}

bool FMwReadBookTest::RunTest(const FString&)
{
	const FString Morrowind = C3aEsmPath(TEXT("Morrowind.esm"));
	const FString Tribunal = C3aEsmPath(TEXT("Tribunal.esm"));
	const FString Bloodmoon = C3aEsmPath(TEXT("Bloodmoon.esm"));
	if (Morrowind.IsEmpty() || Tribunal.IsEmpty() || Bloodmoon.IsEmpty())
	{
		AddWarning(TEXT("Morrowind.esm, Tribunal.esm or Bloodmoon.esm is missing: the read book is not checked"));
		return true;
	}
	FMwContent Content;
	FString Error;
	if (!TestTrue(TEXT("the three ESM read"), MwLoadContent({ Morrowind, Tribunal, Bloodmoon }, Content, Error)))
	{
		return false;
	}

	UGameInstance* Instance = NewObject<UGameInstance>(GetTransientPackage());
	UMwWorldState* State = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	TestNotNull(TEXT("the state"), State);
	if (State == nullptr)
	{
		return false;
	}

	// the player of the default character (Dark Elf, male, Battlemage, Fay), built from the first ask
	const int32 Before = State->PlayerStats(&Content).Skills[20].Base;
	int32 Skill = -1;
	bool bReady = false;
	TestTrue(TEXT("the book is read and the skill is raised"),
		State->ReadBook(Content, TEXT("bookskill_acrobatics1"), Skill, bReady));
	TestEqual(TEXT("the skill that went up"), Skill, 20);
	TestEqual(TEXT("the base went up"), State->PlayerStats(&Content).Skills[20].Base, Before + 1);
	TestTrue(TEXT("the book is in the read set"), State->PlayerReadBooks().Contains(TEXT("bookskill_acrobatics1")));

	// the same call again: false, the base is unchanged
	TestFalse(TEXT("the book is not read twice"),
		State->ReadBook(Content, TEXT("bookskill_acrobatics1"), Skill, bReady));
	TestEqual(TEXT("the base is unchanged"), State->PlayerStats(&Content).Skills[20].Base, Before + 1);

	// the same book in upper case: the lower-case id is the same book
	TestFalse(TEXT("the upper-case book is the same book"),
		State->ReadBook(Content, TEXT("BOOKSKILL_ACROBATICS1"), Skill, bReady));

	// a book that has no skill: false, no skill went up
	TestFalse(TEXT("the book with no skill is not read"),
		State->ReadBook(Content, TEXT("bk_6thhouseravings"), Skill, bReady));
	TestEqual(TEXT("no skill went up"), Skill, -1);

	// the clear empties the books read
	State->Clear();
	TestEqual(TEXT("the read books after the clear"), State->PlayerReadBooks().Num(), 0);

	return true;
}
