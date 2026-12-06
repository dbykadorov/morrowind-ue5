#pragma once

#include "CoreMinimal.h"

// Arguments of the console commands mw.time, mw.timescale and mw.weather.
namespace MwWeatherArgs
{
	// "hour=13.5" or "13.5": an hour in [0, 24). False for anything else.
	bool Hour(const FString& Arg, double& OutHour);
	// A number >= 0 (0 stops the time). False for anything else.
	bool Timescale(const FString& Arg, double& OutTimescale);
	// A weather id "0".."9" or a weather name without regard to case ("rain", "Thunderstorm"); Names are the names
	// of the weather table in id order. False for anything else.
	bool Weather(const FString& Arg, TConstArrayView<FString> Names, int32& OutId);
}
