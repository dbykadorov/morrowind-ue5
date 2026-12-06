/* Runtime step 42: the rest and the book part of the growth step (Data/MwGrowth.h) is checked against the
   three ESMs. The player is the Dark Elf male Battlemage of Fay, the same one MwGrowthMoveTest builds. Every
   expected number is computed in the test from the GMST of the load order and the formulas of Data/MwGrowth.h. */

#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwGrowth.h"
#include "Data/MwStats.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/MwTestUtil.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwGrowthRestTest, "MorrowindUE.Data.Growth.Rest", MW_TEST_FLAGS)

static FString T3aEsmPath(const FString& Name)
{
	// the same way MwGrowthMoveTest finds the three ESMs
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

bool FMwGrowthRestTest::RunTest(const FString&)
{
	const FString Morrowind = T3aEsmPath(TEXT("Morrowind.esm"));
	const FString Tribunal = T3aEsmPath(TEXT("Tribunal.esm"));
	const FString Bloodmoon = T3aEsmPath(TEXT("Bloodmoon.esm"));
	if (Morrowind.IsEmpty() || Tribunal.IsEmpty() || Bloodmoon.IsEmpty())
	{
		AddWarning(TEXT("Morrowind.esm, Tribunal.esm or Bloodmoon.esm is missing: the rest growth is not checked"));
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

	const double End = Player.Attributes[5].Value();
	const double Int = Player.Attributes[1].Value();
	const double fRestMagicMult = Content.GmstNumber(TEXT("fRestMagicMult"), 0.15);
	const double fFatigueReturnBase = Content.GmstNumber(TEXT("fFatigueReturnBase"), 0.0);
	const double fFatigueReturnMult = Content.GmstNumber(TEXT("fFatigueReturnMult"), 0.0);
	const double fEndFatigueMult = Content.GmstNumber(TEXT("fEndFatigueMult"), 0.0);
	const double NormEnc = FMath::Min(1.0, MwGrowth::Encumbrance(Content, Player, 0.0));
	const double x = (fFatigueReturnBase + fFatigueReturnMult * (1.0 - NormEnc)) * (fEndFatigueMult * End);

	// (a) Health.Current = 1, Magicka.Current = 0, Fatigue.Current = 0; 8 hours of sleep. Each of the three
	// equals the 8-step loop computed in the test.
	{
		FMwActorStats Stats = Player;
		Stats.Health.Current = 1.0f;
		Stats.Magicka.Current = 0.0f;
		Stats.Fatigue.Current = 0.0f;
		double ExpectedHealth = 1.0;
		double ExpectedMagicka = 0.0;
		double ExpectedFatigue = 0.0;
		for (int32 I = 0; I < 8; ++I)
		{
			ExpectedHealth = FMath::Min((double)Stats.Health.Base, ExpectedHealth + 0.1 * End);
			ExpectedMagicka = FMath::Min((double)Stats.Magicka.Base, ExpectedMagicka + fRestMagicMult * Int);
			if (ExpectedFatigue < (double)Stats.Fatigue.Base)
			{
				ExpectedFatigue = FMath::Min((double)Stats.Fatigue.Base, ExpectedFatigue + 3600.0 * x);
			}
		}
		MwGrowth::RestHours(Content, Stats, 8, true, 0.0);
		TestTrue(TEXT("health after 8 hours of sleep"), T3aAbs(Stats.Health.Current - ExpectedHealth) < 0.01);
		TestTrue(TEXT("magicka after 8 hours of sleep"), T3aAbs(Stats.Magicka.Current - ExpectedMagicka) < 0.01);
		TestTrue(TEXT("fatigue after 8 hours of sleep"), T3aAbs(Stats.Fatigue.Current - ExpectedFatigue) < 0.01);
	}

	// (b) Same start, 8 hours without sleep: health and magicka unchanged, fatigue as computed.
	{
		FMwActorStats Stats = Player;
		Stats.Health.Current = 1.0f;
		Stats.Magicka.Current = 0.0f;
		Stats.Fatigue.Current = 0.0f;
		double ExpectedFatigue = 0.0;
		for (int32 I = 0; I < 8; ++I)
		{
			if (ExpectedFatigue < (double)Stats.Fatigue.Base)
			{
				ExpectedFatigue = FMath::Min((double)Stats.Fatigue.Base, ExpectedFatigue + 3600.0 * x);
			}
		}
		MwGrowth::RestHours(Content, Stats, 8, false, 0.0);
		TestTrue(TEXT("health unchanged"), T3aAbs(Stats.Health.Current - 1.0) < 0.01);
		TestTrue(TEXT("magicka unchanged"), T3aAbs(Stats.Magicka.Current - 0.0) < 0.01);
		TestTrue(TEXT("fatigue after 8 hours without sleep"), T3aAbs(Stats.Fatigue.Current - ExpectedFatigue) < 0.01);
	}

	// (c) CanRest: the order is bFromBed, then Underwater, then InAir, then OnlyWait, then Ok.
	{
		TestEqual(TEXT("Ok"), MwGrowth::CanRest(false, false, false, false), EMwRestCheck::Ok);
		TestEqual(TEXT("InAir"), MwGrowth::CanRest(true, false, false, false), EMwRestCheck::InAir);
		TestEqual(TEXT("Underwater"), MwGrowth::CanRest(false, true, false, false), EMwRestCheck::Underwater);
		TestEqual(TEXT("OnlyWait"), MwGrowth::CanRest(false, false, true, false), EMwRestCheck::OnlyWait);
		TestEqual(TEXT("Ok from bed"), MwGrowth::CanRest(true, true, true, true), EMwRestCheck::Ok);
	}

	// (d) Full health and magicka -> 1 hour; Health.Current = 1 -> the formula.
	{
		FMwActorStats Full = Player;
		Full.Health.Current = Full.Health.Base;
		Full.Magicka.Current = Full.Magicka.Base;
		TestEqual(TEXT("full -> 1 hour"), MwGrowth::HoursUntilHealed(Content, Full), 1);
		FMwActorStats Hurt = Player;
		Hurt.Health.Current = 1.0f;
		Hurt.Magicka.Current = 0.0f;
		const double hp = 0.1 * End;
		const double mp = fRestMagicMult * Int;
		const double healthHours = hp > 0.0 ? (Hurt.Health.Base - Hurt.Health.Current) / hp : 1.0;
		const double magickaHours = mp > 0.0 ? (Hurt.Magicka.Base - Hurt.Magicka.Current) / mp : 1.0;
		const int32 Expected = FMath::CeilToInt(FMath::Max(1.0, FMath::Max(healthHours, magickaHours)));
		TestEqual(TEXT("health 1 -> the formula"), MwGrowth::HoursUntilHealed(Content, Hurt), Expected);
	}

	// (e) Books: the first sorted id with Skill >= 0 and the first with Skill < 0.
	TArray<FString> BookIds;
	for (const auto& Pair : Content.Items)
	{
		if (Pair.Value.Record == TEXT("BOOK"))
		{
			BookIds.Add(Pair.Key);
		}
	}
	BookIds.Sort();
	FString SkillBook;
	FString PlainBook;
	for (const FString& Id : BookIds)
	{
		const FMwEsmItem& Book = Content.Items[Id];
		if (SkillBook.IsEmpty() && Book.Skill >= 0)
		{
			SkillBook = Id;
		}
		if (PlainBook.IsEmpty() && Book.Skill < 0)
		{
			PlainBook = Id;
		}
		if (!SkillBook.IsEmpty() && !PlainBook.IsEmpty())
		{
			break;
		}
	}
	AddInfo(FString::Printf(TEXT("skill book: %s"), *SkillBook));
	AddInfo(FString::Printf(TEXT("plain book: %s"), *PlainBook));
	TestTrue(TEXT("a skill book exists"), !SkillBook.IsEmpty());
	TestTrue(TEXT("a plain book exists"), !PlainBook.IsEmpty());
	if (!SkillBook.IsEmpty() && !PlainBook.IsEmpty())
	{
		const FMwEsmItem& SkillBookRecord = Content.Items[SkillBook];
		const int32 Skill = SkillBookRecord.Skill;
		const int32 BaseBefore = Player.Skills[Skill].Base;
		TSet<FString> ReadBooks;
		FMwActorStats Stats = Player;
		FMwLevelProgress Progress;
		int32 OutSkill = -1;
		bool OutLevelUpReady = false;
		TestTrue(TEXT("ReadBook(SkillBook)"), MwGrowth::ReadBook(Content, *Class, SkillBook, ReadBooks, Stats, Progress, OutSkill, OutLevelUpReady));
		TestEqual(TEXT("OutSkill"), OutSkill, Skill);
		TestEqual(TEXT("skill base +1"), Stats.Skills[Skill].Base, BaseBefore + 1);
		TestTrue(TEXT("the book is read"), ReadBooks.Contains(SkillBook));
		TestFalse(TEXT("second ReadBook(SkillBook)"), MwGrowth::ReadBook(Content, *Class, SkillBook, ReadBooks, Stats, Progress, OutSkill, OutLevelUpReady));
		TestEqual(TEXT("base unchanged"), Stats.Skills[Skill].Base, BaseBefore + 1);
		TestFalse(TEXT("upper-case id of the same book"), MwGrowth::ReadBook(Content, *Class, SkillBook.ToUpper(), ReadBooks, Stats, Progress, OutSkill, OutLevelUpReady));
		TestFalse(TEXT("ReadBook(PlainBook)"), MwGrowth::ReadBook(Content, *Class, PlainBook, ReadBooks, Stats, Progress, OutSkill, OutLevelUpReady));
		TestFalse(TEXT("plain book not read"), ReadBooks.Contains(PlainBook));
		TestFalse(TEXT("unknown id"), MwGrowth::ReadBook(Content, *Class, TEXT("no-such-book"), ReadBooks, Stats, Progress, OutSkill, OutLevelUpReady));
	}

	// (f) Progress.Progress = iLevelUpTotal - 1 and a skill book whose skill is a major skill of battlemage
	// (Major = {11,10,13,6,3}) -> OutLevelUpReady true.
	{
		const int32 iLevelUpTotal = static_cast<int32>(Content.GmstNumber(TEXT("iLevelUpTotal"), 10.0));
		const TArray<int32> Major = { 11, 10, 13, 6, 3 };
		FString MajorBook;
		for (const FString& Id : BookIds)
		{
			const FMwEsmItem& Book = Content.Items[Id];
			if (Book.Skill >= 0 && Major.Contains(Book.Skill))
			{
				MajorBook = Id;
				break;
			}
		}
		AddInfo(FString::Printf(TEXT("major book: %s"), *MajorBook));
		TestTrue(TEXT("a major book exists"), !MajorBook.IsEmpty());
		if (!MajorBook.IsEmpty())
		{
			const FMwEsmItem& MajorBookRecord = Content.Items[MajorBook];
			const int32 Skill = MajorBookRecord.Skill;
			TSet<FString> ReadBooks;
			FMwActorStats Stats = Player;
			FMwLevelProgress Progress;
			Progress.Progress = iLevelUpTotal - 1;
			int32 OutSkill = -1;
			bool OutLevelUpReady = false;
			TestTrue(TEXT("ReadBook(MajorBook)"), MwGrowth::ReadBook(Content, *Class, MajorBook, ReadBooks, Stats, Progress, OutSkill, OutLevelUpReady));
			TestTrue(TEXT("OutLevelUpReady"), OutLevelUpReady);
		}
	}

	// (g) Waiting does not touch level progress: Progress copy before RestHours equals after.
	{
		FMwActorStats Stats = Player;
		Stats.Health.Current = 1.0f;
		Stats.Magicka.Current = 0.0f;
		Stats.Fatigue.Current = 0.0f;
		FMwLevelProgress Progress;
		Progress.Progress = 7;
		Progress.SkillIncreases[0] = 3;
		Progress.SkillIncreases[5] = 2;
		const FMwLevelProgress Before = Progress;
		MwGrowth::RestHours(Content, Stats, 8, false, 0.0);
		TestEqual(TEXT("Progress unchanged"), Progress.Progress, Before.Progress);
		for (int32 I = 0; I < 8; ++I)
		{
			TestEqual(TEXT("SkillIncreases unchanged"), Progress.SkillIncreases[I], Before.SkillIncreases[I]);
		}
	}

	return true;
}
