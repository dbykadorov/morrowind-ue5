#include "Data/MwEquipment.h"
#include "Algo/Sort.h"
#include "Data/MwBodies.h"
#include "Data/MwSceneRules.h"

namespace MwEquipment
{
	namespace
	{
		// Every model of a record is relative to the Meshes folder of Data Files.
		const TCHAR* const MwEquipmentModelPrefix = TEXT("meshes/");

		// The model of a BODY or LIGH record as a mesh path: lower case, forward slashes and under meshes/.
		FString MwEquipmentModelPath(const FString& Model)
		{
			return FString(MwEquipmentModelPrefix) + MwModelKey(Model);
		}

		// The slots of a type no table names: none.
		const TArray<FString>& MwEquipmentNoSlots()
		{
			static const TArray<FString> Empty;
			return Empty;
		}

		// The part of the body a part reference type names, by the order of MwBodies::PartTypes().
		const int32 MwEquipmentPartHead = 0;
		const int32 MwEquipmentPartHair = 1;
		const int32 MwEquipmentPartNeck = 2;

		// One part as updateParts has drawn it: what to show there, or nothing at all when it is reserved.
		struct FMwDrawnPart
		{
			bool bSet = false;
			bool bReserved = false;
			FString Source;
			FString Item;
			FString Body;
			FString Model;
			bool bEnchanted = false;
		};

		void MwEquipmentClearPart(TArray<int32>& Priorities, TArray<FString>& Groups, TArray<FMwDrawnPart>& Drawn,
								  int32 Index)
		{
			Priorities[Index] = 0;
			Groups[Index].Empty();
			Drawn[Index] = FMwDrawnPart();
		}

		// The part is kept for the item that hides it: no model, and no skin under it either.
		void MwEquipmentReservePart(TArray<int32>& Priorities, TArray<FString>& Groups, TArray<FMwDrawnPart>& Drawn,
									int32 Index, const FString& Group, int32 Priority, const FString& ItemId,
									const FString& Source)
		{
			if (Priority <= Priorities[Index])
			{
				return;
			}
			MwEquipmentClearPart(Priorities, Groups, Drawn, Index);
			Priorities[Index] = Priority;
			Groups[Index] = Group;
			Drawn[Index].bSet = true;
			Drawn[Index].bReserved = true;
			Drawn[Index].Source = Source;
			Drawn[Index].Item = ItemId;
		}

		// The part is drawn with the model of a BODY record; false when the priority does not win.
		bool MwEquipmentAddPart(TArray<int32>& Priorities, TArray<FString>& Groups, TArray<FMwDrawnPart>& Drawn,
								int32 Index, const FString& Group, int32 Priority, const FMwDrawnPart& Part)
		{
			if (Priority <= Priorities[Index])
			{
				return false;
			}
			MwEquipmentClearPart(Priorities, Groups, Drawn, Index);
			Priorities[Index] = Priority;
			Groups[Index] = Group;
			Drawn[Index] = Part;
			Drawn[Index].bSet = true;
			return true;
		}

		// The parts of one worn item: updateParts removes the parts of the item it replaces before drawing these.
		void MwEquipmentRemoveGroup(TArray<int32>& Priorities, TArray<FString>& Groups, TArray<FMwDrawnPart>& Drawn,
									const FString& Group)
		{
			for (int32 Index = 0; Index < Groups.Num(); ++Index)
			{
				if (Groups[Index] == Group)
				{
					MwEquipmentClearPart(Priorities, Groups, Drawn, Index);
				}
			}
		}

		// The BODY record a part reference of a worn item asks for, as addPartGroup of npcanimation.cpp finds it:
		// a female NPC takes the female id when the reference has one, and the male id when that record is
		// missing; a male NPC only ever looks at the male id. OutLastTried is the last id it looked for.
		const FMwEsmBodyPart* MwEquipmentPartBody(const FMwEsmPartRef& Ref, bool bFemale, const FBodies& Bodies,
												  FString& OutLastTried)
		{
			OutLastTried.Empty();
			const FMwEsmBodyPart* Body = nullptr;
			if (bFemale && !Ref.Female.IsEmpty())
			{
				OutLastTried = Ref.Female;
				Body = Bodies.Find(Ref.Female);
			}
			if (Body == nullptr && !Ref.Male.IsEmpty())
			{
				OutLastTried = Ref.Male;
				Body = Bodies.Find(Ref.Male);
			}
			return Body;
		}

		bool MwEquipmentKeepsSlot(const FString& Slot, const FMwEsmWearable& Old, const FMwEsmWearable& Test, const TMap<FString, FWornItem>& Slots)
		{
			const bool OldArmor = Old.bArmor;
			const bool TestArmor = Test.bArmor;

			if (TestArmor)
			{
				if (!OldArmor)
				{
					return false;
				}
				if (Old.Type != Test.Type)
				{
					return Old.Type < Test.Type;
				}
				return ArmorRating(Old) >= ArmorRating(Test);
			}

			if (OldArmor)
			{
				return true;
			}

			if (Slot == FString(SlotLeftRing))
			{
				const FWornItem* Right = Slots.Find(FString(SlotRightRing));
				if (!Right || !Right->Item)
				{
					return true;
				}
				if (ItemValue(Old) >= ItemValue(*Right->Item))
				{
					return true;
				}
			}

			return ItemValue(Old) >= ItemValue(Test);
		}
	}

	const TArray<FString>& ClothingSlots(int32 Type)
	{
		// The table of mwclass/clothing.cpp: the slot of a CTDT type, in the order autoEquip tries them.
		static const TArray<TArray<FString>> Table = {
			{FString(SlotPants)},
			{FString(SlotBoots)},
			{FString(SlotShirt)},
			{FString(SlotBelt)},
			{FString(SlotRobe)},
			{FString(SlotRightGauntlet)},
			{FString(SlotLeftGauntlet)},
			{FString(SlotSkirt)},
			{FString(SlotLeftRing), FString(SlotRightRing)},
			{FString(SlotAmulet)},
		};
		return (Type >= 0 && Type < Table.Num()) ? Table[Type] : MwEquipmentNoSlots();
	}

	const TArray<FString>& ArmorSlots(int32 Type)
	{
		// The table of mwclass/armor.cpp: the slot of an AODT type. A bracer (9) and a gauntlet (6) want the
		// wrist of the same hand, and a shield (8) the bone of the left hand.
		static const TArray<TArray<FString>> Table = {
			{FString(SlotHelmet)},
			{FString(SlotCuirass)},
			{FString(SlotLeftPauldron)},
			{FString(SlotRightPauldron)},
			{FString(SlotGreaves)},
			{FString(SlotBoots)},
			{FString(SlotLeftGauntlet)},
			{FString(SlotRightGauntlet)},
			{FString(SlotCarriedLeft)},
			{FString(SlotLeftGauntlet)},
			{FString(SlotRightGauntlet)},
		};
		return (Type >= 0 && Type < Table.Num()) ? Table[Type] : MwEquipmentNoSlots();
	}

	const TArray<FString>& ItemSlots(const FMwEsmWearable& Item)
	{
		return Item.bArmor ? ArmorSlots(Item.Type) : ClothingSlots(Item.Type);
	}

	const TArray<FString>& SlotOrder()
	{
		static const TArray<FString> Order = {
			FString(SlotRobe),      FString(SlotSkirt),       FString(SlotHelmet),   FString(SlotCuirass),
			FString(SlotGreaves),   FString(SlotLeftPauldron), FString(SlotRightPauldron), FString(SlotBoots),
			FString(SlotLeftGauntlet), FString(SlotRightGauntlet), FString(SlotShirt), FString(SlotPants),
			FString(SlotCarriedLeft), FString(SlotCarriedRight),
		};
		return Order;
	}

	int32 SlotPriorityBase(const FString& Slot)
	{
		// The slotlist of npcanimation.cpp: a robe and a skirt hide what is under them, everything else starts
		// at 0.
		static const TMap<FString, int32> Base = {
			{FString(SlotRobe), 11}, {FString(SlotSkirt), 3},
		};
		const int32* Found = Base.Find(Slot);
		return Found != nullptr ? *Found : 0;
	}

	const TArray<FString>& RobeReserved()
	{
		static const TArray<FString> Parts = {
			TEXT("Groin"), TEXT("Skirt"), TEXT("RLeg"), TEXT("LLeg"), TEXT("RUpperarm"), TEXT("LUpperarm"),
			TEXT("RKnee"), TEXT("LKnee"), TEXT("RForearm"), TEXT("LForearm"), TEXT("Cuirass"),
		};
		return Parts;
	}

	const TArray<FString>& SkirtReserved()
	{
		static const TArray<FString> Parts = {TEXT("Groin"), TEXT("RLeg"), TEXT("LLeg")};
		return Parts;
	}

	int32 PartTypeIndex(const FString& Type)
	{
		const TArray<MwBodies::FPartType>& Types = MwBodies::PartTypes();
		for (int32 Index = 0; Index < Types.Num(); ++Index)
		{
			if (Type == Types[Index].Type)
			{
				return Index;
			}
		}
		return INDEX_NONE;
	}

	double ArmorRating(const FMwEsmWearable& Item)
	{
		return Item.Armor.IsSet() ? static_cast<double>(Item.Armor.GetValue()) : 0.0;
	}

	double ItemValue(const FMwEsmWearable& Item)
	{
		return Item.Value;
	}

	TArray<FInventoryEntry> MergeInventory(TConstArrayView<FMwEsmNpcItem> Inventory)
	{
		TArray<FInventoryEntry> Merged;
		TMap<FString, int32> ById;
		for (const FMwEsmNpcItem& Entry : Inventory)
		{
			if (Entry.Id.IsEmpty())
			{
				continue;
			}
			const FString Key = Entry.Id.ToLower();
			if (const int32* Existing = ById.Find(Key))
			{
				Merged[*Existing].Count += Entry.Count;
				continue;
			}
			FInventoryEntry MergedEntry;
			MergedEntry.Id = Entry.Id;
			MergedEntry.Count = Entry.Count;
			ById.Add(Key, Merged.Num());
			Merged.Add(MoveTemp(MergedEntry));
		}
		return Merged;
	}

	const FMwEsmBodyPart* FBodies::Find(const FString& Id) const
	{
		const int32* Index = IndexById.Find(Id.ToLower());
		if (Index == nullptr || !List.IsValidIndex(*Index))
		{
			return nullptr;
		}
		return &List[*Index];
	}

	FBodies CollectBodies(TConstArrayView<FMwEsmBodyPart> Bodies)
	{
		FBodies Out;
		Out.List = Bodies;
		for (int32 Index = 0; Index < Bodies.Num(); ++Index)
		{
			if (!Bodies[Index].Id.IsEmpty())
			{
				Out.IndexById.Add(Bodies[Index].Id.ToLower(), Index);
			}
		}
		return Out;
	}

	TMap<FString, FWornItem> AutoEquip(TConstArrayView<FMwEsmNpcItem> Inventory,
			const TMap<FString, FMwEsmWearable>& Items, double UnarmoredRating, FCanEquip CanBeEquipped)
	{
		TMap<FString, FWornItem> Slots;
		for (const FInventoryEntry& Entry : MergeInventory(Inventory))
		{
			const FMwEsmWearable* Item = Items.Find(Entry.Id.ToLower());
			if (!Item)
			{
				continue;
			}
			if (Item->Record != TEXT("CLOT") && Item->Record != TEXT("ARMO"))
			{
				continue;
			}
			if (!CanBeEquipped(*Item))
			{
				continue;
			}
			if (Item->bArmor && ArmorRating(*Item) <= FMath::Max(UnarmoredRating, 0.0))
			{
				continue;
			}
			const TArray<FString>& SlotNames = ItemSlots(*Item);
			for (const FString& Slot : SlotNames)
			{
				const FWornItem* Current = Slots.Find(Slot);
				if (Current && Current->Item && MwEquipmentKeepsSlot(Slot, *Current->Item, *Item, Slots))
				{
					continue;
				}
				FWornItem Worn;
				Worn.Id = Entry.Id;
				Worn.Count = Entry.Count;
				Worn.Item = Item;
				Slots.Add(Slot, Worn);
				break;
			}
		}
		return Slots;
	}

	TMap<FString, FWornItem> AutoEquip(TConstArrayView<FMwEsmNpcItem> Inventory,
									   const TMap<FString, FMwEsmWearable>& Items)
	{
		return AutoEquip(Inventory, Items, 0.0, [](const FMwEsmWearable&) { return true; });
	}

	FBodyResult UpdateParts(const FMwEsmNpc& Npc, const TMap<FString, FWornItem>& Equipped, const FBodies& Bodies,
							const TMap<FString, FString>* RaceParts, const FCarriedLight* CarriedLight)
	{
		// updateParts of npcanimation.cpp for the third person view.
		const TArray<MwBodies::FPartType>& Types = MwBodies::PartTypes();
		const int32 Count = Types.Num();
		TArray<int32> Priorities;
		TArray<FString> Groups;
		TArray<FMwDrawnPart> Drawn;
		// SetNum, not SetNumUninitialized: the groups and the drawn parts hold strings, which have to be built
		// before the first part is cleared into them.
		Priorities.SetNum(Count);
		Groups.SetNum(Count);
		Drawn.SetNum(Count);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			MwEquipmentClearPart(Priorities, Groups, Drawn, Index);
		}

		FBodyResult Result;
		const bool bFemale = Npc.bFemale;
		const int32 Shield = PartTypeIndex(TEXT("Shield"));

		for (const FString& Slot : SlotOrder())
		{
			const FWornItem* Worn = Equipped.Find(Slot);
			MwEquipmentRemoveGroup(Priorities, Groups, Drawn, Slot);
			if (Worn == nullptr || Worn->Item == nullptr)
			{
				continue;
			}
			const FMwEsmWearable& Item = *Worn->Item;
			if (Slot == SlotHelmet)
			{
				// A helmet takes the hair off: updateParts removes that part before the parts of the helmet.
				MwEquipmentClearPart(Priorities, Groups, Drawn, MwEquipmentPartHair);
			}
			const int32 Priority = ((SlotPriorityBase(Slot) + 1) << 1) + (Item.bArmor ? 1 : 0);
			const bool bEnchanted = !Item.Enchant.IsEmpty();
			for (const FMwEsmPartRef& Ref : Item.Parts)
			{
				if (!Types.IsValidIndex(Ref.Part))
				{
					continue;
				}
				FString LastTried;
				const FMwEsmBodyPart* Body = MwEquipmentPartBody(Ref, bFemale, Bodies, LastTried);
				if (Body != nullptr)
				{
					FMwDrawnPart Part;
					Part.bReserved = false;
					Part.Source = TEXT("item");
					Part.Item = Item.Id;
					Part.Body = Body->Id;
					Part.Model = MwEquipmentModelPath(Body->Model);
					Part.bEnchanted = bEnchanted;
					MwEquipmentAddPart(Priorities, Groups, Drawn, Ref.Part, Slot, Priority, Part);
				}
				else
				{
					if (!LastTried.IsEmpty())
					{
						Result.Warnings.Add(FString::Printf(TEXT("no body part %s for %s"), *LastTried, *Item.Id));
						FMissingPart Missing;
						Missing.Item = Item.Id;
						Missing.Part = Types[Ref.Part].Type;
						Missing.Body = LastTried;
						Result.Missing.Add(MoveTemp(Missing));
					}
					// A part reference of a worn item with no BODY record behind it still reserves its part.
					MwEquipmentReservePart(Priorities, Groups, Drawn, Ref.Part, Slot, Priority, Item.Id, Item.Id);
				}
			}
			if (Slot == SlotRobe || Slot == SlotSkirt)
			{
				const TArray<FString>& Reserved = Slot == SlotRobe ? RobeReserved() : SkirtReserved();
				for (const FString& Name : Reserved)
				{
					const int32 Index = PartTypeIndex(Name);
					if (Index != INDEX_NONE)
					{
						MwEquipmentReservePart(Priorities, Groups, Drawn, Index, Slot, Priority, FString(),
											  FString::Printf(TEXT("reserve %s"), *Item.Id));
					}
				}
			}
		}

		const FString Head = Npc.Head.TrimStartAndEnd();
		if (Priorities[MwEquipmentPartHead] < BasePriority && !Head.IsEmpty())
		{
			const FMwEsmBodyPart* Body = Bodies.Find(Head);
			if (Body == nullptr)
			{
				Result.Warnings.Add(FString::Printf(TEXT("no body part %s for the head of %s"), *Head, *Npc.Id));
			}
			else
			{
				FMwDrawnPart Part;
				Part.Source = TEXT("head");
				Part.Body = Body->Id;
				Part.Model = MwEquipmentModelPath(Body->Model);
				MwEquipmentAddPart(Priorities, Groups, Drawn, MwEquipmentPartHead, FString(), BasePriority, Part);
			}
		}
		const FString Hair = Npc.Hair.TrimStartAndEnd();
		if (Priorities[MwEquipmentPartHair] < BasePriority && Priorities[MwEquipmentPartHead] <= BasePriority
			&& !Hair.IsEmpty())
		{
			const FMwEsmBodyPart* Body = Bodies.Find(Hair);
			if (Body == nullptr)
			{
				Result.Warnings.Add(FString::Printf(TEXT("no body part %s for the hair of %s"), *Hair, *Npc.Id));
			}
			else
			{
				FMwDrawnPart Part;
				Part.Source = TEXT("hair");
				Part.Body = Body->Id;
				Part.Model = MwEquipmentModelPath(Body->Model);
				MwEquipmentAddPart(Priorities, Groups, Drawn, MwEquipmentPartHair, FString(), BasePriority, Part);
			}
		}

		if (Shield != INDEX_NONE && Priorities[Shield] < BasePriority && CarriedLight != nullptr)
		{
			FMwDrawnPart Part;
			Part.Source = TEXT("light");
			Part.Item = CarriedLight->Id;
			Part.Model = MwEquipmentModelPath(CarriedLight->Model);
			MwEquipmentAddPart(Priorities, Groups, Drawn, Shield, FString(SlotCarriedLeft), BasePriority, Part);
		}

		// The skin of the race (Data/MwBodies.h ChooseParts) wherever the priority is still 0.
		TMap<FString, FString> Chosen;
		if (RaceParts == nullptr)
		{
			Chosen = MwBodies::ChooseParts(Bodies.List, Npc.Race, bFemale);
			RaceParts = &Chosen;
		}
		for (int32 Index = MwEquipmentPartNeck; Index < Count; ++Index)
		{
			if (Priorities[Index] >= BasePriority)
			{
				continue;
			}
			const FString* SkinId = RaceParts->Find(Types[Index].Type);
			const FMwEsmBodyPart* Body = SkinId != nullptr ? Bodies.Find(*SkinId) : nullptr;
			if (Body == nullptr)
			{
				continue;
			}
			FMwDrawnPart Part;
			Part.Source = TEXT("skin");
			Part.Body = Body->Id;
			Part.Model = MwEquipmentModelPath(Body->Model);
			MwEquipmentAddPart(Priorities, Groups, Drawn, Index, FString(), BasePriority, Part);
		}

		for (int32 Index = 0; Index < Count; ++Index)
		{
			const FMwDrawnPart& Shown = Drawn[Index];
			if (!Shown.bSet)
			{
				continue;
			}
			FPart Part;
			Part.Index = Index;
			Part.Type = Types[Index].Type;
			Part.Bone = Types[Index].Bone;
			Part.Filter = Types[Index].Filter;
			Part.Priority = Priorities[Index];
			Part.Group = Groups[Index];
			Part.Source = Shown.Source;
			Part.Item = Shown.Item;
			Part.Body = Shown.Body;
			Part.Model = Shown.Model;
			Part.bReserved = Shown.bReserved;
			Part.bEnchanted = Shown.bEnchanted;
			if (Part.bReserved)
			{
				Result.Reserved.Add(Part.Type);
			}
			Result.Parts.Add(MoveTemp(Part));
		}
		return Result;
	}

	FResult NpcEquipment(const FMwEsmNpc& Npc, TConstArrayView<FMwEsmNpcItem> Inventory,
						 const TMap<FString, FMwEsmWearable>& Items, const FBodies& Bodies)
	{
		FResult Result;
		const TMap<FString, FWornItem> Worn = AutoEquip(Inventory, Items);
		Result.Body = UpdateParts(Npc, Worn, Bodies);
		for (const TPair<FString, FWornItem>& Pair : Worn)
		{
			if (Pair.Value.Item == nullptr)
			{
				continue;
			}
			FWornEntry Entry;
			Entry.Slot = Pair.Key;
			Entry.Id = Pair.Value.Id;
			Entry.Count = Pair.Value.Count;
			Entry.Kind = Pair.Value.Item->bArmor ? TEXT("armor") : TEXT("clothing");
			Entry.Type = Pair.Value.Item->TypeName;
			Entry.Value = Pair.Value.Item->Value;
			Entry.Armor = Pair.Value.Item->Armor;
			Entry.bEnchanted = !Pair.Value.Item->Enchant.IsEmpty();
			Result.Equipped.Add(MoveTemp(Entry));
		}
		Algo::Sort(Result.Equipped, [](const FWornEntry& A, const FWornEntry& B) { return A.Slot < B.Slot; });
		return Result;
	}

	FDress DressNpc(const FMwEsmNpc& Npc, const FMwContent& Content, TConstArrayView<FMwEsmBodyPart> Bodies,
					uint64 Seed, int32 Level)
	{
		FDress Dress;
		// The inventory of the record with its leveled lines rolled (Data/MwLeveled.h): a NPCO line that names a
		// LEVI record stands for the item that list draws for this reference, and the generator is seeded from the
		// cell and the reference number, so the same person carries the same things every time the cell loads.
		TArray<MwLeveled::FInventoryEntry> Lines;
		Lines.Reserve(Npc.Inventory.Num());
		for (const FMwEsmNpcItem& Item : Npc.Inventory)
		{
			MwLeveled::FInventoryEntry Line;
			Line.Id = Item.Id;
			Line.Count = Item.Count;
			Lines.Add(MoveTemp(Line));
		}
		MwLeveled::FItemStore Store;
		Store.Content = &Content;
		MwLeveled::FRng Rng(Seed);
		TArray<FMwEsmNpcItem> Inventory;
		Inventory.Reserve(Lines.Num());
		for (const MwLeveled::FInventoryEntry& Line : MwLeveled::ExpandInventory(Lines, Store, Level, Rng))
		{
			FMwEsmNpcItem Item;
			Item.Count = Line.Count;
			Item.Id = Line.Id;
			Inventory.Add(MoveTemp(Item));
		}
		// What the NPC puts on by itself, and the body those items draw with the skin of the race under them.
		const TMap<FString, FWornItem> Worn = AutoEquip(Inventory, Content.Wearables);
		const FBodyResult Body = UpdateParts(Npc, Worn, CollectBodies(Bodies));
		Dress.Warnings = Body.Warnings;
		Dress.Missing = Body.Missing.Num();
		for (const FPart& Drawn : Body.Parts)
		{
			if (Drawn.bReserved)
			{
				// A part a robe or a skirt reserves: nothing is drawn there, and the skin of the race does not
				// show through either.
				Dress.Hidden.Add(Drawn.Type);
				continue;
			}
			if (Drawn.Model.IsEmpty() || Drawn.Type == PartShield || Drawn.Type == PartWeapon)
			{
				continue;
			}
			MwBodies::FPart Part;
			Part.Type = Drawn.Type;
			Part.Body = Drawn.Body;
			Part.Model = Drawn.Model;
			Part.Bone = Drawn.Bone;
			Part.Filter = Drawn.Filter;
			Dress.Parts.Add(MoveTemp(Part));
		}
		// The worn items in the order updateParts walks the slots, so the log reads the way the body is drawn.
		TArray<TPair<int32, FString>> Rows;
		for (const TPair<FString, FWornItem>& Pair : Worn)
		{
			Rows.Add({SlotOrder().IndexOfByKey(Pair.Key),
				FString::Printf(TEXT("%s=%s"), *Pair.Key, *Pair.Value.Id)});
		}
		Algo::Sort(Rows, [](const TPair<int32, FString>& A, const TPair<int32, FString>& B)
		{
			return A.Key != B.Key ? A.Key < B.Key : A.Value < B.Value;
		});
		for (const TPair<int32, FString>& Row : Rows)
		{
			Dress.Worn.Add(Row.Value);
		}
		return Dress;
	}
}
