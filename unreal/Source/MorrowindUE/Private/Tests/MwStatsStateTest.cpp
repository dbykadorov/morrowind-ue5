/* Runtime step 41: the statistics of the player and of an actor in the world state (Data/MwStats.h and
   World/MwWorldState.h). The player is built from the default character of config/player.json (Dark Elf, male,
   Battlemage, Fay, level 1); a SetPlayer rebuilds the stats; the changed statistics of one actor are stored
   by its id in the lower case; the filter's view of the player (FillDialoguePlayer) comes from the same
   stats. The three ESMs are read the way Data/MwStatsTest.cpp reads them. */

#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwDialogue.h"
#include "Data/MwPlayer.h"
#include "Data/MwStats.h"
#include "Engine/GameInstance.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "World/MwWorldState.h"
#include "Tests/MwTestUtil.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwStatsStateTest, "MorrowindUE.World.StatsState", MW_TEST_FLAGS)

static FString T4aEsmPath(const FString& Name)
{
	// the same way MwStatsTest finds the three ESMs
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

static double T4aAbs(double Value)
{
	return Value < 0.0 ? -Value : Value;
}

bool FMwStatsStateTest::RunTest(const FString&)
{
	const FString Morrowind = T4aEsmPath(TEXT("Morrowind.esm"));
	const FString Tribunal = T4aEsmPath(TEXT("Tribunal.esm"));
	const FString Bloodmoon = T4aEsmPath(TEXT("Bloodmoon.esm"));
	if (Morrowind.IsEmpty() || Tribunal.IsEmpty() || Bloodmoon.IsEmpty())
	{
		AddWarning(TEXT("Morrowind.esm, Tribunal.esm or Bloodmoon.esm is missing: the stats state is not checked"));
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
	const FMwActorStats& Player = State->PlayerStats(&Content);
	const int32 ExpectedAttributes[8] = { 50, 50, 30, 40, 50, 40, 30, 40 };
	for (int32 I = 0; I < 8; ++I)
	{
		TestEqual(FString::Printf(TEXT("player attribute %d"), I), Player.Attributes[I].Value(), ExpectedAttributes[I]);
	}
	TestTrue(TEXT("player health"), T4aAbs(Player.Health.Base - 45.0) < 0.01 && T4aAbs(Player.Health.Current - 45.0) < 0.01);
	TestTrue(TEXT("player magicka"), T4aAbs(Player.Magicka.Base - 75.0) < 0.01 && T4aAbs(Player.Magicka.Current - 75.0) < 0.01);
	TestTrue(TEXT("player fatigue"), T4aAbs(Player.Fatigue.Base - 160.0) < 0.01 && T4aAbs(Player.Fatigue.Current - 160.0) < 0.01);

	// the filter's view of the player (before the character below changes)
	MwDialogue::FPlayer FilterPlayer;
	MwStats::FillDialoguePlayer(Player, FilterPlayer);
	TestEqual(TEXT("player skill 10"), FilterPlayer.Skills[10], 45);
	TestEqual(TEXT("player attribute 1"), FilterPlayer.Attributes[1], 50);

	// a new character: the stats build again from it (Strength 30 + Battlemage 10 = 40)
	FMwPlayer WoodElf = FMwPlayer::Default();
	WoodElf.Race = TEXT("Wood Elf");
	State->SetPlayer(WoodElf);
	TestEqual(TEXT("wood elf strength (30 + Battlemage 10)"), State->PlayerStats(&Content).Attributes[0].Value(), 40);

	// a person of the store: the record, then the value the state changed, then the record again after the clear
	FMwActorStats Fargoth;
	TestTrue(TEXT("fargoth builds"), State->ActorStats(Content, TEXT("fargoth"), Fargoth));
	TestEqual(TEXT("fargoth strength"), Fargoth.Attributes[0].Value(), 31);
	Fargoth.Attributes[0].Base = 77;
	Fargoth.Attributes[0].Modifier = 0;
	State->SetActorStats(TEXT("Fargoth"), Fargoth);
	FMwActorStats FargothNow;
	TestTrue(TEXT("fargoth from the state"), State->ActorStats(Content, TEXT("FARGOTH"), FargothNow));
	TestEqual(TEXT("fargoth strength after the change"), FargothNow.Attributes[0].Value(), 77);
	State->Clear();
	TestTrue(TEXT("fargoth after the clear"), State->ActorStats(Content, TEXT("fargoth"), FargothNow));
	TestEqual(TEXT("fargoth strength after the clear"), FargothNow.Attributes[0].Value(), 31);

	TestFalse(TEXT("no such actor"), State->ActorStats(Content, TEXT("no such actor"), FargothNow));

	return true;
}
