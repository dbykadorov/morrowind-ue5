#pragma once

#include "CoreMinimal.h"
#include "Data/MwFallback.h"

// The moons of Morrowind after OpenMW (tools/tes3tool/weather.py moon_state).
namespace MwMoon
{
	struct FSettings
	{
		double FadeInStart = 0.0;
		double FadeInFinish = 0.0;
		double FadeOutStart = 0.0;
		double FadeOutFinish = 0.0;
		double AxisOffset = 0.0;
		double Speed = 0.0;
		double DailyIncrement = 0.0;
		double FadeStartAngle = 0.0;
		double FadeEndAngle = 0.0;
		double ShadowEarlyFadeAngle = 0.0;
	};

	struct FState
	{
		// Degrees above the horizon it rises from, 0..180.
		double Angle = 0.0;
		double AxisOffset = 0.0;
		// 0..7.
		int32 Phase = 0;
		double ShadowBlend = 0.0;
		double Alpha = 0.0;
	};

	// Name is "Masser" or "Secunda".
	FSettings SettingsOf(const FMwFallback& Settings, const FString& Name);
	FState StateOf(const FSettings& Moon, int32 DaysPassed, double Hour);
}
