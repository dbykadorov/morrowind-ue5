// Copyright (c) Morrowind Contributors. See LICENSE.

// Roadmap stage 9, portion S3 (docs/design/2026-11-17-runtime-step39-save-design.md 6.1, 6.2, 6.5, 8.2, 8.3, 8.5,
// 9.5, 9.7, 9.8): the slots of a save game - where they live, how a name becomes a file, when the game may save,
// and what a load does to the world. The JSON itself is Data/MwSaveFormat.h; this file is the game around it.

#pragma once

#include "CoreMinimal.h"
#include "Data/MwSaveFormat.h"

class UWorld;
class UMwGameInstance;

namespace MwSaveGame
{
	/* The folder of the slots: <Saved>/MwSaves (spec 6.1). In the packaged game Saved sits next to the executable,
	   in the editor it is the Saved folder of the project. */
	FString SaveDirectory();

	/* The file a slot name becomes (my choice of spec 6.1): letters, digits, '_' and '-', at most 48 of them;
	   every other character is an underscore. A name that sanitises to nothing is refused, so "..." does not
	   quietly become a file called "_.json". */
	FString SlotFileName(const FString& Slot);
	// True when the name is a slot name as written, false when it had to be changed.
	bool IsSafeSlotName(const FString& Slot);
	FString SlotPath(const FString& Slot);

	/* The player of the running game: the key of the cell its pawn stands in (MwLeveled::CellKey: "x,y" outside,
	   the name inside) and its place and facing in the units of Morrowind. The flight of the developer pawn is not
	   a state of the game (spec 6.1) and is written as "fly". */
	MwSave::FPlayerSection PlayerSection(UWorld* World);

	/* Why a save cannot happen this frame (spec 6.3): an open dialogue, container or book, a loading screen, the
	   pawn flying, a quest batch running. An empty string means it can. A load is refused only by the loading
	   screen (spec 6.3: a load is allowed at any other time). */
	/* `bAllowDuringQuestRun` lifts only the rule about a running quest test: the runner of the quest batch saves and
	   loads in the middle of a route on purpose (spec 9 point 4, portion S4). Every other rule still holds. */
	FString SaveBlockedReason(UWorld* World, bool bAllowDuringQuestRun = false);
	// The same question for a load.
	FString LoadBlockedReason(UWorld* World);

	/* Write one slot: the snapshot of the world, the environment, the player and the scripts, to
	   <Saved>/MwSaves/<slot>.json, atomically through <slot>.json.tmp (spec 3, anti-goal). `Message` is the line
	   for the screen and the log. */
	bool WriteSlot(UWorld* World, const FString& Slot, FString& Message, bool bAllowDuringQuestRun = false);

	// One line of mw.saves: what the header of a slot says.
	struct FSlotInfo
	{
		FString Slot;
		FString CellKey;
		FString CellName;
		FString GameDate;	// the game clock of the save: day/month/year and the hour
		FString SavedAt;	// the real clock of the save
		FString PlayerName;
		int64 SizeBytes = 0;
	};
	// Every slot of the folder, newest first.
	TArray<FSlotInfo> ListSlots();

	/* Load one slot (spec 6.2): read and check the whole file before anything of the world changes; a parse error
	 * or a format newer than this build refuses with a message and leaves the world as it was. A different list of
	 * content files is a warning on the screen and in the log, and the load goes on (the window of the choice is
	 * S5). Then: the windows close, ResetToWorldStart runs, the sections of the file are applied, and the player
	 * travels to the saved cell and position; the time and the scripts stand until the cells of that cell are
	 * built (UMwGameInstance::LoadPaused). */
	bool LoadSlot(UWorld* World, const FString& Slot, FString& Message);

	/* What one slot reads as. The check of spec 6.2 points 1 and 2 is kept apart from the applying of the file
	 (portion S5): the load dialog has to know the answer before it asks the player, and finding the answer must not
	 have changed the world. Result: Ok - the file reads and its content files are the ones this game loaded;
	 Mismatch - the file reads but its list of content files is different, Differences names them; Unreadable - the
	 file is not there, does not parse, or is a format this build does not know, Error says which. BlockedReason is
	 not empty when spec 6.3 says a load cannot happen this frame. */
	enum class ESlotCheck : uint8 { Ok, Mismatch, Unreadable };
	struct FSlotCheck
	{
		ESlotCheck Result = ESlotCheck::Unreadable;
		MwSave::FSnapshot Snapshot;
		FString Error;
		FString BlockedReason;
		FString Path;
		TArray<FString> Differences;
		TArray<FString> Warnings;
	};

	/* Read the file of a slot and compare it with the content of this game. Nothing of the world is touched. */
	FSlotCheck CheckSlot(UWorld* World, const FString& Slot);

	/* The same check with the load order given by the caller: the unit test has no game instance of its own, and
	 the game passes the content it is running with. */
	FSlotCheck CheckSlotWithContent(const FString& Slot, const FMwContent* Content);

	/* Put a checked snapshot on the world (spec 6.2 point 3): the windows close, ResetToWorldStart runs, the
	 sections of the file are applied, and the player travels to the saved cell and position; the time and the
	 scripts stand until the cells of that cell are built (UMwGameInstance::BeginLoadPause). */
	bool ApplySlot(UWorld* World, const FSlotCheck& Check, FString& Message);

	/* Remove the file of a slot (spec 6.4: the save and the load dialogs have a Delete button). False with the
	 reason in Message when the file is not there. */
	bool DeleteSlot(const FString& Slot, FString& Message);
}
