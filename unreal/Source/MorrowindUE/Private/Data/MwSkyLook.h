#pragma once

#include "CoreMinimal.h"
#include "Data/MwWeather.h"

// The clouds of the remaster sky for a weather and an hour (runtime step 32 portion 1). No world, no rendering:
// World/MwClouds reads it every frame.
struct FMwSkyLook
{
	// The share of the sky under clouds, 0..1.
	double Cover = 0.0;
	// The extinction scale of the clouds.
	double Density = 0.0;
	// The light of the clouds from around, as a factor of the fog colour.
	double Ambient = 0.0;
	// How much of the colour of a low sun the clouds take on.
	double Glow = 0.0;
	// The extinction scale of the volumetric fog of the air outside a storm.
	double AirFog = 0.0;
	// The volumetric scattering of the sun: the strength of its rays in the fog.
	double Shaft = 0.0;
	// The colour grade of the remaster: saturation, contrast and gamma of the post process.
	double Saturation = 1.0;
	double Contrast = 1.0;
	double Gamma = 1.0;
	// The white balance in kelvin: above 6500 the picture is warmer, below it cooler.
	double WhiteTemp = 6500.0;
	// The bloom intensity.
	double Bloom = 0.0;
	// The share of the light of the remaster preset (runtime step 33, M2): 1 is the strong sun and weak sky of the preset,
	// 0 the light of classic. Night and storms keep the light of classic, so the dark sides do not go black and the
	// storm fog is not lit up.
	double Boost = 0.0;
};

namespace MwSkyLook
{
	// The table entry of a weather; an id outside 0..MwWeather::Count-1 gives the entry of Clear (0).
	MwWeather::TPhases<FMwSkyLook> PhasesOf(int32 WeatherId);
	// A + (B - A) * T for every field.
	FMwSkyLook Lerp(const FMwSkyLook& A, const FMwSkyLook& B, double T);
	// One weather at an hour: every field through MwWeather::Interpolate with EKind::Sky.
	FMwSkyLook Of(const MwWeather::FTimes& Times, int32 WeatherId, double Hour);
	// Factor 0 is the current weather, 1 the next (as MwWeather::TransitionResultOf).
	FMwSkyLook TransitionOf(const MwWeather::FTimes& Times, int32 CurrentId, int32 NextId, double Factor, double Hour);
	// As MwWeather::StateResultOf: Of when State.Next is MwWeather::None, else TransitionOf with factor 1 - State.Factor.
	FMwSkyLook StateOf(const MwWeather::FTimes& Times, const MwWeather::FState& State, double Hour);
}
