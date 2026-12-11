// Copyright (c) Morrowind Contributors. See LICENSE.

// The save format of roadmap stage 9, portions S1 and S2: the snapshot of the world, the environment, the player
// and the scripts of the frame world as JSON text, written and read back. Spec docs/design/2026-11-17-runtime-step39-save-design.md sections 2, 3,
// 6.1, 6.2 and 9.
//
// The text is stable: the keys of the maps and the sets are sorted, the arrays keep their order, and a double is
// printed with the shortest decimal that reads back to the same double. Two snapshots of one state are the same
// text, which is what the round-trip test of Tests/MwSaveFormatTest.cpp compares.
//
// S1 writes the format and reads it. Moving the player and `mw.save` / `mw.load` are S3; the menu is S5.
#pragma once

#include "CoreMinimal.h"
#include "Data/MwActorFollow.h"
#include "Data/MwStats.h"
#include "Data/MwDialogue.h"
#include "Data/MwEnvironment.h"
#include "Data/MwGameTime.h"
#include "Data/MwJournal.h"
#include "Data/MwPlayer.h"

class UMwWorldState;
class FMwScriptWorld;
struct FMwContent;

namespace MwSave
{
	// The version of this file format. A file that asks for a newer one is refused (spec 6.2 point 1).
	constexpr int32 FormatVersion = 4;

	// sizeof(UMwWorldState) at the time the format was written. MwSaveFormat.cpp static_asserts on it: a field
	// added to the state changes the size and the build stops with "update the save format". See the test
	// MorrowindUE.Save.FieldGuard.
	// sizeof(UMwWorldState) minus the size of its base UGameInstanceSubsystem: the bytes of the fields the state
	// owns itself. Measured by the test MorrowindUE.Save.FieldGuard.
	constexpr size_t WorldStateFieldSize = 2296;

	// ------------------------------------------------------------------ the pieces of the snapshot

	struct FSlot
	{
		FString Id;
		int32 Count = 0;
	};

	// One reference the player took: the cell key and the FRMR number of the reference (spec 9 point 3).
	struct FTakenRef
	{
		FString Cell;
		uint32 RefNum = 0;
		FString Id;
		int32 Count = 0;
	};

	// One roll of one line of a container, as Data/MwItems.h keeps it.
	struct FRoll
	{
		FString Id;
		int32 Count = 0;
		FString Kind;
		FString Why;
		int32 Depth = 0;
		FString List;
	};

	// A container the player opened, with the contents it rolled at the first opening.
	struct FContainer
	{
		FString Cell;
		uint32 RefNum = 0;
		TArray<FSlot> Items;
		TArray<FRoll> Rolls;
		uint64 Seed = 0;
		uint64 State = 0;
	};

	// One journal entry: the topic, the INFO it came from, its text and who said it.
	struct FEntry
	{
		FString Topic;
		FString InfoId;
		FString Text;
		FString Actor;
	};

	struct FJournalEntry : FEntry
	{
		int32 Day = 0;
		int32 Month = 0;
		int32 DayOfMonth = 0;
	};

	// A quest of the journal: its topic, its index and whether it is finished. Its entries are in journal.entries.
	struct FQuest
	{
		FString Key;
		FString Topic;
		int32 Index = 0;
		bool bFinished = false;
	};

	// A topic the player asked about, with the answers the journal kept for it.
	struct FTopic
	{
		FString Key;
		FString Topic;
		TArray<FEntry> Entries;
	};

	struct FPlayerFaction
	{
		FString Id;
		int32 Rank = 0;
	};

	/* Runtime step 45: one equipment row of the player, as UMwWorldState::FPlayerEquipSlot keeps it: the
	   canonical slot name and the id of the item it holds. */
	struct FPlayerEquipRow
	{
		FString Slot;
		FString ItemId;
	};

	// The character of the player (FMwPlayer of Data/MwPlayer.h).
	struct FPlayerChar
	{
		FString Name;
		FString Race;
		FString Class;
		// Format 2 (runtime step 41); empty in a format 1 file.
		FString Birthsign;
		bool bFemale = false;
		int32 Level = 1;
		TArray<FPlayerFaction> Factions;
	};

	// A map of strings to integers, written sorted by key.
	struct FIntPair
	{
		FString Key;
		int32 Value = 0;
	};

	// A map of strings to doubles, written sorted by key.
	struct FDoublePair
	{
		FString Key;
		double Value = 0.0;
	};

	// The script locals of one reference.
	struct FLocals
	{
		FString Ref;
		TArray<FDoublePair> Values;
	};

	// The inventory of one person, once a script or a conversation has touched it.
	struct FNpcInventory
	{
		FString Id;
		TArray<FSlot> Slots;
	};

	// ------------------------------------------------------------------ the sections

	struct FHeader
	{
		int32 Format = FormatVersion;
		FString Slot;
		// The real clock at the moment of the save, for the list of slots.
		FString SavedAt;
		FString CellKey;
		FString CellName;
		FMwGameTime GameTime;
		FString PlayerName;
		// The ESM/ESP of the load order, in order (spec 6.1); groundcover is not part of it.
		TArray<FString> ContentFiles;
		// Only for the reader to see: the graphics preset of the run.
		FString Graphics;
	};

	struct FWorldSection
	{
		TArray<FTakenRef> Taken;
		TArray<FContainer> Containers;
		TArray<FSlot> Inventory;
		FPlayerChar Player;
		TArray<FString> KnownTopics;
		TArray<FIntPair> Dispositions;
		TArray<FIntPair> Dead;
		TArray<FIntPair> Reputation;
		TArray<FIntPair> FactionRanks;
		TArray<FIntPair> FactionReputation;
		bool bPlayerFactionsSeeded = false;
		TArray<FString> Disabled;
		TArray<FJournalEntry> JournalEntries;
		TArray<FQuest> Quests;
		TArray<FTopic> JournalTopics;
		FMwGameTime Clock;
		TArray<FNpcInventory> NpcInventories;
		// The people whose NPCO inventory the frame world has already rolled (spec 9 point 2).
		TArray<FString> SeededNpcs;
		TArray<FDoublePair> Globals;
		TArray<FLocals> Locals;
		/* Format 2 (runtime step 41): the stats of the player when the running game had built them, the level
		   progress, and the stats of the actors a script changed, sorted by id. */
		bool bHasPlayerStats = false;
		FMwActorStats PlayerStats;
		FMwLevelProgress Progress;
		TArray<TPair<FString, FMwActorStats>> ActorStats;
		/* Format 3 (runtime step 42): the skill books the player read (lower-case BOOK ids, sorted) and the seconds
		   of running and swimming that did not make a use of Athletics yet. Empty and 0 in older files. */
		TArray<FString> ReadBooks;
		float SecondsRunning = 0.f;
		float SecondsSwimming = 0.f;
		/* Format 4 (runtime step 43): the gold pools of the merchants that differ from their record, sorted by id.
		   Empty in older files: every merchant has the gold of its record. */
		struct FMerchantRow
		{
			FString Id;
			int32 Gold = 0;
			double LastRestockHours = 0.0;
		};
		TArray<FMerchantRow> Merchants;
		/* Format 4 (runtime step 45): the follow records of the actors that follow the player across cells,
		   as UMwWorldState keeps them. Empty in older files: no actor follows the player. */
		TArray<FMwActorFollow> ActorFollows;
		/* Format 4 (runtime step 45): the equipment rows of the player, in the order the state keeps them.
		   Empty in older files: the player wears nothing. */
		TArray<FPlayerEquipRow> PlayerEquipment;
	};

	struct FEnvironmentSection
	{
		FMwGameTime Time;
		double Timescale = 30.0;
		int32 WeatherCurrent = 0;
		int32 WeatherNext = -1;
		int32 WeatherQueued = -1;
		double WeatherFactor = 0.0;
		FString Region;
		TArray<FIntPair> RegionWeather;
		double HoursToWeatherChange = 0.0;
		// The wind the sky shows and the two speeds it turns between.
		double WindSpeed = 0.0;
		double CurrentWindSpeed = 0.0;
		double NextWindSpeed = 0.0;
		// The state of FMwEnvironment::Random is its current seed: FRandomStream::GetCurrentSeed.
		int32 RandomSeed = 0;
		int32 RandomInitialSeed = 0;
	};

	/* A global script that runs at the moment of the save (spec 6.1 scripts): GlobalScripts::mScripts of
	   mwscript_globalscripts.hpp. Its locals are the values the script wrote, not the declarations of its SCPT
	   record: the record is content, and a load reads the declarations from the load order again. */
	struct FScriptGlobal
	{
		FString Name;
		FString Target;
		TArray<FDoublePair> Locals;
	};

	/* A reference whose position or angle a script changed. The writer only fills it for the references the
	   world really remembers when its cell is loaded again; today it remembers none of them (the table "the
	   world does not remember" in RESULT.md), so the array is written empty and the key stays in the file for
	   the version that stores the place of a moved reference. */
	struct FScriptRefState
	{
		FString Cell;
		uint32 RefNum = 0;
		FString Id;
		FVector Pos = FVector::ZeroVector;
		FVector Rot = FVector::ZeroVector;
	};

	struct FScriptSection
	{
		TArray<FScriptGlobal> Globals;
		TArray<FScriptRefState> Refs;
	};

	// Where the player stands, in the units of Morrowind (MwCoords::ToMwPosition and ToMwRotation).
	struct FPlayerSection
	{
		FString CellKey;
		FVector Pos = FVector::ZeroVector;
		FVector Rot = FVector::ZeroVector;
		// walk, fly or none: the flight of the developer pawn is not a state of the game (spec 6.1).
		FString Mode = TEXT("walk");
	};

	struct FSnapshot
	{
		FHeader Header;
		FWorldSection World;
		FEnvironmentSection Environment;
		FPlayerSection Player;
		FScriptSection Scripts;
	};

	// How many records each section holds, for the log of mw.save_dump.
	struct FCounts
	{
		int32 Taken = 0;
		int32 Containers = 0;
		int32 Inventory = 0;
		int32 JournalEntries = 0;
		int32 Quests = 0;
		int32 Topics = 0;
		int32 Globals = 0;
		int32 Locals = 0;
		int32 WorldTotal = 0;
		int32 Environment = 0;
		int32 Player = 0;
		int32 GlobalScripts = 0;
		int32 ScriptLocals = 0;
		int32 ScriptRefs = 0;
	};

	// The JSON text of a snapshot. Stable: the same state gives the same text.
	FString ToJson(const FSnapshot& Snapshot);

	/* Read one text. `Error` names the key that broke the file when it is false. `Warnings` gets one line per
	   unknown key and per key that was missing (spec 6.2 point 4); nothing in the state changes before the whole
   file has been read. */
	bool FromJson(const FString& Text, FSnapshot& Out, FString& Error, TArray<FString>& Warnings);

	// Read and write a file. The write goes to <path>.tmp and is moved into place (spec 3, anti-goal).
	bool WriteFile(const FString& Path, const FSnapshot& Snapshot, FString& Error);
	bool ReadFile(const FString& Path, FSnapshot& Out, FString& Error, TArray<FString>& Warnings);

	/* The snapshot of a running game: the state of the world, the environment and the place the player stands.
	   `Content` gives the load order for the header, `FrameWorld` the people whose inventory was rolled. */
	FSnapshot Capture(const UMwWorldState& State, const FMwEnvironment& Environment, const FMwContent* Content,
					 const FMwScriptWorld* FrameWorld, const FPlayerSection& Player, const FString& Slot);

	/* Apply a snapshot to a state that has been reset to the start of the world. `Store` is the dialogue store of
	   the load order: the journal entries need the INFO of their index. False leaves the state untouched. */
	bool Apply(const FSnapshot& Snapshot, UMwWorldState& State, FMwEnvironment& Environment,
			   const MwDialogue::FStore* Store, FMwScriptWorld* FrameWorld, FString& Error);

	FCounts Counts(const FSnapshot& Snapshot);

	// The keys of the world section, in the order the writer puts them.
	const TArray<FString>& WorldFieldNames();
}
