#include "Data/MwWeatherDump.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"
#include "Dom/JsonValue.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwWeatherDumpTest, "MorrowindUE.Data.WeatherDump", MW_TEST_FLAGS)

namespace
{
	constexpr double WeatherDumpTol = 1e-9;

	// One JSON value against the fixture's: objects key by key, arrays item by item.
	void WeatherDumpCompare(FAutomationTestBase& Test, const FString& Path, const TSharedPtr<FJsonValue>& Expected, const TSharedPtr<FJsonValue>& Actual)
	{
		if (!Expected.IsValid() || !Actual.IsValid())
		{
			Test.AddError(Path + TEXT(": no value"));
			return;
		}

		if (Expected->Type == EJson::Object && Actual->Type == EJson::Object)
		{
			const TSharedPtr<FJsonObject>& ExpectedObject = Expected->AsObject();
			const TSharedPtr<FJsonObject>& ActualObject = Actual->AsObject();
			if (!Test.TestEqual(*Path, ExpectedObject->Values.Num(), ActualObject->Values.Num()))
			{
				return;
			}
			for (const auto& Pair : ExpectedObject->Values)
			{
				const TSharedPtr<FJsonValue>* Value = ActualObject->Values.Find(Pair.Key);
				if (!Value)
				{
					Test.AddError(Path + TEXT(".") + Pair.Key + TEXT(": missing in the dump"));
					continue;
				}
				WeatherDumpCompare(Test, Path + TEXT(".") + Pair.Key, Pair.Value, *Value);
			}
			return;
		}

		if (Expected->Type == EJson::Array && Actual->Type == EJson::Array)
		{
			const TArray<TSharedPtr<FJsonValue>>& ExpectedArray = Expected->AsArray();
			const TArray<TSharedPtr<FJsonValue>>& ActualArray = Actual->AsArray();
			if (!Test.TestEqual(*Path, ExpectedArray.Num(), ActualArray.Num()))
			{
				return;
			}
			for (int32 Index = 0; Index < ExpectedArray.Num(); ++Index)
			{
				WeatherDumpCompare(Test, Path + TEXT("[") + FString::FromInt(Index) + TEXT("]"), ExpectedArray[Index], ActualArray[Index]);
			}
			return;
		}

		if (Expected->Type == EJson::Boolean && Actual->Type == EJson::Boolean)
		{
			Test.TestEqual(*Path, Expected->AsBool(), Actual->AsBool());
			return;
		}

		if (Expected->Type == EJson::Number && Actual->Type == EJson::Number)
		{
			Test.TestEqual(*Path, Expected->AsNumber(), Actual->AsNumber(), WeatherDumpTol);
			return;
		}

		if (Expected->Type == EJson::String && Actual->Type == EJson::String)
		{
			Test.TestEqual(*Path, Expected->AsString(), Actual->AsString());
			return;
		}

		Test.AddError(Path + TEXT(": different JSON types"));
	}
}

bool FMwWeatherDumpTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Fixture = MwTest::LoadJson(TEXT("weather_dump.json"));
	if (!TestNotNull(TEXT("weather_dump.json"), Fixture.Get()))
	{
		return false;
	}
	// The fixture was computed on the settings of the repository.
	FMwFallback Settings;
	const FString CfgPath = FPaths::Combine(MwTest::FixtureDir(), TEXT(".."), TEXT(".."), TEXT(".."), TEXT("config"), TEXT("fallback.cfg"));
	if (!TestTrue(TEXT("config/fallback.cfg"), MwFallback::Load(CfgPath, FString(), Settings)))
	{
		return false;
	}

	const TSharedRef<FJsonObject> Actual = MwWeatherDump::Dump(Settings);
	const TCHAR* const Sections[] = {TEXT("weathers"), TEXT("results"), TEXT("sun"), TEXT("moons")};
	for (const TCHAR* Section : Sections)
	{
		if (!TestTrue(FString(Section) + TEXT(" in the fixture"), Fixture->HasField(Section)))
		{
			return false;
		}
		if (!TestTrue(FString(Section) + TEXT(" in the dump"), Actual->HasField(Section)))
		{
			return false;
		}
		if (!TestTrue(FString(Section) + TEXT(" not empty"), Actual->GetArrayField(Section).Num() > 0))
		{
			return false;
		}
		WeatherDumpCompare(*this, Section, MakeShared<FJsonValueArray>(Fixture->GetArrayField(Section)),
			MakeShared<FJsonValueArray>(Actual->GetArrayField(Section)));
	}

	// The text form parses back into the same four parts.
	const FString Text = MwWeatherDump::DumpText(Settings);
	TSharedPtr<FJsonObject> Parsed;
	if (!TestTrue(TEXT("DumpText parses"), FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Parsed)))
	{
		return false;
	}
	if (!TestNotNull(TEXT("DumpText object"), Parsed.Get()))
	{
		return false;
	}
	for (const TCHAR* Section : Sections)
	{
		TestTrue(FString(Section) + TEXT(" in the parsed text"), Parsed->HasField(Section));
	}
	return true;
}
