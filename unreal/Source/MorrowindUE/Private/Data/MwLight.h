#pragma once

#include "CoreMinimal.h"

// OpenMW light rules (tools/tes3tool/lights.py, tag openmw-0.48.0): attenuation and falloff.
// Flicker and pulse are the project's procedural animation, not OpenMW settings.
namespace MwLight
{
	// LIGH flag bits (tools/tes3tool/esm_reader.py LIGHT_FLAGS).
	constexpr uint32 Negative = 0x04;
	constexpr uint32 Flicker = 0x08;
	constexpr uint32 OffByDefault = 0x20;
	constexpr uint32 FlickerSlow = 0x40;
	constexpr uint32 Pulse = 0x80;
	constexpr uint32 PulseSlow = 0x100;

	// The shader drops a light beyond 2 * radius.
	constexpr double CutoffRadiusFactor = 2.0;
	// Flicker and pulse never leave [0, 1.1].
	constexpr double MaxBrightness = 1.1;

	// (constant, linear, quadratic) for a light radius in Morrowind units; default Morrowind.ini settings.
	FVector3d Attenuation(double Radius);
	// Share of the light's brightness at Distance (Morrowind units).
	double IntensityAt(double Radius, double Distance);
	// Incremental flicker/pulse state of one light: the project supplies one constant-cost sample at the latest time.
	// Time never runs backwards: an earlier or non-finite time leaves the state unchanged.
	struct FFlicker
	{
		FFlicker(uint32 Flags, double InPhase);
		// Brightness multiplier at TimeS seconds after the light appeared.
		double Advance(double TimeS);

		uint32 Kind = 0;

	private:
		double Phase = 0.0; // fractional phase in [0, 1)
		double Time = 0.0;  // latest finite nonnegative time seen
	};

	// UE's falloff without inverse squares: Intensity * (1 - (d / R)^2)^Exponent, R = CutoffRadiusFactor * radius.
	struct FFalloffFit
	{
		double Exponent = 0.0;
		double Intensity = 0.0;
		double Error = 0.0; // sum of squared differences to IntensityAt on the fit points
	};
	// The least-squares Intensity for this Exponent on 16 points over (0, R).
	FFalloffFit FalloffFor(double Radius, double Exponent);
	// The exponent of the grid 0.025, 0.05, ... 16 with the least error, and its Intensity.
	FFalloffFit FitFalloff(double Radius);
	// Flicker phase of a reference in [0, 1): lights do not flicker in sync. CellKey ("x,y" or the interior
	// file) is part of the hash: ref numbers repeat across cells.
	double PhaseOf(const FString& CellKey, const FString& RefId);
	// The shadow policy: indices of the Max positions nearest to From, nearest first, equal distances by index;
	// all of them for Max < 0.
	TArray<int32> NearestLights(TConstArrayView<FVector> Positions, const FVector& From, int32 Max);

	// Reference: the same value as FFlicker at the latest time. The project supplies one constant-cost sample
	// at the latest time; this replay is for tests.
	// Flicker or pulse multiplier TimeS seconds after the light appeared. Phase in [0, 1) seeds the light's
	// oscillation; the same arguments always give the same value.
	double Brightness(uint32 Flags, double TimeS, double Phase);
}
