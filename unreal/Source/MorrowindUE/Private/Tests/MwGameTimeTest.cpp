#include "Data/MwGameTime.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwGameTimeTest, "MorrowindUE.Data.GameTime", MW_TEST_FLAGS)

namespace
{
	constexpr double GameTimeTol = 1e-9;

	FMwGameTime GameTimeFromJson(const TSharedPtr<FJsonObject>& Case)
	{
		FMwGameTime Out;
		Out.Hour = Case->GetNumberField(TEXT("hour"));
		Out.Day = Case->GetIntegerField(TEXT("day"));
		Out.Month = Case->GetIntegerField(TEXT("month"));
		Out.Year = Case->GetIntegerField(TEXT("year"));
		Out.DaysPassed = Case->GetIntegerField(TEXT("days_passed"));
		return Out;
	}

	void GameTimeCheck(FAutomationTestBase& T, const FString& What, const FMwGameTime& Actual, const TSharedPtr<FJsonObject>& Case)
	{
		T.TestEqual(What + TEXT(" hour"), Actual.Hour, Case->GetNumberField(TEXT("hour")), GameTimeTol);
		T.TestEqual(What + TEXT(" day"), Actual.Day, Case->GetIntegerField(TEXT("day")));
		T.TestEqual(What + TEXT(" month"), Actual.Month, Case->GetIntegerField(TEXT("month")));
		T.TestEqual(What + TEXT(" year"), Actual.Year, Case->GetIntegerField(TEXT("year")));
		T.TestEqual(What + TEXT(" days_passed"), Actual.DaysPassed, Case->GetIntegerField(TEXT("days_passed")));
	}
}

bool FMwGameTimeTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("weather.json"));
	if (!TestNotNull(TEXT("weather.json"), Json.Get()))
	{
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>& Cases = Json->GetArrayField(TEXT("time"));
	if (!TestTrue(TEXT("time not empty"), Cases.Num() > 0))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : Cases)
	{
		const TSharedPtr<FJsonObject> Start = Value->AsObject()->GetObjectField(TEXT("start"));
		const TSharedPtr<FJsonObject> End = Value->AsObject()->GetObjectField(TEXT("end"));
		if (!TestNotNull(TEXT("time start"), Start.Get()) || !TestNotNull(TEXT("time end"), End.Get()))
		{
			continue;
		}
		const double RealSeconds = Value->AsObject()->GetNumberField(TEXT("real_seconds"));
		const double Timescale = Value->AsObject()->GetNumberField(TEXT("timescale"));
		const FMwGameTime Actual = MwAdvanceGameTime(GameTimeFromJson(Start), RealSeconds, Timescale);
		GameTimeCheck(*this, FString::Printf(TEXT("time h=%g s=%g x=%g"), GameTimeFromJson(Start).Hour, RealSeconds, Timescale), Actual, End);
	}
	return true;
}
