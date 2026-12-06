#pragma once

#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwEsmParse.h"

// The leveled list rules of runtime steps 15 and 19: getLevelledItem of OpenMW 0.48
// (vendor/OpenMW-src/levelledlist.hpp) read with creature=true for the creature lists, and the same rule read
// with creature=false for the item lists of the NPC inventories, together with the way one line of an
// inventory is rolled over its count. tools/tes3tool/leveled.py holds the same rules and the same generator;
// the fixtures tests/fixtures/runtime/leveled_creatures.json and leveled_items.json (made by that Python) are
// what the two are checked against in Tests/MwLeveledTest.cpp and Tests/MwLeveledItemsTest.cpp.
namespace MwLeveled
{
	// The DATA int32 of a LEVC record. vendor/OpenMW-src/loadlevlist.hpp gives a creature list one flag:
	// CreatureLevList::AllLevels = 0x01 ("Calculate from all levels <= player level, not just the closest below
	// player"). An item list (LEVI) of the same header carries Each 0x01 and AllLevels 0x02, and the rule of
	// levelledlist.hpp reads the flag of the list type it is given ("For levelled creatures, the flags are
	// swapped"), so for a creature reference 0x01 is the all levels bit and 0x02 means nothing. Over
	// Morrowind.esm the DATA value of a LEVC record is 1 (101 of the 116 lists, AllLevels set) or 0 (15).
	constexpr uint32 AllLevels = 0x01;

	// The two flags of an item list (LEVI) of the same header (ItemLevList::Flags of loadlevlist.hpp): Each
	// 0x01, "select a new item each time this list is instantiated, instead of giving several identical
	// items", and AllLevels 0x02, "calculate from all levels <= player level, not just the closest below
	// player". The all levels bit of a creature list is 0x01 instead: the rule of levelledlist.hpp reads the
	// flag of the list type it is given ("For levelled creatures, the flags are swapped"). Over Morrowind.esm
	// the DATA value of a LEVI record is 1 (136 of the 227 lists, Each), 3 (67, both), 0 (13) or 2 (11).
	constexpr uint32 Each = 0x01;
	constexpr uint32 ItemAllLevels = 0x02;

	// The level of the player of a new game (the owner's answer to question 1 of the step 15 spec).
	constexpr int32 PlayerLevelNewGame = 1;
	// OpenMW recurses into a nested list without a limit; a list that names itself would take the stack with
	// it, so the recursion stops here and the reference fails.
	constexpr int32 MaxListDepth = 16;

	// What a creature reference ended up naming.
	enum class EKind : uint8
	{
		Creature,	// a CREA record
		Npc,		// a NPC_ record: the cattle hide in the creature lists of Morrowind.esm
		Item,		// an item record: what a leveled item list (LEVI) picks
		None,		// the list picked nothing: its chance, or no entry of it reaches the level
		Fail,		// the picked id names no record, or the lists form a cycle
	};

	const TCHAR* KindName(EKind Kind);

	// A splitmix64 stream: the same three steps the Python rule takes, on the same uint64.
	struct FRng
	{
		uint64 State = 0;
		explicit FRng(uint64 InSeed = 0) : State(InSeed) {}
		uint64 Next();
		// 0..Count-1 by the high 32 bits of a stream value: no division, and a bias under 2^-32.
		int32 RollDice(int32 Count);
		int32 Roll0to99() { return RollDice(100); }
	};

	// FNV-1a 64 of the utf-8 bytes of a string.
	uint64 Fnv1a64(const FString& Text);
	// The key of a cell in the seed of a reference: "x,y" outside, the name inside.
	FString CellKey(FIntPoint Grid);
	FString CellKey(const FString& InteriorName);
	// The seed of the generator of one reference: FNV-1a 64 of "<cell>/<reference id>", so a cell keeps its
	// creatures from one load to the next.
	uint64 ReferenceSeed(const FString& Cell, const FString& RefId);
	// The seed of the inventory of a NPC_ record that is not placed in a cell (the equipment survey of
	// tools/tes3tool/equipment.py walks records, not references): FNV-1a 64 of "record/<id>", a namespace no
	// cell key reaches, so the same NPC carries the same things from one load to the next.
	uint64 RecordSeed(const FString& RecId);

	// What a reference resolved to. Id is empty for a none; Why says which branch of the rule it took; Depth
	// counts the lists it went through (0 for the list the reference named itself).
	struct FPick
	{
		EKind Kind = EKind::None;
		FString Id;
		FString Why;
		int32 Depth = 0;
	};

	// What an id names in the content: "CREA", "LEVC", "NPC_", or empty when it names nothing.
	FString KindOf(const FString& RecId, const FMwContent& Content);

	// One pick out of a leveled creature list, at the level of the player, with the generator of the reference.
	FPick PickFromList(const FMwEsmLeveledCreature& List, const FMwContent& Content, int32 Level, FRng& Rng,
					   int32 Depth = 0);
	// What a cell reference naming a CREA or a LEVC id stands for.
	FPick ResolveReference(const FString& BaseId, const FMwContent& Content, int32 Level, FRng& Rng);
	// ResolveReference with the generator of one reference.
	FPick ResolveCellReference(const FString& Cell, const FString& RefId, const FString& BaseId,
							   const FMwContent& Content, int32 Level = PlayerLevelNewGame,
							   uint64* OutState = nullptr);

	// ------------------------------------------------------------------ the item rule (runtime step 19)

	// The record types an inventory can hold and a leveled item list entry can name: the item types of
	// ESMStore. The 2676 entries of Morrowind.esm name WEAP (688), CLOT (352), BOOK (350), ALCH (347),
	// ARMO (323), INGR (215), MISC (173), APPA (17), LOCK, PROB and REPA (4 each) and - the one entry of the
	// file that names no item - the BODY record "imperial cuirass" of the list random_imp_armor.
	bool IsItemRecordType(const FString& Type);

	// The records a leveled item list can name: the LEVI lists of the content and the item records of it.
	// The rule only asks what an id names, never what the item is.
	struct FItemStore
	{
		// LeveledItems holds the lists and Objects the items of the load order.
		const FMwContent* Content = nullptr;
		// "LEVI", "item", or empty when the content knows no such record.
		FString KindOf(const FString& RecId) const;
		// The list an id names, or null.
		const FMwEsmLeveledItem* List(const FString& RecId) const;
	};

	// What one roll of a leveled item list named. Id is empty for a none; Why says which branch of the rule it
	// took; Depth counts the lists it went through (0 for the list the inventory line named itself).
	struct FItemPick
	{
		EKind Kind = EKind::None;
		FString Id;
		FString Why;
		int32 Depth = 0;
	};

	// One pick out of a leveled item list, at the level of the player, with the generator of the NPC.
	FItemPick PickFromItemList(const FMwEsmLeveledItem& List, const FItemStore& Store, int32 Level, FRng& Rng,
							   int32 Depth = 0);

	// One line of an inventory: the id an NPCO subrecord names and the count it names it with.
	struct FInventoryEntry
	{
		FString Id;
		int32 Count = 0;
	};

	// One roll of one line: what it named, how many of it, and which list was rolled. The roll of a line that
	// names no list is the line itself, with an empty List.
	struct FInventoryRoll
	{
		FString Id;
		int32 Count = 0;
		EKind Kind = EKind::None;
		FString Why;
		int32 Depth = 0;
		FString List;
	};

	// One line of an inventory as the container of the NPC sees it (addInitialItem and addInitialItemImp of
	// vendor/OpenMW-src/containerstore.cpp): a line of count 0 adds nothing, a line that names no list is the
	// line itself with its count, a line of a list that carries Each and names more than one unit of it in
	// absolute value is abs(count) rolls of one item of the sign of the count, and every other line of a list
	// is one roll that takes the whole count. A count below 0 is a real count: OpenMW takes that many of the
	// item out of the container. A roll that names nothing adds nothing.
	void ExpandEntry(const FInventoryEntry& Entry, const FItemStore& Store, int32 Level, FRng& Rng,
					 TArray<FInventoryRoll>& OutRolls);

	// The whole inventory with its lists rolled into items, stacked by id as a ContainerStore stacks them.
	// OutRolls, when given, keeps one row per roll - the rolls that named nothing included.
	TArray<FInventoryEntry> ExpandInventory(const TArray<FInventoryEntry>& Inventory, const FItemStore& Store,
											int32 Level, FRng& Rng, TArray<FInventoryRoll>* OutRolls = nullptr);

	// The inventory of one NPC record, with its own generator.
	TArray<FInventoryEntry> ExpandNpcInventory(const FString& NpcId, const TArray<FInventoryEntry>& Inventory,
												   const FItemStore& Store, int32 Level = PlayerLevelNewGame,
												   TArray<FInventoryRoll>* OutRolls = nullptr,
												   uint64* OutState = nullptr);
}
