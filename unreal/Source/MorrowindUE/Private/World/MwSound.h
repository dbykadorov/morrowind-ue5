#pragma once

#include "CoreMinimal.h"
#include "Data/MwMp3.h"
#include "Data/MwSoundRules.h"
#include "Sound/SoundWaveProcedural.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Tickable.h"
#include "MwSound.generated.h"

class UAudioComponent;

// A sound of the game decoded to PCM, with the volume and the ranges of its SOUN record.
struct FMwPcm
{
	int32 Channels = 1;
	int32 Rate = 22050;
	TArray<int16> Samples;
	MwSoundRules::FParams Params;
};

// Plays a decoded sound: the mixer pulls samples from the shared PCM. One wave per playing sound.
UCLASS()
class UMwSoundWave : public USoundWaveProcedural
{
	GENERATED_BODY()

public:
	// StartShare 0..1: how far into the sound the playback starts (doors).
	void Start(TSharedRef<const FMwPcm> InPcm, bool bInLoop, double StartShare);
	virtual int32 OnGeneratePCMAudio(TArray<uint8>& OutAudio, int32 NumSamples) override;
	// A sound that does not loop has given its last sample.
	bool IsDone() const { return bDone; }

private:
	TSharedPtr<const FMwPcm> Pcm;
	int64 Cursor = 0;
	bool bLoopPcm = false;
	FThreadSafeBool bDone;
};

// Plays an MP3 file as it is decoded (the music is never held decoded as a whole).
UCLASS()
class UMwMusicWave : public USoundWaveProcedural
{
	GENERATED_BODY()

public:
	bool Open(TArray<uint8>&& Bytes, FString& Error);
	virtual int32 OnGeneratePCMAudio(TArray<uint8>& OutAudio, int32 NumSamples) override;
	bool IsDone() const { return bDone; }

private:
	FMwMp3Stream Stream;
	TArray<int16> Pending;
	FThreadSafeBool bDone;
};

// The sound of the game (runtime step 12), as OpenMW's sound manager plays it: sounds by the id of their SOUN
// record, with the volume and the ranges of the record; a sound in the world fades with distance by the rule of
// MwSoundRules::Attenuation. Lives in the game instance: music and sounds without a place go on across map changes.
// Every frame it also runs what plays by itself: the sounds of the region, the loop of the weather, thunder, music.
UCLASS()
class UMwSoundSubsystem : public UGameInstanceSubsystem, public FTickableGameObject
{
	GENERATED_BODY()

public:
	// Shares of the master volume, as OpenMW's default settings.
	static constexpr double MusicVolume = 0.5;
	static constexpr double FootstepVolume = 0.2;

	virtual void Deinitialize() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UMwSoundSubsystem, STATGROUP_Tickables); }
	virtual bool IsTickable() const override { return !IsTemplate(); }
	virtual UWorld* GetTickableGameObjectWorld() const override;

	// A sound without a place (heard at its volume wherever the player is); it survives a map change. 0 when the
	// sound is unknown or cannot be played; otherwise a handle for Stop.
	// Pitch is OpenMW's pitch argument of PlaySoundVP / PlaySound3DVP (soundextensions.cpp is not in the vendored
	// copy; soundmanagerimp.cpp:508 `params.mPitch = pitch`), 1.0 for a sound that does not change its pitch.
	int32 Play(const FString& Id, double Volume = 1.0, bool bLoop = false, double StartShare = 0.0, double Pitch = 1.0);
	// A sound at a place of the world; it ends with its owner.
	int32 PlayAt(AActor* Owner, const FVector& Location, const FString& Id, double Volume = 1.0, bool bLoop = false, double StartShare = 0.0, double Pitch = 1.0);
	void Stop(int32 Handle);
	// The voice file of `Say` (SoundManager::say): the file under Sound/ streamed at that place. 0 when it is not there.
	int32 PlayVoice(AActor* Owner, const FVector& Location, const FString& File);
	// Stops the sounds with this id started at this owner (a door that turns back).
	void StopAt(const AActor* Owner, const FString& Id);
	bool IsPlaying(int32 Handle) const { return Playing.Contains(Handle); }

	// The sound of one step of the player.
	void PlayStep(const FString& Id);
	// What is playing now, one line per sound (mw.sounds).
	TArray<FString> Describe() const;
	// The sound decoded, or null with Error (mw.verify_sounds).
	TSharedPtr<const FMwPcm> Load(const FString& Id, FString* Error = nullptr);
	// The music files of the play list, in the order of their indices.
	const TArray<FString>& GetMusicFiles();

	/* Runtime step 40, spec 4: the title music of the start screen. Music/Special/morrowind title.mp3 of the Data
	 Files plays by itself while the screen is up, and stops when a button takes the player into the world, where
	 the ordinary music of the region starts. StartTitleMusic is called by the screen, StopTitleMusic by the button
	 that leaves it; Tick keeps the loop going while the screen is open. */
	void StopTitleMusic();
	bool TitlePlaying() const { return TitleComponent != nullptr; }

	// How much a thunder strike lights the world now (added to the colours of the fog, the ambient and the sun).
	double GetThunderFlash() const { return ThunderFlash; }

	double MasterVolume = 1.0;
	// Counters since the start, for control runs.
	int32 Started = 0;
	int32 Failed = 0;

private:
	struct FPlaying
	{
		FString Id;
		TSharedPtr<const FMwPcm> Pcm;
		TWeakObjectPtr<AActor> Owner;
		bool bPlaced = false;
		FVector Location = FVector::ZeroVector;
		double Volume = 1.0;
		bool bLoop = false;
		// No underwater change of gain and pitch (the underwater loop itself, music).
		bool bNoEnv = false;
		// The pitch of the script that started it (PlaySound3DVP), 1.0 for the sounds of the world.
		double Pitch = 1.0;
		// A voice file of `Say`: no SOUN record, so no volume of a record and no range of its own.
		bool bVoice = false;
		// Real seconds when the wave reported its end; the component stops a moment later.
		double DoneAt = 0.0;
	};

	int32 StartSound(AActor* Owner, const FVector* Location, const FString& Id, double Volume, bool bLoop, double StartShare, bool bNoEnv, double Pitch);
	void UpdatePlaying(const FVector& Listener, bool bUnderwater, double Now);
	void PlayExteriorSound(const FString& Id);
	void TickRegion(float DeltaSeconds);
	void TickWeather(float DeltaSeconds);
	void TickMusic();
	void TickTitleMusic();
	// The file of the title music in the Data Files of the run, empty when there is none.
	FString TitleMusicFile();

	UPROPERTY()
	TMap<int32, TObjectPtr<UAudioComponent>> Components;
	UPROPERTY()
	TObjectPtr<UAudioComponent> MusicComponent;
	UPROPERTY()
	TObjectPtr<UMwMusicWave> Music;
	UPROPERTY()
	TObjectPtr<UAudioComponent> TitleComponent;
	UPROPERTY()
	TObjectPtr<UMwMusicWave> TitleMusic;
	// The file the title loop plays, found once per process.
	FString TitleFile;
	bool bTitleLooked = false;

	TMap<int32, FPlaying> Playing;
	// Decoded sounds by lower-cased id; null for one that could not be loaded (asked once).
	TMap<FString, TSharedPtr<const FMwPcm>> Cache;
	// The bytes of the voice file being opened (a few megabytes, kept out of the stack of the caller).
	TArray<uint8> VoiceBytes;
	int32 NextHandle = 1;
	FRandomStream Random;
	bool bSeeded = false;

	MwSoundRules::FRegionTimer RegionTimer;
	TArray<int32> ExteriorSounds;
	int32 WeatherLoop = 0;
	FString WeatherLoopId;
	int32 UnderwaterLoop = 0;
	// Flash brightness per weather (only a thunderstorm has any).
	TArray<double> Flashes;
	double ThunderFlash = 0.0;
	FString LastStepId;

	TArray<FString> MusicFiles;
	bool bMusicListed = false;
	TArray<int32> Tracklist;
	int32 LastTrack = -1;
};
