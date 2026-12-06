#include "Data/MwEsmParse.h"
#include "Data/MwEsmReader.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

static int32 EsmActorHexDigit(TCHAR C)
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

static TArray<uint8> EsmActorHexToBytes(const FString& Hex)
{
	TArray<uint8> Out;
	for (int32 i = 0; i + 1 < Hex.Len(); i += 2)
	{
		Out.Add(static_cast<uint8>(EsmActorHexDigit(Hex[i]) * 16 + EsmActorHexDigit(Hex[i + 1])));
	}
	return Out;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwEsmActorTest, "MorrowindUE.Data.EsmActor", MW_TEST_FLAGS)

bool FMwEsmActorTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("esm_actors.json"));
	if (!TestNotNull(TEXT("esm_actors.json"), Json.Get()))
	{
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* Npcs = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Creatures = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Bodies = nullptr;
	if (!Json->TryGetArrayField(TEXT("npcs"), Npcs) || Npcs->Num() == 0)
	{
		TestTrue(TEXT("npcs"), false);
		return false;
	}
	if (!Json->TryGetArrayField(TEXT("creatures"), Creatures) || Creatures->Num() == 0)
	{
		TestTrue(TEXT("creatures"), false);
		return false;
	}
	if (!Json->TryGetArrayField(TEXT("bodies"), Bodies) || Bodies->Num() == 0)
	{
		TestTrue(TEXT("bodies"), false);
		return false;
	}

	for (const TSharedPtr<FJsonValue>& Value : *Npcs)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("npc case"), Exp.Get()))
		{
			continue;
		}
		FMwEsmRecord Rec;
		Rec.Type = TEXT("NPC_");
		Rec.Data = EsmActorHexToBytes(Exp->GetStringField(TEXT("hex")));

		const FMwEsmNpc Npc = MwEsmNpcOf(Rec);
		const FString Case = FString::Printf(TEXT("npc %s"), *Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s id"), *Case), Npc.Id, Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s name"), *Case), Npc.Name, Exp->GetStringField(TEXT("name")));
		TestEqual(FString::Printf(TEXT("%s race"), *Case), Npc.Race, Exp->GetStringField(TEXT("race")));
		TestEqual(FString::Printf(TEXT("%s class"), *Case), Npc.Class, Exp->GetStringField(TEXT("class")));
		TestEqual(FString::Printf(TEXT("%s head"), *Case), Npc.Head, Exp->GetStringField(TEXT("head")));
		TestEqual(FString::Printf(TEXT("%s hair"), *Case), Npc.Hair, Exp->GetStringField(TEXT("hair")));
		TestEqual(FString::Printf(TEXT("%s model"), *Case), Npc.Model, Exp->GetStringField(TEXT("model")));
		TestEqual(FString::Printf(TEXT("%s female"), *Case), Npc.bFemale, Exp->GetBoolField(TEXT("female")));

		const TArray<TSharedPtr<FJsonValue>>* ExpItems = nullptr;
		if (!TestTrue(FString::Printf(TEXT("%s items"), *Case), Exp->TryGetArrayField(TEXT("items"), ExpItems) && ExpItems != nullptr))
		{
			continue;
		}
		TestEqual(FString::Printf(TEXT("%s item count"), *Case), Npc.Items.Num(), ExpItems->Num());
		for (int32 i = 0; i < ExpItems->Num(); ++i)
		{
			const FString Want = (*ExpItems)[i]->AsString();
			if (!TestTrue(FString::Printf(TEXT("%s item %d present"), *Case, i), i < Npc.Items.Num()))
			{
				continue;
			}
			TestEqual(FString::Printf(TEXT("%s item %d"), *Case, i), Npc.Items[i], Want);
		}
	}

	for (const TSharedPtr<FJsonValue>& Value : *Creatures)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("creature case"), Exp.Get()))
		{
			continue;
		}
		FMwEsmRecord Rec;
		Rec.Type = TEXT("CREA");
		Rec.Data = EsmActorHexToBytes(Exp->GetStringField(TEXT("hex")));

		const FMwEsmCreature Creature = MwEsmCreatureOf(Rec);
		const FString Case = FString::Printf(TEXT("creature %s"), *Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s id"), *Case), Creature.Id, Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s name"), *Case), Creature.Name, Exp->GetStringField(TEXT("name")));
		TestEqual(FString::Printf(TEXT("%s model"), *Case), Creature.Model, Exp->GetStringField(TEXT("model")));
	}

	for (const TSharedPtr<FJsonValue>& Value : *Bodies)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("body case"), Exp.Get()))
		{
			continue;
		}
		FMwEsmRecord Rec;
		Rec.Type = TEXT("BODY");
		Rec.Data = EsmActorHexToBytes(Exp->GetStringField(TEXT("hex")));

		const FMwEsmBodyPart Body = MwEsmBodyPartOf(Rec);
		const FString Case = FString::Printf(TEXT("body %s"), *Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s id"), *Case), Body.Id, Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s model"), *Case), Body.Model, Exp->GetStringField(TEXT("model")));
		TestEqual(FString::Printf(TEXT("%s race"), *Case), Body.Race, Exp->GetStringField(TEXT("race")));
		TestEqual(FString::Printf(TEXT("%s part"), *Case), Body.Part, static_cast<int32>(Exp->GetNumberField(TEXT("part"))));
		TestEqual(FString::Printf(TEXT("%s vampire"), *Case), Body.bVampire, Exp->GetBoolField(TEXT("vampire")));
		TestEqual(FString::Printf(TEXT("%s female"), *Case), Body.bFemale, Exp->GetBoolField(TEXT("female")));
		TestEqual(FString::Printf(TEXT("%s type"), *Case), Body.Type, static_cast<int32>(Exp->GetNumberField(TEXT("type"))));
	}

	return true;
}
