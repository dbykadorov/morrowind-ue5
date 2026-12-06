/* Runtime step 41, portion 2: the C++ statistics module Data/MwStats.h is checked against the reference
   fixture tests/fixtures/stats_reference.json (tools/tes3tool/stats.py): the player (Dark Elf, male,
   Battlemage, Fay), the NPCs and the creatures of the three ESMs. The fixture is written by the reference
   tool; nothing is computed here. */

#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwStats.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/MwTestUtil.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwStatsTest, "MorrowindUE.Data.Stats", MW_TEST_FLAGS)

static FString T3aEsmPath(const FString& Name)
{
	// the same way MwEsmStatsRecordsTest finds the three ESMs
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

bool FMwStatsTest::RunTest(const FString&)
{
	const FString Morrowind = T3aEsmPath(TEXT("Morrowind.esm"));
	const FString Tribunal = T3aEsmPath(TEXT("Tribunal.esm"));
	const FString Bloodmoon = T3aEsmPath(TEXT("Bloodmoon.esm"));
	if (Morrowind.IsEmpty() || Tribunal.IsEmpty() || Bloodmoon.IsEmpty())
	{
		AddWarning(TEXT("Morrowind.esm, Tribunal.esm or Bloodmoon.esm is missing: the statistics are not checked"));
		return true;
	}

	FMwContent Content;
	FString Error;
	if (!TestTrue(TEXT("the three ESM read"), MwLoadContent({ Morrowind, Tribunal, Bloodmoon }, Content, Error)))
	{
		return false;
	}

	const FString Repo = FPaths::Combine(FPaths::ProjectDir(), TEXT(".."));
	const FString FixturePath = FPaths::Combine(Repo, TEXT("tests"), TEXT("fixtures"), TEXT("stats_reference.json"));
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *FixturePath))
	{
		AddError(FString::Printf(TEXT("the fixture does not read: %s"), *FixturePath));
		return false;
	}
	TSharedPtr<FJsonObject> Fixture;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Fixture) || Fixture == nullptr)
	{
		AddError(TEXT("the fixture does not parse"));
		return false;
	}

	// the rounding of OpenMW: halves round to even
	TestEqual(TEXT("round 2.5"), MwStats::RoundIeee754(2.5), 2);
	TestEqual(TEXT("round 3.5"), MwStats::RoundIeee754(3.5), 4);
	TestEqual(TEXT("round -0.5"), MwStats::RoundIeee754(-0.5), 0);

	int32 Mismatches = 0;
	int32 Shown = 0;
	auto Mismatch = [&](const FString& Id, const FString& Field)
	{
		if (Shown < 20)
		{
			Shown++;
			AddError(FString::Printf(TEXT("%s: %s"), *Id, *Field));
		}
		Mismatches++;
	};

	// one actor against its fixture entry: level, attributes, skills, the health, the magicka and the fatigue
	auto CheckActor = [&](const FMwActorStats& Actual, const TSharedPtr<FJsonObject>& Entry, const FString& Id, bool bWithSkills)
	{
		double LevelValue = 0.0;
		if (!Entry->TryGetNumberField(TEXT("level"), LevelValue))
		{
			Mismatch(Id, TEXT("level: unreadable"));
		}
		else if (static_cast<int32>(LevelValue) != Actual.Level)
		{
			Mismatch(Id, FString::Printf(TEXT("level: got %d, want %d"), Actual.Level, static_cast<int32>(LevelValue)));
		}

		auto CheckPairs = [&](const TCHAR* Field, int32 Count, const FMwStat* Stats)
		{
			const TArray<TSharedPtr<FJsonValue>>* Row = nullptr;
			if (!Entry->TryGetArrayField(Field, Row) || Row == nullptr || Row->Num() != Count)
			{
				Mismatch(Id, FString::Printf(TEXT("%s: unreadable"), Field));
				return;
			}
			for (int32 I = 0; I < Count; ++I)
			{
				const TArray<TSharedPtr<FJsonValue>>& Pair = (*Row)[I]->AsArray();
				double Base = 0.0, Modifier = 0.0;
				if (Pair.Num() != 2 || !Pair[0]->TryGetNumber(Base) || !Pair[1]->TryGetNumber(Modifier)
					|| static_cast<int32>(Base) != Stats[I].Base || static_cast<int32>(Modifier) != Stats[I].Modifier)
				{
					Mismatch(Id, FString::Printf(TEXT("%s[%d] base/modifier: got %d/%d, want %.0f/%.0f"),
						Field, I, Stats[I].Base, Stats[I].Modifier, Base, Modifier));
				}
			}
		};
		CheckPairs(TEXT("attributes"), 8, Actual.Attributes);
		if (bWithSkills)
		{
			CheckPairs(TEXT("skills"), 27, Actual.Skills);
		}

		auto CheckDynamic = [&](const TCHAR* Field, const FMwDynamicStat& ActualDyn)
		{
			double ExpectedBase = 0.0, ExpectedCurrent = 0.0;
			const TArray<TSharedPtr<FJsonValue>>* Row = nullptr;
			const bool bRead = Entry->TryGetArrayField(Field, Row) && Row != nullptr && Row->Num() == 2
				&& (*Row)[0]->TryGetNumber(ExpectedBase) && (*Row)[1]->TryGetNumber(ExpectedCurrent);
			if (!bRead)
			{
				Mismatch(Id, FString::Printf(TEXT("%s: unreadable"), Field));
				return;
			}
			if (T3aAbs(ExpectedBase - ActualDyn.Base) > 0.01 || T3aAbs(ExpectedCurrent - ActualDyn.Current) > 0.01)
			{
				Mismatch(Id, FString::Printf(TEXT("%s: got %.2f/%.2f, want %.2f/%.2f"), Field,
					ActualDyn.Base, ActualDyn.Current, ExpectedBase, ExpectedCurrent));
			}
		};
		CheckDynamic(TEXT("health"), Actual.Health);
		CheckDynamic(TEXT("magicka"), Actual.Magicka);
		CheckDynamic(TEXT("fatigue"), Actual.Fatigue);
	};

	// the player
	const TSharedPtr<FJsonObject>* PlayerEntry = nullptr;
	bool bPlayerChecked = false;
	if (Fixture->TryGetObjectField(TEXT("player"), PlayerEntry) && PlayerEntry != nullptr && *PlayerEntry != nullptr)
	{
		FString Race, Class, Birthsign;
		bool bFemale = false;
		(*PlayerEntry)->TryGetStringField(TEXT("race"), Race);
		(*PlayerEntry)->TryGetStringField(TEXT("class"), Class);
		(*PlayerEntry)->TryGetStringField(TEXT("birthsign"), Birthsign);
		(*PlayerEntry)->TryGetBoolField(TEXT("female"), bFemale);
		FMwActorStats Player;
		FString BuildError;
		if (MwStats::BuildPlayer(Content, Race, bFemale, Class, Birthsign, Player, BuildError))
		{
			CheckActor(Player, *PlayerEntry, TEXT("player"), true);
			bPlayerChecked = true;
		}
		else
		{
			Mismatch(TEXT("player"), FString::Printf(TEXT("the player does not build: %s"), *BuildError));
			bPlayerChecked = true;
		}
	}
	if (!bPlayerChecked)
	{
		AddError(TEXT("the fixture has no player entry"));
		Mismatches++;
	}

	// the NPCs
	const TSharedPtr<FJsonObject>* NpcFixture = nullptr;
	Fixture->TryGetObjectField(TEXT("npcs"), NpcFixture);
	int32 NpcChecked = 0;
	if (NpcFixture == nullptr || *NpcFixture == nullptr)
	{
		AddError(TEXT("the fixture has no npc entries"));
		Mismatches++;
	}
	else
	{
		for (const auto& Pair : Content.Npcs)
		{
			const FString& NpcId = Pair.Key;
			const TSharedPtr<FJsonObject>* Entry = nullptr;
			(*NpcFixture)->TryGetObjectField(NpcId, Entry);
			FMwActorStats Actor;
			FString NpcError;
			const bool bBuilt = MwStats::ForNpc(Content, NpcId, Actor, NpcError);
			if (Entry == nullptr || *Entry == nullptr)
			{
				// the reference omitted this NPC (an auto-calc record without race or class)
				if (bBuilt)
				{
					Mismatch(NpcId, TEXT("fixture entry missing"));
				}
				continue;
			}
			if (!bBuilt)
			{
				Mismatch(NpcId, FString::Printf(TEXT("ForNpc failed: %s"), *NpcError));
				continue;
			}
			CheckActor(Actor, *Entry, NpcId, true);
			NpcChecked++;
		}
	}
	TestEqual(TEXT("npcs checked"), NpcChecked, 3041);

	// the creatures
	const TSharedPtr<FJsonObject>* CreatureFixture = nullptr;
	Fixture->TryGetObjectField(TEXT("creatures"), CreatureFixture);
	int32 CreatureChecked = 0;
	if (CreatureFixture == nullptr || *CreatureFixture == nullptr)
	{
		AddError(TEXT("the fixture has no creature entries"));
		Mismatches++;
	}
	else
	{
		for (const auto& Pair : Content.Creatures)
		{
			const FString& CreatureId = Pair.Key;
			const TSharedPtr<FJsonObject>* Entry = nullptr;
			(*CreatureFixture)->TryGetObjectField(CreatureId, Entry);
			FMwActorStats Actor;
			FString CreatureError;
			const bool bBuilt = MwStats::ForCreature(Content, CreatureId, Actor, CreatureError);
			if (Entry == nullptr || *Entry == nullptr)
			{
				Mismatch(CreatureId, TEXT("fixture entry missing"));
				continue;
			}
			if (!bBuilt)
			{
				Mismatch(CreatureId, FString::Printf(TEXT("ForCreature failed: %s"), *CreatureError));
				continue;
			}
			CheckActor(Actor, *Entry, CreatureId, false);
			CreatureChecked++;
		}
	}
	TestEqual(TEXT("creatures checked"), CreatureChecked, 396);

	TestEqual(TEXT("mismatches"), Mismatches, 0);
	return true;
}

/* Skill growth and the level-up of the player (OpenMW 0.48 NpcStats): the Dark Elf Battlemage of the fixture.
   Expected values by hand from the GMST of Morrowind.esm (fMajorSkillBonus 0.75, fMiscSkillBonus 1.25,
   fSpecialSkillBonus 0.8, iLevelupTotal 10, iLevelUp01..10Mult 2 2 2 2 3 3 3 4 4 5, fLevelUpHealthEndMult 0.1)
   and the SKIL records: Destruction(10) and Alteration(11) are Willpower(2) skills, Conjuration(13) an
   Intelligence(1) one, Block(0) an Agility(3) Combat skill. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwStatsProgressTest, "MorrowindUE.Data.StatsProgress", MW_TEST_FLAGS)

bool FMwStatsProgressTest::RunTest(const FString&)
{
	const FString Morrowind = T3aEsmPath(TEXT("Morrowind.esm"));
	const FString Tribunal = T3aEsmPath(TEXT("Tribunal.esm"));
	const FString Bloodmoon = T3aEsmPath(TEXT("Bloodmoon.esm"));
	if (Morrowind.IsEmpty() || Tribunal.IsEmpty() || Bloodmoon.IsEmpty())
	{
		AddWarning(TEXT("Morrowind.esm, Tribunal.esm or Bloodmoon.esm is missing: the skill growth is not checked"));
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

	// (1 + 45) * 0.75 * 0.8 and (1 + 5) * 1.25.
	TestTrue(TEXT("requirement of Destruction"), T3aAbs(MwStats::SkillProgressRequirement(Content, *Class, Player, 10) - 27.6) < 0.01);
	TestTrue(TEXT("requirement of Block"), T3aAbs(MwStats::SkillProgressRequirement(Content, *Class, Player, 0) - 7.5) < 0.01);

	FMwLevelProgress Progress;
	bool bReady = true;
	TestTrue(TEXT("Destruction goes up"), MwStats::IncreaseSkill(Content, *Class, 10, Player, Progress, false, bReady));
	TestEqual(TEXT("Destruction base"), Player.Skills[10].Base, 46);
	TestEqual(TEXT("progress after a major skill"), Progress.Progress, 1);
	TestEqual(TEXT("Willpower increases"), Progress.SkillIncreases[2], 1);
	TestEqual(TEXT("Magic specialization increases"), Progress.SpecIncreases[1], 1);
	TestFalse(TEXT("no level-up yet"), bReady);

	TestTrue(TEXT("Block goes up"), MwStats::IncreaseSkill(Content, *Class, 0, Player, Progress, false, bReady));
	TestEqual(TEXT("Block base"), Player.Skills[0].Base, 6);
	TestEqual(TEXT("a misc skill adds no progress"), Progress.Progress, 1);
	TestEqual(TEXT("Agility increases"), Progress.SkillIncreases[3], 1);

	// Alteration five times and Conjuration four times: the tenth major increase makes the level-up ready.
	for (int32 I = 0; I < 9; ++I)
	{
		MwStats::IncreaseSkill(Content, *Class, (I % 2 == 0) ? 11 : 13, Player, Progress, false, bReady);
		TestEqual(FString::Printf(TEXT("ready after %d major increases"), I + 2), bReady, I == 8);
	}
	TestEqual(TEXT("progress"), Progress.Progress, 10);
	TestEqual(TEXT("Willpower increases: Destruction + 5 Alteration"), Progress.SkillIncreases[2], 6);
	TestEqual(TEXT("Intelligence increases: 4 Conjuration"), Progress.SkillIncreases[1], 4);
	TestEqual(TEXT("multiplier of an attribute without increases"), MwStats::LevelupAttributeMultiplier(Content, Progress, 0), 1);
	TestEqual(TEXT("multiplier of 1 increase"), MwStats::LevelupAttributeMultiplier(Content, Progress, 3), 2);
	TestEqual(TEXT("multiplier of 4 increases"), MwStats::LevelupAttributeMultiplier(Content, Progress, 1), 2);
	TestEqual(TEXT("multiplier of 6 increases"), MwStats::LevelupAttributeMultiplier(Content, Progress, 2), 3);

	// A skill at 100 does not grow and changes nothing.
	{
		FMwActorStats Capped = Player;
		FMwLevelProgress CappedProgress = Progress;
		Capped.Skills[5].Base = 100;
		TestFalse(TEXT("a skill at 100 does not grow"), MwStats::IncreaseSkill(Content, *Class, 5, Capped, CappedProgress, false, bReady));
		TestEqual(TEXT("capped base"), Capped.Skills[5].Base, 100);
		TestEqual(TEXT("capped progress"), CappedProgress.Progress, Progress.Progress);
	}

	// Use: the progress grows by the use value until the requirement, then the skill goes up and starts again.
	{
		const FMwEsmSkill* Destruction = Content.Skills.Find(10);
		if (TestNotNull(TEXT("SKIL 10"), Destruction))
		{
			const float Gain = Destruction->UseValues[0];
			MwStats::UseSkill(Content, *Class, 10, 0, 1.f, Player, Progress, bReady);
			TestTrue(TEXT("one use"), T3aAbs(Progress.SkillProgress[10] - Gain) < 0.001);
			bool bUp = false;
			for (int32 I = 0; I < 1000 && !bUp; ++I)
			{
				bUp = MwStats::UseSkill(Content, *Class, 10, 0, 1.f, Player, Progress, bReady);
			}
			TestTrue(TEXT("enough uses raise Destruction"), bUp);
			TestEqual(TEXT("Destruction after the uses"), Player.Skills[10].Base, 47);
			TestEqual(TEXT("its progress starts again"), Progress.SkillProgress[10], 0.f);
		}
	}

	// The level-up: 45 + 40 * 0.1 health.
	MwStats::LevelUp(Content, Player, Progress);
	TestEqual(TEXT("level"), Player.Level, 2);
	TestEqual(TEXT("progress after the level-up"), Progress.Progress, 1);
	TestTrue(TEXT("health base"), T3aAbs(Player.Health.Base - 49.0) < 0.01);
	TestTrue(TEXT("health current"), T3aAbs(Player.Health.Current - 49.0) < 0.01);
	TestEqual(TEXT("increases reset"), Progress.SkillIncreases[2], 0);

	// Review Focus 5: the magicka multiplier comes from the GMST of the load order (2.0 in Morrowind.esm).
	FMwEsmGmst* Mult = Content.Gmsts.Find(TEXT("fnpcbasemagickamult"));
	FMwActorStats Fargoth;
	if (TestNotNull(TEXT("fNPCbaseMagickaMult"), Mult))
	{
		Mult->Number = 3.0;
		if (TestTrue(TEXT("fargoth builds"), MwStats::ForNpc(Content, TEXT("fargoth"), Fargoth, Error)))
		{
			TestTrue(TEXT("fargoth magicka with the multiplier 3.0"), T3aAbs(Fargoth.Magicka.Base - 123.0) < 0.01);
		}
	}
	return true;
}

/* The stat functions of the scripts (MwStats::ScriptStat) on a hand-made actor, no ESM: the rules of the opcodes
   of OpenMW 0.48 (mwscript_statsextensions.cpp) - modStat caps a skill at 100 and at 0, ModCurrent does not go
   above the base or below zero except the fatigue, ModHealth moves the base and the current together. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwStatsScriptTest, "MorrowindUE.Data.StatsScript", MW_TEST_FLAGS)

bool FMwStatsScriptTest::RunTest(const FString&)
{
	FMwContent Content;
	FMwActorStats Actor;
	Actor.Attributes[0].Base = 50;
	Actor.Skills[10].Base = 45;
	Actor.Health.Base = 45.f;
	Actor.Health.Current = 45.f;
	Actor.Fatigue.Base = 160.f;
	Actor.Fatigue.Current = 160.f;
	float Out = 0.f;

	TestTrue(TEXT("GetStrength"), MwStats::ScriptStat(Content, Actor, TEXT("strength"), EMwStatOp::Get, 0.f, Out));
	TestEqual(TEXT("strength"), Out, 50.f);
	MwStats::ScriptStat(Content, Actor, TEXT("Strength"), EMwStatOp::Set, 60.f, Out);
	MwStats::ScriptStat(Content, Actor, TEXT("strength"), EMwStatOp::Get, 0.f, Out);
	TestEqual(TEXT("SetStrength 60"), Out, 60.f);
	TestEqual(TEXT("SetStrength clears the modifier"), Actor.Attributes[0].Modifier, 0);

	MwStats::ScriptStat(Content, Actor, TEXT("destruction"), EMwStatOp::Mod, 60.f, Out);
	MwStats::ScriptStat(Content, Actor, TEXT("destruction"), EMwStatOp::Get, 0.f, Out);
	TestEqual(TEXT("ModDestruction 60 stops at 100"), Out, 100.f);
	MwStats::ScriptStat(Content, Actor, TEXT("destruction"), EMwStatOp::Mod, -200.f, Out);
	MwStats::ScriptStat(Content, Actor, TEXT("destruction"), EMwStatOp::Get, 0.f, Out);
	TestEqual(TEXT("ModDestruction -200 stops at 0"), Out, 0.f);

	MwStats::ScriptStat(Content, Actor, TEXT("health"), EMwStatOp::ModCurrent, -50.f, Out);
	TestEqual(TEXT("ModCurrentHealth -50 stops at 0"), Actor.Health.Current, 0.f);
	MwStats::ScriptStat(Content, Actor, TEXT("fatigue"), EMwStatOp::ModCurrent, -200.f, Out);
	// SetStrength 60 above recalculated the fatigue: 60 + 0 + 0 + 0 (the other three attributes are 0 here).
	TestEqual(TEXT("fatigue after SetStrength"), Actor.Fatigue.Base, 60.f);
	TestEqual(TEXT("ModCurrentFatigue -200 goes below 0"), Actor.Fatigue.Current, -140.f);
	MwStats::ScriptStat(Content, Actor, TEXT("health"), EMwStatOp::ModCurrent, 100.f, Out);
	TestEqual(TEXT("ModCurrentHealth +100 stops at the base"), Actor.Health.Current, 45.f);
	MwStats::ScriptStat(Content, Actor, TEXT("health"), EMwStatOp::Mod, 10.f, Out);
	TestEqual(TEXT("ModHealth 10: base"), Actor.Health.Base, 55.f);
	TestEqual(TEXT("ModHealth 10: current"), Actor.Health.Current, 55.f);
	MwStats::ScriptStat(Content, Actor, TEXT("health"), EMwStatOp::ModCurrent, -44.f, Out);
	TestTrue(TEXT("GetHealthGetRatio"), MwStats::ScriptStat(Content, Actor, TEXT("health"), EMwStatOp::GetRatio, 0.f, Out));
	TestTrue(TEXT("ratio 11/55"), FMath::Abs(Out - 0.2f) < 0.001f);

	MwStats::ScriptStat(Content, Actor, TEXT("level"), EMwStatOp::Set, 7.f, Out);
	MwStats::ScriptStat(Content, Actor, TEXT("level"), EMwStatOp::Get, 0.f, Out);
	TestEqual(TEXT("SetLevel 7"), Out, 7.f);

	TestFalse(TEXT("an unknown stat"), MwStats::ScriptStat(Content, Actor, TEXT("flying"), EMwStatOp::Get, 0.f, Out));
	TestFalse(TEXT("ModCurrent of an attribute"), MwStats::ScriptStat(Content, Actor, TEXT("luck"), EMwStatOp::ModCurrent, 1.f, Out));
	TestEqual(TEXT("skill index of handtohand"), MwStats::SkillIndex(TEXT("HandToHand")), 26);
	TestEqual(TEXT("attribute index of luck"), MwStats::AttributeIndex(TEXT("luck")), 7);
	return true;
}
