#pragma once

#include "CoreMinimal.h"

// Game time of Morrowind (tools/tes3tool/weather.py advance_time).
struct FMwGameTime
{
	double Hour = 0.0;
	// 1-based.
	int32 Day = 1;
	// 0-based: 7 is Last Seed.
	int32 Month = 0;
	int32 Year = 0;
	int32 DaysPassed = 0;
};

// Game time after real seconds: Timescale game seconds pass per real second.
FMwGameTime MwAdvanceGameTime(const FMwGameTime& Time, double RealSeconds, double Timescale);
