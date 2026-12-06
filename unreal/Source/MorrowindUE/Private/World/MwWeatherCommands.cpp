#include "Data/MwWeatherArgs.h"
#include "Data/MwWeatherDump.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Game/MwGameInstance.h"
#include "Containers/Ticker.h"
#include "HAL/IConsoleManager.h"
#include "MwLog.h"

namespace
{
	// Name of a weather of the table, empty for an id outside it.
	FString WeatherArgsName(const FMwEnvironment& Environment, int32 Id)
	{
		return Environment.Table.IsValidIndex(Id) ? Environment.Table[Id].Name : FString();
	}

	// The names of the weather table in id order, as expected by MwWeatherArgs::Weather.
	TArray<FString> WeatherArgsNames(const FMwEnvironment& Environment)
	{
		TArray<FString> Names;
		Names.Reserve(Environment.Table.Num());
		for (const MwWeather::FWeather& Weather : Environment.Table)
		{
			Names.Add(Weather.Name);
		}
		return Names;
	}
}

static FAutoConsoleCommandWithWorldAndArgs GMwTime(
	TEXT("mw.time"),
	TEXT("Shows the game time and sets the hour of the day with mw.time [hour=<h>]."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UMwGameInstance* Instance = World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
		if (!Instance || !Instance->Environment.bReady)
		{
			UE_LOG(LogMw, Warning, TEXT("mw.time: no game time and weather yet"));
			return;
		}

		const FString Arg = Args.Num() > 0 ? Args[0].TrimStartAndEnd() : FString();
		if (!Arg.IsEmpty())
		{
			double Hour = 0.0;
			if (MwWeatherArgs::Hour(Arg, Hour))
			{
				Instance->Environment.SetHour(Hour);
			}
			else
			{
				UE_LOG(LogMw, Warning, TEXT("mw.time: bad hour '%s'"), *Arg);
			}
		}

		const FMwGameTime& Time = Instance->Environment.Time;
		UE_LOG(LogMw, Display, TEXT("time hour=%.2f day=%d month=%d year=%d days_passed=%d timescale=%g"),
			Time.Hour, Time.Day, Time.Month, Time.Year, Time.DaysPassed, Instance->Environment.Timescale);
	}));

static FAutoConsoleCommandWithWorldAndArgs GMwTimescale(
	TEXT("mw.timescale"),
	TEXT("Sets the game seconds per real second with mw.timescale <n> (0 stops the time)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UMwGameInstance* Instance = World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
		if (!Instance || !Instance->Environment.bReady)
		{
			UE_LOG(LogMw, Warning, TEXT("mw.timescale: no game time and weather yet"));
			return;
		}

		const FString Arg = Args.Num() > 0 ? Args[0].TrimStartAndEnd() : FString();
		double Timescale = 0.0;
		if (MwWeatherArgs::Timescale(Arg, Timescale))
		{
			Instance->Environment.Timescale = Timescale;
		}
		else
		{
			UE_LOG(LogMw, Warning, TEXT("mw.timescale: bad value '%s'"), *Arg);
		}

		UE_LOG(LogMw, Display, TEXT("timescale=%g"), Instance->Environment.Timescale);
	}));

static FAutoConsoleCommandWithWorldAndArgs GMwWeather(
	TEXT("mw.weather"),
	TEXT("Shows the weather and sets it with mw.weather [<id or name>] [smooth]; smooth turns into the weather instead of forcing it."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UMwGameInstance* Instance = World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
		if (Instance && !Instance->Environment.bReady && Args.Num() > 0)
		{
			// A command of the run line comes before the scene: it waits for the environment.
			const FString Line = TEXT("mw.weather ") + FString::Join(Args, TEXT(" "));
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Line, Weak = TWeakObjectPtr<UMwGameInstance>(Instance)](float)
			{
				if (!Weak.IsValid())
				{
					return false;
				}
				if (!Weak->Environment.bReady)
				{
					return true;
				}
				GEngine->Exec(Weak->GetWorld(), *Line);
				return false;
			}));
			return;
		}
		if (!Instance || !Instance->Environment.bReady)
		{
			UE_LOG(LogMw, Warning, TEXT("mw.weather: no game time and weather yet"));
			return;
		}

		const FMwEnvironment& Environment = Instance->Environment;
		const FString Arg = Args.Num() > 0 ? Args[0].TrimStartAndEnd() : FString();
		// "smooth" starts a transition of the weather, as the game does, instead of setting it at once.
		const bool bSmooth = Args.Num() > 1 && Args[1].TrimStartAndEnd().ToLower() == TEXT("smooth");
		if (!Arg.IsEmpty())
		{
			int32 Id = 0;
			if (MwWeatherArgs::Weather(Arg, WeatherArgsNames(Environment), Id))
			{
				if (bSmooth)
				{
					Instance->Environment.AddWeatherTransition(Id);
				}
				else
				{
					Instance->Environment.ForceWeather(Id);
				}
			}
			else
			{
				UE_LOG(LogMw, Warning, TEXT("mw.weather: unknown weather '%s'"), *Arg);
			}
		}

		const FString Next = Environment.Weather.Next == MwWeather::None ? FString(TEXT("none")) : WeatherArgsName(Environment, Environment.Weather.Next);
		UE_LOG(LogMw, Display, TEXT("weather current=%s next=%s factor=%.2f"),
			*WeatherArgsName(Environment, Environment.Weather.Current), *Next, Environment.Weather.Factor);
	}));

// Runtime step 11: what the C++ weather code computes on the settings of this run, for the Python reference to
// compare (tools/tes3tool/weather_dump.py --compare <file>).
static FAutoConsoleCommandWithWorldAndArgs GMwVerifyWeather(
	TEXT("mw.verify_weather"),
	TEXT("Writes the weather dump of this run's settings to out=<file> (default <saved>/weather_dump.json); quit exits afterwards (code 1 on a failure)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		FString Out = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("weather_dump.json"));
		for (const FString& Arg : Args)
		{
			FParse::Value(*Arg, TEXT("out="), Out);
		}
		const bool bQuit = Args.Contains(TEXT("quit"));
		// The environment is set up when the first map has built its scene: wait for it.
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Out, bQuit, World = TWeakObjectPtr<UWorld>(World)](float)
		{
			UMwGameInstance* Instance = World.IsValid() ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
			if (Instance && !Instance->Environment.bReady && Instance->EnvironmentError.IsEmpty())
			{
				return true;
			}
			bool bOk = Instance && Instance->Environment.bReady;
			if (bOk)
			{
				bOk = FFileHelper::SaveStringToFile(MwWeatherDump::DumpText(Instance->EnvironmentSettings), *Out, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			}
			if (bOk)
			{
				UE_LOG(LogMw, Display, TEXT("verify_weather written=%s settings=%d"), *Out, Instance->EnvironmentSettings.Num());
			}
			else
			{
				UE_LOG(LogMw, Error, TEXT("verify_weather FAILED: no game time and weather, or %s cannot be written"), *Out);
			}
			if (bQuit)
			{
				FPlatformMisc::RequestExitWithStatus(false, bOk ? 0 : 1);
			}
			return false;
		}));
	}));
