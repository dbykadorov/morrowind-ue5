#include "Data/MwEsmParse.h"
#include "Data/MwEsmReader.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

static int32 EsmWeatherHexDigit(TCHAR C)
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

static TArray<uint8> EsmWeatherHexToBytes(const FString& Hex)
{
	TArray<uint8> Out;
	for (int32 i = 0; i + 1 < Hex.Len(); i += 2)
	{
		Out.Add(static_cast<uint8>(EsmWeatherHexDigit(Hex[i]) * 16 + EsmWeatherHexDigit(Hex[i + 1])));
	}
	return Out;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwEsmWeatherTest, "MorrowindUE.Data.EsmWeather", MW_TEST_FLAGS)

bool FMwEsmWeatherTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("esm_weather.json"));
	if (!TestNotNull(TEXT("esm_weather.json"), Json.Get()))
	{
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* Globals = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Regions = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* Cells = nullptr;
	if (!Json->TryGetArrayField(TEXT("globals"), Globals) || Globals->Num() == 0)
	{
		TestTrue(TEXT("globals"), false);
		return false;
	}
	if (!Json->TryGetArrayField(TEXT("regions"), Regions) || Regions->Num() == 0)
	{
		TestTrue(TEXT("regions"), false);
		return false;
	}
	if (!Json->TryGetArrayField(TEXT("cells"), Cells) || Cells->Num() == 0)
	{
		TestTrue(TEXT("cells"), false);
		return false;
	}

	for (const TSharedPtr<FJsonValue>& Value : *Globals)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("global case"), Exp.Get()))
		{
			continue;
		}
		FMwEsmRecord Rec;
		Rec.Type = TEXT("GLOB");
		Rec.Data = EsmWeatherHexToBytes(Exp->GetStringField(TEXT("hex")));

		const FMwEsmGlobal Global = MwEsmGlobalOf(Rec);
		const FString Case = FString::Printf(TEXT("glob %s"), *Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s id"), *Case), Global.Id, Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s type"), *Case), FString::Chr(Global.Type), Exp->GetStringField(TEXT("type")).Left(1));
		TestEqual(FString::Printf(TEXT("%s value"), *Case), static_cast<double>(Global.Value), Exp->GetNumberField(TEXT("value")), 1e-6);
	}

	for (const TSharedPtr<FJsonValue>& Value : *Regions)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("region case"), Exp.Get()))
		{
			continue;
		}
		FMwEsmRecord Rec;
		Rec.Type = TEXT("REGN");
		Rec.Data = EsmWeatherHexToBytes(Exp->GetStringField(TEXT("hex")));

		const FMwEsmRegion Region = MwEsmRegionOf(Rec);
		const FString Case = FString::Printf(TEXT("region %s"), *Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s id"), *Case), Region.Id, Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s name"), *Case), Region.Name, Exp->GetStringField(TEXT("name")));
		TestEqual(FString::Printf(TEXT("%s sleep creature"), *Case), Region.SleepCreature, Exp->GetStringField(TEXT("sleep_creature")));

		TArray<int32> ExpectedWeather;
		for (const TSharedPtr<FJsonValue>& Weather : Exp->GetArrayField(TEXT("weather")))
		{
			ExpectedWeather.Add(static_cast<int32>(Weather->AsNumber()));
		}
		TestEqual(FString::Printf(TEXT("%s weather"), *Case), Region.Weather, ExpectedWeather);

		const TArray<TSharedPtr<FJsonValue>>& Sounds = Exp->GetArrayField(TEXT("sounds"));
		TestEqual(FString::Printf(TEXT("%s sounds"), *Case), Region.Sounds.Num(), Sounds.Num());
		for (int32 i = 0; i < Sounds.Num() && i < Region.Sounds.Num(); ++i)
		{
			const TSharedPtr<FJsonObject> Sound = Sounds[i]->AsObject();
			if (!TestNotNull(FString::Printf(TEXT("%s sound %d"), *Case, i), Sound.Get()))
			{
				continue;
			}
			const FString Prefix = FString::Printf(TEXT("%s sound %d"), *Case, i);
			TestEqual(FString::Printf(TEXT("%s name"), *Prefix), Region.Sounds[i].Sound, Sound->GetStringField(TEXT("sound")));
			TestEqual(FString::Printf(TEXT("%s chance"), *Prefix), Region.Sounds[i].Chance, static_cast<int32>(Sound->GetNumberField(TEXT("chance"))));
		}
	}

	for (const TSharedPtr<FJsonValue>& Value : *Cells)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("cell case"), Exp.Get()))
		{
			continue;
		}
		FMwEsmRecord Rec;
		Rec.Type = TEXT("CELL");
		Rec.Data = EsmWeatherHexToBytes(Exp->GetStringField(TEXT("hex")));

		const FString Case = FString::Printf(TEXT("cell %s"), *Exp->GetStringField(TEXT("region")));
		TestEqual(FString::Printf(TEXT("%s region"), *Case), MwEsmCellRegionOf(Rec), Exp->GetStringField(TEXT("region")));
	}

	return true;
}
