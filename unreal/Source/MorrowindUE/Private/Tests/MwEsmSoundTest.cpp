#include "Data/MwEsmParse.h"
#include "Data/MwEsmReader.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

static int32 EsmSoundHexDigit(TCHAR C)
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

static TArray<uint8> EsmSoundHexToBytes(const FString& Hex)
{
	TArray<uint8> Out;
	for (int32 i = 0; i + 1 < Hex.Len(); i += 2)
	{
		Out.Add(static_cast<uint8>(EsmSoundHexDigit(Hex[i]) * 16 + EsmSoundHexDigit(Hex[i + 1])));
	}
	return Out;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwEsmSoundTest, "MorrowindUE.Data.EsmSound", MW_TEST_FLAGS)

bool FMwEsmSoundTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("esm_sounds.json"));
	if (!TestNotNull(TEXT("esm_sounds.json"), Json.Get()))
	{
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* Sounds = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Doors = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Lights = nullptr;
	if (!Json->TryGetArrayField(TEXT("sounds"), Sounds) || Sounds->Num() == 0)
	{
		TestTrue(TEXT("sounds"), false);
		return false;
	}
	if (!Json->TryGetArrayField(TEXT("doors"), Doors) || Doors->Num() == 0)
	{
		TestTrue(TEXT("doors"), false);
		return false;
	}
	if (!Json->TryGetArrayField(TEXT("lights"), Lights) || Lights->Num() == 0)
	{
		TestTrue(TEXT("lights"), false);
		return false;
	}

	for (const TSharedPtr<FJsonValue>& Value : *Sounds)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("sound case"), Exp.Get()))
		{
			continue;
		}
		FMwEsmRecord Rec;
		Rec.Type = TEXT("SOUN");
		Rec.Data = EsmSoundHexToBytes(Exp->GetStringField(TEXT("hex")));

		const FMwEsmSound Sound = MwEsmSoundOf(Rec);
		const FString Case = FString::Printf(TEXT("sound %s"), *Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s id"), *Case), Sound.Id, Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s file"), *Case), Sound.File, Exp->GetStringField(TEXT("file")));
		TestEqual(FString::Printf(TEXT("%s volume"), *Case), Sound.Volume, static_cast<int32>(Exp->GetNumberField(TEXT("volume"))));
		TestEqual(FString::Printf(TEXT("%s min range"), *Case), Sound.MinRange, static_cast<int32>(Exp->GetNumberField(TEXT("min_range"))));
		TestEqual(FString::Printf(TEXT("%s max range"), *Case), Sound.MaxRange, static_cast<int32>(Exp->GetNumberField(TEXT("max_range"))));
	}

	for (const TSharedPtr<FJsonValue>& Value : *Doors)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("door case"), Exp.Get()))
		{
			continue;
		}
		FMwEsmRecord Rec;
		Rec.Type = TEXT("DOOR");
		Rec.Data = EsmSoundHexToBytes(Exp->GetStringField(TEXT("hex")));

		const FMwEsmDoorSounds Door = MwEsmDoorSoundsOf(Rec);
		const FString Case = FString::Printf(TEXT("door %s"), *Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s id"), *Case), Door.Id, Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s open"), *Case), Door.Open, Exp->GetStringField(TEXT("open")));
		TestEqual(FString::Printf(TEXT("%s close"), *Case), Door.Close, Exp->GetStringField(TEXT("close")));
	}

	for (const TSharedPtr<FJsonValue>& Value : *Lights)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("light case"), Exp.Get()))
		{
			continue;
		}
		FMwEsmRecord Rec;
		Rec.Type = TEXT("LIGH");
		Rec.Data = EsmSoundHexToBytes(Exp->GetStringField(TEXT("hex")));

		const FString Case = FString::Printf(TEXT("light %s"), *Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s sound"), *Case), MwEsmLightSoundOf(Rec), Exp->GetStringField(TEXT("sound")));
	}

	return true;
}
