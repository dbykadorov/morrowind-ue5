#include "Data/MwGameTime.h"

namespace
{
	// Days per month, month is 0-based.
	const int32 GameTimeMonthDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
}

FMwGameTime MwAdvanceGameTime(const FMwGameTime& Time, double RealSeconds, double Timescale)
{
	FMwGameTime Out = Time;
	Out.Hour += RealSeconds * Timescale / 3600.0;
	while (Out.Hour >= 24.0)
	{
		Out.Hour -= 24.0;
		Out.DaysPassed += 1;
		Out.Day += 1;
		if (Out.Day > GameTimeMonthDays[Out.Month % 12])
		{
			Out.Day = 1;
			Out.Month += 1;
			if (Out.Month > 11)
			{
				Out.Month = 0;
				Out.Year += 1;
			}
		}
	}
	return Out;
}
