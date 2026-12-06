#include "CoreMinimal.h"
#include "Data/MwFallback.h"
#include "Data/MwSoundRules.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSoundRulesTest, "MorrowindUE.Data.SoundRules", MW_TEST_FLAGS)

namespace
{
	constexpr double SoundRulesTol = 1e-9;

	// One number of a two element result array of the fixture.
	void SoundRulesCheckPair(FAutomationTestBase& T, const FString& What, const TSharedPtr<FJsonObject>& Case, const FString& Field, double First, double Second)
	{
		const TArray<TSharedPtr<FJsonValue>>& Result = Case->GetArrayField(Field);
		if (!T.TestTrue(What + TEXT(" ") + Field + TEXT(" size"), Result.Num() == 2))
		{
			return;
		}
		T.TestEqual(What + TEXT(" ") + Field + TEXT(" first"), First, Result[0]->AsNumber(), SoundRulesTol);
		T.TestEqual(What + TEXT(" ") + Field + TEXT(" second"), Second, Result[1]->AsNumber(), SoundRulesTol);
	}

	// The tracklist of the fixture after one step of the round.
	void SoundRulesCheckTracklist(FAutomationTestBase& T, const FString& What, const TSharedPtr<FJsonObject>& Case, const TArray<int32>& Actual)
	{
		const TArray<TSharedPtr<FJsonValue>>& Expected = Case->GetArrayField(TEXT("tracklist"));
		if (!T.TestTrue(What + TEXT(" tracklist size"), Actual.Num() == Expected.Num()))
		{
			return;
		}
		for (int32 Index = 0; Index < Expected.Num(); ++Index)
		{
			T.TestEqual(What + TEXT(" tracklist ") + FString::FromInt(Index), Actual[Index], int32(Expected[Index]->AsNumber()));
		}
	}
}

bool FMwSoundRulesTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("sound_rules.json"));
	if (!TestNotNull(TEXT("sound_rules.json"), Json.Get()))
	{
		return false;
	}

	// The weather loops are read on the settings of the repository.
	FMwFallback Settings;
	const FString CfgPath = FPaths::Combine(MwTest::FixtureDir(), TEXT(".."), TEXT(".."), TEXT(".."), TEXT("config"), TEXT("fallback.cfg"));
	if (!TestTrue(TEXT("config/fallback.cfg"), MwFallback::Load(CfgPath, FString(), Settings)))
	{
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>& Params = Json->GetArrayField(TEXT("params"));
	if (!TestTrue(TEXT("params not empty"), Params.Num() > 0))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : Params)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const TArray<TSharedPtr<FJsonValue>>& Bytes = Case->GetArrayField(TEXT("bytes"));
		if (!TestTrue(TEXT("params bytes size"), Bytes.Num() == 3))
		{
			continue;
		}
		const int32 Volume = int32(Bytes[0]->AsNumber());
		const int32 MinRange = int32(Bytes[1]->AsNumber());
		const int32 MaxRange = int32(Bytes[2]->AsNumber());
		const FString Name = FString::Printf(TEXT("params %d %d %d"), Volume, MinRange, MaxRange);
		const MwSoundRules::FParams Actual = MwSoundRules::ParamsOf(Volume, MinRange, MaxRange);
		TestEqual(Name + TEXT(" volume"), Actual.Volume, Case->GetNumberField(TEXT("volume")), SoundRulesTol);
		TestEqual(Name + TEXT(" min_distance"), Actual.MinDistance, Case->GetNumberField(TEXT("min_distance")), SoundRulesTol);
		TestEqual(Name + TEXT(" max_distance"), Actual.MaxDistance, Case->GetNumberField(TEXT("max_distance")), SoundRulesTol);
	}

	const TArray<TSharedPtr<FJsonValue>>& Attenuation = Json->GetArrayField(TEXT("attenuation"));
	if (!TestTrue(TEXT("attenuation not empty"), Attenuation.Num() > 0))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : Attenuation)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const double Distance = Case->GetNumberField(TEXT("distance"));
		const double MinDistance = Case->GetNumberField(TEXT("min"));
		const double MaxDistance = Case->GetNumberField(TEXT("max"));
		const FString Name = FString::Printf(TEXT("attenuation %g"), Distance);
		TestEqual(Name, MwSoundRules::Attenuation(Distance, MinDistance, MaxDistance), Case->GetNumberField(TEXT("gain")), SoundRulesTol);
	}

	// One timer stepped through the items in order, starting from a default timer.
	const TArray<TSharedPtr<FJsonValue>>& Ticks = Json->GetArrayField(TEXT("region_ticks"));
	if (!TestTrue(TEXT("region_ticks not empty"), Ticks.Num() > 0))
	{
		return false;
	}
	MwSoundRules::FRegionTimer Timer;
	for (const TSharedPtr<FJsonValue>& Value : Ticks)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const double Seconds = Case->GetNumberField(TEXT("seconds"));
		const double Roll = Case->GetNumberField(TEXT("roll"));
		const FString Name = FString::Printf(TEXT("region tick %g %g"), Seconds, Roll);
		const bool bDue = MwSoundRules::RegionSoundTick(Timer, Seconds, 1.0, 5.0, Roll);
		TestEqual(Name + TEXT(" due"), bDue, Case->GetBoolField(TEXT("due")));
		const TSharedPtr<FJsonObject> State = Case->GetObjectField(TEXT("state"));
		TestEqual(Name + TEXT(" time_passed"), Timer.TimePassed, State->GetNumberField(TEXT("time_passed")), SoundRulesTol);
		TestEqual(Name + TEXT(" time_to_next"), Timer.TimeToNext, State->GetNumberField(TEXT("time_to_next")), SoundRulesTol);
	}

	const TArray<TSharedPtr<FJsonValue>>& Picks = Json->GetArrayField(TEXT("region_picks"));
	if (!TestTrue(TEXT("region_picks not empty"), Picks.Num() > 0))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : Picks)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		TArray<MwSoundRules::FRegionSound> Sounds;
		for (const TSharedPtr<FJsonValue>& Entry : Case->GetArrayField(TEXT("sounds")))
		{
			const TArray<TSharedPtr<FJsonValue>>& Pair = Entry->AsArray();
			if (Pair.Num() != 2)
			{
				continue;
			}
			MwSoundRules::FRegionSound Sound;
			Sound.Sound = Pair[0]->AsString();
			Sound.Chance = int32(Pair[1]->AsNumber());
			Sounds.Add(Sound);
		}
		const int32 Roll = Case->GetIntegerField(TEXT("roll"));
		const FString Name = FString::Printf(TEXT("region pick %d"), Roll);
		TestEqual(Name + TEXT(" dice"), MwSoundRules::RegionSoundDice(Sounds), Case->GetIntegerField(TEXT("dice")));
		TestEqual(Name + TEXT(" sound"), MwSoundRules::RegionSoundPick(Sounds, Roll), Case->GetStringField(TEXT("sound")));
	}

	const TArray<TSharedPtr<FJsonValue>>& WeatherLoops = Json->GetArrayField(TEXT("weather_loops"));
	if (!TestTrue(TEXT("weather_loops not empty"), WeatherLoops.Num() > 0))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : WeatherLoops)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const FString Weather = Case->GetStringField(TEXT("weather"));
		TestEqual(TEXT("weather loop ") + Weather, MwSoundRules::WeatherLoopSound(Settings, Weather), Case->GetStringField(TEXT("sound")));
	}

	const TArray<TSharedPtr<FJsonValue>>& LoopVolumes = Json->GetArrayField(TEXT("loop_volumes"));
	if (!TestTrue(TEXT("loop_volumes not empty"), LoopVolumes.Num() > 0))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : LoopVolumes)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const double Factor = Case->GetNumberField(TEXT("factor"));
		const double Threshold = Case->GetNumberField(TEXT("threshold"));
		const FString Name = FString::Printf(TEXT("loop volume %g %g"), Factor, Threshold);
		const MwSoundRules::FLoopVolume Actual = MwSoundRules::WeatherLoopVolume(Factor, Threshold);
		TestEqual(Name + TEXT(" which"), Actual.bNext, Case->GetStringField(TEXT("which")) == TEXT("next"));
		TestEqual(Name + TEXT(" volume"), Actual.Volume, Case->GetNumberField(TEXT("volume")), SoundRulesTol);
	}

	const TArray<TSharedPtr<FJsonValue>>& ThunderSteps = Json->GetArrayField(TEXT("thunder_steps"));
	if (!TestTrue(TEXT("thunder_steps not empty"), ThunderSteps.Num() > 0))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : ThunderSteps)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const TArray<TSharedPtr<FJsonValue>>& Args = Case->GetArrayField(TEXT("args"));
		if (!TestTrue(TEXT("thunder args size"), Args.Num() == 8))
		{
			continue;
		}
		const double Flash = Args[0]->AsNumber();
		const double Ratio = Args[1]->AsNumber();
		const double Seconds = Args[2]->AsNumber();
		const double Frequency = Args[3]->AsNumber();
		const double Threshold = Args[4]->AsNumber();
		const double Decrement = Args[5]->AsNumber();
		const double Roll = Args[6]->AsNumber();
		const int32 Distance = int32(Args[7]->AsNumber());
		const FString Name = FString::Printf(TEXT("thunder step %g %g %g %g %g %g %g %d"), Flash, Ratio, Seconds, Frequency, Threshold, Decrement, Roll, Distance);
		const MwSoundRules::FThunder Actual = MwSoundRules::ThunderStep(Flash, Ratio, Seconds, Frequency, Threshold, Decrement, Roll, Distance);
		TestEqual(Name + TEXT(" flash"), Actual.Flash, Case->GetNumberField(TEXT("flash")), SoundRulesTol);
		TestEqual(Name + TEXT(" sound"), Actual.Sound, Case->GetIntegerField(TEXT("sound")));
	}

	const TArray<TSharedPtr<FJsonValue>>& Footsteps = Json->GetArrayField(TEXT("footsteps"));
	if (!TestTrue(TEXT("footsteps not empty"), Footsteps.Num() > 0))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : Footsteps)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const bool bLeft = Case->GetBoolField(TEXT("left"));
		const bool bFlying = Case->GetBoolField(TEXT("flying"));
		const bool bSwimming = Case->GetBoolField(TEXT("swimming"));
		const bool bInWater = Case->GetBoolField(TEXT("in_water"));
		const bool bOnGround = Case->GetBoolField(TEXT("on_ground"));
		const FString Name = FString::Printf(TEXT("footstep %d %d %d %d %d"), bLeft ? 1 : 0, bFlying ? 1 : 0, bSwimming ? 1 : 0, bInWater ? 1 : 0, bOnGround ? 1 : 0);
		TestEqual(Name, MwSoundRules::FootstepSound(bLeft, bFlying, bSwimming, bInWater, bOnGround), Case->GetStringField(TEXT("sound")));
	}

	const TArray<TSharedPtr<FJsonValue>>& StepsDue = Json->GetArrayField(TEXT("steps_due"));
	if (!TestTrue(TEXT("steps_due not empty"), StepsDue.Num() > 0))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : StepsDue)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const double Before = Case->GetNumberField(TEXT("before"));
		const double After = Case->GetNumberField(TEXT("after"));
		const double Stride = Case->GetNumberField(TEXT("stride"));
		const FString Name = FString::Printf(TEXT("steps due %g %g %g"), Before, After, Stride);
		TestEqual(Name, MwSoundRules::StepsDue(Before, After, Stride), Case->GetIntegerField(TEXT("steps")));
	}

	// One tracklist stepped through the items in order, starting empty with 3 files.
	const TArray<TSharedPtr<FJsonValue>>& Tracks = Json->GetArrayField(TEXT("tracks"));
	if (!TestTrue(TEXT("tracks not empty"), Tracks.Num() > 0))
	{
		return false;
	}
	TArray<int32> Tracklist;
	for (const TSharedPtr<FJsonValue>& Value : Tracks)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const int32 Roll = Case->GetIntegerField(TEXT("roll"));
		const int32 LastPlayed = Case->GetIntegerField(TEXT("last_played"));
		const FString Name = FString::Printf(TEXT("track %d after %d"), Roll, LastPlayed);
		const int32 Track = MwSoundRules::NextTrack(Tracklist, 3, LastPlayed, Roll);
		TestEqual(Name + TEXT(" track"), Track, Case->GetIntegerField(TEXT("track")));
		SoundRulesCheckTracklist(*this, Name, Case, Tracklist);
	}

	const TArray<TSharedPtr<FJsonValue>>& DoorOffsets = Json->GetArrayField(TEXT("door_offsets"));
	if (!TestTrue(TEXT("door_offsets not empty"), DoorOffsets.Num() > 0))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : DoorOffsets)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const bool bOpening = Case->GetBoolField(TEXT("opening"));
		const double Angle = Case->GetNumberField(TEXT("angle"));
		const FString Name = FString::Printf(TEXT("door offset %d %g"), bOpening ? 1 : 0, Angle);
		TestEqual(Name, MwSoundRules::DoorSoundOffset(bOpening, Angle), Case->GetNumberField(TEXT("offset")), SoundRulesTol);
	}

	const TArray<TSharedPtr<FJsonValue>>& Underwater = Json->GetArrayField(TEXT("underwater"));
	if (!TestTrue(TEXT("underwater not empty"), Underwater.Num() > 0))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : Underwater)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const double Gain = Case->GetNumberField(TEXT("gain"));
		const double Pitch = Case->GetNumberField(TEXT("pitch"));
		const FString Name = FString::Printf(TEXT("underwater %g %g"), Gain, Pitch);
		SoundRulesCheckPair(*this, Name, Case, TEXT("result"), Gain * MwSoundRules::UnderwaterGain, Pitch * MwSoundRules::UnderwaterPitch);
	}

	return true;
}
