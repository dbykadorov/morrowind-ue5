#include "Data/MwMoon.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwMoonTest, "MorrowindUE.Data.Moon", MW_TEST_FLAGS)

namespace
{
	constexpr double MoonTol = 1e-9;

	void MoonCheckState(FAutomationTestBase& T, const FString& What, const MwMoon::FState& State, const TSharedPtr<FJsonObject>& Case)
	{
		T.TestEqual(What + TEXT(" angle"), State.Angle, Case->GetNumberField(TEXT("angle")), MoonTol);
		T.TestEqual(What + TEXT(" axis_offset"), State.AxisOffset, Case->GetNumberField(TEXT("axis_offset")), MoonTol);
		T.TestEqual(What + TEXT(" phase"), State.Phase, Case->GetIntegerField(TEXT("phase")));
		T.TestEqual(What + TEXT(" shadow_blend"), State.ShadowBlend, Case->GetNumberField(TEXT("shadow_blend")), MoonTol);
		T.TestEqual(What + TEXT(" alpha"), State.Alpha, Case->GetNumberField(TEXT("alpha")), MoonTol);
	}
}

bool FMwMoonTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("weather.json"));
	if (!TestNotNull(TEXT("weather.json"), Json.Get()))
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

	const TArray<TSharedPtr<FJsonValue>>& Moons = Json->GetArrayField(TEXT("moons"));
	if (!TestTrue(TEXT("moons not empty"), Moons.Num() > 0))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : Moons)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		if (!TestNotNull(TEXT("moon case"), Case.Get()))
		{
			continue;
		}
		const FString Name = Case->GetStringField(TEXT("moon"));
		const int32 DaysPassed = Case->GetIntegerField(TEXT("days_passed"));
		const double Hour = Case->GetNumberField(TEXT("hour"));
		MoonCheckState(*this, FString::Printf(TEXT("moon %s d=%d h=%g"), *Name, DaysPassed, Hour),
			MwMoon::StateOf(MwMoon::SettingsOf(Settings, Name), DaysPassed, Hour), Case);
	}
	return true;
}
