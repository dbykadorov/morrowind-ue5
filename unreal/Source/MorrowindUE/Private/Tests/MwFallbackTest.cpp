#include "Data/MwFallback.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwFallbackTest, "MorrowindUE.Data.Fallback", MW_TEST_FLAGS)

namespace
{
	// Settings must hold exactly the keys of Expected, each with the same value.
	void CheckMap(FAutomationTestBase& T, const FString& What, const TSharedPtr<FJsonObject>& Expected, const FMwFallback& Actual)
	{
		T.TestEqual(What + TEXT(" key count"), Actual.Num(), Expected->Values.Num());
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Expected->Values)
		{
			const FString* Value = Actual.Find(Pair.Key);
			if (!T.TestTrue(What + TEXT(" has key ") + Pair.Key, Value != nullptr))
			{
				continue;
			}
			T.TestEqual(What + TEXT(" ") + Pair.Key, *Value, Pair.Value->AsString());
		}
	}
}

bool FMwFallbackTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("fallback.json"));
	if (!TestNotNull(TEXT("fallback.json"), Json.Get()))
	{
		return false;
	}

	const FMwFallback Cfg = MwFallback::ParseCfg(Json->GetStringField(TEXT("cfg_text")));
	const FMwFallback Ini = MwFallback::ParseIni(Json->GetStringField(TEXT("ini_text")));
	CheckMap(*this, TEXT("cfg"), Json->GetObjectField(TEXT("cfg")), Cfg);
	CheckMap(*this, TEXT("ini"), Json->GetObjectField(TEXT("ini")), Ini);

	const FMwFallback Merged = MwFallback::Merged(Cfg, Ini);
	CheckMap(*this, TEXT("merged"), Json->GetObjectField(TEXT("merged")), Merged);

	for (const TSharedPtr<FJsonValue>& Item : Json->GetArrayField(TEXT("floats")))
	{
		const TSharedPtr<FJsonObject> Case = Item->AsObject();
		const FString Key = Case->GetStringField(TEXT("key"));
		const double Default = Case->GetNumberField(TEXT("default"));
		const double Expected = Case->GetNumberField(TEXT("value"));
		TestEqual(TEXT("float ") + Key, MwFallback::GetFloat(Merged, Key, Default), Expected, 1e-12);
	}

	for (const TSharedPtr<FJsonValue>& Item : Json->GetArrayField(TEXT("colors")))
	{
		const TSharedPtr<FJsonObject> Case = Item->AsObject();
		const FString Key = Case->GetStringField(TEXT("key"));
		const TArray<TSharedPtr<FJsonValue>> DefaultArray = Case->GetArrayField(TEXT("default"));
		const TArray<TSharedPtr<FJsonValue>> ExpectedArray = Case->GetArrayField(TEXT("value"));
		const FIntVector Default((int32)DefaultArray[0]->AsNumber(), (int32)DefaultArray[1]->AsNumber(),
			(int32)DefaultArray[2]->AsNumber());
		const FIntVector Actual = MwFallback::GetColor(Merged, Key, Default);
		TestEqual(TEXT("color ") + Key + TEXT(" r"), Actual.X, (int32)ExpectedArray[0]->AsNumber());
		TestEqual(TEXT("color ") + Key + TEXT(" g"), Actual.Y, (int32)ExpectedArray[1]->AsNumber());
		TestEqual(TEXT("color ") + Key + TEXT(" b"), Actual.Z, (int32)ExpectedArray[2]->AsNumber());
	}

	// Load: a cfg path that cannot be read is a failure, not an empty dict.
	FMwFallback Settings;
	TestFalse(TEXT("missing cfg file"), MwFallback::Load(TEXT("MwFallbackTestMissing.cfg"), FString(), Settings));
	return true;
}
