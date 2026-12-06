#include "CoreMinimal.h"
#include "Data/MwAnimSource.h"
#include "Data/MwBodies.h"
#include "Data/MwEsmParse.h"
#include "Data/MwEsmReader.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

// The rules of runtime step 14 over the synthetic races and NPCs of tests/runtime_fixtures.py: the skeleton an
// NPC is skinned to (a beast race takes base_animkna.nif, a record with a model of its own takes that model),
// the scale its race gives it (height on z, weight on x and y) and the parts it is built from (the beast race
// dresses its own feet and tail). Runtime step 18 adds the KF files that animate it, in the order
// npcanimation.cpp adds its sources.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwNpcRulesTest, "MorrowindUE.Data.NpcRules", MW_TEST_FLAGS)

bool FMwNpcRulesTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("npc_rules.json"));
	if (!TestNotNull(TEXT("npc_rules.json"), Json.Get()))
	{
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* RaceValues = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* BodyValues = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* NpcValues = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* CaseValues = nullptr;
	if (!Json->TryGetArrayField(TEXT("races"), RaceValues) || !Json->TryGetArrayField(TEXT("bodies"), BodyValues)
		|| !Json->TryGetArrayField(TEXT("npcs"), NpcValues) || !Json->TryGetArrayField(TEXT("cases"), CaseValues))
	{
		TestTrue(TEXT("npc_rules.json has races, bodies, npcs and cases"), false);
		return false;
	}

	TMap<FString, FMwEsmRace> Races;
	for (const TSharedPtr<FJsonValue>& Value : *RaceValues)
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
		TestEqual(FString::Printf(TEXT("race %s beast"), *Exp->GetStringField(TEXT("id"))), Race.bBeast,
				  Exp->GetBoolField(TEXT("beast")));
		Races.Add(Race.Id.ToLower(), Race);
	}
	TArray<FMwEsmBodyPart> Bodies;
	for (const TSharedPtr<FJsonValue>& Value : *BodyValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("body case"), Exp.Get()))
		{
			continue;
		}
		FMwEsmRecord Rec;
		Rec.Type = TEXT("BODY");
		Rec.Data = MwTest::HexToBytes(Exp->GetStringField(TEXT("hex")));
		Bodies.Add(MwEsmBodyPartOf(Rec));
	}
	TMap<FString, FMwEsmNpc> Npcs;
	for (const TSharedPtr<FJsonValue>& Value : *NpcValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("npc case"), Exp.Get()))
		{
			continue;
		}
		FMwEsmRecord Rec;
		Rec.Type = TEXT("NPC_");
		Rec.Data = MwTest::HexToBytes(Exp->GetStringField(TEXT("hex")));
		const FMwEsmNpc Npc = MwEsmNpcOf(Rec);
		Npcs.Add(Npc.Id.ToLower(), Npc);
	}

	// The skeleton of a beast race is the beast skeleton for both sexes; a humanoid race takes the one of its sex.
	const FMwEsmRace* Beast = Races.Find(TEXT("beast folk"));
	const FMwEsmRace* Sun = Races.Find(TEXT("sun people"));
	TestTrue(TEXT("the fixture has both races"), Beast != nullptr && Sun != nullptr);
	if (!Beast || !Sun)
	{
		return false;
	}
	TestEqual(TEXT("beast race, male"), MwBodies::RaceSkeleton(*Beast, false), FString(MwBodies::BaseAnimKnaModel));
	TestEqual(TEXT("beast race, female"), MwBodies::RaceSkeleton(*Beast, true), FString(MwBodies::BaseAnimKnaModel));
	TestEqual(TEXT("humanoid race, male"), MwBodies::RaceSkeleton(*Sun, false), FString(MwBodies::BaseAnimModel));
	TestEqual(TEXT("humanoid race, female"), MwBodies::RaceSkeleton(*Sun, true),
			  FString(MwBodies::BaseAnimFemaleModel));

	const double Tolerance = 1e-6;
	for (const TSharedPtr<FJsonValue>& Value : *CaseValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("npc rule case"), Exp.Get()))
		{
			continue;
		}
		const FString NpcId = Exp->GetStringField(TEXT("npc"));
		const FString Case = FString::Printf(TEXT("npc %s"), *NpcId);
		const FMwEsmNpc* Npc = Npcs.Find(NpcId.ToLower());
		if (!TestNotNull(FString::Printf(TEXT("%s record"), *Case), Npc))
		{
			continue;
		}
		const FString RaceKey = Exp->GetStringField(TEXT("race")).ToLower();
		const FMwEsmRace* Race = Races.Find(RaceKey);
		const bool bFemale = Exp->GetBoolField(TEXT("female"));

		// The skeleton: the model of the record when it has one, else the skeleton of the race and sex.
		TestEqual(FString::Printf(TEXT("%s skeleton"), *Case), MwBodies::NpcSkeleton(*Npc, Race),
				  Exp->GetStringField(TEXT("skeleton")));

		// The animation sources of the actor: the xbaseanim KF, the KF of the skeleton of its race and sex, the KF
		// of its own model, and the swim KF of an Argonian (npcanimation.cpp updateNpcBase:515-524).
		const TArray<TSharedPtr<FJsonValue>>* WantAnim = nullptr;
		if (Exp->TryGetArrayField(TEXT("anim"), WantAnim))
		{
			static const FMwEsmRace NoRace;
			const TArray<FString> Anim = MwAnimSource::NpcLayerFiles(MwBodies::NpcSkeleton(*Npc, Race),
			                                                       MwBodies::RaceSkeleton(Race ? *Race : NoRace, bFemale),
			                                                       Npc->Race);
			TestEqual(FString::Printf(TEXT("%s animation source count"), *Case), Anim.Num(), WantAnim->Num());
			const int32 SharedAnim = FMath::Min(Anim.Num(), WantAnim->Num());
			for (int32 I = 0; I < SharedAnim; ++I)
			{
				TestEqual(FString::Printf(TEXT("%s animation source %d"), *Case, I), Anim[I],
						  (*WantAnim)[I]->AsString());
			}
		}

		// The scale: the height of the race on z, its weight on x and y, the reference scale on all three.
		const TSharedPtr<FJsonObject>* Scale = nullptr;
		const TSharedPtr<FJsonObject>* ScaleRef2 = nullptr;
		if (Exp->TryGetObjectField(TEXT("scale"), Scale) && Exp->TryGetObjectField(TEXT("scale_ref2"), ScaleRef2))
		{
			const FVector Got = MwBodies::NpcScale(Race, bFemale, 1.0);
			const FVector Want((*Scale)->GetNumberField(TEXT("x")), (*Scale)->GetNumberField(TEXT("y")),
							   (*Scale)->GetNumberField(TEXT("z")));
			TestEqual(FString::Printf(TEXT("%s scale"), *Case), Got, Want, static_cast<float>(Tolerance));
			const FVector Got2 = MwBodies::NpcScale(Race, bFemale, 2.0);
			const FVector Want2((*ScaleRef2)->GetNumberField(TEXT("x")), (*ScaleRef2)->GetNumberField(TEXT("y")),
								(*ScaleRef2)->GetNumberField(TEXT("z")));
			TestEqual(FString::Printf(TEXT("%s scale of a reference of 2"), *Case), Got2, Want2,
					  static_cast<float>(Tolerance));
		}
		else
		{
			TestTrue(FString::Printf(TEXT("%s scale objects"), *Case), false);
		}

		// The parts: a beast race dresses its own feet and tail, on the bones of those part reference types.
		const TArray<MwBodies::FPart> Parts = MwBodies::NpcParts(*Npc, Bodies);
		const TArray<TSharedPtr<FJsonValue>>* WantParts = nullptr;
		if (!Exp->TryGetArrayField(TEXT("parts"), WantParts))
		{
			TestTrue(FString::Printf(TEXT("%s parts"), *Case), false);
			continue;
		}
		TestEqual(FString::Printf(TEXT("%s part count"), *Case), Parts.Num(), WantParts->Num());
		const int32 Shared = FMath::Min(Parts.Num(), WantParts->Num());
		for (int32 I = 0; I < Shared; ++I)
		{
			const TSharedPtr<FJsonObject> Want = (*WantParts)[I]->AsObject();
			if (!TestNotNull(FString::Printf(TEXT("%s part %d"), *Case, I), Want.Get()))
			{
				continue;
			}
			const FString PartCase = FString::Printf(TEXT("%s part %d"), *Case, I);
			TestEqual(FString::Printf(TEXT("%s type"), *PartCase), Parts[I].Type, Want->GetStringField(TEXT("type")));
			TestEqual(FString::Printf(TEXT("%s body"), *PartCase), Parts[I].Body, Want->GetStringField(TEXT("body")));
			TestEqual(FString::Printf(TEXT("%s model"), *PartCase), Parts[I].Model,
					  Want->GetStringField(TEXT("model")));
			TestEqual(FString::Printf(TEXT("%s bone"), *PartCase), Parts[I].Bone, Want->GetStringField(TEXT("bone")));
		}
	}

	// An NPC whose race has no record is not a beast and scales by 1.0.
	TestEqual(TEXT("no race, male"), MwBodies::NpcSkeleton(*Npcs.Find(TEXT("nowhere_man")), nullptr),
			  FString(MwBodies::BaseAnimModel));
	const FVector Neutral = MwBodies::NpcScale(nullptr, true, 1.5);
	TestEqual(TEXT("no race scales by the reference"), Neutral, FVector(1.5, 1.5, 1.5), 1e-6f);
	return true;
}
