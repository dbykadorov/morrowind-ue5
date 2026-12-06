#include "Data/MwWeatherDump.h"

#include "Data/MwMoon.h"
#include "Data/MwWeather.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{
	// The hours and the moon days tools/tes3tool/weather_dump.py dumps, in its order.
	const double WeatherDumpHours[] = {0.0, 3.0, 5.75, 6.5, 7.25, 8.5, 12.0, 16.2, 17.5, 18.9, 19.6, 20.7, 23.0};
	const int32 WeatherDumpMoonDays[] = {0, 1, 2, 5, 17, 40};

	// A (r, g, b) as a JSON array of three numbers.
	TArray<TSharedPtr<FJsonValue>> WeatherDumpVec(const FVector& Value)
	{
		TArray<TSharedPtr<FJsonValue>> Out;
		Out.Add(MakeShared<FJsonValueNumber>(Value.X));
		Out.Add(MakeShared<FJsonValueNumber>(Value.Y));
		Out.Add(MakeShared<FJsonValueNumber>(Value.Z));
		return Out;
	}

	TSharedRef<FJsonValue> WeatherDumpWeather(const MwWeather::FWeather& Weather)
	{
		const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetStringField(TEXT("name"), Weather.Name);
		Object->SetNumberField(TEXT("transition_delta"), Weather.TransitionDelta);
		return MakeShared<FJsonValueObject>(Object);
	}

	TSharedRef<FJsonValue> WeatherDumpResult(int32 WeatherId, double Hour, const MwWeather::FResult& Result)
	{
		const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetNumberField(TEXT("weather"), WeatherId);
		Object->SetNumberField(TEXT("hour"), Hour);
		Object->SetArrayField(TEXT("sky"), WeatherDumpVec(Result.Sky));
		Object->SetArrayField(TEXT("fog"), WeatherDumpVec(Result.Fog));
		Object->SetArrayField(TEXT("ambient"), WeatherDumpVec(Result.Ambient));
		Object->SetArrayField(TEXT("sun"), WeatherDumpVec(Result.Sun));
		Object->SetArrayField(TEXT("sun_disc"), WeatherDumpVec(Result.SunDisc));
		Object->SetNumberField(TEXT("sun_disc_alpha"), Result.SunDiscAlpha);
		Object->SetNumberField(TEXT("fog_depth"), Result.FogDepth);
		Object->SetNumberField(TEXT("night_fade"), Result.NightFade);
		Object->SetBoolField(TEXT("night"), Result.bNight);
		Object->SetStringField(TEXT("cloud_texture"), Result.CloudTexture);
		Object->SetNumberField(TEXT("cloud_speed"), Result.CloudSpeed);
		Object->SetNumberField(TEXT("glare_view"), Result.GlareView);
		Object->SetNumberField(TEXT("wind_speed"), Result.WindSpeed);
		return MakeShared<FJsonValueObject>(Object);
	}

	TSharedRef<FJsonValue> WeatherDumpSun(double Hour, const MwWeather::FSun& Sun)
	{
		const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetNumberField(TEXT("hour"), Hour);
		Object->SetArrayField(TEXT("position"), WeatherDumpVec(Sun.Position));
		Object->SetBoolField(TEXT("is_night"), Sun.bNight);
		Object->SetBoolField(TEXT("disc_visible"), Sun.bDiscVisible);
		Object->SetNumberField(TEXT("glare_fade"), Sun.GlareFade);
		return MakeShared<FJsonValueObject>(Object);
	}

	TSharedRef<FJsonValue> WeatherDumpMoon(const FString& Name, int32 DaysPassed, double Hour, const MwMoon::FState& State)
	{
		const TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetStringField(TEXT("moon"), Name);
		Object->SetNumberField(TEXT("days_passed"), DaysPassed);
		Object->SetNumberField(TEXT("hour"), Hour);
		Object->SetNumberField(TEXT("angle"), State.Angle);
		Object->SetNumberField(TEXT("axis_offset"), State.AxisOffset);
		Object->SetNumberField(TEXT("phase"), State.Phase);
		Object->SetNumberField(TEXT("shadow_blend"), State.ShadowBlend);
		Object->SetNumberField(TEXT("alpha"), State.Alpha);
		return MakeShared<FJsonValueObject>(Object);
	}
}

namespace MwWeatherDump
{
	TSharedRef<FJsonObject> Dump(const FMwFallback& Settings)
	{
		const MwWeather::FTimes Times = MwWeather::TimesOf(Settings);
		const TArray<MwWeather::FWeather> Table = MwWeather::TableOf(Settings);

		TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();

		TArray<TSharedPtr<FJsonValue>> Weathers;
		for (const MwWeather::FWeather& Weather : Table)
		{
			Weathers.Add(WeatherDumpWeather(Weather));
		}
		Root->SetArrayField(TEXT("weathers"), Weathers);

		TArray<TSharedPtr<FJsonValue>> Results;
		for (int32 Index = 0; Index < Table.Num(); ++Index)
		{
			for (const double Hour : WeatherDumpHours)
			{
				Results.Add(WeatherDumpResult(Index, Hour, MwWeather::ResultOf(Table, Times, Index, Hour)));
			}
		}
		Root->SetArrayField(TEXT("results"), Results);

		TArray<TSharedPtr<FJsonValue>> Sun;
		for (const double Hour : WeatherDumpHours)
		{
			Sun.Add(WeatherDumpSun(Hour, MwWeather::SunOf(Times, Hour)));
		}
		Root->SetArrayField(TEXT("sun"), Sun);

		TArray<TSharedPtr<FJsonValue>> Moons;
		for (const TCHAR* Name : {TEXT("Masser"), TEXT("Secunda")})
		{
			const MwMoon::FSettings Moon = MwMoon::SettingsOf(Settings, Name);
			for (const int32 DaysPassed : WeatherDumpMoonDays)
			{
				for (const double Hour : WeatherDumpHours)
				{
					Moons.Add(WeatherDumpMoon(Name, DaysPassed, Hour, MwMoon::StateOf(Moon, DaysPassed, Hour)));
				}
			}
		}
		Root->SetArrayField(TEXT("moons"), Moons);

		return Root;
	}

	FString DumpText(const FMwFallback& Settings)
	{
		FString Text;
		FJsonSerializer::Serialize(Dump(Settings), TJsonWriterFactory<>::Create(&Text));
		return Text;
	}
}
