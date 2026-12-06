#include "Data/MwBodies.h"
#include "Data/MwEsmParse.h"
#include "Data/MwEsmReader.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

// The rule of which body parts an NPC wears (tools/tes3tool/bodies.py) against the synthetic BODY records and
// NPCs of tests/runtime_fixtures.py.

static int32 MwBodiesTestHexDigit(TCHAR C)
{
	if (C >= TEXT('0') && C <= TEXT('9'))
	{
		return C - TEXT('0');
	}
	if (C >= TEXT('a') && C <= TEXT('f'))
	{
		return 10 + C - TEXT('a');
	}
	if (C >= TEXT('A') && C <= TEXT('F'))
	{
		return 10 + C - TEXT('A');
	}
	return 0;
}

static TArray<uint8> MwBodiesTestHexToBytes(const FString& Hex)
{
	TArray<uint8> Out;
	for (int32 i = 0; i + 1 < Hex.Len(); i += 2)
	{
		Out.Add(static_cast<uint8>(MwBodiesTestHexDigit(Hex[i]) * 16 + MwBodiesTestHexDigit(Hex[i + 1])));
	}
	return Out;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwBodiesTest, "MorrowindUE.Data.Bodies", MW_TEST_FLAGS)

bool FMwBodiesTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("bodies.json"));
	if (!TestNotNull(TEXT("bodies.json"), Json.Get()))
	{
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* BodyValues = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* NpcValues = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* CaseValues = nullptr;
	if (!Json->TryGetArrayField(TEXT("bodies"), BodyValues) || BodyValues->Num() == 0)
	{
		TestTrue(TEXT("bodies"), false);
		return false;
	}
	if (!Json->TryGetArrayField(TEXT("npcs"), NpcValues) || NpcValues->Num() == 0)
	{
		TestTrue(TEXT("npcs"), false);
		return false;
	}
	if (!Json->TryGetArrayField(TEXT("cases"), CaseValues) || CaseValues->Num() == 0)
	{
		TestTrue(TEXT("cases"), false);
		return false;
	}

	// The BODY records: the parse of the fixture and the parts of the body it names.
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
		Rec.Data = MwBodiesTestHexToBytes(Exp->GetStringField(TEXT("hex")));

		const FMwEsmBodyPart Body = MwEsmBodyPartOf(Rec);
		const FString Case = FString::Printf(TEXT("body %s"), *Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s id"), *Case), Body.Id, Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s model"), *Case), Body.Model, Exp->GetStringField(TEXT("model")));
		TestEqual(FString::Printf(TEXT("%s race"), *Case), Body.Race, Exp->GetStringField(TEXT("race")));
		TestEqual(FString::Printf(TEXT("%s part"), *Case), Body.Part,
				  static_cast<int32>(Exp->GetNumberField(TEXT("part"))));
		TestEqual(FString::Printf(TEXT("%s vampire"), *Case), Body.bVampire, Exp->GetBoolField(TEXT("vampire")));
		TestEqual(FString::Printf(TEXT("%s female"), *Case), Body.bFemale, Exp->GetBoolField(TEXT("female")));
		TestEqual(FString::Printf(TEXT("%s not playable"), *Case), Body.bNotPlayable,
				  Exp->GetBoolField(TEXT("not_playable")));
		TestEqual(FString::Printf(TEXT("%s type"), *Case), Body.Type,
				  static_cast<int32>(Exp->GetNumberField(TEXT("type"))));
		Bodies.Add(Body);
	}

	// The NPC_ records the cases name.
	TArray<FMwEsmNpc> Npcs;
	for (const TSharedPtr<FJsonValue>& Value : *NpcValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("npc case"), Exp.Get()))
		{
			continue;
		}
		FMwEsmRecord Rec;
		Rec.Type = TEXT("NPC_");
		Rec.Data = MwBodiesTestHexToBytes(Exp->GetStringField(TEXT("hex")));

		const FMwEsmNpc Npc = MwEsmNpcOf(Rec);
		const FString Case = FString::Printf(TEXT("npc %s"), *Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s id"), *Case), Npc.Id, Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s race"), *Case), Npc.Race, Exp->GetStringField(TEXT("race")));
		TestEqual(FString::Printf(TEXT("%s head"), *Case), Npc.Head, Exp->GetStringField(TEXT("head")));
		TestEqual(FString::Printf(TEXT("%s hair"), *Case), Npc.Hair, Exp->GetStringField(TEXT("hair")));
		TestEqual(FString::Printf(TEXT("%s female"), *Case), Npc.bFemale, Exp->GetBoolField(TEXT("female")));
		Npcs.Add(Npc);
	}

	// The part reference types: the same list as PARTS of bodies.py, hair filtered by "hair".
	TestEqual(TEXT("part type count"), MwBodies::PartTypes().Num(), 27);
	TestEqual(TEXT("head part type"), FString(MwBodies::PartTypes()[0].Type), FString(TEXT("Head")));
	TestEqual(TEXT("hair filter"), FString(MwBodies::PartTypes()[1].Filter), FString(TEXT("hair")));
	TestEqual(TEXT("tail is the last part type"), FString(MwBodies::PartTypes().Last().Type), FString(TEXT("Tail")));
	const TArray<FString> HandTypes = MwBodies::PartTypesOf(MwBodies::BodyPartHand);
	TestEqual(TEXT("a hand record fills both hands"), HandTypes.Num(), 2);
	TestEqual(TEXT("the right hand"), HandTypes.Num() > 0 ? HandTypes[0] : FString(), FString(TEXT("RHand")));
	TestEqual(TEXT("the left hand"), HandTypes.Num() > 1 ? HandTypes[1] : FString(), FString(TEXT("LHand")));
	TestEqual(TEXT("a head record fills nothing"), MwBodies::PartTypesOf(MwBodies::BodyPartHead).Num(), 0);
	TestEqual(TEXT("a chest record fills the cuirass"), MwBodies::PartTypesOf(MwBodies::BodyPartChest).Num(), 1);
	TestEqual(TEXT("the cuirass"), MwBodies::PartTypesOf(MwBodies::BodyPartChest).Num() > 0
									? MwBodies::PartTypesOf(MwBodies::BodyPartChest)[0]
									: FString(),
				FString(TEXT("Cuirass")));

	for (const TSharedPtr<FJsonValue>& Value : *CaseValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("case"), Exp.Get()))
		{
			continue;
		}
		const FString NpcId = Exp->GetStringField(TEXT("npc"));
		const FMwEsmNpc* Npc = Npcs.FindByPredicate([&NpcId](const FMwEsmNpc& Rec) { return Rec.Id == NpcId; });
		if (!TestTrue(FString::Printf(TEXT("npc %s parsed"), *NpcId), Npc != nullptr))
		{
			continue;
		}

		const TArray<MwBodies::FPart> Parts = MwBodies::NpcParts(*Npc, Bodies);
		const TArray<TSharedPtr<FJsonValue>>* ExpParts = nullptr;
		if (!TestTrue(FString::Printf(TEXT("%s parts"), *NpcId),
					  Exp->TryGetArrayField(TEXT("parts"), ExpParts) && ExpParts != nullptr))
		{
			continue;
		}
		TestEqual(FString::Printf(TEXT("%s part count"), *NpcId), Parts.Num(), ExpParts->Num());
		for (int32 i = 0; i < ExpParts->Num(); ++i)
		{
			const TSharedPtr<FJsonObject> ExpPart = (*ExpParts)[i]->AsObject();
			if (!TestNotNull(FString::Printf(TEXT("%s part %d"), *NpcId, i), ExpPart.Get()))
			{
				continue;
			}
			if (!TestTrue(FString::Printf(TEXT("%s part %d present"), *NpcId, i), i < Parts.Num()))
			{
				continue;
			}
			const MwBodies::FPart& Part = Parts[i];
			const FString Case = FString::Printf(TEXT("%s part %d"), *NpcId, i);
			TestEqual(FString::Printf(TEXT("%s type"), *Case), Part.Type, ExpPart->GetStringField(TEXT("type")));
			TestEqual(FString::Printf(TEXT("%s body"), *Case), Part.Body, ExpPart->GetStringField(TEXT("body")));
			TestEqual(FString::Printf(TEXT("%s model"), *Case), Part.Model, ExpPart->GetStringField(TEXT("model")));
			TestEqual(FString::Printf(TEXT("%s bone"), *Case), Part.Bone, ExpPart->GetStringField(TEXT("bone")));
			TestEqual(FString::Printf(TEXT("%s filter"), *Case), Part.Filter, ExpPart->GetStringField(TEXT("filter")));
		}
	}

	return true;
}
