#pragma once

#include "CoreMinimal.h"
#include "Data/MwFallback.h"
#include "Dom/JsonObject.h"

// What the weather code computes on a set of settings, in the shape of tools/tes3tool/weather_dump.py dump():
// the weathers, one result per weather and hour, the sun and the two moons.
namespace MwWeatherDump
{
	TSharedRef<FJsonObject> Dump(const FMwFallback& Settings);
	// Dump() as JSON text.
	FString DumpText(const FMwFallback& Settings);
}
