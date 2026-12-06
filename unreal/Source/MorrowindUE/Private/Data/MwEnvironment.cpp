#include "Data/MwEnvironment.h"

void FMwEnvironment::Init(const FMwFallback& Settings, const FMwContent& Content)
{
	Times = MwWeather::TimesOf(Settings);
	Table = MwWeather::TableOf(Settings);
	Masser = MwMoon::SettingsOf(Settings, TEXT("Masser"));
	Secunda = MwMoon::SettingsOf(Settings, TEXT("Secunda"));
	MasserSize = MwFallback::GetFloat(Settings, TEXT("Moons_Masser_Size"));
	SecundaSize = MwFallback::GetFloat(Settings, TEXT("Moons_Secunda_Size"));
	Time.Hour = Content.Global(TEXT("GameHour"), 9.0);
	Time.Day = static_cast<int32>(Content.Global(TEXT("Day"), 16.0));
	Time.Month = static_cast<int32>(Content.Global(TEXT("Month"), 7.0));
	Time.Year = static_cast<int32>(Content.Global(TEXT("Year"), 427.0));
	Time.DaysPassed = static_cast<int32>(Content.Global(TEXT("DaysPassed"), 0.0));
	Timescale = Content.Global(TEXT("Timescale"), 30.0);
	RainSpeed = MwFallback::GetFloat(Settings, TEXT("Weather_Precip_Gravity"));
	// The spelling Strom is the real name of the game setting.
	StormWindSpeed = Content.GmstNumber(TEXT("fStromWindSpeed"), 0.7);
	WindSpeed = 0.0;
	CurrentWindSpeed = 0.0;
	NextWindSpeed = 0.0;
	Weather = MwWeather::FState();
	Region.Reset();
	RegionWeather.Reset();
	HoursToWeatherChange = Times.HoursBetweenWeatherChanges;
	bReady = true;
}

bool FMwEnvironment::Advance(double RealSeconds, const FString& RegionLower, const FMwContent& Content)
{
	if (!bReady)
	{
		return false;
	}
	Time = MwAdvanceGameTime(Time, RealSeconds, Timescale);
	if (FixedWeather != MwWeather::None)
	{
		Region = RegionLower.IsEmpty() ? Region : RegionLower;
		return false;
	}
	bool bChanged = false;
	// Every so many game hours each region forgets its weather and picks again.
	HoursToWeatherChange -= RealSeconds * Timescale / 3600.0;
	bool bPick = false;
	if (HoursToWeatherChange <= 0.0 && Times.HoursBetweenWeatherChanges > 0.0)
	{
		RegionWeather.Reset();
		while (HoursToWeatherChange <= 0.0)
		{
			HoursToWeatherChange += Times.HoursBetweenWeatherChanges;
		}
		bPick = true;
	}
	const bool bFirstRegion = Region.IsEmpty();
	if (!RegionLower.IsEmpty() && RegionLower != Region)
	{
		Region = RegionLower;
		bPick = true;
	}
	if (bPick && !Region.IsEmpty())
	{
		if (const FMwEsmRegion* Found = Content.Regions.Find(Region))
		{
			int32* Picked = RegionWeather.Find(Region);
			if (!Picked)
			{
				Picked = &RegionWeather.Add(Region, MwWeather::Choose(Found->Weather, Random.RandRange(1, 100)));
			}
			if (bFirstRegion)
			{
				// The game starts in the weather of its first region instead of turning into it from clear skies.
				Weather = MwWeather::FState();
				Weather.Current = *Picked;
				bChanged = true;
			}
			else
			{
				const MwWeather::FState Before = Weather;
				Weather = MwWeather::AddTransition(Weather, *Picked);
				bChanged = Before.Next != Weather.Next || Before.Queued != Weather.Queued;
			}
		}
	}
	Weather = MwWeather::StepTransition(Weather, Table, RealSeconds);
	return bChanged;
}

void FMwEnvironment::AdvanceHours(double Hours, const FString& RegionLower, const FMwContent& Content)
{
	if (!bReady || Hours <= 0.0)
	{
		return;
	}
	const double Saved = Timescale;
	if (Timescale <= 0.0)
	{
		Timescale = 30.0;
	}
	for (double Left = Hours; Left > 1e-9; Left -= 1.0)
	{
		Advance(FMath::Min(1.0, Left) * 3600.0 / Timescale, RegionLower, Content);
	}
	Timescale = Saved;
}

void FMwEnvironment::ForceWeather(int32 WeatherId)
{
	if (!Table.IsValidIndex(WeatherId))
	{
		return;
	}
	Weather = MwWeather::FState();
	Weather.Current = WeatherId;
	if (!Region.IsEmpty())
	{
		RegionWeather.Add(Region, WeatherId);
	}
}

void FMwEnvironment::SetHour(double Hour)
{
	Time.Hour = FMath::Clamp(Hour, 0.0, 23.999);
}

MwWeather::FResult FMwEnvironment::Result() const
{
	return MwWeather::StateResultOf(Table, Times, Weather, Time.Hour);
}

MwPrecipitation::FResult FMwEnvironment::Precipitation() const
{
	return MwPrecipitation::StateOf(Table, Weather, RainSpeed, StormWindSpeed);
}

double FMwEnvironment::StepWind(bool bExterior)
{
	if (!bReady || Table.Num() == 0)
	{
		return 0.0;
	}
	if (!bExterior)
	{
		WindSpeed = CurrentWindSpeed = NextWindSpeed = 0.0;
		return 0.0;
	}
	if (Weather.Next == MwWeather::None)
	{
		NextWindSpeed = 0.0;
		// calculateResult takes the speed the wind already has, WindSpeed.
		WindSpeed = CurrentWindSpeed = MwPrecipitation::WindStep(Table[Weather.Current].WindSpeed, Table[Weather.Current].bRainEffect,
			WindSpeed, Random.FRand());
		return WindSpeed;
	}
	// calculateTransitionResult: the wind of both weathers steps on its own, then the two are blended.
	CurrentWindSpeed = MwPrecipitation::WindStep(Table[Weather.Current].WindSpeed, Table[Weather.Current].bRainEffect,
		CurrentWindSpeed, Random.FRand());
	NextWindSpeed = MwPrecipitation::WindStep(Table[Weather.Next].WindSpeed, Table[Weather.Next].bRainEffect,
		NextWindSpeed, Random.FRand());
	WindSpeed = FMath::Lerp(CurrentWindSpeed, NextWindSpeed, 1.0 - Weather.Factor);
	return WindSpeed;
}

void FMwEnvironment::AddWeatherTransition(int32 WeatherId)
{
	Weather = MwWeather::AddTransition(Weather, WeatherId);
}

MwWeather::FSun FMwEnvironment::Sun() const
{
	return MwWeather::SunOf(Times, Time.Hour);
}

MwMoon::FState FMwEnvironment::MasserState() const
{
	return MwMoon::StateOf(Masser, Time.DaysPassed, Time.Hour);
}

MwMoon::FState FMwEnvironment::SecundaState() const
{
	return MwMoon::StateOf(Secunda, Time.DaysPassed, Time.Hour);
}
