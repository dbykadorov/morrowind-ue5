#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwEsmParse.h"
#include "Data/MwLeveled.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

// The leveled creature rule over the synthetic records of tests/runtime_fixtures.py: the CREA flags of
// loadcrea.hpp, the LEVC record, the seed of a reference, the stream of its generator, and the pick the rule
// of vendor/OpenMW-src/levelledlist.hpp makes out of a list (runtime step 15). The expected numbers are what
// tools/tes3tool/leveled.py produced, so the C++ rule and the Python rule have to agree.

// A 64 bit number of the fixture: it is kept as a decimal string, because a JSON number would lose its low
// bits on the way through a double.
static uint64 MwLeveledFixtureUint64(const FString& Text)
{
	return FCString::Strtoui64(*Text, nullptr, 10);
}

static FString MwLeveledFixtureText(uint64 Value)
{
	return FString::Printf(TEXT("%llu"), Value);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwLeveledTest, "MorrowindUE.Data.LevaledCreatures", MW_TEST_FLAGS)

bool FMwLeveledTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("leveled_creatures.json"));
	if (!TestNotNull(TEXT("leveled_creatures.json"), Json.Get()))
	{
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* CreatureValues = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* NpcValues = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* ListValues = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* RngValues = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* CaseValues = nullptr;
	if (!Json->TryGetArrayField(TEXT("creatures"), CreatureValues)
		|| !Json->TryGetArrayField(TEXT("npcs"), NpcValues)
		|| !Json->TryGetArrayField(TEXT("lists"), ListValues) || !Json->TryGetArrayField(TEXT("rng"), RngValues)
		|| !Json->TryGetArrayField(TEXT("cases"), CaseValues))
	{
		TestTrue(TEXT("leveled_creatures.json has creatures, npcs, lists, rng and cases"), false);
		return false;
	}

	FMwContent Content;
	for (const TSharedPtr<FJsonValue>& Value : *CreatureValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("creature case"), Exp.Get()))
		{
			continue;
		}
		FMwEsmRecord Rec;
		Rec.Type = TEXT("CREA");
		Rec.Data = MwTest::HexToBytes(Exp->GetStringField(TEXT("hex")));
		const FMwEsmCreature Creature = MwEsmCreatureOf(Rec);
		const FString Case = FString::Printf(TEXT("creature %s"), *Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s id"), *Case), Creature.Id, Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s name"), *Case), Creature.Name, Exp->GetStringField(TEXT("name")));
		TestEqual(FString::Printf(TEXT("%s model"), *Case), Creature.Model, Exp->GetStringField(TEXT("model")));
		TestEqual(FString::Printf(TEXT("%s flags"), *Case), static_cast<int32>(Creature.Flags),
				  static_cast<int32>(Exp->GetNumberField(TEXT("flags"))));
		// The eight bits of the Flags enum of loadcrea.hpp: Bipedal 0x01, Respawn 0x02, Weapon 0x04,
		// Base 0x08, Swims 0x10, Flies 0x20, Walks 0x40, Essential 0x80.
		const TSharedPtr<FJsonObject> Named = Exp->GetObjectField(TEXT("flags_named"));
		if (TestNotNull(FString::Printf(TEXT("%s flags named"), *Case), Named.Get()))
		{
			TestEqual(FString::Printf(TEXT("%s bipedal"), *Case), Creature.bBipedal,
					  Named->GetBoolField(TEXT("bipedal")));
			TestEqual(FString::Printf(TEXT("%s respawn"), *Case), Creature.bRespawn,
					  Named->GetBoolField(TEXT("respawn")));
			TestEqual(FString::Printf(TEXT("%s weapon"), *Case), Creature.bWeapon,
					  Named->GetBoolField(TEXT("weapon")));
			TestEqual(FString::Printf(TEXT("%s base"), *Case), Creature.bBase, Named->GetBoolField(TEXT("base")));
			TestEqual(FString::Printf(TEXT("%s swims"), *Case), Creature.bSwims, Named->GetBoolField(TEXT("swims")));
			TestEqual(FString::Printf(TEXT("%s flies"), *Case), Creature.bFlies, Named->GetBoolField(TEXT("flies")));
			TestEqual(FString::Printf(TEXT("%s walks"), *Case), Creature.bWalks, Named->GetBoolField(TEXT("walks")));
			TestEqual(FString::Printf(TEXT("%s essential"), *Case), Creature.bEssential,
					  Named->GetBoolField(TEXT("essential")));
		}
		Content.Creatures.Add(Creature.Id.ToLower(), Creature);
	}
	for (const TSharedPtr<FJsonValue>& Value : *NpcValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("npc case"), Exp.Get()))
		{
			continue;
		}
		FMwEsmRecord Rec;
		Rec.Type = TEXT("NPC_");
		Rec.Data = MwTest::HexToBytes(Exp->GetStringField(TEXT("hex")));
		const FMwEsmNpc Npc = MwEsmNpcOf(Rec);
		Content.Npcs.Add(Npc.Id.ToLower(), Npc);
	}
	for (const TSharedPtr<FJsonValue>& Value : *ListValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("list case"), Exp.Get()))
		{
			continue;
		}
		FMwEsmRecord Rec;
		Rec.Type = TEXT("LEVC");
		Rec.Data = MwTest::HexToBytes(Exp->GetStringField(TEXT("hex")));
		const FMwEsmLeveledCreature List = MwEsmLeveledCreatureOf(Rec);
		const FString Case = FString::Printf(TEXT("list %s"), *Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s id"), *Case), List.Id, Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s flags"), *Case), static_cast<int32>(List.Flags),
				  static_cast<int32>(Exp->GetNumberField(TEXT("flags"))));
		TestEqual(FString::Printf(TEXT("%s chance none"), *Case), List.ChanceNone,
				  static_cast<int32>(Exp->GetNumberField(TEXT("chance_none"))));
		const TSharedPtr<FJsonObject> Named = Exp->GetObjectField(TEXT("flags_named"));
		if (TestNotNull(FString::Printf(TEXT("%s flags named"), *Case), Named.Get()))
		{
			// CreatureLevList::AllLevels is 0x01; the 0x02 that means AllLevels in an item list is not a
			// creature flag and lands in "other" on the Python side.
			TestEqual(FString::Printf(TEXT("%s all levels"), *Case), (List.Flags & MwLeveled::AllLevels) != 0,
					  Named->GetBoolField(TEXT("all_levels")));
			// The bits loadlevlist.hpp does not name for a creature list (0x02 is the AllLevels of an item
			// list) are listed as "other" by the Python side.
			int32 Other = 0;
			for (uint32 Bit = 0x02; Bit <= 0x80u; Bit <<= 1)
			{
				if (List.Flags & Bit) { ++Other; }
			}
			const TArray<TSharedPtr<FJsonValue>>* OtherValues = nullptr;
			TestEqual(FString::Printf(TEXT("%s other bits"), *Case),
					  Named->TryGetArrayField(TEXT("other"), OtherValues) && OtherValues != nullptr
					  ? OtherValues->Num() : -1, Other);
		}
		const TArray<TSharedPtr<FJsonValue>>* ExpEntries = nullptr;
		if (TestTrue(FString::Printf(TEXT("%s entries"), *Case),
					 Exp->TryGetArrayField(TEXT("entries"), ExpEntries) && ExpEntries != nullptr))
		{
			TestEqual(FString::Printf(TEXT("%s entry count"), *Case), List.Entries.Num(), ExpEntries->Num());
			const int32 Shared = FMath::Min(List.Entries.Num(), ExpEntries->Num());
			for (int32 I = 0; I < Shared; ++I)
			{
				const TSharedPtr<FJsonObject> Want = (*ExpEntries)[I]->AsObject();
				if (!TestNotNull(FString::Printf(TEXT("%s entry %d"), *Case, I), Want.Get()))
				{
					continue;
				}
				TestEqual(FString::Printf(TEXT("%s entry %d id"), *Case, I), List.Entries[I].Id,
						  Want->GetStringField(TEXT("id")));
				TestEqual(FString::Printf(TEXT("%s entry %d level"), *Case, I), List.Entries[I].Level,
						  static_cast<int32>(Want->GetNumberField(TEXT("level"))));
			}
		}
		Content.LeveledCreatures.Add(List.Id.ToLower(), List);
	}
	TestEqual(TEXT("the fixture holds every list"), Content.LeveledCreatures.Num(), ListValues->Num());

	// The generator: the seed of a reference and the stream that follows it.
	for (const TSharedPtr<FJsonValue>& Value : *RngValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("rng case"), Exp.Get()))
		{
			continue;
		}
		const FString Cell = Exp->GetStringField(TEXT("cell"));
		const FString Ref = Exp->GetStringField(TEXT("ref"));
		const FString Case = FString::Printf(TEXT("rng %s/%s"), *Cell, *Ref);
		const uint64 Seed = MwLeveled::ReferenceSeed(Cell, Ref);
		TestEqual(FString::Printf(TEXT("%s seed"), *Case), MwLeveledFixtureText(Seed),
				  Exp->GetStringField(TEXT("seed")));
		MwLeveled::FRng Rng(Seed);
		const TArray<TSharedPtr<FJsonValue>>* NextValues = nullptr;
		if (Exp->TryGetArrayField(TEXT("next"), NextValues))
		{
			TestEqual(FString::Printf(TEXT("%s stream length"), *Case), NextValues->Num(), 4);
			for (int32 I = 0; I < NextValues->Num(); ++I)
			{
				TestEqual(FString::Printf(TEXT("%s next %d"), *Case, I), MwLeveledFixtureText(Rng.Next()),
						  (*NextValues)[I]->AsString());
			}
		}
		else
		{
			TestTrue(FString::Printf(TEXT("%s next array"), *Case), false);
		}
		const TArray<TSharedPtr<FJsonValue>>* RollValues = nullptr;
		if (Exp->TryGetArrayField(TEXT("roll0to99"), RollValues))
		{
			for (int32 I = 0; I < RollValues->Num(); ++I)
			{
				TestEqual(FString::Printf(TEXT("%s roll0to99 %d"), *Case, I), Rng.Roll0to99(),
						  static_cast<int32>((*RollValues)[I]->AsNumber()));
			}
		}
		else
		{
			TestTrue(FString::Printf(TEXT("%s roll0to99 array"), *Case), false);
		}
		const TArray<TSharedPtr<FJsonValue>>* DiceValues = nullptr;
		if (Exp->TryGetArrayField(TEXT("roll_dice"), DiceValues))
		{
			for (int32 I = 0; I < DiceValues->Num(); ++I)
			{
				const TSharedPtr<FJsonObject> Dice = (*DiceValues)[I]->AsObject();
				if (!TestNotNull(FString::Printf(TEXT("%s roll_dice %d"), *Case, I), Dice.Get()))
				{
					continue;
				}
				const int32 Count = static_cast<int32>(Dice->GetNumberField(TEXT("count")));
				TestEqual(FString::Printf(TEXT("%s roll_dice %d"), *Case, Count), Rng.RollDice(Count),
						  static_cast<int32>(Dice->GetNumberField(TEXT("value"))));
			}
		}
		else
		{
			TestTrue(FString::Printf(TEXT("%s roll_dice array"), *Case), false);
		}
	}

	// The rule over the lists: the same reference gives the same creature, and every branch of the rule reads
	// the same way as the Python rule.
	int32 SeenCreature = 0, SeenNone = 0, SeenNpc = 0, SeenFail = 0, SeenNested = 0;
	for (const TSharedPtr<FJsonValue>& Value : *CaseValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("rule case"), Exp.Get()))
		{
			continue;
		}
		const FString Cell = Exp->GetStringField(TEXT("cell"));
		const FString Ref = Exp->GetStringField(TEXT("ref"));
		const FString Base = Exp->GetStringField(TEXT("base_id"));
		const int32 Level = static_cast<int32>(Exp->GetNumberField(TEXT("level")));
		const FString Case = FString::Printf(TEXT("%s/%s %s level %d"), *Cell, *Ref, *Base, Level);

		uint64 State = 0;
		const MwLeveled::FPick Pick = MwLeveled::ResolveCellReference(Cell, Ref, Base, Content, Level, &State);
		TestEqual(FString::Printf(TEXT("%s kind"), *Case), FString(MwLeveled::KindName(Pick.Kind)),
				  Exp->GetStringField(TEXT("kind")));
		TestEqual(FString::Printf(TEXT("%s id"), *Case), Pick.Id, Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s why"), *Case), Pick.Why, Exp->GetStringField(TEXT("why")));
		TestEqual(FString::Printf(TEXT("%s depth"), *Case), Pick.Depth,
				  static_cast<int32>(Exp->GetNumberField(TEXT("depth"))));
		TestEqual(FString::Printf(TEXT("%s generator state"), *Case), MwLeveledFixtureText(State),
				  Exp->GetStringField(TEXT("state")));

		// The same seed again: a cell keeps its creatures from one load to the next.
		uint64 AgainState = 0;
		const MwLeveled::FPick Again = MwLeveled::ResolveCellReference(Cell, Ref, Base, Content, Level, &AgainState);
		TestEqual(FString::Printf(TEXT("%s kind again"), *Case), FString(MwLeveled::KindName(Again.Kind)),
				  Exp->GetStringField(TEXT("again_kind")));
		TestEqual(FString::Printf(TEXT("%s id again"), *Case), Again.Id, Exp->GetStringField(TEXT("again_id")));
		TestEqual(FString::Printf(TEXT("%s state again"), *Case), MwLeveledFixtureText(AgainState),
				  Exp->GetStringField(TEXT("again_state")));

		if (Pick.Kind == MwLeveled::EKind::Creature) { ++SeenCreature; }
		else if (Pick.Kind == MwLeveled::EKind::None) { ++SeenNone; }
		else if (Pick.Kind == MwLeveled::EKind::Npc) { ++SeenNpc; }
		else { ++SeenFail; }
		if (Pick.Depth > 0) { ++SeenNested; }
	}
	TestTrue(TEXT("the cases cover a creature, a none, a npc and a failure"),
			 SeenCreature > 0 && SeenNone > 0 && SeenNpc > 0 && SeenFail > 0);
	TestTrue(TEXT("the cases go into a nested list"), SeenNested > 0);

	// The rule of the level of a new game, and the guard against a list that names itself.
	TestEqual(TEXT("the level of a new game"), MwLeveled::PlayerLevelNewGame, 1);
	TestEqual(TEXT("the depth a cycle stops at"), MwLeveled::MaxListDepth, 16);
	// loadlevlist.hpp: CreatureLevList::AllLevels is 0x01, not the 0x02 an item list uses for it.
	TestEqual(TEXT("the all levels bit of a creature list"), static_cast<int32>(MwLeveled::AllLevels), 0x01);
	{
		// The pair of the fixture that differs only in that bit: the same three entries, one list with the flag
		// and one without. At level 6 the flagged list can give any of the three, the other only the scamp.
		const FMwEsmLeveledCreature* Flagged = Content.LeveledCreatures.Find(TEXT("ex_all_lev+0"));
		const FMwEsmLeveledCreature* Plain = Content.LeveledCreatures.Find(TEXT("ex_low_lev+0"));
		if (TestTrue(TEXT("the fixture holds the all levels pair"), Flagged != nullptr && Plain != nullptr))
		{
			TestTrue(TEXT("one of the pair carries the flag"), (Flagged->Flags & MwLeveled::AllLevels) != 0);
			TestTrue(TEXT("the other does not"), (Plain->Flags & MwLeveled::AllLevels) == 0);
			TSet<FString> FlaggedIds, PlainIds;
			// The same twelve references the fixture lists for these three lists (refs 2000..2011 of cell -2,-9,
			// level 6), so the spread below is the spread the recorded cases hold.
			for (int32 I = 0; I < 12; ++I)
			{
				MwLeveled::FRng RngA(MwLeveled::ReferenceSeed(TEXT("-2,-9"), FString::FromInt(2000 + I)));
				const MwLeveled::FPick A = MwLeveled::PickFromList(*Flagged, Content, 6, RngA);
				if (A.Kind == MwLeveled::EKind::Creature) { FlaggedIds.Add(A.Id); }
				MwLeveled::FRng RngB(MwLeveled::ReferenceSeed(TEXT("-2,-9"), FString::FromInt(2000 + I)));
				const MwLeveled::FPick B = MwLeveled::PickFromList(*Plain, Content, 6, RngB);
				if (B.Kind == MwLeveled::EKind::Creature) { PlainIds.Add(B.Id); }
			}
			TestEqual(TEXT("at level 6 the flagged list gives every entry the player reaches"),
					 FlaggedIds.Num(), 3);
			TestTrue(TEXT("the flagged list reaches the entry of level 1"), FlaggedIds.Contains(TEXT("mudcrab")));
			TestTrue(TEXT("and the entry of level 5"), FlaggedIds.Contains(TEXT("scamp")));
			TestEqual(TEXT("at level 6 the unflagged list knows one candidate"), PlainIds.Num(), 1);
			TestTrue(TEXT("that candidate is the highest entry the player reaches"),
					 PlainIds.Contains(TEXT("scamp")));
		}
	}
	{
		MwLeveled::FRng Rng(MwLeveled::ReferenceSeed(TEXT("-2,-9"), TEXT("1000")));
		const MwLeveled::FPick Direct = MwLeveled::ResolveReference(TEXT("mudcrab"), Content, 1, Rng);
		TestEqual(TEXT("a CREA reference is that creature"), FString(MwLeveled::KindName(Direct.Kind)),
				  FString(TEXT("creature")));
		TestEqual(TEXT("a CREA reference names no branch"), Direct.Why, FString());
		const MwLeveled::FPick Unknown = MwLeveled::ResolveReference(TEXT("no_such_record"), Content, 1, Rng);
		TestEqual(TEXT("an id the content does not know fails"), FString(MwLeveled::KindName(Unknown.Kind)),
				  FString(TEXT("fail")));
		TestEqual(TEXT("an unknown id is no_record"), Unknown.Why, FString(TEXT("no_record")));
	}
	TestEqual(TEXT("KindOf a creature"), MwLeveled::KindOf(TEXT("MudCrab"), Content), FString(TEXT("CREA")));
	TestEqual(TEXT("KindOf a list"), MwLeveled::KindOf(TEXT("ex_crab_lev+0"), Content), FString(TEXT("LEVC")));
	TestEqual(TEXT("KindOf cattle"), MwLeveled::KindOf(TEXT("cattle_red_m01"), Content), FString(TEXT("NPC_")));
	TestEqual(TEXT("KindOf nothing"), MwLeveled::KindOf(TEXT("nope"), Content), FString());
	TestEqual(TEXT("the key of an exterior cell"), MwLeveled::CellKey(FIntPoint(-2, -9)), FString(TEXT("-2,-9")));
	TestEqual(TEXT("the key of an interior cell"), MwLeveled::CellKey(FString(TEXT("Test Room"))),
			  FString(TEXT("Test Room")));
	return true;
}
