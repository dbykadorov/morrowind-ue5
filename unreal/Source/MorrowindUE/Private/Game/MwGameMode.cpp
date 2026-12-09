#include "Game/MwGameMode.h"
#include "Data/MwTerrain.h"
#include "Camera/PlayerCameraManager.h"
#include "Data/MwCachePaths.h"
#include "Data/MwCoords.h"
#include "Data/MwOneWorld.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Components/LightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PawnMovementComponent.h"
#include "WaterBodyOceanActor.h"
#include "WaterZoneActor.h"
#include "World/MwClouds.h"
#include "Data/MwRing.h"
#include "Game/MwFlyPawn.h"
#include "Game/MwWalkPawn.h"
#include "Game/MwHUD.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "MwLog.h"
#include "UI/MwUiSubsystem.h"
#include "UI/MwStartScreen.h"
#include "World/MwCell.h"
#include "World/MwCellStreamer.h"
#include "World/MwDistantLand.h"
#include "World/MwGfx.h"
#include "World/MwInteriorEnvironment.h"
#include "World/MwSky.h"
#include "World/MwTerrainGroundComponent.h"
#include "World/MwWeatherEffects.h"
#include "World/MwWorldState.h"
#include "World/MwWorldSubsystem.h"

namespace
{
	/* The loading screen stays up this many frames after the start cells are ready. The first frames of the new
	   map are where the pipeline states of Lumen compile - the 124-155 ms RTPSO lines of
	   docs/probes/2026-10-runtime-step20.md - and the screen is what hides them (spec 4 of runtime step 21).
	   Measured with the short flight: with 30 held frames one flight logged hitches=0 and another showed a 56.3 ms
	   hitch (rt_wait_ms 33.2) two frames after the screen went off at frame 276, so 30 sits right at the warm-up;
	   with 0 held frames the same first frames are what pushed the working set past the 3000 MB guard in two runs
	   out of two. */
	TAutoConsoleVariable<int32> GMwLoadingHoldFrames(
		TEXT("mw.UI.LoadingHoldFrames"), 45,
		TEXT("Frames the loading screen is held after the start cells are ready"), ECVF_Default);

	TAutoConsoleVariable<int32> GMwOneWorld(
		TEXT("mw.one_world"), -1,
		TEXT("Exterior doors enter interiors in the current world: -1 follows -MWOneWorld, 0 off, 1 on"));
	constexpr float OneWorldRevealSeconds = 0.25f;

	template <typename T>
	void SuspendExteriorActors(UWorld* World, TArray<FMwSuspendedActor>& Snapshots)
	{
		for (TActorIterator<T> It(World); It; ++It)
		{
			Snapshots.AddDefaulted_GetRef().Suspend(**It, true);
		}
	}

	FString TargetText(const FMwTravelTarget& Target)
	{
		return Target.Kind == EMwCellKind::Interior ? Target.Name
			: FString::Printf(TEXT("%s%s%d,%d"), *Target.Name, Target.Name.IsEmpty() ? TEXT("") : TEXT(" "), Target.Grid.X, Target.Grid.Y);
	}
}

AMwGameMode::AMwGameMode()
{
	DefaultPawnClass = AMwWalkPawn::StaticClass();
	HUDClass = AMwHUD::StaticClass();
	// Polls the loader until the start cells are resolved (a cell that fails does not broadcast OnCellReady);
	// in an interior with water, watches the camera against the water.
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
}

AMwHUD* AMwGameMode::Hud() const
{
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	return PC ? Cast<AMwHUD>(PC->GetHUD()) : nullptr;
}

void AMwGameMode::Fail(const FString& Text)
{
	UE_LOG(LogMw, Error, TEXT("%s"), *Text);
	if (AMwHUD* H = Hud())
	{
		H->SetError(Text);
	}
	else
	{
		UE_LOG(LogMw, Warning, TEXT("no MwHUD to show the error on"));
	}
	// A crawl goes on past an interior it cannot build: it takes the error and moves to the next one.
	UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance());
	if (Instance && Instance->Crawl.IsSet())
	{
		Instance->Crawl->BuildError = Text;
		return;
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("MWExitOnError")))
	{
		// A clean exit loses the status on Windows (PostQuitMessage is not the process exit code): force it, the log is
		// flushed first.
		FPlatformMisc::RequestExitWithStatus(true, 1);
	}
}

FMwTravelTarget AMwGameMode::PickTarget()
{
	UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance());
	FMwTravelTarget Picked;
	if (Instance && Instance->Pending.IsSet())
	{
		Picked = Instance->Pending.GetValue();
		Instance->Pending.Reset();
	}
	else if (FString Arg; (!Instance || !Instance->bStarted) && MwStartArg(FCommandLine::Get(), Arg))
	{
		Picked = MwTravelTargetFor(Scene.Index, Arg);
		if (Picked.Kind == EMwCellKind::None)
		{
			UE_LOG(LogMw, Warning, TEXT("-MWStart: unknown cell '%s', starting at the start of scene %s"), *Arg, *Scene.Name);
		}
	}
	if (Instance)
	{
		Instance->bStarted = true;
	}
	if (Picked.Kind == EMwCellKind::None)
	{
		/* Runtime step 26 portion 1: a new game starts where the exit door of the Census and Excise Office puts the
		   player, with the facing the door sets - the state the CharGen chain leaves (config/start_after_chargen.json,
		   tools/tes3tool/chargen_end.py). -MWStart and a travel still win, so the tests that start elsewhere work. */
		if (UMwWorldState* State = UMwWorldState::Get(GetWorld()); State != nullptr)
		{
			const FMwStartState& Start = State->StartAfterCharGen();
			if (Start.bValid)
			{
				Picked = MwTravelTargetFor(Scene.Index, Start.Cell);
				if (Picked.Kind != EMwCellKind::None)
				{
					Picked.PosMw = Start.Pos;
					Picked.RotDeg = FVector(0.0, 0.0, FMath::RadiansToDegrees(Start.FacingRad));
					UE_LOG(LogMw, Display, TEXT("start: after character creation at %s"), *TargetText(Picked));
				}
				else
				{
					UE_LOG(LogMw, Warning, TEXT("start: the scene has no cell %s: the start of the scene"), *Start.Cell);
				}
			}
		}
	}
	if (Picked.Kind == EMwCellKind::None)
	{
		Picked.Kind = EMwCellKind::Exterior;
		Picked.Grid = MwCoords::GridOf(Scene.PlayerStartMw);
		Picked.PosMw = Scene.PlayerStartMw;
		Picked.RotDeg = FVector(0.0, 0.0, Scene.PlayerRotZ);
	}
	return Picked;
}

void AMwGameMode::StartPlay()
{
	Super::StartPlay();
	const FMwCachePaths Paths = FMwCachePaths::FromCommandLine(FCommandLine::Get());
	CacheRoot = Paths.Root;
	/* Runtime step 40, spec 5: a launch with no start cell, no console commands and no -MWNoMenu is a player
	 starting the game, and a player is met by the start screen. A quest run, a test and a run with mw.later all
	 come with -ExecCmds, so automation still starts in the world. The scene is read before the screen is shown:
	 the slot Continue and the load window travel to the cell the save was made in, and that travel needs the index
	 of the scene (World/MwSaveGame.cpp TravelTargetOf). No cell is built while the screen is up - the loader is
	 never configured and the streamer never starts (spec 3, approach A). */
	if (!ReadScene(Paths))
	{
		return;
	}
	UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance());
	if (Instance != nullptr && MwStart::ShouldShowMenu(FCommandLine::Get()) && !Instance->StartScreenShown())
	{
		Instance->MarkStartScreenShown();
		// The picture behind the buttons and the title music are files of the Data Files: they are opened first.
		if (!Instance->EnsureDataFiles(Paths.DataDirs, Paths.Archives))
		{
			UE_LOG(LogMw, Warning, TEXT("start screen: no Data Files for the picture and the title music: %s"),
				*Instance->DataFilesError);
		}
		UE_LOG(LogMw, Display, TEXT("start screen: the world is not built, the screen waits for a button"));
		if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(GetWorld()))
		{
			Ui->OpenStartScreen();
		}
		return;
	}
	StartWorld();
}

/* The scene of the run: the file of config/scenes, or the one the content builds. False when it cannot be read;
   Fail has said why. Read by StartPlay before the screen and by StartWorld before the cells. */
bool AMwGameMode::ReadScene(const FMwCachePaths& Paths)
{
	UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance());
	FString Text, Error;
	if (Paths.bSceneFromData)
	{
		// Without the cache: the scene file of the repository and the content (built once per process).
		if (!Instance || !Instance->EnsureContent(Paths.ContentFiles))
		{
			Fail(Instance && !Instance->ContentError.IsEmpty() ? Instance->ContentError : FString(TEXT("no content for the scene")));
			return false;
		}
		if (!Instance->EnsureScene(Paths.SceneFile))
		{
			Fail(Instance->SceneError);
			return false;
		}
		Scene = *Instance->SceneData;
	}
	else if (!FFileHelper::LoadFileToString(Text, *Paths.ScenePath()))
	{
		Fail(FString::Printf(TEXT("Scene description not found: %s. Run tools/pipeline.py build, or pass -MWCache=<cache dir>."), *Paths.ScenePath()));
		return false;
	}
	else if (!MwParseScene(Text, Scene, Error))
	{
		Fail(FString::Printf(TEXT("%s: %s"), *Paths.ScenePath(), *Error));
		return false;
	}
	if (Scene.Cells.Num() == 0)
	{
		Fail(FString::Printf(TEXT("%s: the scene has no cells"), *Paths.ScenePath()));
		return false;
	}
	return true;
}

/* The world itself: the start target, the map it sits on, the loader, the cells of the ring or the interior, the
   sky and the pawn. Called by StartPlay when no screen is shown, and by the New Game button of the screen - the
   world of the screen was never built, so this is the new game of spec 4. */
void AMwGameMode::StartWorld()
{
	const FMwCachePaths Paths = FMwCachePaths::FromCommandLine(FCommandLine::Get());
	CacheRoot = Paths.Root;
	if (AMwHUD* H = Hud())
	{
		H->SetLoading(FString::Printf(TEXT("Loading %s"), *Paths.Scene));
	}
	else
	{
		UE_LOG(LogMw, Warning, TEXT("no MwHUD to show the loading screen on"));
	}

	Target = PickTarget();
	FString Error;
	// The map decides what it may load: the interior map one interior, the island map the ring.
	const FString Map = MwTravelMap(Target);
	if (FPackageName::GetShortName(Map) != UGameplayStatics::GetCurrentLevelName(this, true))
	{
		if (UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance()))
		{
			Instance->Travel(GetWorld(), Target);
		}
		else
		{
			Fail(FString::Printf(TEXT("%s is on %s, but there is no MwGameInstance to open it (GameInstanceClass)"), *TargetText(Target), *Map));
		}
		return;
	}
	UMwWorldSubsystem* Loader = GetWorld()->GetSubsystem<UMwWorldSubsystem>();
	// The content is open whatever the cells come from: the people of a cell are described by its NPC_ records
	// (runtime step 14), and a cache document of before step 14 does not carry them.
	TSharedPtr<const FMwContent> Content;
	UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance());
	if (!Instance)
	{
		Fail(TEXT("no MwGameInstance for the content"));
		return;
	}
	if (Instance->EnsureContent(Paths.ContentFiles))
	{
		Content = Instance->Content;
	}
	else if (Paths.bCellsFromEsm)
	{
		Fail(Instance->ContentError.IsEmpty() ? TEXT("content build failed") : Instance->ContentError);
		return;
	}
	else
	{
		UE_LOG(LogMw, Warning, TEXT("cells from the cache without content: the people of the cells are not built"));
	}
	if (!Loader->Configure(Paths, Scene.SkipKeys, Scene.NoCollisionKeys, Error, Content))
	{
		Fail(Error);
		return;
	}
	/* Runtime step 26 portion 1: the world takes the state the character creation chain leaves before any cell is
	   built - the loader asks UMwWorldState::IsDisabled for every reference it builds - and before the first frame
	   of scripts, which is where the frame scripts read the locals and CharGenState. */
	if (UMwWorldState* State = UMwWorldState::Get(GetWorld()))
	{
		// The journal stamps its entries with the clock of the world (StampedJournalEntry::makeFromQuest,
		// journalentry.cpp:118-125), so the world has to hold it before the entries of the start state.
		State->SetGameClock(Instance->Environment.Time);
		// The journal entry the chain leaves is an entry of the journal model, which needs the INFO of its index.
		State->SeedAfterCharGen(Content.Get());
	}
	Loader->SetInteriorNames(Scene.Index.InteriorFiles);
	if (Content)
	{
		Loader->SetTerrainCells(MwTerrainLandCells(*Content, Scene.Cells));
	}
	// Data Files carry the textures, the meshes and the NIFs of the bodies: they are opened whatever the sources are,
	// because the people of the cells are built from them (runtime step 14). Only the sources that used to need them
	// make their absence an error.
	if (!Instance->EnsureDataFiles(Paths.DataDirs, Paths.Archives) && (Paths.bTexturesFromData || Paths.bMeshesFromData))
	{
		Fail(Instance->DataFilesError);
		return;
	}
	if (Instance->DataFiles.IsValid())
	{
		Loader->SetDataFiles(Instance->DataFiles);
	}
	if (AMwHUD* H = Hud())
	{
		H->SetLoading(FString::Printf(TEXT("Loading %s"), *TargetText(Target)));
	}
	// The loading screen of the interface (spec 4 of runtime step 21): the splash and the progress of the loader.
	if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(GetWorld()))
	{
		Ui->ShowLoading(FString::Printf(TEXT("Loading %s"), *TargetText(Target)));
	}
	UE_LOG(LogMw, Display, TEXT("start %s on %s"), *TargetText(Target), *Map);
	Loader->SetStartupMode(true);
	if (Target.Kind == EMwCellKind::Interior)
	{
		Loader->RequestInterior(Target.File);
	}
	else
	{
		// The loading screen waits for the whole ring around the start.
		GetWorld()->GetSubsystem<UMwCellStreamer>()->Start(Scene.Cells, Target.Grid);
	}
	bWaiting = true;
	SetActorTickEnabled(true);
}

bool AMwGameMode::IsOneWorldEnabled() const
{
	const int32 Enable = GMwOneWorld.GetValueOnGameThread();
	return Enable < 0 ? MwOneWorld::SwitchOn(FCommandLine::Get()) : Enable != 0;
}

bool AMwGameMode::BeginOneWorldInterior(const FMwTravelTarget& Destination)
{
	if (!IsOneWorldEnabled() || !bSceneReady || (!bOneWorldInterior && Target.Kind != EMwCellKind::Exterior))
	{
		return false;
	}
	UWorld* World = GetWorld();
	APlayerController* PC = World->GetFirstPlayerController();
	UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
	UMwWorldSubsystem* Loader = World->GetSubsystem<UMwWorldSubsystem>();
	UMwGameInstance* Game = World->GetGameInstance<UMwGameInstance>();
	if (!PC || !PC->GetPawn() || !Ui || !Loader || !Game)
	{
		return false;
	}

	bool bCached = false;
	TOptional<FVector> Offset;
	if (Destination.Kind == EMwCellKind::Exterior)
	{
		const AMwCell* Cell = Loader->FindCell(Destination.Grid);
		if (!bOneWorldInterior || !Destination.PosMw.IsSet() || !Cell || !Cell->IsSolid())
		{
			return false;
		}
	}
	else if (Destination.Kind == EMwCellKind::Interior && !Destination.File.IsEmpty())
	{
		TrimOneWorldInteriorCacheForPressure();
		const AMwCell* Cell = Loader->FindInterior(Destination.File);
		bCached = Cell && Cell->IsSolid();
		if (!bCached)
		{
			Offset = FreeOneWorldInteriorOffset();
			if (!Offset.IsSet())
			{
				return false;
			}
		}
	}
	else
	{
		return false;
	}

	OneWorldEntry = Destination;
	bOneWorldBuildPending = Offset.IsSet();
	Game->DoorTiming.bCached = bCached;
	bSceneReady = false;
	PC->SetIgnoreMoveInput(true);
	PC->SetIgnoreLookInput(true);
	if (UPawnMovementComponent* Move = PC->GetPawn()->GetMovementComponent())
	{
		Move->StopMovementImmediately();
	}
	World->GetSubsystem<UMwCellStreamer>()->SetFollowPawn(false);
	if (bOneWorldBuildPending)
	{
		Loader->SetStartupMode(true);
		Ui->ShowLoading(FString::Printf(TEXT("Loading %s"), *Destination.Name));
		Loader->RequestInterior(Destination.File, Offset.GetValue());
	}
	else
	{
		Game->DoorTBuilt = Game->DoorT0;
		if (PC->PlayerCameraManager)
		{
			PC->PlayerCameraManager->SetManualCameraFade(1.f, FLinearColor::Black, false);
		}
	}
	SetActorTickEnabled(true);
	return true;
}

void AMwGameMode::SuspendExteriorEnvironment()
{
	UWorld* World = GetWorld();
	// The sun and the fog of the exterior are snapshotted before the interior takes them over.
	TActorIterator<ADirectionalLight> SunIt(World);
	if (SunIt)
	{
		if (ULightComponent* Light = SunIt->GetLightComponent())
		{
			ExteriorSunShadows = Light->CastShadows;
		}
	}
	TActorIterator<AExponentialHeightFog> FogIt(World);
	if (FogIt)
	{
		UExponentialHeightFogComponent* FogC = FogIt->GetComponent();
		ExteriorFogEnd = FogC->EndDistance;
		ExteriorVolumetricFog = FogC->bEnableVolumetricFog;
	}
	SuspendExteriorActors<AMwSky>(World, SuspendedExteriorActors);
	SuspendExteriorActors<AMwClouds>(World, SuspendedExteriorActors);
	SuspendExteriorActors<AMwWeatherEffects>(World, SuspendedExteriorActors);
	SuspendExteriorActors<AMwDistantLand>(World, SuspendedExteriorActors);
	SuspendExteriorActors<AWaterBodyOcean>(World, SuspendedExteriorActors);
	SuspendExteriorActors<AWaterZone>(World, SuspendedExteriorActors);
	for (TActorIterator<APostProcessVolume> It(World); It; ++It)
	{
		SuspendedExteriorVolumes.Emplace(TWeakObjectPtr<APostProcessVolume>(*It), It->bEnabled != 0);
		It->bEnabled = false;
	}
}

void AMwGameMode::RestoreExteriorEnvironment()
{
	UWorld* World = GetWorld();
	MwInteriorEnvironment::Clear(World);
	for (FMwSuspendedActor& Snapshot : SuspendedExteriorActors)
	{
		Snapshot.Restore();
	}
	SuspendedExteriorActors.Reset();
	for (const TPair<TWeakObjectPtr<APostProcessVolume>, bool>& Entry : SuspendedExteriorVolumes)
	{
		if (APostProcessVolume* Volume = Entry.Key.Get())
		{
			Volume->bEnabled = Entry.Value;
		}
	}
	SuspendedExteriorVolumes.Reset();
	TActorIterator<ADirectionalLight> SunIt(World);
	if (SunIt && ExteriorSunShadows.IsSet())
	{
		if (ULightComponent* Light = SunIt->GetLightComponent())
		{
			Light->SetCastShadows(ExteriorSunShadows.GetValue());
		}
	}
	ExteriorSunShadows.Reset();
	TActorIterator<AExponentialHeightFog> FogIt(World);
	if (FogIt)
	{
		UExponentialHeightFogComponent* FogC = FogIt->GetComponent();
		if (ExteriorFogEnd.IsSet())
		{
			FogC->SetEndDistance(ExteriorFogEnd.GetValue());
		}
		if (ExteriorVolumetricFog.IsSet())
		{
			FogC->SetVolumetricFog(ExteriorVolumetricFog.GetValue());
		}
	}
	ExteriorFogEnd.Reset();
	ExteriorVolumetricFog.Reset();
	if (AMwDistantLand* DistantLand = AMwDistantLand::Find(World))
	{
		DistantLand->SetInInterior(false);
	}
	MwSetMegaLights(false, TEXT("exterior"));
	// The resumed sky and weather actor ticks supply the current in-game weather.
}

void AMwGameMode::TickOneWorldEntry()
{
	UWorld* World = GetWorld();
	UMwGameInstance* Game = World->GetGameInstance<UMwGameInstance>();
	UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
	APlayerController* PC = World->GetFirstPlayerController();
	UMwCellStreamer* Streamer = World->GetSubsystem<UMwCellStreamer>();
	if (bOneWorldLanding)
	{
		/* The tick after the placement: the restored collision can be queried. Ground the pawn before the fade and
		   the loading dismissal; an absent, inaccessible or underwater floor keeps the existing Falling/swimming
		   behaviour. */
		bOneWorldLanding = false;
		if (AMwWalkPawn* Walk = PC ? Cast<AMwWalkPawn>(PC->GetPawn()) : nullptr)
		{
			GroundDoorArrival(Target.Kind == EMwCellKind::Interior ? TEXT("interior door ground probe") : TEXT("door ground probe"), Walk);
		}
		OneWorldRevealAt = FPlatformTime::Seconds() + OneWorldRevealSeconds;
		if (PC && PC->PlayerCameraManager)
		{
			PC->PlayerCameraManager->StartCameraFade(1.0f, 0.0f, OneWorldRevealSeconds, FLinearColor::Black, false, false);
		}
		Ui->HideLoading(false);
		SetActorTickEnabled(true);
		return;
	}
	if (OneWorldEntry.IsSet())
	{
		UMwWorldSubsystem* Loader = World->GetSubsystem<UMwWorldSubsystem>();
		const bool bToInterior = OneWorldEntry->Kind == EMwCellKind::Interior;
		const AMwCell* Cell = bToInterior ? Loader->FindInterior(OneWorldEntry->File) : Loader->FindCell(OneWorldEntry->Grid);
		if (bOneWorldBuildPending)
		{
			Ui->SetLoadingProgress(Cell && Cell->IsSolid() ? 1.0f : 0.0f);
		}
		if (bToInterior && !Loader->IsIdle())
		{
			return;
		}
		const bool bWasBuilding = bOneWorldBuildPending;
		bOneWorldBuildPending = false;
		if (bWasBuilding)
		{
			Loader->SetStartupMode(false);
		}
		FMwTravelTarget Destination = MoveTemp(OneWorldEntry.GetValue());
		OneWorldEntry.Reset();
		if (!Cell || !Cell->IsSolid())
		{
			if (bWasBuilding)
			{
				Loader->DiscardInterior(Destination.File);
			}
			Game->bDoorTimingActive = false;
			Ui->HideLoading(false);
			Ui->ShowMessage(FString::Printf(TEXT("Unable to enter %s"), *Destination.Name));
			Streamer->SetFollowPawn(!bOneWorldInterior);
			if (PC)
			{
				if (PC->PlayerCameraManager)
				{
					PC->PlayerCameraManager->StopCameraFade();
				}
				PC->SetIgnoreMoveInput(false);
				PC->SetIgnoreLookInput(false);
			}
			bSceneReady = true;
			SetActorTickEnabled(WaterZ.IsSet());
			return;
		}

		if (bToInterior && !bOneWorldInterior)
		{
			SuspendExteriorEnvironment();
		}
		else if (bToInterior)
		{
			MwInteriorEnvironment::Clear(World);
		}
		WaterZ.Reset();
		bUnderwater = false;
		Target = MoveTemp(Destination);
		bOneWorldInterior = bToInterior;
		Loader->SetOneWorldInterior(bToInterior ? Target.File : FString());
		if (bToInterior)
		{
			FinishInterior();
			RememberOneWorldInterior(Target.File);
		}
		else
		{
			PlaceAtTargetPosition();
			RestoreExteriorEnvironment();
			if (AMwWalkPawn* Walk = PC ? Cast<AMwWalkPawn>(PC->GetPawn()) : nullptr)
			{
				Walk->SetWaterLevelZ(MwWaterLevelZ(false, {}));
				Walk->ResetMovementAfterTravel();
			}
		}
		TrimOneWorldInteriorCacheForPressure();
		bSceneReady = false;
		/* The common landing point: a walking pawn placed at a target position waits one tick of MOVE_None before
		   the grounding - the restored collision is not queryable in the tick of the placement. The loading screen
		   stays up and the input stays ignored until the next tick grounds the pawn before the fade. A start
		   without a position is not grounded. */
		if (AMwWalkPawn* Walk = PC ? Cast<AMwWalkPawn>(PC->GetPawn()) : nullptr)
		{
			if (Target.PosMw.IsSet())
			{
				if (UCharacterMovementComponent* Move = Walk->GetCharacterMovement())
				{
					Move->SetMovementMode(MOVE_None);
				}
				bOneWorldLanding = true;
			}
		}
		if (bOneWorldLanding)
		{
			// The landing tick: the loading screen stays up; TickOneWorldEntry grounds the pawn on the next tick.
			SetActorTickEnabled(true);
			return;
		}
		OneWorldRevealAt = FPlatformTime::Seconds() + OneWorldRevealSeconds;
		if (PC && PC->PlayerCameraManager)
		{
			PC->PlayerCameraManager->StartCameraFade(1.0f, 0.0f, OneWorldRevealSeconds, FLinearColor::Black, false, false);
		}
		Ui->HideLoading(false);
		SetActorTickEnabled(true);
		return;
	}
	if (FPlatformTime::Seconds() < OneWorldRevealAt)
	{
		return;
	}
	OneWorldRevealAt = 0.0;
	Game->DoorTimingShown();
	Streamer->SetFollowPawn(!bOneWorldInterior);
	if (PC)
	{
		PC->SetIgnoreMoveInput(false);
		PC->SetIgnoreLookInput(false);
	}
	bSceneReady = true;
	SetActorTickEnabled(WaterZ.IsSet());
}

void AMwGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (IsEnteringOneWorldInterior())
	{
		TickOneWorldEntry();
		return;
	}
	// The loader is idle only when every requested cell is ready or failed.
	if (bWaiting || HoldFramesLeft > 0)
	{
		UMwWorldSubsystem* Loader = GetWorld()->GetSubsystem<UMwWorldSubsystem>();
		UMwUiSubsystem* Ui = UMwUiSubsystem::Get(GetWorld());
		if (bWaiting)
		{
			if (Ui)
			{
				Ui->SetLoadingProgress(Loader->LoadProgress());
			}
			if (Loader->IsIdle())
			{
				bWaiting = false;
				// The cells are ready; the screen stays up while the first frames of the map compile their
				// pipelines, so the player never sees that hitch.
				HoldFramesLeft = FMath::Max(0, GMwLoadingHoldFrames.GetValueOnGameThread());
				UE_LOG(LogMw, Display, TEXT("load ready, the screen holds %d more frames progress=%.3f"),
					HoldFramesLeft, Loader->LoadProgress());
				if (Ui)
				{
					Ui->SetLoadingProgress(1.0f);
				}
			}
		}
		else if (--HoldFramesLeft <= 0)
		{
			HoldFramesLeft = 0;
			SetActorTickEnabled(false);
			Finish();
			if (Ui)
			{
				Ui->HideLoading();
			}
		}
		return;
	}
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (WaterZ.IsSet() && PC && PC->PlayerCameraManager)
	{
		const bool bBelow = PC->PlayerCameraManager->GetCameraLocation().Z < WaterZ.GetValue();
		if (bBelow != bUnderwater)
		{
			bUnderwater = bBelow;
			MwInteriorEnvironment::SetUnderwater(GetWorld(), bUnderwater);
		}
	}
}

void AMwGameMode::Finish()
{
	GetWorld()->GetSubsystem<UMwWorldSubsystem>()->SetStartupMode(false);
	// Game time and weather (runtime step 11): set up once, time passes on any map; the island map shows the sky.
	bool bEnvironment = false;
	if (UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance()))
	{
		const FMwCachePaths Paths = FMwCachePaths::FromCommandLine(FCommandLine::Get());
		bEnvironment = Instance->EnsureContent(Paths.ContentFiles) && Instance->EnsureEnvironment(Paths.FallbackFile, Paths.DataDir);
	}
	if (!bEnvironment)
	{
		UE_LOG(LogMw, Warning, TEXT("no game time and weather: the content or the settings file is missing"));
	}
	if (Target.Kind == EMwCellKind::Interior)
	{
		FinishInterior();
	}
	else
	{
		if (bEnvironment)
		{
			GetWorld()->SpawnActor<AMwSky>();
			// The rain and the effect of a weather hang under the sky of the island map (runtime step 31 portion 2b).
			GetWorld()->SpawnActor<AMwWeatherEffects>();
		}
		FinishExterior();
	}
}

void AMwGameMode::PlacePawn(const FVector& Location, double Yaw)
{
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (APawn* Pawn = PC->GetPawn())
		{
			// Location is the fly camera, MwPawnEyeCm above the feet; a walking pawn stands on the feet with its
			// capsule centre half a capsule above them (plus a little, so it does not start inside the floor).
			const double Down = Pawn->IsA<AMwWalkPawn>() ? MwPawnEyeCm - AMwWalkPawn::CapsuleHalfHeightCmDefault() - 2.0 : 0.0;
			Pawn->SetActorLocation(Location - FVector(0.0, 0.0, Down), false, nullptr, ETeleportType::TeleportPhysics);
		}
		PC->SetControlRotation(FRotator(0.0, Yaw, 0.0));
	}
}

bool AMwGameMode::PlaceAtTargetPosition(FVector WorldOffset)
{
	if (!Target.PosMw.IsSet())
	{
		return false;
	}
	PlacePawn(MwPawnAt(Target.PosMw.GetValue()) + WorldOffset, MwCoords::PlayerYaw(Target.RotDeg.Get(FVector::ZeroVector).Z));
	return true;
}

/* Runtime step 44: the grounding of a door arrival with its diagnostics. The floor is measured before and after
   the grounding when -MWDoorGroundProbe is on; the grounding itself keeps the pawn's own rules (bounded sweep,
   water check, fresh FindFloor). */
void AMwGameMode::GroundDoorArrival(const TCHAR* ProbeLabel, AMwWalkPawn* Walk)
{
	if (!Walk)
	{
		return;
	}
	const bool bProbe = FParse::Param(FCommandLine::Get(), TEXT("MWDoorGroundProbe"));
	UCharacterMovementComponent* Move = Walk->GetCharacterMovement();
	const float Radius = Walk->GetCapsuleComponent()->GetScaledCapsuleRadius();
	const double StartZ = Walk->GetActorLocation().Z;
	bool bInitialFloor = false;
	double InitialGap = 0.0;
	if (bProbe && Move)
	{
		FFindFloorResult Initial;
		Move->ComputeFloorDist(Walk->GetActorLocation(), 200.0f, 200.0f, Initial, Radius);
		bInitialFloor = Initial.IsWalkableFloor();
		InitialGap = Initial.GetDistanceToFloor();
	}
	Walk->GroundAfterDoorArrival();
	if (bProbe && Move)
	{
		// The final gap is measured from the adjusted actual position.
		FFindFloorResult Floor;
		Move->ComputeFloorDist(Walk->GetActorLocation(), 200.0f, 200.0f, Floor, Radius);
		UE_LOG(LogMw, Display, TEXT("%s: floor=%d gap_cm=%.2f falling=%d start_z_cm=%.2f end_z_cm=%.2f initial_floor=%d initial_gap_cm=%.2f"),
			ProbeLabel, Floor.IsWalkableFloor(), Floor.GetDistanceToFloor(), Move->IsFalling(), StartZ,
			Walk->GetActorLocation().Z, bInitialFloor, InitialGap);
	}
}

void AMwGameMode::FinishExterior()
{
	// The island: the nearest mw.Light.MaxShadowed lights shadow, as before runtime step 16. An interior of the
	// "unreal" look turned MegaLights on (MwInteriorEnvironment::Apply); leaving it turns the feature off again.
	MwSetMegaLights(false, TEXT("exterior"));
	UMwWorldSubsystem* Loader = GetWorld()->GetSubsystem<UMwWorldSubsystem>();
	TArray<FString> Failed;
	int32 Built = 0;
	const int32 Radius = MwRing::Radius();
	for (const FIntPoint& Cell : MwRing::Wanted(Target.Grid, Radius, TSet<FIntPoint>(Scene.Cells)))
	{
		if (Loader->FindCell(Cell))
		{
			++Built;
		}
		else
		{
			Failed.AddUnique(FString::Printf(TEXT("%d,%d"), Cell.X, Cell.Y));
		}
	}
	if (Built == 0)
	{
		Fail(FString::Printf(TEXT("Scene %s: no cell could be built from %s (failed: %s). See the log."), *Scene.Name, *CacheRoot, *FString::Join(Failed, TEXT(" "))));
		return;
	}
	if (Failed.Num() > 0)
	{
		UE_LOG(LogMw, Warning, TEXT("scene %s: cells failed to load: %s"), *Scene.Name, *FString::Join(Failed, TEXT(" ")));
	}
	bSceneReady = true;
	// Runtime step 35, P3a: the island beyond the ring of loaded cells, one low resolution mesh per chunk of 8x8
	// cells, no collision, no shadows, built from the LAND records the loader already holds.
	if (const UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance()); Instance && Instance->Content.IsValid())
	{
		// Doors lead from the exterior into interiors and back, so the island of a previous exterior is reused
		// instead of spawned a second time; Build returns at once when the mesh is already there.
		AMwDistantLand* DistantLand = AMwDistantLand::Find(GetWorld());
		if (!DistantLand)
		{
			DistantLand = GetWorld()->SpawnActor<AMwDistantLand>();
			if (DistantLand)
			{
				// A little below the full terrain, so that where both are drawn the full one wins.
				DistantLand->SetActorLocation(FVector(0.0, 0.0, -200.0));
			}
		}
		if (DistantLand)
		{
			DistantLand->SetInInterior(false);
			/* Runtime step 36, 4.1: only the preset that shows the island is worth building it for. The tick of the
			   actor hides the whole thing while mw.gfx.distant is off, so in classic the build only cost a second of
			   the start and a hundred megabytes of meshes nobody draws. Build returns at once when the mesh is already
			   there, so a run that turns mw.gfx.distant on later gets the island at the next exterior entry. */
			if (MwGfx::Current().bDistantLand)
			{
				DistantLand->Build(*Instance->Content);
			}
		}
	}
	if (!PlaceAtTargetPosition())
	{
		// Above the highest land point of the target cell, if it has land and was built.
		TOptional<double> LandTop;
		if (const AMwCell* Cell = Loader->FindCell(Target.Grid))
		{
			if (const UMwTerrainGroundComponent* Ground = Cell->FindComponentByClass<UMwTerrainGroundComponent>(); Ground && Ground->Terrain)
			{
				LandTop = Ground->Terrain->Bounds.GetBox().Max.Z;
			}
		}
		PlacePawn(MwPawnStartExterior(Target.Grid, LandTop), MwCoords::PlayerYaw(0.0));
	}
	// Set water level for walking pawn
	// Runtime step 44: on a door arrival the pawn is grounded immediately - the collision of the built cells is
	// queryable at this point. The transient marker is consumed once; the grounding helper keeps its own
	// no-floor/water fallback.
	const bool bDoorArrival = Target.bDoorArrival;
	Target.bDoorArrival = false;
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (AMwWalkPawn* Walk = Cast<AMwWalkPawn>(PC->GetPawn()))
		{
			TOptional<double> Z = MwWaterLevelZ(false, TOptional<double>());
			Walk->SetWaterLevelZ(Z);
			if (bDoorArrival)
			{
				GroundDoorArrival(TEXT("map door ground probe"), Walk);
			}
		}
	}
	GetWorld()->GetSubsystem<UMwCellStreamer>()->SetFollowPawn(true);
	if (AMwHUD* H = Hud())
	{
		H->Clear();
	}
	UE_LOG(LogMw, Display, TEXT("scene %s ready at %s: %s"), *Scene.Name, *TargetText(Target), *Loader->GetStats().ToString());
}

void AMwGameMode::FinishInterior()
{
	UMwWorldSubsystem* Loader = GetWorld()->GetSubsystem<UMwWorldSubsystem>();
	AMwCell* Cell = Loader->FindInterior(Target.File);
	if (!Cell)
	{
		Fail(FString::Printf(TEXT("Interior %s (%s) could not be built from %s. See the log."), *Target.Name, *Target.File, *CacheRoot));
		return;
	}
	FMwInteriorEnv Env;
	if (Cell->Environment.IsSet())
	{
		Env = Cell->Environment.GetValue();
	}
	else
	{
		UE_LOG(LogMw, Warning, TEXT("interior %s: the document has no environment, black ambient and no fog"), *Target.Name);
		Env.Name = Target.Name;
	}
	const FBox Bounds = Cell->GetComponentsBoundingBox(true);
	MwInteriorEnvironment::Apply(GetWorld(), Env, Bounds, Cell->PlacementOffset.Z);
	// The distant land is the island seen from outside: an interior has no view of it. A run does go from the
	// exterior into an interior and back through a door, so the actor is not destroyed but flagged as inside;
	// FinishExterior clears the flag when the exterior is entered again.
	if (AMwDistantLand* DistantLand = AMwDistantLand::Find(GetWorld()))
	{
		DistantLand->SetInInterior(true);
	}
	if (Env.WaterHeight.IsSet())
	{
		WaterZ = MwCoords::ToUePosition(FVector(0.0, 0.0, Env.WaterHeight.GetValue())).Z + Cell->PlacementOffset.Z;
	}
	bSceneReady = true;
	if (!PlaceAtTargetPosition(Cell->PlacementOffset))
	{
		PlacePawn(MwPawnStartInterior(Bounds), MwCoords::PlayerYaw(0.0));
	}
	// Set water level for walking pawn
	// Runtime step 44: on a door arrival the pawn is grounded immediately - the collision of the built cell is
	// queryable at this point. The transient marker is consumed once; the grounding helper keeps its own
	// no-floor/water fallback. A OneWorld interior entry is not an OpenLevel arrival: it grounds on the next tick.
	const bool bDoorArrival = Target.bDoorArrival;
	Target.bDoorArrival = false;
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (AMwWalkPawn* Walk = Cast<AMwWalkPawn>(PC->GetPawn()))
		{
			Walk->SetWaterLevelZ(MwWaterLevelZ(true, WaterZ));
			if (bOneWorldInterior)
			{
				Walk->ResetMovementAfterTravel();
			}
			if (bDoorArrival)
			{
				GroundDoorArrival(TEXT("interior door ground probe"), Walk);
			}
		}
	}
	if (AMwHUD* H = Hud())
	{
		H->Clear();
	}
	// Watches the camera against the water from now on.
	SetActorTickEnabled(WaterZ.IsSet());
	UE_LOG(LogMw, Display, TEXT("interior %s ready: bounds=%s %s"), *Target.Name, *Bounds.ToString(), *Loader->GetStats().ToString());
}

bool AMwGameMode::IsFlying() const
{
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!PC)
	{
		return false;
	}
	APawn* Pawn = PC->GetPawn();
	return Pawn && Pawn->IsA(AMwFlyPawn::StaticClass());
}

void AMwGameMode::SetFlying(bool bFly)
{
	APlayerController* PC = Cast<APlayerController>(GetWorld()->GetFirstPlayerController());
	if (!PC)
	{
		return;
	}
	APawn* Current = PC->GetPawn();
	if (!Current)
	{
		return;
	}
	UClass* WantedClass = bFly ? AMwFlyPawn::StaticClass() : AMwWalkPawn::StaticClass();
	if (Current->GetClass() == WantedClass)
	{
		return;
	}
	FRotator ControlRot = PC->GetControlRotation();
	FVector NewLocation = Current->GetActorLocation();
	// The fly pawn's origin is an eye MwPawnEyeCm above the ground under it (as PlacePawn puts it); the walking pawn's
	// is the capsule centre: its feet go where that ground is (2 cm up), so a switch at a start point stands on the floor.
	const double FeetToCentreCm = AMwWalkPawn::CapsuleHalfHeightCmDefault() + 2.0;
	NewLocation.Z += bFly ? MwPawnEyeCm - FeetToCentreCm : FeetToCentreCm - MwPawnEyeCm;
	FActorSpawnParameters Params;
	// Touching geometry is no reason to stay without a pawn: moved out if possible, else spawned where asked.
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	APawn* NewPawn = GetWorld()->SpawnActor<APawn>(WantedClass, NewLocation, ControlRot, Params);
	if (!NewPawn)
	{
		return;
	}
	PC->Possess(NewPawn);
	PC->SetControlRotation(ControlRot);
	Current->Destroy();
	UE_LOG(LogMw, Display, TEXT("mode %s"), bFly ? TEXT("fly") : TEXT("walk"));
	if (!bFly)
	{
		if (AMwWalkPawn* Walk = Cast<AMwWalkPawn>(NewPawn))
		{
			bool bInterior = Target.Kind == EMwCellKind::Interior;
			TOptional<double> Z = MwWaterLevelZ(bInterior, WaterZ);
			Walk->SetWaterLevelZ(Z);
		}
	}
}

TOptional<double> AMwGameMode::MwWaterLevelZ(bool bInterior, TOptional<double> InteriorWaterZ)
{
	if (bInterior)
	{
		return InteriorWaterZ;
	}
	return 0.0;
}
