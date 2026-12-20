#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Data/MwActorFollow.h"
#include "Data/MwContent.h"
#include "Data/MwDialogue.h"
#include "Data/MwEquipment.h"
#include "Data/MwGameTime.h"
#include "Data/MwGrowth.h"
#include "Data/MwHypertext.h"
#include "Data/MwItems.h"
#include "Data/MwJournal.h"
#include "Data/MwPlayer.h"
#include "Data/MwStartState.h"
#include "Data/MwStats.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "World/MwScriptWorld.h"
#include "MwWorldState.generated.h"

/* The changes the player makes to the world, in one place (spec 4 of the step 22 design): the references that
   have been taken, the contents of the containers that have been opened, and the inventory of the player. The
   save of roadmap stage 9 writes this and nothing else of the world.

   It is a game instance subsystem, so it lives across the map loads of a travel: a taken reference is not
   built again when its cell loads the next time, and a barrel keeps what the player left in it. The contents of
   a container are rolled once, at the first opening, with the generator of the reference (Data/MwItems.h and
   the seed of MwLeveled::ReferenceSeed), which is what makes the same barrel hold the same things; opening it
   twice does not roll again.

   Every change appends one line to the log, which mw.inv writes to the journal. */
UCLASS()
class UMwWorldState : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	static UMwWorldState* Get(const UWorld* World);

	// The roll of `random100` every frame (see RollRandom100 below).
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// One stack of the inventory of the player.
	struct FSlot
	{
		FString Id;
		int32 Count = 0;
	};

	// One reference the player took. Public because the save format (Data/MwSaveFormat.h) reads it.
	struct FTaken
	{
		FString Cell;
		uint32 RefNum = 0;
		FString Id;
		int32 Count = 0;
	};

	// ------------------------------------------------------------------ the taken references

	/* Take the reference of a cell: it stops being built when the cell loads again, and its item goes to the
	   inventory of the player. `CellKey` is the key of the cell ("x,y" outside, the name inside,
	   MwLeveled::CellKey) and `RefNum` the FRMR number of the reference. False when it is already taken. */
	bool Take(const FString& CellKey, uint32 RefNum, const FString& BaseId, int32 Count = 1);
	bool IsTaken(const FString& CellKey, uint32 RefNum) const;
	int32 TakenCount() const { return Taken.Num(); }
	// "<cell> <refnum> <id>" of every taken reference, in the order they were taken.
	TArray<FString> TakenLines() const;

	// ------------------------------------------------------------------ the containers

	/* The contents of a container reference: rolled at the first opening with the generator of the reference and
	   kept from then on; the same call returns the same contents. Null when the content has no CONT record for
	   the base id. */
	const MwItems::FContents* OpenContainer(const FString& CellKey, uint32 RefNum, const FString& BaseId,
											const FMwContent& Content);
	/* The loot of a defeated actor reference (-MWCombatPilot): the NPCO inventory of its NPC_ or CREA record,
	   rolled by the leveled item rule at the level of the player and kept under the same Containers map key as a
	   container, so the contents and the transfers survive a save/load with no new format. An actor with no
	   inventory record still opens, with empty contents. False when the reference is not a dead actor: a zero
	   reference number, an empty cell key or base id, stats that do not build, or health above zero. */
	bool OpenActorCorpse(const FString& CellKey, uint32 RefNum, const FString& BaseId, const FMwContent& Content);
	// The contents of a container that has been opened, or null while it has not.
	const MwItems::FContents* ContainerContents(const FString& CellKey, uint32 RefNum) const;
	bool IsOpened(const FString& CellKey, uint32 RefNum) const { return Containers.Contains(Key(CellKey, RefNum)); }

	// Move a stack between the player and an opened container. Both answer false when the move is not
	// possible - the container is not open, the id is not in it, or there are not enough of it.
	bool Put(const FString& CellKey, uint32 RefNum, const FString& Id, int32 Count = 1);
	bool TakeFrom(const FString& CellKey, uint32 RefNum, const FString& Id, int32 Count = 1);
	// Every stack of an opened container to the player ("Take all" of the container window).
	bool TakeAllFrom(const FString& CellKey, uint32 RefNum);

	// ------------------------------------------------------------------ the inventory of the player

	// Add to the inventory (mw.give) and take out of it; Remove answers false when there is not enough.
	bool Give(const FString& Id, int32 Count = 1);
	bool Remove(const FString& Id, int32 Count = 1);

	// The count of an id, 0 when the player carries none of it.
	int32 Count(const FString& Id) const;
	bool Has(const FString& Id, int32 Need = 1) const { return Count(Id) >= Need; }
	// The stacks, in the order of the first add of each id.
	const TArray<FSlot>& Slots() const { return Inventory; }
	int32 SlotCount() const { return Inventory.Num(); }
	// The weight of the inventory (ContainerStore::getWeight over the stacks of the player).
	double TotalWeight(const FMwContent& Content) const;

	// ------------------------------------------------------------------ the equipment of the player
	/* Runtime step 45: what the player wears and carries, the foundation of the weapon attacks and of the
	   equipment-driven scripts. One row per (slot, item): a weapon goes to MwEquipment::SlotCarriedRight, a
	   wearable to the first free slot of MwEquipment::ItemSlots (a ring names two slots and takes both). The
	   inventory is the source of truth: equipping needs a positive stack, and Remove clears the rows of a
	   stack that runs out. No serialization, UI or gameplay reads this yet. */
	struct FPlayerEquipSlot
	{
		FString Slot;
		FString ItemId;
	};
	// Every equipment row, in the order it was added.
	const TArray<FPlayerEquipSlot>& PlayerEquipSlots() const { return PlayerEquipment; }
	// The item id in a slot, or empty when the slot is free.
	FString EquippedPlayerItem(const FString& Slot) const;
	// Whether any row holds that item id (case-insensitive).
	bool IsPlayerItemEquipped(const FString& ItemId) const;
	/* Equip or unequip `ItemId`: true when the equipment state changed. Equipping needs a positive stack
	   (Has) and a record in the content - a WEAP item to CarriedRight, a CLOT or ARMO to its first free
	   ItemSlots slot, or its first slot when all are taken; anything else cannot be equipped. When the item
	   is already equipped, its rows are removed (the stack stays). */
	bool TogglePlayerEquipment(const FMwContent& Content, const FString& ItemId);
	/* Put one equipment row back, for the serializer of a later step: the slot must be a canonical name of
	   MwEquipment::SlotOrder or CarriedRight (case-insensitive), the id must be nonempty and owned by the
	   inventory, and the slot must be free. */
	bool RestorePlayerEquipSlot(const FString& Slot, const FString& Id);

	// ------------------------------------------------------------------ the log

	// One line per change, oldest first.
	const TArray<FString>& Changes() const { return Log; }
	// Everything empty: for a test, and for a new game.
	void Clear();

	// ------------------------------------------------------------------ the player and a conversation

	/* Runtime step 23. The character of config/player.json (Data/MwPlayer.h), read once when the game starts
	   and kept here so the dialogue filter, the %variables of a reply and a later save all ask the same
	   character. Full character creation is roadmap stage 7. */
	const FMwPlayer& Player() const { return PlayerCharacter; }
	void SetPlayer(const FMwPlayer& Character);

	/* Runtime step 41: the statistics of the player, built on the first ask from the character (Race, bFemale,
	   Class, Birthsign) by MwStats::BuildPlayer. The cache rebuilds after a SetPlayer or a Clear. A null
	   Content answers empty statistics with the level of the character. */
	const FMwActorStats& PlayerStats(const FMwContent* Content);
	FMwActorStats& MutablePlayerStats(const FMwContent* Content);
	FMwLevelProgress& PlayerProgress();
	/* Levels the player up (MwStats::LevelUp) and keeps PlayerCharacter.Level in step with the stats. */
	void LevelUpPlayer(const FMwContent& Content);

	/* ------------------------------------------------------------------ the levitation potion dose

	   The one supported magic dose: a drink of an ALCH potion whose entire effect list is a single
	   self-target Levitation (effect id 10, Range 0) with a positive duration and a positive magnitude
	   range. The state holds a single dose: a repeated drink refreshes and replaces the current one. */
	/* Drink the potion `Id`: false - with nothing changed in the stats or the inventory - when the id is
	   empty, the content has no record for it, the record is not an ALCH, its effects are not exactly one
	   self-target Levitation with a positive duration and a positive magnitude range, or the player owns
	   none of it. On success exactly one is taken out of the inventory (Remove) and the dose takes hold:
	   the duration in seconds and the magnitude, rolled inclusively between the record's minimum and
	   maximum (the exact magnitude when they are equal). */
	bool TryDrinkLevitationPotion(const FMwContent& Content, const FString& Id);
	// The magnitude of the active dose, 0 when there is none. Reads the cache only: it never builds the
	// player stats.
	float PlayerLevitationMagnitude() const;
	/* Count the dose down by `DeltaSeconds` (the game-thread tick). Only an active dose moves: the
	   remaining seconds never grow, and when the last second runs out both the seconds and the magnitude
	   go back to zero. */
	void TickPlayerLevitation(float DeltaSeconds);

	/* ------------------------------------------------------------------ the Restore Health potion dose

	   The one supported magic recovery dose: a drink of an ALCH potion whose entire effect list is a single
	   self-target Restore Health (effect id 75, Range 0) with a positive duration and a positive magnitude
	   range. The state holds a single dose: a second drink while the dose is active is rejected, not wasted
	   on a refresh. */
	/* Drink the potion `Id`: false - with nothing changed in the stats or the inventory - when the id is
	   empty, the content has no record for it, the record is not an ALCH, its effects are not exactly one
	   self-target Restore Health with a positive duration and a positive magnitude range, the player is not
	   alive (Health.Current of 0 or less), a dose is already active, or the player owns none of it. On
	   success exactly one is taken out of the inventory (Remove) and the dose takes hold: the duration in
	   seconds and the health per second, rolled inclusively between the record's minimum and maximum (the
	   exact magnitude when they are equal). */
	bool TryDrinkRestoreHealthPotion(const FMwContent& Content, const FString& Id);
	/* Count the dose down by `DeltaSeconds` (the game-thread tick), healing the player `Elapsed * magnitude`
	   current health, clamped to the base (never a resurrection and never a reduction). Only an active dose
	   moves: the elapsed seconds clamp to the remaining seconds, and when the last second runs out both the
	   seconds and the magnitude go back to zero. */
	void TickPlayerRestoreHealth(float DeltaSeconds);
	/* The statistics of one actor (a person or a creature): the changed value of the state first (the key is the
	   id in the lower case), then MwStats::ForNpc and MwStats::ForCreature. False when neither builds. */
	bool ActorStats(const FMwContent& Content, const FString& ActorId, FMwActorStats& Out);
	void SetActorStats(const FString& ActorId, const FMwActorStats& Stats);

	/* ------------------------------------------------------------------ the combat stats of one placed reference
	   (the first slice of the generic runtime combat)

	   The damage and the death of one placed reference, kept per reference and not per base id: two placed
	   copies of the same creature do not share their health. The record lives in the same table the save of
	   roadmap stage 9 writes verbatim (ChangedActorStats below), under a reserved key prefix that no script
	   id can collide with: "combat|" + the lower-cased cell key + "|" + the reference number + "|" + the
	   lower-cased base id. The prefix is reserved for these records alone; the base-id records of
	   SetActorStats keep their plain lower-cased id keys. */
	// The stats of one placed reference: its per-ref record when combat has touched it, else the base record
	// stats ActorStats builds (the normal base id stats). False when neither builds.
	bool ActorCombatStats(const FMwContent& Content, const FString& CellKey, uint32 RefNum, const FString& BaseId,
		FMwActorStats& Out);
	/* Take `Damage` off the current health of one placed reference and keep the result in its per-ref record.
	   False when the call is not a real hit: an empty base id, a zero reference number, a nonfinite or
	   nonpositive damage, or a reference already dead (Health.Current of its stats is 0 or less). On success
	   OutHealth is the new current health, clamped to zero, and bOutKilled is true exactly when the hit took
	   the reference from above zero to zero - the one transition that also bumps the dead count of the base id
	   (SetNpcDead, Function_Dead of the dialogue filter). The per-ref record is the only thing written: the
	   base record stats of SetActorStats are left alone. Another worker can query the dead state by asking
	   ActorCombatStats and testing Health.Current. WeaponId is the lower-cased id of the item that struck
	   (empty for an unarmed hit); it is kept in the record as CombatLastHitItem, the runtime half of
	   OpenMW HitOnMe. */
	bool ApplyActorCombatDamage(const FMwContent& Content, const FString& CellKey, uint32 RefNum,
		const FString& BaseId, float Damage, float& OutHealth, bool& bOutKilled,
		const FString& WeaponId = FString());
	/* Take back the pending death notification of one placed reference (the second slice of the generic runtime
	   combat). True exactly once per killing hit: the per-ref record's bCombatDeathPending is set by the hit that
	   takes the reference from above zero health to zero, saved with the record, and cleared here when the
	   notification is taken. False when no record or no pending notification. The base record stats are neither
	   queried nor created here. */
	bool ConsumeActorCombatDeath(const FString& CellKey, uint32 RefNum, const FString& BaseId);
	/* Take back the last-hit item of one placed reference (the runtime half of OpenMW HitOnMe). True exactly
	   once per matching hit: the per-ref record's CombatLastHitItem is set by ApplyActorCombatDamage and
	   cleared here when WeaponId is nonempty and matches it case-insensitively. An empty WeaponId matches
	   nothing. False when no record, no stored item or no match; the record is left untouched on every
	   mismatch. */
	bool ConsumeActorCombatHit(const FString& CellKey, uint32 RefNum, const FString& BaseId, const FString& WeaponId);
	/* The script combat overrides of one placed reference (OpenMW mFight/mCombat), kept in the per-ref combat
	   record: Fight is the fight percentage a script set (-1 means the natural value, 0..100 the percentage),
	   Combat the combat override (0 natural, 1 forced toward the player, -1 stop). The stats come from
	   ActorCombatStats - the per-ref record when combat has touched the reference, else the base record stats -
	   the rest of the record is preserved exactly, and only the supplied values are changed before the record
	   is written back under the same per-ref combat key ApplyActorCombatDamage writes. False when the identity
	   is not a real one (a zero reference number or an empty base id), when a supplied value is out of range
	   (Fight outside -1 or 0..100, Combat outside -1..1), when the stats do not build, or when neither value
	   is supplied. Pursuit does not read the overrides yet: nothing changes behavior until a later task. */
	bool SetPlacedActorCombatAi(const FMwContent& Content, const FString& CellKey, uint32 RefNum,
		const FString& BaseId, TOptional<int8> Fight, TOptional<int8> Combat);
	/* The script stat reads and writes of one placed reference (GetHealth, SetHealth, ModCurrentHealth and the
	   same for every attribute, skill and level): the stats come from ActorCombatStats - the per-ref combat
	   record when combat has touched the reference, else the base record stats - and the change goes through
	   MwStats::ScriptStat. Get and GetRatio write nothing. A mutation saves the changed stats under the same
	   per-ref combat key ApplyActorCombatDamage writes, and a real transition of the health from above zero to
	   zero or below sets the same pending death notification and bumps the dead count of the base id exactly
	   once, the way a killing hit does; a scripted change is not a weapon hit, so no last-hit item is stored.
	   False when the identity is not a real one (a zero reference number or an empty base id), when the stats
	   do not build, or when the stat name or the op is not one the scripts have. */
	bool ScriptPlacedActorStat(const FMwContent& Content, const FString& CellKey, uint32 RefNum, const FString& BaseId,
		const FString& Stat, EMwStatOp Op, float Input, float& Out);
	// The changed values, for the save of roadmap stage 9 (T5).
	const TMap<FString, FMwActorStats>& ChangedActorStats() const { return ChangedActorStatsTable; }

	/* ------------------------------------------------------------------ the actors that follow the player
	   (runtime step 45, part 1)

	   The in-memory follow records of the actors that travel with the player across cells
	   (Data/MwActorFollow.h). The identity of a record is its origin cell and its reference number, never its
	   current cell: an actor keeps its record when it moves, and CurrentCell only says where it stands now.
	   There is no runtime AI here and no save serializer yet - the movement owner on the game thread reads the
	   records and writes them back through the mutable accessor. */
	// Every follow record, in the order the actors were first registered.
	const TArray<FMwActorFollow>& ActorFollowRecords() const { return ActorFollows; }
	/* The records for the single game-thread movement owner, which moves the actors and updates their cells and
	   positions in place. */
	TArray<FMwActorFollow>& MutableActorFollowRecords() { return ActorFollows; }
	/* Register or update the follow record of one actor. False when the record is not a real one: an empty
	   origin cell, base id or current cell, an empty destination cell, a zero reference number, or a placement
	   that is not finite (the current or destination position, the scale or the yaw). On success the base id is
	   stored lower-cased and the record is upserted by the case-insensitive origin cell and the reference
	   number: an existing record is updated in place, a new one is appended. */
	bool SetActorFollow(const FMwActorFollow& Follow);
	// The save (T5): whether the stats of the player were built, the stats as they are, the progress, and the
	// stats a loaded slot puts back (marked built, so they are not rebuilt from the character).
	bool HasPlayerStats() const { return bPlayerStatsBuilt; }
	const FMwActorStats& CachedStats() const { return CachedPlayerStats; }
	const FMwLevelProgress& LevelProgress() const { return PlayerProgressTable; }
	void SetPlayerStats(const FMwActorStats& Stats);

	/* Runtime step 42: what the growth of the player keeps between frames and saves - the seconds of running and
	   swimming that did not make a whole use of Athletics yet (character.cpp mSecondsOfRunning) and the skill books
	   already read (NpcStats::flagAsUsed), by the lower-case id of the BOOK record. Clear empties both. */
	FMwMoveCounters& PlayerMoveCounters() { return MoveCounters; }
	const FMwMoveCounters& PlayerMoveCounters() const { return MoveCounters; }
	TSet<FString>& PlayerReadBooks() { return ReadBooks; }
	const TSet<FString>& PlayerReadBooks() const { return ReadBooks; }
	/* Runtime step 42: the player reads a book (mwclass_book ActionRead): MwGrowth::ReadBook with the class of the
	   player, the stats, the level progress and the books already read. OutSkill is the skill that went up (-1 for
	   none); true when it went up. */
	bool ReadBook(const FMwContent& Content, const FString& BookId, int32& OutSkill, bool& OutLevelUpReady);

	/* The topics the player knows, keyed by their lower-cased id (DialogueManager::mKnownTopics). They stay
	   between conversations: a topic an answer mentioned is still known when the same NPC is asked again. */
	bool KnowsTopic(const FString& Topic) const;
	void LearnTopic(const FString& Topic);
	const TSet<FString>& KnownTopics() const { return KnownTopicsSet; }
	// The conversation changes this set in place: it is the memory of the player, not of one session.
	TSet<FString>& MutableKnownTopics() { return KnownTopicsSet; }

	/* The disposition of an NPC the dialogue filter asks about: the base disposition of its NPC_ record until
	   persuasion, spells and the result scripts of roadmap stage 5 change it.

	   This is the **base** disposition of OpenMW (`NpcStats::mDisposition`), and it is not clamped:
	   `NpcStats::setBaseDisposition` of mwmechanics_npcstats.cpp:31-39 stores the number it is handed, and
	   `OpModDisposition`/`OpSetDisposition` of mwscript_statsextensions.cpp:699-733 only add or set it, for an
	   NPC. The clamp of `std::clamp(mOriginalDisposition + mPermanentDispositionChange, -zero, 100 - zero)`
	   belongs to `DialogueManager::goodbyeSelected` (dialoguemanagerimp.cpp:450-467) and to the derived value
	   the bar of the window shows (gui/dialogue.cpp:741-742 asks the mechanics manager), not to a script. */
	int32 NpcDisposition(const FString& NpcId, const MwDialogue::FNpcBrief& Npc) const;
	void SetNpcDisposition(const FString& NpcId, int32 Disposition);

	/* Runtime step 28 portion 2: Function_Dead of filter.cpp:301-303 asks `MechanicsManager::countDeaths(name)`,
	   the number of references of that name the world holds as dead. The state has no combat and no corpse, so the
	   number lives here: a route that needs an INFO whose condition is `dead >= <name>` hands the count over the
	   same way it hands a disposition. */
	int32 NpcDeadCount(const FString& NpcId) const;
	void SetNpcDead(const FString& NpcId, int32 Count);
	// The whole table, for the filter of a conversation.
	const TMap<FString, int32>& DeadReferences() const { return DeadNpcs; }

	/* ------------------------------------------------------------------ the reputation and the factions (runtime step 24 portion 4)

	   `ModReputation` moves the reputation of the reference it runs on - the actor of the dialogue, or the
	   one an explicit reference names - and `ModPCFacRep`, `PCRaiseRank` and `PCJoinFaction` move what the
	   player is in. OpenMW keeps both in the NpcStats of the reference (`mReputation`, `mFactionRank`,
	   `mFactionReputation` of mwmechanics_npcstats.cpp:80-156); here the reputation is keyed by the id of
	   the reference, `player` among them, and the ranks and the reputations of the factions belong to the
	   player alone.

	   The factions of config/player.json are the **start** value: `SeedPlayerFactions` writes them once, at
	   the first conversation, and after that the state here is the truth the dialogue filter reads. */
	// The reputation of one reference ("player" for the player); 0 for a reference never touched.
	int32 Reputation(const FString& RefId) const;
	// Whether a script has moved the reputation of that reference at all (the NPDT record else).
	bool HasReputation(const FString& RefId) const;
	void SetReputation(const FString& RefId, int32 Value);
	// The rank of the player in a faction, -1 when it belongs to none (NpcStats::mFactionRank has no entry).
	int32 PlayerFactionRank(const FString& FactionId) const;
	void SetPlayerFactionRank(const FString& FactionId, int32 Rank);
	const TMap<FString, int32>& PlayerFactionRanks() const { return PlayerFactionRankById; }
	// The faction reputation of the player, 0 for a faction it has none for.
	int32 PlayerFactionRep(const FString& FactionId) const;
	void SetPlayerFactionRep(const FString& FactionId, int32 Value);
	/* The factions of the character of config/player.json, once: the rank the file gives each is the start
	   value, and a script that joins, raises or moves a faction afterwards wins. */
	void SeedPlayerFactions(const FMwPlayer& Character);

	/* ------------------------------------------------------------------ the disabled references

	   `Enable` and `Disable` of mwscript_miscextensions.cpp:170-190 over `World::enable` and
	   `World::disable` (mwworld_worldimp.cpp:830-895), which set `RefData::mEnabled`. The flag is kept per
	   reference id - the id a script names, which is also the id of the built component - and a cell built
	   later honours it: the loader asks `IsDisabled` for every reference it is about to build. */
	bool IsDisabled(const FString& RefId) const;
	void SetDisabled(const FString& RefId, bool bDisabled);
	const TSet<FString>& DisabledRefs() const { return Disabled; }

	/* ------------------------------------------------------------------ the journal (runtime step 24 portion 3,
	   the model of step 27 portion 1)

	   `MWDialogue::Journal` of OpenMW, in Data/MwJournal.h: the quests the journal knows with the index and the
	   finished flag of `Quest::addEntry` (quest.cpp:60-83) and the QSTN name of `Quest::getName` (quest.cpp:26-38),
	   the stamped entries of `Journal::mJournal` (journalimp.cpp:80-107) and the topic entries of
	   `Journal::addTopic` (journalimp.cpp:124-131). A script moves the index with `Journal <topic> <index>`; the
	   entry itself only exists when an INFO of the journal topic holds that index, which is what the dialogue
	   store says and what the caller of AddJournalEntry has already checked. The entry is stamped with the game
	   clock of step 11 at the moment it is written (StampedJournalEntry::makeFromQuest,
	   journalentry.cpp:118-125). */

	// The index of one quest, 0 for a quest the journal never heard of.
	int32 JournalIndex(const FString& Quest) const;
	// The index of a quest only ever goes up (Journal::setJournalIndex of a quest already further).
	void SetJournalIndex(const FString& Quest, int32 Index);
	/* One entry the journal did not have yet, oldest first. `Dialogues` is the dialogue store of the load order:
	   JournalEntry::idFromIndex finds the INFO of that index, and its response is the text of the entry. The
	   result says whether the entry was added and whether OpenMW would show "#{sJournalEntry}". */
	MwJournal::FAddResult AddJournalEntry(const MwDialogue::FStore& Dialogues, const FString& Topic, int32 Index,
										  const FString& Actor,
										  const MwHypertext::FTextVariables* Vars = nullptr);
	/* The answer an actor gave to a topic of type topic (Journal::addTopic, journalimp.cpp:124-131, called from
	   DialogueManager::executeTopic and questionAnswered - step 27 portion 2). False when the journal already
	   holds an entry of that INFO for that topic. */
	bool AddTopicEntry(const MwDialogue::FStore& Dialogues, const FString& Topic, const FString& InfoId,
					   const FString& ActorName, const MwHypertext::FTextVariables* Vars = nullptr);
	const TArray<MwJournal::FJournalEntry>& JournalEntries() const { return Journal.Entries(); }
	const MwJournal::FJournal& JournalModel() const { return Journal; }
	MwJournal::FJournal& MutableJournalModel() { return Journal; }

	/* The game clock the entries are stamped with (step 11): the game instance pushes FMwEnvironment::Time here
	   every tick, and a test sets it to the day of a scenario. `Day` is the day of the month, `DaysPassed` the
	   day count of the world, which is what the date line of the book shows. */
	void SetGameClock(const FMwGameTime& Time);
	const FMwGameTime& GameClock() const { return Clock; }

	/* ------------------------------------------------------------------ the inventory of an NPC

	   The store of a person a script can add to and take from (`OpAddItem` and `OpRemoveItem` of
	   mwscript_containerextensions.cpp over the ContainerStore of the reference). The stacks start from the
	   NPCO lines of the NPC_ record - the same lines Data/MwEquipment.h dresses the body from - and what the
	   script changes is kept here, by the id of the person. The body itself is not touched: the dressing rule
	   reads the record, and AddItem and RemoveItem do not write it. */
	// The stacks of that person, or null while the world has never been asked for them.
	const TArray<FSlot>* NpcSlots(const FString& NpcId) const;
	int32 NpcCount(const FString& NpcId, const FString& Id) const;
	bool NpcGive(const FString& NpcId, const FString& Id, int32 Count);
	// False when the person does not have that many of it; nothing is taken then.
	bool NpcRemove(const FString& NpcId, const FString& Id, int32 Count);

	/* The NPCO lines of the NPC_ record, the first time anyone asks for that person: the id and the count of
	   every line, in the order of the file. A line that names a leveled list is left out - the lists are not
	   rolled for a person yet (Data/MwLeveled.h has the rule, the store of the lists is in the content) - and
	   its id goes to `OutLeveled`, so the caller can say which people are missing something. False when the
	   content has no NPC_ record of that id; the stacks are kept from then on either way. */
	bool SeedNpcInventory(const FString& NpcId, const FMwContent& Content, TArray<FString>& OutLeveled);

	/* The dialogue store of the load order: the DIAL and INFO records of the files the content read, in that
	   order, built once here and kept for the run of the game (Data/MwDialogue.h AddContent, esmstore.cpp). */
	const MwDialogue::FStore* DialogueStore(const FMwContent& Content, FString& Error);

	/* ------------------------------------------------------------------ the state after character creation
	   (runtime step 26 portion 1)

	   What the CharGen chain of Morrowind.esm leaves when the player walks out of the office of Seyda Neen: the
	   items in the inventory, the journal, the globals, the script locals of the references of the chain, the topics
	   the player knows, and the references the chain leaves disabled. config/start_after_chargen.json holds it with
	   the source of every value (tools/tes3tool/chargen_end.py writes it, tests/test_chargen_end.py checks it).
	   `SeedAfterCharGen` applies it once, before the first frame of scripts and before any cell is built, so the
	   loader already skips the disabled references and the frame scripts read the locals the chain left. */
	const FMwStartState& StartAfterCharGen();
	/* Apply it once. `Content` is the load order: the journal entry the chain leaves is an entry of the journal
	   model, which needs the INFO of its index, so the dialogue store of the content is built here when the
	   caller has not built it yet. */
	void SeedAfterCharGen(const FMwContent* Content = nullptr);
	/* Runtime step 28 portion 2: the world back to that state before every quest of a batch (decision 5): the
	   inventory, the journal, the globals, the locals, the topics, the disabled references and the dispositions a
	   conversation or a script changed are emptied, and config/start_after_chargen.json is applied again. */
	void ResetToWorldStart(const FMwContent* Content = nullptr);

	/* ------------------------------------------------------------------ the frame world of the scripts
	   (runtime step 25 portion 3)

	   One FMwScriptWorld that is also the IFrameWorld of World/MwScriptFrame.h, kept for the run of the game:
	   the global scripts and their locals, the script instances of the references of the loaded cells, the
	   parsed SCPT trees and the roll. The loader of the world runs it once per frame (UMwWorldSubsystem::Tick).

	   It is held here and not in the loader because a travel to an interior destroys the loader of the map and
	   its cells: the scripts of OpenMW go on across a cell change, with the same locals and the same global
	   scripts running. */
	FMwScriptWorld* ScriptFrameWorld(const FMwContent& Content, FString& Error);
	FMwScriptWorld* GetScriptFrameWorld() const { return FrameWorld.Get(); }

	/* ------------------------------------------------------------------ the globals and the locals of a script

	   The global variables of the world (MWWorld::GlobalVariables of OpenMW): the GLOB records of the load order
	   - FMwContent::Globals, the reader step 11 already has - with the value the world has given them since. A
	   short or long global takes the integer its record's float stands for, which is what GlobalVariables::fill
	   makes of the type characters 's' and 'l'. `random100` is one of them: the game rolls it every frame, as
	   OpenMW's world does, and the cvar mw.random100 fixes it for a reproducible test. */
	const TMap<FString, double>& GlobalValues() const { return GlobalVariables; }
	// The value of one global, or Default when the load order has no such GLOB record.
	double Global(const FString& Id, double Default = 0.0) const;
	void SetGlobal(const FString& Id, double Value);
	/* The GLOB records of the load order, put back after a Clear of the state (a new game from the menu, a load,
	   the next quest of a run): the comment of Clear says the globals come back from the records, and
	   DialogueStore is where they do. */
	void SeedGlobalsFromContent(const FMwContent& Content);
	// The roll of `random100` for one frame: 0..99, or the value mw.random100 fixes it to.
	void RollRandom100();

	/* The script locals of one reference (the ESM::PagedLocals of its reference data): what the script of the
	   actor wrote, kept per reference so the result script of roadmap stage 5 can change them and the next
	   conversation with the same person reads them back. The map is shared, never copied: it is the single owner
	   of the locals of that reference, and every reader and every writer goes through it.

	   The key is the id the scripts name the reference by - the id of its base record, lower-cased - which is
	   what the frame world commits under (FMwScriptWorld::CommitLocals with Slot.Ref->BaseId) and what a
	   conversation names the actor by (Filter::testActor compares an ONAM to the ref id of a placed person, the
	   id of its record). The reference number of the cell is NOT the key: it would give one reference two maps,
	   the one the frame scripts write and the one the conversation reads (step 25 portion 4d). The declarations
	   - the names and the types - are data and live in the dialogue store. */
	TSharedPtr<TMap<FString, double>> MutableScriptLocals(const FString& RefId);
	const TMap<FString, double>* ScriptLocals(const FString& RefId) const;

	/* Runtime step 43: the gold pool of a merchant (CreatureStats::mGoldPool) and the game hour of its last restock
	   (mLastRestock), by lower-cased id. A merchant not in the table has the gold of its record and was never
	   restocked. */
	struct FMerchant
	{
		int32 Gold = 0;
		double LastRestockHours = 0.0;
	};
	// The game hours since the start: DaysPassed * 24 + Hour of the clock the game instance pushes.
	double GameHoursTotal() const { return Clock.DaysPassed * 24.0 + Clock.Hour; }
	// DialogueWindow::restock when a conversation starts: once fBarterGoldResetDelay hours passed since the last
	// restock, the pool goes back to the record gold, and the record lines with a negative count are topped up.
	void RestockMerchant(const FMwContent& Content, const FString& Id);
	int32 MerchantGold(const FMwContent& Content, const FString& Id) const;
	void SetMerchantGold(const FMwContent& Content, const FString& Id, int32 Gold);
	const TMap<FString, FMerchant>& MerchantTable() const { return Merchants; }
	void SetMerchant(const FString& Id, const FMerchant& Merchant) { Merchants.Add(Id.ToLower(), Merchant); }

	/* ------------------------------------------------------------------ the save format (roadmap stage 9, portion S1)

	   The readers and the writers Data/MwSaveFormat.h needs: every private field of the state that a save writes
   has one of them, and the test of the forgotten field counts them. A field of the state that is not in this
   list is not in the file. They are inline so the .cpp of the state is not pulled out of the unity grouping of
   the module. */
	const TArray<FTaken>& TakenRefs() const { return Taken; }
	const TMap<FString, MwItems::FContents>& OpenedContainers() const { return Containers; }
	const TMap<FString, int32>& Dispositions() const { return NpcDispositions; }
	const TMap<FString, int32>& ReputationTable() const { return Reputations; }
	const TMap<FString, int32>& FactionReputationTable() const { return PlayerFactionRepById; }
	const TMap<FString, TArray<FSlot>>& NpcInventoryTable() const { return NpcInventories; }
	const TMap<FString, TSharedPtr<TMap<FString, double>>>& ScriptLocalsTable() const { return RefScriptLocals; }
	bool PlayerFactionsSeeded() const { return bPlayerFactionsSeeded; }

	/* They do not log a change and do not roll anything: a load puts the state back the way the file says, it does
	   not play the taking of an item again. */
	void AddTakenRef(const FString& CellKey, uint32 RefNum, const FString& Id, int32 Count)
	{
		FTaken Ref;
		Ref.Cell = CellKey;
		Ref.RefNum = RefNum;
		Ref.Id = Id;
		Ref.Count = Count;
		Taken.Add(MoveTemp(Ref));
	}
	void SetContainer(const FString& CellKey, uint32 RefNum, const MwItems::FContents& Contents)
	{
		Containers.Add(Key(CellKey, RefNum), Contents);
	}
	void SetInventorySlots(const TArray<FSlot>& Slots) { Inventory = Slots; }
	void SetNpcSlots(const FString& NpcId, const TArray<FSlot>& Slots) { NpcInventories.Add(NpcId.ToLower(), Slots); }
	void SetPlayerFactionsSeeded(bool bSeeded) { bPlayerFactionsSeeded = bSeeded; }

private:
	static FString Key(const FString& CellKey, uint32 RefNum);
	// The reserved per-ref combat key: "combat|<cell>|<refnum>|<baseid>", cell and base id lower-cased.
	FString CombatRefKey(const FString& CellKey, uint32 RefNum, const FString& BaseId) const;
	// The one death transition both ApplyActorCombatDamage and ScriptPlacedActorStat commit: the pending
	// notification in the record and the exactly-once bump of the dead count of the base id.
	void CommitActorDeath(FMwActorStats& Stats, const FString& BaseId);

	// The stack of an id, or null. The inventory is ordered by the first add of each id.
	FSlot* Find(const FString& Id);
	const FSlot* Find(const FString& Id) const;
	void AddTo(const FString& Id, int32 Count);
	void LogChange(const FString& Line);

	// Runtime step 41: the cache of the player stats, the progress of the player and the changed values
	// of the actors (keyed by the id in the lower case).
	void RebuildPlayerStats(const FMwContent* Content);
	FMwActorStats CachedPlayerStats;
	bool bPlayerStatsBuilt = false;
	FMwLevelProgress PlayerProgressTable;
	FMwMoveCounters MoveCounters;
	TSet<FString> ReadBooks;
	TMap<FString, FMwActorStats> ChangedActorStatsTable;
	// Runtime step 45 part 1: the actors that follow the player across cells, keyed by nothing - the identity
	// is the origin cell and the reference number inside each record.
	TArray<FMwActorFollow> ActorFollows;

	TArray<FTaken> Taken;
	// "<cell>|<refnum>" to the contents rolled at the first opening.
	TMap<FString, MwItems::FContents> Containers;
	TArray<FSlot> Inventory;
	// Runtime step 45: the equipment rows of the player (FPlayerEquipSlot above).
	TArray<FPlayerEquipSlot> PlayerEquipment;
	TArray<FString> Log;

	// Runtime step 23: the character of the player, the topics it knows, the disposition of the people it has
	// changed something for, and the dialogue store of the load order.
	FMwPlayer PlayerCharacter = FMwPlayer::Default();
	TSet<FString> KnownTopicsSet;
	TMap<FString, int32> NpcDispositions;
	// Runtime step 28 portion 2: Function_Dead, the dead references by lower-cased base id.
	TMap<FString, int32> DeadNpcs;
	// Runtime step 24 portion 4: the reputation of every reference a script moved, the factions of the
	// player (rank and reputation), and the references a script disabled.
	TMap<FString, int32> Reputations;
	TMap<FString, int32> PlayerFactionRankById;
	TMap<FString, int32> PlayerFactionRepById;
	bool bPlayerFactionsSeeded = false;
	TSet<FString> Disabled;
	// Runtime step 24 portion 3: the journal, and the store of every person a script has touched.
	MwJournal::FJournal Journal;
	// The game clock of step 11, pushed by the game instance; the stamp of a journal entry.
	FMwGameTime Clock;
	// The lower-cased id of the person to its stacks, in the order of the first line that named one of them.
	TMap<FString, TArray<FSlot>> NpcInventories;
	// Runtime step 43: the merchants whose pool differs from the record (FMerchant above).
	TMap<FString, FMerchant> Merchants;
	TSharedPtr<MwDialogue::FStore> Store;
	FString StoreError;
	// Runtime step 23 portion 3: the globals of the load order and the script locals of the people it talks to.
	TMap<FString, double> GlobalVariables;
	// The shared map keeps the values of one reference alive while a conversation holds a pointer to them.
	TMap<FString, TSharedPtr<TMap<FString, double>>> RefScriptLocals;
	// The frame ticker that rolls random100.
	FTSTicker::FDelegateHandle Random100Ticker;
	// Runtime step 25 portion 3: the world the frame scripts run against.
	TUniquePtr<FMwScriptWorld> FrameWorld;
	// The value of CharGenState the game started with, logged once (decision 1 of the step 25 design).
	bool bCharGenStateSeeded = false;
	// Runtime step 26 portion 1: the state of the end of character creation, read once from config.
	FMwStartState StartState;
	bool bStartStateLoaded = false;
	bool bStartStateSeeded = false;
};
