#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwEsmParse.h"
#include "Data/MwLeveled.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

// The leveled item rule over the synthetic records of tests/runtime_fixtures.py: the LEVI record (the header
// of a LEVC record with INAM entry ids), the flags of ItemLevList (Each 0x01 and AllLevels 0x02 of
// vendor/OpenMW-src/loadlevlist.hpp, swapped against the flags of a creature list), the pick the rule of
// vendor/OpenMW-src/levelledlist.hpp makes out of a list with creature=false, and the way one line of an NPC
// inventory is rolled over its count (runtime step 19). The expected numbers are what tools/tes3tool/leveled.py
// produced, so the C++ rule and the Python rule have to agree.

// A 64 bit number of the fixture: it is kept as a decimal string, because a JSON number would lose its low
// bits on the way through a double.
static uint64 MwLeveledItemFixtureUint64(const FString& Text)
{
	return FCString::Strtoui64(*Text, nullptr, 10);
}

static FString MwLeveledItemFixtureText(uint64 Value)
{
	return FString::Printf(TEXT("%llu"), Value);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwLeveledItemsTest, "MorrowindUE.Data.LeveledItems", MW_TEST_FLAGS)

bool FMwLeveledItemsTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("leveled_items.json"));
	if (!TestNotNull(TEXT("leveled_items.json"), Json.Get()))
	{
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* ItemValues = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* ListValues = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* RngValues = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* PickValues = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* InventoryValues = nullptr;
	if (!Json->TryGetArrayField(TEXT("items"), ItemValues)
		|| !Json->TryGetArrayField(TEXT("lists"), ListValues)
		|| !Json->TryGetArrayField(TEXT("rng"), RngValues)
		|| !Json->TryGetArrayField(TEXT("picks"), PickValues)
		|| !Json->TryGetArrayField(TEXT("inventories"), InventoryValues))
	{
		TestTrue(TEXT("leveled_items.json has items, lists, rng, picks and inventories"), false);
		return false;
	}

	// The content: the items of the fixture land in the Objects map the load order fills, so the store of the
	// rule can tell an item id from a list id from nothing.
	FMwContent Content;
	for (const TSharedPtr<FJsonValue>& Value : *ItemValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("item case"), Exp.Get()))
		{
			continue;
		}
		FMwContentObject Obj;
		Obj.Type = Exp->GetStringField(TEXT("record"));
		Content.Objects.Add(Exp->GetStringField(TEXT("id")).ToLower(), Obj);
	}

	// The record: the same header as a LEVC record, with the entries written as INAM id and INTV level pairs.
	for (const TSharedPtr<FJsonValue>& Value : *ListValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("list case"), Exp.Get()))
		{
			continue;
		}
		FMwEsmRecord Rec;
		Rec.Type = TEXT("LEVI");
		Rec.Data = MwTest::HexToBytes(Exp->GetStringField(TEXT("hex")));
		const FMwEsmLeveledItem List = MwEsmLeveledItemOf(Rec);
		const FString Case = FString::Printf(TEXT("list %s"), *Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s id"), *Case), List.Id, Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s flags"), *Case), static_cast<int32>(List.Flags),
				  static_cast<int32>(Exp->GetNumberField(TEXT("flags"))));
		TestEqual(FString::Printf(TEXT("%s chance none"), *Case), List.ChanceNone,
				  static_cast<int32>(Exp->GetNumberField(TEXT("chance_none"))));
		const TSharedPtr<FJsonObject> Named = Exp->GetObjectField(TEXT("flags_named"));
		if (TestNotNull(FString::Printf(TEXT("%s flags named"), *Case), Named.Get()))
		{
			// ItemLevList::Flags of loadlevlist.hpp: Each 0x01 and AllLevels 0x02.
			TestEqual(FString::Printf(TEXT("%s each"), *Case), (List.Flags & MwLeveled::Each) != 0,
					  Named->GetBoolField(TEXT("each")));
			TestEqual(FString::Printf(TEXT("%s all levels"), *Case), (List.Flags & MwLeveled::ItemAllLevels) != 0,
					  Named->GetBoolField(TEXT("all_levels")));
			int32 Other = 0;
			for (uint32 Bit = 0x04; Bit <= 0x80u; Bit <<= 1)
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
		Content.LeveledItems.Add(List.Id.ToLower(), List);
	}
	TestEqual(TEXT("the fixture holds every list"), Content.LeveledItems.Num(), ListValues->Num());

	const MwLeveled::FItemStore Store{&Content};
	TestEqual(TEXT("KindOf a list"), Store.KindOf(TEXT("EX_I_TWO")), FString(TEXT("LEVI")));
	TestEqual(TEXT("KindOf an item"), Store.KindOf(TEXT("Iron Helmet")), FString(TEXT("item")));
	TestEqual(TEXT("KindOf nothing"), Store.KindOf(TEXT("no_such_item")), FString());
	TestTrue(TEXT("a CLOT and an ARMO are items"), MwLeveled::IsItemRecordType(TEXT("CLOT"))
			 && MwLeveled::IsItemRecordType(TEXT("ARMO")) && MwLeveled::IsItemRecordType(TEXT("WEAP")));
	TestFalse(TEXT("a BODY record is no item"), MwLeveled::IsItemRecordType(TEXT("BODY")));

	// The generator: the seed of a record and the stream that follows it.
	for (const TSharedPtr<FJsonValue>& Value : *RngValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("rng case"), Exp.Get()))
		{
			continue;
		}
		const FString Npc = Exp->GetStringField(TEXT("npc"));
		const FString Case = FString::Printf(TEXT("rng %s"), *Npc);
		const uint64 Seed = MwLeveled::RecordSeed(Npc);
		TestEqual(FString::Printf(TEXT("%s seed"), *Case), MwLeveledItemFixtureText(Seed),
				  Exp->GetStringField(TEXT("seed")));
		MwLeveled::FRng Rng(Seed);
		const TArray<TSharedPtr<FJsonValue>>* NextValues = nullptr;
		if (Exp->TryGetArrayField(TEXT("next"), NextValues))
		{
			TestEqual(FString::Printf(TEXT("%s stream length"), *Case), NextValues->Num(), 4);
			for (int32 I = 0; I < NextValues->Num(); ++I)
			{
				TestEqual(FString::Printf(TEXT("%s next %d"), *Case, I), MwLeveledItemFixtureText(Rng.Next()),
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

	// The rule over the lists: every branch of getLevelledItem with creature=false reads the same way as the
	// Python rule, and the same seed gives the same item.
	int32 SeenItem = 0, SeenNone = 0, SeenFail = 0, SeenNested = 0;
	TSet<FString> Whys;
	for (const TSharedPtr<FJsonValue>& Value : *PickValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("pick case"), Exp.Get()))
		{
			continue;
		}
		const FString ListId = Exp->GetStringField(TEXT("list"));
		const int32 Level = static_cast<int32>(Exp->GetNumberField(TEXT("level")));
		const FString Case = FString::Printf(TEXT("%s level %d seed %s"), *ListId, Level,
											*Exp->GetStringField(TEXT("seed")));
		const FMwEsmLeveledItem* List = Content.LeveledItems.Find(ListId.ToLower());
		if (!TestNotNull(FString::Printf(TEXT("%s list"), *Case), List))
		{
			continue;
		}
		MwLeveled::FRng Rng(MwLeveledItemFixtureUint64(Exp->GetStringField(TEXT("seed"))));
		const MwLeveled::FItemPick Pick = MwLeveled::PickFromItemList(*List, Store, Level, Rng);
		TestEqual(FString::Printf(TEXT("%s kind"), *Case), FString(MwLeveled::KindName(Pick.Kind)),
				  Exp->GetStringField(TEXT("kind")));
		TestEqual(FString::Printf(TEXT("%s id"), *Case), Pick.Id, Exp->GetStringField(TEXT("id")));
		TestEqual(FString::Printf(TEXT("%s why"), *Case), Pick.Why, Exp->GetStringField(TEXT("why")));
		TestEqual(FString::Printf(TEXT("%s depth"), *Case), Pick.Depth,
				  static_cast<int32>(Exp->GetNumberField(TEXT("depth"))));
		TestEqual(FString::Printf(TEXT("%s generator state"), *Case), MwLeveledItemFixtureText(Rng.State),
				  Exp->GetStringField(TEXT("state")));
		if (Pick.Kind == MwLeveled::EKind::Item) { ++SeenItem; }
		else if (Pick.Kind == MwLeveled::EKind::None) { ++SeenNone; }
		else { ++SeenFail; }
		if (Pick.Depth > 0) { ++SeenNested; }
		Whys.Add(Pick.Why);
	}
	TestTrue(TEXT("the cases cover an item, a none and a failure"),
			 SeenItem > 0 && SeenNone > 0 && SeenFail > 0);
	TestTrue(TEXT("the cases go into a nested list"), SeenNested > 0);
	TestTrue(TEXT("the cases show the chance, the level, the broken entry and the cycle"),
			 Whys.Contains(FString()) && Whys.Contains(TEXT("chance_none"))
			 && Whys.Contains(TEXT("no_entry_for_level")) && Whys.Contains(TEXT("missing_record"))
			 && Whys.Contains(TEXT("list_cycle")));

	// The pair the flag is tested on: the same three entries, one list with ItemLevList::AllLevels (0x02) and
	// one without. At level 6 the flagged list can give any of the three, the other only the highest entry the
	// player reaches - and so does the list carrying 0x01, which is Each here and AllLevels for a creature.
	{
		const FMwEsmLeveledItem* Flagged = Content.LeveledItems.Find(TEXT("ex_i_all"));
		const FMwEsmLeveledItem* Plain = Content.LeveledItems.Find(TEXT("ex_i_low"));
		const FMwEsmLeveledItem* EachList = Content.LeveledItems.Find(TEXT("ex_i_each"));
		if (TestTrue(TEXT("the fixture holds the all levels pair"),
					 Flagged != nullptr && Plain != nullptr && EachList != nullptr))
		{
			TestTrue(TEXT("one of the pair carries the item all levels bit"),
					 (Flagged->Flags & MwLeveled::ItemAllLevels) != 0);
			TestTrue(TEXT("the other does not"), (Plain->Flags & MwLeveled::ItemAllLevels) == 0);
			TestTrue(TEXT("the third carries Each, the bit that is AllLevels for a creature list"),
					 (EachList->Flags & MwLeveled::Each) != 0
					 && (EachList->Flags & MwLeveled::ItemAllLevels) == 0);
			TSet<FString> FlaggedIds, PlainIds, EachIds;
			for (int32 I = 0; I < 8; ++I)
			{
				const FString Npc = FString::Printf(TEXT("ex_levi_npc_%02d"), I);
				MwLeveled::FRng RngA(MwLeveled::RecordSeed(Npc));
				const MwLeveled::FItemPick A = MwLeveled::PickFromItemList(*Flagged, Store, 6, RngA);
				if (A.Kind == MwLeveled::EKind::Item) { FlaggedIds.Add(A.Id); }
				MwLeveled::FRng RngB(MwLeveled::RecordSeed(Npc));
				const MwLeveled::FItemPick B = MwLeveled::PickFromItemList(*Plain, Store, 6, RngB);
				if (B.Kind == MwLeveled::EKind::Item) { PlainIds.Add(B.Id); }
				MwLeveled::FRng RngC(MwLeveled::RecordSeed(Npc));
				const MwLeveled::FItemPick C = MwLeveled::PickFromItemList(*EachList, Store, 6, RngC);
				if (C.Kind == MwLeveled::EKind::Item) { EachIds.Add(C.Id); }
			}
			TestEqual(TEXT("at level 6 the flagged list gives every entry the player reaches"),
					  FlaggedIds.Num(), 3);
			TestTrue(TEXT("the flagged list reaches the entry of level 1"),
					 FlaggedIds.Contains(TEXT("iron helmet")));
			TestTrue(TEXT("and the entry of level 5"), FlaggedIds.Contains(TEXT("chitin greaves")));
			TestEqual(TEXT("at level 6 the unflagged list knows one candidate"), PlainIds.Num(), 1);
			TestTrue(TEXT("that candidate is the highest entry the player reaches"),
					 PlainIds.Contains(TEXT("chitin greaves")));
			TestEqual(TEXT("at level 6 the list with Each knows the same one"), EachIds.Num(), 1);
		}
	}

	// The inventories: a line of a list without Each is one roll for its whole count, a line of a list with
	// Each and more than one unit is abs(count) rolls of one unit of the same sign, a line of count 0 is no
	// line at all, and the items of one id are stacked as a ContainerStore stacks them
	// (addInitialItem and addInitialItemImp of vendor/OpenMW-src/containerstore.cpp).
	int32 RolledUnits = 0, EmptyBags = 0, NegativeRolls = 0;
	for (const TSharedPtr<FJsonValue>& Value : *InventoryValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("inventory case"), Exp.Get()))
		{
			continue;
		}
		const FString Npc = Exp->GetStringField(TEXT("npc"));
		const FString Case = FString::Printf(TEXT("inventory %s"), *Npc);
		TestEqual(FString::Printf(TEXT("%s seed"), *Case), MwLeveledItemFixtureText(MwLeveled::RecordSeed(Npc)),
				  Exp->GetStringField(TEXT("seed")));

		TArray<MwLeveled::FInventoryEntry> Inventory;
		const TArray<TSharedPtr<FJsonValue>>* LineValues = nullptr;
		if (Exp->TryGetArrayField(TEXT("inventory"), LineValues) && LineValues != nullptr)
		{
			for (const TSharedPtr<FJsonValue>& Line : *LineValues)
			{
				const TSharedPtr<FJsonObject> Obj = Line->AsObject();
				if (!TestNotNull(FString::Printf(TEXT("%s line"), *Case), Obj.Get()))
				{
					continue;
				}
				MwLeveled::FInventoryEntry Entry;
				Entry.Id = Obj->GetStringField(TEXT("id"));
				Entry.Count = static_cast<int32>(Obj->GetNumberField(TEXT("count")));
				Inventory.Add(MoveTemp(Entry));
			}
		}
		TArray<MwLeveled::FInventoryRoll> Rolls;
		uint64 State = 0;
		const TArray<MwLeveled::FInventoryEntry> Merged =
			MwLeveled::ExpandNpcInventory(Npc, Inventory, Store, 1, &Rolls, &State);
		TestEqual(FString::Printf(TEXT("%s generator state"), *Case), MwLeveledItemFixtureText(State),
				  Exp->GetStringField(TEXT("state")));

		const TArray<TSharedPtr<FJsonValue>>* ExpResolved = nullptr;
		if (TestTrue(FString::Printf(TEXT("%s resolved"), *Case),
					 Exp->TryGetArrayField(TEXT("resolved"), ExpResolved) && ExpResolved != nullptr))
		{
			TestEqual(FString::Printf(TEXT("%s resolved count"), *Case), Merged.Num(), ExpResolved->Num());
			const int32 Shared = FMath::Min(Merged.Num(), ExpResolved->Num());
			for (int32 I = 0; I < Shared; ++I)
			{
				const TSharedPtr<FJsonObject> Want = (*ExpResolved)[I]->AsObject();
				if (!TestNotNull(FString::Printf(TEXT("%s resolved %d"), *Case, I), Want.Get()))
				{
					continue;
				}
				TestEqual(FString::Printf(TEXT("%s resolved %d id"), *Case, I), Merged[I].Id,
						  Want->GetStringField(TEXT("id")));
				TestEqual(FString::Printf(TEXT("%s resolved %d count"), *Case, I), Merged[I].Count,
						  static_cast<int32>(Want->GetNumberField(TEXT("count"))));
			}
		}
		const TArray<TSharedPtr<FJsonValue>>* ExpRolls = nullptr;
		if (TestTrue(FString::Printf(TEXT("%s rolls"), *Case),
					 Exp->TryGetArrayField(TEXT("picks"), ExpRolls) && ExpRolls != nullptr))
		{
			TestEqual(FString::Printf(TEXT("%s roll count"), *Case), Rolls.Num(), ExpRolls->Num());
			const int32 Shared = FMath::Min(Rolls.Num(), ExpRolls->Num());
			for (int32 I = 0; I < Shared; ++I)
			{
				const TSharedPtr<FJsonObject> Want = (*ExpRolls)[I]->AsObject();
				if (!TestNotNull(FString::Printf(TEXT("%s roll %d"), *Case, I), Want.Get()))
				{
					continue;
				}
				const FString Roll = FString::Printf(TEXT("%s roll %d"), *Case, I);
				TestEqual(FString::Printf(TEXT("%s id"), *Roll), Rolls[I].Id, Want->GetStringField(TEXT("id")));
				TestEqual(FString::Printf(TEXT("%s count"), *Roll), Rolls[I].Count,
						  static_cast<int32>(Want->GetNumberField(TEXT("count"))));
				TestEqual(FString::Printf(TEXT("%s kind"), *Roll), FString(MwLeveled::KindName(Rolls[I].Kind)),
						  Want->GetStringField(TEXT("kind")));
				TestEqual(FString::Printf(TEXT("%s why"), *Roll), Rolls[I].Why,
						  Want->GetStringField(TEXT("why")));
				TestEqual(FString::Printf(TEXT("%s depth"), *Roll), Rolls[I].Depth,
						  static_cast<int32>(Want->GetNumberField(TEXT("depth"))));
				TestEqual(FString::Printf(TEXT("%s list"), *Roll), Rolls[I].List,
						  Want->GetStringField(TEXT("list")));
				if (!Rolls[I].List.IsEmpty()) { ++RolledUnits; }
				if (Rolls[I].Count < 0) { ++NegativeRolls; }
			}
		}
		if (Merged.Num() == 0) { ++EmptyBags; }
	}
	TestTrue(TEXT("the inventories roll the units of a count"), RolledUnits > 20);
	TestTrue(TEXT("one bag ends up empty"), EmptyBags > 0);
	// The sign of the count survives the roll: OpenMW hands a negative count to addImp, which takes that many
	// of the item out of the container, and Morrowind.esm writes 1429 such inventory lines.
	TestTrue(TEXT("a line of a negative count keeps it"), NegativeRolls > 0);

	// The constants of the two list types: the all levels bit is 0x01 for a creature and 0x02 for an item,
	// and Each (0x01) has no meaning in a creature list.
	TestEqual(TEXT("the all levels bit of a creature list"), static_cast<int32>(MwLeveled::AllLevels), 0x01);
	TestEqual(TEXT("the each bit of an item list"), static_cast<int32>(MwLeveled::Each), 0x01);
	TestEqual(TEXT("the all levels bit of an item list"), static_cast<int32>(MwLeveled::ItemAllLevels), 0x02);
	TestEqual(TEXT("the level of a new game"), MwLeveled::PlayerLevelNewGame, 1);
	TestEqual(TEXT("the depth a cycle stops at"), MwLeveled::MaxListDepth, 16);
	return true;
}
