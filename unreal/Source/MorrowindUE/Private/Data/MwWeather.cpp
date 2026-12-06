#include "Data/MwWeather.h"

namespace
{
	const TCHAR* const WeatherNames[MwWeather::Count] = {TEXT("Clear"), TEXT("Cloudy"), TEXT("Foggy"), TEXT("Overcast"), TEXT("Rain"),
		TEXT("Thunderstorm"), TEXT("Ashstorm"), TEXT("Blight"), TEXT("Snow"), TEXT("Blizzard")};
	// Distant land fog factor and offset per weather (WeatherManager's addWeather calls).
	const double WeatherDistantFog[MwWeather::Count][2] = {{1.0, 0.0}, {0.9, 0.0}, {0.2, 30.0}, {0.7, 0.0}, {0.5, 10.0}, {0.5, 20.0},
		{0.2, 50.0}, {0.2, 60.0}, {0.5, 40.0}, {0.16, 70.0}};
	// The particle effect of each weather, empty when it has none (weather.cpp addWeather).
	const TCHAR* const WeatherParticleEffects[MwWeather::Count] = {TEXT(""), TEXT(""), TEXT(""), TEXT(""), TEXT(""), TEXT(""),
		TEXT("meshes\\ashcloud.nif"), TEXT("meshes\\blightcloud.nif"), TEXT("meshes\\snow.nif"), TEXT("meshes\\blizzard.nif")};

	FVector WeatherColor(const FMwFallback& Settings, const FString& Key)
	{
		const FIntVector C = MwFallback::GetColor(Settings, Key);
		return FVector(C.X / 255.0, C.Y / 255.0, C.Z / 255.0);
	}

	MwWeather::TPhases<FVector> WeatherColors(const FMwFallback& Settings, const FString& Prefix, const TCHAR* What)
	{
		MwWeather::TPhases<FVector> Out;
		Out.Sunrise = WeatherColor(Settings, FString::Printf(TEXT("%s%s_Sunrise_Color"), *Prefix, What));
		Out.Day = WeatherColor(Settings, FString::Printf(TEXT("%s%s_Day_Color"), *Prefix, What));
		Out.Sunset = WeatherColor(Settings, FString::Printf(TEXT("%s%s_Sunset_Color"), *Prefix, What));
		Out.Night = WeatherColor(Settings, FString::Printf(TEXT("%s%s_Night_Color"), *Prefix, What));
		return Out;
	}

	double WeatherLerp(double A, double B, double Factor)
	{
		return A * (1.0 - Factor) + B * Factor;
	}

	FVector WeatherLerp(const FVector& A, const FVector& B, double Factor)
	{
		return A * (1.0 - Factor) + B * Factor;
	}

	// TimeOfDayInterpolator::getValue.
	template <typename T>
	T WeatherInterpolate(const MwWeather::TPhases<T>& V, double Hour, const MwWeather::FTimes& Times, MwWeather::EKind Kind)
	{
		const MwWeather::FTransitionTimes& K = Times.Transitions[static_cast<int32>(Kind)];
		if (Hour < Times.NightEnd - K.PreSunrise || Hour > Times.NightStart + K.PostSunset)
		{
			return V.Night;
		}
		if (Hour <= Times.DayStart + K.PostSunrise)
		{
			const double Duration = Times.DayStart + K.PostSunrise - Times.NightEnd + K.PreSunrise;
			const double Middle = Times.NightEnd - K.PreSunrise + Duration / 2.0;
			if (Hour <= Middle)
			{
				return WeatherLerp(V.Sunrise, V.Night, Duration > 0 ? (Middle - Hour) / Duration * 2.0 : 0.0);
			}
			return WeatherLerp(V.Sunrise, V.Day, Duration > 0 ? (Hour - Middle) / Duration * 2.0 : 1.0);
		}
		if (Hour < Times.DayEnd - K.PreSunset)
		{
			return V.Day;
		}
		const double Duration = Times.NightStart + K.PostSunset - Times.DayEnd + K.PreSunset;
		const double Middle = Times.DayEnd - K.PreSunset + Duration / 2.0;
		if (Hour <= Middle)
		{
			return WeatherLerp(V.Sunset, V.Day, Duration > 0 ? (Middle - Hour) / Duration * 2.0 : 0.0);
		}
		return WeatherLerp(V.Sunset, V.Night, Duration > 0 ? (Hour - Middle) / Duration * 2.0 : 1.0);
	}
}

MwWeather::FTimes MwWeather::TimesOf(const FMwFallback& Settings)
{
	auto Get = [&Settings](const TCHAR* Key) { return MwFallback::GetFloat(Settings, Key); };
	FTimes Out;
	Out.SunriseTime = Get(TEXT("Weather_Sunrise_Time"));
	Out.SunsetTime = Get(TEXT("Weather_Sunset_Time"));
	Out.SunriseDuration = Get(TEXT("Weather_Sunrise_Duration"));
	Out.SunsetDuration = Get(TEXT("Weather_Sunset_Duration"));
	Out.NightStart = Out.SunsetTime + Out.SunsetDuration;
	Out.NightEnd = Out.SunriseTime;
	Out.DayStart = Out.SunriseTime + Out.SunriseDuration;
	Out.DayEnd = Out.SunsetTime;
	Out.HoursBetweenWeatherChanges = Get(TEXT("Weather_Hours_Between_Weather_Changes"));
	const TCHAR* const Kinds[4] = {TEXT("Sky"), TEXT("Ambient"), TEXT("Fog"), TEXT("Sun")};
	for (int32 I = 0; I < 4; ++I)
	{
		FTransitionTimes& K = Out.Transitions[I];
		K.PreSunrise = MwFallback::GetFloat(Settings, FString::Printf(TEXT("Weather_%s_Pre-Sunrise_Time"), Kinds[I]));
		K.PostSunrise = MwFallback::GetFloat(Settings, FString::Printf(TEXT("Weather_%s_Post-Sunrise_Time"), Kinds[I]));
		K.PreSunset = MwFallback::GetFloat(Settings, FString::Printf(TEXT("Weather_%s_Pre-Sunset_Time"), Kinds[I]));
		K.PostSunset = MwFallback::GetFloat(Settings, FString::Printf(TEXT("Weather_%s_Post-Sunset_Time"), Kinds[I]));
	}
	const double StarsPreSunrise = Get(TEXT("Weather_Stars_Pre-Sunrise_Finish"));
	Out.StarsPostSunsetStart = Get(TEXT("Weather_Stars_Post-Sunset_Start"));
	Out.StarsFadingDuration = Get(TEXT("Weather_Stars_Fading_Duration"));
	FTransitionTimes& Stars = Out.Transitions[static_cast<int32>(EKind::Stars)];
	Stars.PreSunrise = StarsPreSunrise;
	Stars.PostSunrise = Out.StarsFadingDuration - StarsPreSunrise;
	Stars.PreSunset = Out.StarsPostSunsetStart;
	Stars.PostSunset = Out.StarsFadingDuration - Out.StarsPostSunsetStart;
	return Out;
}

TArray<MwWeather::FWeather> MwWeather::TableOf(const FMwFallback& Settings)
{
	TArray<FWeather> Table;
	for (int32 I = 0; I < Count; ++I)
	{
		const FString Prefix = FString::Printf(TEXT("Weather_%s_"), WeatherNames[I]);
		auto Get = [&](const TCHAR* Key) { return MwFallback::GetFloat(Settings, Prefix + Key); };
		FWeather& W = Table.AddDefaulted_GetRef();
		W.Name = WeatherNames[I];
		if (const FString* Texture = Settings.Find((Prefix + TEXT("Cloud_Texture")).ToLower()))
		{
			W.CloudTexture = *Texture;
		}
		W.Sky = WeatherColors(Settings, Prefix, TEXT("Sky"));
		W.Fog = WeatherColors(Settings, Prefix, TEXT("Fog"));
		W.Ambient = WeatherColors(Settings, Prefix, TEXT("Ambient"));
		W.Sun = WeatherColors(Settings, Prefix, TEXT("Sun"));
		const double DayDepth = Get(TEXT("Land_Fog_Day_Depth"));
		W.LandFogDepth = {DayDepth, DayDepth, DayDepth, Get(TEXT("Land_Fog_Night_Depth"))};
		W.SunDiscSunset = WeatherColor(Settings, Prefix + TEXT("Sun_Disc_Sunset_Color"));
		W.WindSpeed = Get(TEXT("Wind_Speed"));
		W.CloudSpeed = Get(TEXT("Cloud_Speed"));
		W.GlareView = Get(TEXT("Glare_View"));
		W.TransitionDelta = Get(TEXT("Transition_Delta"));
		W.CloudsMaximumPercent = Get(TEXT("Clouds_Maximum_Percent"));
		W.DistantFogFactor = WeatherDistantFog[I][0];
		W.DistantFogOffset = WeatherDistantFog[I][1];
		W.bRainEffect = Get(TEXT("Using_Precip")) != 0.0;
		W.RainEntranceSpeed = Get(TEXT("Rain_Entrance_Speed"));
		W.RainMaxRaindrops = Get(TEXT("Max_Raindrops"));
		W.RainDiameter = Get(TEXT("Rain_Diameter"));
		W.RainThreshold = Get(TEXT("Rain_Threshold"));
		W.RainMinHeight = Get(TEXT("Rain_Height_Min"));
		W.RainMaxHeight = Get(TEXT("Rain_Height_Max"));
		W.ParticleEffect = WeatherParticleEffects[I];
	}
	return Table;
}

double MwWeather::Interpolate(const TPhases<double>& Values, double Hour, const FTimes& Times, EKind Kind)
{
	return WeatherInterpolate(Values, Hour, Times, Kind);
}

FVector MwWeather::Interpolate(const TPhases<FVector>& Values, double Hour, const FTimes& Times, EKind Kind)
{
	return WeatherInterpolate(Values, Hour, Times, Kind);
}

MwWeather::FResult MwWeather::ResultOf(TConstArrayView<FWeather> Table, const FTimes& Times, int32 WeatherId, double Hour)
{
	const FWeather& W = Table[WeatherId];
	FResult Out;
	Out.CloudTexture = W.CloudTexture;
	Out.CloudSpeed = W.CloudSpeed;
	Out.GlareView = W.GlareView;
	Out.WindSpeed = W.WindSpeed;
	Out.bNight = Hour < Times.SunriseTime || Hour > Times.NightStart + Times.StarsPostSunsetStart - Times.StarsFadingDuration;
	Out.FogDepth = Interpolate(W.LandFogDepth, Hour, Times, EKind::Fog);
	Out.Fog = Interpolate(W.Fog, Hour, Times, EKind::Fog);
	Out.Ambient = Interpolate(W.Ambient, Hour, Times, EKind::Ambient);
	Out.Sun = Interpolate(W.Sun, Hour, Times, EKind::Sun);
	Out.Sky = Interpolate(W.Sky, Hour, Times, EKind::Sky);
	Out.NightFade = Interpolate(TPhases<double>{0.0, 0.0, 0.0, 1.0}, Hour, Times, EKind::Stars);
	Out.DistantFogFactor = W.DistantFogFactor;
	Out.DistantFogOffset = W.DistantFogOffset;

	const double PreSunset = Times.Transitions[static_cast<int32>(EKind::Sun)].PreSunset;
	if (Hour >= Times.DayEnd - PreSunset)
	{
		const double Factor = FMath::Min(1.0, PreSunset > 0 ? (Hour - (Times.DayEnd - PreSunset)) / PreSunset : 1.0);
		const FVector Disc = WeatherLerp(FVector::OneVector, W.SunDiscSunset, Factor);
		// Morrowind lit the disc with the ambient term too and clamped the sum.
		Out.SunDisc = FVector(FMath::Min(1.0, Disc.X + Disc.X * Out.Ambient.X), FMath::Min(1.0, Disc.Y + Disc.Y * Out.Ambient.Y),
			FMath::Min(1.0, Disc.Z + Disc.Z * Out.Ambient.Z));
	}
	if (Hour >= Times.DayEnd)
	{
		const double Fade = FMath::Min(1.0, (Hour - Times.DayEnd) / (Times.NightStart - Times.DayEnd));
		Out.SunDiscAlpha = 1.0 - Fade * Fade;
	}
	else if (Hour >= Times.NightEnd && Hour <= Times.NightEnd + Times.SunriseDuration / 2.0)
	{
		Out.SunDiscAlpha = Hour - Times.NightEnd;
	}
	return Out;
}

MwWeather::FResult MwWeather::TransitionResultOf(TConstArrayView<FWeather> Table, const FTimes& Times, int32 CurrentId, int32 NextId,
	double Factor, double Hour)
{
	const FResult Current = ResultOf(Table, Times, CurrentId, Hour);
	const FResult Other = ResultOf(Table, Times, NextId, Hour);
	FResult Out = Current;
	Out.NextCloudTexture = Other.CloudTexture;
	// Without the setting the clouds blend as with 1.
	const double Percent = Table[NextId].CloudsMaximumPercent;
	Out.CloudBlendFactor = Percent > 0 ? Factor / Percent : Factor;
	Out.Fog = WeatherLerp(Current.Fog, Other.Fog, Factor);
	Out.Sun = WeatherLerp(Current.Sun, Other.Sun, Factor);
	Out.Sky = WeatherLerp(Current.Sky, Other.Sky, Factor);
	Out.Ambient = WeatherLerp(Current.Ambient, Other.Ambient, Factor);
	Out.SunDisc = WeatherLerp(Current.SunDisc, Other.SunDisc, Factor);
	Out.SunDiscAlpha = WeatherLerp(Current.SunDiscAlpha, Other.SunDiscAlpha, Factor);
	Out.FogDepth = WeatherLerp(Current.FogDepth, Other.FogDepth, Factor);
	Out.DistantFogFactor = WeatherLerp(Current.DistantFogFactor, Other.DistantFogFactor, Factor);
	Out.DistantFogOffset = WeatherLerp(Current.DistantFogOffset, Other.DistantFogOffset, Factor);
	Out.WindSpeed = WeatherLerp(Current.WindSpeed, Other.WindSpeed, Factor);
	Out.CloudSpeed = WeatherLerp(Current.CloudSpeed, Other.CloudSpeed, Factor);
	Out.GlareView = WeatherLerp(Current.GlareView, Other.GlareView, Factor);
	Out.NightFade = WeatherLerp(Current.NightFade, Other.NightFade, Factor);
	return Out;
}

MwWeather::FResult MwWeather::StateResultOf(TConstArrayView<FWeather> Table, const FTimes& Times, const FState& State, double Hour)
{
	if (State.Next == None)
	{
		return ResultOf(Table, Times, State.Current, Hour);
	}
	return TransitionResultOf(Table, Times, State.Current, State.Next, 1.0 - State.Factor, Hour);
}

MwWeather::FSun MwWeather::SunOf(const FTimes& Times, double Hour)
{
	const double Sunrise = Times.SunriseTime;
	const double AdjustedHour = Hour < Sunrise ? Hour + 24.0 : Hour;
	const double AdjustedNightStart = Times.NightStart < Sunrise ? Times.NightStart + 24.0 : Times.NightStart;
	const double DayDuration = AdjustedNightStart - Sunrise;
	const double NightDuration = 24.0 - DayDuration;
	FSun Out;
	Out.bNight = AdjustedHour >= AdjustedNightStart;
	const double Theta = Out.bNight ? UE_DOUBLE_PI - UE_DOUBLE_PI * (AdjustedHour - AdjustedNightStart) / NightDuration
		: UE_DOUBLE_PI * (AdjustedHour - Sunrise) / DayDuration;
	// -0.268 is about tan(-15 degrees): the sun runs east to west at a fixed angle from overhead.
	Out.Position = FVector(FMath::Cos(Theta), -0.268, FMath::Sin(Theta));
	Out.bDiscVisible = !(Hour >= Times.NightStart || Hour <= Sunrise);
	const double Peak = Sunrise + (Times.NightStart - Sunrise) / 2.0;
	if (Hour < Sunrise || Hour > Times.NightStart)
	{
		Out.GlareFade = 0.0;
	}
	else if (Hour < Peak)
	{
		Out.GlareFade = 1.0 - (Peak - Hour) / (Peak - Sunrise);
	}
	else
	{
		Out.GlareFade = 1.0 - (Hour - Peak) / (Times.NightStart - Peak);
	}
	return Out;
}

int32 MwWeather::Choose(TConstArrayView<int32> Chances, int32 Roll)
{
	int32 Total = 0;
	for (int32 I = 0; I < Chances.Num(); ++I)
	{
		Total += Chances[I];
		if (Roll <= Total)
		{
			return I;
		}
	}
	return 0;
}

MwWeather::FState MwWeather::AddTransition(const FState& State, int32 WeatherId)
{
	FState Result = State;

	const bool bRunning = (State.Next != None);
	const int32 ActiveDestination = bRunning ? State.Next : State.Current;

	if (WeatherId == ActiveDestination)
	{
		return Result;
	}

	if (!bRunning)
	{
		Result.Next = WeatherId;
		Result.Factor = 1.0;
	}
	else
	{
		Result.Queued = WeatherId;
	}

	return Result;
}

MwWeather::FState MwWeather::StepTransition(const FState& State, TConstArrayView<FWeather> Table, double RealSeconds)
{
	FState Result = State;

	if (State.Next == None)
	{
		Result.Queued = None;
		return Result;
	}

	const double TargetDelta = Table[State.Next].TransitionDelta;
	const double RemainingFactor = State.Factor - (RealSeconds * TargetDelta);

	if (!(RemainingFactor <= 0.0))
	{
		Result.Factor = RemainingFactor;
		return Result;
	}

	const int32 OldNext = State.Next;
	const int32 OldQueued = State.Queued;

	Result.Current = OldNext;
	Result.Next = OldQueued;
	Result.Queued = None;

	if (OldQueued == None)
	{
		Result.Factor = 0.0;
	}
	else
	{
		const double LeftoverWallSeconds = -(RemainingFactor / TargetDelta);
		const double QueuedDelta = Table[OldQueued].TransitionDelta;
		const double StagedFactor = 1.0 - (LeftoverWallSeconds * QueuedDelta);
		Result.Factor = StagedFactor;
	}

	return Result;
}
