#pragma once

#include "CoreMinimal.h"
#include "Data/MwFallback.h"

// Rules of how Morrowind's sounds are played, after OpenMW (tools/tes3tool/sound_rules.py, tag openmw-0.48.0).
// Every random number is a parameter. Distances in Morrowind units.
namespace MwSoundRules
{
	// Game settings (GMST) of Morrowind.esm that scale the ranges of a sound.
	constexpr double DefaultMinDistance = 5.0;
	constexpr double DefaultMaxDistance = 40.0;
	constexpr double MinDistanceMult = 20.0;
	constexpr double MaxDistanceMult = 50.0;
	// With the listener under water: gain and pitch of the sounds of the world.
	constexpr double UnderwaterGain = 0.9;
	constexpr double UnderwaterPitch = 0.7;

	struct FParams
	{
		double Volume = 1.0;
		double MinDistance = 0.0;
		double MaxDistance = 0.0;
	};
	// From the three bytes of a SOUN record.
	FParams ParamsOf(int32 Volume, int32 MinRange, int32 MaxRange);
	// The gain of a sound at a distance: full inside the near range, inverse distance beyond it, 0 past the far one.
	double Attenuation(double Distance, double MinDistance, double MaxDistance);

	struct FRegionTimer
	{
		double TimePassed = 0.0;
		double TimeToNext = 0.0;
	};
	// Seconds to the next sound of the region for a roll in 0..1.
	double RegionSoundDelay(double MinTime, double MaxTime, double Roll);
	// One frame of the region sound timer: true when a sound is due (the timer then starts again with Roll).
	bool RegionSoundTick(FRegionTimer& Timer, double Seconds, double MinTime, double MaxTime, double Roll);
	struct FRegionSound
	{
		FString Sound;
		int32 Chance = 0;
	};
	// The size of the dice of RegionSoundPick: max(sum of chances, 100).
	int32 RegionSoundDice(TConstArrayView<FRegionSound> Sounds);
	// The sound for an integer roll in 0 .. dice - 1, or empty.
	FString RegionSoundPick(TConstArrayView<FRegionSound> Sounds, int32 Roll);

	// The looped sound of a weather ("Rain", "Thunderstorm", ...), or empty.
	FString WeatherLoopSound(const FMwFallback& Settings, const FString& Weather);
	struct FLoopVolume
	{
		// False: the loop of the current weather is heard; true: the next one's.
		bool bNext = false;
		double Volume = 1.0;
	};
	// During a change of weather; Factor 0 is the current weather, 1 the next.
	FLoopVolume WeatherLoopVolume(double Factor, double RainThreshold);

	double ThunderChance(double Ratio, double Seconds, double Frequency, double Threshold);
	struct FThunder
	{
		double Flash = 0.0;
		// 0..3 on a strike, -1 without one.
		int32 Sound = -1;
	};
	// One frame of a thunderstorm; Roll in 0..1, Distance in 0..3.
	FThunder ThunderStep(double Flash, double Ratio, double Seconds, double Frequency, double Threshold, double Decrement, double Roll, int32 Distance);

	// The sound of one step, or empty.
	FString FootstepSound(bool bLeft, bool bFlying, bool bSwimming, bool bInWater, bool bOnGround);
	int32 StepsDue(double TravelledBefore, double TravelledAfter, double Stride);

	// The next music track of a round: Tracklist holds the file indices not played yet and is updated; -1 without files.
	int32 NextTrack(TArray<int32>& Tracklist, int32 FileCount, int32 LastPlayed, int32 Roll);

	// The share 0..1 of a door sound where the playback starts for the angle of the door.
	double DoorSoundOffset(bool bOpening, double AngleDeg);
}
