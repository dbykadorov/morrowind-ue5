#include "Game/MwGameInstance.h"
#include "Game/MwActorFollowTravel.h"
#include "Data/MwCoords.h"
#include "Data/MwContent.h"
#include "Data/MwSceneSource.h"
#include "Data/MwWeatherArgs.h"
#include "Game/MwGameMode.h"
#include "World/MwWorldState.h"
#include "Misc/CommandLine.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "RenderingThread.h"
#include "UObject/UObjectGlobals.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/Parse.h"
#include "HAL/PlatformTime.h"
#include "MwLog.h"

FMwTravelTarget MwTravelTargetFor(const FMwCellIndex& Index, const FString& NameOrGrid)
{
	const FMwCellLookup Found = MwFindCell(Index, NameOrGrid);
	FMwTravelTarget Target;
	Target.Kind = Found.Kind;
	Target.Name = Found.Name;
	Target.File = Found.File;
	Target.Grid = Found.Grid;
	// An interior reached by name starts where its first door leads in (as OpenMW's coc); none - the bounds centre.
	if (Found.Kind == EMwCellKind::Interior)
	{
		if (const FMwDoorDesc* Entry = Index.InteriorEntries.Find(Found.Name.ToLower()))
		{
			Target.PosMw = Entry->Pos;
			Target.RotDeg = Entry->RotDeg;
		}
	}
	return Target;
}

bool MwStartArg(const TCHAR* CommandLine, FString& Out)
{
	// Not stopping on separators: "-2,-9" is one value; a quoted name keeps its spaces and commas.
	return FParse::Value(CommandLine, TEXT("MWStart="), Out, false) && !Out.IsEmpty();
}

FString MwTravelMap(const FMwTravelTarget& Target)
{
	switch (Target.Kind)
	{
	case EMwCellKind::Interior:
		return MwInteriorMap;
	case EMwCellKind::Exterior:
		return MwExteriorMap;
	default:
		return FString();
	}
}

FVector MwPawnStartInterior(const FBox& CellBounds)
{
	return CellBounds.GetCenter();
}

FVector MwPawnAt(const FVector& PosMw)
{
	return MwCoords::ToUePosition(PosMw) + FVector(0.0, 0.0, MwPawnEyeCm);
}

namespace
{
	// The name of an island cell by its grid, as written in the ESM; the first by name if the index has several.
	FString ExteriorNameOf(const FMwCellIndex& Index, FIntPoint Grid)
	{
		FString Key;
		for (const TPair<FString, FIntPoint>& Name : Index.ExteriorNames)
		{
			if (Name.Value == Grid && (Key.IsEmpty() || Name.Key < Key))
			{
				Key = Name.Key;
			}
		}
		return Key.IsEmpty() ? FString() : Index.ExteriorDisplayNames.FindRef(Key);
	}
}

FMwTravelTarget MwTravelFromDoor(const FMwDoorDesc& Door, const FMwCellIndex& Index)
{
	FMwTravelTarget Target;
	if (Door.Cell.IsEmpty())
	{
		const FIntPoint Grid = MwCoords::GridOf(Door.Pos);
		// A destination outside the scene's cells could not be built.
		if (!Index.ExteriorGrids.Contains(Grid))
		{
			return Target;
		}
		Target.Kind = EMwCellKind::Exterior;
		Target.Grid = Grid;
		Target.Name = ExteriorNameOf(Index, Grid);
	}
	else
	{
		// A door names an interior; an island name or a grid in its cell field is not a destination.
		const FMwCellLookup Found = MwFindCell(Index, Door.Cell);
		if (Found.Kind != EMwCellKind::Interior)
		{
			return Target;
		}
		Target.Kind = EMwCellKind::Interior;
		Target.Name = Found.Name;
		Target.File = Found.File;
	}
	Target.PosMw = Door.Pos;
	Target.RotDeg = Door.RotDeg;
	return Target;
}

FString MwDoorLabel(const FMwDoorDesc& Door, const FMwCellIndex& Index)
{
	const FMwTravelTarget Target = MwTravelFromDoor(Door, Index);
	switch (Target.Kind)
	{
	case EMwCellKind::Interior:
		return Target.Name;
	case EMwCellKind::Exterior:
		return Target.Name.IsEmpty() ? FString::Printf(TEXT("%d,%d"), Target.Grid.X, Target.Grid.Y) : Target.Name;
	default:
		return TEXT("unknown cell");
	}
}

FVector MwPawnStartExterior(FIntPoint Grid, TOptional<double> LandTopCm)
{
	const FVector Centre = MwCoords::ToUePosition(FVector((Grid.X + 0.5) * MwCoords::CellSize, (Grid.Y + 0.5) * MwCoords::CellSize, 0.0));
	return FVector(Centre.X, Centre.Y, LandTopCm.IsSet() ? LandTopCm.GetValue() + 300.0 : 2000.0);
}

void UMwGameInstance::Init()
{
	Super::Init();
	// A map change destroys the old world's objects, and the garbage collector waits at most 10 s for the render thread
	// to release their resources: a render thread that is behind (first frames, a loaded machine) made the engine abort
	// (the crash on map change, runtime step 10). Let the render thread catch up first, however long it takes.
	PreLoadMapHandle = FCoreUObjectDelegates::PreLoadMap.AddLambda([](const FString&)
	{
		FlushRenderingCommands();
	});
	PostLoadMapHandle = FCoreUObjectDelegates::PostLoadMapWithWorld.AddLambda([this](UWorld*)
	{
		if (bDoorTimingActive && DoorTMap == 0.0)
		{
			DoorTMap = FPlatformTime::Seconds();
		}
	});
	EnvironmentTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UMwGameInstance::TickEnvironment));
}

bool UMwGameInstance::EnsureEnvironment(const FString& FallbackFile, const FString& DataDir)
{
	if (Environment.bReady || !EnvironmentError.IsEmpty())
	{
		return Environment.bReady;
	}
	if (!Content.IsValid())
	{
		EnvironmentError = TEXT("no content for the time and the weather");
		UE_LOG(LogMw, Error, TEXT("environment: %s"), *EnvironmentError);
		return false;
	}
	// The owner's Morrowind.ini, when there is one, goes on top of the defaults of the repository: in the Data Files
	// folder or next to it (where the original game keeps it).
	FString IniFile;
	for (const FString& Candidate : {FPaths::Combine(DataDir, TEXT("Morrowind.ini")), FPaths::Combine(DataDir, TEXT(".."), TEXT("Morrowind.ini"))})
	{
		if (!DataDir.IsEmpty() && IniFile.IsEmpty() && FPaths::FileExists(Candidate))
		{
			IniFile = Candidate;
		}
	}
	FMwFallback Settings;
	if (!MwFallback::Load(FallbackFile, IniFile, Settings))
	{
		EnvironmentError = FString::Printf(TEXT("Settings file not found: %s (-MWFallback)"), *FallbackFile);
		UE_LOG(LogMw, Error, TEXT("environment: %s"), *EnvironmentError);
		return false;
	}
	Environment.Init(Settings, *Content);
	EnvironmentSettings = Settings;
	Environment.Random.Initialize(FPlatformTime::Cycles());
	// Switches for control runs: -MWHour=<h> the start hour, -MWTimescale=<n> (0 stops the time), -MWWeather=<id or
	// name> the weather of the whole run (no weather changes).
	FString Value;
	double Number = 0.0;
	if (FParse::Value(FCommandLine::Get(), TEXT("-MWHour="), Value) && MwWeatherArgs::Hour(Value, Number))
	{
		Environment.SetHour(Number);
	}
	if (FParse::Value(FCommandLine::Get(), TEXT("-MWTimescale="), Value) && MwWeatherArgs::Timescale(Value, Number))
	{
		Environment.Timescale = Number;
	}
	if (FParse::Value(FCommandLine::Get(), TEXT("-MWWeather="), Value))
	{
		TArray<FString> Names;
		for (const MwWeather::FWeather& Weather : Environment.Table)
		{
			Names.Add(Weather.Name);
		}
		int32 Id = 0;
		if (MwWeatherArgs::Weather(Value, Names, Id))
		{
			Environment.FixedWeather = Id;
			Environment.ForceWeather(Id);
		}
		else
		{
			UE_LOG(LogMw, Warning, TEXT("environment: unknown weather '%s' (-MWWeather)"), *Value);
		}
	}
	for (const MwWeather::FWeather& Weather : Environment.Table)
	{
		if (!Weather.CloudTexture.IsEmpty())
		{
			continue;
		}
		// A weather with no Cloud_Texture setting has no settings at all: everything about it reads as zero.
		UE_LOG(LogMw, Warning, TEXT("environment: no settings for %s"), *Weather.Name);
	}
	UE_LOG(LogMw, Display, TEXT("environment settings=%d ini=%s hour=%.2f day=%d month=%d year=%d timescale=%g regions=%d"), Settings.Num(),
		IniFile.IsEmpty() ? TEXT("none") : *IniFile, Environment.Time.Hour, Environment.Time.Day, Environment.Time.Month, Environment.Time.Year,
		Environment.Timescale, Content->Regions.Num());
	return true;
}

void UMwGameInstance::BeginLoadPause(UWorld* World)
{
	bLoadPause = true;
	bPendingLoadedScriptCell = true;
	// A cinematic input lock never survives a load: the pawn takes its input back with the saved game.
	bScriptPlayerControlsLocked = false;
	LoadPauseWorld = World ? FObjectKey(World) : FObjectKey();
	UE_LOG(LogMw, Display, TEXT("load: the time and the scripts stand until the cells of the saved cell are built"));
}

bool UMwGameInstance::SuppressScriptCellChangeAfterLoad(bool bSceneReady)
{
	// The current cell of a save is the baseline of the restored scripts, not a travel: the first frame
	// must not read as CellChanged and move the pawn before any door. The flag is cleared once the scene
	// is ready, so the first real door - even across OpenLevel - still fires.
	const bool bSuppress = bPendingLoadedScriptCell;
	if (bSceneReady)
	{
		bPendingLoadedScriptCell = false;
	}
	return bSuppress;
}

void UMwGameInstance::BeginMenuPause()
{
	bMenuPause = true;
}

void UMwGameInstance::EndMenuPause()
{
	bMenuPause = false;
}

bool UMwGameInstance::TickEnvironment(float DeltaSeconds)
{
	/* Roadmap stage 9 portion S3, spec 6.2 point 3: while a load waits for the cells of the cell it saved, the
	   clock of the world does not move, the weather does not change and the journal clock is not pushed. The flag
	   goes when the map the travel opened has its scene ready - the same moment the loading screen of a travel goes
	   away (Game/MwGameMode.cpp). */
	if (bMenuPause)
	{
		// Roadmap stage 9 portion S5, spec 6.4: the main menu of the game. The clock, the weather and the journal
		// clock do not move while it is open; the menu closes and they go on from the same value.
		return true;
	}
	if (bLoadPause)
	{
		UWorld* World = GetWorld();
		const AMwGameMode* Mode = World ? Cast<AMwGameMode>(World->GetAuthGameMode()) : nullptr;
		if (World != nullptr && FObjectKey(World) != LoadPauseWorld && Mode != nullptr && Mode->IsSceneReady())
		{
			bLoadPause = false;
			UE_LOG(LogMw, Display, TEXT("load pause over: the cells of the saved cell are ready, time and scripts go on"));
		}
		return true;
	}
	if (!Environment.bReady || !Content.IsValid())
	{
		return true;
	}
	// The region of the island cell the player is in; an interior keeps the weather it was entered in.
	FString Region;
	const UWorld* World = GetWorld();
	const AMwGameMode* Mode = World ? World->GetAuthGameMode<AMwGameMode>() : nullptr;
	if (World && World->GetOutermost()->GetName() == MwExteriorMap && (!Mode || !Mode->IsOneWorldInterior()))
	{
		const APlayerController* PC = World->GetFirstPlayerController();
		if (const APawn* Pawn = PC ? PC->GetPawn() : nullptr)
		{
			Region = Content->RegionOf(MwCoords::GridOf(MwCoords::ToMwPosition(Pawn->GetActorLocation())));
		}
	}
	const MwWeather::FState Before = Environment.Weather;
	if (Environment.Advance(DeltaSeconds, Region, *Content))
	{
		const MwWeather::FState& Now = Environment.Weather;
		UE_LOG(LogMw, Display, TEXT("weather region=%s from=%s to=%s hour=%.2f"), *Environment.Region, *Environment.Table[Before.Current].Name,
			*Environment.Table[Now.Queued != MwWeather::None ? Now.Queued : Now.Next != MwWeather::None ? Now.Next : Now.Current].Name,
			Environment.Time.Hour);
	}
	// The journal stamps its entries with the clock of the world (StampedJournalEntry::makeFromQuest,
	// journalentry.cpp:118-125), so the world state keeps a copy of it (runtime step 27).
	if (UMwWorldState* State = UMwWorldState::Get(World))
	{
		State->SetGameClock(Environment.Time);
	}
	return true;
}

void UMwGameInstance::Shutdown()
{
	FTSTicker::GetCoreTicker().RemoveTicker(EnvironmentTicker);
	FCoreUObjectDelegates::PreLoadMap.Remove(PreLoadMapHandle);
	FCoreUObjectDelegates::PostLoadMapWithWorld.Remove(PostLoadMapHandle);
	Super::Shutdown();
}

void UMwGameInstance::Travel(UWorld* World, const FMwTravelTarget& Target, bool bThroughDoor, bool bCarryFollowers)
{
	const FString Map = MwTravelMap(Target);
	if (Map.IsEmpty() || !World)
	{
		return;
	}
	/* Runtime step 45, part 2: the generic companion door departure. A travel through a door moves the
	   followers that stand with the player before the map change; save loads never rewrite them. OpenMW
	   s43 travelwindow: a paid travel (ActionTeleport(..., true)) carries the followers too, so
	   bCarryFollowers joins the gate; the one-world interior and bDoorArrival stay door-only. bPaidTravel marks
	   the paid case (carriers, no door), where the follower slice relaxes the waterline Z gate. */
	if (bThroughDoor || bCarryFollowers)
	{
		MwMoveActorFollowsThroughDoor(World, Target, bCarryFollowers && !bThroughDoor);
	}
	UE_LOG(LogMw, Display, TEXT("travel to %s (%s)"),
		Target.Kind == EMwCellKind::Interior ? *Target.Name : *FString::Printf(TEXT("%s %d,%d"), *Target.Name, Target.Grid.X, Target.Grid.Y), *Map);
	// Runtime step 44: the door timing of this transition.
	DoorTiming = FMwDoorTiming();
	AMwGameMode* Mode = World->GetAuthGameMode<AMwGameMode>();
	if (Mode)
	{
		const FMwTravelTarget& From = Mode->CellTarget();
		DoorTiming.From = From.Kind == EMwCellKind::Interior ? From.Name : FString::Printf(TEXT("%d,%d"), From.Grid.X, From.Grid.Y);
	}
	DoorTiming.To = Target.Kind == EMwCellKind::Interior ? Target.Name : FString::Printf(TEXT("%d,%d"), Target.Grid.X, Target.Grid.Y);
	bDoorTimingActive = true;
	DoorT0 = FPlatformTime::Seconds();
	DoorTMap = 0.0;
	DoorTBuilt = 0.0;
	if (bThroughDoor && Mode && Mode->BeginOneWorldInterior(Target))
	{
		DoorTiming.bOneWorld = true;
		return;
	}
	Pending = Target;
	// Runtime step 44: overwrite the flag on every ordinary travel, so a copied target cannot carry it by accident.
	Pending->bDoorArrival = bThroughDoor && Target.PosMw.IsSet();
	UGameplayStatics::OpenLevel(World, FName(*Map));
	/* Runtime step 39 S4b: the map that just went leaves its materials, textures and meshes unreachable. The engine
   only runs a reachability pass every GTimeBetweenPurgingPendingKillObjects seconds (60.0 in UE 5.8,
   UnrealEngine.cpp:1777), so the objects of the previous scene stay in the object hash for a minute while the new
   one is built: one mw.load of the same cell held 534 material instances and 508 textures of the scene before it
   (load summary mem: mat_instances 564 -> 1098, tex2d 601 -> 1109). A travel does not collect them here: the render
   thread still holds their draw lists at this moment and the collector counts them reachable. The world subsystem
   collects them when the new scene is built (World/MwWorldSubsystem.cpp, the load summary of a travelled world). */
}

bool UMwGameInstance::EnsureContent(const TArray<FString>& Files)
{
	if (Content.IsValid())
	{
		return ContentError.IsEmpty();
	}
	if (Files.Num() == 0)
	{
		ContentError = TEXT("MWContent list is empty");
		UE_LOG(LogMw, Error, TEXT("%s"), *ContentError);
		return false;
	}
	FMwContent Built;
	FString Error;
	const double Start = FPlatformTime::Seconds();
	if (!MwLoadContent(Files, Built, Error))
	{
		ContentError = Error;
		UE_LOG(LogMw, Error, TEXT("content load failed: %s"), *Error);
		return false;
	}
	const double Ms = (FPlatformTime::Seconds() - Start) * 1000.0;
	const int32 Exteriors = Built.Exteriors.Num();
	const int32 Interiors = Built.Interiors.Num();
	UE_LOG(LogMw, Display, TEXT("content_ms=%.1f files=%d exteriors=%d interiors=%d"), Ms, Files.Num(), Exteriors, Interiors);
	Content = MakeShared<const FMwContent>(MoveTemp(Built));
	return true;
}

bool UMwGameInstance::EnsureDataFiles(const TArray<FString>& DataDirs, const TArray<FString>& Archives)
{
	if (DataFiles.IsValid() || !DataFilesError.IsEmpty())
	{
		return DataFiles.IsValid();
	}
	const double Start = FPlatformTime::Seconds();
	TSharedRef<FMwDataFiles> Files = MakeShared<FMwDataFiles>();
	if (DataDirs.IsEmpty() || !Files->Open(DataDirs, Archives, DataFilesError))
	{
		if (DataFilesError.IsEmpty())
		{
			DataFilesError = TEXT("no Data Files folder (-MWData)");
		}
		UE_LOG(LogMw, Error, TEXT("data files: %s"), *DataFilesError);
		return false;
	}
	UE_LOG(LogMw, Display, TEXT("data_files_ms=%.1f dirs=%d loose=%d archives=%d"),
		(FPlatformTime::Seconds() - Start) * 1000.0, DataDirs.Num(), Files->LooseFiles(), Archives.Num());
	DataFiles = Files;
	return true;
}

bool UMwGameInstance::EnsureScene(const FString& SceneFile)
{
	if (SceneData.IsValid() || !SceneError.IsEmpty())
	{
		return SceneData.IsValid();
	}
	const double Start = FPlatformTime::Seconds();
	FString Text;
	TSharedRef<FMwSceneDesc> Built = MakeShared<FMwSceneDesc>();
	if (!Content.IsValid())
	{
		SceneError = TEXT("no content for the scene");
	}
	else if (SceneFile.IsEmpty() || !FFileHelper::LoadFileToString(Text, *SceneFile))
	{
		SceneError = FString::Printf(TEXT("Scene file not found: %s (-MWSceneFile)"), *SceneFile);
	}
	else if (!MwSceneFromConfig(Text, *Content, *Built, SceneError))
	{
		SceneError = FString::Printf(TEXT("%s: %s"), *SceneFile, *SceneError);
	}
	if (!SceneError.IsEmpty())
	{
		UE_LOG(LogMw, Error, TEXT("scene: %s"), *SceneError);
		return false;
	}
	UE_LOG(LogMw, Display, TEXT("scene_ms=%.1f cells=%d interiors=%d entries=%d"), (FPlatformTime::Seconds() - Start) * 1000.0,
		Built->Cells.Num(), Built->Index.InteriorFiles.Num(), Built->Index.InteriorEntries.Num());
	SceneData = Built;
	return true;
}

void UMwGameInstance::DoorTimingBuilt(double WallMs, double GameThreadMs)
{
	if (!bDoorTimingActive || DoorTBuilt != 0.0)
	{
		return;
	}
	DoorTBuilt = FPlatformTime::Seconds();
	DoorTiming.WaitMs = FMath::Max(0.0, WallMs - GameThreadMs);
}

void UMwGameInstance::DoorTimingShown()
{
	if (!bDoorTimingActive)
	{
		return;
	}
	const double Now = FPlatformTime::Seconds();
	const double Map = DoorTMap != 0.0 ? DoorTMap : DoorT0;
	const double Built = DoorTBuilt != 0.0 ? DoorTBuilt : Now;
	DoorTiming.OpenLevelMs = (Map - DoorT0) * 1000.0;
	DoorTiming.BuildMs = (Built - Map) * 1000.0;
	DoorTiming.HoldMs = (Now - Built) * 1000.0;
	DoorTiming.TotalMs = (Now - DoorT0) * 1000.0;
	bDoorTimingActive = false;
	UE_LOG(LogMw, Display, TEXT("%s"), *MwOneWorld::TimingLine(DoorTiming));
	DoorRuns.Add(DoorTiming);
}
