#include "CoreMinimal.h"
#include "Data/MwEsmParse.h"
#include "Data/MwEsmReader.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

// A RACE record (tools/tes3tool/actor_survey.py parse_race) against the synthetic records of
// tests/runtime_fixtures.py: its flags and the height and the weight of each sex.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwEsmRaceTest, "MorrowindUE.Data.EsmRace", MW_TEST_FLAGS)

bool FMwEsmRaceTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("esm_actors.json"));
	if (!TestNotNull(TEXT("esm_actors.json"), Json.Get()))
	{
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (!Json->TryGetArrayField(TEXT("races"), Values) || Values->Num() == 0)
	{
		TestTrue(TEXT("esm_actors.json has races"), false);
		return false;
	}

	// The fixture knows a playable race, a beast race, a race no player takes, a short RADT and no RADT.
	int32 Playable = 0, Beast = 0, Neutral = 0;
	for (const TSharedPtr<FJsonValue>& Value : *Values)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("race case"), Exp.Get()))
		{
			continue;
		}
		FMwEsmRecord Rec;
		Rec.Type = TEXT("RACE");
		Rec.Data = MwTest::HexToBytes(Exp->GetStringField(TEXT("hex")));

		const FMwEsmRace Race = MwEsmRaceOf(Rec);
		const FString Case = FString::Printf(TEXT("race %s"), *Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s id"), *Case), Race.Id, Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s name"), *Case), Race.Name, Exp->GetStringField(TEXT("name")));
		TestEqual(FString::Printf(TEXT("%s playable"), *Case), Race.bPlayable, Exp->GetBoolField(TEXT("playable")));
		TestEqual(FString::Printf(TEXT("%s beast"), *Case), Race.bBeast, Exp->GetBoolField(TEXT("beast")));
		// Morrowind knows no list of body parts in a RACE record.
		TestEqual(FString::Printf(TEXT("%s parts"), *Case), Race.Parts.Num(), 0);

		const TSharedPtr<FJsonObject>* Height = nullptr;
		const TSharedPtr<FJsonObject>* Weight = nullptr;
		if (!Exp->TryGetObjectField(TEXT("height"), Height) || !Exp->TryGetObjectField(TEXT("weight"), Weight))
		{
			TestTrue(FString::Printf(TEXT("%s measures"), *Case), false);
			continue;
		}
		const double Tolerance = 1e-6;
		TestEqual(FString::Printf(TEXT("%s male height"), *Case), Race.HeightMale,
				  Height->Get()->GetNumberField(TEXT("male")), Tolerance);
		TestEqual(FString::Printf(TEXT("%s female height"), *Case), Race.HeightFemale,
				  Height->Get()->GetNumberField(TEXT("female")), Tolerance);
		TestEqual(FString::Printf(TEXT("%s male weight"), *Case), Race.WeightMale,
				  Weight->Get()->GetNumberField(TEXT("male")), Tolerance);
		TestEqual(FString::Printf(TEXT("%s female weight"), *Case), Race.WeightFemale,
				  Weight->Get()->GetNumberField(TEXT("female")), Tolerance);

		if (Race.bPlayable)
		{
			++Playable;
		}
		if (Race.bBeast)
		{
			++Beast;
		}
		if (!Race.bPlayable && !Race.bBeast)
		{
			++Neutral;
			// A record with no complete RADT keeps the scale that changes nothing.
			TestEqual(FString::Printf(TEXT("%s neutral height"), *Case), Race.HeightMale, 1.0, Tolerance);
			TestEqual(FString::Printf(TEXT("%s neutral weight"), *Case), Race.WeightFemale, 1.0, Tolerance);
		}
	}
	TestEqual(TEXT("playable races"), Playable, 2);
	TestEqual(TEXT("beast races"), Beast, 2);
	TestEqual(TEXT("races without flags"), Neutral, 2);
	return true;
}
