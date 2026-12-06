/* Runtime step 42: the hours of a rest pass the way the same hours of play pass (FMwEnvironment::AdvanceHours), over
   midnight and the end of a month too; and the picture of the level-up window follows getLevelupClassImage. */

#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwEnvironment.h"
#include "Data/MwGameTime.h"
#include "Data/MwGrowth.h"
#include "Misc/AutomationTest.h"
#include "Tests/MwTestUtil.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwRestTimeTest, "MorrowindUE.Data.Growth.RestTime", MW_TEST_FLAGS)

bool FMwRestTimeTest::RunTest(const FString&)
{
	const FMwContent Content;
	auto Same = [this](const TCHAR* What, const FMwGameTime& A, const FMwGameTime& B)
	{
		TestTrue(FString::Printf(TEXT("%s: hour %.4f / %.4f"), What, A.Hour, B.Hour), FMath::Abs(A.Hour - B.Hour) < 1e-6);
		TestEqual(FString::Printf(TEXT("%s: day"), What), A.Day, B.Day);
		TestEqual(FString::Printf(TEXT("%s: month"), What), A.Month, B.Month);
		TestEqual(FString::Printf(TEXT("%s: year"), What), A.Year, B.Year);
		TestEqual(FString::Printf(TEXT("%s: days passed"), What), A.DaysPassed, B.DaysPassed);
	};

	// Review Focus 5: 23:00 of the last day of Morning Star, eight hours.
	FMwGameTime Start;
	Start.Hour = 23.0;
	Start.Day = 31;
	Start.Month = 0;
	Start.Year = 427;
	Start.DaysPassed = 30;
	FMwEnvironment Env;
	Env.bReady = true;
	Env.FixedWeather = 0;  // no weather picks: the clock alone is compared
	Env.Timescale = 30.0;
	Env.Time = Start;
	Env.AdvanceHours(8.0, FString(), Content);
	const FMwGameTime Expected = MwAdvanceGameTime(Start, 8.0 * 3600.0 / 30.0, 30.0);
	Same(TEXT("8 hours from 23:00 of 31 Morning Star"), Env.Time, Expected);
	TestEqual(TEXT("it is the next month"), Env.Time.Month, 1);
	TestEqual(TEXT("one day more"), Env.Time.DaysPassed, 31);

	// A stopped clock still rests, and stays stopped.
	FMwEnvironment Stopped;
	Stopped.bReady = true;
	Stopped.FixedWeather = 0;
	Stopped.Timescale = 0.0;
	Stopped.Time = Start;
	Stopped.AdvanceHours(2.0, FString(), Content);
	Same(TEXT("2 hours of a stopped clock"), Stopped.Time, MwAdvanceGameTime(Start, 2.0 * 3600.0 / 30.0, 30.0));
	TestEqual(TEXT("the timescale is back"), Stopped.Timescale, 0.0);

	// getLevelupClassImage.
	TestEqual(TEXT("no increases"), MwGrowth::LevelUpClassImage(0, 0, 0), FString(TEXT("acrobat")));
	TestEqual(TEXT("all magic"), MwGrowth::LevelUpClassImage(0, 10, 0), FString(TEXT("mage")));
	TestEqual(TEXT("all combat"), MwGrowth::LevelUpClassImage(10, 0, 0), FString(TEXT("warrior")));
	TestEqual(TEXT("all stealth"), MwGrowth::LevelUpClassImage(0, 0, 10), FString(TEXT("thief")));
	TestEqual(TEXT("magic 6, combat 2"), MwGrowth::LevelUpClassImage(2, 6, 2), FString(TEXT("sorcerer")));
	TestEqual(TEXT("magic 6, combat 1"), MwGrowth::LevelUpClassImage(1, 6, 3), FString(TEXT("battlemage")));
	TestEqual(TEXT("combat 5, stealth 3"), MwGrowth::LevelUpClassImage(5, 2, 3), FString(TEXT("scout")));
	return true;
}
