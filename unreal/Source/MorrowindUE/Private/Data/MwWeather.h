#pragma once

#include "CoreMinimal.h"
#include "Data/MwFallback.h"

// Weather and time of day of Morrowind after OpenMW (tools/tes3tool/weather.py, tag openmw-0.48.0). Colours are
// (r, g, b) in 0..1. Not carried over: thunder and sounds. Precipitation, wind and the storm direction are in
// Data/MwPrecipitation.h.
namespace MwWeather
{
	constexpr int32 Count = 10;
	constexpr int32 None = -1;

	// What changes over the day, each with its own offsets around sunrise and sunset.
	enum class EKind : uint8 { Sky, Ambient, Fog, Sun, Stars };

	struct FTransitionTimes
	{
		double PreSunrise = 0.0;
		double PostSunrise = 0.0;
		double PreSunset = 0.0;
		double PostSunset = 0.0;
	};

	// Hours of the day phases.
	struct FTimes
	{
		double SunriseTime = 0.0;
		double SunsetTime = 0.0;
		double SunriseDuration = 0.0;
		double SunsetDuration = 0.0;
		double NightStart = 0.0;
		double NightEnd = 0.0;
		double DayStart = 0.0;
		double DayEnd = 0.0;
		double HoursBetweenWeatherChanges = 0.0;
		double StarsPostSunsetStart = 0.0;
		double StarsFadingDuration = 0.0;
		FTransitionTimes Transitions[5];
	};

	// Values at sunrise, day, sunset, night.
	template <typename T>
	struct TPhases
	{
		T Sunrise = T();
		T Day = T();
		T Sunset = T();
		T Night = T();
	};

	// The settings of one weather.
	struct FWeather
	{
		FString Name;
		FString CloudTexture;
		TPhases<FVector> Sky;
		TPhases<FVector> Fog;
		TPhases<FVector> Ambient;
		TPhases<FVector> Sun;
		TPhases<double> LandFogDepth;
		FVector SunDiscSunset = FVector::ZeroVector;
		double WindSpeed = 0.0;
		double CloudSpeed = 0.0;
		double GlareView = 0.0;
		// Per real second: 1 / TransitionDelta seconds turn another weather into this one.
		double TransitionDelta = 0.0;
		double CloudsMaximumPercent = 0.0;
		double DistantFogFactor = 0.0;
		double DistantFogOffset = 0.0;
		// The rain of this weather (Weather_<name>_Using_Precip and the Rain_ settings).
		bool bRainEffect = false;
		double RainEntranceSpeed = 0.0;
		double RainMaxRaindrops = 0.0;
		double RainDiameter = 0.0;
		double RainThreshold = 0.0;
		double RainMinHeight = 0.0;
		double RainMaxHeight = 0.0;
		// The particle effect mesh of the weather, empty when it has none (weather.cpp addWeather).
		FString ParticleEffect;
	};

	// What the sky and the lights show.
	struct FResult
	{
		FString CloudTexture;
		FString NextCloudTexture;
		double CloudBlendFactor = 0.0;
		double CloudSpeed = 0.0;
		double GlareView = 0.0;
		double WindSpeed = 0.0;
		bool bNight = false;
		double FogDepth = 0.0;
		FVector Fog = FVector::ZeroVector;
		FVector Ambient = FVector::ZeroVector;
		FVector Sun = FVector::ZeroVector;
		FVector Sky = FVector::ZeroVector;
		// Stars: 0 by day, 1 at night.
		double NightFade = 0.0;
		double DistantFogFactor = 0.0;
		double DistantFogOffset = 0.0;
		FVector SunDisc = FVector::OneVector;
		double SunDiscAlpha = 1.0;
	};

	struct FSun
	{
		// Towards the sun in Morrowind axes (x east, y north, z up), not normalised. At night the light comes back
		// along the same arc.
		FVector Position = FVector::UpVector;
		bool bNight = false;
		bool bDiscVisible = true;
		double GlareFade = 0.0;
	};

	// The weather now, the one it turns into and the one after that. Factor falls from 1 to 0 during a transition.
	struct FState
	{
		int32 Current = 0;
		int32 Next = None;
		int32 Queued = None;
		double Factor = 0.0;
	};

	FTimes TimesOf(const FMwFallback& Settings);
	// The ten weathers in id order.
	TArray<FWeather> TableOf(const FMwFallback& Settings);

	double Interpolate(const TPhases<double>& Values, double Hour, const FTimes& Times, EKind Kind);
	FVector Interpolate(const TPhases<FVector>& Values, double Hour, const FTimes& Times, EKind Kind);

	FResult ResultOf(TConstArrayView<FWeather> Table, const FTimes& Times, int32 WeatherId, double Hour);
	// Factor 0 is the current weather, 1 the next.
	FResult TransitionResultOf(TConstArrayView<FWeather> Table, const FTimes& Times, int32 CurrentId, int32 NextId, double Factor, double Hour);
	FResult StateResultOf(TConstArrayView<FWeather> Table, const FTimes& Times, const FState& State, double Hour);

	FSun SunOf(const FTimes& Times, double Hour);

	// The weather of a region for a roll in 1..100; 0 when the chances do not reach the roll.
	int32 Choose(TConstArrayView<int32> Chances, int32 Roll);
	// Starts turning into a weather, or queues it when a transition runs.
	FState AddTransition(const FState& State, int32 WeatherId);
	FState StepTransition(const FState& State, TConstArrayView<FWeather> Table, double RealSeconds);
}
