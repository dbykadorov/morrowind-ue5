#include "World/MwWorldState.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "HAL/PlatformMisc.h"
#include "MwLog.h"
#include "Data/MwTrade.h"

namespace
{
	/* The global `random100` of the load order: OpenMW's world gives it a fresh roll of 0..99 every frame, which
	   is what the town greetings and a hundred other INFOs test with Function_Global. A dialogue test wants the
	   same answer twice, so this cvar fixes it: a number 0..99 stands for itself, anything else - the default -1
	   - keeps the roll. */
	TAutoConsoleVariable<int32> GMwRandom100(
		TEXT("mw.random100"),
		-1,
		TEXT("Fix the global random100 to this value (0..99); -1 rolls it every frame as OpenMW does."),
		ECVF_Default);
}

UMwWorldState* UMwWorldState::Get(const UWorld* World)
{
	if (World == nullptr)
	{
		return nullptr;
	}
	UGameInstance* Instance = World->GetGameInstance();
	return Instance ? Instance->GetSubsystem<UMwWorldState>() : nullptr;
}

void UMwWorldState::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	/* The global `random100` of OpenMW's world: every frame rolls a new 0..99, which is what the INFOs that
	   test it with Function_Global see (mw.random100 fixes it for a reproducible test). The world of OpenMW
	   does this in its frame update; here the game instance keeps the ticker, because the game mode stops
	   ticking once a scene is ready. */
	Random100Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([this](float) -> bool
	{
		RollRandom100();
		return true;
	}));
}

void UMwWorldState::Deinitialize()
{
	FTSTicker::GetCoreTicker().RemoveTicker(Random100Ticker);
	Random100Ticker.Reset();
	// The frame world holds a reference to this state: it goes first.
	FrameWorld.Reset();
	Super::Deinitialize();
}

FString UMwWorldState::Key(const FString& CellKey, uint32 RefNum)
{
	return FString::Printf(TEXT("%s|%u"), *CellKey, RefNum);
}

// ------------------------------------------------------------------ the taken references

bool UMwWorldState::Take(const FString& CellKey, uint32 RefNum, const FString& BaseId, int32 Count)
{
	if (IsTaken(CellKey, RefNum) || BaseId.IsEmpty() || Count <= 0)
	{
		return false;
	}
	FTaken Row;
	Row.Cell = CellKey;
	Row.RefNum = RefNum;
	Row.Id = BaseId;
	Row.Count = Count;
	Taken.Add(MoveTemp(Row));
	AddTo(BaseId, Count);
	LogChange(FString::Printf(TEXT("take %s x%d from %s ref %u"), *BaseId, Count, *CellKey, RefNum));
	return true;
}

bool UMwWorldState::IsTaken(const FString& CellKey, uint32 RefNum) const
{
	return Taken.ContainsByPredicate([&](const FTaken& Row)
	{
		return Row.Cell == CellKey && Row.RefNum == RefNum;
	});
}

TArray<FString> UMwWorldState::TakenLines() const
{
	TArray<FString> Lines;
	for (const FTaken& Row : Taken)
	{
		Lines.Add(FString::Printf(TEXT("%s %u %s"), *Row.Cell, Row.RefNum, *Row.Id));
	}
	return Lines;
}

// ------------------------------------------------------------------ the containers

const MwItems::FContents* UMwWorldState::OpenContainer(const FString& CellKey, uint32 RefNum,
													   const FString& BaseId, const FMwContent& Content)
{
	const FString MapKey = Key(CellKey, RefNum);
	if (const MwItems::FContents* Found = Containers.Find(MapKey))
	{
		// The second opening of the same barrel: the contents are the ones of the first, with whatever the
		// player has moved since.
		return Found;
	}
	MwItems::FContents Contents;
	if (!MwItems::ResolveContainerOf(CellKey, RefNum, BaseId, Content, Contents))
	{
		LogChange(FString::Printf(TEXT("open %s ref %u: no CONT record for %s"), *CellKey, RefNum, *BaseId));
		return nullptr;
	}
	LogChange(FString::Printf(TEXT("open %s ref %u (%s): %d items, seed %llu"), *CellKey, RefNum, *BaseId,
							  Contents.Items.Num(), Contents.Seed));
	Containers.Add(MapKey, MoveTemp(Contents));
	return Containers.Find(MapKey);
}

bool UMwWorldState::OpenActorCorpse(const FString& CellKey, uint32 RefNum, const FString& BaseId,
									const FMwContent& Content)
{
	if (RefNum == 0 || CellKey.IsEmpty() || BaseId.IsEmpty())
	{
		return false;
	}
	FMwActorStats Stats;
	if (!ActorCombatStats(Content, CellKey, RefNum, BaseId, Stats) || Stats.Health.Current > 0.f)
	{
		// Not a dead actor: no static dead loot without the combat having killed this reference.
		return false;
	}
	const FString MapKey = Key(CellKey, RefNum);
	if (Containers.Contains(MapKey))
	{
		// Already opened (or restored from a save): the corpse is open, whatever moved since.
		return true;
	}
	/* The inventory of the base record, rolled by the container rule: the NPCO lines of the NPC_ or CREA record
	   through a temporary FMwEsmContainer, the way OpenContainer rolls a CONT record. The base record is never
	   written; an actor with no inventory record opens with empty contents. */
	FMwEsmContainer Temporary;
	const FString Lower = BaseId.ToLower();
	if (const FMwEsmNpc* Npc = Content.Npcs.Find(Lower))
	{
		Temporary.Contents = Npc->Inventory;
	}
	else if (const FMwEsmCreature* Creature = Content.Creatures.Find(Lower))
	{
		Temporary.Contents = Creature->Inventory;
	}
	MwLeveled::FItemStore ItemStore;
	ItemStore.Content = &Content;
	const int32 Level = PlayerCharacter.Level > 0 ? PlayerCharacter.Level : MwLeveled::PlayerLevelNewGame;
	MwItems::FContents Contents = MwItems::ResolveContainer(CellKey, RefNum, Temporary, ItemStore, Level);
	LogChange(FString::Printf(TEXT("open corpse %s ref %u (%s): %d items, seed %llu"), *CellKey, RefNum, *BaseId,
							  Contents.Items.Num(), Contents.Seed));
	Containers.Add(MapKey, MoveTemp(Contents));
	return true;
}

const MwItems::FContents* UMwWorldState::ContainerContents(const FString& CellKey, uint32 RefNum) const
{
	return Containers.Find(Key(CellKey, RefNum));
}

bool UMwWorldState::Put(const FString& CellKey, uint32 RefNum, const FString& Id, int32 Count)
{
	MwItems::FContents* Contents = Containers.Find(Key(CellKey, RefNum));
	if (Contents == nullptr || Id.IsEmpty() || Count <= 0 || !Has(Id, Count))
	{
		return false;
	}
	Remove(Id, Count);
	if (MwLeveled::FInventoryEntry* Stack = Contents->Items.FindByPredicate(
			[&](const MwLeveled::FInventoryEntry& Entry) { return Entry.Id.Equals(Id, ESearchCase::IgnoreCase); }))
	{
		Stack->Count += Count;
	}
	else
	{
		MwLeveled::FInventoryEntry Entry;
		Entry.Id = Id;
		Entry.Count = Count;
		Contents->Items.Add(MoveTemp(Entry));
	}
	LogChange(FString::Printf(TEXT("put %s x%d -> %s ref %u"), *Id, Count, *CellKey, RefNum));
	return true;
}

bool UMwWorldState::TakeFrom(const FString& CellKey, uint32 RefNum, const FString& Id, int32 Count)
{
	MwItems::FContents* Contents = Containers.Find(Key(CellKey, RefNum));
	if (Contents == nullptr || Count <= 0)
	{
		return false;
	}
	for (int32 I = 0; I < Contents->Items.Num(); ++I)
	{
		const MwLeveled::FInventoryEntry& Entry = Contents->Items[I];
		if (!Entry.Id.Equals(Id, ESearchCase::IgnoreCase) || Entry.Count < Count)
		{
			continue;
		}
		const FString StackId = Entry.Id;
		Contents->Items[I].Count -= Count;
		if (Contents->Items[I].Count == 0)
		{
			// The stack is gone; the order of the others does not change.
			Contents->Items.RemoveAt(I);
		}
		AddTo(StackId, Count);
		LogChange(FString::Printf(TEXT("take %s x%d from %s ref %u"), *StackId, Count, *CellKey, RefNum));
		return true;
	}
	return false;
}

bool UMwWorldState::TakeAllFrom(const FString& CellKey, uint32 RefNum)
{
	MwItems::FContents* Contents = Containers.Find(Key(CellKey, RefNum));
	if (Contents == nullptr)
	{
		return false;
	}
	int32 Moved = 0;
	for (MwLeveled::FInventoryEntry& Entry : Contents->Items)
	{
		if (Entry.Count <= 0)
		{
			continue;
		}
		AddTo(Entry.Id, Entry.Count);
		Moved += Entry.Count;
		Entry.Count = 0;
	}
	Contents->Items.RemoveAll([](const MwLeveled::FInventoryEntry& Entry) { return Entry.Count <= 0; });
	LogChange(FString::Printf(TEXT("take all from %s ref %u: %d items"), *CellKey, RefNum, Moved));
	return true;
}

// ------------------------------------------------------------------ the inventory of the player

bool UMwWorldState::Give(const FString& Id, int32 Count)
{
	if (Id.IsEmpty() || Count <= 0)
	{
		return false;
	}
	AddTo(Id, Count);
	LogChange(FString::Printf(TEXT("give %s x%d"), *Id, Count));
	return true;
}

bool UMwWorldState::Remove(const FString& Id, int32 Count)
{
	const int32 Index = Inventory.IndexOfByPredicate(
		[&](const FSlot& Slot) { return Slot.Id.Equals(Id, ESearchCase::IgnoreCase); });
	if (Index == INDEX_NONE || Count <= 0 || Inventory[Index].Count < Count)
	{
		return false;
	}
	Inventory[Index].Count -= Count;
	if (Inventory[Index].Count == 0)
	{
		// The stack is gone; the order of the others does not change, and a later add of the same id starts a
		// new stack at the end. The equipment rows of the id go with it (runtime step 45).
		Inventory.RemoveAt(Index);
		PlayerEquipment.RemoveAll(
			[&](const FPlayerEquipSlot& Row) { return Row.ItemId.Equals(Id, ESearchCase::IgnoreCase); });
	}
	LogChange(FString::Printf(TEXT("remove %s x%d"), *Id, Count));
	return true;
}

int32 UMwWorldState::Count(const FString& Id) const
{
	const FSlot* Slot = Find(Id);
	return Slot ? Slot->Count : 0;
}

double UMwWorldState::TotalWeight(const FMwContent& Content) const
{
	// The same sum Data/MwItems.h makes for a container: the weight of the record over the count of the stack,
	// and nothing for an id the content does not have.
	MwItems::FContents Bag;
	for (const FSlot& Slot : Inventory)
	{
		MwLeveled::FInventoryEntry Entry;
		Entry.Id = Slot.Id;
		Entry.Count = Slot.Count;
		Bag.Items.Add(MoveTemp(Entry));
	}
	return MwItems::WeightOf(Bag, Content);
}

FString UMwWorldState::EquippedPlayerItem(const FString& Slot) const
{
	for (const FPlayerEquipSlot& Row : PlayerEquipment)
	{
		if (Row.Slot.Equals(Slot, ESearchCase::IgnoreCase))
		{
			return Row.ItemId;
		}
	}
	return FString();
}

bool UMwWorldState::IsPlayerItemEquipped(const FString& ItemId) const
{
	return PlayerEquipment.ContainsByPredicate(
		[&](const FPlayerEquipSlot& Row) { return Row.ItemId.Equals(ItemId, ESearchCase::IgnoreCase); });
}

bool UMwWorldState::TogglePlayerEquipment(const FMwContent& Content, const FString& ItemId)
{
	if (ItemId.IsEmpty())
	{
		return false;
	}
	// OnPCEquip is the script variable the engine's own equip/unequip sets; only items that actually carry a
	// script get locals, so an unowned object never gains one here.
	auto SetOnPcEquip = [this, &Content](const FString& Id, double Value)
	{
		const FString LowerId = Id.ToLower();
		if (!Content.Scripts.Contains(LowerId))
		{
			return;
		}
		MutableScriptLocals(LowerId)->Add(TEXT("onpcequip"), Value);
	};
	// Already equipped: unequip - the rows go, the stack stays.
	if (IsPlayerItemEquipped(ItemId))
	{
		PlayerEquipment.RemoveAll(
			[&](const FPlayerEquipSlot& Row) { return Row.ItemId.Equals(ItemId, ESearchCase::IgnoreCase); });
		SetOnPcEquip(ItemId, 0.0);
		LogChange(FString::Printf(TEXT("unequip %s"), *ItemId));
		return true;
	}
	// Equip: the inventory is the source of truth, so a positive stack is required.
	if (!Has(ItemId))
	{
		return false;
	}
	const FString Lower = ItemId.ToLower();
	TArray<FString> Slots;
	if (const FMwEsmItem* Item = Content.Items.Find(Lower))
	{
		// FMwEsmItem::Record is "WEAP" for a weapon (MwEsmRecordKind names it "weapon"); a weapon is carried
		// in the right hand.
		if (Item->Record.Equals(TEXT("WEAP"), ESearchCase::IgnoreCase))
		{
			Slots.Add(FString(MwEquipment::SlotCarriedRight));
		}
	}
	else if (const FMwEsmWearable* Wearable = Content.Wearables.Find(Lower))
	{
		Slots = MwEquipment::ItemSlots(*Wearable);
	}
	if (Slots.IsEmpty())
	{
		return false;
	}
	// The first free slot of the item's slots, or its first slot when all are taken.
	FString Slot;
	for (const FString& Candidate : Slots)
	{
		if (EquippedPlayerItem(Candidate).IsEmpty())
		{
			Slot = Candidate;
			break;
		}
	}
	if (Slot.IsEmpty())
	{
		Slot = Slots[0];
	}
	// A taken slot displaces its item without removing it from inventory.
	PlayerEquipment.RemoveAll([&](const FPlayerEquipSlot& Equipped)
	{
		if (!Equipped.Slot.Equals(Slot, ESearchCase::IgnoreCase))
		{
			return false;
		}
		SetOnPcEquip(Equipped.ItemId, 0.0);
		return true;
	});
	FPlayerEquipSlot Row;
	Row.Slot = Slot;
	Row.ItemId = ItemId;
	PlayerEquipment.Add(MoveTemp(Row));
	SetOnPcEquip(ItemId, 1.0);
	LogChange(FString::Printf(TEXT("equip %s in %s"), *ItemId, *Slot));
	return true;
}

bool UMwWorldState::RestorePlayerEquipSlot(const FString& Slot, const FString& Id)
{
	if (Slot.IsEmpty() || Id.IsEmpty() || !Has(Id))
	{
		return false;
	}
	// Only the canonical names of MwEquipment::SlotOrder and CarriedRight, case-insensitively.
	FString Canonical;
	if (Slot.Equals(MwEquipment::SlotCarriedRight, ESearchCase::IgnoreCase))
	{
		Canonical = FString(MwEquipment::SlotCarriedRight);
	}
	else
	{
		for (const FString& Name : MwEquipment::SlotOrder())
		{
			if (Slot.Equals(Name, ESearchCase::IgnoreCase))
			{
				Canonical = Name;
				break;
			}
		}
	}
	if (Canonical.IsEmpty())
	{
		return false;
	}
	if (!EquippedPlayerItem(Canonical).IsEmpty())
	{
		return false;
	}
	FPlayerEquipSlot Row;
	Row.Slot = Canonical;
	Row.ItemId = Id;
	PlayerEquipment.Add(MoveTemp(Row));
	return true;
}

void UMwWorldState::Clear()
{
	Taken.Empty();
	Containers.Empty();
	Inventory.Empty();
	PlayerEquipment.Empty();
	Log.Empty();
	// Runtime step 23: what a conversation leaves behind. The dialogue store is content and stays.
	KnownTopicsSet.Empty();
	NpcDispositions.Empty();
	// Runtime step 28 portion 2: the Function_Dead counts of the routes.
	DeadNpcs.Empty();
	// Runtime step 23 portion 3: the locals the scripts wrote; the globals come back from the records.
	RefScriptLocals.Empty();
	GlobalVariables.Empty();
	// Runtime step 24 portion 3: the journal and the stores of the people a script touched.
	Journal.Clear();
	NpcInventories.Empty();
	Merchants.Empty();
	// Runtime step 24 portion 4: the reputation, the factions of the player, the disabled references.
	Reputations.Empty();
	PlayerFactionRankById.Empty();
	PlayerFactionRepById.Empty();
	bPlayerFactionsSeeded = false;
	Disabled.Empty();
	// Runtime step 41: the stats of the player and the changed values of the actors.
	CachedPlayerStats = FMwActorStats();
	bPlayerStatsBuilt = false;
	PlayerProgressTable = FMwLevelProgress();
	ChangedActorStatsTable.Empty();
	// Runtime step 45 part 1: the actors that follow the player across cells travel no further than a new game.
	ActorFollows.Empty();
	// Runtime step 42: the growth counters and the books read.
	MoveCounters = FMwMoveCounters();
	ReadBooks.Empty();
}

/* The integer a short or long GLOB's float stands for. The cast is plain for the sane records, and five
   GLOBs of Morrowind.esm (MT_WritDiscount, ratskilled, RedoranMurdered, TGglove, wearingHelmHHDA) hold four
   bytes of text or ff ff ff ff in FLTV instead of a number, which makes the cast undefined; the value below
   is what the x86 conversion instruction gives for a float that does not fit an int32, so the number is at
   least the same on every run. No result script of the file reads one of them. */
static int32 GlobalIntegerFromFloat(double Value)
{
	if (!FMath::IsFinite(Value) || Value < -2147483648.0 || Value > 2147483647.0)
	{
		return TNumericLimits<int32>::Min();
	}
	return static_cast<int32>(Value);
}

// ------------------------------------------------------------------ the player and a conversation

/* The stack of an id in one store, or null - the same rule as UMwWorldState::Find for the inventory of the
   player, which does not tell two ids apart that differ only in letter case (the ContainerStore of OpenMW
   does, and the fake world of Tests/MwScriptRunnerTest.cpp follows it; the state of the game has always been
   the case-insensitive one, and a script that names an item the file spells differently is the same item). */
static UMwWorldState::FSlot* FindIn(TArray<UMwWorldState::FSlot>& Store, const FString& Id)
{
	return Store.FindByPredicate([&Id](const UMwWorldState::FSlot& Slot)
		{ return Slot.Id.Equals(Id, ESearchCase::IgnoreCase); });
}
static const UMwWorldState::FSlot* FindIn(const TArray<UMwWorldState::FSlot>& Store, const FString& Id)
{
	return Store.FindByPredicate([&Id](const UMwWorldState::FSlot& Slot)
		{ return Slot.Id.Equals(Id, ESearchCase::IgnoreCase); });
}

void UMwWorldState::SetPlayer(const FMwPlayer& Character)
{
	PlayerCharacter = Character;
	// Runtime step 41: the stats of the new character are built on the next ask.
	CachedPlayerStats = FMwActorStats();
	bPlayerStatsBuilt = false;
	PlayerProgressTable = FMwLevelProgress();
}

void UMwWorldState::RebuildPlayerStats(const FMwContent* Content)
{
	if (bPlayerStatsBuilt)
	{
		return;
	}
	if (Content == nullptr)
	{
		// No content yet (a test, the start screen): empty stats, built again once the content is there.
		CachedPlayerStats = FMwActorStats();
		CachedPlayerStats.Level = PlayerCharacter.Level;
		return;
	}
	FString Error;
	if (!MwStats::BuildPlayer(*Content, PlayerCharacter.Race, PlayerCharacter.bFemale,
		PlayerCharacter.Class, PlayerCharacter.Birthsign, CachedPlayerStats, Error))
	{
		UE_LOG(LogMw, Error, TEXT("world state: the player does not build: %s; the default character answers"), *Error);
		const FMwPlayer DefaultCharacter = FMwPlayer::Default();
		if (!MwStats::BuildPlayer(*Content, DefaultCharacter.Race, DefaultCharacter.bFemale,
			DefaultCharacter.Class, DefaultCharacter.Birthsign, CachedPlayerStats, Error))
		{
			UE_LOG(LogMw, Error, TEXT("world state: the default character does not build: %s"), *Error);
			CachedPlayerStats = FMwActorStats();
			CachedPlayerStats.Level = PlayerCharacter.Level;
		}
	}
	bPlayerStatsBuilt = true;
	// A genuine legacy save without serialized stats keeps the level of the character.
	if (PlayerCharacter.Level > 0)
	{
		CachedPlayerStats.Level = PlayerCharacter.Level;
	}
}

void UMwWorldState::SetPlayerStats(const FMwActorStats& Stats)
{
	CachedPlayerStats = Stats;
	bPlayerStatsBuilt = true;
	// Recover mismatched saves: the character level follows the serialized stats.
	PlayerCharacter.Level = Stats.Level;
}

void UMwWorldState::LevelUpPlayer(const FMwContent& Content)
{
	FMwActorStats& Stats = MutablePlayerStats(&Content);
	MwStats::LevelUp(Content, Stats, PlayerProgress());
	PlayerCharacter.Level = Stats.Level;
}

// The effect id of Levitation (MGEF 10 of Morrowind.esm), the one effect the supported dose carries.
static constexpr int32 MwLevitationEffectId = 10;

bool UMwWorldState::TryDrinkLevitationPotion(const FMwContent& Content, const FString& Id)
{
	if (Id.IsEmpty())
	{
		return false;
	}
	// The canonical key of the content tables is the lower-cased id, the same rule Remove and Has follow.
	const FMwEsmItem* Item = Content.Items.Find(Id.ToLower());
	if (Item == nullptr || !Item->Record.Equals(TEXT("ALCH"), ESearchCase::IgnoreCase))
	{
		return false;
	}
	// The supported dose: exactly one effect, Levitation at self range (Range 0), with a positive duration
	// and a positive, ordered magnitude range. Anything else is unsupported and changes nothing.
	if (Item->Effects.Num() != 1)
	{
		return false;
	}
	const FMwEsmEffect& Effect = Item->Effects[0];
	if (Effect.Effect != MwLevitationEffectId || Effect.Range != 0 || Effect.Duration <= 0
		|| Effect.MagnitudeMin <= 0 || Effect.MagnitudeMax <= 0 || Effect.MagnitudeMax < Effect.MagnitudeMin)
	{
		return false;
	}
	// Consume exactly one, and only now does the dose take hold. Remove already checks ownership and does not
	// mutate on failure. The state holds a single supported dose, so a repeated drink refreshes and replaces
	// the current one.
	if (!Remove(Id))
	{
		return false;
	}
	const float Magnitude = Effect.MagnitudeMin == Effect.MagnitudeMax
		? static_cast<float>(Effect.MagnitudeMin)
		: static_cast<float>(FMath::RandRange(Effect.MagnitudeMin, Effect.MagnitudeMax));
	FMwActorStats& Stats = MutablePlayerStats(&Content);
	Stats.LevitationSeconds = static_cast<float>(Effect.Duration);
	Stats.LevitationMagnitude = Magnitude;
	LogChange(FString::Printf(TEXT("drink %s"), *Id));
	return true;
}

float UMwWorldState::PlayerLevitationMagnitude() const
{
	// The cache only: an unbuilt stats cache answers no dose, and this reader never materializes stats.
	return bPlayerStatsBuilt ? CachedPlayerStats.LevitationMagnitude : 0.f;
}

void UMwWorldState::TickPlayerLevitation(float DeltaSeconds)
{
	// Only an active dose moves; a non-finite or nonpositive delta never grows the remaining seconds.
	if (!bPlayerStatsBuilt || CachedPlayerStats.LevitationSeconds <= 0.f
		|| !FMath::IsFinite(DeltaSeconds) || DeltaSeconds <= 0.f)
	{
		return;
	}
	const float Remaining = CachedPlayerStats.LevitationSeconds - DeltaSeconds;
	if (Remaining <= 0.f)
	{
		// Expired: the seconds clamp to zero and the magnitude goes with them.
		CachedPlayerStats.LevitationSeconds = 0.f;
		CachedPlayerStats.LevitationMagnitude = 0.f;
	}
	else
	{
		CachedPlayerStats.LevitationSeconds = Remaining;
	}
}

// The effect id of Restore Health (MGEF 75 of Morrowind.esm), the one effect the supported dose carries.
static constexpr int32 MwRestoreHealthEffectId = 75;

bool UMwWorldState::TryDrinkRestoreHealthPotion(const FMwContent& Content, const FString& Id)
{
	if (Id.IsEmpty())
	{
		return false;
	}
	// The canonical key of the content tables is the lower-cased id, the same rule Remove and Has follow.
	const FMwEsmItem* Item = Content.Items.Find(Id.ToLower());
	if (Item == nullptr || !Item->Record.Equals(TEXT("ALCH"), ESearchCase::IgnoreCase))
	{
		return false;
	}
	// The supported dose: exactly one effect, Restore Health at self range (Range 0), with a positive
	// duration and a positive, ordered magnitude range. Anything else is unsupported and changes nothing.
	if (Item->Effects.Num() != 1)
	{
		return false;
	}
	const FMwEsmEffect& Effect = Item->Effects[0];
	if (Effect.Effect != MwRestoreHealthEffectId || Effect.Range != 0 || Effect.Duration <= 0
		|| Effect.MagnitudeMin <= 0 || Effect.MagnitudeMax <= 0 || Effect.MagnitudeMax < Effect.MagnitudeMin)
	{
		return false;
	}
	// A dead player cannot drink, and the single active dose is not refreshed: a second drink while one is
	// active is rejected so the potion is not wasted.
	FMwActorStats& Stats = MutablePlayerStats(&Content);
	if (Stats.Health.Current <= 0.f || Stats.RestoreHealthSeconds > 0.f)
	{
		return false;
	}
	// Consume exactly one, and only now does the dose take hold. Remove already checks ownership and does not
	// mutate on failure.
	if (!Remove(Id))
	{
		return false;
	}
	const float Magnitude = Effect.MagnitudeMin == Effect.MagnitudeMax
		? static_cast<float>(Effect.MagnitudeMin)
		: static_cast<float>(FMath::RandRange(Effect.MagnitudeMin, Effect.MagnitudeMax));
	Stats.RestoreHealthSeconds = static_cast<float>(Effect.Duration);
	Stats.RestoreHealthMagnitude = Magnitude;
	LogChange(FString::Printf(TEXT("drink %s"), *Id));
	return true;
}

void UMwWorldState::TickPlayerRestoreHealth(float DeltaSeconds)
{
	// Only an active dose moves; a non-finite or nonpositive delta heals nothing.
	if (!bPlayerStatsBuilt || CachedPlayerStats.RestoreHealthSeconds <= 0.f)
	{
		return;
	}
	// The elapsed seconds clamp to the remaining seconds, so the healing never overshoots the dose.
	const float Elapsed = FMath::IsFinite(DeltaSeconds) && DeltaSeconds > 0.f
		? FMath::Min(DeltaSeconds, CachedPlayerStats.RestoreHealthSeconds)
		: 0.f;
	FMwDynamicStat& Health = CachedPlayerStats.Health;
	// A dose never resurrects: a player at or below zero health loses the active dose and heals nothing more.
	if (Health.Current <= 0.f)
	{
		CachedPlayerStats.RestoreHealthSeconds = 0.f;
		CachedPlayerStats.RestoreHealthMagnitude = 0.f;
		return;
	}
	// The heal only increases while health is below the base, clamped to the base: never a reduction, and no
	// change when health already sits at or above the base.
	if (Health.Current < Health.Base)
	{
		Health.Current = FMath::Min(Health.Current + Elapsed * CachedPlayerStats.RestoreHealthMagnitude, Health.Base);
	}
	const float Remaining = CachedPlayerStats.RestoreHealthSeconds - Elapsed;
	if (Remaining <= 0.f)
	{
		// Expired: the seconds clamp to zero and the magnitude goes with them.
		CachedPlayerStats.RestoreHealthSeconds = 0.f;
		CachedPlayerStats.RestoreHealthMagnitude = 0.f;
	}
	else
	{
		CachedPlayerStats.RestoreHealthSeconds = Remaining;
	}
}

const FMwActorStats& UMwWorldState::PlayerStats(const FMwContent* Content)
{
	RebuildPlayerStats(Content);
	return CachedPlayerStats;
}

FMwActorStats& UMwWorldState::MutablePlayerStats(const FMwContent* Content)
{
	RebuildPlayerStats(Content);
	return CachedPlayerStats;
}

FMwLevelProgress& UMwWorldState::PlayerProgress()
{
	return PlayerProgressTable;
}

bool UMwWorldState::ReadBook(const FMwContent& Content, const FString& BookId, int32& OutSkill, bool& OutLevelUpReady)
{
	OutSkill = -1;
	OutLevelUpReady = false;
	const FMwEsmClass* Class = Content.Classes.Find(Player().Class.ToLower());
	if (Class == nullptr)
	{
		return false;
	}
	return MwGrowth::ReadBook(Content, *Class, BookId, ReadBooks, MutablePlayerStats(&Content), PlayerProgress(), OutSkill, OutLevelUpReady);
}

bool UMwWorldState::ActorStats(const FMwContent& Content, const FString& ActorId, FMwActorStats& Out)
{
	const FMwActorStats* Found = ChangedActorStatsTable.Find(ActorId.ToLower());
	if (Found != nullptr)
	{
		Out = *Found;
		return true;
	}
	FString Error;
	if (MwStats::ForNpc(Content, ActorId, Out, Error))
	{
		return true;
	}
	return MwStats::ForCreature(Content, ActorId, Out, Error);
}

void UMwWorldState::SetActorStats(const FString& ActorId, const FMwActorStats& Stats)
{
	ChangedActorStatsTable.Add(ActorId.ToLower(), Stats);
}

FString UMwWorldState::CombatRefKey(const FString& CellKey, uint32 RefNum, const FString& BaseId) const
{
	// A travelled follower keeps the same combat identity even after a legitimate door move: the
	// record is keyed by the origin cell, not by the cell the actor currently stands in.
	const FMwActorFollow* Follow = ActorFollows.FindByPredicate([&CellKey, RefNum, &BaseId](const FMwActorFollow& Other)
		{ return Other.RefNum == RefNum && Other.BaseId.Equals(BaseId, ESearchCase::IgnoreCase)
			&& Other.CurrentCell.Equals(CellKey, ESearchCase::IgnoreCase); });
	const FString& CombatCellKey = Follow != nullptr ? Follow->OriginCell : CellKey;
	return FString::Printf(TEXT("combat|%s|%u|%s"), *CombatCellKey.ToLower(), RefNum, *BaseId.ToLower());
}

bool UMwWorldState::ActorCombatStats(const FMwContent& Content, const FString& CellKey, uint32 RefNum,
	const FString& BaseId, FMwActorStats& Out)
{
	if (RefNum != 0 && !BaseId.IsEmpty())
	{
		if (const FMwActorStats* Found = ChangedActorStatsTable.Find(CombatRefKey(CellKey, RefNum, BaseId)))
		{
			Out = *Found;
			return true;
		}
	}
	// No per-ref record: the stats of the base record, the same fallback ActorStats already has.
	return ActorStats(Content, BaseId, Out);
}

bool UMwWorldState::ApplyActorCombatDamage(const FMwContent& Content, const FString& CellKey, uint32 RefNum,
	const FString& BaseId, float Damage, float& OutHealth, bool& bOutKilled, const FString& WeaponId)
{
	OutHealth = 0.f;
	bOutKilled = false;
	if (RefNum == 0 || BaseId.IsEmpty() || !FMath::IsFinite(Damage) || Damage <= 0.f)
	{
		return false;
	}
	FMwActorStats Stats;
	if (!ActorCombatStats(Content, CellKey, RefNum, BaseId, Stats))
	{
		return false;
	}
	const float Before = Stats.Health.Current;
	if (Before <= 0.f)
	{
		// Already dead: a hit on a corpse is not a real transition.
		return false;
	}
	Stats.Health.Current = FMath::Max(0.f, Before - Damage);
	// The runtime half of OpenMW HitOnMe: remember the item that struck, lower-cased, empty for an unarmed hit.
	Stats.CombatLastHitItem = WeaponId.ToLower();
	if (Stats.Health.Current > 0.f)
	{
		// A living actor actually hit by the player may retaliate: the combat override of the record says
		// "forced toward the player" until a script or the pursuit rules change it. Pursuit does not read
		// the override yet, so no behavior changes here.
		Stats.ScriptCombat = 1;
	}
	// Only the per-ref record is written; the base record stats stay as they are.
	if (Stats.Health.Current <= 0.f)
	{
		CommitActorDeath(Stats, BaseId);
	}
	ChangedActorStatsTable.Add(CombatRefKey(CellKey, RefNum, BaseId), Stats);
	OutHealth = Stats.Health.Current;
	if (Stats.Health.Current <= 0.f)
	{
		bOutKilled = true;
	}
	return true;
}

void UMwWorldState::CommitActorDeath(FMwActorStats& Stats, const FString& BaseId)
{
	// The one transition that kills: keep the death notification pending in the record until
	// ConsumeActorCombatDeath takes it, so it survives a save/load, and bump the dead count of the
	// base id exactly once (Function_Dead of the dialogue filter).
	Stats.bCombatDeathPending = true;
	const int32 Count = NpcDeadCount(BaseId);
	if (Count < TNumericLimits<int32>::Max())
	{
		SetNpcDead(BaseId, Count + 1);
	}
}

bool UMwWorldState::ScriptPlacedActorStat(const FMwContent& Content, const FString& CellKey, uint32 RefNum,
	const FString& BaseId, const FString& Stat, EMwStatOp Op, float Input, float& Out)
{
	Out = 0.f;
	if (RefNum == 0 || BaseId.IsEmpty())
	{
		return false;
	}
	FMwActorStats Stats;
	if (!ActorCombatStats(Content, CellKey, RefNum, BaseId, Stats))
	{
		return false;
	}
	const bool bHealth = Stat.Equals(TEXT("health"), ESearchCase::IgnoreCase);
	const float Before = Stats.Health.Current;
	if (!MwStats::ScriptStat(Content, Stats, Stat, Op, Input, Out))
	{
		return false;
	}
	// Get and GetRatio answer; they write nothing.
	if (Op == EMwStatOp::Get || Op == EMwStatOp::GetRatio)
	{
		return true;
	}
	// A mutation: save the changed stats under the same per-ref combat key a hit writes.
	if (bHealth && Before > 0.f && Stats.Health.Current <= 0.f)
	{
		// The same one death transition a killing hit commits: the pending notification and the
		// exactly-once bump of the dead count. A scripted change is not a weapon hit, so no
		// last-hit item is stored.
		CommitActorDeath(Stats, BaseId);
	}
	ChangedActorStatsTable.Add(CombatRefKey(CellKey, RefNum, BaseId), Stats);
	return true;
}

bool UMwWorldState::SetPlacedActorCombatAi(const FMwContent& Content, const FString& CellKey, uint32 RefNum,
	const FString& BaseId, TOptional<int8> Fight, TOptional<int8> Combat)
{
	if (RefNum == 0 || BaseId.IsEmpty())
	{
		return false;
	}
	if (Fight.IsSet() && Fight.GetValue() != -1 && (Fight.GetValue() < 0 || Fight.GetValue() > 100))
	{
		return false;
	}
	if (Combat.IsSet() && (Combat.GetValue() < -1 || Combat.GetValue() > 1))
	{
		return false;
	}
	if (!Fight.IsSet() && !Combat.IsSet())
	{
		return false;
	}
	FMwActorStats Stats;
	if (!ActorCombatStats(Content, CellKey, RefNum, BaseId, Stats))
	{
		return false;
	}
	// The rest of the record is preserved exactly; only the supplied overrides change.
	if (Fight.IsSet())
	{
		Stats.ScriptFight = Fight.GetValue();
	}
	if (Combat.IsSet())
	{
		Stats.ScriptCombat = Combat.GetValue();
	}
	ChangedActorStatsTable.Add(CombatRefKey(CellKey, RefNum, BaseId), Stats);
	return true;
}

bool UMwWorldState::ConsumeActorCombatDeath(const FString& CellKey, uint32 RefNum, const FString& BaseId)
{
	// Only the stored per-ref record is looked at; no base stats are queried or created here.
	FMwActorStats* Found = ChangedActorStatsTable.Find(CombatRefKey(CellKey, RefNum, BaseId));
	if (Found != nullptr && Found->bCombatDeathPending)
	{
		Found->bCombatDeathPending = false;
		return true;
	}
	return false;
}

bool UMwWorldState::ConsumeActorCombatHit(const FString& CellKey, uint32 RefNum, const FString& BaseId,
	const FString& WeaponId)
{
	// Only the stored per-ref record is looked at; no base stats are queried or created here, and a
	// mismatch leaves the record untouched.
	if (WeaponId.IsEmpty())
	{
		return false;
	}
	FMwActorStats* Found = ChangedActorStatsTable.Find(CombatRefKey(CellKey, RefNum, BaseId));
	if (Found != nullptr && !Found->CombatLastHitItem.IsEmpty()
		&& Found->CombatLastHitItem.Equals(WeaponId.ToLower(), ESearchCase::IgnoreCase))
	{
		Found->CombatLastHitItem.Empty();
		return true;
	}
	return false;
}

/* Runtime step 45 part 1: register or update the follow record of one actor. The identity is the origin cell
   and the reference number - never the current cell, which only says where the actor stands now - so the
   upsert matches on the case-insensitive origin cell and the reference number, and the base id is stored
   lower-cased like every other id of the state. */
bool UMwWorldState::SetActorFollow(const FMwActorFollow& Follow)
{
	if (Follow.OriginCell.IsEmpty() || Follow.BaseId.IsEmpty() || Follow.CurrentCell.IsEmpty()
		|| Follow.RefNum == 0)
	{
		return false;
	}
	/* An indefinite record (the general AiFollow of the player) carries no destination at all: the destination
	   cell stays empty and the destination coordinates zero. An ordinary record keeps the old rule - the empty
	   destination is allowed only for the indefinite kind, never for a following record of its own. */
	if (Follow.bIndefinite)
	{
		if (!Follow.DestinationCell.IsEmpty() || !Follow.DestinationPosMw.IsNearlyZero())
		{
			return false;
		}
	}
	else if (Follow.bFollowing && Follow.DestinationCell.IsEmpty())
	{
		return false;
	}
	if (!FMath::IsFinite(Follow.CurrentPosMw.X) || !FMath::IsFinite(Follow.CurrentPosMw.Y)
		|| !FMath::IsFinite(Follow.CurrentPosMw.Z) || !FMath::IsFinite(Follow.DestinationPosMw.X)
		|| !FMath::IsFinite(Follow.DestinationPosMw.Y) || !FMath::IsFinite(Follow.DestinationPosMw.Z)
		|| !FMath::IsFinite(Follow.RefScale) || Follow.RefScale <= 0.f || !FMath::IsFinite(Follow.CurrentYawMw))
	{
		return false;
	}
	FMwActorFollow Record = Follow;
	Record.BaseId = Record.BaseId.ToLower();
	FMwActorFollow* Found = ActorFollows.FindByPredicate([&Record](const FMwActorFollow& Other)
		{ return Other.OriginCell.Equals(Record.OriginCell, ESearchCase::IgnoreCase)
			&& Other.RefNum == Record.RefNum; });
	if (Found != nullptr)
	{
		*Found = MoveTemp(Record);
		return true;
	}
	ActorFollows.Add(MoveTemp(Record));
	return true;
}

bool UMwWorldState::KnowsTopic(const FString& Topic) const
{
	return KnownTopicsSet.Contains(Topic.ToLower());
}

void UMwWorldState::LearnTopic(const FString& Topic)
{
	if (!Topic.IsEmpty())
	{
		KnownTopicsSet.Add(Topic.ToLower());
	}
}

int32 UMwWorldState::NpcDisposition(const FString& NpcId, const MwDialogue::FNpcBrief& Npc) const
{
	if (const int32* Found = NpcDispositions.Find(NpcId.ToLower()))
	{
		return *Found;
	}
	return Npc.Disposition;
}

void UMwWorldState::SetNpcDisposition(const FString& NpcId, int32 Disposition)
{
	NpcDispositions.Add(NpcId.ToLower(), Disposition);
}

int32 UMwWorldState::NpcDeadCount(const FString& NpcId) const
{
	return DeadNpcs.FindRef(NpcId.ToLower());
}

void UMwWorldState::SetNpcDead(const FString& NpcId, int32 Count)
{
	DeadNpcs.Add(NpcId.ToLower(), Count);
}

// ------------------------------------------------------------------ the reputation and the factions

int32 UMwWorldState::Reputation(const FString& RefId) const
{
	const int32* Found = Reputations.Find(RefId.ToLower());
	return Found != nullptr ? *Found : 0;
}

bool UMwWorldState::HasReputation(const FString& RefId) const
{
	return Reputations.Contains(RefId.ToLower());
}

void UMwWorldState::SetReputation(const FString& RefId, int32 Value)
{
	Reputations.Add(RefId.ToLower(), Value);
	LogChange(FString::Printf(TEXT("reputation %s %d"), *RefId.ToLower(), Value));
}

int32 UMwWorldState::PlayerFactionRank(const FString& FactionId) const
{
	const int32* Found = PlayerFactionRankById.Find(FactionId.ToLower());
	return Found != nullptr ? *Found : -1;
}

void UMwWorldState::SetPlayerFactionRank(const FString& FactionId, int32 Rank)
{
	PlayerFactionRankById.Add(FactionId.ToLower(), Rank);
}

int32 UMwWorldState::PlayerFactionRep(const FString& FactionId) const
{
	const int32* Found = PlayerFactionRepById.Find(FactionId.ToLower());
	return Found != nullptr ? *Found : 0;
}

void UMwWorldState::SetPlayerFactionRep(const FString& FactionId, int32 Value)
{
	PlayerFactionRepById.Add(FactionId.ToLower(), Value);
}

void UMwWorldState::SeedPlayerFactions(const FMwPlayer& Character)
{
	if (bPlayerFactionsSeeded)
	{
		// The state is the truth after the first conversation: a script that joined a faction wins.
		return;
	}
	bPlayerFactionsSeeded = true;
	for (const FMwPlayerFaction& Faction : Character.Factions)
	{
		if (!Faction.Id.IsEmpty() && !PlayerFactionRankById.Contains(Faction.Id.ToLower()))
		{
			PlayerFactionRankById.Add(Faction.Id.ToLower(), Faction.Rank);
		}
	}
}

// ------------------------------------------------------------------ the disabled references

bool UMwWorldState::IsDisabled(const FString& RefId) const
{
	return Disabled.Contains(RefId.ToLower());
}

void UMwWorldState::SetDisabled(const FString& RefId, bool bDisabled)
{
	const FString Key = RefId.ToLower();
	if (bDisabled)
	{
		Disabled.Add(Key);
	}
	else
	{
		Disabled.Remove(Key);
	}
	LogChange(FString::Printf(TEXT("%s %s"), bDisabled ? TEXT("disable") : TEXT("enable"), *Key));
}

// ------------------------------------------------------------------ the journal

int32 UMwWorldState::JournalIndex(const FString& Quest) const
{
	return Journal.JournalIndex(Quest);
}

void UMwWorldState::SetJournalIndex(const FString& Quest, int32 Index)
{
	// Journal::setJournalIndex writes what it is handed; the caller of the script instruction only ever moves a
	// quest forward, which is what OpJournal of mwscript_dialogueextensions.cpp does with the index it read.
	if (JournalIndex(Quest) >= Index)
	{
		return;
	}
	Journal.SetJournalIndex(Store.Get(), Quest, Index);
	LogChange(FString::Printf(TEXT("journal %s %d"), *Quest, Index));
}

MwJournal::FAddResult UMwWorldState::AddJournalEntry(const MwDialogue::FStore& Dialogues, const FString& Topic,
														 int32 Index, const FString& Actor,
														 const MwHypertext::FTextVariables* Vars)
{
	// Journal::addEntry (journalimp.cpp:80-107), stamped with the clock of the world at this moment
	// (StampedJournalEntry::makeFromQuest, journalentry.cpp:118-125).
	MwJournal::FDay Day;
	Day.Day = Clock.DaysPassed;
	Day.Month = Clock.Month;
	Day.DayOfMonth = Clock.Day;
	const MwJournal::FAddResult Result = Journal.AddEntry(Dialogues, Topic, Index, Actor, Day, Vars);
	LogChange(FString::Printf(TEXT("journal entry %s %d by %s%s"), *Topic, Index, *Actor,
							  Result.bAdded ? TEXT("") : TEXT(" (not added)")));
	return Result;
}

bool UMwWorldState::AddTopicEntry(const MwDialogue::FStore& Dialogues, const FString& Topic, const FString& InfoId,
								  const FString& ActorName, const MwHypertext::FTextVariables* Vars)
{
	const bool bNew = Journal.AddTopic(Dialogues, Topic, InfoId, ActorName, Vars);
	LogChange(FString::Printf(TEXT("journal topic %s info %s by %s%s"), *Topic, *InfoId, *ActorName,
							  bNew ? TEXT("") : TEXT(" (already heard)")));
	return bNew;
}

void UMwWorldState::SetGameClock(const FMwGameTime& Time)
{
	Clock = Time;
	// TES scripts read the seeded gamehour, day, and month globals for time-sensitive conditions.
	static const FString GameHourId(TEXT("gamehour"));
	static const FString DayId(TEXT("day"));
	static const FString MonthId(TEXT("month"));
	auto MirrorClockGlobal = [this](const FString& Id, double Value)
	{
		if (double* Seeded = GlobalVariables.Find(Id))
		{
			*Seeded = Value;
		}
	};
	MirrorClockGlobal(GameHourId, Clock.Hour);
	MirrorClockGlobal(DayId, Clock.Day);
	MirrorClockGlobal(MonthId, Clock.Month);
}

// ------------------------------------------------------------------ the inventory of an NPC

const TArray<UMwWorldState::FSlot>* UMwWorldState::NpcSlots(const FString& NpcId) const
{
	return NpcInventories.Find(NpcId.ToLower());
}

bool UMwWorldState::SeedNpcInventory(const FString& NpcId, const FMwContent& Content, TArray<FString>& OutLeveled)
{
	const FString Key = NpcId.ToLower();
	if (NpcInventories.Contains(Key))
	{
		return true;
	}
	const FMwEsmNpc* Npc = Content.Npcs.Find(Key);
	if (Npc == nullptr)
	{
		return false;
	}
	// The NPCO lines as the file wrote them (equipment.py parse_npc_inventory keeps the same order). A line may
	// name a leveled list, which is not rolled for a person yet; the negative counts of Morrowind.esm are kept,
	// as Data/MwItems.h keeps them for the weight of a container.
	TArray<FSlot>& Bag = NpcInventories.Add(Key);
	for (const FMwEsmNpcItem& Line : Npc->Inventory)
	{
		if (Line.Id.IsEmpty() || Line.Count == 0)
		{
			continue;
		}
		if (Content.LeveledItems.Contains(Line.Id.ToLower()))
		{
			OutLeveled.AddUnique(Line.Id);
			continue;
		}
		if (FSlot* Slot = FindIn(Bag, Line.Id))
		{
			Slot->Count += Line.Count;
		}
		else
		{
			FSlot New;
			New.Id = Line.Id;
			New.Count = Line.Count;
			Bag.Add(MoveTemp(New));
		}
	}
	return true;
}

int32 UMwWorldState::NpcCount(const FString& NpcId, const FString& Id) const
{
	const TArray<FSlot>* Bag = NpcInventories.Find(NpcId.ToLower());
	if (Bag == nullptr)
	{
		return 0;
	}
	const FSlot* Slot = FindIn(*Bag, Id);
	return Slot != nullptr ? Slot->Count : 0;
}

bool UMwWorldState::NpcGive(const FString& NpcId, const FString& Id, int32 Count)
{
	if (Id.IsEmpty() || Count == 0)
	{
		return false;
	}
	TArray<FSlot>& Bag = NpcInventories.FindOrAdd(NpcId.ToLower());
	if (FSlot* Slot = FindIn(Bag, Id))
	{
		Slot->Count += Count;
	}
	else
	{
		FSlot New;
		New.Id = Id;
		New.Count = Count;
		Bag.Add(MoveTemp(New));
	}
	LogChange(FString::Printf(TEXT("give %s x%d to %s"), *Id, Count, *NpcId));
	return true;
}

bool UMwWorldState::NpcRemove(const FString& NpcId, const FString& Id, int32 Count)
{
	TArray<FSlot>* Bag = NpcInventories.Find(NpcId.ToLower());
	if (Bag == nullptr || Id.IsEmpty() || Count <= 0)
	{
		return false;
	}
	FSlot* Slot = FindIn(*Bag, Id);
	if (Slot == nullptr || Slot->Count < Count)
	{
		return false;
	}
	Slot->Count -= Count;
	if (Slot->Count == 0)
	{
		Bag->RemoveAll([&Id](const FSlot& Other) { return Other.Id.Equals(Id, ESearchCase::IgnoreCase); });
	}
	LogChange(FString::Printf(TEXT("remove %s x%d from %s"), *Id, Count, *NpcId));
	return true;
}

void UMwWorldState::SeedGlobalsFromContent(const FMwContent& Content)
{
	if (!GlobalVariables.IsEmpty())
	{
		return;
	}
	/* The globals of the load order (MWWorld::GlobalVariables::fill): the GLOB records step 11 already read.
		   A short or long global is the integer the record's FLTV stands for - Morrowind.esm writes Day, Month
		   and Year as floats and ThreadsWebspinner as the denormal 1.81e-38, so reading the four bytes as an
		   int would give 1088421888 and 12920880 where the game starts from 7 and 0. The type character of
		   FNAM decides (components/esm/variant.cpp:73-85 maps it to VT_Short, VT_Long and VT_Float, and
		   Variant::setType of the same file keeps an int for the first two; variant.hpp:18 calls VT_Short
		   "stored as a float, kinda"), and the conversion happens once here, at the load - which is why a
		   short global read by a float script is 0.0 and not the denormal the file held. */
		for (const TPair<FString, FMwEsmGlobal>& Pair : Content.Globals)
		{
			GlobalVariables.Add(Pair.Key, Pair.Value.Type == TEXT('f')
				? static_cast<double>(Pair.Value.Value)
				: static_cast<double>(GlobalIntegerFromFloat(Pair.Value.Value)));
		}
		/* Decision 1 of docs/design/2026-10-23-runtime-step25-object-scripts-design.md: the game starts the way
		   OpenMW starts a new game that skips character generation - the `bypass` branch of
		   mwworld_worldimp.cpp:230-236, `mGlobalVariables["chargenstate"].setInteger(-1)`; without bypass the same
		   place writes 1. `Main` (mwscript_globalscripts.cpp:203-208 starts it every game) then does not start
		   CharGen and Startup, and CharGenDisable - `if ( CharGenState >= 0 ) return else disable` - disables the
		   objects it is on. */
		SetGlobal(TEXT("chargenstate"), -1.0);
		bCharGenStateSeeded = true;
	UE_LOG(LogMw, Display, TEXT("globals: %d of the load order, random100=%.0f chargenstate=%.0f"),
		GlobalVariables.Num(), Global(TEXT("random100"), 0.0), Global(TEXT("chargenstate"), 0.0));
}

const MwDialogue::FStore* UMwWorldState::DialogueStore(const FMwContent& Content, FString& Error)
{
	if (Store.IsValid())
	{
		/* The store is content and survives a Clear of the state (a new game, a load, the next quest of a run),
		 so the early return used to leave the world without the GLOB records Clear emptied. The comment of Clear
		 says the globals come back from the records: they do, here (the acceptance of S6 compared the dump of a
		 new game with the dump of a start: 3 globals against 143). */
		SeedGlobalsFromContent(Content);
		Error.Reset();
		return Store.Get();
	}
	if (!StoreError.IsEmpty())
	{
		// One attempt per run: a load order that cannot be read is not read again for every window.
		Error = StoreError;
		return nullptr;
	}
	Store = MakeShared<MwDialogue::FStore>();
	if (!MwDialogue::AddContent(*Store, Content, StoreError))
	{
		Store.Reset();
		Error = StoreError;
		return nullptr;
	}
	SeedGlobalsFromContent(Content);
	UE_LOG(LogMw, Display, TEXT("dialogue store: files=%d topics=%d infos=%d"), Content.Files.Num(),
		   Store->Topics.Num(), Store->Counts.FindRef(TEXT("info")));
	Error.Reset();
	return Store.Get();
}

// ------------------------------------------------------------------ the globals and the locals of a script

FMwScriptWorld* UMwWorldState::ScriptFrameWorld(const FMwContent& Content, FString& Error)
{
	if (FrameWorld)
	{
		Error.Reset();
		return FrameWorld.Get();
	}
	/* The dialogue store comes with it: a script that writes the journal (treestumpScript, the stump of the
	   ring) needs the INFOs that identify an entry, and building the store is also what seeds the globals -
	   including CharGenState, which has to hold -1 before the first frame (decision 1). */
	FString Err;
	const MwDialogue::FStore* StorePtr = DialogueStore(Content, Err);
	if (StorePtr == nullptr)
	{
		Error = Err;
		return nullptr;
	}
	FrameWorld = MakeUnique<FMwScriptWorld>(*this, Content, StorePtr);
	/* Portion 4 of step 25: the action log of the frame world is what the frame tests compare with the Python
	   reference; the game reads none of it, and a hundred entries a frame - each built of quoted texts and
	   printed numbers - were part of the frame time. `mw.script_notes 1` asks for the lines back. */
	FrameWorld->SetLogNotes(false);
	FrameWorld->AddStartup();
	Error.Reset();
	return FrameWorld.Get();
}

double UMwWorldState::Global(const FString& Id, double Default) const
{
	if (const double* Found = GlobalVariables.Find(Id.ToLower()))
	{
		return *Found;
	}
	return Default;
}

void UMwWorldState::SetGlobal(const FString& Id, double Value)
{
	GlobalVariables.Add(Id.ToLower(), Value);
}

void UMwWorldState::RollRandom100()
{
	const int32 Fixed = GMwRandom100.GetValueOnGameThread();
	SetGlobal(TEXT("random100"), Fixed >= 0 && Fixed <= 99 ? static_cast<double>(Fixed)
															: static_cast<double>(FMath::RandRange(0, 99)));
}

TSharedPtr<TMap<FString, double>> UMwWorldState::MutableScriptLocals(const FString& RefId)
{
	// The map of one reference is shared, not copied: the session of a conversation points at it, and a result
	// script of stage 5 writes the same one.
	TSharedPtr<TMap<FString, double>>& Row = RefScriptLocals.FindOrAdd(RefId.ToLower());
	if (!Row.IsValid())
	{
		Row = MakeShared<TMap<FString, double>>();
	}
	return Row;
}

const TMap<FString, double>* UMwWorldState::ScriptLocals(const FString& RefId) const
{
	if (const TSharedPtr<TMap<FString, double>>* Row = RefScriptLocals.Find(RefId.ToLower()))
	{
		return Row->Get();
	}
	return nullptr;
}

// ------------------------------------------------------------------ the state after character creation

const FMwStartState& UMwWorldState::StartAfterCharGen()
{
	if (!bStartStateLoaded)
	{
		FString Error;
		StartState = MwStartState::LoadFromRepository(Error);
		bStartStateLoaded = true;
	}
	return StartState;
}

void UMwWorldState::SeedAfterCharGen(const FMwContent* Content)
{
	if (bStartStateSeeded)
	{
		return;
	}
	bStartStateSeeded = true;
	const FMwStartState& State = StartAfterCharGen();
	if (!State.bValid)
	{
		UE_LOG(LogMw, Warning, TEXT("start: no config/start_after_chargen.json: the world starts empty"));
		return;
	}
	for (const FMwStartItem& Item : State.Items)
	{
		Give(Item.Id, Item.Count);
	}
	FString StartStoreError;
	const MwDialogue::FStore* JournalStore =
		Content != nullptr ? DialogueStore(*Content, StartStoreError) : nullptr;
	for (const FMwStartJournal& Entry : State.Journal)
	{
		// The chain wrote the entry as the player's own journal entry (the INFO of the "duties" answer). The
		// store gives the entry its INFO and its text, as Journal::addEntry does.
		if (JournalStore != nullptr)
		{
			AddJournalEntry(*JournalStore, Entry.Quest, Entry.Index, TEXT("player"));
		}
		else
		{
			SetJournalIndex(Entry.Quest, Entry.Index);
			UE_LOG(LogMw, Warning, TEXT("start: no dialogue store: the journal entry %s %d has no text"),
				   *Entry.Quest, Entry.Index);
		}
	}
	for (const TPair<FString, double>& Pair : State.Globals)
	{
		SetGlobal(Pair.Key, Pair.Value);
	}
	/* PCRace is not one number: the global script RaceCheck writes the index of the race of the player (SCPT
	   RaceCheck), so the character of config/player.json decides it. */
	if (const int32* Race = State.RaceValues.Find(PlayerCharacter.Race))
	{
		SetGlobal(TEXT("pcrace"), static_cast<double>(*Race));
	}
	for (const FMwStartLocal& Local : State.Locals)
	{
		// The locals of a reference are keyed by the id of its base record, and their names are lower-cased
		// (FMwScriptWorld::MakeInstance reads them back the same way).
		MutableScriptLocals(Local.Ref)->Add(Local.Name.ToLower(), Local.Value);
	}
	for (const FString& Topic : State.Topics)
	{
		LearnTopic(Topic);
	}
	for (const FString& Ref : State.Disabled)
	{
		SetDisabled(Ref, true);
	}
	UE_LOG(LogMw, Display,
		   TEXT("start: seeded after chargen items=%d journal=%d globals=%d locals=%d topics=%d disabled=%d "
				"chargenstate=%.0f pcrace=%.0f"),
		   State.Items.Num(), State.Journal.Num(), State.Globals.Num(), State.Locals.Num(), State.Topics.Num(),
		   State.Disabled.Num(), Global(TEXT("chargenstate"), 0.0), Global(TEXT("pcrace"), 0.0));
}

/* The reset of a quest batch (runtime step 28 portion 2): everything a conversation or a script wrote is emptied
   and the state of the end of character creation is applied again, so each quest of the set starts from the same
   world. The dialogue store and the parsed scripts are content, not state, and stay. */
void UMwWorldState::ResetToWorldStart(const FMwContent* Content)
{
	Clear();
	bStartStateSeeded = false;
	SeedAfterCharGen(Content);
	/* Runtime step 29: the world is back to the state of a new game, so the startup scripts of the load order run
	   again, as they do when a new game starts. The frame world is not rebuilt here (the parsed scripts are
	   content, not state), so AddStartup is called on the one that exists.
	   Roadmap stage 9 portion S3 (spec 6.2 point 3): a load runs this before it applies the file, and a script the
	   player started after the save is not part of a new game. ResetGlobalScripts takes every description out of
	   GlobalScripts::mScripts first, so after the reset the running scripts and their locals are exactly those of a
	   new game; without it AddStartup only adds to what is already running and the locals of the old run stay. */
	if (FrameWorld.IsValid())
	{
		FrameWorld->ResetGlobalScripts();
		if (Content != nullptr)
		{
			FrameWorld->AddStartup();
		}
	}
	UE_LOG(LogMw, Display, TEXT("start: the world is back to the state of a new game for the next quest"));
}

// ------------------------------------------------------------------ the log

UMwWorldState::FSlot* UMwWorldState::Find(const FString& Id)
{
	return Inventory.FindByPredicate([&](const FSlot& Slot) { return Slot.Id.Equals(Id, ESearchCase::IgnoreCase); });
}

const UMwWorldState::FSlot* UMwWorldState::Find(const FString& Id) const
{
	return Inventory.FindByPredicate([&](const FSlot& Slot) { return Slot.Id.Equals(Id, ESearchCase::IgnoreCase); });
}

void UMwWorldState::AddTo(const FString& Id, int32 Count)
{
	if (FSlot* Slot = Find(Id))
	{
		Slot->Count += Count;
		return;
	}
	FSlot Slot;
	Slot.Id = Id;
	Slot.Count = Count;
	Inventory.Add(MoveTemp(Slot));
}

void UMwWorldState::LogChange(const FString& Line)
{
	Log.Add(Line);
}

namespace
{
	// The gold of the record of a merchant: NPDT gold of an NPC or of a creature.
	int32 RecordGold(const FMwContent& Content, const FString& Lower)
	{
		if (const FMwEsmNpc* Npc = Content.Npcs.Find(Lower))
		{
			return Npc->Gold;
		}
		if (const FMwEsmCreature* Creature = Content.Creatures.Find(Lower))
		{
			return Creature->Gold;
		}
		return 0;
	}
}

void UMwWorldState::RestockMerchant(const FMwContent& Content, const FString& Id)
{
	const FString Lower = Id.ToLower();
	const double Now = GameHoursTotal();
	const FMerchant* Known = Merchants.Find(Lower);
	if (Known != nullptr && !MwTrade::GoldPoolDue(Content, Now, Known->LastRestockHours))
	{
		return;
	}
	FMerchant& Merchant = Merchants.FindOrAdd(Lower);
	Merchant.Gold = RecordGold(Content, Lower);
	Merchant.LastRestockHours = Now;
	// ContainerStore::restock of the carried items: the lines of the record with a negative count.
	const FMwEsmNpc* Npc = Content.Npcs.Find(Lower);
	if (Npc != nullptr && !NpcInventories.Contains(Lower))
	{
		TArray<FString> Leveled;
		SeedNpcInventory(Lower, Content, Leveled);
	}
	if (Npc != nullptr && NpcInventories.Contains(Lower))
	{
		TArray<FMwTradeSlot> Current;
		for (const FSlot& Slot : NpcInventories[Lower])
		{
			Current.Add({ Slot.Id, Slot.Count });
		}
		TArray<FSlot> Restocked;
		for (const FMwTradeSlot& Slot : MwTrade::RestockSlots(Npc->Inventory, Current))
		{
			FSlot Out;
			Out.Id = Slot.Id;
			Out.Count = Slot.Count;
			Restocked.Add(Out);
		}
		NpcInventories[Lower] = Restocked;
	}
	UE_LOG(LogMw, Display, TEXT("merchant %s restocked: gold %d at hour %.2f"), *Lower, Merchant.Gold, Now);
}

int32 UMwWorldState::MerchantGold(const FMwContent& Content, const FString& Id) const
{
	const FString Lower = Id.ToLower();
	const FMerchant* Merchant = Merchants.Find(Lower);
	return Merchant != nullptr ? Merchant->Gold : RecordGold(Content, Lower);
}

void UMwWorldState::SetMerchantGold(const FMwContent& Content, const FString& Id, int32 Gold)
{
	const FString Lower = Id.ToLower();
	FMerchant* Merchant = Merchants.Find(Lower);
	if (Merchant == nullptr)
	{
		Merchant = &Merchants.Add(Lower);
		Merchant->Gold = RecordGold(Content, Lower);
		Merchant->LastRestockHours = GameHoursTotal();
	}
	Merchant->Gold = FMath::Max(0, Gold);
}
