/* The dev commands of the two windows of roadmap stage 3 (spec 4 of the step 22 design). The world wiring - Tab
   for the inventory and Space on a container - is portion 2 of the step; until it is in, these two commands are
   how the windows are opened from the console and from a script of frames.

   mw.inventory                 toggles the inventory window
   mw.inventory_click <item id> clicks the cell of one item of the open inventory through the same path a real
                                click takes; the id may be written as several arguments, joined with spaces
   mw.container ref=<cell>:<n>  opens the contents of one container reference beside the inventory, e.g.
                                mw.container ref=-2,-9:172851, the barrel the ring of the character creation
                                stands in (cell -2,-9, reference 0x02a333, base "chargen barrel fatigue"). The
                                cell key may also be written -2;-9:172851: the comma separates the commands of
                                -ExecCmds, so a key with a comma cannot come from a script of frames. */
#include "UI/MwUiWindowCommands.h"
#include "CoreMinimal.h"
#include "Data/MwCellDoc.h"
#include "Data/MwCellSource.h"
#include "Data/MwContent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Game/MwGameInstance.h"
#include "HAL/PlatformMisc.h"
#include "Misc/DefaultValueHelper.h"
#include "MwLog.h"
#include "UI/MwUiItemWindows.h"
#include "UI/MwUiSubsystem.h"
#include "UI/MwUiWindowCommands.h"
#include "World/MwWorldState.h"

bool MwUiParseContainerRef(const FString& Ref, FString& OutCellKey, uint32& OutRefNum)
{
	// ';' rather than ',': the comma separates the commands of -ExecCmds, so a cell key of two numbers would
	// otherwise be cut in two. Both are accepted, so the command also reads well typed at the console.
	const FString Normalized = FString(Ref).Replace(TEXT(";"), TEXT(","));
	// A grid key cannot hold a colon and the name of an interior can hold a comma, so the number is what comes
	// after the last one.
	int32 Sep = INDEX_NONE;
	if (!Ref.FindLastChar(':', Sep))
	{
		return false;
	}
	OutCellKey = Normalized.Left(Sep);
	OutRefNum = static_cast<uint32>(FCString::Atoi(*Normalized.Mid(Sep + 1)));
	return !OutCellKey.IsEmpty() && OutRefNum != 0;
}

bool MwUiContainerBaseId(const FMwContent& Content, const FString& CellKey, uint32 RefNum, FString& OutBaseId)
{
	// The references of the cell, read from the load order the way the cell builder reads them.
	FMwCellDoc Doc;
	int32 X = 0, Y = 0;
	FString GridPart;
	if (CellKey.Split(TEXT(","), &GridPart, nullptr)
		&& FDefaultValueHelper::ParseInt(GridPart, X)
		&& FDefaultValueHelper::ParseInt(CellKey.Right(CellKey.Len() - GridPart.Len() - 1), Y))
	{
		if (!MwCellDocFromContent(Content, FIntPoint(X, Y), Doc))
		{
			return false;
		}
	}
	else if (!MwCellDocFromContent(Content, CellKey, Doc))
	{
		return false;
	}
	for (const FMwRef& Ref : Doc.Refs)
	{
		// The id of a reference in a cell document is its FRMR number written as a decimal string.
		if (Ref.Id.IsEmpty() || FCString::Atoi(*Ref.Id) != static_cast<int32>(RefNum))
		{
			continue;
		}
		OutBaseId = Ref.BaseId;
		return !OutBaseId.IsEmpty();
	}
	return false;
}

static FAutoConsoleCommandWithWorldAndArgs GMwInventory(
	TEXT("mw.inventory"),
	TEXT("Opens or closes the inventory window: mw.inventory [open|close]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
{
	UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
	if (Ui == nullptr)
	{
		UE_LOG(LogMw, Warning, TEXT("mw.inventory: no ui subsystem"));
		return;
	}
	bool bOpen = true;
	if (Args.Contains(TEXT("close")))
	{
		Ui->CloseInventory();
		bOpen = false;
	}
	else if (Args.Contains(TEXT("open")))
	{
		bOpen = Ui->OpenInventory();
	}
	else
	{
		Ui->ToggleInventory();
		bOpen = Ui->IsInventoryOpen();
	}
	const UMwWorldState* State = UMwWorldState::Get(World);
	UE_LOG(LogMw, Display, TEXT("mw.inventory: %s, %d windows in the stack, %d stacks of the player"),
		bOpen ? TEXT("open") : TEXT("closed"), Ui->WindowCount(), State ? State->SlotCount() : 0);
}));

static FAutoConsoleCommandWithWorldAndArgs GMwInventoryClick(
	TEXT("mw.inventory_click"),
	TEXT("Clicks the cell of one item of the open inventory: mw.inventory_click <item id>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
{
	UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
	if (Ui == nullptr || Args.Num() == 0)
	{
		UE_LOG(LogMw, Warning, TEXT("mw.inventory_click: usage mw.inventory_click <item id>"));
		return;
	}
	const FString ItemId = FString::Join(Args, TEXT(" "));
	if (Ui->ItemWindows().ClickVisibleInventoryItem(ItemId))
	{
		UE_LOG(LogMw, Display, TEXT("mw.inventory_click: clicked '%s'"), *ItemId);
	}
	else
	{
		UE_LOG(LogMw, Warning, TEXT("mw.inventory_click: no open inventory holds '%s'"), *ItemId);
	}
}));

static FAutoConsoleCommandWithWorldAndArgs GMwContainer(
	TEXT("mw.container"),
	TEXT("Opens the contents of a container reference beside the inventory: "
		"mw.container ref=<cellkey>:<refnum> [base=<id>] [quit]; ';' instead of the ',' of the cell key in "
		"-ExecCmds"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
{
	FString Ref, BaseId;
	for (const FString& Arg : Args)
	{
		FParse::Value(*Arg, TEXT("ref="), Ref);
		FParse::Value(*Arg, TEXT("base="), BaseId);
	}
	const bool bQuit = Args.Contains(TEXT("quit"));
	UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
	const UMwGameInstance* Game = World ? World->GetGameInstance<UMwGameInstance>() : nullptr;
	const FMwContent* Content = Game ? Game->Content.Get() : nullptr;
	if (Ui == nullptr || Content == nullptr || Ref.IsEmpty())
	{
		UE_LOG(LogMw, Warning, TEXT("mw.container: usage mw.container ref=<cellkey>:<refnum> [base=<id>]"));
		if (bQuit)
		{
			FPlatformMisc::RequestExitWithStatus(true, 1);
		}
		return;
	}
	// The cell key of MwLeveled::CellKey: "x,y" outside, the name inside.
	FString CellKey;
	uint32 RefNum = 0;
	if (!MwUiParseContainerRef(Ref, CellKey, RefNum))
	{
		UE_LOG(LogMw, Warning, TEXT("mw.container: ref=<cellkey>:<refnum>, for example ref=-2,-9:172851"
				TEXT(" (ref=-2;-9:172851 from -ExecCmds)")));
		if (bQuit)
		{
			FPlatformMisc::RequestExitWithStatus(true, 1);
		}
		return;
	}
	if (BaseId.IsEmpty() && !MwUiContainerBaseId(*Content, CellKey, RefNum, BaseId))
	{
		UE_LOG(LogMw, Warning, TEXT("mw.container: no reference %u in cell %s"), RefNum, *CellKey);
		if (bQuit)
		{
			FPlatformMisc::RequestExitWithStatus(true, 1);
		}
		return;
	}
	const bool bDone = Ui->OpenContainer(CellKey, RefNum, BaseId);
	UE_LOG(LogMw, Display, TEXT("mw.container: ref=%s base=%s %s, %d windows in the stack"),
		*Ref, *BaseId, bDone ? TEXT("open") : TEXT("failed"), Ui->WindowCount());
	if (bQuit && !bDone)
	{
		FPlatformMisc::RequestExitWithStatus(true, 1);
	}
}));
