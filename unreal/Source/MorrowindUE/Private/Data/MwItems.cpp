#include "Data/MwItems.h"

namespace MwItems
{
	uint64 ContainerSeed(const FString& CellKey, uint32 RefNum)
	{
		// leveled.reference_seed("<cell key>/<refnum>"): the same seed items.py scan_cells gives the container,
		// so the same barrel holds the same things every time the cell loads.
		return MwLeveled::ReferenceSeed(CellKey, FString::Printf(TEXT("%u"), RefNum));
	}

	FContents ResolveContainer(const FString& CellKey, uint32 RefNum, const FMwEsmContainer& Container,
							   const MwLeveled::FItemStore& Store, int32 Level)
	{
		FContents Out;
		Out.Seed = ContainerSeed(CellKey, RefNum);
		MwLeveled::FRng Rng(Out.Seed);
		TArray<MwLeveled::FInventoryEntry> Lines;
		Lines.Reserve(Container.Contents.Num());
		for (const FMwEsmNpcItem& Entry : Container.Contents)
		{
			MwLeveled::FInventoryEntry Line;
			Line.Id = Entry.Id;
			Line.Count = Entry.Count;
			Lines.Add(MoveTemp(Line));
		}
		Out.Items = MwLeveled::ExpandInventory(Lines, Store, Level, Rng, &Out.Rolls);
		Out.State = Rng.State;
		return Out;
	}

	bool ResolveContainerOf(const FString& CellKey, uint32 RefNum, const FString& BaseId, const FMwContent& Content,
							FContents& Out, int32 Level)
	{
		const FMwEsmContainer* Container = Content.Containers.Find(BaseId.ToLower());
		if (Container == nullptr)
		{
			return false;
		}
		MwLeveled::FItemStore Store;
		Store.Content = &Content;
		Out = ResolveContainer(CellKey, RefNum, *Container, Store, Level);
		return true;
	}

	double WeightOf(const FContents& Contents, const FMwContent& Content)
	{
		double Total = 0.0;
		for (const MwLeveled::FInventoryEntry& Entry : Contents.Items)
		{
			if (const FMwEsmItem* Item = Content.Items.Find(Entry.Id.ToLower()))
			{
				Total += Item->Weight * static_cast<double>(Entry.Count);
				continue;
			}
			// A CLOT or an ARMO line of a container names a wearable, which keeps its weight in the record of
			// the dressing rule (items.py keeps the same record in its item map).
			if (const FMwEsmWearable* Wearable = Content.Wearables.Find(Entry.Id.ToLower()))
			{
				Total += Wearable->Weight * static_cast<double>(Entry.Count);
			}
		}
		return Total;
	}
}
