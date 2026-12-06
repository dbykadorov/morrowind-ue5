#include "Data/MwSkyRules.h"

namespace
{
	// Moon phases in id order (the phase number of weather.moon_state).
	const TArray<FString>& SkyRulesPhaseNames()
	{
		static const TArray<FString> SkyRulesPhases = {
			TEXT("full"), TEXT("three_wan"), TEXT("half_wan"), TEXT("one_wan"),
			TEXT("new"), TEXT("one_wax"), TEXT("half_wax"), TEXT("three_wax"),
		};
		return SkyRulesPhases;
	}

	// The lower-cased names of the two moons.
	const TArray<FString>& SkyRulesMoonNames()
	{
		static const TArray<FString> SkyRulesMoons = {TEXT("masser"), TEXT("secunda")};
		return SkyRulesMoons;
	}
}

double MwSkyRules::VertexAlpha(EMesh Kind, int32 Index, TOptional<double> OriginalRed)
{
	switch (Kind)
	{
	case EMesh::Atmosphere:
		// Every second vertex is on the bottom row.
		return (Index % 2) == 0 ? 1.0 : 0.0;
	case EMesh::Clouds:
		if (Index >= 49 && Index <= 64)
		{
			return 0.0;
		}
		if (Index >= 33 && Index <= 48)
		{
			return 0.25098;
		}
		return 1.0;
	case EMesh::Stars:
		if (!OriginalRed.IsSet())
		{
			// The mesh has no vertex colours.
			return 1.0;
		}
		return OriginalRed.GetValue() == 1.0 ? 1.0 : 0.0;
	}
	// Python raises ValueError for an unknown kind; there is no alpha to answer with.
	return 0.0;
}

FString MwSkyRules::MoonTexture(const FString& Moon, int32 Phase)
{
	const FString Lower = Moon.ToLower();
	if (!SkyRulesMoonNames().Contains(Lower))
	{
		return FString();
	}
	if (Phase < 0 || Phase > 7)
	{
		return FString();
	}
	return FString::Printf(TEXT("textures/tx_%s_%s.dds"), *Lower, *SkyRulesPhaseNames()[Phase]);
}

FString MwSkyRules::MoonCircleTexture(const FString& Moon)
{
	const FString Lower = Moon.ToLower();
	if (Lower == TEXT("masser"))
	{
		return TEXT("textures/tx_mooncircle_full_m.dds");
	}
	if (Lower == TEXT("secunda"))
	{
		return TEXT("textures/tx_mooncircle_full_s.dds");
	}
	return FString();
}

FVector MwSkyRules::MoonDirection(double AngleDeg, double AxisOffsetDeg)
{
	const double A = FMath::DegreesToRadians(AngleDeg);
	const double B = FMath::DegreesToRadians(AxisOffsetDeg);
	// (0, 1, 0) turned around X by a, then around Z by b.
	return FVector(-FMath::Cos(A) * FMath::Sin(B), FMath::Cos(A) * FMath::Cos(B), FMath::Sin(A));
}

double MwSkyRules::MoonSize(double SizeSetting)
{
	return BodySize * SizeSetting / 125.0;
}

double MwSkyRules::BodyAngularSizeDeg(double Size)
{
	return FMath::RadiansToDegrees(2.0 * FMath::Atan(Size / 2.0 / BodyDistance));
}

double MwSkyRules::CloudScroll(double Timer, double RealSeconds, double CloudSpeed)
{
	return Timer + RealSeconds * CloudSpeed * 0.003;
}

double MwSkyRules::StarsRoll(double RollRad, double RealSeconds, double Timescale)
{
	return RollRad + Timescale * RealSeconds * 2.0 * UE_DOUBLE_PI / (3600.0 * 96.0);
}

FVector MwSkyRules::CloudColor(const FVector& Fog)
{
	return FVector(Fog.X + 0.13, Fog.Y + 0.13, Fog.Z + 0.13);
}
