#include "Data/MwSoundRules.h"

namespace
{
	// A trimmed value of the settings map; a missing key is an empty string.
	FString SoundRulesSettingsValue(const FMwFallback& Settings, const FString& Key)
	{
		const FString* Value = Settings.Find(Key);
		return Value ? Value->TrimStartAndEnd() : FString();
	}

	// Python's % for integers: the remainder has the sign of the divisor, so it is never negative.
	int32 SoundRulesMod(int32 Value, int32 Modulus)
	{
		const int32 Remainder = Value % Modulus;
		return Remainder < 0 ? Remainder + Modulus : Remainder;
	}
}

MwSoundRules::FParams MwSoundRules::ParamsOf(int32 Volume, int32 MinRange, int32 MaxRange)
{
	FParams Out;
	// 255 is the full gain, 0 is 10^(-3348/2000).
	Out.Volume = FMath::Pow(10.0, (double(Volume) / 255.0 * 3348.0 - 3348.0) / 2000.0);

	double Near = double(MinRange);
	double Far = double(MaxRange);
	if (MinRange == 0 && MaxRange == 0)
	{
		Near = DefaultMinDistance;
		Far = DefaultMaxDistance;
	}
	Out.MinDistance = FMath::Max(Near * MinDistanceMult, 1.0);
	// The far range can never be smaller than the near one.
	Out.MaxDistance = FMath::Max(Out.MinDistance, Far * MaxDistanceMult);
	return Out;
}

double MwSoundRules::Attenuation(double Distance, double MinDistance, double MaxDistance)
{
	if (Distance > MaxDistance)
	{
		return 0.0;
	}
	return MinDistance / FMath::Max(Distance, MinDistance);
}

double MwSoundRules::RegionSoundDelay(double MinTime, double MaxTime, double Roll)
{
	return MinTime + (MaxTime - MinTime) * Roll;
}

bool MwSoundRules::RegionSoundTick(FRegionTimer& Timer, double Seconds, double MinTime, double MaxTime, double Roll)
{
	Timer.TimePassed += Seconds;
	if (Timer.TimePassed < Timer.TimeToNext)
	{
		return false;
	}
	Timer.TimeToNext = RegionSoundDelay(MinTime, MaxTime, Roll);
	Timer.TimePassed = 0.0;
	return true;
}

int32 MwSoundRules::RegionSoundDice(TConstArrayView<FRegionSound> Sounds)
{
	int32 Sum = 0;
	for (const FRegionSound& Sound : Sounds)
	{
		Sum += Sound.Chance;
	}
	return FMath::Max(Sum, 100);
}

FString MwSoundRules::RegionSoundPick(TConstArrayView<FRegionSound> Sounds, int32 Roll)
{
	int32 Pos = 0;
	for (const FRegionSound& Sound : Sounds)
	{
		if (Roll - Pos < Sound.Chance)
		{
			return Sound.Sound;
		}
		Pos += Sound.Chance;
	}
	return FString();
}

FString MwSoundRules::WeatherLoopSound(const FMwFallback& Settings, const FString& Weather)
{
	const FString Prefix = TEXT("weather_") + Weather.ToLower() + TEXT("_");
	FString Value;
	if (SoundRulesSettingsValue(Settings, Prefix + TEXT("using_precip")) == TEXT("1"))
	{
		Value = SoundRulesSettingsValue(Settings, Prefix + TEXT("rain_loop_sound_id"));
		if (Value.IsEmpty())
		{
			Value = TEXT("rain");
		}
	}
	else
	{
		Value = SoundRulesSettingsValue(Settings, Prefix + TEXT("ambient_loop_sound_id"));
	}
	if (Value.ToLower() == TEXT("none"))
	{
		return FString();
	}
	return Value;
}

MwSoundRules::FLoopVolume MwSoundRules::WeatherLoopVolume(double Factor, double RainThreshold)
{
	const double Threshold = RainThreshold > 0.0 ? RainThreshold : 0.5;
	FLoopVolume Out;
	if (Factor < Threshold)
	{
		Out.bNext = false;
		Out.Volume = 1.0 - Factor / Threshold;
	}
	else
	{
		Out.bNext = true;
		Out.Volume = (Factor - Threshold) / (1.0 - Threshold);
	}
	return Out;
}

double MwSoundRules::ThunderChance(double Ratio, double Seconds, double Frequency, double Threshold)
{
	return (Frequency * 10.0 / 60.0) * Seconds * ((Ratio - Threshold) / (1.0 - Threshold));
}

MwSoundRules::FThunder MwSoundRules::ThunderStep(double Flash, double Ratio, double Seconds, double Frequency, double Threshold, double Decrement, double Roll, int32 Distance)
{
	FThunder Out;
	Out.Sound = -1;
	if (Ratio >= Threshold && Frequency > 0.0)
	{
		Out.Flash = Decrement * Seconds > Flash ? 0.0 : Flash - Decrement * Seconds;
		if (Roll <= ThunderChance(Ratio, Seconds, Frequency, Threshold))
		{
			// A farther strike (a higher Distance) flashes less; the flashes of strikes add up.
			Out.Flash += 1.0 - double(Distance) * 0.25;
			Out.Sound = Distance;
		}
		return Out;
	}
	Out.Flash = 0.0;
	return Out;
}

FString MwSoundRules::FootstepSound(bool bLeft, bool bFlying, bool bSwimming, bool bInWater, bool bOnGround)
{
	const FString Side = bLeft ? TEXT("Left") : TEXT("Right");
	if (bFlying)
	{
		return FString();
	}
	if (bSwimming)
	{
		return FString(TEXT("Swim ")) + Side;
	}
	if (bInWater)
	{
		return FString(TEXT("FootWater")) + Side;
	}
	if (bOnGround)
	{
		return FString(TEXT("FootBare")) + Side;
	}
	return FString();
}

int32 MwSoundRules::StepsDue(double TravelledBefore, double TravelledAfter, double Stride)
{
	if (Stride <= 0.0)
	{
		return 0;
	}
	return FMath::FloorToInt32(TravelledAfter / Stride) - FMath::FloorToInt32(TravelledBefore / Stride);
}

int32 MwSoundRules::NextTrack(TArray<int32>& Tracklist, int32 FileCount, int32 LastPlayed, int32 Roll)
{
	if (FileCount <= 0)
	{
		Tracklist.Reset();
		return -1;
	}
	if (Tracklist.IsEmpty())
	{
		for (int32 Index = 0; Index < FileCount; ++Index)
		{
			Tracklist.Add(Index);
		}
	}
	int32 Index = SoundRulesMod(Roll, Tracklist.Num());
	if (Tracklist[Index] == LastPlayed)
	{
		Index = SoundRulesMod(Index + 1, Tracklist.Num());
	}
	const int32 Track = Tracklist[Index];
	// The last entry takes the place of the played one, then the list shrinks.
	Tracklist[Index] = Tracklist[Tracklist.Num() - 1];
	Tracklist.Pop();
	return Track;
}

double MwSoundRules::DoorSoundOffset(bool bOpening, double AngleDeg)
{
	if (bOpening)
	{
		return AngleDeg / 90.0;
	}
	return FMath::Max(1.0 - AngleDeg / 90.0, 0.0);
}
