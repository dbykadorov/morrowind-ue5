#include "Data/MwSoundArgs.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "MwLog.h"
#include "World/MwSound.h"

static FAutoConsoleCommandWithWorldAndArgs GMwSound(
	TEXT("mw.sound"),
	TEXT("Plays one sound once with mw.sound <id> [volume=<0..1>]."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UMwSoundSubsystem* Sounds = World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UMwSoundSubsystem>() : nullptr;
		if (!Sounds)
		{
			UE_LOG(LogMw, Warning, TEXT("mw.sound: no sound subsystem"));
			return;
		}

		FString Id;
		double Volume = 1.0;
		if (!MwSoundArgs::Sound(Args, Id, Volume))
		{
			UE_LOG(LogMw, Warning, TEXT("mw.sound: usage mw.sound <id> [volume=<0..1>]"));
			return;
		}

		const int32 Handle = Sounds->Play(Id, Volume);
		if (Handle == 0)
		{
			UE_LOG(LogMw, Warning, TEXT("mw.sound: '%s' cannot be played"), *Id);
			return;
		}
		UE_LOG(LogMw, Display, TEXT("sound play id=%s volume=%.2f handle=%d"), *Id, Volume, Handle);
	}));

static FAutoConsoleCommandWithWorldAndArgs GMwSounds(
	TEXT("mw.sounds"),
	TEXT("Lists the sounds that are playing now."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		(void)Args;
		UMwSoundSubsystem* Sounds = World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UMwSoundSubsystem>() : nullptr;
		if (!Sounds)
		{
			UE_LOG(LogMw, Warning, TEXT("mw.sounds: no sound subsystem"));
			return;
		}

		const TArray<FString> Lines = Sounds->Describe();
		UE_LOG(LogMw, Display, TEXT("sounds playing=%d started=%d failed=%d volume=%.2f"),
			Lines.Num(), Sounds->Started, Sounds->Failed, Sounds->MasterVolume);
		for (const FString& Line : Lines)
		{
			UE_LOG(LogMw, Display, TEXT("sound %s"), *Line);
		}
	}));

static FAutoConsoleCommandWithWorldAndArgs GMwVolume(
	TEXT("mw.volume"),
	TEXT("Shows the master volume and sets it with mw.volume [<0..1>]."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UMwSoundSubsystem* Sounds = World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UMwSoundSubsystem>() : nullptr;
		if (!Sounds)
		{
			UE_LOG(LogMw, Warning, TEXT("mw.volume: no sound subsystem"));
			return;
		}

		if (Args.Num() > 0)
		{
			double Volume = 1.0;
			if (MwSoundArgs::Volume(Args[0], Volume))
			{
				Sounds->MasterVolume = Volume;
			}
			else
			{
				UE_LOG(LogMw, Warning, TEXT("mw.volume: bad value '%s'"), *Args[0]);
			}
		}

		UE_LOG(LogMw, Display, TEXT("volume=%.2f"), Sounds->MasterVolume);
	}));
