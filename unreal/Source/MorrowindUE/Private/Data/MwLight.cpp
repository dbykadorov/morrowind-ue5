#include "Data/MwLight.h"
#include "Algo/StableSort.h"

namespace
{
	// Constants and formulas follow tools/tes3tool/lights.py, which names the OpenMW source line of each.
	constexpr double LinearValue = 3.0;

	double QuickStep(double X)
	{
		X = FMath::Clamp(X, 0.0, 1.0);
		X = 1.0 - X * X;
		return 1.0 - X * X;
	}

	// 0 steady, else the winning flag: later flags override earlier ones.
	uint32 LightType(uint32 Flags)
	{
		uint32 Kind = 0;
		for (const uint32 Bit : {MwLight::Flicker, MwLight::FlickerSlow, MwLight::Pulse, MwLight::PulseSlow})
		{
			if (Flags & Bit)
			{
				Kind = Bit;
			}
		}
		return Kind;
	}
}

FVector3d MwLight::Attenuation(double Radius)
{
	// Linear only, method 1: value / radius; a zero radius gives 0.01.
	return FVector3d(0.0, Radius != 0.0 ? LinearValue / Radius : 0.01, 0.0);
}

double MwLight::IntensityAt(double Radius, double Distance)
{
	if (Radius <= 0.0 || Distance > Radius * CutoffRadiusFactor)
	{
		return 0.0;
	}
	const FVector3d A = Attenuation(Radius);
	const double Denominator = A.X + A.Y * Distance + A.Z * Distance * Distance;
	const double Illumination = Denominator <= 0.0 ? 1.0 : FMath::Clamp(1.0 / Denominator, 0.0, 1.0);
	return Illumination * (1.0 - QuickStep(Distance / Radius - 1.0));
}

MwLight::FFlicker::FFlicker(uint32 Flags, double InPhase)
	: Kind(LightType(Flags))
	, Phase(FMath::IsFinite(InPhase) ? InPhase - FMath::FloorToDouble(InPhase) : 0.0)
{
}

double MwLight::FFlicker::Advance(double TimeS)
{
	if (FMath::IsFinite(TimeS) && TimeS > Time)
	{
		Time = TimeS;
	}
	if (Kind == 0)
	{
		return 1.0;
	}
	const bool bSlow = Kind == FlickerSlow || Kind == PulseSlow;
	const double T = FMath::Fmod(Time * (bSlow ? 0.5 : 1.0), 10.0);
	if (Kind == Flicker || Kind == FlickerSlow)
	{
		return 0.82 + 0.11 * FMath::Cos(UE_DOUBLE_PI * 2.0 * (1.7 * T + Phase))
			+ 0.06 * FMath::Cos(UE_DOUBLE_PI * 2.0 * (3.7 * T + 2.0 * Phase + 0.17))
			+ 0.03 * FMath::Cos(UE_DOUBLE_PI * 2.0 * (7.3 * T + 3.0 * Phase + 0.41));
	}
	return 0.80 + 0.20 * FMath::Cos(UE_DOUBLE_PI * 2.0 * (T + Phase));
}

double MwLight::Brightness(uint32 Flags, double TimeS, double Phase)
{
	return FFlicker(Flags, Phase).Advance(TimeS);
}

MwLight::FFalloffFit MwLight::FalloffFor(double Radius, double Exponent)
{
	constexpr int32 Points = 16;
	const double Cutoff = Radius * CutoffRadiusFactor;
	double Target[Points], Curve[Points];
	double Dot = 0.0, Norm = 0.0;
	for (int32 Index = 0; Index < Points; ++Index)
	{
		// Midpoints of 16 equal steps over (0, cutoff): the UE curve is 1 at 0 and 0 at the cutoff anyway.
		const double X = (Index + 0.5) / Points;
		Target[Index] = IntensityAt(Radius, X * Cutoff);
		Curve[Index] = FMath::Pow(1.0 - X * X, Exponent);
		Dot += Target[Index] * Curve[Index];
		Norm += Curve[Index] * Curve[Index];
	}
	FFalloffFit Fit;
	Fit.Exponent = Exponent;
	Fit.Intensity = Norm > 0.0 ? Dot / Norm : 0.0;
	for (int32 Index = 0; Index < Points; ++Index)
	{
		Fit.Error += FMath::Square(Fit.Intensity * Curve[Index] - Target[Index]);
	}
	return Fit;
}

MwLight::FFalloffFit MwLight::FitFalloff(double Radius)
{
	constexpr double Step = 0.025;
	constexpr int32 Steps = 640; // up to 16
	FFalloffFit Best = FalloffFor(Radius, Step);
	for (int32 Index = 2; Index <= Steps; ++Index)
	{
		const FFalloffFit Fit = FalloffFor(Radius, Index * Step);
		if (Fit.Error < Best.Error)
		{
			Best = Fit;
		}
	}
	return Best;
}

double MwLight::PhaseOf(const FString& CellKey, const FString& RefId)
{
	return static_cast<double>(FCrc::StrCrc32(*(CellKey + TEXT("|") + RefId))) / 4294967296.0;
}

TArray<int32> MwLight::NearestLights(TConstArrayView<FVector> Positions, const FVector& From, int32 Max)
{
	TArray<int32> Order;
	Order.Reserve(Positions.Num());
	for (int32 Index = 0; Index < Positions.Num(); ++Index)
	{
		Order.Add(Index);
	}
	Algo::StableSortBy(Order, [&](int32 Index) { return FVector::DistSquared(Positions[Index], From); });
	if (Max >= 0 && Order.Num() > Max)
	{
		Order.SetNum(Max);
	}
	return Order;
}
