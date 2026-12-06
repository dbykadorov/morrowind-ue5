#include "Containers/Ticker.h"
#include "Data/MwCachePaths.h"
#include "Data/MwMp3.h"
#include "Engine/World.h"
#include "Game/MwGameInstance.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "MwLog.h"
#include "World/MwSound.h"

// Runtime step 12: every SOUN record of the content is found and decoded, every music file is decoded to its end.
// The ids that fail are compared with the Python survey (tools/tes3tool/sound_survey.py) by the controller.
static FAutoConsoleCommandWithWorldAndArgs GMwVerifySounds(
	TEXT("mw.verify_sounds"),
	TEXT("Decodes every sound of the content and every music file; writes the failed ids to out=<file> (default <saved>/verify_sounds.txt); quit exits afterwards (code 1 when nothing decodes or a music file fails)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		FString Out = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("verify_sounds.txt"));
		for (const FString& Arg : Args)
		{
			FParse::Value(*Arg, TEXT("out="), Out);
		}
		const bool bQuit = Args.Contains(TEXT("quit"));
		// The content is built when the first map starts: wait for it.
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Out, bQuit, World = TWeakObjectPtr<UWorld>(World)](float)
		{
			UMwGameInstance* Instance = World.IsValid() ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
			if (Instance && !Instance->Content.IsValid() && Instance->ContentError.IsEmpty())
			{
				return true;
			}
			UMwSoundSubsystem* Sounds = Instance ? Instance->GetSubsystem<UMwSoundSubsystem>() : nullptr;
			bool bOk = Sounds && Instance->Content.IsValid();
			if (bOk)
			{
				const double Start = FPlatformTime::Seconds();
				TArray<FString> Ids;
				Instance->Content->Sounds.GetKeys(Ids);
				Ids.Sort();
				TArray<FString> Lines;
				int32 Decoded = 0;
				int64 Samples = 0;
				for (const FString& Id : Ids)
				{
					FString Error;
					if (const TSharedPtr<const FMwPcm> Pcm = Sounds->Load(Id, &Error))
					{
						++Decoded;
						Samples += Pcm->Samples.Num();
					}
					else
					{
						Lines.Add(FString::Printf(TEXT("sound %s: %s"), *Id, *Error));
					}
				}
				const int32 FailedSounds = Lines.Num();
				int32 MusicFailed = 0;
				double MusicSeconds = 0.0;
				const TArray<FString> Music = Sounds->GetMusicFiles();
				for (const FString& File : Music)
				{
					TArray<uint8> Bytes;
					FString Error;
					int64 Frames = 0;
					int32 Channels = 0, Rate = 0;
					if (FFileHelper::LoadFileToArray(Bytes, *File) && MwMp3Measure(MoveTemp(Bytes), Frames, Channels, Rate, Error) && Frames > 0)
					{
						MusicSeconds += double(Frames) / Rate;
						UE_LOG(LogMw, Display, TEXT("verify_sounds music %s channels=%d rate=%d seconds=%.1f"), *FPaths::GetCleanFilename(File), Channels, Rate, double(Frames) / Rate);
					}
					else
					{
						++MusicFailed;
						Lines.Add(FString::Printf(TEXT("music %s: %s"), *FPaths::GetCleanFilename(File), Error.IsEmpty() ? TEXT("cannot read or empty") : *Error));
					}
				}
				FFileHelper::SaveStringToFile(FString::Join(Lines, TEXT("\n")) + TEXT("\n"), *Out, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
				UE_LOG(LogMw, Display, TEXT("verify_sounds sounds=%d decoded=%d failed=%d samples=%lld music=%d music_failed=%d music_seconds=%.0f ms=%.0f written=%s"),
					Ids.Num(), Decoded, FailedSounds, Samples, Music.Num(), MusicFailed, MusicSeconds, (FPlatformTime::Seconds() - Start) * 1000.0, *Out);
				bOk = Decoded > 0 && MusicFailed == 0;
			}
			else
			{
				UE_LOG(LogMw, Error, TEXT("verify_sounds FAILED: no content or no sound subsystem"));
			}
			if (bQuit)
			{
				FPlatformMisc::RequestExitWithStatus(false, bOk ? 0 : 1);
			}
			return false;
		}));
	}));
