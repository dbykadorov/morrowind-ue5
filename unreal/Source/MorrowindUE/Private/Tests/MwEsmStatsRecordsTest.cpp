/* Runtime step 41: the records the content reads since the last portion - CLAS, BSGN, SKIL, SPEL, MGEF and the new
   RACE, NPC_ and CREA fields - are checked against the three ESMs of the load order: Morrowind.esm, Tribunal.esm
   and Bloodmoon.esm. The expected values were read off the records by hand; nothing is computed here. */

#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/MwTestUtil.h"

static FString T1bEsmPath(const FString& Name)
{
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

static bool T1bHasSpell(const TArray<FString>& Spells, const TCHAR* Name)
{
	const FString Target = FString(Name).ToLower();
	for (const FString& Spell : Spells)
	{
		if (Spell.TrimStartAndEnd().ToLower() == Target)
		{
			return true;
		}
	}
	return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwEsmStatsRecordsTest, "MorrowindUE.Data.EsmStatsRecords", MW_TEST_FLAGS)

bool FMwEsmStatsRecordsTest::RunTest(const FString&)
{
	const FString Morrowind = T1bEsmPath(TEXT("Morrowind.esm"));
	const FString Tribunal = T1bEsmPath(TEXT("Tribunal.esm"));
	const FString Bloodmoon = T1bEsmPath(TEXT("Bloodmoon.esm"));
	if (Morrowind.IsEmpty() || Tribunal.IsEmpty() || Bloodmoon.IsEmpty())
	{
		AddWarning(TEXT("Morrowind.esm, Tribunal.esm or Bloodmoon.esm is missing: the records are not checked"));
		return true;
	}

	FMwContent Content;
	FString Error;
	if (!TestTrue(TEXT("the three ESM read"), MwLoadContent({ Morrowind, Tribunal, Bloodmoon }, Content, Error)))
	{
		return false;
	}

	// Classes: the CLAS record of the load order, keyed by the lower-cased id.
	const FMwEsmClass* Battlemage = Content.Classes.Find(TEXT("battlemage"));
	if (TestTrue(TEXT("battlemage exists"), Battlemage != nullptr))
	{
		TestEqual(TEXT("battlemage specialization"), Battlemage->Specialization, 1);
		TestEqual(TEXT("battlemage attribute 0"), Battlemage->Attributes[0], 1);
		TestEqual(TEXT("battlemage attribute 1"), Battlemage->Attributes[1], 0);
		const int32 ExpectedMajor[5] = { 11, 10, 13, 6, 3 };
		const int32 ExpectedMinor[5] = { 14, 5, 23, 9, 16 };
		for (int32 I = 0; I < 5; ++I)
		{
			TestEqual(FString::Printf(TEXT("battlemage major[%d]"), I), Battlemage->Major[I], ExpectedMajor[I]);
			TestEqual(FString::Printf(TEXT("battlemage minor[%d]"), I), Battlemage->Minor[I], ExpectedMinor[I]);
		}
		TestEqual(TEXT("battlemage playable"), Battlemage->bPlayable, true);
	}

	// Birthsigns: the NPCS spell ids of the record, compared without case.
	const FMwEsmBirthsign* Fay = Content.Birthsigns.Find(TEXT("fay"));
	if (TestTrue(TEXT("birthsign fay exists"), Fay != nullptr))
	{
		TestTrue(TEXT("birthsign fay has fay ability"), T1bHasSpell(Fay->Spells, TEXT("fay ability")));
	}

	// Spells: one effect, the id 84 of the record, magnitudes 5 and 5.
	const FMwEsmSpell* FayAbility = Content.Spells.Find(TEXT("fay ability"));
	if (TestTrue(TEXT("fay ability exists"), FayAbility != nullptr))
	{
		TestEqual(TEXT("fay ability type"), FayAbility->Type, 1);
		TestEqual(TEXT("fay ability effect count"), FayAbility->Effects.Num(), 1);
		if (FayAbility->Effects.Num() == 1)
		{
			TestEqual(TEXT("fay ability effect id"), FayAbility->Effects[0].Effect, 84);
			TestEqual(TEXT("fay ability magnitude min"), FayAbility->Effects[0].MagnitudeMin, 5);
			TestEqual(TEXT("fay ability magnitude max"), FayAbility->Effects[0].MagnitudeMax, 5);
		}
	}

	// Races: the dark elf of the load order.
	const FMwEsmRace* DarkElf = Content.Races.Find(TEXT("dark elf"));
	if (TestTrue(TEXT("dark elf exists"), DarkElf != nullptr))
	{
		const int32 ExpectedMale[8] = { 40, 40, 30, 40, 50, 40, 30, 40 };
		const int32 ExpectedFemale[8] = { 40, 40, 30, 40, 50, 30, 40, 40 };
		for (int32 I = 0; I < 8; ++I)
		{
			TestEqual(FString::Printf(TEXT("dark elf male attribute[%d]"), I), DarkElf->AttributesMale[I], ExpectedMale[I]);
			TestEqual(FString::Printf(TEXT("dark elf female attribute[%d]"), I), DarkElf->AttributesFemale[I], ExpectedFemale[I]);
		}
		const TPair<int32, int32> ExpectedBonuses[7] = {
			{ 8, 5 }, { 10, 10 }, { 21, 5 }, { 5, 5 }, { 23, 5 }, { 14, 5 }, { 22, 10 }
		};
		TestEqual(TEXT("dark elf skill bonus count"), DarkElf->SkillBonuses.Num(), 7);
		if (DarkElf->SkillBonuses.Num() == 7)
		{
			for (int32 I = 0; I < 7; ++I)
			{
				TestEqual(FString::Printf(TEXT("dark elf skill bonus[%d] skill"), I), DarkElf->SkillBonuses[I].Key, ExpectedBonuses[I].Key);
				TestEqual(FString::Printf(TEXT("dark elf skill bonus[%d] bonus"), I), DarkElf->SkillBonuses[I].Value, ExpectedBonuses[I].Value);
			}
		}
		TestTrue(TEXT("dark elf has ancestor guardian"), T1bHasSpell(DarkElf->Spells, TEXT("ancestor guardian")));
		TestTrue(TEXT("dark elf has resist fire_75"), T1bHasSpell(DarkElf->Spells, TEXT("resist fire_75")));
	}

	// NPCs: the auto-calculated Fargoth.
	const FMwEsmNpc* Fargoth = Content.Npcs.Find(TEXT("fargoth"));
	if (TestTrue(TEXT("fargoth exists"), Fargoth != nullptr))
	{
		TestEqual(TEXT("fargoth auto calc"), Fargoth->bAutoCalc, true);
		TestEqual(TEXT("fargoth level"), Fargoth->Level, 2);
		TestEqual(TEXT("fargoth disposition"), Fargoth->Disposition, 50);
		for (int32 I = 0; I < 8; ++I)
		{
			TestEqual(FString::Printf(TEXT("fargoth attribute[%d]"), I), Fargoth->Attributes[I], 0);
		}
	}

	// NPCs: the full record of Caius cosades.
	const FMwEsmNpc* Caius = Content.Npcs.Find(TEXT("caius cosades"));
	if (TestTrue(TEXT("caius cosades exists"), Caius != nullptr))
	{
		TestEqual(TEXT("caius auto calc"), Caius->bAutoCalc, false);
		TestEqual(TEXT("caius level"), Caius->Level, 25);
		const int32 ExpectedAttributes[8] = { 90, 59, 66, 100, 100, 54, 64, 40 };
		for (int32 I = 0; I < 8; ++I)
		{
			TestEqual(FString::Printf(TEXT("caius attribute[%d]"), I), Caius->Attributes[I], ExpectedAttributes[I]);
		}
		TestEqual(TEXT("caius skill 0"), Caius->Skills[0], 39);
		TestEqual(TEXT("caius skill 10"), Caius->Skills[10], 7);
		TestEqual(TEXT("caius skill 26"), Caius->Skills[26], 70);
		TestEqual(TEXT("caius health"), Caius->Health, 201);
		TestEqual(TEXT("caius magicka"), Caius->Magicka, 118);
		TestEqual(TEXT("caius fatigue"), Caius->Fatigue, 310);
		TestEqual(TEXT("caius disposition"), Caius->Disposition, 50);
		TestEqual(TEXT("caius reputation"), Caius->Reputation, 20);
		TestEqual(TEXT("caius rank"), Caius->Rank, 9);
	}

	// Creatures: the mudcrab.
	const FMwEsmCreature* Mudcrab = Content.Creatures.Find(TEXT("mudcrab"));
	if (TestTrue(TEXT("mudcrab exists"), Mudcrab != nullptr))
	{
		TestEqual(TEXT("mudcrab level"), Mudcrab->Level, 1);
		const int32 ExpectedAttributes[8] = { 15, 15, 0, 15, 6, 15, 75, 30 };
		for (int32 I = 0; I < 8; ++I)
		{
			TestEqual(FString::Printf(TEXT("mudcrab attribute[%d]"), I), Mudcrab->Attributes[I], ExpectedAttributes[I]);
		}
		TestEqual(TEXT("mudcrab health"), Mudcrab->Health, 15);
		TestEqual(TEXT("mudcrab magicka"), Mudcrab->Magicka, 5);
		TestEqual(TEXT("mudcrab fatigue"), Mudcrab->Fatigue, 400);
	}

	// Skills and magic effects, by index.
	TestEqual(TEXT("skills count"), Content.Skills.Num(), 27);
	const FMwEsmSkill* Skill10 = Content.Skills.Find(10);
	if (TestTrue(TEXT("skill 10 exists"), Skill10 != nullptr))
	{
		TestEqual(TEXT("skill 10 attribute"), Skill10->Attribute, 2);
		TestEqual(TEXT("skill 10 specialization"), Skill10->Specialization, 1);
	}
	TestTrue(TEXT("magic effects count"), Content.MagicEffects.Num() >= 137);
	TestTrue(TEXT("magic effect 84 exists"), Content.MagicEffects.Contains(84));

	return true;
}
