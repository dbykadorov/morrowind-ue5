/* Runtime step 42: the training part of the growth step (Data/MwGrowth.h) against the three ESMs. The player is the
   Dark Elf male Battlemage of Fay; the trainer is the first NPC of the load order (by id) that offers training and
   has its stats in the record. Every expected price is computed here from the formula of getBarterOffer. */

#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwGrowth.h"
#include "Data/MwStats.h"
#include "Data/MwWalkRules.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/MwTestUtil.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwGrowthTrainTest, "MorrowindUE.Data.Growth.Train", MW_TEST_FLAGS)

namespace MwGrowthTrainTest
{
	FString EsmPath(const FString& Name)
	{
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

	// getBarterOffer written out again, for the expected numbers.
	int32 ExpectedOffer(const FMwContent& Content, const FMwActorStats& P, const FMwActorStats& S, int32 Disposition, int32 Base)
	{
		const MwWalkRules::Gmsts G = MwGrowth::WalkGmsts(Content);
		const float Pf = static_cast<float>(MwWalkRules::FatigueTerm(G, P.Fatigue.Current, P.Fatigue.Base));
		const float Sf = static_cast<float>(MwWalkRules::FatigueTerm(G, S.Fatigue.Current, S.Fatigue.Base));
		const float PcTerm = (Disposition - 50 + FMath::Min(float(P.Skills[24].Value()), 100.f)
			+ FMath::Min(0.1f * P.Attributes[7].Value(), 10.f) + FMath::Min(0.2f * P.Attributes[6].Value(), 10.f)) * Pf;
		const float NpcTerm = (FMath::Min(float(S.Skills[24].Value()), 100.f)
			+ FMath::Min(0.1f * S.Attributes[7].Value(), 10.f) + FMath::Min(0.2f * S.Attributes[6].Value(), 10.f)) * Sf;
		return FMath::Max(1, static_cast<int32>(Base * (0.01f * (100 - 0.5f * (PcTerm - NpcTerm)))));
	}
}

bool FMwGrowthTrainTest::RunTest(const FString&)
{
	using namespace MwGrowthTrainTest;
	const FString Morrowind = EsmPath(TEXT("Morrowind.esm"));
	const FString Tribunal = EsmPath(TEXT("Tribunal.esm"));
	const FString Bloodmoon = EsmPath(TEXT("Bloodmoon.esm"));
	if (Morrowind.IsEmpty() || Tribunal.IsEmpty() || Bloodmoon.IsEmpty())
	{
		AddWarning(TEXT("Morrowind.esm, Tribunal.esm or Bloodmoon.esm is missing: the training is not checked"));
		return true;
	}
	FMwContent Content;
	FString Error;
	if (!TestTrue(TEXT("the three ESM read"), MwLoadContent({ Morrowind, Tribunal, Bloodmoon }, Content, Error)))
	{
		return false;
	}
	FMwActorStats Player;
	if (!TestTrue(TEXT("the player builds"),
		MwStats::BuildPlayer(Content, TEXT("Dark Elf"), false, TEXT("Battlemage"), TEXT("Fay"), Player, Error)))
	{
		return false;
	}

	// (a) The trainer.
	TArray<FString> Ids;
	Content.Npcs.GetKeys(Ids);
	Ids.Sort();
	FString TrainerId;
	for (const FString& Id : Ids)
	{
		if (MwGrowth::OffersTraining(Content, Id) && !Content.Npcs[Id].bAutoCalc)
		{
			TrainerId = Id;
			break;
		}
	}
	AddInfo(FString::Printf(TEXT("trainer: %s"), *TrainerId));
	if (!TestFalse(TEXT("a trainer with stats in its record"), TrainerId.IsEmpty()))
	{
		return false;
	}
	TestTrue(TEXT("the trainer offers training"), MwGrowth::OffersTraining(Content, TrainerId.ToUpper()));
	TestFalse(TEXT("fargoth does not"), MwGrowth::OffersTraining(Content, TEXT("fargoth")));
	TestFalse(TEXT("an unknown id does not"), MwGrowth::OffersTraining(Content, TEXT("no such npc")));

	// (b) The three skills.
	FMwActorStats Trainer;
	if (!TestTrue(TEXT("the trainer builds"), MwStats::ForNpc(Content, TrainerId, Trainer, Error)))
	{
		return false;
	}
	const TArray<int32> Skills = MwGrowth::TrainerSkills(Trainer);
	if (TestEqual(TEXT("three skills"), Skills.Num(), 3))
	{
		TestTrue(TEXT("best first"), Trainer.Skills[Skills[0]].Value() >= Trainer.Skills[Skills[1]].Value()
			&& Trainer.Skills[Skills[1]].Value() >= Trainer.Skills[Skills[2]].Value());
	}
	FMwActorStats Tie;
	for (int32 I = 0; I < 27; ++I)
	{
		Tie.Skills[I].Base = (I == 5 || I == 2 || I == 9) ? 50 : 10;
	}
	TestTrue(TEXT("a tie goes to the lower index"), MwGrowth::TrainerSkills(Tie) == TArray<int32>{ 2, 5, 9 });

	// (c) The price at disposition 50, the player's fatigue full.
	Player.Fatigue.Current = Player.Fatigue.Base;
	const int32 Skill = Skills[0];
	const int32 Mod = static_cast<int32>(Content.GmstNumber(TEXT("iTrainingMod"), 10.0));
	const int32 Price = MwGrowth::TrainingPrice(Content, Player, Trainer, Skill, 50);
	const int32 Expected = ExpectedOffer(Content, Player, Trainer, 50, FMath::Max(1, Player.Skills[Skill].Base * Mod));
	AddInfo(FString::Printf(TEXT("skill %d price %d (iTrainingMod %d)"), Skill, Price, Mod));
	TestEqual(TEXT("the price of getBarterOffer"), Price, Expected);

	// (d) A friend pays less.
	TestTrue(TEXT("disposition 100 is not dearer than 0"),
		MwGrowth::TrainingPrice(Content, Player, Trainer, Skill, 100) <= MwGrowth::TrainingPrice(Content, Player, Trainer, Skill, 0));

	// (e) The refusals, in their order.
	TestTrue(TEXT("not enough gold"), MwGrowth::CanTrain(Content, Player, Trainer, Skill, Price, Price - 1) == EMwTrainRefusal::NotEnoughGold);
	FMwActorStats Weak = Trainer;
	Weak.Skills[Skill].Base = Player.Skills[Skill].Base;
	Weak.Skills[Skill].Modifier = 0;
	TestTrue(TEXT("the trainer is not better"), MwGrowth::CanTrain(Content, Player, Weak, Skill, Price, Price) == EMwTrainRefusal::TrainerSkillTooLow);
	FMwActorStats Master = Trainer;
	Master.Skills[Skill].Base = 100;
	const FMwEsmSkill* Record = Content.Skills.Find(Skill);
	if (TestNotNull(TEXT("the skill record"), Record))
	{
		FMwActorStats Capped = Player;
		Capped.Skills[Skill].Base = Capped.Attributes[Record->Attribute].Base;
		TestTrue(TEXT("the governing attribute"), MwGrowth::CanTrain(Content, Capped, Master, Skill, Price, Price) == EMwTrainRefusal::AttributeTooLow);
		FMwActorStats Fresh = Player;
		Fresh.Skills[Skill].Base = FMath::Min(Fresh.Skills[Skill].Base, Fresh.Attributes[Record->Attribute].Base - 1);
		TestTrue(TEXT("allowed"), MwGrowth::CanTrain(Content, Fresh, Master, Skill, Price, Price) == EMwTrainRefusal::None);
	}

	// (f) Nothing costs nothing.
	TestEqual(TEXT("a zero price stays zero"), MwGrowth::BarterOffer(Content, Player, Trainer, 50, 0, true), 0);
	return true;
}
