// Copyright (c) Morrowind Contributors. See LICENSE.

// Roadmap stage 9, portion S3: the slots of the save game. See World/MwSaveGame.h for what each function does;
// the text of a slot is Data/MwSaveFormat.h.

#include "World/MwSaveGame.h"

#include "Data/MwCachePaths.h"
#include "Data/MwContent.h"
#include "Data/MwCoords.h"
#include "Data/MwDialogue.h"
#include "Data/MwGameTime.h"
#include "Data/MwLeveled.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Game/MwFlyPawn.h"
#include "Game/MwGameInstance.h"
#include "Game/MwGameMode.h"
#include "Game/MwWalkPawn.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "MwLog.h"
#include "UI/MwUiSubsystem.h"
#include "World/MwCell.h"
#include "World/MwQuestRun.h"
#include "World/MwWorldSubsystem.h"
#include "World/MwWorldState.h"

namespace MwSaveGame
{
namespace
{
	// The character a slot name may keep (spec 6.1: "safe characters, length limited").
	bool IsSlotCharacter(TCHAR C)
	{
		return (C >= TEXT('a') && C <= TEXT('z')) || (C >= TEXT('A') && C <= TEXT('Z'))
			|| (C >= TEXT('0') && C <= TEXT('9')) || C == TEXT('_') || C == TEXT('-');
	}

	// The game clock of a header as one line for the list of slots.
	FString GameDateText(const FMwGameTime& Time)
	{
		const int32 Hour = static_cast<int32>(FMath::FloorToInt(Time.Hour));
		const int32 Minute = static_cast<int32>(FMath::FloorToInt((Time.Hour - static_cast<double>(Hour)) * 60.0));
		return FString::Printf(TEXT("%d/%d/%d %02d:%02d"), Time.Day, Time.Month, Time.Year, Hour, Minute);
	}

	UMwGameInstance* InstanceOf(UWorld* World)
	{
		return World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
	}

	/* The load order of the run against the one the file was written with (spec 9 point 6): the names of the
	   content files, in order, without their folders, compared without case. Size and hash are not compared. */
	bool SameContent(const TArray<FString>& Saved, const FMwContent* Content)
	{
		if (Content == nullptr)
		{
			return Saved.IsEmpty();
		}
		if (Saved.Num() != Content->Files.Num())
		{
			return false;
		}
		for (int32 I = 0; I < Saved.Num(); ++I)
		{
			if (!Saved[I].Equals(FPaths::GetCleanFilename(Content->Files[I]), ESearchCase::IgnoreCase))
			{
				return false;
			}
		}
		return true;
	}

	/* The places where the two lists differ, one line each, for the window of spec 6.2 point 2: a file the save has
	 and this game does not is "+ name", a file this game has and the save does not is "- name". A file in both lists
	 but in another position is named with its place in each. */
	void ContentDifferences(const TArray<FString>& Saved, const FMwContent* Content, TArray<FString>& Out)
	{
		Out.Reset();
		TArray<FString> Now;
		if (Content != nullptr)
		{
			for (const FString& File : Content->Files)
			{
				Now.Add(FPaths::GetCleanFilename(File));
			}
		}
		const int32 Both = FMath::Min(Saved.Num(), Now.Num());
		for (int32 I = 0; I < Both; ++I)
		{
			if (!Saved[I].Equals(Now[I], ESearchCase::IgnoreCase))
			{
				Out.Add(FString::Printf(TEXT("%d: the save has %s, the game has %s"), I + 1, *Saved[I], *Now[I]));
			}
		}
		for (int32 I = Both; I < Saved.Num(); ++I)
		{
			Out.Add(FString::Printf(TEXT("+%d: %s is in the save, not in the game"), I + 1, *Saved[I]));
		}
		for (int32 I = Both; I < Now.Num(); ++I)
		{
			Out.Add(FString::Printf(TEXT("-%d: %s is loaded now, not in the save"), I + 1, *Now[I]));
		}
	}

	// Where the player of a load has to stand: the cell key and the place of the pawn in Morrowind units.
	FMwTravelTarget TravelTargetOf(UWorld* World, const MwSave::FSnapshot& Snapshot)
	{
		FMwTravelTarget Target;
		const AMwGameMode* Mode = World ? World->GetAuthGameMode<AMwGameMode>() : nullptr;
		if (Mode == nullptr || !Mode->HasScene())
		{
			return Target;
		}
		const FString& Cell = !Snapshot.Player.CellKey.IsEmpty() ? Snapshot.Player.CellKey : Snapshot.Header.CellKey;
		if (Cell.IsEmpty())
		{
			return Target;
		}
		Target = MwTravelTargetFor(Mode->GetScene().Index, Cell);
		if (Target.Kind == EMwCellKind::None)
		{
			return Target;
		}
		Target.PosMw = Snapshot.Player.Pos;
		/* PlayerSection stores the capsule CENTER in Morrowind units, but TravelTargetOf feeds PosMw to PlacePawn,
		   which treats it as the feet position and lifts the pawn by CapsuleHalfHeightCmDefault()+2.0 UE cm. For a
		   walking pawn that lift puts the pawn half a capsule above the saved spot, and the +2.0 cm margin makes the
		   pawn climb a little with every reload. Subtract that same lift, in Morrowind units, from the stored center
		   so a saved walk position lands the pawn at the saved feet again. Other modes and door travel keep the
		   stored value as it is. */
		if (Snapshot.Player.Mode.Equals(TEXT("walk"), ESearchCase::IgnoreCase))
		{
			FVector PosMw = Snapshot.Player.Pos;
			PosMw.Z -= (AMwWalkPawn::CapsuleHalfHeightCmDefault() + 2.0) / MwCoords::UnitsToCm;
			Target.PosMw = PosMw;
		}
		/* The rot of the file is the rotation of the pawn itself, read back with MwCoords::ToMwRotation. A travel
		   turns the three degrees of a target into the yaw of the pawn with MwCoords::PlayerYaw, which takes 90 off
		   (Morrowind actors face +Y, the camera of the player looks along X): to stand the pawn the way the save
		   left it, the target angle is the yaw of the pawn plus those 90. Without it a load turns the player a
		   quarter turn away from where they saved. */
		Target.RotDeg = FVector(Snapshot.Player.Rot.X, Snapshot.Player.Rot.Y, Snapshot.Player.Rot.Z + 90.0);
		return Target;
	}
}

FString SaveDirectory()
{
	return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("MwSaves"));
}

FString SlotFileName(const FString& Slot)
{
	FString Out;
	for (const TCHAR C : Slot)
	{
		if (Out.Len() >= 48)
		{
			break;
		}
		Out += IsSlotCharacter(C) ? C : TEXT('_');
	}
	return Out + TEXT(".json");
}

bool IsSafeSlotName(const FString& Slot)
{
	if (Slot.IsEmpty() || Slot.Len() > 48)
	{
		return false;
	}
	for (const TCHAR C : Slot)
	{
		if (!IsSlotCharacter(C))
		{
			return false;
		}
	}
	return true;
}

FString SlotPath(const FString& Slot)
{
	return FPaths::Combine(SaveDirectory(), SlotFileName(Slot));
}

MwSave::FPlayerSection PlayerSection(UWorld* World)
{
	MwSave::FPlayerSection Player;
	if (World == nullptr)
	{
		return Player;
	}
	const APlayerController* PC = World->GetFirstPlayerController();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (Pawn == nullptr)
	{
		return Player;
	}
	const AMwGameMode* Mode = World->GetAuthGameMode<AMwGameMode>();
	const FMwTravelTarget* Target = Mode ? &Mode->CellTarget() : nullptr;
	const AMwCell* Interior = nullptr;
	if (Target && Target->Kind == EMwCellKind::Interior)
	{
		const UMwWorldSubsystem* Loader = World->GetSubsystem<UMwWorldSubsystem>();
		Interior = Loader ? Loader->FindInterior(Target->File) : nullptr;
	}
	else if (!Target || Target->Kind == EMwCellKind::None)
	{
		for (TActorIterator<AMwCell> It(World); It; ++It)
		{
			if (!It->InteriorFile.IsEmpty())
			{
				Interior = *It;
				break;
			}
		}
	}

	// Save game-space coordinates. A retained exterior has no placement offset.
	const FVector Offset = Interior ? Interior->PlacementOffset : FVector::ZeroVector;
	const FVector At = MwCoords::ToMwPosition(Pawn->GetActorLocation() - Offset);
	Player.Pos = At;
	Player.Rot = MwCoords::ToMwRotation(Pawn->GetActorRotation().Quaternion());
	if (Interior)
	{
		Player.CellKey = Interior->Environment.IsSet()
			? MwLeveled::CellKey(Interior->Environment->Name) : Interior->CellKey();
	}
	else if (Target && Target->Kind == EMwCellKind::Interior)
	{
		Player.CellKey = MwLeveled::CellKey(Target->Name);
	}
	else
	{
		const FIntPoint Grid = MwCoords::GridOf(At);
		Player.CellKey = FString::Printf(TEXT("%d,%d"), Grid.X, Grid.Y);
	}
	Player.Mode = Cast<AMwFlyPawn>(Pawn) != nullptr ? TEXT("fly") : TEXT("walk");
	return Player;
}

FString SaveBlockedReason(UWorld* World, bool bAllowDuringQuestRun)
{
	const UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
	if (Ui != nullptr)
	{
		if (Ui->IsDialogueOpen())
		{
			return TEXT("a conversation is open");
		}
		if (Ui->IsContainerOpen())
		{
			return TEXT("a container is open");
		}
		if (Ui->IsJournalOpen())
		{
			return TEXT("the journal book is open");
		}
		if (Ui->bLoadingVisible())
		{
			return TEXT("the game is loading a cell");
		}
	}
	const AMwGameMode* Mode = World ? World->GetAuthGameMode<AMwGameMode>() : nullptr;
	if (Mode != nullptr && Mode->IsFlying())
	{
		return TEXT("the pawn is flying");
	}
	if (!bAllowDuringQuestRun && MwQuestRun::IsRunning())
	{
		return TEXT("a quest test is running");
	}
	// The dead player: the world state holds built player stats and their health is at or below zero (read only).
	UMwGameInstance* Instance = InstanceOf(World);
	UMwWorldState* State = World ? UMwWorldState::Get(World) : nullptr;
	if (State != nullptr && State->HasPlayerStats() && Instance != nullptr && Instance->Content.IsValid()
		&& State->PlayerStats(Instance->Content.Get()).Health.Current <= 0.f)
	{
		return TEXT("the player is dead");
	}
	return FString();
}

FString LoadBlockedReason(UWorld* World)
{
	const UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
	if (Ui != nullptr && Ui->bLoadingVisible())
	{
		return TEXT("the game is loading a cell");
	}
	return FString();
}

bool WriteSlot(UWorld* World, const FString& Slot, FString& Message, bool bAllowDuringQuestRun)
{	UMwGameInstance* Instance = InstanceOf(World);
	UMwWorldState* State = World ? UMwWorldState::Get(World) : nullptr;
	if (Instance == nullptr || State == nullptr)
	{
		Message = TEXT("Cannot save: the game is not ready");
		UE_LOG(LogMw, Warning, TEXT("save %s: no game instance or no world state"), *Slot);
		return false;
	}

	const FString Reason = SaveBlockedReason(World, bAllowDuringQuestRun);
	if (!Reason.IsEmpty())
	{
		Message = FString::Printf(TEXT("Cannot save: %s"), *Reason);
		UE_LOG(LogMw, Warning, TEXT("save %s refused: %s"), *Slot, *Reason);
		return false;
	}

	if (!IsSafeSlotName(Slot))
	{
		Message = FString::Printf(TEXT("Cannot save: slot name \"%s\""), *Slot);
		UE_LOG(LogMw, Warning, TEXT("save: slot name \"%s\" has no safe characters"), *Slot);
		return false;
	}

	const FString Directory = SaveDirectory();
	if (!IFileManager::Get().MakeDirectory(*Directory, true))
	{
		Message = FString::Printf(TEXT("Cannot save: no folder %s"), *Directory);
		UE_LOG(LogMw, Error, TEXT("save %s: cannot create %s"), *Slot, *Directory);
		return false;
	}

	const FString Path = SlotPath(Slot);
	const MwSave::FSnapshot Snapshot = MwSave::Capture(*State, Instance->Environment, Instance->Content.Get(),
		State->GetScriptFrameWorld(), PlayerSection(World), Slot);
	FString Error;
	if (!MwSave::WriteFile(Path, Snapshot, Error))
	{
		Message = FString::Printf(TEXT("Save failed: %s"), *Error);
		UE_LOG(LogMw, Error, TEXT("save %s: %s"), *Slot, *Error);
		return false;
	}
	const int64 Size = IFileManager::Get().FileSize(*Path);
	const MwSave::FCounts C = MwSave::Counts(Snapshot);
	UE_LOG(LogMw, Display,
		TEXT("save %s: %s %lld bytes world=%d taken=%d containers=%d inventory=%d journal=%d quests=%d topics=%d "
			 "globals=%d locals=%d seeded=%d environment=%d player=%d scripts=%d script_locals=%d script_refs=%d"),
		*Slot, *Path, Size, C.WorldTotal, C.Taken, C.Containers, C.Inventory, C.JournalEntries, C.Quests, C.Topics,
		C.Globals, C.Locals, Snapshot.World.SeededNpcs.Num(), C.Environment, C.Player, C.GlobalScripts,
		C.ScriptLocals, C.ScriptRefs);
	Message = FString::Printf(TEXT("Saved: %s"), *Slot);
	return true;
}

TArray<FSlotInfo> ListSlots()
{
	TArray<FSlotInfo> Out;
	const FString Directory = SaveDirectory();
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *Directory);
	for (const FString& File : Files)
	{
		if (!FPaths::GetExtension(File).Equals(TEXT("json"), ESearchCase::IgnoreCase))
		{
			continue;
		}
		const FString Path = FPaths::Combine(Directory, File);
		MwSave::FSnapshot Snapshot;
		FString Error;
		TArray<FString> Warnings;
		if (!MwSave::ReadFile(Path, Snapshot, Error, Warnings))
		{
			/* A file of the save folder that does not read is still a slot the player can see: the load window of
			   spec 6.5 lists it so that its Delete button can remove it, and the Continue button of runtime step 40 has
			   to say why the newest save of the folder does not load instead of quietly taking an older one (Review
			   Focus 2). The row carries the name of the file, the time it was last written and no cell: the check of
			   spec 6.2 point 1 is what turns the reason into a message when the row is pressed.
			   Without this the broken slot is invisible to ListSlots and Review Focus 2 cannot be checked at all.
			   (World/MwSaveGame.cpp, the one place outside the files of this portion the step had to touch.) */
			FSlotInfo Info;
			Info.Slot = FPaths::GetBaseFilename(File);
			Info.GameDate = TEXT("does not read");
			/* The file has no header to read its clock from, so the row carries the time the file was last written
			   (GetFileAgeSeconds is the age of the file in seconds; Now minus that age is its modification time). */
			Info.SavedAt = (FDateTime::Now() - FTimespan::FromSeconds(IFileManager::Get().GetFileAgeSeconds(*Path)))
				.ToString(TEXT("%Y-%m-%d %H:%M:%S"));
			Info.SizeBytes = IFileManager::Get().FileSize(*Path);
			Out.Add(Info);
			UE_LOG(LogMw, Warning, TEXT("saves: %s is not a save file: %s"), *Path, *Error);
			continue;
		}
		FSlotInfo Info;
		Info.Slot = FPaths::GetBaseFilename(File);
		Info.CellKey = Snapshot.Header.CellKey;
		Info.CellName = Snapshot.Header.CellName;
		Info.GameDate = GameDateText(Snapshot.Header.GameTime);
		Info.SavedAt = Snapshot.Header.SavedAt;
		Info.PlayerName = Snapshot.Header.PlayerName;
		Info.SizeBytes = IFileManager::Get().FileSize(*Path);
		Out.Add(Info);
	}
	// Newest first: the real clock of the save, and the file name when the clock is the same.
	Out.Sort([](const FSlotInfo& A, const FSlotInfo& B)
	{
		if (A.SavedAt != B.SavedAt)
		{
			return A.SavedAt > B.SavedAt;
		}
		return A.Slot < B.Slot;
	});
	return Out;
}

FSlotCheck CheckSlotWithContent(const FString& Slot, const FMwContent* Content)
{
	FSlotCheck Check;
	Check.Path = SlotPath(Slot);
	if (!MwSave::ReadFile(Check.Path, Check.Snapshot, Check.Error, Check.Warnings))
	{
		Check.Result = ESlotCheck::Unreadable;
		UE_LOG(LogMw, Warning, TEXT("check %s: %s"), *Slot, *Check.Error);
		return Check;
	}
	Check.Result = SameContent(Check.Snapshot.Header.ContentFiles, Content)
		? ESlotCheck::Ok
		: ESlotCheck::Mismatch;
	if (Check.Result == ESlotCheck::Mismatch)
	{
		ContentDifferences(Check.Snapshot.Header.ContentFiles, Content, Check.Differences);
		UE_LOG(LogMw, Warning, TEXT("check %s: %d content file(s) differ from the load order of this game"),
			*Slot, Check.Differences.Num());
	}
	return Check;
}

FSlotCheck CheckSlot(UWorld* World, const FString& Slot)
{
	UMwGameInstance* Instance = InstanceOf(World);
	FSlotCheck Check = CheckSlotWithContent(Slot, Instance ? Instance->Content.Get() : nullptr);
	Check.BlockedReason = LoadBlockedReason(World);
	return Check;
}

bool ApplySlot(UWorld* World, const FSlotCheck& Check, FString& Message)
{
	UMwGameInstance* Instance = InstanceOf(World);
	UMwWorldState* State = World ? UMwWorldState::Get(World) : nullptr;
	if (Instance == nullptr || State == nullptr)
	{
		Message = TEXT("Cannot load: the game is not ready");
		UE_LOG(LogMw, Warning, TEXT("load: no game instance or no world state"));
		return false;
	}
	if (Check.Result == ESlotCheck::Unreadable)
	{
		Message = FString::Printf(TEXT("Load failed: %s"), *Check.Error);
		UE_LOG(LogMw, Error, TEXT("load %s: %s"), *Check.Snapshot.Header.Slot, *Check.Error);
		return false;
	}
	const FString Slot = Check.Snapshot.Header.Slot;
	UE_LOG(LogMw, Display, TEXT("load %s: %s %lld bytes slot=%s cell=%s saved_at=%s"), *Slot, *Check.Path,
		IFileManager::Get().FileSize(*Check.Path), *Slot, *Check.Snapshot.Header.CellKey, *Check.Snapshot.Header.SavedAt);
	for (const FString& Warning : Check.Warnings)
	{
		UE_LOG(LogMw, Warning, TEXT("load %s: %s"), *Slot, *Warning);
	}

	/* A load from the start screen happens while the environment is not ready yet; the GameMode startup would then
	   call EnsureEnvironment and Init would reset the restored time and weather. The environment is brought up here,
	   before anything of the world changes, so the snapshot below is what stands. */
	if (!Instance->Environment.bReady)
	{
		const FMwCachePaths Paths = FMwCachePaths::FromCommandLine(FCommandLine::Get());
		if (!Instance->EnsureEnvironment(Paths.FallbackFile, Paths.DataDir))
		{
			Message = FString::Printf(TEXT("Загрузка не удалась: %s"), *Instance->EnvironmentError);
			UE_LOG(LogMw, Error, TEXT("load %s: %s"), *Slot, *Instance->EnvironmentError);
			return false;
		}
	}

	/* The frame world is built lazily at the first playing scene; on a cold start it is still null here. The saved
	   running globals are restored into it, so it is brought up before the world is reset - otherwise the saved
	   scripts would be silently dropped and the game would start with the default ones. */
	FString Error;
	FMwScriptWorld* FrameWorld = Instance->Content.IsValid() ? State->ScriptFrameWorld(*Instance->Content, Error) : nullptr;
	if (FrameWorld == nullptr && (!Check.Snapshot.Scripts.Globals.IsEmpty() || !Check.Snapshot.Scripts.Refs.IsEmpty()))
	{
		const FString& Reason = Error.IsEmpty() ? TEXT("мир скриптов не готов") : *Error;
		Message = FString::Printf(TEXT("Загрузка не удалась: %s"), *Reason);
		UE_LOG(LogMw, Error, TEXT("load %s: the script frame world is not ready: %s"), *Slot, *Reason);
		return false;
	}

	// Spec 6.2 point 3: the windows of the interface close, the world goes back to the start of the game, and the
	// sections of the file are put on top of it.
	if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World))
	{
		Ui->CloseAll();
	}
	State->ResetToWorldStart(Instance->Content.Get());
	FString StoreError;
	const MwDialogue::FStore* Store = Instance->Content.IsValid() ? State->DialogueStore(*Instance->Content, StoreError) : nullptr;
	if (!MwSave::Apply(Check.Snapshot, *State, Instance->Environment, Store, FrameWorld, Error))
	{
		Message = FString::Printf(TEXT("Load failed: %s"), *Error);
		UE_LOG(LogMw, Error, TEXT("load %s: %s"), *Slot, *Error);
		return false;
	}

	// Spec 6.2 point 3 and spec 9 point 8: the cells around the saved place are built by the same Travel a door
	// uses, and the time and the scripts stand until they are ready.
	const FMwTravelTarget Target = TravelTargetOf(World, Check.Snapshot);
	if (Target.Kind == EMwCellKind::None)
	{
		Message = FString::Printf(TEXT("Load failed: the scene does not know cell \"%s\""), *Check.Snapshot.Player.CellKey);
		UE_LOG(LogMw, Error, TEXT("load %s: the scene has no cell \"%s\""), *Slot, *Check.Snapshot.Player.CellKey);
		return false;
	}
	Instance->BeginLoadPause(World);
	Instance->Travel(World, Target);
	UE_LOG(LogMw, Display, TEXT("load %s: the world is back to the save, travelling to %s at %s"), *Slot,
		*Check.Snapshot.Player.CellKey, *Check.Snapshot.Player.Pos.ToString());
	Message = FString::Printf(TEXT("Loaded: %s"), *Slot);
	return true;
}

bool LoadSlot(UWorld* World, const FString& Slot, FString& Message)
{
	/* Spec 6.2 point 1: the whole file is read and checked before anything of the world changes. Point 2: from the
	 console and F9 a different load order is a warning and the load goes on - there is no window to ask in. The
	 load dialog of portion S5 asks the player instead (UI/MwSaveLoadWindow.cpp). */
	if (InstanceOf(World) == nullptr || UMwWorldState::Get(World) == nullptr)
	{
		Message = TEXT("Cannot load: the game is not ready");
		UE_LOG(LogMw, Warning, TEXT("load %s: no game instance or no world state"), *Slot);
		return false;
	}
	const FSlotCheck Check = CheckSlot(World, Slot);
	if (Check.Result == ESlotCheck::Unreadable)
	{
		Message = FString::Printf(TEXT("Load failed: %s"), *Check.Error);
		UE_LOG(LogMw, Error, TEXT("load %s: %s"), *Slot, *Check.Error);
		return false;
	}
	if (!Check.BlockedReason.IsEmpty())
	{
		Message = FString::Printf(TEXT("Cannot load: %s"), *Check.BlockedReason);
		UE_LOG(LogMw, Warning, TEXT("load %s refused: %s"), *Slot, *Check.BlockedReason);
		return false;
	}
	if (Check.Result == ESlotCheck::Mismatch)
	{
		FString Saved, Now;
		for (const FString& File : Check.Snapshot.Header.ContentFiles)
		{
			Saved += (Saved.IsEmpty() ? FString() : TEXT(",")) + File;
		}
		const UMwGameInstance* Instance = InstanceOf(World);
		for (const FString& File : (Instance && Instance->Content.IsValid()) ? Instance->Content->Files : TArray<FString>())
		{
			Now += (Now.IsEmpty() ? FString() : TEXT(",")) + FPaths::GetCleanFilename(File);
		}
		const FString Warning = FString::Printf(TEXT("The save was made with other files: %s, now %s"), *Saved, *Now);
		UE_LOG(LogMw, Warning, TEXT("load %s: %s"), *Slot, *Warning);
		for (const FString& Difference : Check.Differences)
		{
			UE_LOG(LogMw, Warning, TEXT("load %s: %s"), *Slot, *Difference);
		}
		if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World))
		{
			Ui->ShowMessage(Warning);
		}
	}
	return ApplySlot(World, Check, Message);
}

bool DeleteSlot(const FString& Slot, FString& Message)
{
	if (!IsSafeSlotName(Slot))
	{
		Message = FString::Printf(TEXT("Cannot delete slot: name \"%s\""), *Slot);
		UE_LOG(LogMw, Warning, TEXT("delete slot: unsafe name %s"), *Slot);
		return false;
	}
	const FString Path = SlotPath(Slot);
	if (!IFileManager::Get().FileExists(*Path))
	{
		Message = FString::Printf(TEXT("Slot %s not found"), *Slot);
		UE_LOG(LogMw, Warning, TEXT("delete slot: %s is not there"), *Path);
		return false;
	}
	if (!IFileManager::Get().Delete(*Path, false, true))
	{
		Message = FString::Printf(TEXT("Failed to delete %s"), *Slot);
		UE_LOG(LogMw, Error, TEXT("delete slot: cannot remove %s"), *Path);
		return false;
	}
	IFileManager::Get().Delete(*FString(Path + TEXT(".tmp")), false, true);
	Message = FString::Printf(TEXT("Deleted: %s"), *Slot);
	UE_LOG(LogMw, Display, TEXT("delete slot: %s removed"), *Path);
	return true;
}
}
