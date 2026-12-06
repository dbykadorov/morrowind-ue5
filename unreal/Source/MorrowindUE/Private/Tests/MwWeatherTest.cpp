#include "Data/MwWeather.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwWeatherTest, "MorrowindUE.Data.Weather", MW_TEST_FLAGS)

namespace
{
	constexpr double WeatherTol = 1e-9;

	void CheckWeatherVec(FAutomationTestBase& T, const FString& What, const FVector& Actual, const TSharedPtr<FJsonObject>& Case, const TCHAR* Field)
	{
		const FVector Expected = MwTest::Vec(Case->GetArrayField(Field));
		T.TestEqual(What + TEXT(" ") + Field + TEXT(" r"), Actual.X, Expected.X, WeatherTol);
		T.TestEqual(What + TEXT(" ") + Field + TEXT(" g"), Actual.Y, Expected.Y, WeatherTol);
		T.TestEqual(What + TEXT(" ") + Field + TEXT(" b"), Actual.Z, Expected.Z, WeatherTol);
	}

	void CheckWeatherResult(FAutomationTestBase& T, const FString& What, const MwWeather::FResult& R, const TSharedPtr<FJsonObject>& Case)
	{
		CheckWeatherVec(T, What, R.Sky, Case, TEXT("sky"));
		CheckWeatherVec(T, What, R.Fog, Case, TEXT("fog"));
		CheckWeatherVec(T, What, R.Ambient, Case, TEXT("ambient"));
		CheckWeatherVec(T, What, R.Sun, Case, TEXT("sun"));
		CheckWeatherVec(T, What, R.SunDisc, Case, TEXT("sun_disc"));
		T.TestEqual(What + TEXT(" sun_disc_alpha"), R.SunDiscAlpha, Case->GetNumberField(TEXT("sun_disc_alpha")), WeatherTol);
		T.TestEqual(What + TEXT(" fog_depth"), R.FogDepth, Case->GetNumberField(TEXT("fog_depth")), WeatherTol);
		T.TestEqual(What + TEXT(" night_fade"), R.NightFade, Case->GetNumberField(TEXT("night_fade")), WeatherTol);
		T.TestEqual(What + TEXT(" night"), R.bNight, Case->GetBoolField(TEXT("night")));
		T.TestEqual(What + TEXT(" cloud_texture"), R.CloudTexture, Case->GetStringField(TEXT("cloud_texture")));
		T.TestEqual(What + TEXT(" next_cloud_texture"), R.NextCloudTexture, Case->GetStringField(TEXT("next_cloud_texture")));
		T.TestEqual(What + TEXT(" cloud_blend_factor"), R.CloudBlendFactor, Case->GetNumberField(TEXT("cloud_blend_factor")), WeatherTol);
		T.TestEqual(What + TEXT(" cloud_speed"), R.CloudSpeed, Case->GetNumberField(TEXT("cloud_speed")), WeatherTol);
		T.TestEqual(What + TEXT(" glare_view"), R.GlareView, Case->GetNumberField(TEXT("glare_view")), WeatherTol);
		T.TestEqual(What + TEXT(" wind_speed"), R.WindSpeed, Case->GetNumberField(TEXT("wind_speed")), WeatherTol);
		T.TestEqual(What + TEXT(" distant_fog_factor"), R.DistantFogFactor, Case->GetNumberField(TEXT("distant_fog_factor")), WeatherTol);
		T.TestEqual(What + TEXT(" distant_fog_offset"), R.DistantFogOffset, Case->GetNumberField(TEXT("distant_fog_offset")), WeatherTol);
	}
}

bool FMwWeatherTest::RunTest(const FString&)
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
	const MwWeather::FTimes Times = MwWeather::TimesOf(Settings);
	const TArray<MwWeather::FWeather> Table = MwWeather::TableOf(Settings);

	const TSharedPtr<FJsonObject> T = Json->GetObjectField(TEXT("times"));
	TestEqual(TEXT("night_start"), Times.NightStart, T->GetNumberField(TEXT("night_start")), WeatherTol);
	TestEqual(TEXT("night_end"), Times.NightEnd, T->GetNumberField(TEXT("night_end")), WeatherTol);
	TestEqual(TEXT("day_start"), Times.DayStart, T->GetNumberField(TEXT("day_start")), WeatherTol);
	TestEqual(TEXT("day_end"), Times.DayEnd, T->GetNumberField(TEXT("day_end")), WeatherTol);
	TestEqual(TEXT("hours_between_weather_changes"), Times.HoursBetweenWeatherChanges, T->GetNumberField(TEXT("hours_between_weather_changes")), WeatherTol);
	const TCHAR* const Kinds[5] = {TEXT("Sky"), TEXT("Ambient"), TEXT("Fog"), TEXT("Sun"), TEXT("Stars")};
	for (int32 I = 0; I < 5; ++I)
	{
		const TSharedPtr<FJsonObject> K = T->GetObjectField(TEXT("transitions"))->GetObjectField(Kinds[I]);
		TestEqual(FString(Kinds[I]) + TEXT(" pre_sunrise"), Times.Transitions[I].PreSunrise, K->GetNumberField(TEXT("pre_sunrise")), WeatherTol);
		TestEqual(FString(Kinds[I]) + TEXT(" post_sunrise"), Times.Transitions[I].PostSunrise, K->GetNumberField(TEXT("post_sunrise")), WeatherTol);
		TestEqual(FString(Kinds[I]) + TEXT(" pre_sunset"), Times.Transitions[I].PreSunset, K->GetNumberField(TEXT("pre_sunset")), WeatherTol);
		TestEqual(FString(Kinds[I]) + TEXT(" post_sunset"), Times.Transitions[I].PostSunset, K->GetNumberField(TEXT("post_sunset")), WeatherTol);
	}

	const TArray<TSharedPtr<FJsonValue>>& Weathers = Json->GetArrayField(TEXT("weathers"));
	if (!TestEqual(TEXT("weather count"), Table.Num(), Weathers.Num()) || !TestEqual(TEXT("ten weathers"), Table.Num(), MwWeather::Count))
	{
		return false;
	}
	for (int32 I = 0; I < Table.Num(); ++I)
	{
		const TSharedPtr<FJsonObject> W = Weathers[I]->AsObject();
		TestEqual(FString::Printf(TEXT("weather %d name"), I), Table[I].Name, W->GetStringField(TEXT("name")));
		TestEqual(Table[I].Name + TEXT(" transition_delta"), Table[I].TransitionDelta, W->GetNumberField(TEXT("transition_delta")), WeatherTol);
		TestEqual(Table[I].Name + TEXT(" clouds_maximum_percent"), Table[I].CloudsMaximumPercent, W->GetNumberField(TEXT("clouds_maximum_percent")), WeatherTol);
	}

	const TArray<TSharedPtr<FJsonValue>>& Results = Json->GetArrayField(TEXT("results"));
	TestTrue(TEXT("results not empty"), Results.Num() >= MwWeather::Count * 8);
	for (const TSharedPtr<FJsonValue>& Value : Results)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const int32 Id = Case->GetIntegerField(TEXT("weather"));
		const double Hour = Case->GetNumberField(TEXT("hour"));
		CheckWeatherResult(*this, FString::Printf(TEXT("%s h=%g"), *Table[Id].Name, Hour), MwWeather::ResultOf(Table, Times, Id, Hour), Case);
	}

	const TArray<TSharedPtr<FJsonValue>>& Transitions = Json->GetArrayField(TEXT("transitions"));
	TestTrue(TEXT("transitions not empty"), Transitions.Num() > 0);
	for (const TSharedPtr<FJsonValue>& Value : Transitions)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const int32 Current = Case->GetIntegerField(TEXT("current"));
		const int32 Next = Case->GetIntegerField(TEXT("next"));
		const double Factor = Case->GetNumberField(TEXT("factor"));
		const double Hour = Case->GetNumberField(TEXT("hour"));
		CheckWeatherResult(*this, FString::Printf(TEXT("%d->%d f=%g h=%g"), Current, Next, Factor, Hour),
			MwWeather::TransitionResultOf(Table, Times, Current, Next, Factor, Hour), Case);
	}

	const TArray<TSharedPtr<FJsonValue>>& Suns = Json->GetArrayField(TEXT("sun"));
	TestTrue(TEXT("sun not empty"), Suns.Num() > 0);
	for (const TSharedPtr<FJsonValue>& Value : Suns)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const double Hour = Case->GetNumberField(TEXT("hour"));
		const MwWeather::FSun Sun = MwWeather::SunOf(Times, Hour);
		const FString What = FString::Printf(TEXT("sun h=%g"), Hour);
		CheckWeatherVec(*this, What, Sun.Position, Case, TEXT("position"));
		TestEqual(What + TEXT(" is_night"), Sun.bNight, Case->GetBoolField(TEXT("is_night")));
		TestEqual(What + TEXT(" disc_visible"), Sun.bDiscVisible, Case->GetBoolField(TEXT("disc_visible")));
		TestEqual(What + TEXT(" glare_fade"), Sun.GlareFade, Case->GetNumberField(TEXT("glare_fade")), WeatherTol);
	}

	const TArray<TSharedPtr<FJsonValue>>& Chooses = Json->GetArrayField(TEXT("choose"));
	TestTrue(TEXT("choose not empty"), Chooses.Num() > 0);
	for (const TSharedPtr<FJsonValue>& Value : Chooses)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		TArray<int32> Chances;
		for (const TSharedPtr<FJsonValue>& Chance : Case->GetArrayField(TEXT("chances")))
		{
			Chances.Add(static_cast<int32>(Chance->AsNumber()));
		}
		const int32 Roll = Case->GetIntegerField(TEXT("roll"));
		TestEqual(FString::Printf(TEXT("choose first=%d roll=%d"), Chances[0], Roll), MwWeather::Choose(Chances, Roll), Case->GetIntegerField(TEXT("weather")));
	}

	const TArray<TSharedPtr<FJsonValue>>& Steps = Json->GetArrayField(TEXT("steps"));
	TestTrue(TEXT("steps not empty"), Steps.Num() > 0);
	MwWeather::FState State;
	int32 Index = 0;
	for (const TSharedPtr<FJsonValue>& Value : Steps)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		if (Case->GetStringField(TEXT("op")) == TEXT("add"))
		{
			State = MwWeather::AddTransition(State, Case->GetIntegerField(TEXT("arg")));
		}
		else
		{
			State = MwWeather::StepTransition(State, Table, Case->GetNumberField(TEXT("arg")));
		}
		const TSharedPtr<FJsonObject> Expected = Case->GetObjectField(TEXT("state"));
		const FString What = FString::Printf(TEXT("step %d"), Index++);
		TestEqual(What + TEXT(" current"), State.Current, Expected->GetIntegerField(TEXT("current")));
		TestEqual(What + TEXT(" next"), State.Next, Expected->GetIntegerField(TEXT("next")));
		TestEqual(What + TEXT(" queued"), State.Queued, Expected->GetIntegerField(TEXT("queued")));
		TestEqual(What + TEXT(" factor"), State.Factor, Expected->GetNumberField(TEXT("factor")), WeatherTol);
		CheckWeatherResult(*this, What, MwWeather::StateResultOf(Table, Times, State, 12.0), Case->GetObjectField(TEXT("result")));
	}
	return true;
}
