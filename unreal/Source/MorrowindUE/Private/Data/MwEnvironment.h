#pragma once

#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwFallback.h"
#include "Data/MwGameTime.h"
#include "Data/MwMoon.h"
#include "Data/MwPrecipitation.h"
#include "Data/MwWeather.h"

// Game time and weather of the running game (runtime step 11): what OpenMW's WeatherManager keeps. Lives in the game
// instance, so it survives map changes; time passes in interiors too.
struct FMwEnvironment
{
	bool bReady = false;
	MwWeather::FTimes Times;
	TArray<MwWeather::FWeather> Table;
	MwMoon::FSettings Masser;
	MwMoon::FSettings Secunda;
	// The size settings of the moons (Moons_<name>_Size).
	double MasserSize = 0.0;
	double SecundaSize = 0.0;

	FMwGameTime Time;
	// Game seconds per real second.
	double Timescale = 30.0;

	MwWeather::FState Weather;
	// The lower-cased region of the last island cell the player was in.
	FString Region;
	// The weather picked for each region until the next weather change; a region without an entry picks on demand.
	TMap<FString, int32> RegionWeather;
	double HoursToWeatherChange = 0.0;
	// A weather that stays whatever the region and the time (-MWWeather, for control runs); None normally.
	int32 FixedWeather = MwWeather::None;
	FRandomStream Random;

	// Weather_Precip_Gravity: how fast a raindrop falls, and fStromWindSpeed: the wind that makes a storm.
	double RainSpeed = 0.0;
	double StormWindSpeed = 0.0;
	// The wind the weather shows now and the two speeds the wind is turning between (weather.cpp mCurrentWindSpeed
	// and mNextWindSpeed).
	double WindSpeed = 0.0;
	double CurrentWindSpeed = 0.0;
	double NextWindSpeed = 0.0;

	// Settings of Morrowind and the start values of the ESM globals (GameHour, Day, Month, Year, DaysPassed, Timescale).
	void Init(const FMwFallback& Settings, const FMwContent& Content);
	// Time moves on by real seconds; RegionLower is the region of the player's island cell (empty in an interior or
	// in a cell without a region: the weather stays). Returns true when the weather started to change or was set.
	bool Advance(double RealSeconds, const FString& RegionLower, const FMwContent& Content);
	/* Runtime step 42: game hours pass at once (rest, wait, training - World::advanceTime). They go one hour at a
	   time through Advance, so the clock, the date, the weather changes and their transitions come out the way the
	   same hours of play would make them. A stopped clock (Timescale 0) advances at 30 for the call. */
	void AdvanceHours(double Hours, const FString& RegionLower, const FMwContent& Content);
	// The weather at once, without a transition (mw.weather); it lasts until the next weather change.
	void ForceWeather(int32 WeatherId);
	void SetHour(double Hour);

	MwWeather::FResult Result() const;
	// The rain and the particle effect of the weather now.
	MwPrecipitation::FResult Precipitation() const;
	// One wind update of the weather (weather.cpp update + calculateResult + calculateTransitionResult). Returns the
	// wind the sky shows; it is 0 indoors.
	double StepWind(bool bExterior);
	// Starts turning into a weather, or queues it when a transition runs.
	void AddWeatherTransition(int32 WeatherId);
	MwWeather::FSun Sun() const;
	MwMoon::FState MasserState() const;
	MwMoon::FState SecundaState() const;
};
