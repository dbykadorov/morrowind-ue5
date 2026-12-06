#include "Data/MwWeatherArgs.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwWeatherArgsTest, "MorrowindUE.Data.WeatherArgs", MW_TEST_FLAGS)

namespace
{
	// Value the output variable keeps when a call is rejected.
	constexpr double WeatherArgsMarker = -99.0;

	void WeatherArgsHour(FAutomationTestBase& T, const FString& Arg, double Expected)
	{
		double Value = WeatherArgsMarker;
		if (!T.TestTrue(TEXT("hour ") + Arg + TEXT(" accepted"), MwWeatherArgs::Hour(Arg, Value)))
		{
			return;
		}
		T.TestEqual(TEXT("hour ") + Arg + TEXT(" value"), Value, Expected, 1e-9);
	}

	void WeatherArgsHourRejected(FAutomationTestBase& T, const FString& Arg)
	{
		double Value = WeatherArgsMarker;
		T.TestFalse(TEXT("hour ") + Arg + TEXT(" rejected"), MwWeatherArgs::Hour(Arg, Value));
		T.TestEqual(TEXT("hour ") + Arg + TEXT(" keeps the value"), Value, WeatherArgsMarker, 1e-9);
	}

	void WeatherArgsTimescale(FAutomationTestBase& T, const FString& Arg, double Expected)
	{
		double Value = WeatherArgsMarker;
		if (!T.TestTrue(TEXT("timescale ") + Arg + TEXT(" accepted"), MwWeatherArgs::Timescale(Arg, Value)))
		{
			return;
		}
		T.TestEqual(TEXT("timescale ") + Arg + TEXT(" value"), Value, Expected, 1e-9);
	}

	void WeatherArgsTimescaleRejected(FAutomationTestBase& T, const FString& Arg)
	{
		double Value = WeatherArgsMarker;
		T.TestFalse(TEXT("timescale ") + Arg + TEXT(" rejected"), MwWeatherArgs::Timescale(Arg, Value));
		T.TestEqual(TEXT("timescale ") + Arg + TEXT(" keeps the value"), Value, WeatherArgsMarker, 1e-9);
	}

	void WeatherArgsWeather(FAutomationTestBase& T, const FString& Arg, TConstArrayView<FString> Names, int32 Expected)
	{
		int32 Id = -1;
		if (!T.TestTrue(TEXT("weather ") + Arg + TEXT(" accepted"), MwWeatherArgs::Weather(Arg, Names, Id)))
		{
			return;
		}
		T.TestEqual(TEXT("weather ") + Arg + TEXT(" id"), Id, Expected);
	}

	void WeatherArgsWeatherRejected(FAutomationTestBase& T, const FString& Arg, TConstArrayView<FString> Names)
	{
		int32 Id = -1;
		T.TestFalse(TEXT("weather ") + Arg + TEXT(" rejected"), MwWeatherArgs::Weather(Arg, Names, Id));
		T.TestEqual(TEXT("weather ") + Arg + TEXT(" keeps the id"), Id, -1);
	}
}

bool FMwWeatherArgsTest::RunTest(const FString&)
{
	WeatherArgsHour(*this, TEXT("13.5"), 13.5);
	WeatherArgsHour(*this, TEXT("hour=6"), 6.0);
	WeatherArgsHour(*this, TEXT("HOUR=0"), 0.0);
	WeatherArgsHour(*this, TEXT(" 7 "), 7.0);
	WeatherArgsHourRejected(*this, TEXT("24"));
	WeatherArgsHourRejected(*this, TEXT("-1"));
	WeatherArgsHourRejected(*this, TEXT("abc"));
	WeatherArgsHourRejected(*this, TEXT(""));
	WeatherArgsHourRejected(*this, TEXT("hour="));
	WeatherArgsHourRejected(*this, TEXT("1x"));

	WeatherArgsTimescale(*this, TEXT("30"), 30.0);
	WeatherArgsTimescale(*this, TEXT("0"), 0.0);
	WeatherArgsTimescale(*this, TEXT("2.5"), 2.5);
	WeatherArgsTimescaleRejected(*this, TEXT("-1"));
	WeatherArgsTimescaleRejected(*this, TEXT("fast"));
	WeatherArgsTimescaleRejected(*this, TEXT(""));

	const TArray<FString> Names = { TEXT("Clear"), TEXT("Cloudy"), TEXT("Rain") };
	WeatherArgsWeather(*this, TEXT("0"), Names, 0);
	WeatherArgsWeather(*this, TEXT("2"), Names, 2);
	WeatherArgsWeather(*this, TEXT("rain"), Names, 2);
	WeatherArgsWeather(*this, TEXT("CLOUDY"), Names, 1);
	WeatherArgsWeatherRejected(*this, TEXT("3"), Names);
	WeatherArgsWeatherRejected(*this, TEXT("snow"), Names);
	WeatherArgsWeatherRejected(*this, TEXT(""), Names);
	WeatherArgsWeatherRejected(*this, TEXT("-1"), Names);

	return true;
}
