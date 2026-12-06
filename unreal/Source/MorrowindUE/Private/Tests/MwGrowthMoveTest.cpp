/* Runtime step 42: the movement part of the growth step (Data/MwGrowth.h) is checked against the three ESMs.
   The player is the Dark Elf male Battlemage of Fay, the same one MwStatsTest builds. Every expected number is
   computed in the test from the GMST of the load order and the formulas of Data/MwGrowth.h. */

#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwGrowth.h"
#include "Data/MwStats.h"
#include "Data/MwWalkRules.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/MwTestUtil.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwGrowthMoveTest, "MorrowindUE.Data.Growth.Move", MW_TEST_FLAGS)

static FString T3aEsmPath(const FString& Name)
{
	// the same way MwStatsTest finds the three ESMs
	const FString Repo = FPaths::Combine(FPaths::ProjectDir(), TEXT(".."));
	const FString Direct = FPaths::Combine(Repo, TEXT("runtime"), TEXT("mw"), Name);
	if (FPaths::FileExists(Direct))
	{
		return Direct;
	}
	FString Text;
	TSharedPtr<FJsonObject> Json;
	if (FFileHelper::LoadFileToString(Text, *FPaths::Combine(Repo, TEXT("config"), TEXT("paths.json")))
		&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) && Json.IsValid())
	{
		const FString Other = FPaths::Combine(Json->GetStringField(TEXT("morrowind_data_path")), Name);
		if (FPaths::FileExists(Other))
		{
			return Other;
		}
	}
	return FString();
}

static double T3aAbs(double Value)
{
	return Value < 0.0 ? -Value : Value;
}

bool FMwGrowthMoveTest::RunTest(const FString&)
{
	const FString Morrowind = T3aEsmPath(TEXT("Morrowind.esm"));
	const FString Tribunal = T3aEsmPath(TEXT("Tribunal.esm"));
	const FString Bloodmoon = T3aEsmPath(TEXT("Bloodmoon.esm"));
	if (Morrowind.IsEmpty() || Tribunal.IsEmpty() || Bloodmoon.IsEmpty())
	{
		AddWarning(TEXT("Morrowind.esm, Tribunal.esm or Bloodmoon.esm is missing: the movement growth is not checked"));
		return true;
	}

	FMwContent Content;
	FString Error;
	if (!TestTrue(TEXT("the three ESM read"), MwLoadContent({ Morrowind, Tribunal, Bloodmoon }, Content, Error)))
	{
		return false;
	}

	const FMwEsmClass* Class = Content.Classes.Find(TEXT("battlemage"));
	FMwActorStats Player;
	if (!TestNotNull(TEXT("battlemage"), Class)
		|| !TestTrue(TEXT("the player builds"), MwStats::BuildPlayer(Content, TEXT("Dark Elf"), false, TEXT("Battlemage"), TEXT("Fay"), Player, Error)))
	{
		return false;
	}

	// (a) PlayerInputs: Speed/Athletics/Acrobatics are the player's Attributes[4], Skills[8] and Skills[20],
	// NormEncumbrance is 0 at weight 0.
	{
		const MwWalkRules::PlayerInputs In = MwGrowth::PlayerInputs(Content, Player, 0.0);
		TestEqual(TEXT("Speed"), In.Speed, Player.Attributes[4].Value());
		TestEqual(TEXT("Athletics"), In.Athletics, Player.Skills[8].Value());
		TestEqual(TEXT("Acrobatics"), In.Acrobatics, Player.Skills[20].Value());
		TestEqual(TEXT("NormEncumbrance"), In.NormEncumbrance, 0.0);
	}

	// (b) Fatigue at Base; 10 ticks of Dt = 1.0 with bMoving, bRunning. The expected value is the same loop
	// with plain floats: move loss (not overloaded) then the return, clamped per tick.
	{
		FMwActorStats Tick = Player;
		Tick.Fatigue.Current = Tick.Fatigue.Base;
		FMwLevelProgress Progress;
		FMwMoveCounters Counters;
		const double NormEnc = 0.0; // weight 0
		const float RunLoss = Content.GmstNumber(TEXT("fFatigueRunBase"), 0.0) + NormEnc * Content.GmstNumber(TEXT("fFatigueRunMult"), 0.0);
		const float Return = Content.GmstNumber(TEXT("fFatigueReturnBase"), 0.0) + Content.GmstNumber(TEXT("fFatigueReturnMult"), 0.0) * Tick.Attributes[5].Value();
		float Expected = Tick.Fatigue.Base;
		for (int32 I = 0; I < 10; ++I)
		{
			// move loss: not overloaded, running and moving
			const float Loss = RunLoss * 1.0f;
			if (Expected >= 0.0f)
			{
				Expected = FMath::Max(0.0f, Expected - Loss);
			}
			else
			{
				Expected -= Loss;
			}
			// return
			if (Expected < Tick.Fatigue.Base)
			{
				Expected = FMath::Min(Tick.Fatigue.Base, Expected + 1.0f * Return);
			}
		}
		FMwMoveSample Sample;
		Sample.Dt = 1.0f;
		Sample.bMoving = true;
		Sample.bRunning = true;
		for (int32 I = 0; I < 10; ++I)
		{
			MwGrowth::TickPlayer(Content, *Class, Sample, 0.0, Tick, Progress, Counters);
		}
		TestTrue(TEXT("fatigue after 10 ticks"), T3aAbs(Tick.Fatigue.Current - Expected) < 0.01);
		// character.cpp counts a use only while the seconds are above 1: ten whole seconds give nine uses and leave
		// exactly one second in the counter.
		TestTrue(TEXT("SecondsRunning == 1"), FMath::Abs(Counters.SecondsRunning - 1.0f) < 0.001f);
		TestTrue(TEXT("athletics progress or skill up"), Progress.SkillProgress[8] > 0.0f || Tick.Skills[8].Base > Player.Skills[8].Base);
	}

	// (c) Fatigue at 1, one tick of running with Dt = 1 and a big loss: Current is not below 0.
	{
		FMwActorStats Tick = Player;
		Tick.Fatigue.Current = 1.0f;
		FMwLevelProgress Progress;
		FMwMoveCounters Counters;
		FMwMoveSample Sample;
		Sample.Dt = 1.0f;
		Sample.bMoving = true;
		Sample.bRunning = true;
		MwGrowth::TickPlayer(Content, *Class, Sample, 0.0, Tick, Progress, Counters);
		TestTrue(TEXT("fatigue not below 0"), Tick.Fatigue.Current >= 0.0f);
	}

	// (d) Fatigue at Base, one tick with bJumped and Dt = 0: Current == Base - JumpFatigueLoss(0); Acrobatics progress > 0.
	{
		FMwActorStats Tick = Player;
		Tick.Fatigue.Current = Tick.Fatigue.Base;
		FMwLevelProgress Progress;
		FMwMoveCounters Counters;
		FMwMoveSample Sample;
		Sample.Dt = 0.0f;
		Sample.bJumped = true;
		MwGrowth::TickPlayer(Content, *Class, Sample, 0.0, Tick, Progress, Counters);
		const float JumpLoss = Content.GmstNumber(TEXT("fFatigueJumpBase"), 0.0) + FMath::Min(1.0, 0.0) * Content.GmstNumber(TEXT("fFatigueJumpMult"), 0.0);
		TestTrue(TEXT("fatigue after the jump"), T3aAbs(Tick.Fatigue.Current - (Tick.Fatigue.Base - JumpLoss)) < 0.01);
		TestTrue(TEXT("acrobatics progress"), Progress.SkillProgress[20] > 0.0f);
	}

	// (e) Overloaded: weight = Capacity * 2 -> Overloaded true; a running tick with Dt = 1 removes no move
	// fatigue (only the return may add).
	{
		const double Cap = MwGrowth::Capacity(Content, Player);
		const double Weight = Cap * 2.0;
		TestTrue(TEXT("overloaded"), MwGrowth::Overloaded(Content, Player, Weight));
		FMwActorStats Tick = Player;
		Tick.Fatigue.Current = Tick.Fatigue.Base - 10.0f;
		FMwLevelProgress Progress;
		FMwMoveCounters Counters;
		FMwMoveSample Sample;
		Sample.Dt = 1.0f;
		Sample.bMoving = true;
		Sample.bRunning = true;
		MwGrowth::TickPlayer(Content, *Class, Sample, Weight, Tick, Progress, Counters);
		const float Return = Content.GmstNumber(TEXT("fFatigueReturnBase"), 0.0) + Content.GmstNumber(TEXT("fFatigueReturnMult"), 0.0) * Tick.Attributes[5].Value();
		const float Expected = FMath::Min(Tick.Fatigue.Base, Tick.Fatigue.Base - 10.0f + 1.0f * Return);
		TestTrue(TEXT("no move fatigue removed"), T3aAbs(Tick.Fatigue.Current - Expected) < 0.01);
		TestTrue(TEXT("the return may add"), Tick.Fatigue.Current > Tick.Fatigue.Base - 10.0f);
	}

	// (f) Fatigue at 0: the run speed of the player is positive.
	{
		FMwActorStats Tick = Player;
		Tick.Fatigue.Current = 0.0f;
		const MwWalkRules::PlayerInputs In = MwGrowth::PlayerInputs(Content, Tick, 0.0);
		const MwWalkRules::PlayerResults Results = MwWalkRules::DefaultPlayer(MwGrowth::WalkGmsts(Content), In);
		TestTrue(TEXT("run speed > 0"), Results.RunSpeed > 0.0);
	}

	// (g) Changed GMST, last in the test (it changes Content): fFatigueRunBase 100 -> the move loss is 100.
	{
		FMwEsmGmst* G = Content.Gmsts.Find(TEXT("ffatiguerunbase"));
		if (TestNotNull(TEXT("ffatiguerunbase"), G))
		{
			G->Number = 100.0;
			TestEqual(TEXT("move fatigue loss with the GMST 100"), MwGrowth::MoveFatigueLossPerSecond(Content, true, false, 0), 100.0f);
		}
	}

	return true;
}
