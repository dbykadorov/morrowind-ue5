#include "Data/MwLeveled.h"

// The constants of splitmix64 (the same three steps as leveled.py Rng.next_u64).
static const uint64 MwLeveledGolden = 0x9E3779B97F4A7C15ull;
static const uint64 MwLeveledMixA = 0xBF58476D1CE4E5B9ull;
static const uint64 MwLeveledMixB = 0x94D049BB133111EBull;
// FNV-1a 64: the offset basis and the prime of the published 64 bit parameter set.
static const uint64 MwLeveledFnvOffset = 0xCBF29CE484222325ull;
static const uint64 MwLeveledFnvPrime = 0x100000001B3ull;

namespace MwLeveled
{
	const TCHAR* KindName(EKind Kind)
	{
		switch (Kind)
		{
		case EKind::Creature: return TEXT("creature");
		case EKind::Npc: return TEXT("npc");
		case EKind::Item: return TEXT("item");
		case EKind::None: return TEXT("none");
		case EKind::Fail: return TEXT("fail");
		}
		return TEXT("none");
	}

	uint64 FRng::Next()
	{
		State += MwLeveledGolden;
		uint64 Value = State;
		Value = (Value ^ (Value >> 30)) * MwLeveledMixA;
		Value = (Value ^ (Value >> 27)) * MwLeveledMixB;
		return Value ^ (Value >> 31);
	}

	int32 FRng::RollDice(int32 Count)
	{
		if (Count <= 0)
		{
			// The rule never asks for a candidate out of nothing; the Python rule raises here.
			return 0;
		}
		return static_cast<int32>(((Next() >> 32) * static_cast<uint64>(Count)) >> 32);
	}

	uint64 Fnv1a64(const FString& Text)
	{
		// The same bytes the Python rule hashes: it reads the ids of an ESM as latin-1 and encodes them as
		// utf-8, and an FString of the same id turns into the same utf-8 here.
		const FTCHARToUTF8 Utf8(*Text);
		const auto* Bytes = Utf8.Get();
		uint64 Value = MwLeveledFnvOffset;
		for (int32 I = 0; I < Utf8.Length(); ++I)
		{
			Value ^= static_cast<uint64>(static_cast<uint8>(Bytes[I]));
			Value *= MwLeveledFnvPrime;
		}
		return Value;
	}

	FString CellKey(FIntPoint Grid)
	{
		return FString::Printf(TEXT("%d,%d"), Grid.X, Grid.Y);
	}

	FString CellKey(const FString& InteriorName)
	{
		return InteriorName;
	}

	uint64 ReferenceSeed(const FString& Cell, const FString& RefId)
	{
		return Fnv1a64(Cell + TEXT("/") + RefId);
	}

	uint64 RecordSeed(const FString& RecId)
	{
		// The same string the Python rule hashes: the id of the record, lower-cased, in a namespace of its own.
		return Fnv1a64(FString(TEXT("record/")) + RecId.ToLower());
	}

	FString KindOf(const FString& RecId, const FMwContent& Content)
	{
		const FString Key = RecId.ToLower();
		if (Content.Creatures.Contains(Key))
		{
			return TEXT("CREA");
		}
		if (Content.LeveledCreatures.Contains(Key))
		{
			return TEXT("LEVC");
		}
		if (Content.Npcs.Contains(Key))
		{
			return TEXT("NPC_");
		}
		return FString();
	}

	static const FMwEsmLeveledEntry* PickEntryByLevel(
		const TArray<FMwEsmLeveledEntry>& Entries,
		int32 Level,
		bool bAllLevels,
		FRng& Rng)
	{
		const FMwEsmLeveledEntry* Best = nullptr;
		TArray<const FMwEsmLeveledEntry*> Candidates;
		for (const FMwEsmLeveledEntry& Entry : Entries)
		{
			if (Entry.Level > Level)
			{
				continue;
			}
			if (bAllLevels)
			{
				Candidates.Add(&Entry);
				continue;
			}
			if (Entry.Level < 0)
			{
				continue;
			}
			if (Best == nullptr || Entry.Level > Best->Level)
			{
				Best = &Entry;
				Candidates.Reset();
				Candidates.Add(&Entry);
			}
			else if (Entry.Level == Best->Level)
			{
				Candidates.Add(&Entry);
			}
		}
		if (Candidates.Num() == 0)
		{
			return nullptr;
		}
		return Candidates[Rng.RollDice(Candidates.Num())];
	}

	FPick PickFromList(
		const FMwEsmLeveledCreature& List,
		const FMwContent& Content,
		int32 Level,
		FRng& Rng,
		int32 Depth)
	{
		const FMwEsmLeveledCreature* Current = &List;
		while (true)
		{
			if (Rng.Roll0to99() < Current->ChanceNone)
			{
				return { EKind::None, FString(), TEXT("chance_none"), Depth };
			}
			const FMwEsmLeveledEntry* Chosen = PickEntryByLevel(
				Current->Entries, Level, (Current->Flags & AllLevels) != 0, Rng);
			if (Chosen == nullptr)
			{
				return { EKind::None, FString(), TEXT("no_entry_for_level"), Depth };
			}
			const FString Kind = KindOf(Chosen->Id, Content);
			if (Kind.IsEmpty())
			{
				return { EKind::Fail, Chosen->Id, TEXT("missing_record"), Depth };
			}
			if (Kind == TEXT("LEVC"))
			{
				if (Depth + 1 >= MaxListDepth)
				{
					return { EKind::Fail, Chosen->Id, TEXT("list_cycle"), Depth };
				}
				const FMwEsmLeveledCreature* Nested =
					Content.LeveledCreatures.Find(Chosen->Id.ToLower());
				if (Nested == nullptr)
				{
					return { EKind::Fail, Chosen->Id, TEXT("missing_record"), Depth };
				}
				Current = Nested;
				++Depth;
				continue;
			}
			return Kind == TEXT("CREA")
				? FPick{ EKind::Creature, Chosen->Id, FString(), Depth }
				: FPick{ EKind::Npc, Chosen->Id, FString(), Depth };
		}
	}

	FPick ResolveReference(const FString& BaseId, const FMwContent& Content, int32 Level, FRng& Rng)
	{
		FPick Pick;
		const FString Kind = KindOf(BaseId, Content);
		if (Kind == TEXT("CREA"))
		{
			Pick.Kind = EKind::Creature;
			Pick.Id = BaseId;
			return Pick;
		}
		if (Kind == TEXT("NPC_"))
		{
			Pick.Kind = EKind::Npc;
			Pick.Id = BaseId;
			return Pick;
		}
		if (Kind == TEXT("LEVC"))
		{
			const FMwEsmLeveledCreature* List = Content.LeveledCreatures.Find(BaseId.ToLower());
			if (List != nullptr)
			{
				return PickFromList(*List, Content, Level, Rng);
			}
		}
		Pick.Kind = EKind::Fail;
		Pick.Id = BaseId;
		Pick.Why = TEXT("no_record");
		return Pick;
	}

	FPick ResolveCellReference(const FString& Cell, const FString& RefId, const FString& BaseId,
							   const FMwContent& Content, int32 Level, uint64* OutState)
	{
		FRng Rng(ReferenceSeed(Cell, RefId));
		FPick Pick = ResolveReference(BaseId, Content, Level, Rng);
		if (OutState != nullptr)
		{
			*OutState = Rng.State;
		}
		return Pick;
	}

	// ------------------------------------------------------------------ the item rule (runtime step 19)

	bool IsItemRecordType(const FString& Type)
	{
		static const TArray<FString> Types = {
			TEXT("CLOT"), TEXT("ARMO"), TEXT("WEAP"), TEXT("AMMO"), TEXT("ENCH"), TEXT("REPT"), TEXT("ALCH"),
			TEXT("BOOK"), TEXT("INGR"), TEXT("MISC"), TEXT("APPA"), TEXT("LOCK"), TEXT("PROB"), TEXT("REPA")
		};
		return Types.Contains(Type);
	}

	FString FItemStore::KindOf(const FString& RecId) const
	{
		if (Content == nullptr)
		{
			return FString();
		}
		const FString Key = RecId.ToLower();
		if (Content->LeveledItems.Contains(Key))
		{
			return TEXT("LEVI");
		}
		const FMwContentObject* Object = Content->Objects.Find(Key);
		if (Object != nullptr && IsItemRecordType(Object->Type))
		{
			return TEXT("item");
		}
		// A BODY record (the "imperial cuirass" of random_imp_armor) is no item an inventory can hold.
		return FString();
	}

	const FMwEsmLeveledItem* FItemStore::List(const FString& RecId) const
	{
		return Content != nullptr ? Content->LeveledItems.Find(RecId.ToLower()) : nullptr;
	}

	FItemPick PickFromItemList(
		const FMwEsmLeveledItem& List,
		const FItemStore& Store,
		int32 Level,
		FRng& Rng,
		int32 Depth)
	{
		const FMwEsmLeveledItem* Current = &List;
		while (true)
		{
			if (Rng.Roll0to99() < Current->ChanceNone)
			{
				return { EKind::None, FString(), TEXT("chance_none"), Depth };
			}
			const FMwEsmLeveledEntry* Chosen = PickEntryByLevel(
				Current->Entries, Level, (Current->Flags & ItemAllLevels) != 0, Rng);
			if (Chosen == nullptr)
			{
				return { EKind::None, FString(), TEXT("no_entry_for_level"), Depth };
			}
			const FString Kind = Store.KindOf(Chosen->Id);
			if (Kind.IsEmpty())
			{
				return { EKind::Fail, Chosen->Id, TEXT("missing_record"), Depth };
			}
			if (Kind == TEXT("LEVI"))
			{
				if (Depth + 1 >= MaxListDepth)
				{
					return { EKind::Fail, Chosen->Id, TEXT("list_cycle"), Depth };
				}
				const FMwEsmLeveledItem* Nested = Store.List(Chosen->Id);
				if (Nested == nullptr)
				{
					return { EKind::Fail, Chosen->Id, TEXT("missing_record"), Depth };
				}
				Current = Nested;
				++Depth;
				continue;
			}
			return { EKind::Item, Chosen->Id, FString(), Depth };
		}
	}

	void ExpandEntry(const FInventoryEntry& Entry, const FItemStore& Store, int32 Level, FRng& Rng, TArray<FInventoryRoll>& OutRolls)
	{
		const FString& Id = Entry.Id;
		const int32 Count = Entry.Count;
		if (Count == 0)
		{
			return;
		}

		const FMwEsmLeveledItem* List = nullptr;
		const FString Kind = Store.KindOf(Id);
		if (Kind == TEXT("LEVI"))
		{
			List = Store.List(Id);
		}

		if (List == nullptr)
		{
			FInventoryRoll Row;
			Row.Id = Id;
			Row.Count = Count;
			Row.Kind = EKind::Item;
			Row.Why = TEXT("");
			Row.Depth = 0;
			Row.List = TEXT("");
			OutRolls.Add(MoveTemp(Row));
			return;
		}

		const int64 Magnitude = FMath::Abs(static_cast<int64>(Entry.Count));
		const bool bEach = (List->Flags & Each) != 0 && Magnitude > 1;
		const int32 Quantity = bEach ? (Count > 0 ? 1 : -1) : Count;
		const int64 DrawCount = bEach ? Magnitude : 1;

		for (int64 Index = 0; Index < DrawCount; ++Index)
		{
			const FItemPick Pick = PickFromItemList(*List, Store, Level, Rng);
			FInventoryRoll Row;
			Row.Id = Pick.Kind == EKind::Item ? Pick.Id : TEXT("");
			Row.Count = Quantity;
			Row.Kind = Pick.Kind;
			Row.Why = Pick.Why;
			Row.Depth = Pick.Depth;
			Row.List = List->Id;
			OutRolls.Add(MoveTemp(Row));
		}
	}

	TArray<FInventoryEntry> ExpandInventory(const TArray<FInventoryEntry>& Inventory, const FItemStore& Store,
											 int32 Level, FRng& Rng, TArray<FInventoryRoll>* OutRolls)
	{
		TArray<FInventoryRoll> Rolls;
		for (const FInventoryEntry& Entry : Inventory)
		{
			ExpandEntry(Entry, Store, Level, Rng, Rolls);
		}
		TArray<FInventoryEntry> Merged;
		TMap<FString, int32> ById;
		for (const FInventoryRoll& Roll : Rolls)
		{
			if (OutRolls != nullptr)
			{
				OutRolls->Add(Roll);
			}
			if (Roll.Kind != EKind::Item || Roll.Id.IsEmpty())
			{
				continue;
			}
			const FString Key = Roll.Id.ToLower();
			if (const int32* Index = ById.Find(Key))
			{
				Merged[*Index].Count += Roll.Count;
				continue;
			}
			FInventoryEntry Line;
			Line.Id = Roll.Id;
			Line.Count = Roll.Count;
			Merged.Add(MoveTemp(Line));
			ById.Add(Key, Merged.Num() - 1);
		}
		return Merged;
	}

	TArray<FInventoryEntry> ExpandNpcInventory(const FString& NpcId, const TArray<FInventoryEntry>& Inventory,
											   const FItemStore& Store, int32 Level, TArray<FInventoryRoll>* OutRolls,
											   uint64* OutState)
	{
		FRng Rng(RecordSeed(NpcId));
		TArray<FInventoryEntry> Merged = ExpandInventory(Inventory, Store, Level, Rng, OutRolls);
		if (OutState != nullptr)
		{
			*OutState = Rng.State;
		}
		return Merged;
	}
}
