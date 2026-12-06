#pragma once

#include "CoreMinimal.h"
#include "Data/MwBodies.h"
#include "Data/MwContent.h"
#include "Data/MwEsmParse.h"
#include "Data/MwLeveled.h"

// What an NPC puts on by itself, and which body parts the things it wears draw: the two rules of OpenMW 0.48
// that turn the inventory of a NPC_ record into a body (tools/tes3tool/equipment.py).
//
// 1. autoEquipArmor of apps/openmw/mwworld/inventorystore.cpp (AutoEquip below) chooses what the NPC wears: an
//    item goes to the slot of its type, and a filled slot keeps its item under the rules of that file.
// 2. updateParts of apps/openmw/mwrender/npcanimation.cpp (UpdateParts below) draws the body: every worn item
//    replaces the part references its CLOT or ARMO record names, at a priority that depends on the slot it is
//    worn in and on the item being clothing or armour; what is left at priority 0 takes the skin of the race
//    (Data/MwBodies.h ChooseParts).
namespace MwEquipment
{
	// The slots of MWWorld::InventoryStore an item of a type goes to (mwclass/clothing.cpp and mwclass/armor.cpp,
	// which are not in vendor/OpenMW-src; the names are the ones npcanimation.cpp and inventorystore.cpp use).
	constexpr const TCHAR* SlotHelmet = TEXT("Helmet");
	constexpr const TCHAR* SlotCuirass = TEXT("Cuirass");
	constexpr const TCHAR* SlotLeftPauldron = TEXT("LeftPauldron");
	constexpr const TCHAR* SlotRightPauldron = TEXT("RightPauldron");
	constexpr const TCHAR* SlotGreaves = TEXT("Greaves");
	constexpr const TCHAR* SlotBoots = TEXT("Boots");
	constexpr const TCHAR* SlotLeftGauntlet = TEXT("LeftGauntlet");
	constexpr const TCHAR* SlotRightGauntlet = TEXT("RightGauntlet");
	constexpr const TCHAR* SlotCarriedLeft = TEXT("CarriedLeft");
	constexpr const TCHAR* SlotCarriedRight = TEXT("CarriedRight");
	constexpr const TCHAR* SlotPants = TEXT("Pants");
	constexpr const TCHAR* SlotRobe = TEXT("Robe");
	constexpr const TCHAR* SlotShirt = TEXT("Shirt");
	constexpr const TCHAR* SlotBelt = TEXT("Belt");
	constexpr const TCHAR* SlotSkirt = TEXT("Skirt");
	constexpr const TCHAR* SlotLeftRing = TEXT("LeftRing");
	constexpr const TCHAR* SlotRightRing = TEXT("RightRing");
	constexpr const TCHAR* SlotAmulet = TEXT("Amulet");

	// The slots an item of a CTDT/AODT type goes to, in the order autoEquip tries them; empty for a type number
	// out of range (the tables of mwclass/clothing.cpp and mwclass/armor.cpp).
	const TArray<FString>& ClothingSlots(int32 Type);
	const TArray<FString>& ArmorSlots(int32 Type);
	// The slots of a worn item, whichever record it comes from.
	const TArray<FString>& ItemSlots(const FMwEsmWearable& Item);

	// The slots updateParts walks, in the order of npcanimation.cpp (a robe is drawn before the shirt that hides
	// under it), and the base priority of each. A slot that is not in the table has a base priority of 0.
	const TArray<FString>& SlotOrder();
	int32 SlotPriorityBase(const FString& Slot);

	// The parts a robe and a skirt reserve for themselves (updateParts, after the parts of the item itself).
	const TArray<FString>& RobeReserved();
	const TArray<FString>& SkirtReserved();

	// The priority of the head, the hair, the skin and the light in the shield bone: everything updateParts adds
	// itself, and everything the race skin fills, sits at 1.
	constexpr int32 BasePriority = 1;
	// No slot: the group of a part the NPC wears by itself (its head, its hair, its skin).
	constexpr int32 GroupNone = -1;

	// The index of a part reference type in MwBodies::PartTypes(), or INDEX_NONE.
	int32 PartTypeIndex(const FString& Type);

	// The armor rating autoEquip compares: the base rating of the record, 0 for a CLOT record. OpenMW calls
	// getEffectiveArmorRating, which scales the rating by the armor skill and the carried weight of the NPC; we
	// read no skill and no attribute, so the base rating stands in for it.
	double ArmorRating(const FMwEsmWearable& Item);
	// The value autoEquip compares two pieces of clothing by (getClass().getValue).
	double ItemValue(const FMwEsmWearable& Item);

	// An inventory entry as OpenMW sees it: one entry per item id, in the order of the first NPCO. A
	// ContainerStore stacks the items of the same id, so the three NPCO lines of the same shirt are one entry
	// of three, and autoEquip walks the entries once.
	struct FInventoryEntry
	{
		FString Id;
		int32 Count = 0;
	};
	TArray<FInventoryEntry> MergeInventory(TConstArrayView<FMwEsmNpcItem> Inventory);

	// A worn item: the id of its record, how many the NPC carries, and the record itself.
	struct FWornItem
	{
		FString Id;
		int32 Count = 0;
		// Never null in a slot of AutoEquip.
		const FMwEsmWearable* Item = nullptr;
	};

	// The BODY records of the load order: the list for the skin of the race and a lookup by lower-cased id.
	// The view does not own the records: the caller keeps them alive.
	struct FBodies
	{
		TConstArrayView<FMwEsmBodyPart> List;
		TMap<FString, int32> IndexById;

		// The record of that id, case insensitively; null without it.
		const FMwEsmBodyPart* Find(const FString& Id) const;
	};
	FBodies CollectBodies(TConstArrayView<FMwEsmBodyPart> Bodies);

	// Whether the NPC may wear the item at all: canBeEquipped of inventorystore.cpp, which for armour asks for a
	// non-zero skill in it. Nothing here reads the skills, so the hook of the caller is the only way in.
	using FCanEquip = TFunctionRef<bool(const FMwEsmWearable&)>;

	// What an NPC of this inventory wears: slot -> worn item (autoEquipArmor of inventorystore.cpp over the CLOT
	// and ARMO entries, in the order of the NPCO subrecords). What is left out, because it needs the skills, the
	// attributes or the AI of the NPC, is written out at the rule of AutoEquip in the .cpp.
	TMap<FString, FWornItem> AutoEquip(TConstArrayView<FMwEsmNpcItem> Inventory,
									   const TMap<FString, FMwEsmWearable>& Items,
									   double UnarmoredRating, FCanEquip CanBeEquipped);
	// The same with every item wearable and an unarmored rating of 0, so every armour of rating > 0 is worn.
	TMap<FString, FWornItem> AutoEquip(TConstArrayView<FMwEsmNpcItem> Inventory,
									   const TMap<FString, FMwEsmWearable>& Items);

	// One part of the body an NPC draws. A part of a worn item whose BODY record is missing, and a part a robe or
	// a skirt reserves, is hidden: nothing is drawn there, and no skin shows either.
	struct FPart
	{
		// The index in MwBodies::PartTypes().
		int32 Index = 0;
		FString Type;
		FString Bone;
		FString Filter;
		int32 Priority = 0;
		// The slot that drew it, empty for the head, the hair and the skin of the race (GroupNone).
		FString Group;
		// "item", "head", "hair", "skin", "light", "reserve <id>", or the id of the item of a part reference
		// that names no BODY record.
		FString Source;
		// The id of the worn item, empty for the head, the hair, the skin and the reserved parts of a robe.
		FString Item;
		// The id of the BODY record, empty when the part is reserved.
		FString Body;
		// Its model, lower case and under meshes/; empty when the part is reserved.
		FString Model;
		bool bReserved = false;
		bool bEnchanted = false;
	};

	// A part reference of a worn item whose BODY record the files do not have.
	struct FMissingPart
	{
		FString Item;
		FString Part;
		FString Body;
	};

	// The light an engine has put in the shield bone, which autoEquip never does.
	struct FCarriedLight
	{
		FString Id;
		FString Model;
	};

	struct FBodyResult
	{
		// The parts in the order of MwBodies::PartTypes(); a part nothing draws is left out.
		TArray<FPart> Parts;
		TArray<FString> Warnings;
		TArray<FMissingPart> Missing;
		// The types of the parts that are reserved.
		TArray<FString> Reserved;
	};

	// The body of an NPC that wears `Equipped`: the parts it draws, their priority and where they came from
	// (updateParts of npcanimation.cpp for the third person view). `RaceParts` may hold the skin of the race
	// instead of the one Data/MwBodies.h ChooseParts picks.
	FBodyResult UpdateParts(const FMwEsmNpc& Npc, const TMap<FString, FWornItem>& Equipped, const FBodies& Bodies,
							const TMap<FString, FString>* RaceParts = nullptr,
							const FCarriedLight* CarriedLight = nullptr);

	// One entry of what an NPC wears, for the report: the slot, the record and the fields of the rule.
	struct FWornEntry
	{
		FString Slot;
		FString Id;
		// "clothing" or "armor".
		FString Kind;
		// The name of the CTDT/AODT type.
		FString Type;
		int32 Count = 0;
		double Value = 0.0;
		// The armor rating of the record; unset for a CLOT record.
		TOptional<int32> Armor;
		// Whether the record names an enchantment.
		bool bEnchanted = false;
	};

	struct FResult
	{
		// The worn items, sorted by slot.
		TArray<FWornEntry> Equipped;
		FBodyResult Body;
	};

	// One NPC through both rules: what it puts on by itself, and the body those items draw.
	FResult NpcEquipment(const FMwEsmNpc& Npc, TConstArrayView<FMwEsmNpcItem> Inventory,
						 const TMap<FString, FMwEsmWearable>& Items, const FBodies& Bodies);

	// ------------------------------------------------------------------ one reference dressed (World/MwNpcBuilder.h)

	// The part types nothing is drawn for: a weapon and a shield stay in the hands of the fight stage, and the
	// owner decided (question 3 of the step 19 spec) that an NPC shows neither, as an NPC of Morrowind with its
	// weapon put away shows nothing.
	constexpr const TCHAR* PartWeapon = TEXT("Weapon");
	constexpr const TCHAR* PartShield = TEXT("Shield");

	// What one NPC_ reference of the world wears: the parts to place on its skeleton and what drew them.
	struct FDress
	{
		// The parts in the order of MwBodies::PartTypes(), ready for MwBodies::FPart and so for the build: a part
		// an item hides is not here, and neither is a weapon or a shield part.
		TArray<MwBodies::FPart> Parts;
		// "slot=id" of every worn item, sorted by slot: for the log and for what the model was dressed with.
		TArray<FString> Worn;
		// The part types an item hides (updateParts reserves them: no model, and no skin under them either).
		TArray<FString> Hidden;
		// The part references of worn items whose BODY record the files do not have.
		int32 Missing = 0;
		// What the rule has to say about it: a missing BODY record, in the words of UpdateParts.
		TArray<FString> Warnings;
	};

	// One NPC_ record of a placed reference, dressed: the inventory of the record with its leveled lines rolled by
	// the generator seeded from `Seed` (MwLeveled::ReferenceSeed of the cell and the reference), autoEquip over the
	// CLOT and ARMO items it names, and updateParts for the parts those items draw with the skin of the race under
	// them. `Bodies` are the BODY records of the content (UMwWorldSubsystem::BodyRecords); `Level` is the level of
	// the player, 1 for a new game (Data/MwLeveled.h).
	FDress DressNpc(const FMwEsmNpc& Npc, const FMwContent& Content, TConstArrayView<FMwEsmBodyPart> Bodies,
					uint64 Seed, int32 Level = MwLeveled::PlayerLevelNewGame);
}
