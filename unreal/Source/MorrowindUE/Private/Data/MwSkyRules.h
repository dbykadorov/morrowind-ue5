#pragma once

#include "CoreMinimal.h"

// Rules of how Morrowind's sky is drawn, after OpenMW (tools/tes3tool/sky_rules.py, tag openmw-0.48.0).
namespace MwSkyRules
{
	enum class EMesh : uint8 { Atmosphere, Clouds, Stars };

	// The sun and the moons are quads this far from the camera, in sky units.
	constexpr double BodyDistance = 1000.0;
	// The side of the sun's quad, in sky units; a moon's is this times its size setting / 125.
	constexpr double BodySize = 450.0;

	// The alpha of vertex number Index of a sky mesh; OriginalRed is the red of the vertex colour of a star mesh
	// that has vertex colours.
	double VertexAlpha(EMesh Kind, int32 Index, TOptional<double> OriginalRed = TOptional<double>());
	// "textures/tx_<moon>_<phase>.dds" for "Masser" or "Secunda" (any case) and a phase 0..7; empty otherwise.
	FString MoonTexture(const FString& Moon, int32 Phase);
	// The texture of the disc of a moon; empty for an unknown moon.
	FString MoonCircleTexture(const FString& Moon);
	// The unit vector towards a moon in Morrowind axes (x east, y north, z up).
	FVector MoonDirection(double AngleDeg, double AxisOffsetDeg);
	double MoonSize(double SizeSetting);
	// The angle a quad of side Size at BodyDistance covers, degrees.
	double BodyAngularSizeDeg(double Size);
	// The cloud animation timer after real seconds (the V texture coordinate is shifted by minus it).
	double CloudScroll(double Timer, double RealSeconds, double CloudSpeed);
	// The roll of the star dome around the up axis after real seconds, radians.
	double StarsRoll(double RollRad, double RealSeconds, double Timescale);
	// Each fog component plus 0.13, not clamped.
	FVector CloudColor(const FVector& Fog);
}
