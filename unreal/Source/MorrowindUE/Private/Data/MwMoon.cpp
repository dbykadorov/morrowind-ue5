#include "Data/MwMoon.h"

namespace
{
	// The start date of the game is 16 Last Seed.
	double MoonRiseHour(const MwMoon::FSettings& Moon, int32 DaysPassed)
	{
		return Moon.DailyIncrement + FMath::Fmod(static_cast<double>(DaysPassed - 1 + 16) * Moon.DailyIncrement, 24.0);
	}

	double MoonRotation(const MwMoon::FSettings& Moon, double Hours)
	{
		return 15.0 * Moon.Speed * Hours;
	}
}

namespace MwMoon
{
	FSettings SettingsOf(const FMwFallback& Settings, const FString& Name)
	{
		FSettings Out;
		Out.FadeInStart = MwFallback::GetFloat(Settings, FString::Printf(TEXT("Moons_%s_Fade_In_Start"), *Name));
		Out.FadeInFinish = MwFallback::GetFloat(Settings, FString::Printf(TEXT("Moons_%s_Fade_In_Finish"), *Name));
		Out.FadeOutStart = MwFallback::GetFloat(Settings, FString::Printf(TEXT("Moons_%s_Fade_Out_Start"), *Name));
		Out.FadeOutFinish = MwFallback::GetFloat(Settings, FString::Printf(TEXT("Moons_%s_Fade_Out_Finish"), *Name));
		Out.AxisOffset = MwFallback::GetFloat(Settings, FString::Printf(TEXT("Moons_%s_Axis_Offset"), *Name));
		// A moon must be able to cross the sky within a day.
		Out.Speed = FMath::Min(MwFallback::GetFloat(Settings, FString::Printf(TEXT("Moons_%s_Speed"), *Name)), 180.0 / 23.0);
		Out.DailyIncrement = MwFallback::GetFloat(Settings, FString::Printf(TEXT("Moons_%s_Daily_Increment"), *Name));
		Out.FadeStartAngle = MwFallback::GetFloat(Settings, FString::Printf(TEXT("Moons_%s_Fade_Start_Angle"), *Name));
		Out.FadeEndAngle = MwFallback::GetFloat(Settings, FString::Printf(TEXT("Moons_%s_Fade_End_Angle"), *Name));
		Out.ShadowEarlyFadeAngle = MwFallback::GetFloat(Settings, FString::Printf(TEXT("Moons_%s_Moon_Shadow_Early_Fade_Angle"), *Name));
		return Out;
	}

	FState StateOf(const FSettings& Moon, int32 DaysPassed, double Hour)
	{
		FState Out;

		const double RiseToday = MoonRiseHour(Moon, DaysPassed);
		double Angle = 0.0;
		if (Hour < RiseToday)
		{
			const double RiseYesterday = MoonRiseHour(Moon, DaysPassed - 1);
			if (RiseYesterday < 24.0)
			{
				const double AngleYesterday = MoonRotation(Moon, 24.0 - RiseYesterday);
				if (AngleYesterday < 180.0)
				{
					Angle = MoonRotation(Moon, Hour) + AngleYesterday;
				}
			}
		}
		else
		{
			Angle = MoonRotation(Moon, Hour - RiseToday);
		}
		if (Angle >= 180.0)
		{
			Angle = 0.0;
		}

		// A three day phase cycle; before today's rise the moon still shows yesterday's phase.
		Out.Phase = (DaysPassed / 3) % 8;
		if (Hour >= RiseToday)
		{
			Out.Phase = ((DaysPassed + 1) / 3) % 8;
		}

		const double FadeStart = Moon.FadeStartAngle;
		const double FadeEnd = Moon.FadeEndAngle;
		const double FadeAngle = FadeStart - FadeEnd;
		const double FadeEnd2 = 180.0 - FadeEnd;
		const double FadeStart2 = 180.0 - FadeStart;
		if (FadeEnd <= Angle && Angle < FadeStart)
		{
			Out.ShadowBlend = (Angle - FadeEnd) / FadeAngle;
		}
		else if (FadeStart <= Angle && Angle < FadeStart2)
		{
			Out.ShadowBlend = 1.0;
		}
		else if (FadeStart2 <= Angle && Angle < FadeEnd2)
		{
			Out.ShadowBlend = (FadeEnd2 - Angle) / FadeAngle;
		}
		else
		{
			Out.ShadowBlend = 0.0;
		}

		double HourlyAlpha;
		if (Moon.FadeOutStart <= Hour && Hour < Moon.FadeOutFinish)
		{
			HourlyAlpha = (Moon.FadeOutFinish - Hour) / (Moon.FadeOutFinish - Moon.FadeOutStart);
		}
		else if (Moon.FadeOutFinish <= Hour && Hour < Moon.FadeInStart)
		{
			HourlyAlpha = 0.0;
		}
		else if (Moon.FadeInStart <= Hour && Hour < Moon.FadeInFinish)
		{
			HourlyAlpha = (Hour - Moon.FadeInStart) / (Moon.FadeInFinish - Moon.FadeInStart);
		}
		else
		{
			HourlyAlpha = 1.0;
		}

		const double Early = Moon.ShadowEarlyFadeAngle;
		const double Early1 = FadeEnd - Early;
		const double Early2 = FadeEnd2 + Early;
		double EarlyAlpha;
		if (Early1 <= Angle && Angle < FadeEnd)
		{
			EarlyAlpha = (Angle - Early1) / Early;
		}
		else if (FadeEnd <= Angle && Angle < FadeEnd2)
		{
			EarlyAlpha = 1.0;
		}
		else if (FadeEnd2 <= Angle && Angle < Early2)
		{
			EarlyAlpha = (Early2 - Angle) / Early;
		}
		else
		{
			EarlyAlpha = 0.0;
		}

		Out.Angle = Angle;
		Out.AxisOffset = Moon.AxisOffset;
		Out.Alpha = EarlyAlpha * HourlyAlpha;
		return Out;
	}
}
