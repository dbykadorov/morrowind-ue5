#include "World/MwSound.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/AudioComponent.h"
#include "Data/MwCachePaths.h"
#include "Data/MwCoords.h"
#include "Data/MwDataFiles.h"
#include "Data/MwWav.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Game/MwGameInstance.h"
#include "Game/MwGameMode.h"
#include "Game/MwWalkPawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "MwLog.h"
#include "UI/MwStartScreen.h"

namespace
{
	// A wave that has given its last sample is stopped this long after: the mixer still holds its tail.
	constexpr double SoundTailSeconds = 0.25;

	void SoundSetUpWave(USoundWaveProcedural& Wave, int32 Channels, int32 Rate)
	{
		Wave.NumChannels = Channels;
		Wave.SetSampleRate(Rate);
		Wave.Duration = INDEFINITELY_LOOPING_DURATION;
		Wave.SoundGroup = SOUNDGROUP_Default;
		Wave.bLooping = false;
	}

	bool SoundOnIsland(const UWorld* World)
	{
		const AMwGameMode* Mode = World ? World->GetAuthGameMode<AMwGameMode>() : nullptr;
		return World && World->GetOutermost()->GetName() == MwExteriorMap && (!Mode || !Mode->IsOneWorldInterior());
	}
}

void UMwSoundWave::Start(TSharedRef<const FMwPcm> InPcm, bool bInLoop, double StartShare)
{
	Pcm = InPcm;
	bLoopPcm = bInLoop;
	const int64 Frames = Pcm->Samples.Num() / FMath::Max(Pcm->Channels, 1);
	Cursor = FMath::Clamp<int64>(static_cast<int64>(FMath::Clamp(StartShare, 0.0, 1.0) * Frames), 0, Frames) * Pcm->Channels;
	bDone = Pcm->Samples.Num() == 0;
	SoundSetUpWave(*this, Pcm->Channels, Pcm->Rate);
}

int32 UMwSoundWave::OnGeneratePCMAudio(TArray<uint8>& OutAudio, int32 NumSamples)
{
	// Silence after the end: the sound manager stops the component when it sees IsDone.
	OutAudio.Reset();
	OutAudio.AddZeroed(NumSamples * sizeof(int16));
	if (!Pcm.IsValid() || Pcm->Samples.Num() == 0)
	{
		bDone = true;
		return NumSamples;
	}
	int16* Out = reinterpret_cast<int16*>(OutAudio.GetData());
	const int64 Total = Pcm->Samples.Num();
	int32 Written = 0;
	while (Written < NumSamples)
	{
		if (Cursor >= Total)
		{
			if (!bLoopPcm)
			{
				bDone = true;
				break;
			}
			Cursor = 0;
		}
		const int32 Count = static_cast<int32>(FMath::Min<int64>(NumSamples - Written, Total - Cursor));
		FMemory::Memcpy(Out + Written, Pcm->Samples.GetData() + Cursor, Count * sizeof(int16));
		Written += Count;
		Cursor += Count;
	}
	return NumSamples;
}

bool UMwMusicWave::Open(TArray<uint8>&& Bytes, FString& Error)
{
	if (!Stream.Open(MoveTemp(Bytes), Error))
	{
		return false;
	}
	SoundSetUpWave(*this, Stream.GetChannels(), Stream.GetRate());
	return true;
}

int32 UMwMusicWave::OnGeneratePCMAudio(TArray<uint8>& OutAudio, int32 NumSamples)
{
	OutAudio.Reset();
	OutAudio.AddZeroed(NumSamples * sizeof(int16));
	while (Pending.Num() < NumSamples && !bDone)
	{
		if (!Stream.Decode(Pending, NumSamples - Pending.Num()))
		{
			bDone = true;
		}
	}
	const int32 Count = FMath::Min(NumSamples, Pending.Num());
	FMemory::Memcpy(OutAudio.GetData(), Pending.GetData(), Count * sizeof(int16));
	Pending.RemoveAt(0, Count, EAllowShrinking::No);
	return NumSamples;
}

void UMwSoundSubsystem::Deinitialize()
{
	for (const TPair<int32, TObjectPtr<UAudioComponent>>& Pair : Components)
	{
		if (Pair.Value)
		{
			Pair.Value->Stop();
		}
	}
	if (MusicComponent)
	{
		MusicComponent->Stop();
	}
	if (TitleComponent)
	{
		TitleComponent->Stop();
	}
	Components.Reset();
	Playing.Reset();
	Super::Deinitialize();
}

UWorld* UMwSoundSubsystem::GetTickableGameObjectWorld() const
{
	return GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
}

TSharedPtr<const FMwPcm> UMwSoundSubsystem::Load(const FString& Id, FString* Error)
{
	const FString Key = Id.ToLower();
	if (const TSharedPtr<const FMwPcm>* Found = Cache.Find(Key))
	{
		if (!Found->IsValid() && Error)
		{
			*Error = TEXT("failed before");
		}
		return *Found;
	}
	TSharedPtr<FMwPcm> Pcm;
	FString Why;
	UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance());
	const FMwCachePaths Paths = FMwCachePaths::FromCommandLine(FCommandLine::Get());
	const FMwEsmSound* Record = nullptr;
	if (!Instance || !Instance->EnsureContent(Paths.ContentFiles) || !Instance->EnsureDataFiles(Paths.DataDirs, Paths.Archives))
	{
		Why = TEXT("no content or Data Files");
	}
	else if (!(Record = Instance->Content->Sounds.Find(Key)))
	{
		Why = TEXT("no SOUN record");
	}
	else
	{
		const FString File = TEXT("Sound/") + Record->File.Replace(TEXT("\\"), TEXT("/"));
		TArray<uint8> Bytes;
		FMwWav Wav;
		if (Record->File.IsEmpty() || !Instance->DataFiles->Read(File, Bytes))
		{
			Why = FString::Printf(TEXT("file %s not found"), *File);
		}
		else if (MwParseWav(Bytes, Wav, Why))
		{
			Pcm = MakeShared<FMwPcm>();
			Pcm->Channels = Wav.Channels;
			Pcm->Rate = Wav.Rate;
			Pcm->Samples = MoveTemp(Wav.Samples);
			Pcm->Params = MwSoundRules::ParamsOf(Record->Volume, Record->MinRange, Record->MaxRange);
		}
		else
		{
			Why = FString::Printf(TEXT("%s: %s"), *File, *Why);
		}
	}
	if (!Pcm.IsValid())
	{
		UE_LOG(LogMw, Warning, TEXT("sound %s not loaded: %s"), *Id, *Why);
		if (Error)
		{
			*Error = Why;
		}
	}
	Cache.Add(Key, Pcm);
	return Pcm;
}

int32 UMwSoundSubsystem::Play(const FString& Id, double Volume, bool bLoop, double StartShare, double Pitch)
{
	return StartSound(nullptr, nullptr, Id, Volume, bLoop, StartShare, false, Pitch);
}

int32 UMwSoundSubsystem::PlayAt(AActor* Owner, const FVector& Location, const FString& Id, double Volume, bool bLoop, double StartShare, double Pitch)
{
	return StartSound(Owner, &Location, Id, Volume, bLoop, StartShare, false, Pitch);
}

int32 UMwSoundSubsystem::PlayVoice(AActor* Owner, const FVector& Location, const FString& File)
{
	// The voice of `Say` (SoundManager::say, soundmanagerimp.cpp:359-377): the file under Sound/ is streamed, not
	// held decoded, and it has no SOUN record - OpenMW plays it at the head of the actor with its own volume.
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (File.IsEmpty() || File.Equals(TEXT("null"), ESearchCase::IgnoreCase) || !World || !GEngine || !GEngine->UseSound())
	{
		return 0;
	}
	UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance());
	const FMwCachePaths Paths = FMwCachePaths::FromCommandLine(FCommandLine::Get());
	if (!Instance || !Instance->DataFiles || !Instance->DataFiles->Read(TEXT("Sound/") + File.Replace(TEXT("\\"), TEXT("/")), VoiceBytes))
	{
		++Failed;
		UE_LOG(LogMw, Warning, TEXT("sound voice %s not read"), *File);
		return 0;
	}
	UMwMusicWave* Wave = NewObject<UMwMusicWave>(this);
	FString Why;
	if (!Wave->Open(MoveTemp(VoiceBytes), Why))
	{
		++Failed;
		UE_LOG(LogMw, Warning, TEXT("sound voice %s not opened: %s"), *File, *Why);
		return 0;
	}
	UAudioComponent* Component = NewObject<UAudioComponent>(Owner ? static_cast<UObject*>(Owner) : World->GetWorldSettings());
	Component->bAutoDestroy = false;
	Component->bAllowSpatialization = true;
	Component->bOverrideAttenuation = true;
	Component->AttenuationOverrides.bAttenuate = false;
	Component->AttenuationOverrides.bSpatialize = true;
	Component->SetSound(Wave);
	Component->RegisterComponentWithWorld(World);
	Component->SetWorldLocation(Location);
	Component->SetVolumeMultiplier(float(MasterVolume));
	Component->Play();
	const int32 Handle = NextHandle++;
	FPlaying& Sound = Playing.Add(Handle);
	Sound.Id = File;
	Sound.Owner = Owner;
	Sound.bPlaced = true;
	Sound.Location = Location;
	Sound.bVoice = true;
	Components.Add(Handle, Component);
	++Started;
	return Handle;
}

int32 UMwSoundSubsystem::StartSound(AActor* Owner, const FVector* Location, const FString& Id, double Volume, bool bLoop, double StartShare, bool bNoEnv, double Pitch)
{
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (Id.IsEmpty() || !World || !GEngine || !GEngine->UseSound())
	{
		return 0;
	}
	const TSharedPtr<const FMwPcm> Pcm = Load(Id);
	if (!Pcm.IsValid())
	{
		++Failed;
		return 0;
	}
	UMwSoundWave* Wave = NewObject<UMwSoundWave>(this);
	Wave->Start(Pcm.ToSharedRef(), bLoop, StartShare);
	UAudioComponent* Component = nullptr;
	if (Location)
	{
		Component = NewObject<UAudioComponent>(Owner ? static_cast<UObject*>(Owner) : World->GetWorldSettings());
		Component->bAutoDestroy = false;
		// The gain by distance is set every frame by the rule of OpenMW; Unreal only pans the sound.
		Component->bAllowSpatialization = Pcm->Channels == 1;
		Component->bOverrideAttenuation = true;
		Component->AttenuationOverrides.bAttenuate = false;
		Component->AttenuationOverrides.bSpatialize = true;
		Component->SetSound(Wave);
		Component->RegisterComponentWithWorld(World);
		Component->SetWorldLocation(*Location);
	}
	else
	{
		Component = UGameplayStatics::CreateSound2D(World, Wave, 1.f, 1.f, 0.f, nullptr, true, false);
	}
	if (!Component)
	{
		++Failed;
		return 0;
	}
	const int32 Handle = NextHandle++;
	FPlaying& Sound = Playing.Add(Handle);
	Sound.Id = Id;
	Sound.Pcm = Pcm;
	Sound.Owner = Owner;
	Sound.bPlaced = Location != nullptr;
	Sound.Location = Location ? *Location : FVector::ZeroVector;
	Sound.Volume = Volume;
	Sound.bLoop = bLoop;
	Sound.bNoEnv = bNoEnv;
	Sound.Pitch = Pitch > 0.0 ? Pitch : 1.0;
	Components.Add(Handle, Component);
	// Silent until the next update sets its gain (a sound in the world may be out of range).
	Component->SetVolumeMultiplier(Sound.bPlaced ? 0.0001f : float(MasterVolume * Volume * Pcm->Params.Volume));
	Component->Play();
	++Started;
	return Handle;
}

void UMwSoundSubsystem::Stop(int32 Handle)
{
	if (const TObjectPtr<UAudioComponent>* Component = Components.Find(Handle))
	{
		if (*Component)
		{
			(*Component)->Stop();
			if ((*Component)->IsRegistered())
			{
				(*Component)->DestroyComponent();
			}
		}
	}
	Components.Remove(Handle);
	Playing.Remove(Handle);
}

void UMwSoundSubsystem::StopAt(const AActor* Owner, const FString& Id)
{
	TArray<int32> Handles;
	for (const TPair<int32, FPlaying>& Pair : Playing)
	{
		if (Pair.Value.Owner.Get() == Owner && Pair.Value.Id.Equals(Id, ESearchCase::IgnoreCase))
		{
			Handles.Add(Pair.Key);
		}
	}
	for (const int32 Handle : Handles)
	{
		Stop(Handle);
	}
}

void UMwSoundSubsystem::PlayStep(const FString& Id)
{
	if (Id.IsEmpty())
	{
		return;
	}
	// One line per kind of step (ground, water, swimming), not per foot.
	const FString Kind = Id.Replace(TEXT("Left"), TEXT("")).Replace(TEXT("Right"), TEXT("")).TrimEnd();
	if (Kind != LastStepId)
	{
		UE_LOG(LogMw, Display, TEXT("sound step kind=%s id=%s"), *Kind, *Id);
		LastStepId = Kind;
	}
	Play(Id, FootstepVolume);
}

TArray<FString> UMwSoundSubsystem::Describe() const
{
	TArray<FString> Lines;
	for (const TPair<int32, FPlaying>& Pair : Playing)
	{
		const FPlaying& Sound = Pair.Value;
		Lines.Add(FString::Printf(TEXT("%d %s %s volume=%.2f%s"), Pair.Key, *Sound.Id, Sound.bPlaced ? TEXT("placed") : TEXT("everywhere"),
			Sound.Volume * (Sound.Pcm.IsValid() ? Sound.Pcm->Params.Volume : 1.0), Sound.bLoop ? TEXT(" loop") : TEXT("")));
	}
	if (MusicComponent && MusicFiles.IsValidIndex(LastTrack))
	{
		Lines.Add(FString::Printf(TEXT("music %s"), *FPaths::GetCleanFilename(MusicFiles[LastTrack])));
	}
	return Lines;
}

void UMwSoundSubsystem::UpdatePlaying(const FVector& Listener, bool bUnderwater, double Now)
{
	TArray<int32> Ended;
	for (TPair<int32, FPlaying>& Pair : Playing)
	{
		FPlaying& Sound = Pair.Value;
		UAudioComponent* Component = Components.FindRef(Pair.Key);
		if (!IsValid(Component) || (Sound.bPlaced && Sound.Owner.IsStale()))
		{
			Ended.Add(Pair.Key);
			continue;
		}
		if (!Sound.bLoop)
		{
			bool bDone = false;
			if (const UMwSoundWave* Wave = Cast<UMwSoundWave>(Component->Sound))
			{
				bDone = Wave->IsDone();
			}
			else if (const UMwMusicWave* Voice = Cast<UMwMusicWave>(Component->Sound))
			{
				bDone = Voice->IsDone();
			}
			if (Sound.DoneAt == 0.0 && bDone)
			{
				Sound.DoneAt = Now;
			}
			if (Sound.DoneAt != 0.0 && Now - Sound.DoneAt > SoundTailSeconds)
			{
				Ended.Add(Pair.Key);
				continue;
			}
		}
		double Gain = MasterVolume * Sound.Volume * (Sound.Pcm.IsValid() ? Sound.Pcm->Params.Volume : 1.0);
		double Pitch = Sound.Pitch;
		if (Sound.Pcm.IsValid())
		{
			const double Distance = FVector::Dist(Listener, Sound.Location) / MwCoords::UnitsToCm;
			Gain *= MwSoundRules::Attenuation(Distance, Sound.Pcm->Params.MinDistance, Sound.Pcm->Params.MaxDistance);
		}
		if (bUnderwater && !Sound.bNoEnv)
		{
			Gain *= MwSoundRules::UnderwaterGain;
			Pitch *= MwSoundRules::UnderwaterPitch;
		}
		// A loop out of range does not run in the mixer; it starts again when the listener comes back.
		if (Sound.bPlaced && Sound.bLoop && Sound.Pcm.IsValid())
		{
			if (Gain <= 0.0 && Component->IsPlaying())
			{
				Component->Stop();
			}
			else if (Gain > 0.0 && !Component->IsPlaying())
			{
				Component->Play();
			}
		}
		Component->SetVolumeMultiplier(float(FMath::Max(Gain, 0.0001)));
		Component->SetPitchMultiplier(float(Pitch));
	}
	for (const int32 Handle : Ended)
	{
		Stop(Handle);
	}
}

void UMwSoundSubsystem::PlayExteriorSound(const FString& Id)
{
	ExteriorSounds.RemoveAll([this](int32 Handle) { return !IsPlaying(Handle); });
	if (const int32 Handle = Play(Id))
	{
		ExteriorSounds.Add(Handle);
	}
}

void UMwSoundSubsystem::TickRegion(float DeltaSeconds)
{
	UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance());
	const FMwEnvironment& Env = Instance->Environment;
	const double MinTime = MwFallback::GetFloat(Instance->EnvironmentSettings, TEXT("Weather_Minimum_Time_Between_Environmental_Sounds"));
	const double MaxTime = MwFallback::GetFloat(Instance->EnvironmentSettings, TEXT("Weather_Maximum_Time_Between_Environmental_Sounds"));
	if (!MwSoundRules::RegionSoundTick(RegionTimer, DeltaSeconds, MinTime, MaxTime, Random.FRand()))
	{
		return;
	}
	const FMwEsmRegion* Region = Instance->Content->Regions.Find(Env.Region);
	if (!Region)
	{
		return;
	}
	TArray<MwSoundRules::FRegionSound> Sounds;
	for (const FMwEsmRegionSound& Sound : Region->Sounds)
	{
		Sounds.Add({Sound.Sound, Sound.Chance});
	}
	const FString Id = MwSoundRules::RegionSoundPick(Sounds, Random.RandRange(0, MwSoundRules::RegionSoundDice(Sounds) - 1));
	if (!Id.IsEmpty())
	{
		UE_LOG(LogMw, Display, TEXT("sound region=%s id=%s next_s=%.2f"), *Env.Region, *Id, RegionTimer.TimeToNext);
		PlayExteriorSound(Id);
	}
}

void UMwSoundSubsystem::TickWeather(float DeltaSeconds)
{
	UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance());
	const FMwEnvironment& Env = Instance->Environment;
	const FMwFallback& Settings = Instance->EnvironmentSettings;
	const MwWeather::FState& State = Env.Weather;
	auto NameOf = [&Env](int32 Id) { return Env.Table.IsValidIndex(Id) ? Env.Table[Id].Name : FString(); };
	auto Setting = [&Settings](const FString& Weather, const TCHAR* Key)
	{
		return MwFallback::GetFloat(Settings, FString::Printf(TEXT("Weather_%s_%s"), *Weather, Key));
	};

	// The loop of the weather; during a change the current one fades out, then the next one fades in.
	FString Want = MwSoundRules::WeatherLoopSound(Settings, NameOf(State.Current));
	double Volume = 1.0;
	if (State.Next != MwWeather::None)
	{
		const MwSoundRules::FLoopVolume Loop = MwSoundRules::WeatherLoopVolume(1.0 - State.Factor, Setting(NameOf(State.Next), TEXT("Rain_Threshold")));
		Want = MwSoundRules::WeatherLoopSound(Settings, NameOf(Loop.bNext ? State.Next : State.Current));
		Volume = Loop.Volume;
	}
	if (Want != WeatherLoopId)
	{
		Stop(WeatherLoop);
		WeatherLoop = Want.IsEmpty() ? 0 : Play(Want, Volume, true);
		WeatherLoopId = Want;
		UE_LOG(LogMw, Display, TEXT("sound weather id=%s volume=%.2f"), Want.IsEmpty() ? TEXT("none") : *Want, Volume);
	}
	else if (FPlaying* Loop = Playing.Find(WeatherLoop))
	{
		Loop->Volume = Volume;
	}

	// Thunder: each weather of the change strikes by its own share of the sky.
	Flashes.SetNumZeroed(Env.Table.Num());
	ThunderFlash = 0.0;
	for (int32 Id = 0; Id < Env.Table.Num(); ++Id)
	{
		const bool bCurrent = Id == State.Current;
		const bool bNext = Id == State.Next;
		if (!bCurrent && !bNext)
		{
			Flashes[Id] = 0.0;
			continue;
		}
		const FString Name = NameOf(Id);
		const double Ratio = State.Next == MwWeather::None ? 1.0 : bNext ? 1.0 - State.Factor : State.Factor;
		const MwSoundRules::FThunder Thunder = MwSoundRules::ThunderStep(Flashes[Id], Ratio, DeltaSeconds, Setting(Name, TEXT("Thunder_Frequency")),
			Setting(Name, TEXT("Thunder_Threshold")), Setting(Name, TEXT("Flash_Decrement")), Random.FRand(), Random.RandRange(0, 3));
		Flashes[Id] = Thunder.Flash;
		ThunderFlash += Thunder.Flash;
		if (Thunder.Sound >= 0)
		{
			const FString* Sound = Settings.Find(FString::Printf(TEXT("weather_%s_thunder_sound_id_%d"), *Name.ToLower(), Thunder.Sound));
			UE_LOG(LogMw, Display, TEXT("sound thunder id=%s flash=%.2f"), Sound ? **Sound : TEXT("none"), Thunder.Flash);
			if (Sound)
			{
				PlayExteriorSound(Sound->TrimStartAndEnd());
			}
		}
	}
}

const TArray<FString>& UMwSoundSubsystem::GetMusicFiles()
{
	if (!bMusicListed)
	{
		bMusicListed = true;
		const FString Dir = FPaths::Combine(FMwCachePaths::FromCommandLine(FCommandLine::Get()).DataDir, TEXT("Music"), TEXT("Explore"));
		TArray<FString> Names;
		IFileManager::Get().FindFiles(Names, *FPaths::Combine(Dir, TEXT("*.mp3")), true, false);
		Names.Sort();
		for (const FString& Name : Names)
		{
			MusicFiles.Add(FPaths::Combine(Dir, Name));
		}
		UE_LOG(LogMw, Display, TEXT("music files=%d dir=%s"), MusicFiles.Num(), *Dir);
	}
	return MusicFiles;
}

void UMwSoundSubsystem::TickMusic()
{
	UWorld* World = GetGameInstance()->GetWorld();
	if (!World || !GEngine || !GEngine->UseSound() || (MusicComponent && Music && !Music->IsDone()))
	{
		if (MusicComponent)
		{
			MusicComponent->SetVolumeMultiplier(float(FMath::Max(MasterVolume * MusicVolume, 0.0001)));
		}
		return;
	}
	if (MusicComponent)
	{
		MusicComponent->Stop();
		MusicComponent = nullptr;
		Music = nullptr;
	}
	const TArray<FString>& Files = GetMusicFiles();
	// The roll is taken modulo the tracks left in the round.
	const int32 Track = MwSoundRules::NextTrack(Tracklist, Files.Num(), LastTrack, Random.RandRange(0, 1 << 20));
	if (!Files.IsValidIndex(Track))
	{
		return;
	}
	LastTrack = Track;
	TArray<uint8> Bytes;
	FString Error;
	UMwMusicWave* Wave = NewObject<UMwMusicWave>(this);
	if (!FFileHelper::LoadFileToArray(Bytes, *Files[Track]) || !Wave->Open(MoveTemp(Bytes), Error))
	{
		UE_LOG(LogMw, Warning, TEXT("music %s not played: %s"), *Files[Track], Error.IsEmpty() ? TEXT("cannot read the file") : *Error);
		++Failed;
		return;
	}
	UAudioComponent* Component = UGameplayStatics::CreateSound2D(World, Wave, float(MasterVolume * MusicVolume), 1.f, 0.f, nullptr, true, false);
	if (!Component)
	{
		++Failed;
		return;
	}
	Music = Wave;
	MusicComponent = Component;
	MusicComponent->Play();
	UE_LOG(LogMw, Display, TEXT("music track=%s left_in_round=%d"), *FPaths::GetCleanFilename(Files[Track]), Tracklist.Num());
}

FString UMwSoundSubsystem::TitleMusicFile()
{
	if (bTitleLooked)
	{
		return TitleFile;
	}
	bTitleLooked = true;
	UMwGameInstance* Instance = GetGameInstance() ? Cast<UMwGameInstance>(GetGameInstance()) : nullptr;
	if (Instance && Instance->DataFiles.IsValid())
	{
		TitleFile = MwStart::TitleMusicFile(*Instance->DataFiles);
	}
	if (TitleFile.IsEmpty())
	{
		// The folder of the Data Files as it is on the disk: Music/Special/morrowind title.mp3.
		const FString Dir = FPaths::Combine(FMwCachePaths::FromCommandLine(FCommandLine::Get()).DataDir,
			TEXT("Music"), TEXT("Special"));
		TArray<FString> Names;
		IFileManager::Get().FindFiles(Names, *FPaths::Combine(Dir, TEXT("*.mp3")), true, false);
		for (const FString& Name : Names)
		{
			if (Name.ToLower().Contains(TEXT("title")))
			{
				TitleFile = FPaths::Combine(Dir, Name);
				break;
			}
		}
	}
	UE_LOG(LogMw, Display, TEXT("title music: %s"), TitleFile.IsEmpty() ? TEXT("none in the Data Files") : *TitleFile);
	return TitleFile;
}

void UMwSoundSubsystem::StopTitleMusic()
{
	if (TitleComponent == nullptr)
	{
		return;
	}
	TitleComponent->Stop();
	TitleComponent = nullptr;
	TitleMusic = nullptr;
	UE_LOG(LogMw, Display, TEXT("title music stopped, the world takes its own music"));
}

/* The loop of the title (spec 4 of runtime step 40): the file is read whole and played; when the wave reports its
   end, the same file is opened again, so the music goes on while the screen is up. The world music is not touched:
   TickMusic is not called while the screen is open, and it starts on the frame after the screen is closed. */
void UMwSoundSubsystem::TickTitleMusic()
{
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (World == nullptr || !GEngine || !GEngine->UseSound())
	{
		return;
	}
	if (TitleComponent && TitleMusic && !TitleMusic->IsDone())
	{
		TitleComponent->SetVolumeMultiplier(float(FMath::Max(MasterVolume * MusicVolume, 0.0001)));
		return;
	}
	if (TitleComponent)
	{
		TitleComponent->Stop();
		TitleComponent = nullptr;
		TitleMusic = nullptr;
	}
	const FString File = TitleMusicFile();
	if (File.IsEmpty())
	{
		return;
	}
	TArray<uint8> Bytes;
	FString Error;
	UMwGameInstance* Instance = GetGameInstance() ? Cast<UMwGameInstance>(GetGameInstance()) : nullptr;
	if (Instance && Instance->DataFiles.IsValid() && !Instance->DataFiles->Read(File, Bytes))
	{
		Error = TEXT("the Data Files do not give the file");
	}
	else if (Bytes.IsEmpty() && !FFileHelper::LoadFileToArray(Bytes, *File))
	{
		Error = TEXT("cannot read the file");
	}
	UMwMusicWave* Wave = NewObject<UMwMusicWave>(this);
	if (Bytes.Num() == 0 || !Wave->Open(MoveTemp(Bytes), Error))
	{
		UE_LOG(LogMw, Warning, TEXT("title music %s not played: %s"), *File, Error.IsEmpty() ? TEXT("cannot read the file") : *Error);
		++Failed;
		return;
	}
	UAudioComponent* Component = UGameplayStatics::CreateSound2D(World, Wave, float(MasterVolume * MusicVolume), 1.f, 0.f, nullptr, true, false);
	if (Component == nullptr)
	{
		++Failed;
		return;
	}
	TitleMusic = Wave;
	TitleComponent = Component;
	TitleComponent->Play();
	UE_LOG(LogMw, Display, TEXT("title music %s playing on the start screen"), *FPaths::GetCleanFilename(File));
}

void UMwSoundSubsystem::Tick(float DeltaSeconds)
{
	UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance());
	UWorld* World = Instance ? Instance->GetWorld() : nullptr;
	if (!World)
	{
		return;
	}
	if (!bSeeded)
	{
		Random.Initialize(FPlatformTime::Cycles());
		bSeeded = true;
	}
	FVector Listener = FVector::ZeroVector;
	bool bUnderwater = false;
	if (Instance != nullptr && Instance->StartScreenOpen())
	{
		/* Runtime step 40, spec 4: the title music of the start screen. Nothing of the world is built behind the
		 screen, so the region, the weather and the music of the island are not asked for; the loop of the title is
		 what plays until a button closes the screen. */
		TickTitleMusic();
		return;
	}
	if (const APlayerController* PC = World->GetFirstPlayerController(); PC && PC->PlayerCameraManager)
	{
		Listener = PC->PlayerCameraManager->GetCameraLocation();
		if (const AMwWalkPawn* Walk = Cast<AMwWalkPawn>(PC->GetPawn()))
		{
			const TOptional<double> Water = Walk->GetWaterLevelZ();
			bUnderwater = Water.IsSet() && Listener.Z < Water.GetValue();
		}
	}
	if (Instance->Environment.bReady && Instance->Content.IsValid())
	{
		if (SoundOnIsland(World))
		{
			if (!Instance->Environment.Region.IsEmpty())
			{
				TickRegion(DeltaSeconds);
			}
			TickWeather(DeltaSeconds);
		}
		else
		{
			// A region sound or a thunder clap already playing on the same map must stop at the door.
			for (const int32 Handle : ExteriorSounds)
			{
				Stop(Handle);
			}
			ExteriorSounds.Reset();
			Stop(WeatherLoop);
			WeatherLoop = 0;
			WeatherLoopId.Reset();
			ThunderFlash = 0.0;
		}
		TickMusic();
		// The loop of being under water, as OpenMW plays it.
		if (bUnderwater && !IsPlaying(UnderwaterLoop))
		{
			UnderwaterLoop = StartSound(nullptr, nullptr, TEXT("Underwater"), 1.0, true, 0.0, true, 1.0);
		}
		else if (!bUnderwater && UnderwaterLoop != 0)
		{
			Stop(UnderwaterLoop);
			UnderwaterLoop = 0;
		}
	}
	UpdatePlaying(Listener, bUnderwater, FPlatformTime::Seconds());
}
