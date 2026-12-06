#pragma once

#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwEsmParse.h"
#include "Data/MwLeveled.h"

// What a container of a cell really holds (roadmap stage 3): the NPCO lines of its CONT record through the
// leveled item rule of Data/MwLeveled.h, with the generator of the reference. ContainerStore::fill of
// vendor/OpenMW-src/containerstore.cpp walks those lines and hands each to addInitialItem, which is the rule
// Data/MwLeveled.h ExpandEntry already implements for the inventory of a NPC_ record; tools/tes3tool/items.py
// container_contents does the same over the same rule (leveled.expand_entry), and the two are checked against
// each other in Tests/MwItemsTest.cpp.
namespace MwItems
{
	// What one container reference holds.
	struct FContents
	{
		// The items stacked by id, in the order of the first line that named one of them: the way a
		// ContainerStore stacks them.
		TArray<MwLeveled::FInventoryEntry> Items;
		// One row per roll, the rolls that named nothing included: what the survey of items.py counts, and what
		// says which list a line of the container rolled.
		TArray<MwLeveled::FInventoryRoll> Rolls;
		// The seed the generator started from and the state it ended in: the seed is the one items.py uses, and
		// the state is what the next container of the cell would start from if the cell shared one generator.
		uint64 Seed = 0;
		uint64 State = 0;
	};

	// The seed of the contents of one reference: MwLeveled::ReferenceSeed of the key of the cell and the number
	// of the reference, which is what leveled.reference_seed and items.py scan_cells use for a container
	// ("str(refnum)", the FRMR number of the cell reference as a decimal string). A cell key is "x,y" outside
	// and the name inside (MwLeveled::CellKey).
	uint64 ContainerSeed(const FString& CellKey, uint32 RefNum);

	// The contents of a container: the NPCO lines of the CONT record rolled by the leveled item rule at the
	// level of the player (1 for a new game) with the generator of the reference. `Store` says what an id names,
	// an item record or another LEVI list.
	FContents ResolveContainer(const FString& CellKey, uint32 RefNum, const FMwEsmContainer& Container,
							   const MwLeveled::FItemStore& Store, int32 Level = MwLeveled::PlayerLevelNewGame);

	// The same for the CONT record a cell reference names by its base id; false when the content has no such
	// record. The store is the one of the content: its LEVI lists and its item records.
	bool ResolveContainerOf(const FString& CellKey, uint32 RefNum, const FString& BaseId, const FMwContent& Content,
							FContents& Out, int32 Level = MwLeveled::PlayerLevelNewGame);

	// The weight of a resolved container (ContainerStore::getWeight sums the weight of every item of the store):
	// the weight of the record over the count of every stack, from the item records of the content and from its
	// CLOT and ARMO records. A stack of an id the content does not have counts as nothing, and a count below 0
	// takes weight off, which is what the negative NPCO lines of Morrowind.esm do.
	double WeightOf(const FContents& Contents, const FMwContent& Content);
}
