#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwEsmParse.h"
#include "Data/MwItems.h"
#include "Data/MwLeveled.h"
#include "Dom/JsonValue.h"
#include "Engine/GameInstance.h"
#include "Misc/AutomationTest.h"
#include "Tests/MwTestUtil.h"
#include "World/MwWorldState.h"

// The state of the world the player changes (spec 4 of the step 22 design): the references that have been
// taken, the contents of a container once it has been opened, and the inventory of the player. The records come
// from the fixture of tests/runtime_fixtures.py (the CONT records with their NPCO lines, the LEVI lists and the
// item records of tests/fixtures/runtime/items.json), so the contents rolled at the first opening are compared
// with what tools/tes3tool/items.py container_contents made for the same reference.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwWorldStateTest, "MorrowindUE.World.WorldState", MW_TEST_FLAGS)

bool FMwWorldStateTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("items.json"));
	if (!TestNotNull(TEXT("items.json"), Json.Get()))
	{
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* ItemValues = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* ClothingValues = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* ArmorValues = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* ListValues = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* ContainerValues = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* ContentValues = nullptr;
	if (!Json->TryGetArrayField(TEXT("items"), ItemValues)
		|| !Json->TryGetArrayField(TEXT("clothing"), ClothingValues)
		|| !Json->TryGetArrayField(TEXT("armor"), ArmorValues)
		|| !Json->TryGetArrayField(TEXT("lists"), ListValues)
		|| !Json->TryGetArrayField(TEXT("containers"), ContainerValues)
		|| !Json->TryGetArrayField(TEXT("contents"), ContentValues))
	{
		TestTrue(TEXT("items.json has items, clothing, armor, lists, containers and contents"), false);
		return false;
	}

	// The content of the fixture: the same maps MwLoadContent fills.
	FMwContent Content;
	for (const TSharedPtr<FJsonValue>& Value : *ItemValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		FMwEsmRecord Rec;
		Rec.Type = Exp->GetStringField(TEXT("record"));
		Rec.Data = MwTest::HexToBytes(Exp->GetStringField(TEXT("hex")));
		FMwEsmItem Item;
		if (MwEsmItemOf(Rec, Item))
		{
			Content.Items.Add(Item.Id.ToLower(), Item);
			FMwContentObject Obj;
			Obj.Type = Item.Record;
			Obj.Model = Item.Model;
			Content.Objects.Add(Item.Id.ToLower(), Obj);
		}
	}
	for (const TSharedPtr<FJsonValue>& Value : *ClothingValues)
	{
		FMwEsmRecord Rec;
		Rec.Type = TEXT("CLOT");
		Rec.Data = MwTest::HexToBytes(Value->AsObject()->GetStringField(TEXT("hex")));
		const FMwEsmWearable Wearable = MwEsmClothingOf(Rec);
		Content.Wearables.Add(Wearable.Id.ToLower(), Wearable);
		FMwContentObject Obj;
		Obj.Type = TEXT("CLOT");
		Content.Objects.Add(Wearable.Id.ToLower(), Obj);
	}
	for (const TSharedPtr<FJsonValue>& Value : *ArmorValues)
	{
		FMwEsmRecord Rec;
		Rec.Type = TEXT("ARMO");
		Rec.Data = MwTest::HexToBytes(Value->AsObject()->GetStringField(TEXT("hex")));
		const FMwEsmWearable Wearable = MwEsmArmorOf(Rec);
		Content.Wearables.Add(Wearable.Id.ToLower(), Wearable);
		FMwContentObject Obj;
		Obj.Type = TEXT("ARMO");
		Content.Objects.Add(Wearable.Id.ToLower(), Obj);
	}
	for (const TSharedPtr<FJsonValue>& Value : *ListValues)
	{
		FMwEsmRecord Rec;
		Rec.Type = TEXT("LEVI");
		Rec.Data = MwTest::HexToBytes(Value->AsObject()->GetStringField(TEXT("hex")));
		const FMwEsmLeveledItem List = MwEsmLeveledItemOf(Rec);
		Content.LeveledItems.Add(List.Id.ToLower(), List);
	}
	for (const TSharedPtr<FJsonValue>& Value : *ContainerValues)
	{
		FMwEsmRecord Rec;
		Rec.Type = TEXT("CONT");
		Rec.Data = MwTest::HexToBytes(Value->AsObject()->GetStringField(TEXT("hex")));
		const FMwEsmContainer Container = MwEsmContainerOf(Rec);
		Content.Containers.Add(Container.Id.ToLower(), Container);
	}

	// The barrel of the ring of the fixture: the cell key and the reference number items.py rolled its
	// contents for.
	// The cell key of the barrel: "x,y" outside (MwLeveled::CellKey), which is what the fixture
	// rolled its contents under.
	const FString CellKey = TEXT("-2,-9");
	const uint32 BarrelRef = 0x0002a333;
	const uint32 RingRef = 0x0002a334;
	TSharedPtr<FJsonObject> ExpectedBarrel;
	for (const TSharedPtr<FJsonValue>& Value : *ContentValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (Exp->GetStringField(TEXT("cell")) == CellKey
			&& static_cast<uint32>(Exp->GetNumberField(TEXT("refnum"))) == BarrelRef)
		{
			ExpectedBarrel = Exp;
		}
	}
	if (!TestNotNull(TEXT("the fixture rolled the barrel"), ExpectedBarrel.Get()))
	{
		return false;
	}

	// The state itself. It is a game instance subsystem, which lives across the map loads of a travel; the
	// test drives it directly, on a game instance of its own (a subsystem may only be created inside one).
	UGameInstance* Instance = NewObject<UGameInstance>(GetTransientPackage());
	UMwWorldState* State = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	if (!TestNotNull(TEXT("the world state"), State))
	{
		return false;
	}
	State->Clear();
	TestEqual(TEXT("nothing taken yet"), State->TakenCount(), 0);
	TestEqual(TEXT("no changes yet"), State->Changes().Num(), 0);
	TestEqual(TEXT("no inventory"), State->SlotCount(), 0);

	// Take a reference: it is taken once, it stops being built, and its item is in the inventory.
	TestTrue(TEXT("take the ring"), State->Take(CellKey, RingRef, TEXT("ex_ring_keley"), 1));
	TestTrue(TEXT("the reference is taken"), State->IsTaken(CellKey, RingRef));
	TestFalse(TEXT("the same reference is not taken twice"), State->Take(CellKey, RingRef, TEXT("ex_ring_keley")));
	TestFalse(TEXT("a reference of another cell is not taken"), State->IsTaken(TEXT("ex_items_cell"), BarrelRef));
	TestEqual(TEXT("one taken reference"), State->TakenCount(), 1);
	TestEqual(TEXT("the ring is in the inventory"), State->Count(TEXT("ex_ring_keley")), 1);
	TestEqual(TEXT("has the ring"), State->Has(TEXT("ex_ring_keley")), true);
	TestEqual(TEXT("has two of it"), State->Has(TEXT("ex_ring_keley"), 2), false);
	TestEqual(TEXT("one change"), State->Changes().Num(), 1);
	if (State->Changes().Num() > 0)
	{
		TestEqual(TEXT("the take line"), State->Changes()[0],
				  FString(TEXT("take ex_ring_keley x1 from -2,-9 ref 172852")));
	}
	if (const TArray<FString> Lines = State->TakenLines(); Lines.Num() > 0)
	{
		TestEqual(TEXT("the taken line"), Lines[0], FString(TEXT("-2,-9 172852 ex_ring_keley")));
	}

	// mw.give and its twin: the stacks are ordered by the first add, and a stack that empties goes away.
	TestTrue(TEXT("give cups"), State->Give(TEXT("ex_misc_wood_cup"), 3));
	TestTrue(TEXT("give more cups"), State->Give(TEXT("ex_misc_wood_cup"), 2));
	TestTrue(TEXT("give a shirt"), State->Give(TEXT("ex_cloth_shirt"), 1));
	TestEqual(TEXT("five cups"), State->Count(TEXT("ex_misc_wood_cup")), 5);
	TestEqual(TEXT("three stacks"), State->SlotCount(), 3);
	if (State->SlotCount() == 3)
	{
		TestEqual(TEXT("the first stack"), State->Slots()[0].Id, FString(TEXT("ex_ring_keley")));
		TestEqual(TEXT("the second stack"), State->Slots()[1].Id, FString(TEXT("ex_misc_wood_cup")));
		TestEqual(TEXT("the third stack"), State->Slots()[2].Id, FString(TEXT("ex_cloth_shirt")));
		TestEqual(TEXT("the count of the second stack"), State->Slots()[1].Count, 5);
	}
	TestFalse(TEXT("not enough to remove"), State->Remove(TEXT("ex_misc_wood_cup"), 6));
	TestTrue(TEXT("remove the cups"), State->Remove(TEXT("ex_misc_wood_cup"), 5));
	TestEqual(TEXT("no cups left"), State->Count(TEXT("ex_misc_wood_cup")), 0);
	TestEqual(TEXT("two stacks left"), State->SlotCount(), 2);
	TestFalse(TEXT("give nothing"), State->Give(TEXT("ex_misc_wood_cup"), 0));
	TestFalse(TEXT("give no id"), State->Give(TEXT(""), 1));

	// The weight of the inventory: the weight of the record over the count of the stack, from the item record
	// and from the CLOT record of a wearable. The expected sum is made of the same record weights, so the two
	// sides add the same numbers.
	{
		double Expected = 0.0;
		for (const UMwWorldState::FSlot& Slot : State->Slots())
		{
			if (const FMwEsmItem* Item = Content.Items.Find(Slot.Id.ToLower()))
			{
				Expected += Item->Weight * static_cast<double>(Slot.Count);
			}
			else if (const FMwEsmWearable* Wearable = Content.Wearables.Find(Slot.Id.ToLower()))
			{
				Expected += Wearable->Weight * static_cast<double>(Slot.Count);
			}
		}
		TestTrue(TEXT("the ring and the shirt weigh something"), Expected > 0.0);
		TestEqual(TEXT("the weight of the inventory"), State->TotalWeight(Content), Expected);
	}

	// The contents of a container: rolled at the first opening with the generator of the reference, and the
	// same the second time.
	const MwItems::FContents* Barrel = State->OpenContainer(CellKey, BarrelRef, TEXT("ex_barrel_ring"), Content);
	if (!TestNotNull(TEXT("the barrel opened"), Barrel))
	{
		return false;
	}
	TestTrue(TEXT("the barrel is open"), State->IsOpened(CellKey, BarrelRef));
	TestEqual(TEXT("the seed of the barrel"), Barrel->Seed, MwItems::ContainerSeed(CellKey, BarrelRef));
	const TArray<TSharedPtr<FJsonValue>>* ExpItems = nullptr;
	if (TestTrue(TEXT("the expected contents"), ExpectedBarrel->TryGetArrayField(TEXT("contents"), ExpItems))
		&& ExpItems != nullptr)
	{
		TestEqual(TEXT("the rolled item count"), Barrel->Items.Num(), ExpItems->Num());
		for (int32 I = 0; I < ExpItems->Num() && I < Barrel->Items.Num(); ++I)
		{
			const TSharedPtr<FJsonObject> ExpItem = (*ExpItems)[I]->AsObject();
			TestEqual(FString::Printf(TEXT("barrel item %d id"), I), Barrel->Items[I].Id,
					  ExpItem->GetStringField(TEXT("id")));
			TestEqual(FString::Printf(TEXT("barrel item %d count"), I), Barrel->Items[I].Count,
					  static_cast<int32>(ExpItem->GetNumberField(TEXT("count"))));
		}
	}
	// The same reference opened again: the same contents, not a new roll.
	const MwItems::FContents* Again = State->OpenContainer(CellKey, BarrelRef, TEXT("ex_barrel_ring"), Content);
	if (TestNotNull(TEXT("the barrel opened again"), Again))
	{
		TestEqual(TEXT("the same item count"), Again->Items.Num(), Barrel->Items.Num());
		TestEqual(TEXT("the same seed"), Again->Seed, Barrel->Seed);
		for (int32 I = 0; I < Again->Items.Num() && I < Barrel->Items.Num(); ++I)
		{
			TestEqual(FString::Printf(TEXT("second open item %d"), I), Again->Items[I].Id, Barrel->Items[I].Id);
			TestEqual(FString::Printf(TEXT("second open count %d"), I), Again->Items[I].Count,
					  Barrel->Items[I].Count);
		}
	}
	// A container the content does not have: nothing opens.
	TestTrue(TEXT("no such container"),
			 State->OpenContainer(CellKey, 0x00000099, TEXT("no_such_container"), Content) == nullptr);

	// Move things both ways between the player and the opened barrel.
	const FString CupId = TEXT("ex_misc_wood_cup");
	const int32 CupsInBarrel = [&]()
	{
		for (const MwLeveled::FInventoryEntry& Entry : Barrel->Items)
		{
			if (Entry.Id == CupId)
			{
				return Entry.Count;
			}
		}
		return 0;
	}();
	if (TestTrue(TEXT("the barrel holds cups"), CupsInBarrel > 0))
	{
		TestTrue(TEXT("take a cup from the barrel"), State->TakeFrom(CellKey, BarrelRef, CupId, 1));
		TestEqual(TEXT("the player has one cup"), State->Count(CupId), 1);
		TestTrue(TEXT("put the cup back"), State->Put(CellKey, BarrelRef, CupId, 1));
		TestEqual(TEXT("the player has none"), State->Count(CupId), 0);
		const MwItems::FContents* After = State->ContainerContents(CellKey, BarrelRef);
		if (TestNotNull(TEXT("the barrel is still open"), After))
		{
			int32 Now = 0;
			for (const MwLeveled::FInventoryEntry& Entry : After->Items)
			{
				if (Entry.Id == CupId)
				{
					Now = Entry.Count;
				}
			}
			TestEqual(TEXT("the barrel holds what it held"), Now, CupsInBarrel);
		}
		TestFalse(TEXT("take more cups than the barrel holds"),
				  State->TakeFrom(CellKey, BarrelRef, CupId, CupsInBarrel + 10));
		TestFalse(TEXT("put what the player does not have"), State->Put(CellKey, BarrelRef, CupId, 4));
		TestFalse(TEXT("an id the barrel does not hold"), State->TakeFrom(CellKey, BarrelRef, TEXT("no_such_id"), 1));
		TestFalse(TEXT("a container that is not open"),
				  State->Put(TEXT("ex_items_cell"), 0x00000002, CupId, 1));
	}

	// Take all: every stack of the barrel goes to the player and the barrel is empty.
	TestTrue(TEXT("take all"), State->TakeAllFrom(CellKey, BarrelRef));
	if (const MwItems::FContents* Emptied = State->ContainerContents(CellKey, BarrelRef))
	{
		TestEqual(TEXT("the barrel is empty"), Emptied->Items.Num(), 0);
	}
	TestTrue(TEXT("the player holds the ring of the barrel"), State->Has(TEXT("ex_ring_keley"), 2));

	// The log: one line per change.
	TestTrue(TEXT("the log grew"), State->Changes().Num() >= 8);

	// Clear: a new game starts from nothing.
	State->Clear();
	TestEqual(TEXT("nothing taken"), State->TakenCount(), 0);
	TestEqual(TEXT("no inventory"), State->SlotCount(), 0);
	TestEqual(TEXT("no log"), State->Changes().Num(), 0);
	TestFalse(TEXT("the barrel is not open any more"), State->IsOpened(CellKey, BarrelRef));

	return true;
}
