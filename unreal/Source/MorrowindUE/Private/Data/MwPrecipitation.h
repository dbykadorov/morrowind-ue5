#pragma once

#include "CoreMinimal.h"
#include "Data/MwWeather.h"

// The precipitation, wind and storm direction of the weather, after OpenMW 0.48 (tools/tes3tool/weather.py,
// apps/openmw/mwworld/weather.cpp). Rain falls in the box of sky.cpp around the camera; the storm meshes of
// ash, blight, snow and blizzard turn with the storm direction.

namespace MwPrecipitation
{
	// What the precipitation of a weather shows (WeatherManager::calculateResult and calculateTransitionResult).
	struct FResult
	{
		// A wind speed above fStromWindSpeed makes a storm.
		bool bIsStorm = false;
		FString ParticleEffect;
		bool bRainEffect = false;
		// Weather_Precip_Gravity: how fast a drop falls.
		double RainSpeed = 0.0;
		double RainEntranceSpeed = 0.0;
		double RainMaxRaindrops = 0.0;
		double RainDiameter = 0.0;
		double RainMinHeight = 0.0;
		double RainMaxHeight = 0.0;
		// How far the precipitation has come during the transition of the weather, 1 when it is full.
		double Alpha = 1.0;
	};

	FResult Of(TConstArrayView<MwWeather::FWeather> Table, int32 Id, double RainSpeed, double StormWindSpeed);
	// Factor 0 is the current weather, 1 the next one.
	FResult TransitionOf(TConstArrayView<MwWeather::FWeather> Table, int32 CurrentId, int32 NextId, double Factor,
		double RainSpeed, double StormWindSpeed);
	// The precipitation of the weather state: Of when nothing is transitioning.
	FResult StateOf(TConstArrayView<MwWeather::FWeather> Table, const MwWeather::FState& State, double RainSpeed,
		double StormWindSpeed);

	// Raindrops born per second (sky.cpp createRain).
	double RainRate(double MaxRaindrops, double EntranceSpeed);
	// The box the rain falls in: the diameter wide, the middle of the heights high.
	FVector3f RainRange(double Diameter, double MinHeight, double MaxHeight);
	// The velocity of a drop and its tilt, by the wind (sky.cpp updateRainParameters).
	void RainVelocity(double WindSpeed, double RainSpeed, FVector3f& OutVelocity, float& OutAngle);
	// The alpha of a particle effect; rain is dimmed by 0.6.
	double ParticleAlpha(double Alpha, bool bRain);
	// Fold a position that left the box -Range/2..Range/2 back into it, per axis (sky.cpp WrapAroundOperator).
	// FMath::Fmod keeps the sign of the dividend, as C's fmod does, so the two folds are not symmetric.
	FVector3f WrapAround(const FVector3f& Position, const FVector3f& Range);
	// The direction of a storm: from Red Mountain to the player for ash and blight, (0,1,0) otherwise.
	FVector3f StormDirection(const FString& ParticleEffect, double PlayerX, double PlayerY);
	// The wind speed the wind tries to reach (calculateWindSpeed).
	double WindTarget(double BaseWindSpeed);
	// The wind speed after one update; Roll is the random value in 0..1 the caller drew.
	double WindStep(double BaseWindSpeed, bool bHasRain, double CurrentSpeed, double Roll);
	// The attitude of the storm mesh (sky.cpp): the shortest rotation from (0,1,0) to Direction, from (-1,0,0)
	// to Direction for a blizzard. A zero Direction gives the identity.
	FQuat4f StormAttitude(bool bBlizzard, const FVector3f& Direction);
}
