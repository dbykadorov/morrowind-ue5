// Copyright (c) Morrowind Contributors. See LICENSE.

// The console commands of the save game of roadmap stage 9 (World/MwSaveGame.h and Data/MwSaveFormat.h):
// mw.save_dump <file> writes the snapshot of the running game in the format of the save, mw.save <slot> puts a
// slot in the queue of the frame, mw.load <slot> reads one back, and mw.saves lists the slots of the folder. They
// live next to the other mw.* commands of the world (World/MwDevCommands.cpp), in their own file, so the format
// and the commands that use it are read together.

#include "Data/MwCoords.h"
#include "Data/MwSaveFormat.h"
#include "Engine/World.h"
#include "Game/MwGameInstance.h"
#include "Game/MwFlyPawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "MwLog.h"
#include "UI/MwUiSubsystem.h"
#include "World/MwCell.h"
#include "World/MwSaveGame.h"
#include "World/MwWorldState.h"
#include "World/MwWorldSubsystem.h"
#include "EngineUtils.h"

/* mw.save_dump <file>: the snapshot of the running game in the format of Data/MwSaveFormat.h. It writes no slot
   and moves nobody: it is the text the round-trip test and the two dumps of a run compare. Without a path it goes
   to <repo>/runtime/cache/reports/s39_s1/s1_dump.json. */
static FAutoConsoleCommandWithWorldAndArgs GMwSaveDump(
	TEXT("mw.save_dump"),
	TEXT("mw.save_dump <file.json>: writes the save-format snapshot of the world, the environment and the player"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UMwGameInstance* Instance = World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
		UMwWorldState* State = World ? UMwWorldState::Get(World) : nullptr;
		if (Instance == nullptr || State == nullptr)
		{
			UE_LOG(LogMw, Error, TEXT("mw.save_dump: no game instance or no world state"));
			return;
		}

		FString Path = Args.Num() > 0 ? Args[0] : FString();
		if (Path.IsEmpty())
		{
			Path = FPaths::Combine(FPaths::ProjectDir(), TEXT(".."), TEXT("runtime"), TEXT("cache"), TEXT("reports"),
				TEXT("s39_s1"), TEXT("s1_dump.json"));
		}
		Path = FPaths::ConvertRelativePathToFull(Path);

		MwSave::FSnapshot Snapshot = MwSave::Capture(*State, Instance->Environment, Instance->Content.Get(),
			State->GetScriptFrameWorld(), MwSaveGame::PlayerSection(World), TEXT("dump"));
		FString Error;
		if (!MwSave::WriteFile(Path, Snapshot, Error))
		{
			UE_LOG(LogMw, Error, TEXT("mw.save_dump: %s"), *Error);
			return;
		}
		const int64 Size = IFileManager::Get().FileSize(*Path);
		const MwSave::FCounts C = MwSave::Counts(Snapshot);
		UE_LOG(LogMw, Display,
			TEXT("mw.save_dump: %s %lld bytes world=%d taken=%d containers=%d inventory=%d journal=%d "
				 "quests=%d topics=%d globals=%d locals=%d seeded=%d environment=%d player=%d "
				 "scripts=%d script_locals=%d script_refs=%d"),
			*Path, Size, C.WorldTotal, C.Taken, C.Containers, C.Inventory, C.JournalEntries, C.Quests,
			C.Topics, C.Globals, C.Locals, Snapshot.World.SeededNpcs.Num(), C.Environment, C.Player,
			C.GlobalScripts, C.ScriptLocals, C.ScriptRefs);
	}));

/* mw.save <slot>: a slot of <Saved>/MwSaves. The write is not done here: it goes to the queue of the world
   subsystem and runs at the end of the frame, after the script frame (spec 9 point 5). Spec 6.3 says when the
   game will not save; the reason is the message the player sees. */
static FAutoConsoleCommandWithWorldAndArgs GMwSave(
	TEXT("mw.save"),
	TEXT("mw.save <slot>: saves the game into <slot>.json of Saved/MwSaves at the end of the frame (F5 is quicksave)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const FString Slot = Args.Num() > 0 ? Args[0] : TEXT("quicksave");
		UMwWorldSubsystem* Loader = World ? World->GetSubsystem<UMwWorldSubsystem>() : nullptr;
		if (Loader == nullptr)
		{
			UE_LOG(LogMw, Error, TEXT("mw.save %s: no world to save"), *Slot);
			return;
		}
		Loader->QueueSave(Slot);
	}));

/* mw.load <slot>: the world of a slot. The file is read and checked whole before anything of the world changes
   (spec 6.2 point 1); a different load order is a warning and the load goes on (spec 6.2 point 2). */
static FAutoConsoleCommandWithWorldAndArgs GMwLoad(
	TEXT("mw.load"),
	TEXT("mw.load <slot>: loads Saved/MwSaves/<slot>.json: the world, the environment, the scripts, the player (F9 is quicksave)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const FString Slot = Args.Num() > 0 ? Args[0] : TEXT("quicksave");
		FString Message;
		if (!MwSaveGame::LoadSlot(World, Slot, Message))
		{
			UE_LOG(LogMw, Warning, TEXT("mw.load %s: %s"), *Slot, *Message);
		}
		if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World))
		{
			Ui->ShowMessage(Message);
		}
	}));

/* mw.save_fake_plugins <slot>: a copy of a slot whose header names one content file more than this game loaded
   (roadmap stage 9 portion S5, spec 6.2 point 2 and spec 9 point 6). It writes <slot>_fake.json next to the slot
   and logs the path: the window that asks "Load anyway" / "Cancel" is checked against that file, in the
   run of the acceptance and in Tests/MwMenuTest.cpp, which builds the same file without the game. */
static FAutoConsoleCommandWithWorldAndArgs GMwSaveFakePlugins(
	TEXT("mw.save_fake_plugins"),
	TEXT("mw.save_fake_plugins <slot>: writes <slot>_fake.json, a copy of the slot with one content file added"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const FString Slot = Args.Num() > 0 ? Args[0] : TEXT("quicksave");
		const MwSaveGame::FSlotCheck Check = MwSaveGame::CheckSlot(World, Slot);
		if (Check.Result == MwSaveGame::ESlotCheck::Unreadable)
		{
			UE_LOG(LogMw, Error, TEXT("mw.save_fake_plugins %s: %s"), *Slot, *Check.Error);
			return;
		}
		MwSave::FSnapshot Copy = Check.Snapshot;
		Copy.Header.ContentFiles.Add(TEXT("s5_fake_plugin.esp"));
		const FString OutSlot = Slot + TEXT("_fake");
		const FString Path = MwSaveGame::SlotPath(OutSlot);
		FString Error;
		if (!MwSave::WriteFile(Path, Copy, Error))
		{
			UE_LOG(LogMw, Error, TEXT("mw.save_fake_plugins %s: %s"), *OutSlot, *Error);
			return;
		}
		UE_LOG(LogMw, Display, TEXT("mw.save_fake_plugins: %s %lld bytes content_files=%d (the slot had %d)"), *Path,
			IFileManager::Get().FileSize(*Path), Copy.Header.ContentFiles.Num(), Check.Snapshot.Header.ContentFiles.Num());
	}));

/* mw.saves: the slots of the folder, newest first: name, cell, game date, real time (spec 6.5). */
static FAutoConsoleCommandWithWorldAndArgs GMwSaves(
	TEXT("mw.saves"),
	TEXT("mw.saves: lists the slots of Saved/MwSaves with their cell, game date and real time"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
	{
		const FString Directory = MwSaveGame::SaveDirectory();
		const TArray<MwSaveGame::FSlotInfo> Slots = MwSaveGame::ListSlots();
		UE_LOG(LogMw, Display, TEXT("saves: %d slot(s) in %s"), Slots.Num(), *Directory);
		for (const MwSaveGame::FSlotInfo& Slot : Slots)
		{
			UE_LOG(LogMw, Display, TEXT("save %s: cell=%s %s date=%s saved=%s player=%s bytes=%lld"), *Slot.Slot,
				*Slot.CellKey, *Slot.CellName, *Slot.GameDate, *Slot.SavedAt, *Slot.PlayerName, Slot.SizeBytes);
		}
		if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World))
		{
			Ui->ShowMessage(FString::Printf(TEXT("Save slots: %d"), Slots.Num()));
		}
	}));
