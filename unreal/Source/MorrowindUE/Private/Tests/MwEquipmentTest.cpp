#include "Data/MwBodies.h"
#include "Data/MwEquipment.h"
#include "Data/MwEsmParse.h"
#include "Data/MwEsmReader.h"
#include "Dom/JsonValue.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

// The clothes and armour an NPC puts on by itself and the body those items draw
// (tools/tes3tool/equipment.py: autoEquipArmor of OpenMW 0.48 inventorystore.cpp and updateParts of
// npcanimation.cpp) against the synthetic CLOT, ARMO, BODY and NPC_ records of tests/runtime_fixtures.py.

static void MwEquipmentTestWearable(FAutomationTestBase& Test, const FString& Case, const TSharedPtr<FJsonObject>& Exp,
									const FMwEsmWearable& Got)
{
	Test.TestEqual(Case + TEXT(" id"), Got.Id, Exp->GetStringField(TEXT("id")));
	Test.TestEqual(Case + TEXT(" record"), Got.Record, Exp->GetStringField(TEXT("record")));
	Test.TestEqual(Case + TEXT(" kind"), Got.bArmor, Exp->GetStringField(TEXT("kind")) == TEXT("armor"));
	Test.TestEqual(Case + TEXT(" name"), Got.Name, Exp->GetStringField(TEXT("name")));
	Test.TestEqual(Case + TEXT(" model"), Got.Model, Exp->GetStringField(TEXT("model")));
	Test.TestEqual(Case + TEXT(" icon"), Got.Icon, Exp->GetStringField(TEXT("icon")));
	Test.TestEqual(Case + TEXT(" type"), Got.Type, static_cast<int32>(Exp->GetNumberField(TEXT("type"))));
	Test.TestEqual(Case + TEXT(" type name"), Got.TypeName, Exp->GetStringField(TEXT("type_name")));
	Test.TestEqual(Case + TEXT(" weight"), Got.Weight, Exp->GetNumberField(TEXT("weight")));
	Test.TestEqual(Case + TEXT(" value"), Got.Value, Exp->GetNumberField(TEXT("value")));
	Test.TestEqual(Case + TEXT(" enchant"), Got.Enchant, Exp->GetStringField(TEXT("enchant")));
	Test.TestEqual(Case + TEXT(" script"), Got.Script, Exp->GetStringField(TEXT("script")));

	// A CLOT record carries neither a health nor an armor rating: the fields of the record are unset there.
	const TSharedPtr<FJsonValue> Health = Exp->TryGetField(TEXT("health"));
	const TSharedPtr<FJsonValue> Armor = Exp->TryGetField(TEXT("armor"));
	Test.TestEqual(Case + TEXT(" health set"), Got.Health.IsSet(), Health.IsValid() && Health->Type == EJson::Number);
	Test.TestEqual(Case + TEXT(" armor set"), Got.Armor.IsSet(), Armor.IsValid() && Armor->Type == EJson::Number);
	if (Health.IsValid() && Health->Type == EJson::Number)
	{
		Test.TestEqual(Case + TEXT(" health"), Got.Health.GetValue(), static_cast<int32>(Health->AsNumber()));
	}
	if (Armor.IsValid() && Armor->Type == EJson::Number)
	{
		Test.TestEqual(Case + TEXT(" armor"), Got.Armor.GetValue(), static_cast<int32>(Armor->AsNumber()));
	}

	// The part references: the INDX byte and the BNAM male and CNAM female ids of it.
	const TArray<TSharedPtr<FJsonValue>>* Parts = nullptr;
	if (!Test.TestTrue(Case + TEXT(" parts"), Exp->TryGetArrayField(TEXT("parts"), Parts) && Parts != nullptr))
	{
		return;
	}
	Test.TestEqual(Case + TEXT(" part count"), Got.Parts.Num(), Parts->Num());
	for (int32 i = 0; i < Parts->Num() && i < Got.Parts.Num(); ++i)
	{
		const TSharedPtr<FJsonObject> ExpPart = (*Parts)[i]->AsObject();
		if (!Test.TestTrue(Case + TEXT(" part object"), ExpPart.IsValid()))
		{
			continue;
		}
		const FString PartCase = Case + FString::Printf(TEXT(" part %d"), i);
		Test.TestEqual(PartCase + TEXT(" type"), Got.Parts[i].Part, static_cast<int32>(ExpPart->GetNumberField(TEXT("part"))));
		Test.TestEqual(PartCase + TEXT(" male"), Got.Parts[i].Male, ExpPart->GetStringField(TEXT("male")));
		Test.TestEqual(PartCase + TEXT(" female"), Got.Parts[i].Female, ExpPart->GetStringField(TEXT("female")));
	}
}

// The worn items of a case: slot, record, kind, type, value, armor rating and enchantment.
static void MwEquipmentTestWorn(FAutomationTestBase& Test, const FString& Case,
								const TArray<TSharedPtr<FJsonValue>>* ExpWorn, const TArray<MwEquipment::FWornEntry>& Got)
{
	Test.TestEqual(Case + TEXT(" worn count"), Got.Num(), ExpWorn->Num());
	for (int32 i = 0; i < ExpWorn->Num() && i < Got.Num(); ++i)
	{
		const TSharedPtr<FJsonObject> Exp = (*ExpWorn)[i]->AsObject();
		if (!Test.TestTrue(Case + TEXT(" worn object"), Exp.IsValid()))
		{
			continue;
		}
		const FString WornCase = Case + FString::Printf(TEXT(" worn %d"), i);
		Test.TestEqual(WornCase + TEXT(" slot"), Got[i].Slot, Exp->GetStringField(TEXT("slot")));
		Test.TestEqual(WornCase + TEXT(" id"), Got[i].Id, Exp->GetStringField(TEXT("id")));
		Test.TestEqual(WornCase + TEXT(" kind"), Got[i].Kind, Exp->GetStringField(TEXT("kind")));
		Test.TestEqual(WornCase + TEXT(" type"), Got[i].Type, Exp->GetStringField(TEXT("type")));
		Test.TestEqual(WornCase + TEXT(" value"), Got[i].Value, Exp->GetNumberField(TEXT("value")));
		Test.TestEqual(WornCase + TEXT(" enchanted"), Got[i].bEnchanted, Exp->GetBoolField(TEXT("enchanted")));
		const TSharedPtr<FJsonValue> Armor = Exp->TryGetField(TEXT("armor"));
		const bool bHasArmor = Armor.IsValid() && Armor->Type == EJson::Number;
		Test.TestEqual(WornCase + TEXT(" armor set"), Got[i].Armor.IsSet(), bHasArmor);
		if (bHasArmor)
		{
			Test.TestEqual(WornCase + TEXT(" armor"), Got[i].Armor.GetValue(), static_cast<int32>(Armor->AsNumber()));
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwEquipmentTest, "MorrowindUE.Data.Equipment", MW_TEST_FLAGS)

bool FMwEquipmentTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("equipment.json"));
	if (!TestNotNull(TEXT("equipment.json"), Json.Get()))
	{
		return false;
	}

	// The part reference types: the same list as PARTS of bodies.py, which Data/MwBodies.h carries.
	const TArray<TSharedPtr<FJsonValue>>* PartTypes = nullptr;
	if (!TestTrue(TEXT("part_types"), Json->TryGetArrayField(TEXT("part_types"), PartTypes) && PartTypes != nullptr))
	{
		return false;
	}
	TestEqual(TEXT("part type count"), MwBodies::PartTypes().Num(), PartTypes->Num());
	for (int32 i = 0; i < PartTypes->Num() && i < MwBodies::PartTypes().Num(); ++i)
	{
		TestEqual(FString::Printf(TEXT("part type %d"), i), FString(MwBodies::PartTypes()[i].Type),
				  (*PartTypes)[i]->AsString());
		TestEqual(FString::Printf(TEXT("part type index %s"), *(*PartTypes)[i]->AsString()),
				  MwEquipment::PartTypeIndex((*PartTypes)[i]->AsString()), i);
	}

	// The slots of a clothing and of an armor type, in the order autoEquip tries them.
	const TSharedPtr<FJsonObject> Slots = Json->GetObjectField(TEXT("slots"));
	const TSharedPtr<FJsonObject> ClothingSlots = Slots->GetObjectField(TEXT("clothing"));
	const TSharedPtr<FJsonObject> ArmorSlots = Slots->GetObjectField(TEXT("armor"));
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : ClothingSlots->Values)
	{
		const int32 Type = FCString::Atoi(*Pair.Key);
		const TArray<TSharedPtr<FJsonValue>>* ExpSlots = nullptr;
		if (!TestTrue(FString::Printf(TEXT("clothing slot %d list"), Type),
					  Pair.Value->TryGetArray(ExpSlots) && ExpSlots != nullptr))
		{
			continue;
		}
		const TArray<FString>& Got = MwEquipment::ClothingSlots(Type);
		TestEqual(FString::Printf(TEXT("clothing slot %d count"), Type), Got.Num(), ExpSlots->Num());
		for (int32 i = 0; i < ExpSlots->Num() && i < Got.Num(); ++i)
		{
			TestEqual(FString::Printf(TEXT("clothing slot %d %d"), Type, i), Got[i], (*ExpSlots)[i]->AsString());
		}
	}
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : ArmorSlots->Values)
	{
		const int32 Type = FCString::Atoi(*Pair.Key);
		const TArray<TSharedPtr<FJsonValue>>* ExpSlots = nullptr;
		if (!TestTrue(FString::Printf(TEXT("armor slot %d list"), Type),
					  Pair.Value->TryGetArray(ExpSlots) && ExpSlots != nullptr))
		{
			continue;
		}
		const TArray<FString>& Got = MwEquipment::ArmorSlots(Type);
		TestEqual(FString::Printf(TEXT("armor slot %d count"), Type), Got.Num(), ExpSlots->Num());
		for (int32 i = 0; i < ExpSlots->Num() && i < Got.Num(); ++i)
		{
			TestEqual(FString::Printf(TEXT("armor slot %d %d"), Type, i), Got[i], (*ExpSlots)[i]->AsString());
		}
	}
	// A type number out of range has no slot at all.
	TestEqual(TEXT("no clothing slot for -1"), MwEquipment::ClothingSlots(-1).Num(), 0);
	TestEqual(TEXT("no armor slot for 99"), MwEquipment::ArmorSlots(99).Num(), 0);

	// The slots updateParts walks, and the base priority of each.
	const TArray<TSharedPtr<FJsonValue>>* SlotOrder = nullptr;
	if (!TestTrue(TEXT("slot_order"), Json->TryGetArrayField(TEXT("slot_order"), SlotOrder) && SlotOrder != nullptr))
	{
		return false;
	}
	TestEqual(TEXT("slot order count"), MwEquipment::SlotOrder().Num(), SlotOrder->Num());
	for (int32 i = 0; i < SlotOrder->Num() && i < MwEquipment::SlotOrder().Num(); ++i)
	{
		TestEqual(FString::Printf(TEXT("slot order %d"), i), MwEquipment::SlotOrder()[i], (*SlotOrder)[i]->AsString());
	}
	const TSharedPtr<FJsonObject> PriorityBase = Json->GetObjectField(TEXT("slot_priority_base"));
	for (const FString& Slot : MwEquipment::SlotOrder())
	{
		const TSharedPtr<FJsonValue> Exp = PriorityBase->TryGetField(Slot);
		if (TestTrue(FString::Printf(TEXT("slot %s has a base priority"), *Slot), Exp.IsValid()))
		{
			TestEqual(FString::Printf(TEXT("slot %s base priority"), *Slot), MwEquipment::SlotPriorityBase(Slot),
					  static_cast<int32>(Exp->AsNumber()));
		}
	}

	// The CLOT and the ARMO records: the parse of the fixture, its fields and its part references.
	TMap<FString, FMwEsmWearable> Items;
	const TArray<TSharedPtr<FJsonValue>>* ClothingValues = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* ArmorValues = nullptr;
	if (!TestTrue(TEXT("clothing and armor"),
				  Json->TryGetArrayField(TEXT("clothing"), ClothingValues) && ClothingValues != nullptr
				  && Json->TryGetArrayField(TEXT("armor"), ArmorValues) && ArmorValues != nullptr))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : *ClothingValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("clothing case"), Exp.Get()))
		{
			continue;
		}
		FMwEsmRecord Rec;
		Rec.Type = TEXT("CLOT");
		Rec.Data = MwTest::HexToBytes(Exp->GetStringField(TEXT("hex")));
		const FMwEsmWearable Got = MwEsmClothingOf(Rec);
		MwEquipmentTestWearable(*this, FString::Printf(TEXT("clothing %s"), *Exp->GetStringField(TEXT("id"))), Exp,
								Got);
		Items.Add(Got.Id.ToLower(), Got);
	}
	for (const TSharedPtr<FJsonValue>& Value : *ArmorValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("armor case"), Exp.Get()))
		{
			continue;
		}
		FMwEsmRecord Rec;
		Rec.Type = TEXT("ARMO");
		Rec.Data = MwTest::HexToBytes(Exp->GetStringField(TEXT("hex")));
		const FMwEsmWearable Got = MwEsmArmorOf(Rec);
		MwEquipmentTestWearable(*this, FString::Printf(TEXT("armor %s"), *Exp->GetStringField(TEXT("id"))), Exp, Got);
		Items.Add(Got.Id.ToLower(), Got);
	}

	// The BODY records of the load order, by lower-cased id.
	TArray<FMwEsmBodyPart> Bodies;
	const TArray<TSharedPtr<FJsonValue>>* BodyValues = nullptr;
	if (!TestTrue(TEXT("bodies"), Json->TryGetArrayField(TEXT("bodies"), BodyValues) && BodyValues != nullptr))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : *BodyValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("body case"), Exp.Get()))
		{
			continue;
		}
		FMwEsmRecord Rec;
		Rec.Type = TEXT("BODY");
		Rec.Data = MwTest::HexToBytes(Exp->GetStringField(TEXT("hex")));
		Bodies.Add(MwEsmBodyPartOf(Rec));
	}
	const MwEquipment::FBodies Collected = MwEquipment::CollectBodies(Bodies);

	// The NPC_ records, with the NPCO inventory of the record.
	TArray<FMwEsmNpc> Npcs;
	const TArray<TSharedPtr<FJsonValue>>* NpcValues = nullptr;
	if (!TestTrue(TEXT("npcs"), Json->TryGetArrayField(TEXT("npcs"), NpcValues) && NpcValues != nullptr))
	{
		return false;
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
		const FString Case = FString::Printf(TEXT("npc %s"), *Exp->GetStringField(TEXT("id")));
		TestEqual(Case + TEXT(" id"), Npc.Id, Exp->GetStringField(TEXT("id")));
		TestEqual(Case + TEXT(" race"), Npc.Race, Exp->GetStringField(TEXT("race")));
		TestEqual(Case + TEXT(" head"), Npc.Head, Exp->GetStringField(TEXT("head")));
		TestEqual(Case + TEXT(" hair"), Npc.Hair, Exp->GetStringField(TEXT("hair")));
		TestEqual(Case + TEXT(" female"), Npc.bFemale, Exp->GetBoolField(TEXT("female")));
		const TArray<TSharedPtr<FJsonValue>>* ExpItems = nullptr;
		if (TestTrue(Case + TEXT(" items"), Exp->TryGetArrayField(TEXT("items"), ExpItems) && ExpItems != nullptr))
		{
			TestEqual(Case + TEXT(" item count"), Npc.Items.Num(), ExpItems->Num());
			for (int32 i = 0; i < ExpItems->Num() && i < Npc.Items.Num(); ++i)
			{
				TestEqual(FString::Printf(TEXT("%s item %d"), *Case, i), Npc.Items[i], (*ExpItems)[i]->AsString());
			}
		}
		Npcs.Add(Npc);
	}

	// The cases: the inventory of a NPC_ record through autoEquip and the body those items draw.
	const TArray<TSharedPtr<FJsonValue>>* CaseValues = nullptr;
	if (!TestTrue(TEXT("cases"), Json->TryGetArrayField(TEXT("cases"), CaseValues) && CaseValues != nullptr))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : *CaseValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("case"), Exp.Get()))
		{
			continue;
		}
		const FString NpcId = Exp->GetStringField(TEXT("npc"));
		const FString Case = FString::Printf(TEXT("%s"), *NpcId);
		const FMwEsmNpc* Npc = Npcs.FindByPredicate([&NpcId](const FMwEsmNpc& Rec) { return Rec.Id == NpcId; });
		if (!TestTrue(Case + TEXT(" npc parsed"), Npc != nullptr))
		{
			continue;
		}
		TestEqual(Case + TEXT(" female"), Npc->bFemale, Exp->GetBoolField(TEXT("female")));
		TestEqual(Case + TEXT(" race"), Npc->Race, Exp->GetStringField(TEXT("race")));

		// The inventory as a ContainerStore sees it: one entry per id, in the order of the first NPCO.
		const TArray<MwEquipment::FInventoryEntry> Merged = MwEquipment::MergeInventory(Npc->Inventory);
		const TArray<TSharedPtr<FJsonValue>>* ExpInventory = nullptr;
		if (TestTrue(Case + TEXT(" inventory"), Exp->TryGetArrayField(TEXT("inventory"), ExpInventory)
										&& ExpInventory != nullptr))
		{
			TestEqual(Case + TEXT(" inventory count"), Merged.Num(), ExpInventory->Num());
			for (int32 i = 0; i < ExpInventory->Num() && i < Merged.Num(); ++i)
			{
				const TSharedPtr<FJsonObject> ExpEntry = (*ExpInventory)[i]->AsObject();
				if (!TestTrue(Case + TEXT(" inventory object"), ExpEntry.IsValid()))
				{
					continue;
				}
				const FString EntryCase = FString::Printf(TEXT("%s inventory %d"), *Case, i);
				TestEqual(EntryCase + TEXT(" id"), Merged[i].Id, ExpEntry->GetStringField(TEXT("id")));
				TestEqual(EntryCase + TEXT(" count"), Merged[i].Count,
						  static_cast<int32>(ExpEntry->GetNumberField(TEXT("count"))));
			}
		}

		const MwEquipment::FResult Result = MwEquipment::NpcEquipment(*Npc, Npc->Inventory, Items, Collected);

		const TArray<TSharedPtr<FJsonValue>>* ExpWorn = nullptr;
		if (TestTrue(Case + TEXT(" worn"), Exp->TryGetArrayField(TEXT("worn"), ExpWorn) && ExpWorn != nullptr))
		{
			MwEquipmentTestWorn(*this, Case, ExpWorn, Result.Equipped);
		}

		const TArray<TSharedPtr<FJsonValue>>* ExpParts = nullptr;
		if (!TestTrue(Case + TEXT(" parts"), Exp->TryGetArrayField(TEXT("parts"), ExpParts) && ExpParts != nullptr))
		{
			continue;
		}
		TestEqual(Case + TEXT(" part count"), Result.Body.Parts.Num(), ExpParts->Num());
		int32 ExpReserved = 0;
		for (int32 i = 0; i < ExpParts->Num() && i < Result.Body.Parts.Num(); ++i)
		{
			const TSharedPtr<FJsonObject> ExpPart = (*ExpParts)[i]->AsObject();
			if (!TestTrue(Case + TEXT(" part object"), ExpPart.IsValid()))
			{
				continue;
			}
			const MwEquipment::FPart& Part = Result.Body.Parts[i];
			const FString PartCase = FString::Printf(TEXT("%s part %d"), *Case, i);
			TestEqual(PartCase + TEXT(" type"), Part.Type, ExpPart->GetStringField(TEXT("type")));
			// The bone and the filter of the part come from the part reference type (Data/MwBodies.h PartTypes).
			if (TestTrue(PartCase + TEXT(" index"), MwBodies::PartTypes().IsValidIndex(Part.Index)))
			{
				TestEqual(PartCase + TEXT(" type"), Part.Type, FString(MwBodies::PartTypes()[Part.Index].Type));
				TestEqual(PartCase + TEXT(" bone"), Part.Bone, FString(MwBodies::PartTypes()[Part.Index].Bone));
				TestEqual(PartCase + TEXT(" filter"), Part.Filter, FString(MwBodies::PartTypes()[Part.Index].Filter));
			}
			TestEqual(PartCase + TEXT(" priority"), Part.Priority,
					  static_cast<int32>(ExpPart->GetNumberField(TEXT("priority"))));
			TestEqual(PartCase + TEXT(" source"), Part.Source, ExpPart->GetStringField(TEXT("source")));
			TestEqual(PartCase + TEXT(" item"), Part.Item, ExpPart->GetStringField(TEXT("item")));
			TestEqual(PartCase + TEXT(" body"), Part.Body, ExpPart->GetStringField(TEXT("body")));
			TestEqual(PartCase + TEXT(" model"), Part.Model, ExpPart->GetStringField(TEXT("model")));
			TestEqual(PartCase + TEXT(" reserved"), Part.bReserved, ExpPart->GetBoolField(TEXT("reserved")));
			TestEqual(PartCase + TEXT(" enchanted"), Part.bEnchanted, ExpPart->GetBoolField(TEXT("enchanted")));
			// The group of a part: the slot that drew it, or GroupNone for the head, the hair and the skin.
			const TSharedPtr<FJsonValue> ExpGroup = ExpPart->TryGetField(TEXT("group"));
			if (ExpGroup.IsValid() && ExpGroup->Type == EJson::String)
			{
				TestEqual(PartCase + TEXT(" group"), Part.Group, ExpGroup->AsString());
			}
			else
			{
				TestTrue(PartCase + TEXT(" no group"), Part.Group.IsEmpty());
			}
			if (ExpPart->GetBoolField(TEXT("reserved")))
			{
				++ExpReserved;
			}
		}
		TestEqual(Case + TEXT(" reserved count"), Result.Body.Reserved.Num(), ExpReserved);

		const TArray<TSharedPtr<FJsonValue>>* ExpMissing = nullptr;
		if (TestTrue(Case + TEXT(" missing"), Exp->TryGetArrayField(TEXT("missing"), ExpMissing)
										&& ExpMissing != nullptr))
		{
			TestEqual(Case + TEXT(" missing count"), Result.Body.Missing.Num(), ExpMissing->Num());
			for (int32 i = 0; i < ExpMissing->Num() && i < Result.Body.Missing.Num(); ++i)
			{
				const TSharedPtr<FJsonObject> ExpMiss = (*ExpMissing)[i]->AsObject();
				if (!TestTrue(Case + TEXT(" missing object"), ExpMiss.IsValid()))
				{
					continue;
				}
				const FString MissCase = FString::Printf(TEXT("%s missing %d"), *Case, i);
				TestEqual(MissCase + TEXT(" item"), Result.Body.Missing[i].Item, ExpMiss->GetStringField(TEXT("item")));
				TestEqual(MissCase + TEXT(" part"), Result.Body.Missing[i].Part, ExpMiss->GetStringField(TEXT("part")));
				TestEqual(MissCase + TEXT(" body"), Result.Body.Missing[i].Body, ExpMiss->GetStringField(TEXT("body")));
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* ExpWarnings = nullptr;
		if (TestTrue(Case + TEXT(" warnings"), Exp->TryGetArrayField(TEXT("warnings"), ExpWarnings)
										&& ExpWarnings != nullptr))
		{
			TestEqual(Case + TEXT(" warning count"), Result.Body.Warnings.Num(), ExpWarnings->Num());
			for (int32 i = 0; i < ExpWarnings->Num() && i < Result.Body.Warnings.Num(); ++i)
			{
				TestEqual(FString::Printf(TEXT("%s warning %d"), *Case, i), Result.Body.Warnings[i],
						  (*ExpWarnings)[i]->AsString());
			}
		}
	}

	// The hook of canBeEquipped: an NPC with no skill for armour still wears its shirt.
	for (const FMwEsmNpc& Npc : Npcs)
	{
		if (Npc.Id != TEXT("armour_elf"))
		{
			continue;
		}
		const TMap<FString, MwEquipment::FWornItem> Worn = MwEquipment::AutoEquip(
			Npc.Inventory, Items, 0.0, [](const FMwEsmWearable& Item) { return !Item.bArmor; });
		TestFalse(TEXT("no cuirass without the skill"), Worn.Contains(FString(MwEquipment::SlotCuirass)));
		TestFalse(TEXT("no shield without the skill"), Worn.Contains(FString(MwEquipment::SlotCarriedLeft)));
		TestTrue(TEXT("the shirt stays"), Worn.Contains(FString(MwEquipment::SlotShirt)));
		const TMap<FString, MwEquipment::FWornItem> All = MwEquipment::AutoEquip(Npc.Inventory, Items);
		TestTrue(TEXT("the cuirass with every skill"), All.Contains(FString(MwEquipment::SlotCuirass)));
		if (const MwEquipment::FWornItem* Cuirass = All.Find(FString(MwEquipment::SlotCuirass)))
		{
			// Of the three cuirasses of the inventory the one with the best rating wins the slot.
			TestEqual(TEXT("the best cuirass"), Cuirass->Id, FString(TEXT("chitin_cuirass")));
		}
	}

	return true;
}
