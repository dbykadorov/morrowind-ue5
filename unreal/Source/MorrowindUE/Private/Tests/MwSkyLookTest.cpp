#include "Data/MwSkyLook.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

// The cloud values of the remaster sky for the ten weathers and the four phases of the day, blended over the
// hour and over a weather transition like the colours of MwWeather.

namespace
{
	constexpr double SkyTol = 1e-9;
	// The largest change of a field between two hours 0.01 apart.
	const double StepLimit = 0.02;
	// The rays span a wider range than the other fields.
	const double ShaftStepLimit = 0.05;
	// The white balance moves in kelvin, so its range is far wider than that of the other fields.
	const double TempStepLimit = 40.0;

	void CheckLook(FAutomationTestBase& T, const FString& What, const FMwSkyLook& Actual, const FMwSkyLook& Expected)
	{
		T.TestEqual(What + TEXT(" cover"), Actual.Cover, Expected.Cover, SkyTol);
		T.TestEqual(What + TEXT(" density"), Actual.Density, Expected.Density, SkyTol);
		T.TestEqual(What + TEXT(" ambient"), Actual.Ambient, Expected.Ambient, SkyTol);
		T.TestEqual(What + TEXT(" glow"), Actual.Glow, Expected.Glow, SkyTol);
		T.TestEqual(What + TEXT(" air fog"), Actual.AirFog, Expected.AirFog, SkyTol);
		T.TestEqual(What + TEXT(" shaft"), Actual.Shaft, Expected.Shaft, SkyTol);
		T.TestEqual(What + TEXT(" saturation"), Actual.Saturation, Expected.Saturation, SkyTol);
		T.TestEqual(What + TEXT(" contrast"), Actual.Contrast, Expected.Contrast, SkyTol);
		T.TestEqual(What + TEXT(" gamma"), Actual.Gamma, Expected.Gamma, SkyTol);
		T.TestEqual(What + TEXT(" white temp"), Actual.WhiteTemp, Expected.WhiteTemp, SkyTol);
		T.TestEqual(What + TEXT(" bloom"), Actual.Bloom, Expected.Bloom, SkyTol);
		T.TestEqual(What + TEXT(" boost"), Actual.Boost, Expected.Boost, SkyTol);
	}

	// The colour grade of a phase: saturation, contrast, gamma, the white balance in kelvin and the bloom.
	void CheckGrade(FAutomationTestBase& T, const FString& What, const FMwSkyLook& Actual, double Saturation,
		double Contrast, double Gamma, double WhiteTemp, double Bloom, double Boost)
	{
		T.TestEqual(What + TEXT(" boost"), Actual.Boost, Boost, SkyTol);
		T.TestEqual(What + TEXT(" saturation"), Actual.Saturation, Saturation, SkyTol);
		T.TestEqual(What + TEXT(" contrast"), Actual.Contrast, Contrast, SkyTol);
		T.TestEqual(What + TEXT(" gamma"), Actual.Gamma, Gamma, SkyTol);
		T.TestEqual(What + TEXT(" white temp"), Actual.WhiteTemp, WhiteTemp, SkyTol);
		T.TestEqual(What + TEXT(" bloom"), Actual.Bloom, Bloom, SkyTol);
	}

	void CheckLookFields(FAutomationTestBase& T, const FString& What, const FMwSkyLook& Actual, double Cover, double Density,
		double Ambient, double Glow, double AirFog, double Shaft)
	{
		// Only the six old fields come from the parameters; the grade of the remaster is checked as it is.
		FMwSkyLook Expected = Actual;
		Expected.Cover = Cover;
		Expected.Density = Density;
		Expected.Ambient = Ambient;
		Expected.Glow = Glow;
		Expected.AirFog = AirFog;
		Expected.Shaft = Shaft;
		CheckLook(T, What, Actual, Expected);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSkyLookTest, "MorrowindUE.Data.SkyLook", MW_TEST_FLAGS)

bool FMwSkyLookTest::RunTest(const FString&)
{
	// The repository settings, the way Tests/MwWeatherTest.cpp reads them.
	FMwFallback Settings;
	const FString CfgPath = FPaths::Combine(MwTest::FixtureDir(), TEXT(".."), TEXT(".."), TEXT(".."), TEXT("config"), TEXT("fallback.cfg"));
	if (!TestTrue(TEXT("config/fallback.cfg"), MwFallback::Load(CfgPath, FString(), Settings)))
	{
		return false;
	}
	const MwWeather::FTimes Times = MwWeather::TimesOf(Settings);

	// The table: cover, density, glow, the fog of the air and the rays of the sun per weather, the same in every
	// phase, with the light from around 0.1 by day and 0.03 at night and the rays half as strong at night.
	struct FRow
	{
		double Cover;
		double Density;
		double Glow;
		double AirFog;
		double Shaft;
	};
	const FRow Rows[MwWeather::Count] = {{0.50, 0.08, 0.30, 0.10, 3.0}, {0.65, 0.09, 0.25, 0.12, 3.0},
		{0.70, 0.10, 0.15, 0.40, 2.0}, {0.85, 0.10, 0.10, 0.15, 1.5}, {0.90, 0.12, 0.05, 0.25, 1.0},
		{0.95, 0.14, 0.00, 0.30, 1.0}, {0.80, 0.12, 0.10, 0.15, 2.0}, {0.80, 0.12, 0.10, 0.15, 2.0},
		{0.85, 0.10, 0.05, 0.20, 1.5}, {0.95, 0.14, 0.00, 0.30, 1.0}};
	for (int32 I = 0; I < MwWeather::Count; ++I)
	{
		const MwWeather::TPhases<FMwSkyLook> Phases = MwSkyLook::PhasesOf(I);
		const FString Name = FString::Printf(TEXT("weather %d"), I);
		CheckLookFields(*this, Name + TEXT(" day"), Phases.Day, Rows[I].Cover, Rows[I].Density, 0.1, Rows[I].Glow,
			Rows[I].AirFog, Rows[I].Shaft);
		CheckLookFields(*this, Name + TEXT(" sunrise"), Phases.Sunrise, Rows[I].Cover, Rows[I].Density, 0.1, Rows[I].Glow,
			Rows[I].AirFog, Rows[I].Shaft);
		CheckLookFields(*this, Name + TEXT(" sunset"), Phases.Sunset, Rows[I].Cover, Rows[I].Density, 0.1, Rows[I].Glow,
			Rows[I].AirFog, Rows[I].Shaft);
		CheckLookFields(*this, Name + TEXT(" night"), Phases.Night, Rows[I].Cover, Rows[I].Density, 0.03, Rows[I].Glow,
			Rows[I].AirFog, Rows[I].Shaft * 0.5);

		// The colour grade of the remaster: the phase gives saturation, contrast, gamma, the white balance in kelvin
		// and the bloom, the weather scales the saturation and shifts the temperature. The grey weathers lose colour
		// and warmth; the blight is cooled so that its red fog is less harsh.
		const double WeatherGrade[MwWeather::Count][2] = {{1.00, 0}, {0.95, -200}, {0.85, -500}, {0.85, -500},
			{0.80, -700}, {0.80, -800}, {0.95, 0}, {0.65, -1200}, {0.80, -800}, {0.75, -1000}};
		// The share of the light of the remaster (runtime step 33, M2): full by day in clear weather, none at night or
		// in a storm.
		const double WeatherBoost[MwWeather::Count] = {1.0, 1.0, 0.5, 0.6, 0.5, 0.3, 0.0, 0.0, 0.6, 0.2};
		const double PhaseBoost[4] = {1.0, 1.0, 1.0, 0.0};
		// Sunrise, day, sunset, night: saturation, contrast, gamma, kelvin, bloom.
		const double PhaseGrade[4][5] = {{1.30, 1.10, 1.15, 7200.0, 0.40}, {1.15, 1.05, 1.10, 6800.0, 0.25},
			{1.45, 1.10, 1.20, 8000.0, 0.40}, {1.10, 1.05, 1.15, 6500.0, 0.30}};
		const double Factor = WeatherGrade[I][0];
		const double Shift = WeatherGrade[I][1];
		CheckGrade(*this, Name + TEXT(" sunrise"), Phases.Sunrise, PhaseGrade[0][0] * Factor, PhaseGrade[0][1],
			PhaseGrade[0][2], PhaseGrade[0][3] + Shift, PhaseGrade[0][4], PhaseBoost[0] * WeatherBoost[I]);
		CheckGrade(*this, Name + TEXT(" day"), Phases.Day, PhaseGrade[1][0] * Factor, PhaseGrade[1][1],
			PhaseGrade[1][2], PhaseGrade[1][3] + Shift, PhaseGrade[1][4], PhaseBoost[1] * WeatherBoost[I]);
		CheckGrade(*this, Name + TEXT(" sunset"), Phases.Sunset, PhaseGrade[2][0] * Factor, PhaseGrade[2][1],
			PhaseGrade[2][2], PhaseGrade[2][3] + Shift, PhaseGrade[2][4], PhaseBoost[2] * WeatherBoost[I]);
		CheckGrade(*this, Name + TEXT(" night"), Phases.Night, PhaseGrade[3][0] * Factor, PhaseGrade[3][1],
			PhaseGrade[3][2], PhaseGrade[3][3] + Shift, PhaseGrade[3][4], PhaseBoost[3] * WeatherBoost[I]);

		// Midday sits in the day plateau and 23.5 in the night, so the hour gives the phase entries as they are.
		CheckLook(*this, Name + TEXT(" at 12"), MwSkyLook::Of(Times, I, 12.0), Phases.Day);
		CheckLook(*this, Name + TEXT(" at 23.5"), MwSkyLook::Of(Times, I, 23.5), Phases.Night);

		// No field jumps: the hour walks over a whole day in steps of 0.01.
		FMwSkyLook Prev = MwSkyLook::Of(Times, I, 0.0);
		for (int32 S = 1; S <= 2400; ++S)
		{
			const FMwSkyLook Now = MwSkyLook::Of(Times, I, S * 0.01);
			const FString At = FString::Printf(TEXT("weather %d hour %.2f"), I, S * 0.01);
			TestTrue(At + TEXT(" cover step"), FMath::Abs(Now.Cover - Prev.Cover) <= StepLimit);
			TestTrue(At + TEXT(" density step"), FMath::Abs(Now.Density - Prev.Density) <= StepLimit);
			TestTrue(At + TEXT(" ambient step"), FMath::Abs(Now.Ambient - Prev.Ambient) <= StepLimit);
			TestTrue(At + TEXT(" glow step"), FMath::Abs(Now.Glow - Prev.Glow) <= StepLimit);
			TestTrue(At + TEXT(" air fog step"), FMath::Abs(Now.AirFog - Prev.AirFog) <= StepLimit);
			TestTrue(At + TEXT(" shaft step"), FMath::Abs(Now.Shaft - Prev.Shaft) <= ShaftStepLimit);
			TestTrue(At + TEXT(" saturation step"), FMath::Abs(Now.Saturation - Prev.Saturation) <= StepLimit);
			TestTrue(At + TEXT(" contrast step"), FMath::Abs(Now.Contrast - Prev.Contrast) <= StepLimit);
			TestTrue(At + TEXT(" gamma step"), FMath::Abs(Now.Gamma - Prev.Gamma) <= StepLimit);
			TestTrue(At + TEXT(" bloom step"), FMath::Abs(Now.Bloom - Prev.Bloom) <= StepLimit);
			TestTrue(At + TEXT(" boost step"), FMath::Abs(Now.Boost - Prev.Boost) <= ShaftStepLimit);
			TestTrue(At + TEXT(" white temp step"), FMath::Abs(Now.WhiteTemp - Prev.WhiteTemp) <= TempStepLimit);
			Prev = Now;
		}
	}

	// An id outside the table falls back to Clear.
	CheckLook(*this, TEXT("phases of -1 day"), MwSkyLook::PhasesOf(-1).Day, MwSkyLook::PhasesOf(0).Day);
	CheckLook(*this, TEXT("phases of 10 day"), MwSkyLook::PhasesOf(10).Day, MwSkyLook::PhasesOf(0).Day);

	// Blight at the sunset: 1.45 * 0.65 and 8000 - 1200 kelvin.
	TestEqual(TEXT("phases of 7 sunset saturation"), MwSkyLook::PhasesOf(7).Sunset.Saturation, 0.9425, 1e-9);
	TestEqual(TEXT("phases of 7 sunset white temp"), MwSkyLook::PhasesOf(7).Sunset.WhiteTemp, 6800.0, 1e-9);

	// A transition runs from the current weather to the next: 0 is the current, 1 the next, 0.5 the mean.
	const double Hour = 19.5;
	const FMwSkyLook Clear = MwSkyLook::Of(Times, 0, Hour);
	const FMwSkyLook Storm = MwSkyLook::Of(Times, 5, Hour);
	CheckLook(*this, TEXT("clear->thunderstorm f=0"), MwSkyLook::TransitionOf(Times, 0, 5, 0.0, Hour), Clear);
	CheckLook(*this, TEXT("clear->thunderstorm f=1"), MwSkyLook::TransitionOf(Times, 0, 5, 1.0, Hour), Storm);
	CheckLook(*this, TEXT("clear->thunderstorm f=0.5"), MwSkyLook::TransitionOf(Times, 0, 5, 0.5, Hour), MwSkyLook::Lerp(Clear, Storm, 0.5));

	// The weather state: without a transition the weather as it is, during one the blend with 1 - Factor.
	MwWeather::FState State;
	State.Current = 0;
	State.Next = MwWeather::None;
	State.Factor = 0.0;
	CheckLook(*this, TEXT("state without a transition"), MwSkyLook::StateOf(Times, State, Hour), MwSkyLook::Of(Times, 0, Hour));
	State.Current = 0;
	State.Next = 4;
	State.Factor = 0.25;
	CheckLook(*this, TEXT("state mid transition"), MwSkyLook::StateOf(Times, State, Hour), MwSkyLook::TransitionOf(Times, 0, 4, 0.75, Hour));
	return true;
}
