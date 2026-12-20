#include "Camera/PlayerCameraManager.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "TextureResource.h"
#include "Engine/GameViewportClient.h"
#include "Data/MwStats.h"
#include "World/MwScriptWorld.h"
#include "Data/MwScript.h"
#include "Data/MwGrowth.h"
#include "Data/MwWalkRules.h"
#include "Camera/CameraActor.h"
#include "World/MwParticles.h"
#include "Camera/CameraComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Containers/Ticker.h"
#include "Data/MwCachePaths.h"
#include "Data/MwCoords.h"
#include "Data/MwStartState.h"
#include "Engine/Engine.h"
#include "Components/BoxComponent.h"
#include "Engine/DirectionalLight.h"
#include "Components/CapsuleComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "EngineUtils.h"
#include "Game/MwCellListWidget.h"
#include "Game/MwActivate.h"
#include "Game/MwDoorLook.h"
#include "Data/MwOneWorld.h"
#include "Game/MwFlyPawn.h"
#include "Game/MwGameInstance.h"
#include "Game/MwGameMode.h"
#include "Game/MwWalkPawn.h"
#include "Game/MwHUD.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "MwLog.h"
#include "RHI.h"
#include "Dom/JsonObject.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "RenderTimer.h"
#include "UnrealClient.h"
#include "UI/MwUiScale.h"
#include "UI/MwDialogueFake.h"
#include "UI/MwMainMenu.h"
#include "UI/MwStartScreen.h"
#include "UI/MwJournalWindow.h"
#include "UI/MwSaveLoadWindow.h"
#include "UI/MwUiItemGrid.h"
#include "UI/MwUiItemWindows.h"
#include "UI/MwUiSubsystem.h"
#include "UI/MwUiTheme.h"
#include "UI/MwUiWindow.h"
#include "UI/MwUiWindowCommands.h"
#include "UI/MwUiWidgets.h"
#include "UI/MwDialogueWindow.h"
#include "World/MwDialogueView.h"
#include "World/MwSound.h"
#include "World/MwDialogueSession.h"
#include "UI/SMwText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "World/MwCell.h"
#include "World/MwCellParticles.h"
#include "World/MwActivatableComponent.h"
#include "World/MwActorColliderComponent.h"
#include "World/MwCellStreamer.h"
#include "World/MwClouds.h"
#include "World/MwCreatureComponent.h"
#include "World/MwGfx.h"
#include "World/MwRain.h"
#include "World/MwRainOcclusion.h"
#include "World/MwWeatherEffects.h"
#include "World/MwDoorComponent.h"
#include "World/MwFlyPlan.h"
#include "World/MwNpcComponent.h"
#include "World/MwScriptProfile.h"
#include "World/MwQuestRun.h"
#include "World/MwWorldSubsystem.h"
#include "World/MwWorldState.h"
#include "Data/MwBsa.h"
#include "Data/MwCellSource.h"
#include "Data/MwContent.h"
#include "Data/MwDialogue.h"
#include "Data/MwGameTime.h"
#include "Data/MwSaveFormat.h"
#include "World/MwSaveGame.h"
#include "Data/MwJournal.h"
#include "Misc/SecureHash.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Data/MwTextureSource.h"
#include "Data/MwImage.h"
#include "Data/MwDds.h"
#include "Data/MwNif.h"
#include "Components/BoxComponent.h"
#include "RenderingThread.h"
#include "Data/MwSceneSource.h"
#include "Data/MwTerrain.h"
#include "Data/MwSceneRules.h"
#include "Data/MwNifMesh.h"
#include "Data/MwMeshCompare.h"
#include "Data/MwGlb.h"
#include "Data/MwBitmapFont.h"
#include "UI/MwUiAssets.h"
#include "UI/SMwText.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/Layout/SBox.h"
#include "Engine/Texture2D.h"

namespace
{
	struct FView
	{
		const TCHAR* Name;
		FVector From;
		FRotator Rotation;
	};

	// The cameras of stage 2 (runtime/cache/reports/stage2_shots/lumen_hw): location, pitch, yaw.
	const FView Views[] = {
		{TEXT("strider"), FVector(-13281, 104087, 500), FRotator(3, -78, 0)},
		{TEXT("lagoon"), FVector(-20556, 96487, 1200), FRotator(-12, 45, 0)},
		{TEXT("over_sw"), FVector(-26556, 90487, 5000), FRotator(-22, 45, 0)},
		{TEXT("over_ne"), FVector(-8556, 108487, 5000), FRotator(-22, -135, 0)},
		{TEXT("horizon"), FVector(-13281, 104087, 900), FRotator(-4, 90, 0)},
		{TEXT("under"), FVector(-17500, 108000, -200), FRotator(5, -90, 0)},
		{TEXT("town"), FVector(-14556, 102487, 1500), FRotator(-18, -135, 0)},
		// Fog at the edge of the ring, runtime step 3: 5000 cm up, 0.1 cell inside the cell, looking across the near
		// border, so the nearest ring edge (2.1 cells, 24579 cm) is in frame. Land: cell -3,-1 (north of Balmora), south
		// border, where no ridge hides the ground at the edge. Sea: cell -8,-12 (west of Seyda Neen), west border.
		{TEXT("high_land"), FVector(-31602, 10534, 5000), FRotator(-10, 90, 0)},
		{TEXT("high_sea"), FVector(-92464, 134600, 5000), FRotator(-10, 180, 0)},
		// The sky, runtime step 11: from above the town to the east (sunrise side), to the west and steeply up to the
		// south (the sun's arc leans south).
		{TEXT("sky_east"), FVector(-14556, 102487, 3000), FRotator(30, 10, 0)},
		{TEXT("sky_west"), FVector(-14556, 102487, 3000), FRotator(30, 170, 0)},
		{TEXT("sky_up"), FVector(-14556, 102487, 3000), FRotator(65, 90, 0)},
		{TEXT("sky_north"), FVector(-14556, 102487, 3000), FRotator(60, -90, 0)},
	};

	UWorld* GameWorld();
	FString LightsText(UWorld* World);
	FString CurrentCellText(UWorld* World);

	/* The commands of a run come in with -ExecCmds, before the world and its cells exist: wait for the scene and
	   for the loader to be idle (the way mw.npcs does), then do the work once. DelayFrames waits that many frames
	   of an idle loader first, so one run can say "move the pawn, let him look, then look and activate" and
	   "travel away, travel back, look again": the frames only count while the loader is idle, so a command does not
	   run in the middle of a travel. */
	void MwWhenWorldReady(TFunction<void(UWorld*)>&& Fn, const TCHAR* What, int32 Frames = 1800, int32 DelayFrames = 0)
	{
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Fn, What, Frames, DelayFrames](float) mutable -> bool
		{
			UWorld* World = GameWorld();
			const AMwGameMode* Mode = World ? Cast<AMwGameMode>(World->GetAuthGameMode()) : nullptr;
			UMwWorldSubsystem* Loader = World ? World->GetSubsystem<UMwWorldSubsystem>() : nullptr;
			if (!Mode || !Mode->IsSceneReady() || !Loader || !Loader->IsIdle())
			{
				return --Frames > 0;
			}
			if (DelayFrames > 0)
			{
				--DelayFrames;
				return --Frames > 0;
			}
			Fn(World);
			return false;
		}));
	}

	// The after=<frames> argument of the look, inventory and travel commands: frames to wait once the cells are ready.
	int32 MwAfterArg(const TArray<FString>& Args)
	{
		for (const FString& Arg : Args)
		{
			if (Arg.StartsWith(TEXT("after=")))
			{
				return FMath::Max(0, FCString::Atoi(*Arg.Mid(6)));
			}
		}
		return 0;
	}

	// Where to put a camera to see a light: up to 300 cm from it, horizontally, towards the middle of the cell if that
	// way is free, else the freest of eight directions. A trace stops the camera 20 cm short of the first wall (a hit
	// nearer than 30 cm is the light's own fixture), so it is never behind a wall, and a light in the middle of the
	// cell (no direction towards it) still gets a camera off the light.
	FVector LightViewFrom(UWorld* World, const FVector& Light, const FVector& Middle)
	{
		constexpr double Reach = 300.0, Margin = 20.0, OwnFixture = 30.0;
		TArray<FVector> Directions;
		const FVector Toward = FVector(Middle.X - Light.X, Middle.Y - Light.Y, 0.0).GetSafeNormal();
		if (!Toward.IsNearlyZero())
		{
			Directions.Add(Toward);
		}
		for (int32 Step = 0; Step < 8; ++Step)
		{
			const double Angle = Step * UE_DOUBLE_PI / 4.0;
			Directions.Add(FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.0));
		}
		FCollisionQueryParams Params(SCENE_QUERY_STAT(MwShotCamera), false);
		FVector Best = Light + Directions[0] * Margin;
		double BestClear = -1.0;
		for (const FVector& Direction : Directions)
		{
			double Clear = Reach;
			TArray<FHitResult> Hits;
			World->LineTraceMultiByChannel(Hits, Light, Light + Direction * Reach, ECC_Visibility, Params);
			for (const FHitResult& Hit : Hits)
			{
				if (Hit.bBlockingHit && Hit.Distance >= OwnFixture)
				{
					Clear = FMath::Max(Hit.Distance - Margin, Margin);
					break;
				}
			}
			if (Clear > BestClear)
			{
				BestClear = Clear;
				Best = Light + Direction * Clear;
			}
			if (Clear >= Reach)
			{
				break;
			}
		}
		return Best;
	}

	// A point under the water of the cell: of a grid over the cell's bounds the one nearest to Near where a floor lies
	// at least 60 cm below the water plane (a trace down from the plane finds it; open void outside the rooms finds
	// nothing and does not count), 10 cm above the floor at most 100 cm below the plane. Without such a point: under Near.
	FVector UnderWaterPoint(UWorld* World, const FBox& Bounds, const FVector& Near, double WaterZ)
	{
		constexpr int32 Grid = 12;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(MwShotWater), false);
		FVector Best = FVector(Near.X, Near.Y, WaterZ - 100.0);
		double BestDistance = DBL_MAX;
		for (int32 Ix = 0; Ix <= Grid; ++Ix)
		{
			for (int32 Iy = 0; Iy <= Grid; ++Iy)
			{
				const double X = FMath::Lerp(Bounds.Min.X, Bounds.Max.X, double(Ix) / Grid);
				const double Y = FMath::Lerp(Bounds.Min.Y, Bounds.Max.Y, double(Iy) / Grid);
				const double Distance = FVector2D::DistSquared(FVector2D(X, Y), FVector2D(Near.X, Near.Y));
				if (Distance >= BestDistance)
				{
					continue;
				}
				FHitResult Hit;
				const FVector Top(X, Y, WaterZ - 1.0);
				const bool bFloor = World->LineTraceSingleByChannel(Hit, Top, Top - FVector(0.0, 0.0, 5000.0), ECC_Visibility, Params);
				// No floor, inside geometry at the plane, or the floor within 60 cm of it: not a point to swim in.
				if (!bFloor || Hit.bStartPenetrating || Hit.Distance < 60.0)
				{
					continue;
				}
				BestDistance = Distance;
				Best = FVector(X, Y, WaterZ - FMath::Min(100.0, Hit.Distance - 10.0));
			}
		}
		return Best;
	}

	void Shoot(UWorld* World, bool bQuit, const FString& Folder)
	{
		const FString Dir = FMwCachePaths::FromCommandLine(FCommandLine::Get()).Root / TEXT("reports") / Folder;
		TWeakObjectPtr<UWorld> WeakWorld = World;
		TWeakObjectPtr<ACameraActor> Camera;
		int32 View = -2, Frames = 0, Samples = 0;
		bool bPending = false;
		double GpuMs = 0;
		TArray<FView> List(Views, UE_ARRAY_COUNT(Views));
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([=](float) mutable
		{
			UWorld* W = WeakWorld.Get();
			if (!W)
			{
				// A start in an interior (-MWStart) opens the interior map after the command: shoot there instead.
				W = View == -2 ? GameWorld() : nullptr;
				if (!W)
				{
					return View == -2;
				}
				WeakWorld = W;
			}
			const AMwGameMode* Mode = Cast<AMwGameMode>(W->GetAuthGameMode());
			if (!Mode || !Mode->IsSceneReady())
			{
				return true;
			}
			if (View == -2)
			{
				// First shot: the player's own camera at the start position, to judge the start yaw.
				View = -1;
				Frames = 240;
				// In an interior the island views mean nothing: views of its lights and, with water, one from under it.
				for (TActorIterator<AMwCell> It(W); It; ++It)
				{
					if (!It->InteriorFile.IsEmpty())
					{
						List.Reset();
						const APawn* Pawn = W->GetFirstPlayerController()->GetPawn();
						// Three lights of the cell (first, middle, last), each seen from up to 300 cm away, inside the room
						// (see LightViewFrom): the light of the sources on the frames.
						TInlineComponentArray<UPointLightComponent*> CellLights(*It);
						const FBox Bounds = It->GetComponentsBoundingBox(true);
						const TCHAR* LightNames[] = {TEXT("light1"), TEXT("light2"), TEXT("light3")};
						const int32 Picks = FMath::Min(3, CellLights.Num());
						for (int32 Pick = 0; Pick < Picks; ++Pick)
						{
							const FVector Light = CellLights[Picks == 1 ? 0 : Pick * (CellLights.Num() - 1) / (Picks - 1)]->GetComponentLocation();
							const FVector From = LightViewFrom(W, Light, Bounds.GetCenter());
							List.Add({LightNames[Pick], From, (Light - From).Rotation() + FRotator(-15, 0, 0)});
						}
						if (It->Environment.IsSet() && It->Environment->WaterHeight.IsSet() && Pawn)
						{
							const double WaterZ = MwCoords::ToUePosition(FVector(0.0, 0.0, It->Environment->WaterHeight.GetValue())).Z;
							List.Add({TEXT("water"), UnderWaterPoint(W, Bounds, Picks > 0 ? CellLights[0]->GetComponentLocation() : Pawn->GetActorLocation(), WaterZ), FRotator(10, Pawn->GetControlRotation().Yaw, 0)});
						}
						break;
					}
				}
				return true;
			}
			// In the frame countdown: do not count down while the ring around the new place is loading.
			if (!W->GetSubsystem<UMwWorldSubsystem>()->IsIdle())
			{
				return true;
			}
			if (!bPending && Frames <= 60 && Frames > 0)
			{
				GpuMs += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
				++Samples;
			}
			if (--Frames > 0)
			{
				return true;
			}
			if (View >= -1 && !bPending)
			{
				// The request is served at the end of a later frame: the camera stays until then.
				const TCHAR* Name = View < 0 ? TEXT("start") : List[View].Name;
				const FString File = Dir / FString(Name) + TEXT(".png");
				FScreenshotRequest::RequestScreenshot(File, false, false);
				UE_LOG(LogMw, Display, TEXT("shot %s gpu_ms=%.2f lights=%s cell=%s file=%s"), Name, Samples ? GpuMs / Samples : -1.0, *LightsText(W), *CurrentCellText(W), *File);
				GpuMs = 0;
				Samples = 0;
				bPending = true;
				Frames = 30;
				return true;
			}
			bPending = false;
			if (++View >= List.Num())
			{
				W->GetFirstPlayerController()->SetViewTarget(W->GetFirstPlayerController()->GetPawn());
				if (bQuit)
				{
					FPlatformMisc::RequestExit(false, TEXT("mw.shots"));
				}
				return false;
			}
			if (!Camera.IsValid())
			{
				ACameraActor* C = W->SpawnActor<ACameraActor>();
				C->GetCameraComponent()->PostProcessSettings.bOverride_MotionBlurAmount = true;
				C->GetCameraComponent()->PostProcessSettings.MotionBlurAmount = 0.f;
				C->GetCameraComponent()->SetConstraintAspectRatio(false);
				C->GetCameraComponent()->SetFieldOfView(90.f);
				W->GetFirstPlayerController()->SetViewTarget(C);
				Camera = C;
			}
			W->GetFirstPlayerController()->GetPawn()->SetActorLocation(List[View].From);
			Camera->SetActorLocationAndRotation(List[View].From, List[View].Rotation);
			// Lumen and exposure need time after a camera cut.
			Frames = View == 0 ? 600 : 240;
			return true;
		}));
	}

	// Frame time sums and maxima for one leg, ms.
	struct FLegTimes
	{
		int32 Frames = 0;
		double Sum = 0.0, Max = 0.0, GpuSum = 0.0, GpuMax = 0.0, GameSum = 0.0, GameMax = 0.0, RenderSum = 0.0, RenderMax = 0.0;
		// The frames of the last two seconds and the lowest frame rate over such a window, the budget of the graphics
		// pass is written in it. The first 5 s are left out: the stall of the first frames is counted by max_ms.
		TArray<double> Recent;
		int32 RecentHead = 0;
		double RecentSum = 0.0, Worst2sFps = 0.0;

		void Add(double FrameMs)
		{
			const double GpuMs = FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
			const double GameMs = FPlatformTime::ToMilliseconds(GGameThreadTime);
			const double RenderMs = FPlatformTime::ToMilliseconds(GRenderThreadTime);
			++Frames;
			Sum += FrameMs;
			Max = FMath::Max(Max, FrameMs);
			GpuSum += GpuMs;
			GpuMax = FMath::Max(GpuMax, GpuMs);
			GameSum += GameMs;
			GameMax = FMath::Max(GameMax, GameMs);
			RenderSum += RenderMs;
			RenderMax = FMath::Max(RenderMax, RenderMs);
			if (Sum < 5000.0)
			{
				return;
			}
			Recent.Add(FrameMs);
			RecentSum += FrameMs;
			while (RecentSum - Recent[RecentHead] >= 2000.0)
			{
				RecentSum -= Recent[RecentHead++];
			}
			if (RecentSum >= 2000.0)
			{
				const double Fps = double(Recent.Num() - RecentHead) * 1000.0 / RecentSum;
				Worst2sFps = Worst2sFps > 0.0 ? FMath::Min(Worst2sFps, Fps) : Fps;
			}
		}

		FString ToString() const
		{
			const double N = FMath::Max(Frames, 1);
			return FString::Printf(TEXT("frames=%d avg_ms=%.2f max_ms=%.2f gpu_avg_ms=%.2f gpu_max_ms=%.2f gt_avg_ms=%.2f gt_max_ms=%.2f rt_avg_ms=%.2f rt_max_ms=%.2f worst_2s_fps=%.1f"),
				Frames, Sum / N, Max, GpuSum / N, GpuMax, GameSum / N, GameMax, RenderSum / N, RenderMax, Worst2sFps);
		}
	};

	void Fly(UWorld* World, double Speed, bool bQuit, const FMwFlyPlan& Plan, bool bMemReport = false)
	{
		TWeakObjectPtr<UWorld> WeakWorld = World;
		int32 Leg = 0, HitchesAtLeg = 0;
		double Last = 0.0, LastMemLine = 0.0;
		FLegTimes Times;
		const FVector ShortTarget = Plan.ShortCm > 0.0 ? MwFlyShortTarget(Plan) : FVector::ZeroVector;
		bool bStarted = false, bArrived = false;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([=](float) mutable
		{
			UWorld* W = WeakWorld.Get();
			const AMwGameMode* Mode = W ? Cast<AMwGameMode>(W->GetAuthGameMode()) : nullptr;
			if (!W)
			{
				return false;
			}
			if (!Mode || !Mode->IsSceneReady())
			{
				return true;
			}
			UMwWorldSubsystem* Loader = W->GetSubsystem<UMwWorldSubsystem>();
			const UMwCellStreamer* Streamer = W->GetSubsystem<UMwCellStreamer>();
			APawn* Pawn = W->GetFirstPlayerController() ? W->GetFirstPlayerController()->GetPawn() : nullptr;
			if (!Pawn)
			{
				return true;
			}
			const double Now = FPlatformTime::Seconds();
			if (!bStarted)
			{
				bStarted = true;
				Pawn->SetActorLocation(MwFlyWaypointUe(MwFlyRoute[0]));
				UE_LOG(LogMw, Display, TEXT("fly start live: %s"), *Loader->LiveString());
				UE_LOG(LogMw, Display, TEXT("fly start mem: %s %s"), *Loader->LiveString(), *Loader->MemLineString());
				Leg = 1;
				Last = Now;
				HitchesAtLeg = Streamer->GetHitches();
				return true;
			}
			const double Dt = Now - Last;
			Last = Now;
			if (bArrived)
			{
				// The last leg is over: wait for the loader to settle, then report memory. 'short' stops on the way,
				// not at the start.
				if (!Loader->IsIdle())
				{
					return true;
				}
				Loader->SweepIfIdle();
				const FPlatformMemoryStats Memory = FPlatformMemory::GetStats();
				// What the caches and the object hash hold when the fly is over: the counters of the leak hunt, after a
				// sweep and a collector pass (runtime step 19, portion 6).
				UE_LOG(LogMw, Display, TEXT("fly done mem: %s %s"), *Loader->LiveString(), *Loader->MemLineString());
				if (bMemReport)
				{
					// The engine's own report: it names the memory of every allocator and every UObject class, which is
					// how the 4 GB of the dressed people are placed in the process (runtime step 19, portion 6).
					GEngine->Exec(W, TEXT("memreport -full"));
				}
				// mode= and legs= come before hitches=: the tail of the line, which the acceptance reports compare with
				// the older steps, stays exactly as it was.
				UE_LOG(LogMw, Display, TEXT("fly done live: %s mode=%s legs=%d hitches=%d mem_used_mb=%.0f mem_peak_mb=%.0f"), *Loader->LiveString(), *Plan.Mode, Plan.Legs,
					Streamer->GetHitches(), Memory.UsedPhysical / (1024.0 * 1024.0), Memory.PeakUsedPhysical / (1024.0 * 1024.0));
				UE_LOG(LogMw, Display, TEXT("fly done load summary: %s"), *Loader->GetStats().ToString());
				if (bQuit)
				{
					FPlatformMisc::RequestExit(false, TEXT("mw.fly"));
				}
				return false;
			}
			Times.Add(Dt * 1000.0);
			// Every two seconds of the fly: the counters that can grow per cell, with the memory of the process, so a
			// line of a short fly says which of them does not come back when the cell behind goes (runtime step 19).
			if (Now - LastMemLine >= 2.0)
			{
				LastMemLine = Now;
				UE_LOG(LogMw, Display, TEXT("fly mem %s %s"), *Loader->LiveString(), *Loader->MemLineString());
			}
			const FVector Target = Plan.ShortCm > 0.0 ? ShortTarget : MwFlyWaypointUe(MwFlyRoute[Leg]);
			const FVector ToTarget = Target - Pawn->GetActorLocation();
			const double Step = Speed * FMath::Min(Dt, 0.1);
			if (ToTarget.Size() > Step)
			{
				Pawn->SetActorLocation(Pawn->GetActorLocation() + ToTarget.GetSafeNormal() * Step);
				W->GetFirstPlayerController()->SetControlRotation(ToTarget.Rotation());
				return true;
			}
			Pawn->SetActorLocation(Target);
			UE_LOG(LogMw, Display, TEXT("fly leg %s %s hitches=%d"), MwFlyRoute[Leg].Name, *Times.ToString(), Streamer->GetHitches() - HitchesAtLeg);
			Times = FLegTimes();
			HitchesAtLeg = Streamer->GetHitches();
			bArrived = ++Leg > Plan.Legs;
			return true;
		}));
	}
}

namespace
{
	// "<lights> shadowed=<n>": the cell lights of the world and how many cast shadows.
	FString LightsText(UWorld* World)
	{
		int32 Lights = 0, Shadowed = 0;
		for (TActorIterator<AMwCell> It(World); It; ++It)
		{
			TInlineComponentArray<UPointLightComponent*> CellLights(*It);
			for (const UPointLightComponent* Light : CellLights)
			{
				++Lights;
				Shadowed += Light->CastShadows ? 1 : 0;
			}
		}
		return FString::Printf(TEXT("%d shadowed=%d"), Lights, Shadowed);
	}

	// The interior on the interior map; on the island the cell under the pawn: "<name> x,y" or "x,y".
	FString CurrentCellText(UWorld* World)
	{
		for (TActorIterator<AMwCell> It(World); It; ++It)
		{
			if (!It->InteriorFile.IsEmpty())
			{
				return It->Environment.IsSet() ? It->Environment->Name : It->InteriorFile;
			}
		}
		const APlayerController* PC = World->GetFirstPlayerController();
		const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		const AMwGameMode* Mode = Cast<AMwGameMode>(World->GetAuthGameMode());
		if (!Pawn || !Mode)
		{
			return TEXT("none");
		}
		const FIntPoint Grid = MwCoords::GridOf(MwCoords::ToMwPosition(Pawn->GetActorLocation()));
		const FString GridText = FString::Printf(TEXT("%d,%d"), Grid.X, Grid.Y);
		const FMwTravelTarget Target = MwTravelTargetFor(Mode->GetScene().Index, GridText);
		return Target.Name.IsEmpty() ? GridText : Target.Name + TEXT(" ") + GridText;
	}
}

static FAutoConsoleCommandWithWorldAndArgs GMwShots(
	TEXT("mw.shots"),
	TEXT("Shoots the control views into <cache>/reports/<dir> (default shots) when the scene is ready; dir=<folder>, 'quit' exits afterwards"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		FString Folder = TEXT("shots");
		for (const FString& Arg : Args)
		{
			FParse::Value(*Arg, TEXT("dir="), Folder);
		}
		if (AMwGameMode* Mode = Cast<AMwGameMode>(World->GetAuthGameMode()))
		{
			Mode->SetFlying(true);
		}
		Shoot(World, Args.Contains(TEXT("quit")), Folder);
	}));

namespace
{
	// The interiors of mw.light_views (runtime step 16): names of the scene index, checked in Morrowind.esm with
	// tools/tes3tool. The slug is the file name; the cell is what the command travels to.
	struct FLightViewName
	{
		const TCHAR* Slug;
		const TCHAR* Cell;
	};
	const FLightViewName LightViewNames[] = {
		{TEXT("office"), TEXT("Seyda Neen, Census and Excise Office")},
		{TEXT("vassamsi"), TEXT("Vassamsi Grotto")},
		{TEXT("adanumuran"), TEXT("Adanumuran")},
		{TEXT("eight_plates"), TEXT("Balmora, Eight Plates")},
		{TEXT("arkngthand"), TEXT("Arkngthand, Cells of Hollow Hand")},
		{TEXT("andrano"), TEXT("Andrano Ancestral Tomb")},
	};

	// The interior cell of the map built from File (an interior map holds one). Comparing the file, not the name:
	// mw.crawl does the same, and the name of the document may differ from the name of the index.
	AMwCell* InteriorCell(UWorld* World, const FString& File)
	{
		for (TActorIterator<AMwCell> It(World); It; ++It)
		{
			if (It->InteriorFile.Equals(File, ESearchCase::IgnoreCase))
			{
				return *It;
			}
		}
		return nullptr;
	}

	// Sets a cvar through the console, so its OnChanged callback runs: mw.Light.Look re-applies the interior look.
	void SetLookVar(UWorld* World, const TCHAR* Name, int32 Value)
	{
		if (GEngine)
		{
			GEngine->Exec(World, *FString::Printf(TEXT("%s %d"), Name, Value));
		}
	}

	// A measured variant of one interior: the look (0 openmw, 1 unreal) and MegaLights (mw.Light.InteriorMegaLights,
	// -1 for the openmw look, which has none). The label names the frame file: 0, 1m0, 1m1.
	struct FLightViewVariant
	{
		int32 Look;
		int32 Mega;
		FString Label;
	};

	// The cameras of one interior: the point the pawn starts at, and one looking at the light of the cell nearest to
	// it (LightViewFrom keeps the camera inside the room).
	TArray<FView> InteriorShots(UWorld* World, AMwCell* Cell)
	{
		TArray<FView> Shots;
		APlayerController* PC = World->GetFirstPlayerController();
		APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		const FBox Bounds = Cell->GetComponentsBoundingBox(true);
		const FVector Start = Pawn ? Pawn->GetActorLocation() : Bounds.GetCenter();
		Shots.Add({TEXT("start"), Start, PC ? PC->GetControlRotation() : FRotator(0.0, 0.0, 0.0)});
		TInlineComponentArray<UPointLightComponent*> CellLights(Cell);
		UPointLightComponent* Nearest = nullptr;
		double Best = -1.0;
		for (UPointLightComponent* Light : CellLights)
		{
			const double Distance = FVector::DistSquared(Light->GetComponentLocation(), Start);
			if (Best < 0.0 || Distance < Best)
			{
				Best = Distance;
				Nearest = Light;
			}
		}
		if (Nearest)
		{
			const FVector Light = Nearest->GetComponentLocation();
			const FVector From = LightViewFrom(World, Light, Bounds.GetCenter());
			Shots.Add({TEXT("light"), From, (Light - From).Rotation() + FRotator(-10.0, 0.0, 0.0)});
		}
		return Shots;
	}

	// mw.light_views: travels to the interiors of LightViewNames, settles, saves a frame of each variant and logs the
	// GPU ms of the last frames before the frame. The look and MegaLights are set through their cvars, whose change
	// re-applies the environment of the cell, so every variant is measured on one build in one run.
	enum class ELightViewStage : uint8 { Travel, Wait, Camera, Settle, Shot };

	void LightViews(bool bQuit, const FString& Folder, const TArray<FLightViewVariant>& Variants, const TArray<FLightViewName>& Names,
		int32 SettleFrames)
	{
		const FString Dir = FMwCachePaths::FromCommandLine(FCommandLine::Get()).Root / TEXT("reports") / Folder;
		int32 View = 0, Shot = 0, Variant = 0;
		int32 Frames = 0, Samples = 0;
		double GpuMs = 0.0, TravelStarted = 0.0;
		bool bPending = false;
		ELightViewStage Stage = ELightViewStage::Travel;
		FObjectKey FromWorld;
		FString PendingFile;
		TArray<FView> Shots;
		TWeakObjectPtr<ACameraActor> Camera;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([=](float) mutable -> bool
		{
			UWorld* W = GameWorld();
			AMwGameMode* Mode = W ? Cast<AMwGameMode>(W->GetAuthGameMode()) : nullptr;
			UMwGameInstance* Instance = W ? Cast<UMwGameInstance>(W->GetGameInstance()) : nullptr;
			if (!Mode || !Instance || !Mode->IsSceneReady() || !W->GetSubsystem<UMwWorldSubsystem>()->IsIdle())
			{
				return true;
			}
			const double Now = FPlatformTime::Seconds();
			if (Stage == ELightViewStage::Travel)
			{
				if (View >= Names.Num())
				{
					UE_LOG(LogMw, Display, TEXT("light_views done views=%d variants=%d dir=%s"), Names.Num(), Variants.Num(), *Dir);
					if (bQuit)
					{
						FPlatformMisc::RequestExit(false, TEXT("mw.light_views"));
					}
					return false;
				}
				const FMwTravelTarget Target = MwTravelTargetFor(Mode->GetScene().Index, Names[View].Cell);
				if (Target.Kind == EMwCellKind::None)
				{
					UE_LOG(LogMw, Error, TEXT("light_view %s cell=%s failed: the scene has no such cell"), Names[View].Slug, Names[View].Cell);
					++View;
					return true;
				}
				PendingFile = Target.File;
				if (AMwCell* Cell = InteriorCell(W, PendingFile))
				{
					// The cell is already open (a run started with -MWStart at the first view).
					Shots = InteriorShots(W, Cell);
					Shot = 0;
					Variant = 0;
					Stage = ELightViewStage::Camera;
					return true;
				}
				Mode->SetFlying(true);
				FromWorld = FObjectKey(W);
				TravelStarted = Now;
				Stage = ELightViewStage::Wait;
				Instance->Travel(W, Target);
				return true;
			}
			if (Stage == ELightViewStage::Wait)
			{
				if (FObjectKey(W) == FromWorld)
				{
					if (Now - TravelStarted > 120.0)
					{
						UE_LOG(LogMw, Error, TEXT("light_view %s cell=%s failed: the cell did not open in 120 s"), Names[View].Slug, Names[View].Cell);
						++View;
						Stage = ELightViewStage::Travel;
					}
					return true;
				}
				AMwCell* Cell = InteriorCell(W, PendingFile);
				if (!Cell)
				{
					UE_LOG(LogMw, Error, TEXT("light_view %s cell=%s failed: the map has no interior cell"), Names[View].Slug, Names[View].Cell);
					++View;
					Stage = ELightViewStage::Travel;
					return true;
				}
				Shots = InteriorShots(W, Cell);
				Shot = 0;
				Variant = 0;
				Stage = ELightViewStage::Camera;
				return true;
			}
			if (Stage == ELightViewStage::Camera)
			{
				if (Shot >= Shots.Num())
				{
					UE_LOG(LogMw, Display, TEXT("light_view %s cell=%s done shots=%d variants=%d"), Names[View].Slug, Names[View].Cell, Shots.Num(), Variants.Num());
					++View;
					Stage = ELightViewStage::Travel;
					return true;
				}
				if (!Camera.IsValid())
				{
					ACameraActor* C = W->SpawnActor<ACameraActor>();
					C->GetCameraComponent()->PostProcessSettings.bOverride_MotionBlurAmount = true;
					C->GetCameraComponent()->PostProcessSettings.MotionBlurAmount = 0.f;
					C->GetCameraComponent()->SetConstraintAspectRatio(false);
					C->GetCameraComponent()->SetFieldOfView(90.f);
					W->GetFirstPlayerController()->SetViewTarget(C);
					Camera = C;
				}
				Camera->SetActorLocationAndRotation(Shots[Shot].From, Shots[Shot].Rotation);
				// The pawn too: the shadow policy shadows the lights nearest to it (MwApplyShadowPolicy).
				if (APawn* Pawn = W->GetFirstPlayerController()->GetPawn())
				{
					Pawn->SetActorLocation(Shots[Shot].From);
				}
				// Both cvars go through the console: their change re-applies the environment, which switches
				// r.MegaLights.EnableForProject and, with it, the shadow policy of the cell's lights.
				SetLookVar(W, TEXT("mw.Light.Look"), Variants[Variant].Look);
				if (Variants[Variant].Mega >= 0)
				{
					SetLookVar(W, TEXT("mw.Light.InteriorMegaLights"), Variants[Variant].Mega);
				}
				Frames = SettleFrames;
				Samples = 0;
				GpuMs = 0.0;
				Stage = ELightViewStage::Settle;
				return true;
			}
			if (Stage == ELightViewStage::Settle)
			{
				if (Frames <= 60)
				{
					GpuMs += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
					++Samples;
				}
				if (--Frames > 0)
				{
					return true;
				}
				Stage = ELightViewStage::Shot;
				return true;
			}
			if (bPending)
			{
				// The screenshot is served at the end of a later frame.
				if (--Frames > 0)
				{
					return true;
				}
				bPending = false;
				if (++Variant < Variants.Num())
				{
					SetLookVar(W, TEXT("mw.Light.Look"), Variants[Variant].Look);
					if (Variants[Variant].Mega >= 0)
					{
						SetLookVar(W, TEXT("mw.Light.InteriorMegaLights"), Variants[Variant].Mega);
					}
					Frames = SettleFrames / 2;
					Samples = 0;
					GpuMs = 0.0;
					Stage = ELightViewStage::Settle;
					return true;
				}
				Variant = 0;
				++Shot;
				Stage = ELightViewStage::Camera;
				return true;
			}
			const FString File = Dir / FString::Printf(TEXT("%s_%s_%s.png"), Names[View].Slug, Shots[Shot].Name, *Variants[Variant].Label);
			FScreenshotRequest::RequestScreenshot(File, false, false);
			UE_LOG(LogMw, Display, TEXT("light_view %s %s cell=%s look=%d mega=%d gpu_ms=%.2f lights=%s at=%.0f,%.0f,%.0f file=%s"),
				Names[View].Slug, Shots[Shot].Name, Names[View].Cell, Variants[Variant].Look, Variants[Variant].Mega,
				Samples ? GpuMs / Samples : -1.0, *LightsText(W), Shots[Shot].From.X, Shots[Shot].From.Y, Shots[Shot].From.Z, *File);
			bPending = true;
			Frames = 30;
			return true;
		}));
	}
}

static FAutoConsoleCommandWithWorldAndArgs GMwLightViews(
	TEXT("mw.light_views"),
	TEXT("Travels to the interiors of the step 16 set, settles, saves <cache>/reports/<dir>/<view>_<shot>_<variant>.png and logs the GPU ms; "
		"dir=<folder>, look=all|0|1 (0 openmw, 1 unreal), mega=all|0|1 (mw.Light.InteriorMegaLights, only with look 1), "
		"views=<name substring>, repeatable, settle=<frames>, 'quit' exits afterwards"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		FString Folder = TEXT("light_views"), LookText = TEXT("all"), MegaText = TEXT("1");
		TArray<FString> Filters;
		int32 SettleFrames = 0;
		for (const FString& Arg : Args)
		{
			FString Value;
			FParse::Value(*Arg, TEXT("dir="), Folder);
			FParse::Value(*Arg, TEXT("look="), LookText);
			FParse::Value(*Arg, TEXT("mega="), MegaText);
			if (FParse::Value(*Arg, TEXT("views="), Value) && !Value.IsEmpty())
			{
				Filters.Add(Value);
			}
			FParse::Value(*Arg, TEXT("settle="), SettleFrames);
		}
		TArray<int32> Looks;
		if (LookText.Equals(TEXT("all"), ESearchCase::IgnoreCase))
		{
			Looks.Add(0);
			Looks.Add(1);
		}
		else
		{
			Looks.Add(FMath::Clamp(FCString::Atoi(*LookText), 0, 1));
		}
		TArray<int32> Megas;
		if (MegaText.Equals(TEXT("all"), ESearchCase::IgnoreCase))
		{
			Megas.Add(0);
			Megas.Add(1);
		}
		else
		{
			Megas.Add(FMath::Clamp(FCString::Atoi(*MegaText), 0, 1));
		}
		// The variants to shoot in every interior: the openmw look once (it has no MegaLights at all), the unreal look
		// with each MegaLights value. The label is the file name: 0, 1m0, 1m1.
		TArray<FLightViewVariant> Variants;
		for (const int32 Look : Looks)
		{
			if (Look == 0)
			{
				Variants.Add({0, -1, TEXT("0")});
				continue;
			}
			for (const int32 Mega : Megas)
			{
				Variants.Add({1, Mega, FString::Printf(TEXT("1m%d"), Mega)});
			}
		}
		TArray<FLightViewName> List;
		for (const FLightViewName& View : LightViewNames)
		{
			bool bWanted = Filters.Num() == 0;
			for (const FString& Filter : Filters)
			{
				bWanted |= FString(View.Cell).Contains(Filter) || FString(View.Slug).Contains(Filter);
			}
			if (bWanted)
			{
				List.Add(View);
			}
		}
		LightViews(Args.Contains(TEXT("quit")), Folder, Variants, List, SettleFrames > 0 ? SettleFrames : 480);
	}));

static FAutoConsoleCommandWithWorldAndArgs GMwFly(
	TEXT("mw.fly"),
	TEXT("Flies the pawn Seyda Neen - Vivec - Red Mountain - Ald'ruhn - Seyda Neen and logs frame times; speed=<cm/s>, "
		"legs=<n> flies only the first n legs, 'short' one leg of about a minute from Seyda Neen, 'quit' exits afterwards, "
		"'memreport' also logs the engine memory report at the end"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		double Speed = FMwFlyDefaultSpeed;
		for (const FString& Arg : Args)
		{
			FParse::Value(*Arg, TEXT("speed="), Speed);
		}
		if (AMwGameMode* Mode = Cast<AMwGameMode>(World->GetAuthGameMode()))
		{
			Mode->SetFlying(true);
		}
		Fly(World, Speed, Args.Contains(TEXT("quit")), MwFlyPlanFor(Args, Speed), Args.Contains(TEXT("memreport")));
	}));

/* Portion 4 of step 25: the parts of the frame's script time (decision 6: under 0.5 ms a frame). The counters
   of World/MwScriptProfile.h are off until this asks for them; the 10 s summary of the loader then prints one
   more line with the ms per frame of every region. */
static FAutoConsoleCommandWithWorldAndArgs GMwScriptProfile(
	TEXT("mw.script_profile"),
	TEXT("Turns the script time profile on or off (1/0, default 1); the 10 s script summary prints the breakdown"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		bool bOn = true;
		if (!Args.IsEmpty())
		{
			bOn = Args[0] != TEXT("0");
		}
		MwScriptProfile::SetEnabled(bOn);
		MwScriptProfile::Reset();
		UE_LOG(LogMw, Display, TEXT("scripts: profile %s"), bOn ? TEXT("on") : TEXT("off"));
	}));

static FAutoConsoleCommandWithWorld GMwStats(
	TEXT("mw.stats"),
	TEXT("Prints the load summary of the world subsystem"),
	FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
	{
		if (const UMwWorldSubsystem* Loader = World->GetSubsystem<UMwWorldSubsystem>())
		{
			UE_LOG(LogMw, Display, TEXT("stats: %s"), *Loader->GetStats().ToString());
			const UMwCellStreamer* Streamer = World->GetSubsystem<UMwCellStreamer>();
			UE_LOG(LogMw, Display, TEXT("live: %s hitches=%d center=%d,%d"), *Loader->LiveString(),
				Streamer ? Streamer->GetHitches() : 0, Streamer ? Streamer->GetCenter().X : 0, Streamer ? Streamer->GetCenter().Y : 0);
		}
		FString ModeStr = TEXT("unknown");
		bool bSolid = false;
		if (APlayerController* PC = World->GetFirstPlayerController())
		{
			if (APawn* Pawn = PC->GetPawn())
			{
				if (AMwWalkPawn* Walk = Cast<AMwWalkPawn>(Pawn))
				{
					if (Walk->GetCharacterMovement() && Walk->GetCharacterMovement()->MovementMode == MOVE_Swimming)
					{
						ModeStr = TEXT("swim");
					}
					else
					{
						ModeStr = TEXT("walk");
					}
				}
				else if (Cast<AMwFlyPawn>(Pawn))
				{
					ModeStr = TEXT("fly");
				}
				if (UMwWorldSubsystem* Sub = World->GetSubsystem<UMwWorldSubsystem>())
				{
					bSolid = Sub->IsSolidAt(Pawn->GetActorLocation());
				}
			}
		}
		UE_LOG(LogMw, Display, TEXT("lights=%s cell=%s mode=%s solid=%d"), *LightsText(World), *CurrentCellText(World), *ModeStr, bSolid ? 1 : 0);
	}));

static FAutoConsoleCommandWithWorldAndArgs GMwActorStats(
	TEXT("mw.actor_stats"),
	TEXT("mw.actor_stats [skills] [ref=<id>] [after=<frames>]: logs the attributes and the dynamic stats of the player or of the actor"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		MwWhenWorldReady([Args](UWorld* World)
		{
		bool bSkills = false;
		FString Ref;
		for (const FString& Arg : Args)
		{
			if (Arg.Equals(TEXT("skills"), ESearchCase::IgnoreCase))
			{
				bSkills = true;
			}
			else if (Arg.StartsWith(TEXT("ref=")))
			{
				Ref = Arg.Mid(4);
			}
		}
		UMwWorldState* State = UMwWorldState::Get(World);
		if (State == nullptr)
		{
			UE_LOG(LogMw, Display, TEXT("stats: no world state"));
			return;
		}
		const UMwGameInstance* Gi = World ? World->GetGameInstance<UMwGameInstance>() : nullptr;
		const FMwContent* Content = Gi ? Gi->Content.Get() : nullptr;
		FString Id = Ref.IsEmpty() ? TEXT("player") : Ref;
		FMwActorStats Stats;
		if (Ref.IsEmpty())
		{
			Stats = State->PlayerStats(Content);
		}
		else
		{
			if (Content == nullptr)
			{
				UE_LOG(LogMw, Warning, TEXT("stats: no content: nothing can build the stats of %s"), *Ref);
				return;
			}
			if (!State->ActorStats(*Content, Ref, Stats))
			{
				UE_LOG(LogMw, Warning, TEXT("stats: no actor %s in the content"), *Ref);
				return;
			}
		}
		UE_LOG(LogMw, Display, TEXT("stats %s: level %d; attributes %d,%d,%d,%d,%d,%d,%d,%d; health %.1f/%.1f; magicka %.1f/%.1f; fatigue %.1f/%.1f"),
			*Id, Stats.Level,
			Stats.Attributes[0].Value(), Stats.Attributes[1].Value(), Stats.Attributes[2].Value(), Stats.Attributes[3].Value(),
			Stats.Attributes[4].Value(), Stats.Attributes[5].Value(), Stats.Attributes[6].Value(), Stats.Attributes[7].Value(),
			Stats.Health.Current, Stats.Health.Base, Stats.Magicka.Current, Stats.Magicka.Base,
			Stats.Fatigue.Current, Stats.Fatigue.Base);
		if (bSkills)
		{
			FString Line;
			for (int32 I = 0; I < 27; ++I)
			{
				if (I > 0)
				{
					Line += TEXT(", ");
				}
				Line += FString::FromInt(Stats.Skills[I].Value());
			}
			UE_LOG(LogMw, Display, TEXT("stats %s skills: %s"), *Id, *Line);
		}
		}, TEXT("mw.actor_stats"), 1800, MwAfterArg(Args));
	}));

/* The inventory of the player and the state of the world (roadmap stage 3, spec 4): mw.inv logs what the player
   carries, what has been taken out of the cells and every change that was made; mw.give adds an item, which is
   how the tests of the state are driven from the command line. The state itself is World/MwWorldState.h and
   Tests/MwWorldStateTest.cpp checks it without a game. */
static FAutoConsoleCommandWithWorldAndArgs GMwInv(
	TEXT("mw.inv"),
	TEXT("Logs the inventory of the player, the taken references and the change log of the world state: [after=<frames>]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		MwWhenWorldReady([Args](UWorld* World)
		{
		UMwWorldState* State = UMwWorldState::Get(World);
		if (State == nullptr)
		{
			UE_LOG(LogMw, Display, TEXT("inv: no world state"));
			return;
		}
		const UMwGameInstance* Gi = World->GetGameInstance<UMwGameInstance>();
		const FMwContent* Content = Gi ? Gi->Content.Get() : nullptr;
		UE_LOG(LogMw, Display, TEXT("inv: %d stacks, weight %.3f, %d taken, %d changes"), State->SlotCount(),
				 Content ? State->TotalWeight(*Content) : 0.0, State->TakenCount(), State->Changes().Num());
		for (const UMwWorldState::FSlot& Slot : State->Slots())
		{
			UE_LOG(LogMw, Display, TEXT("inv: %s x%d"), *Slot.Id, Slot.Count);
		}
		for (const FString& Line : State->TakenLines())
		{
			UE_LOG(LogMw, Display, TEXT("inv taken: %s"), *Line);
		}
		for (const FString& Line : State->Changes())
		{
			UE_LOG(LogMw, Display, TEXT("inv change: %s"), *Line);
		}
		}, TEXT("mw.inv"), 1800, MwAfterArg(Args));
	}));

static FAutoConsoleCommandWithWorldAndArgs GMwGive(
	TEXT("mw.give"),
	TEXT("Adds an item to the inventory of the player: mw.give <id> [count] [after=<frames>]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		MwWhenWorldReady([Args](UWorld* World)
		{
		// The id and the count are the arguments that are not after=<frames>.
		TArray<FString> Positional;
		for (const FString& Arg : Args)
		{
			if (!Arg.StartsWith(TEXT("after=")))
			{
				Positional.Add(Arg);
			}
		}
		UMwWorldState* State = UMwWorldState::Get(World);
		if (State == nullptr || Positional.Num() < 1)
		{
			UE_LOG(LogMw, Display, TEXT("give: usage mw.give <id> [count]"));
			return;
		}
		const FString Id = Positional[0];
		const int32 Count = Positional.Num() > 1 ? FCString::Atoi(*Positional[1]) : 1;
		const bool bDone = State->Give(Id, Count);
		const UMwGameInstance* Gi = World->GetGameInstance<UMwGameInstance>();
		const bool bKnown = Gi && Gi->Content.IsValid() && Gi->Content->Items.Contains(Id.ToLower());
		UE_LOG(LogMw, Display, TEXT("give: %s x%d %s%s"), *Id, Count, bDone ? TEXT("ok") : TEXT("failed"),
				 bDone && !bKnown ? TEXT(" (no such item record)") : TEXT(""));
		}, TEXT("mw.give"), 1800, MwAfterArg(Args));
	}));

/* Runtime step 25 portion 4: the flag of `Disable` / `Enable` over the built world, from the console. A script
   sets the same flag (FMwScriptWorld::SetDisabled -> UMwWorldSubsystem::ApplyDisabled); this asks for it by hand,
   so the two paths - the components of a reference and the instances of a shared model - can be watched without a
   script. It logs what the flag hid and what the cells hold. */
static FAutoConsoleCommandWithWorldAndArgs GMwDisable(
	TEXT("mw.disable"),
	TEXT("Sets the disabled flag of a record over the built cells: mw.disable <id> [enable] [after=<frames>]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
{
	MwWhenWorldReady([Args](UWorld* World)
	{
		TArray<FString> Positional;
		for (const FString& Arg : Args)
		{
			if (!Arg.StartsWith(TEXT("after=")) && Arg != TEXT("enable"))
			{
				Positional.Add(Arg);
			}
		}
		UMwWorldState* State = UMwWorldState::Get(World);
		UMwWorldSubsystem* Loader = World->GetSubsystem<UMwWorldSubsystem>();
		if (State == nullptr || Loader == nullptr || Positional.Num() < 1)
		{
			UE_LOG(LogMw, Display, TEXT("disable: usage mw.disable <id> [enable]"));
			return;
		}
		const FString Id = Positional[0];
		const bool bDisabled = !Args.Contains(TEXT("enable"));
		State->SetDisabled(Id, bDisabled);
		const int32 Touched = Loader->ApplyDisabled(Id, bDisabled);
		UE_LOG(LogMw, Display, TEXT("disable: %s %s: %d components touched, %d instances hidden, %d references of "
			"that record run a script in the loaded cells"), *Id.ToLower(), bDisabled ? TEXT("off") : TEXT("on"),
			Touched, Loader->NumHiddenInstances(Id), Loader->CountScriptRefs(Id));
	}, TEXT("mw.disable"), 1800, MwAfterArg(Args));
}));

static FAutoConsoleCommandWithWorldAndArgs GMwQuitAfter(
	TEXT("mw.quit_after"),
	TEXT("Exits after the given number of frames"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		int32 Frames = Args.Num() > 0 ? FCString::Atoi(*Args[0]) : 150;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Frames](float) mutable
		{
			if (--Frames > 0)
			{
				return true;
			}
			FPlatformMisc::RequestExit(false, TEXT("mw.quit_after"));
			return false;
		}));
	}));

/* The normal maps of the whole Data Files into the disk cache (runtime step 33 M3b): what game.py materials runs once
   after an install or a change of mods, so the cells of a game load their normal maps instead of building them. */
static FAutoConsoleCommandWithWorldAndArgs GMwMaterialsBake(
	TEXT("mw.materials_bake"),
	TEXT("mw.materials_bake [quit]: builds the normal map of every texture of Data Files into <cache>/materials/bc5, a current one is only read"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		const bool bQuit = Args.Contains(TEXT("quit"));
		MwWhenWorldReady([bQuit](UWorld* World)
		{
			const UMwWorldSubsystem* Loader = World->GetSubsystem<UMwWorldSubsystem>();
			const UMwWorldSubsystem::FBakeResult Result = Loader ? Loader->BakeNormals() : UMwWorldSubsystem::FBakeResult();
			UE_LOG(LogMw, Display, TEXT("materials_bake: textures=%d cached=%d built=%d failed=%d seconds=%.1f"),
				Result.Textures, Result.Cached, Result.Built, Result.Failed, Result.Seconds);
			if (bQuit)
			{
				FPlatformMisc::RequestExitWithStatus(false, Result.Textures > 0 && Result.Failed * 20 < Result.Textures ? 0 : 1);
			}
		}, TEXT("mw.materials_bake"));
	}));

/* A console command of the engine at a settled moment of the run (runtime step 33): -ExecCmds runs before the world
   exists, so "ProfileGPU" there would profile the loading screen. The words after after= are the command. */
static FAutoConsoleCommandWithWorldAndArgs GMwLater(
	TEXT("mw.later"),
	TEXT("mw.later after=<frames> <command...>: runs the command once the scene is ready and the loader has been idle that many frames"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		TArray<FString> Words;
		for (const FString& Arg : Args)
		{
			if (!Arg.StartsWith(TEXT("after=")))
			{
				Words.Add(Arg);
			}
		}
		const FString Command = FString::Join(Words, TEXT(" "));
		if (Command.IsEmpty())
		{
			UE_LOG(LogMw, Warning, TEXT("mw.later: after=<frames> <command>"));
			return;
		}
		MwWhenWorldReady([Command](UWorld* World)
		{
			UE_LOG(LogMw, Display, TEXT("mw.later: %s"), *Command);
			GEngine->Exec(World, *Command);
		}, TEXT("mw.later"), 1800 + MwAfterArg(Args), MwAfterArg(Args));
	}));

namespace
{
	// The game world of the engine: the one a console command at startup meant, once it is loaded.
	UWorld* GameWorld()
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.WorldType == EWorldType::Game || Context.WorldType == EWorldType::PIE)
			{
				return Context.World();
			}
		}
		return nullptr;
	}

	// -ExecCmds may run before the game mode has read the scene: wait for it (at most about 10 s at 60 fps).
	// after=<frames> waits that many frames once the scene is there: the commands of one run all arrive at startup,
	// so a run that travels, waits and travels back says after= on the later ones. The wait only counts frames in
	// which the loader is idle, which is also what mw.look and mw.activate wait for: the two kinds of command count
	// from the same moment, and a travel does not start in the middle of a load.
	void TravelWhenReady(const FString& Text, int32 DelayFrames = 0)
	{
		int32 Frames = 600 + DelayFrames * 3;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Text, Frames, DelayFrames](float) mutable
		{
			UWorld* World = GameWorld();
			const AMwGameMode* Mode = World ? Cast<AMwGameMode>(World->GetAuthGameMode()) : nullptr;
			UMwGameInstance* Instance = World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
			if (!Mode || !Instance || !Mode->HasScene())
			{
				if (--Frames > 0)
				{
					return true;
				}
				UE_LOG(LogMw, Error, TEXT("mw.coc: no MwGameMode with a scene or no MwGameInstance, '%s' not reached"), *Text);
				return false;
			}
			if (DelayFrames > 0)
			{
				const UMwWorldSubsystem* Loader = World->GetSubsystem<UMwWorldSubsystem>();
				if (!Loader || !Loader->IsIdle())
				{
					return --Frames > 0;
				}
				--DelayFrames;
				return --Frames > 0;
			}
			const FMwTravelTarget Target = MwTravelTargetFor(Mode->GetScene().Index, Text);
			if (Target.Kind == EMwCellKind::None)
			{
				/* Runtime step 29: a grid the scene does not hold (the Solstheim cells of Bloodmoon are not in the
				   vvardenfell scene, exterior_files) says so plainly, instead of the plain "unknown cell". */
				int32 GX = 0, GY = 0;
				TArray<FString> Parts;
				Text.Replace(TEXT(","), TEXT(" ")).ParseIntoArrayWS(Parts);
				const FMwContent* Content = Instance->Content.Get();
				if (Parts.Num() == 2 && LexTryParseString(GX, *Parts[0]) && LexTryParseString(GY, *Parts[1])
					&& Content != nullptr && Content->Exteriors.Contains(FIntPoint(GX, GY)))
				{
					UE_LOG(LogMw, Warning, TEXT("mw.coc: %d,%d is not in scene %s: the cell is in the content, not in the scene"),
						GX, GY, *Mode->GetScene().Name);
				}
				else
				{
					UE_LOG(LogMw, Warning, TEXT("mw.coc: unknown cell '%s'"), *Text);
				}
				return false;
			}
			Instance->Travel(World, Target);
			return false;
		}));
	}
}

static FAutoConsoleCommandWithWorldAndArgs GMwCoc(
	TEXT("mw.coc"),
	TEXT("Travels to a cell of the scene: mw.coc <name> | <x>,<y> | <x> <y> (names case-insensitive, interiors first)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		// The console splits at spaces and keeps quotes: "Vassamsi Grotto" arrives as two quoted halves. In -ExecCmds
		// a name goes in single quotes, which the engine turns into double quotes: mw.coc 'Vivec, Arena'.
		FString Text;
		int32 After = 0;
		for (const FString& Arg : Args)
		{
			if (Arg.StartsWith(TEXT("after=")))
			{
				After = FMath::Max(0, FCString::Atoi(*Arg.Mid(6)));
			}
			else
			{
				if (!Text.IsEmpty())
				{
					Text += TEXT(" ");
				}
				Text += Arg;
			}
		}
		Text = Text.Replace(TEXT("\""), TEXT("")).TrimStartAndEnd();
		if (Text.IsEmpty())
		{
			UE_LOG(LogMw, Warning, TEXT("mw.coc: no cell given"));
			return;
		}
		TravelWhenReady(Text, After);
	}));

/* The look ray and the activation (runtime step 22, spec 4). mw.look logs what the ray of the pawn found and the
   lines the HUD shows for it; mw.activate runs the activation of Space - on what the pawn looks at, or on a
   reference by its key, ref=<cell key>:<refnum>, which is looked for among the components of the loaded cells. The
   activation itself is Game/MwActivate.h, the same code the pawns call. */
namespace
{
	// What the ray of the player's pawn stopped at last frame (the pawns trace every Tick).
	bool MwLookOfPawn(const UWorld* World, FMwLookTarget& Out)
	{
		const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		if (const AMwWalkPawn* Walk = PC ? Cast<AMwWalkPawn>(PC->GetPawn()) : nullptr)
		{
			Out = Walk->MwLookedAt();
		}
		else if (const AMwFlyPawn* Fly = PC ? Cast<AMwFlyPawn>(PC->GetPawn()) : nullptr)
		{
			Out = Fly->MwLookedAt();
		}
		else
		{
			return false;
		}
		return !Out.IsEmpty();
	}

	// The component of a built reference, by the key of its cell and its number; null when it is not in the world -
	// its cell is not loaded, its mesh failed, or the state of the world says it is taken.
	UMwActivatableComponent* MwFindActivatable(UWorld* World, const FString& CellKey, uint32 RefNum)
	{
		for (TActorIterator<AMwCell> It(World); It; ++It)
		{
			TArray<UMwActivatableComponent*> Components;
			It->GetComponents<UMwActivatableComponent>(Components);
			for (UMwActivatableComponent* Component : Components)
			{
				if (Component->CellKey == CellKey && Component->RefNum == RefNum)
				{
					return Component;
				}
			}
		}
		return nullptr;
	}
}

namespace
{
	// What the ray of the pawn stopped at and the lines the HUD shows for it: mw.look logs it, and mw.face logs it
	// again once the camera has turned onto a reference.
	void MwLogLook(UWorld* World)
	{
		// A caller from a delayed ticker re-checks its weak world first; this guard keeps a null world harmless
		// even for a future caller, since MwLookOfPawn tolerates null but the blocker trace below does not.
		if (World == nullptr)
		{
			return;
		}
		FMwLookTarget Target;
		if (!MwLookOfPawn(World, Target))
		{
			// What stands in the way: the same ray again, and whatever it stops at.
			const APlayerController* PC = World->GetFirstPlayerController();
			const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
			FString Blocker = TEXT("no pawn");
			if (Pawn != nullptr)
			{
				const FVector From = Pawn->GetActorLocation() + FVector(0.0, 0.0, AMwWalkPawn::EyeAboveCentreCm());
				const FVector Dir = PC->GetControlRotation().Vector();
				FHitResult Hit;
				FCollisionQueryParams Params(SCENE_QUERY_STAT(MwLookWhyNot), false, Pawn);
				if (World->LineTraceSingleByChannel(Hit, From, From + Dir * MwLookRangeCm(), ECC_Visibility, Params) && Hit.GetComponent())
				{
					const AActor* Owner = Hit.GetComponent()->GetOwner();
					Blocker = FString::Printf(TEXT("%s of %s at %.0f cm"), *Hit.GetComponent()->GetName(),
						Owner ? *Owner->GetName() : TEXT("no actor"), Hit.Distance);
				}
				else
				{
					Blocker = TEXT("nothing in the way");
				}
				// The same ray on the Pawn channel: a box that answers the pawn but not the look is a box whose
				// Visibility response is not what it should be.
				FHitResult PawnHit;
				if (World->LineTraceSingleByChannel(PawnHit, From, From + Dir * MwLookRangeCm(), ECC_Pawn, Params) && PawnHit.GetComponent())
				{
					Blocker += FString::Printf(TEXT("; the pawn ray stops at %s of %s at %.0f cm"), *PawnHit.GetComponent()->GetName(),
						PawnHit.GetComponent()->GetOwner() ? *PawnHit.GetComponent()->GetOwner()->GetName() : TEXT("no actor"), PawnHit.Distance);
				}
			}
			UE_LOG(LogMw, Display, TEXT("look: the ray of the pawn found nothing (%s, range %.0f cm)"), *Blocker, MwLookRangeCm());
			return;
		}
		UE_LOG(LogMw, Display, TEXT("look: %s at %s"), *Target.Describe(),
				 Target.Component() ? *Target.Component()->GetComponentLocation().ToString() : TEXT("gone"));
		const UMwGameInstance* Gi = World->GetGameInstance<UMwGameInstance>();
		const FMwContent* Content = Gi ? Gi->Content.Get() : nullptr;
		FString Label;
		bool bOwned = false;
		if (const UMwActivatableComponent* Item = Target.Activatable.Get())
		{
			if (Content)
			{
				MwRefLabel(*Content, Item->BaseId, Item->CellKey, Item->RefNum, Label, bOwned);
			}
		}
		else if (const UMwActorColliderComponent* Actor = Target.Actor.Get())
		{
			if (Content)
			{
				MwRefLabel(*Content, Actor->BaseId, Actor->CellKey, Actor->RefNum, Label, bOwned);
			}
		}
		TArray<FString> Lines;
		Label.ParseIntoArray(Lines, TEXT("\n"), /*CullEmpty =*/ false);
		for (const FString& Line : Lines)
		{
			UE_LOG(LogMw, Display, TEXT("look label: %s%s"), *Line, bOwned ? TEXT(" [owned]") : TEXT(""));
		}
		const UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
		UE_LOG(LogMw, Display, TEXT("look: the HUD says '%s'"), Ui ? *Ui->LookLabel().Replace(TEXT("\n"), TEXT(" | ")) : TEXT("no ui"));
	}
}

static FAutoConsoleCommandWithWorldAndArgs GMwLook(
	TEXT("mw.look"),
	TEXT("Logs what the look ray of the pawn found and the label of the HUD for it: [after=<frames>]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		MwWhenWorldReady([](UWorld* World) { MwLogLook(World); }, TEXT("mw.look"), 1800, MwAfterArg(Args));
	}));

/* mw.quest_view (scratch diagnostic): render the current camera into a transient 960x540 scene capture and save
the result as a PNG under Saved/QuestViews/. The viewport backbuffer readback came out all-black, so this uses a
throwaway USceneCaptureComponent2D at the player camera transform instead. No pawn or gameplay actor is spawned
or moved; the capture component is destroyed right after the readback. */
static FAutoConsoleCommandWithWorldAndArgs GMwQuestView(
	TEXT("mw.quest_view"),
	TEXT("Saves the current viewport pixels to Saved/QuestViews/<name>.png: mw.quest_view name=<simple-safe-name> [after=<frames>]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		FString Name;
		for (const FString& Arg : Args)
		{
			if (Arg.StartsWith(TEXT("name="), ESearchCase::IgnoreCase))
			{
				Name = Arg.Mid(5);
			}
		}
		// Only alnum + '-' + '_' survive as the basename.
		FString Safe;
		for (const TCHAR C : Name)
		{
			if (FChar::IsAlnum(C) || C == TEXT('-') || C == TEXT('_'))
			{
				Safe.AppendChar(C);
			}
		}
		if (Safe.IsEmpty())
		{
			UE_LOG(LogMw, Warning, TEXT("quest_view: no usable name (need alnum/'-'/'_'); usage: mw.quest_view name=<simple-safe-name> [after=<frames>]"));
			return;
		}
		MwWhenWorldReady([Safe](UWorld* World)
		{
			constexpr int32 W = 960;
			constexpr int32 H = 540;
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			if (!PC)
			{
				UE_LOG(LogMw, Warning, TEXT("quest_view: no player controller"));
				return;
			}
			FVector CamLoc = FVector::ZeroVector;
			FRotator CamRot = FRotator::ZeroRotator;
			PC->GetPlayerViewPoint(CamLoc, CamRot);
			float Fov = 90.f;
			if (const APlayerCameraManager* Cam = PC->PlayerCameraManager)
			{
				Fov = Cam->GetFOVAngle();
			}
			UE_LOG(LogMw, Display, TEXT("quest_view: camera at (%.0f, %.0f, %.0f) rot %s fov %.1f"),
				CamLoc.X, CamLoc.Y, CamLoc.Z, *CamRot.ToString(), Fov);

			UTextureRenderTarget2D* RT = NewObject<UTextureRenderTarget2D>(GetTransientPackage(), TEXT("MwQuestViewRT"));
			if (!RT)
			{
				UE_LOG(LogMw, Warning, TEXT("quest_view: could not create render target"));
				return;
			}
			RT->InitCustomFormat(W, H, PF_B8G8R8A8, false);
			RT->UpdateResourceImmediate(/*bDrawingPolicyUpdate =*/ true);

			USceneCaptureComponent2D* Cap = NewObject<USceneCaptureComponent2D>(World, TEXT("MwQuestViewCapture"));
			if (!Cap)
			{
				UE_LOG(LogMw, Warning, TEXT("quest_view: could not create scene capture component"));
				return;
			}
			Cap->TextureTarget = RT;
			Cap->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
			Cap->bCaptureEveryFrame = false;
			Cap->bCaptureOnMovement = false;
			Cap->FOVAngle = Fov;
			Cap->RegisterComponentWithWorld(World);
			Cap->SetWorldLocationAndRotation(CamLoc, CamRot);
			Cap->CaptureScene();

			TArray<FColor> Pixels;
			FlushRenderingCommands();
			if (FTextureRenderTargetResource* Resource = RT->GameThread_GetRenderTargetResource())
			{
				Resource->ReadPixels(Pixels);
			}

			// Tear the temporary capture down before encoding so nothing is left in the world.
			Cap->DestroyComponent();

			if (Pixels.Num() != W * H)
			{
				UE_LOG(LogMw, Warning, TEXT("quest_view: readback returned %d pixels, expected %dx%d=%d"), Pixels.Num(), W, H, W * H);
				return;
			}
			bool bAnyNonBlack = false;
			for (const FColor& C : Pixels)
			{
				if (C.R != 0 || C.G != 0 || C.B != 0)
				{
					bAnyNonBlack = true;
					break;
				}
			}
			if (!bAnyNonBlack)
			{
				UE_LOG(LogMw, Warning, TEXT("quest_view: all RGB samples are black; not writing a success PNG"));
				return;
			}
			FMwImageMip Mip;
			Mip.Width = W;
			Mip.Height = H;
			Mip.Bgra.SetNumUninitialized(Pixels.Num() * 4);
			FMemory::Memcpy(Mip.Bgra.GetData(), Pixels.GetData(), static_cast<size_t>(Pixels.Num()) * 4);
			// Force opaque alpha so the PNG is not fully transparent.
			for (uint8* P = Mip.Bgra.GetData(); P != Mip.Bgra.GetData() + Mip.Bgra.Num(); P += 4)
			{
				P[3] = 255;
			}
			TArray64<uint8> Png;
			if (!MwEncodePng(Mip, Png))
			{
				UE_LOG(LogMw, Warning, TEXT("quest_view: MwEncodePng failed at %dx%d"), W, H);
				return;
			}
			const FString Dir = FPaths::ProjectSavedDir() / TEXT("QuestViews");
			IFileManager::Get().MakeDirectory(*Dir, /*Tree =*/ true);
			const FString Path = Dir / (Safe + TEXT(".png"));
			if (!FFileHelper::SaveArrayToFile(Png, *Path))
			{
				UE_LOG(LogMw, Warning, TEXT("quest_view: SaveArrayToFile failed for %s"), *Path);
				return;
			}
			UE_LOG(LogMw, Display, TEXT("quest_view: wrote %s (%dx%d, %lld bytes)"), *Path, W, H, static_cast<long long>(Png.Num()));
		}, TEXT("mw.quest_view"), 1800, MwAfterArg(Args));
	}));

/* mw.quest_control (scratch diagnostic): a controlled-play probe. The host writes one console command per file
into Saved/QuestControl (000001.cmd, 000002.cmd, ...; written atomically, one line, at most 256 chars, no embedded
newline, semicolon or comma). A game-thread ticker reads the next file every 0.25 s and runs the line through the
same console invocation mw.later uses (GEngine->Exec on the game thread). Only the exact first-token allowlist
below is accepted; every other command - shell, direct reference activation, position, item, journal or save
edits - is rejected and logged. The command itself changes no camera and no game state; it only forwards
allowlisted lines. Nothing runs unless mw.quest_control is called explicitly. The ticker holds a weak world
reference and stops when the world goes, and after 15 minutes without command files. */
static FAutoConsoleCommandWithWorldAndArgs GMwQuestControl(
	TEXT("mw.quest_control"),
	TEXT("mw.quest_control [after=<frames>]: runs one console command per file from Saved/QuestControl (000001.cmd, ...); "
		"allowlisted first tokens only: mw.run, mw.look, mw.activate (no arguments), mw.save, mw.quest_view, "
		"mw.walk_ground_probe, mw.dialogue_reply, mw.quit_after"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		MwWhenWorldReady([Args](UWorld* World)
		{
			const FString Dir = FPaths::ProjectSavedDir() / TEXT("QuestControl");
			IFileManager::Get().MakeDirectory(*Dir, /*Tree =*/ true);
			TWeakObjectPtr<UWorld> WeakWorld = World;
			int32 Sequence = 0;
			double LastFile = FPlatformTime::Seconds();
			double SincePoll = 0.0;
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Dir, WeakWorld, Sequence, LastFile, SincePoll](float Delta) mutable -> bool
			{
				UWorld* W = WeakWorld.Get();
				if (!W)
				{
					UE_LOG(LogMw, Display, TEXT("quest_control: world gone, stopped after %d consumed files"), Sequence);
					return false;
				}
				const double Now = FPlatformTime::Seconds();
				if (Now - LastFile > 900.0)
				{
					UE_LOG(LogMw, Display, TEXT("quest_control: no command files for 15 minutes, stopped after %d consumed files"), Sequence);
					return false;
				}
				SincePoll += Delta;
				if (SincePoll < 0.25)
				{
					return true;
				}
				SincePoll = 0.0;
				const FString Path = Dir / FString::Printf(TEXT("%06d.cmd"), Sequence + 1);
				FString Text;
				if (!FFileHelper::LoadFileToString(Text, *Path))
				{
					// Not there yet: the host writes atomically, so a half-written file cannot be seen.
					return true;
				}
				// Every file that exists is consumed, valid or not.
				++Sequence;
				LastFile = Now;
				Text.TrimStartAndEndInline();
				static const TCHAR* Allowed[] = {TEXT("mw.run"), TEXT("mw.look"), TEXT("mw.activate"), TEXT("mw.save"),
					TEXT("mw.quest_view"), TEXT("mw.walk_route"), TEXT("mw.walk_ground_probe"), TEXT("mw.dialogue_reply"), TEXT("mw.quit_after")};
				FString Reason;
				if (Text.IsEmpty())
				{
					Reason = TEXT("empty");
				}
				else if (Text.Len() > 256)
				{
					Reason = TEXT("longer than 256 chars");
				}
				else if (Text.Contains(TEXT("\n")) || Text.Contains(TEXT("\r")))
				{
					Reason = TEXT("embedded newline");
				}
				else if (Text.Contains(TEXT(";")) || Text.Contains(TEXT(",")))
				{
					Reason = TEXT("semicolon or comma");
				}
				else
				{
					TArray<FString> Words;
					Text.ParseIntoArrayWS(Words);
					const FString& First = Words[0];
					bool bKnown = false;
					for (const TCHAR* Command : Allowed)
					{
						bKnown |= First.Equals(Command);
					}
					if (!bKnown)
					{
						Reason = FString::Printf(TEXT("command '%s' is not on the allowlist"), *First);
					}
					else if (First.Equals(TEXT("mw.activate")) && Words.Num() > 1)
					{
						Reason = TEXT("mw.activate takes no arguments");
					}
				}
				if (!Reason.IsEmpty())
				{
					UE_LOG(LogMw, Warning, TEXT("quest_control: seq %d rejected (%s): %s"), Sequence, *Reason, *Text);
					return true;
				}
				UE_LOG(LogMw, Display, TEXT("quest_control: seq %d allowed: %s"), Sequence, *Text);
				GEngine->Exec(W, *Text);
				return true;
			}));
		}, TEXT("mw.quest_control"), 1800, MwAfterArg(Args));
	}));

/* mw.particle_spawn and mw.particles (runtime step 31 portion 1b): spawn the particle systems of a NIF in front
of the pawn and report what they cost. */
static FAutoConsoleCommandWithWorldAndArgs GMwParticleSpawn(
	TEXT("mw.particle_spawn"),
	TEXT("Spawns the particle systems of a NIF of the Data Files in front of the pawn: <nif> [dist=<cm, default 800>] [up=<cm, default 300>]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		MwWhenWorldReady([Args](UWorld* World)
		{
			FString Nif;
			double Dist = 800.0;
			double Up = 300.0;
			for (const FString& Arg : Args)
			{
				if (Arg.StartsWith(TEXT("dist=")))
				{
					Dist = FCString::Atod(*Arg.Mid(5));
				}
				else if (Arg.StartsWith(TEXT("up=")))
				{
					Up = FCString::Atod(*Arg.Mid(3));
				}
				else if (!Arg.StartsWith(TEXT("after=")))
				{
					Nif = Arg;
				}
			}
			if (Nif.IsEmpty())
			{
				UE_LOG(LogMw, Warning, TEXT("particle_spawn: no NIF name given"));
				return;
			}
			const APawn* Pawn = World->GetFirstPlayerController() ? World->GetFirstPlayerController()->GetPawn() : nullptr;
			const FVector Forward = Pawn ? Pawn->GetActorForwardVector() : FVector::ForwardVector;
			const FVector Where = (Pawn ? Pawn->GetActorLocation() : FVector::ZeroVector) + Forward * Dist + FVector::UpVector * Up;
			AActor* Actor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform(Where));
			if (!Actor)
			{
				UE_LOG(LogMw, Warning, TEXT("particle_spawn: no actor for %s"), *Nif);
				return;
			}
			UMwParticleComponent* Part = NewObject<UMwParticleComponent>(Actor, TEXT("MwParticles"));
			Actor->SetRootComponent(Part);
			Part->SetWorldLocation(Where);
			Part->RegisterComponent();
			FString Error;
			if (!Part->BuildFromNif(Nif, /*bPlay =*/ true, Error))
			{
				UE_LOG(LogMw, Warning, TEXT("particle_spawn: %s: %s"), *Nif, *Error);
				return;
			}
			UE_LOG(LogMw, Display, TEXT("particle_spawn: %s at (%.0f, %.0f, %.0f): %d systems, quota %d"),
				*Nif, Where.X, Where.Y, Where.Z, Part->SystemCount(), Part->Quota());
			}, TEXT("mw.particle_spawn"), 1800, MwAfterArg(Args));
		}));

static FAutoConsoleCommandWithWorldAndArgs GMwParticles(
	TEXT("mw.particles"),
	TEXT("One line per particle component and a total line: [after=<frames>]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		// after=<frames> is counted from the command, so the report runs after the particles have lived that long.
		const int32 After = MwAfterArg(Args);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([After](float) -> bool
		{
			UWorld* World = GameWorld();
			const AMwGameMode* Mode = World ? Cast<AMwGameMode>(World->GetAuthGameMode()) : nullptr;
			UMwWorldSubsystem* Loader = World ? World->GetSubsystem<UMwWorldSubsystem>() : nullptr;
			static int32 Seen = 0;
			++Seen;
			if (!Mode || !Mode->IsSceneReady() || !Loader || !Loader->IsIdle() || Seen < After)
			{
				return true;
			}
			int32 Components = 0;
			int32 Live = 0;
			float SimMs = 0.f;
			float DrawMs = 0.f;
			for (TActorIterator<AActor> It(World); It; ++It)
			{
				TArray<UMwParticleComponent*> Parts;
				It->GetComponents<UMwParticleComponent>(Parts);
				for (UMwParticleComponent* Part : Parts)
				{
					++Components;
					Live += Part->LiveCount();
					SimMs += Part->SimMs();
					DrawMs += Part->DrawMs();
					UE_LOG(LogMw, Display, TEXT("particle: nif=%s systems=%d live=%d quota=%d emitted_s=%.1f sim_ms=%.3f draw_ms=%.3f"),
						*Part->GetNifName(), Part->SystemCount(), Part->LiveCount(), Part->Quota(),
						Part->EmittedPerSecond(), Part->SimMs(), Part->DrawMs());
				}
			}
			UE_LOG(LogMw, Display, TEXT("particles: components=%d live=%d sim_ms=%.3f draw_ms=%.3f"), Components, Live, SimMs, DrawMs);
			// The rain and the effect of the weather of the island map (runtime step 31 portion 2b): the line is there
			// even when neither of them is running.
			for (TActorIterator<AMwWeatherEffects> It(World); It; ++It)
			{
				const AMwWeatherEffects* Weather = *It;
				const UMwRainComponent* Drops = Weather->GetRain();
				const UMwRainOcclusion* Occlusion = Weather->GetOcclusion();
				UE_LOG(LogMw, Display, TEXT("weather_effects effect=%s rain_live=%d rain_emitted_s=%.1f rain_sim_ms=%.3f rain_draw_ms=%.3f wind=%.1f alpha=%.2f preset=%s density=%.1f soft=%.0f storm_fog=%.2f occlusion_captures=%d occlusion_ms=%.2f surface_z=%.0f camera_z=%.0f"),
					*Weather->CurrentEffect(), Drops ? Drops->LiveCount() : 0, Drops ? Drops->EmittedPerSecond() : 0.f,
					Drops ? Drops->SimMs() : 0.f, Drops ? Drops->DrawMs() : 0.f, Weather->LastWind(), Weather->LastAlpha(),
					*MwGfx::CurrentPreset(), MwGfx::Current().ParticleDensity, MwGfx::Current().SoftCm, Weather->LastStormFogExtinction(),
					Occlusion ? Occlusion->CaptureCount() : 0, Occlusion ? Occlusion->LastCaptureMs() : 0.f,
					Occlusion ? Occlusion->SurfaceZUnderCamera() : 0.f,
					World->GetFirstPlayerController() && World->GetFirstPlayerController()->PlayerCameraManager
						? World->GetFirstPlayerController()->PlayerCameraManager->GetCameraLocation().Z : 0.0);
				break;
			}
			// The particles of the models the cells place (runtime step 31 portion 4b): one line for the whole map.
			int32 PartCells = 0;
			int32 PartRefs = 0;
			int32 PartActive = 0;
			int32 PartLive = 0;
			int32 PartDrawn = 0;
			float PartSimMs = 0.f;
			float PartDrawMs = 0.f;
			for (TActorIterator<AMwCell> It(World); It; ++It)
			{
				const UMwCellParticles* Part = It->GetParticles();
				if (!Part)
				{
					continue;
				}
				++PartCells;
				PartRefs += Part->RefCount();
				PartActive += Part->ActiveRefs();
				PartLive += Part->LiveCount();
				PartDrawn += Part->DrawnInstances();
				PartSimMs += Part->SimMs();
				PartDrawMs += Part->DrawMs();
			}
			UE_LOG(LogMw, Display, TEXT("world_particles cells=%d refs=%d active=%d live=%d drawn=%d sim_ms=%.3f draw_ms=%.3f"),
				PartCells, PartRefs, PartActive, PartLive, PartDrawn, PartSimMs, PartDrawMs);
			return false;
		}));
	}));

/* The cost of one effect on a loaded machine (runtime step 31 portion 5). Two flights differ by the state of the GPU more
   than by the effect, so one process at one place flips the switch every 3 s, drops the first second of each state and
   compares the means; the slow drift of the machine falls on both sides alike. */
static FAutoConsoleCommandWithWorldAndArgs GMwGfxAb(
	TEXT("mw.gfx_ab"),
	TEXT("mw.gfx_ab <cvar> <value a> <value b> [cycles=<n>] [after=<frames>] [quit]: flips the cvar every 3 s and logs the mean GPU and frame time of each value"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		if (Args.Num() < 3)
		{
			UE_LOG(LogMw, Warning, TEXT("mw.gfx_ab: <cvar> <value a> <value b>"));
			return;
		}
		const FString Name = Args[0];
		const FString Values[2] = {Args[1], Args[2]};
		int32 Cycles = 10;
		for (const FString& Arg : Args)
		{
			FParse::Value(*Arg, TEXT("cycles="), Cycles);
		}
		const bool bQuit = Args.Contains(TEXT("quit"));
		MwWhenWorldReady([Name, Values, Cycles, bQuit](UWorld*)
		{
			IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(*Name);
			if (!Var)
			{
				UE_LOG(LogMw, Warning, TEXT("mw.gfx_ab: no cvar %s"), *Name);
				return;
			}
			Var->Set(*Values[0], ECVF_SetByConsole);
			double Started = FPlatformTime::Seconds();
			double Last = Started;
			int32 Side = 0;
			int32 Flips = 0;
			double GpuSum[2] = {0.0, 0.0};
			double FrameSum[2] = {0.0, 0.0};
			int32 Frames[2] = {0, 0};
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([=](float) mutable -> bool
			{
				const double Now = FPlatformTime::Seconds();
				const double Dt = Now - Last;
				Last = Now;
				if (Now - Started >= 1.0)
				{
					GpuSum[Side] += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
					FrameSum[Side] += Dt * 1000.0;
					++Frames[Side];
				}
				if (Now - Started < 3.0)
				{
					return true;
				}
				Started = Now;
				Side = 1 - Side;
				++Flips;
				Var->Set(*Values[Side], ECVF_SetByConsole);
				if (Flips < Cycles * 2)
				{
					return true;
				}
				const double NA = FMath::Max(Frames[0], 1);
				const double NB = FMath::Max(Frames[1], 1);
				UE_LOG(LogMw, Display, TEXT("gfx_ab %s %s: gpu_ms=%.2f frame_ms=%.2f frames=%d | %s: gpu_ms=%.2f frame_ms=%.2f frames=%d | gpu_diff_ms=%.2f"),
					*Name, *Values[0], GpuSum[0] / NA, FrameSum[0] / NA, Frames[0], *Values[1], GpuSum[1] / NB, FrameSum[1] / NB, Frames[1],
					GpuSum[0] / NA - GpuSum[1] / NB);
				if (bQuit)
				{
					FPlatformMisc::RequestExit(false, TEXT("mw.gfx_ab"));
				}
				return false;
			}));
		}, TEXT("mw.gfx_ab"), 1800, MwAfterArg(Args));
	}));

static FAutoConsoleCommandWithWorldAndArgs GMwSkyLook(
	TEXT("mw.sky_look"),
	TEXT("mw.sky_look [quit]: logs the sky of the run: the preset, the four switches and the values of the clouds"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		MwWhenWorldReady([Args](UWorld* World)
		{
			const MwGfx::FSettings Gfx = MwGfx::Current();
			int32 Clouds = 0;
			for (TActorIterator<AMwClouds> It(World); It; ++It)
			{
				if (It->IsVisible())
				{
					UE_LOG(LogMw, Display, TEXT("sky_look sun=%s fog=%s elevation=%.1f look cover=%.3f density=%.3f ambient=%.3f glow=%.3f air_fog=%.3f shaft=%.2f saturation=%.3f contrast=%.3f gamma=%.3f white_temp=%.0f bloom=%.2f"),
						*It->LastSun.ToString(), *It->LastFog.ToString(), It->LastElevationDeg, It->LastLook.Cover, It->LastLook.Density,
						It->LastLook.Ambient, It->LastLook.Glow, It->LastLook.AirFog, It->LastLook.Shaft,
						It->LastLook.Saturation, It->LastLook.Contrast, It->LastLook.Gamma, It->LastLook.WhiteTemp, It->LastLook.Bloom);
					Clouds = 1;
					break;
				}
			}
			int32 AtmosphereSun = 0;
			for (TActorIterator<ADirectionalLight> It(World); It; ++It)
			{
				const UDirectionalLightComponent* Light = Cast<UDirectionalLightComponent>(It->GetLightComponent());
				if (Light && Light->IsUsedAsAtmosphereSunLight())
				{
					AtmosphereSun = 1;
					break;
				}
			}
			auto Cvar = [](const TCHAR* Name) -> float
			{
				const IConsoleVariable* Variable = IConsoleManager::Get().FindConsoleVariable(Name);
				return Variable ? Variable->GetFloat() : 0.f;
			};
			UE_LOG(LogMw, Display, TEXT("sky_look preset=%s clouds=%d shafts=%d world_fog=%d grade=%d atmosphere_sun=%d cover=%.2f density=%.3f bottom_km=%.2f"),
				*MwGfx::CurrentPreset(), Clouds, Gfx.bLightShafts ? 1 : 0, Gfx.bWorldFog ? 1 : 0, Gfx.bGrade ? 1 : 0, AtmosphereSun,
				Cvar(TEXT("mw.sky.cover")), Cvar(TEXT("mw.sky.density")), Cvar(TEXT("mw.sky.bottom_km")));
			if (Args.Contains(TEXT("quit")))
			{
				FPlatformMisc::RequestExit(false, TEXT("mw.sky_look"));
			}
		}, TEXT("mw.sky_look"), 1800, MwAfterArg(Args));
	}));

static FAutoConsoleCommandWithWorldAndArgs GMwActivatables(
	TEXT("mw.activatables"),
	TEXT("Lists the built components of the activatable references: [cell=<key>] [near=<cm>, the reach of the look ray is 300]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		MwWhenWorldReady([Args](UWorld* World)
		{
			FString Cell;
			int32 Near = 0;
			for (const FString& Arg : Args)
			{
				if (Arg.StartsWith(TEXT("cell=")))
				{
					Cell = Arg.Mid(5).Replace(TEXT(";"), TEXT(","));
				}
				else if (Arg.StartsWith(TEXT("near=")))
				{
					Near = FMath::Max(0, FCString::Atoi(*Arg.Mid(5)));
				}
			}
			APlayerController* PC = World->GetFirstPlayerController();
			APawn* Pawn = PC ? PC->GetPawn() : nullptr;
			int32 Total = 0;
			for (TActorIterator<AMwCell> It(World); It; ++It)
			{
				TArray<UMwActivatableComponent*> Components;
				It->GetComponents<UMwActivatableComponent>(Components);
				for (UMwActivatableComponent* Component : Components)
				{
						if (!Cell.IsEmpty() && Component->CellKey != Cell)
					{
						continue;
					}
					const double Cm = Pawn ? FVector::Dist(Component->GetComponentLocation(), Pawn->GetActorLocation()) : 0.0;
					if (Near > 0 && Cm > static_cast<double>(Near))
					{
						continue;
					}
					++Total;
					UE_LOG(LogMw, Display, TEXT("activatable: %s %s of %s ref %u at %s, %.0f cm from the pawn, look box %.0f cm at %s, extent %s, query=%d body=%d, mesh bounds %s"),
						MwActivatableName(Component->Kind), *Component->BaseId, *Component->CellKey, Component->RefNum,
						*Component->GetComponentLocation().ToString(), Cm, Component->Box ? Component->Box->Bounds.SphereRadius : -1.0f,
						Component->Box ? *Component->Box->Bounds.Origin.ToString() : TEXT("none"),
						Component->Box ? *Component->Box->Bounds.BoxExtent.ToString() : TEXT("none"),
						Component->Box ? (Component->Box->IsQueryCollisionEnabled() ? 1 : 0) : -1,
						Component->Box ? static_cast<int32>(Component->Box->GetCollisionEnabled()) : -1,
						*Component->Bounds.Origin.ToString());
				}
			}
			UE_LOG(LogMw, Display, TEXT("activatables: %d components%s"), Total,
				Cell.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(" of cell %s"), *Cell));
		}, TEXT("mw.activatables"), 1800, MwAfterArg(Args));
	}));

/* A dead player, read only: the world state holds built player stats and their health is at or below zero.
   Shared by the mw.activate guard below and the walk route guard in WalkRouteStep; neither caller changes
   anything, both only stop. */
static bool MwPlayerIsDead(UMwWorldState* State, UMwGameInstance* Instance)
{
	return State != nullptr && Instance != nullptr && Instance->Content.IsValid()
		&& State->HasPlayerStats() && State->PlayerStats(Instance->Content.Get()).Health.Current <= 0.f;
}

static FAutoConsoleCommandWithWorldAndArgs GMwActivate(
	TEXT("mw.activate"),
	TEXT("Activates what the pawn looks at, or a reference: mw.activate [ref=<cellkey>:<refnum> | ref=here:<refnum> (the interior the world loaded in)]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		MwWhenWorldReady([Args](UWorld* World)
		{
		// The dead player: the world is ready but the pawn has no health left, so nothing is activated.
		if (MwPlayerIsDead(UMwWorldState::Get(World), World ? World->GetGameInstance<UMwGameInstance>() : nullptr))
		{
			UE_LOG(LogMw, Warning, TEXT("activate: the player is dead, nothing is activated"));
			return;
		}
		FString Ref;
		for (const FString& Arg : Args)
		{
			if (Arg.StartsWith(TEXT("ref=")))
			{
				Ref = Arg.Mid(4);
			}
		}
		FMwLookTarget Target;
		if (!Ref.IsEmpty())
		{
			int32 Colon = INDEX_NONE;
			if (!Ref.FindLastChar(TEXT(':'), Colon))
			{
				UE_LOG(LogMw, Warning, TEXT("activate: usage mw.activate [ref=<cellkey>:<refnum>], for example ref=-2,-9:172851 (a ';' may stand for the comma of a cell)"));
				return;
			}
			FString CellKey = Ref.Left(Colon).Replace(TEXT(";"), TEXT(","));
			if (Ref.Left(Colon).Equals(TEXT("here"), ESearchCase::IgnoreCase))
			{
				// The interior the world loaded in, keyed as the world subsystem keys its build jobs (Job.StateKey).
				const AMwGameMode* Mode = World ? World->GetAuthGameMode<AMwGameMode>() : nullptr;
				if (!Mode || Mode->CellTarget().Kind != EMwCellKind::Interior)
				{
					UE_LOG(LogMw, Warning, TEXT("activate: ref=here: needs an interior world, this one is not interior"));
					return;
				}
				CellKey = MwLeveled::CellKey(Mode->CellTarget().Name);
			}
			const uint32 RefNum = static_cast<uint32>(FCString::Atoi(*Ref.Mid(Colon + 1)));
			UMwActivatableComponent* Component = MwFindActivatable(World, CellKey, RefNum);
			if (Component == nullptr)
			{
				UE_LOG(LogMw, Warning, TEXT("activate: no built component for %s (is the cell loaded, did its mesh build, and is the reference already taken?)"), *Ref);
				return;
			}
			Target.Activatable = Component;
		}
		else if (!MwLookOfPawn(World, Target))
		{
			UE_LOG(LogMw, Warning, TEXT("activate: the ray of the pawn found nothing"));
			return;
		}
		// Described before: taking an item destroys its component, and the target would describe itself as nothing.
		const FString What = Target.Describe();
		FString Message;
		const bool bDone = MwActivate(World, Target, Message);
		if (!Message.IsEmpty())
		{
			if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World))
			{
				Ui->ShowMessage(Message);
			}
		}
		UE_LOG(LogMw, Display, TEXT("activate: %s %s%s%s"), *What, bDone ? TEXT("activated") : TEXT("did nothing"),
			Message.IsEmpty() ? TEXT("") : TEXT(": "), *Message);
		}, TEXT("mw.activate"), 1800, MwAfterArg(Args));
	}));

/* Takes everything of the container window that is already open, through the same handler the Take All button
   calls (UI/MwUiItemWindows.cpp OnTakeAll). It opens nothing and names no reference: mw.take_all only acts on
   the open container, and OnTakeAll itself does nothing when no container is open. */
static FAutoConsoleCommandWithWorldAndArgs GMwTakeAll(
	TEXT("mw.take_all"),
	TEXT("Takes all items of the open container window, as its Take All button does: mw.take_all"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		MwWhenWorldReady([Args](UWorld* World)
		{
			UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
			if (Ui == nullptr)
			{
				UE_LOG(LogMw, Warning, TEXT("take_all: no interface in this world"));
				return;
			}
			if (!Ui->IsContainerOpen())
			{
				UE_LOG(LogMw, Warning, TEXT("take_all: no container window is open (activate a container first)"));
				return;
			}
			Ui->ItemWindows().OnTakeAll();
			UE_LOG(LogMw, Display, TEXT("take_all: took everything of the open container"));
		}, TEXT("mw.take_all"), 1800, MwAfterArg(Args));
	}));

/* Takes the open book into the inventory, through the public handler the Take button of the book window calls
   (UI/MwBookWindows.cpp, UMwUiSubsystem::BookTakeNow). It opens nothing and names no book: mw.book_take only
   acts on the open book window, and BookTakeNow itself does nothing when no book is open. */
static FAutoConsoleCommandWithWorldAndArgs GMwBookTake(
	TEXT("mw.book_take"),
	TEXT("Takes the open book, as its Take button does: mw.book_take [after=<frames>]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		MwWhenWorldReady([Args](UWorld* World)
		{
			UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
			if (Ui == nullptr)
			{
				UE_LOG(LogMw, Warning, TEXT("book_take: no interface in this world"));
				return;
			}
			if (!Ui->IsBookOpen())
			{
				UE_LOG(LogMw, Warning, TEXT("book_take: no book window is open (read a book first)"));
				return;
			}
			Ui->BookTakeNow();
			UE_LOG(LogMw, Display, TEXT("book_take: requested the take of the open book"));
		}, TEXT("mw.book_take"), 1800, MwAfterArg(Args));
	}));

/* The two Slate helpers mw.take_stack clicks with, defined below in the anonymous namespace of
   mw.talk_input_test and used there and by mw.ring_quest_test: the pointer of the player at a point, and the
   screen coordinates a hit test routes a click with. Declared here so a command above them can use them. */
namespace
{
	bool TalkInputPointer(UWorld* World, const TSharedPtr<SWidget>& Widget, const FVector2D& Point, bool bDown);
	FVector2D TalkInputScreenPoint(const TSharedPtr<SWidget>& Widget, const FVector2D& Absolute);
}

/* Clicks one loot stack of the container window that is already open, with the pointer of the player: the
   press goes through Slate to the cell of the grid, the same handler a real click of the mouse reaches
   (SMwItemGrid::OnMouseButtonDown). It writes no state and names no reference: mw.take_stack only acts on the
   open container, and does nothing when no container is open. The item id is not case sensitive; underscores
   stay as they are (war_axe_airan_ammu), and an id with a space is written as several words, which are joined
   with a space. The word close_window clicks the Close button of the window instead of a cell. */
static FAutoConsoleCommandWithWorldAndArgs GMwTakeStack(
	TEXT("mw.take_stack"),
	TEXT("Clicks one loot stack of the open container window, as a player click on that cell does: "
		"mw.take_stack <item id> [after=<frames>], or mw.take_stack close_window to click its Close button. "
		"The id is case insensitive; underscores stay as they are (war_axe_airan_ammu); an id with a space is "
		"written as several words, which are joined with a space (\"long sword\"). "
		"For example mw.take_stack iron_dagger after=60"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		// The item id is every argument that is not after=<frames>, joined with a space; '_' stays as written.
		TArray<FString> Words;
		for (const FString& Arg : Args)
		{
			if (!Arg.StartsWith(TEXT("after=")))
			{
				Words.Add(Arg);
			}
		}
		const FString Id = FString::Join(Words, TEXT(" "));
		MwWhenWorldReady([Id](UWorld* World)
		{
			UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
			if (Ui == nullptr)
			{
				UE_LOG(LogMw, Warning, TEXT("take_stack: no interface in this world"));
				return;
			}
			if (Id.IsEmpty())
			{
				UE_LOG(LogMw, Warning, TEXT("take_stack: usage mw.take_stack <item id|close_window> [after=<frames>]"));
				return;
			}
			if (!Ui->IsContainerOpen())
			{
				UE_LOG(LogMw, Warning, TEXT("take_stack: no container window is open (activate a container first)"));
				return;
			}
			// The window the click goes to, the same widget the ring quest test clicks on.
			const TSharedPtr<SWidget> Window = Ui->ContainerWindowWidget();
			if (!Window.IsValid())
			{
				UE_LOG(LogMw, Warning, TEXT("take_stack: the container window widget is gone"));
				return;
			}
			// The point the click goes to: a cell of the id (ContainerCellCenter names the first cell of the id,
			// as mw.ring_quest_test step 4 does), or the Close button when the word is close_window.
			FMwUiItemWindows& Windows = Ui->ItemWindows();
			const bool bClose = Id.Equals(TEXT("close_window"), ESearchCase::IgnoreCase);
			FVector2D Center;
			const bool bFound = bClose ? Windows.ContainerCloseButtonCenter(Center)
				: Windows.ContainerCellCenter(Id, Center);
			if (!bFound)
			{
				if (bClose)
				{
					UE_LOG(LogMw, Warning, TEXT("take_stack: the container window has no Close button"));
				}
				else
				{
					UE_LOG(LogMw, Warning, TEXT("take_stack: the open container shows no stack of '%s'"), *Id);
				}
				return;
			}
			const FVector2D Point = TalkInputScreenPoint(Window, Center);
			// The press and the release of the left button, the way the ring quest test sends one click.
			const bool bDown = TalkInputPointer(World, Window, Point, true);
			const bool bUp = TalkInputPointer(World, Window, Point, false);
			UE_LOG(LogMw, Display, TEXT("take_stack: clicked %s at %.0f,%.0f (down=%d up=%d)"),
				bClose ? TEXT("the Close button") : *FString::Printf(TEXT("the stack of '%s'"), *Id),
				Point.X, Point.Y, bDown ? 1 : 0, bUp ? 1 : 0);
		}, TEXT("mw.take_stack"), 1800, MwAfterArg(Args));
	}));

/* Turns the camera of the pawn onto a built reference, so that a frame of the HUD can show its label
   (mw.ui_shot window=hud). The cell key may write its comma as ';', which is what the command line of -ExecCmds
   needs: the comma there separates the commands of one run. */
/* Opens the conversation with the first actor of an NPC_ id in the loaded cells, through the code of the Space key
   (Game/MwActivate, runtime step step 23): mw.talk <npc id> [after=<frames>] [ask=<topic>]. An id with a space
   writes it as '_'. ask= is the click of a topic of the list or of a link - the same call the window makes - so a
   frame can show an answer and the buttons of its Choice. */
static FAutoConsoleCommandWithWorldAndArgs GMwTalk(
	TEXT("mw.talk"),
	TEXT("Talks to the first actor of an NPC_ id in the loaded cells, as Space does: "
		"mw.talk <npc id> [after=<frames>] [ask=<topic>]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		FString Id;
		FString Ask;
		for (const FString& Arg : Args)
		{
			if (Arg.StartsWith(TEXT("after=")))
			{
				continue;
			}
			if (Arg.StartsWith(TEXT("ask=")))
			{
				Ask = Arg.Mid(4).Replace(TEXT("_"), TEXT(" "));
				continue;
			}
			Id = Arg.Replace(TEXT("_"), TEXT(" "));
		}
		MwWhenWorldReady([Id, Ask](UWorld* World)
		{
			FMwLookTarget Target;
			for (TObjectIterator<UMwActorColliderComponent> It; It; ++It)
			{
				if (It->GetWorld() == World && It->BaseId.Equals(Id, ESearchCase::IgnoreCase))
				{
					Target.Actor = *It;
					break;
				}
			}
			if (Target.IsEmpty())
			{
				UE_LOG(LogMw, Warning, TEXT("talk: no actor of %s in the loaded cells"), *Id);
				return;
			}
			FString Message;
			const bool bDone = MwActivate(World, Target, Message);
			UE_LOG(LogMw, Display, TEXT("talk: %s %s"), *Target.Describe(), bDone ? TEXT("opened") : TEXT("did not open"));
			if (!Ask.IsEmpty() && bDone)
			{
				// The click of a row of the list or of a link of the history (IMwDialogueController::AskTopic).
				if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World))
				{
					const TSharedPtr<FMwUiDialogueWindow> Window = Ui->DialogueWindow();
					if (Window.IsValid() && Window->ControllerRef().IsValid())
					{
						Window->ControllerRef()->AskTopic(Ask);
						UE_LOG(LogMw, Display, TEXT("talk: asked '%s', %d entries, %d choices wait"), *Ask,
							Window->ControllerRef()->View().History.Num(),
							Window->ControllerRef()->View().Choices.Num());
					}
				}
			}
		}, TEXT("mw.talk"), 1800, MwAfterArg(Args));
	}));

/* Answers the conversation that is open now, through the same calls the window makes (UI/MwDialogueWindow.h):
   mw.dialogue_reply <number|goodbye>. A number is the click of a row of the list - the window checks that the
   number is offered before it calls IMwDialogueController::Choose - and 'goodbye' is the click of the goodbye
   button, which closes the window through UMwUiSubsystem::CloseDialogue. It never opens a conversation and
   never writes game data of its own: mw.talk opens, this answers. */
static FAutoConsoleCommandWithWorldAndArgs GMwDialogueReply(
	TEXT("mw.dialogue_reply"),
	TEXT("Answers the open dialogue window: mw.dialogue_reply <number|goodbye>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		if (Args.Num() != 1)
		{
			UE_LOG(LogMw, Warning, TEXT("dialogue_reply: usage mw.dialogue_reply <number|goodbye>"));
			return;
		}
		const FString& Arg = Args[0];
		MwWhenWorldReady([Arg](UWorld* World)
		{
			UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
			if (!Ui)
			{
				UE_LOG(LogMw, Warning, TEXT("dialogue_reply: no UI subsystem"));
				return;
			}
			const TSharedPtr<FMwUiDialogueWindow> Window = Ui->DialogueWindow();
			if (!Window.IsValid() || !Window->ControllerRef().IsValid())
			{
				UE_LOG(LogMw, Warning, TEXT("dialogue_reply: no dialogue window is open"));
				return;
			}
			const TSharedPtr<IMwDialogueController> Controller = Window->ControllerRef();
			if (Arg == TEXT("goodbye"))
			{
				// The click of the goodbye button: the window closes itself, as the runtime does.
				Ui->CloseDialogue();
				UE_LOG(LogMw, Display, TEXT("dialogue_reply: said goodbye, the window closed"));
				return;
			}
			int32 Number = 0;
			if (!LexTryParseString(Number, *Arg))
			{
				UE_LOG(LogMw, Warning, TEXT("dialogue_reply: '%s' is neither a number nor 'goodbye'"), *Arg);
				return;
			}
			const FMwDialogueView& View = Controller->View();
			const bool bOffered = View.Choices.ContainsByPredicate(
				[Number](const FMwDialogueChoice& Choice) { return Choice.Number == Number; });
			if (!bOffered)
			{
				UE_LOG(LogMw, Warning, TEXT("dialogue_reply: choice %d is not offered (%d choices wait)"),
					Number, View.Choices.Num());
				return;
			}
			// The click of the row of the list (IMwDialogueController::Choose), the same call the window makes.
			Controller->Choose(Number);
			UE_LOG(LogMw, Display, TEXT("dialogue_reply: chose %d, %d entries, %d choices wait"),
				Number, Controller->View().History.Num(), Controller->View().Choices.Num());
		}, TEXT("mw.dialogue_reply"), 1800, MwAfterArg(Args));
	}));

/* The smoke input of the generic bribe (the fixed core contract of World/MwDialogueView.h): mw.bribe
   <10|100|1000> [after=<frames>]. The amount goes through FMwUiDialogueWindow::Bribe - the same call the bribe
   buttons of the dialogue window make - which guards the window and then calls IMwDialogueController::Bribe;
   the mechanics and the state writes stay in the controller. The log reports attempted or refused with the
   disposition and the available gold before and after, so a Classic Intel acceptance run can read one line. */
static FAutoConsoleCommandWithWorldAndArgs GMwBribe(
	TEXT("mw.bribe"),
	TEXT("Offers a generic bribe in the open dialogue window, as the bribe buttons do: "
		"mw.bribe <10|100|1000> [after=<frames>]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		int32 Gold = 0;
		bool bAmount = false;
		for (const FString& Arg : Args)
		{
			if (Arg.StartsWith(TEXT("after=")))
			{
				continue;
			}
			const int32 Amount = FCString::Atoi(*Arg);
			if (Amount == 10 || Amount == 100 || Amount == 1000)
			{
				Gold = Amount;
				bAmount = true;
			}
		}
		if (!bAmount)
		{
			UE_LOG(LogMw, Warning, TEXT("bribe: usage mw.bribe <10|100|1000> [after=<frames>]"));
			return;
		}
		MwWhenWorldReady([Gold](UWorld* World)
		{
			UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
			if (!Ui)
			{
				UE_LOG(LogMw, Warning, TEXT("bribe: no UI subsystem"));
				return;
			}
			const TSharedPtr<FMwUiDialogueWindow> Window = Ui->DialogueWindow();
			if (!Window.IsValid() || !Window->ControllerRef().IsValid())
			{
				UE_LOG(LogMw, Warning, TEXT("bribe: no dialogue window is open"));
				return;
			}
			const FMwDialogueView& Before = Window->ControllerRef()->View();
			const int32 Disposition0 = Before.Disposition;
			const int32 Gold0 = Before.AvailableBribeGold;
			// The same call the bribe buttons of the window make; the controller owns the mechanics.
			const bool bAttempted = Window->Bribe(Gold);
			const FMwDialogueView& After = Window->ControllerRef()->View();
			UE_LOG(LogMw, Display,
				TEXT("bribe: %d gold %s: disposition %d -> %d, available gold %d -> %d"),
				Gold, bAttempted ? TEXT("attempted") : TEXT("refused"),
				Disposition0, After.Disposition, Gold0, After.AvailableBribeGold);
		}, TEXT("mw.bribe"), 1800, MwAfterArg(Args));
	}));

/* Asks a topic of the conversation that is open now, through the same call the window makes when the player
   clicks a topic row: FMwUiDialogueWindow::AskTopic, which refuses while a Choice waits or goodbye locks the
   talk and then calls IMwDialogueController::AskTopic. It never opens a conversation and never bypasses the
   choice locks: mw.dialogue_ask <topic words...>, the words joined with a space, with an optional after=<frames>
   scheduling argument removed from them. */
static FAutoConsoleCommandWithWorldAndArgs GMwDialogueAsk(
	TEXT("mw.dialogue_ask"),
	TEXT("Asks a topic in the open dialogue window, as a topic click does: mw.dialogue_ask <topic words...> [after=<frames>]; use %27 for an apostrophe"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		TArray<FString> Words;
		for (const FString& Arg : Args)
		{
			if (!Arg.StartsWith(TEXT("after=")))
			{
				Words.Add(Arg);
			}
		}
		// The console quoting turns a literal apostrophe into a double quote and swallows the rest of the
		// line, so topics are typed with %27 in place of the apostrophe; decoded here, nothing else touched.
		const FString Topic = FString::Join(Words, TEXT(" ")).Replace(TEXT("%27"), TEXT("'"), ESearchCase::CaseSensitive);
		if (Topic.IsEmpty())
		{
			UE_LOG(LogMw, Warning, TEXT("dialogue_ask: usage mw.dialogue_ask <topic words...> [after=<frames>]"));
			return;
		}
		MwWhenWorldReady([Topic](UWorld* World)
		{
			UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
			if (!Ui)
			{
				UE_LOG(LogMw, Warning, TEXT("dialogue_ask: no UI subsystem"));
				return;
			}
			const TSharedPtr<FMwUiDialogueWindow> Window = Ui->DialogueWindow();
			if (!Window.IsValid() || !Window->ControllerRef().IsValid())
			{
				UE_LOG(LogMw, Warning, TEXT("dialogue_ask: no dialogue window is open"));
				return;
			}
			// The same call the topic row click makes (AskTopicRow -> AskTopic); the window guards the locks.
			Window->AskTopic(Topic);
			const FMwDialogueView& View = Window->ControllerRef()->View();
			UE_LOG(LogMw, Display, TEXT("dialogue_ask: asked '%s', %d entries, %d choices wait"),
				*Topic, View.History.Num(), View.Choices.Num());
		}, TEXT("mw.dialogue_ask"), 1800, MwAfterArg(Args));
	}));

/* The paid ferry after a native ray activation: mw.dialogue_travel <npc id words...> to=<row> [after=<frames>].
   The expected NPC id is matched case-insensitively against the live dialogue window (Ui->DialogueWindow, its
   IsOpen and its controller's View().NpcId), then FMwUiDialogueWindow::SelectTravelService asks the Kind 5
   service row through AskTopicRow - the same handler a topic row click takes, so the choice and goodbye guards
   and CheckServiceRefused run exactly as for the player. A stale travel window is closed first (CloseTravelWindow
   before the service, so TravelTo can never run against a window that is not the one this service opened), and
   TravelTo is called only when the travel window is actually in the stack after the service ran. No direct
   OpenTravelWindow, no state writes and no teleport of its own: the existing travel mechanics do the trip. */
static FAutoConsoleCommandWithWorldAndArgs GMwDialogueTravel(
	TEXT("mw.dialogue_travel"),
	TEXT("Takes the travel service of the open dialogue window: mw.dialogue_travel <npc id words...> to=<row> [after=<frames>]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		FString Id;
		int32 Row = -1;
		bool bRow = false;
		for (const FString& Arg : Args)
		{
			if (Arg.StartsWith(TEXT("after=")))
			{
				continue;
			}
			if (FParse::Value(*Arg, TEXT("to="), Row))
			{
				bRow = true;
				continue;
			}
			Id += Id.IsEmpty() ? Arg : FString(TEXT(" ")) + Arg;
		}
		if (Id.IsEmpty() || !bRow || Row < 0)
		{
			UE_LOG(LogMw, Warning, TEXT("dialogue_travel: usage mw.dialogue_travel <npc id words...> to=<row> [after=<frames>]"));
			return;
		}
		MwWhenWorldReady([Id, Row](UWorld* World)
		{
			UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
			if (!Ui)
			{
				UE_LOG(LogMw, Warning, TEXT("dialogue_travel: no UI subsystem"));
				return;
			}
			const TSharedPtr<FMwUiDialogueWindow> Window = Ui->DialogueWindow();
			if (!Window.IsValid() || !Window->IsOpen() || !Window->ControllerRef().IsValid())
			{
				UE_LOG(LogMw, Warning, TEXT("dialogue_travel: no dialogue window is open"));
				return;
			}
			const FMwDialogueView& View = Window->ControllerRef()->View();
			if (!View.NpcId.Equals(Id, ESearchCase::IgnoreCase))
			{
				UE_LOG(LogMw, Warning, TEXT("dialogue_travel: the open conversation is with '%s', not '%s'"),
					*View.NpcId, *Id);
				return;
			}
			// A stale travel window cannot be used: it goes away before the service runs.
			Ui->CloseTravelWindow();
			if (!Window->SelectTravelService())
			{
				UE_LOG(LogMw, Warning, TEXT("dialogue_travel: '%s' offers no travel service here"), *Id);
				return;
			}
			// The trip only when the service actually opened the travel window (AskTopicRow -> OpenTravelWindow).
			if (!Ui->IsWindowOpen(Ui->TravelWindowWidget()))
			{
				UE_LOG(LogMw, Display, TEXT("dialogue_travel: the service of '%s' opened no travel window (refused or no destination)"), *Id);
				return;
			}
			UE_LOG(LogMw, Display, TEXT("dialogue_travel: travel window open, row %d %s"), Row,
				Ui->TravelTo(Row) ? TEXT("travelled") : TEXT("refused"));
		}, TEXT("mw.dialogue_travel"), 1800, MwAfterArg(Args));
	}));

static FAutoConsoleCommandWithWorldAndArgs GMwMainQuestOpeningTest(
	TEXT("mw.main_quest_opening_test"),
	TEXT("Walks the opening of the main quest on a fresh seeded start: opens the conversation with Caius Cosades, "
		"asks 'Report to Caius Cosades', takes the package (choice 1), hears the spymaster's answer (choice 3) and "
		"asks 'Orders', checking the package, the journal and the gold at every step; logs PASS or FAIL and, with "
		"'quit', exits (code 1 on a failure). Diagnostic only: it never seeds state and never writes game data"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		const bool bQuit = Args.Contains(TEXT("quit"));
		MwWhenWorldReady([bQuit](UWorld* World)
		{
			auto Finish = [bQuit](bool bPass, const TCHAR* Reason)
			{
				if (bPass)
				{
					UE_LOG(LogMw, Display, TEXT("main_quest_opening_test: PASS"));
				}
				else
				{
					UE_LOG(LogMw, Warning, TEXT("main_quest_opening_test: FAIL %s"), Reason);
				}
				if (bQuit)
				{
					FPlatformMisc::RequestExitWithStatus(false, bPass ? 0 : 1);
				}
			};
			UMwWorldState* State = UMwWorldState::Get(World);
			if (!State)
			{
				Finish(false, TEXT("no world state"));
				return;
			}
			const int32 Gold0 = State->Count(TEXT("gold_001"));
			if (State->Count(TEXT("bk_a1_1_caiuspackage")) != 1 || State->JournalIndex(TEXT("A1_1_FindSpymaster")) != 1)
			{
				Finish(false, TEXT("not a fresh seeded start (package 1, journal 1)"));
				return;
			}
			FMwLookTarget Target;
			for (TObjectIterator<UMwActorColliderComponent> It; It; ++It)
			{
				if (It->GetWorld() == World && It->BaseId.Equals(TEXT("caius cosades"), ESearchCase::IgnoreCase))
				{
					Target.Actor = *It;
					break;
				}
			}
			if (Target.IsEmpty())
			{
				Finish(false, TEXT("no caius cosades in the loaded cells"));
				return;
			}
			FString Message;
			if (!MwActivate(World, Target, Message))
			{
				Finish(false, TEXT("the conversation did not open"));
				return;
			}
			UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
			const TSharedPtr<FMwUiDialogueWindow> Window = Ui ? Ui->DialogueWindow() : nullptr;
			if (!Window.IsValid() || !Window->ControllerRef().IsValid())
			{
				Finish(false, TEXT("no dialogue window after the activation"));
				return;
			}
			const TSharedPtr<IMwDialogueController> Controller = Window->ControllerRef();
			Controller->AskTopic(TEXT("Report to Caius Cosades"));
			if (!Controller->View().Choices.ContainsByPredicate([](const FMwDialogueChoice& Choice) { return Choice.Number == 1; }))
			{
				Finish(false, TEXT("no choice 1 after 'Report to Caius Cosades'"));
				return;
			}
			Controller->Choose(1);
			if (State->Count(TEXT("bk_a1_1_caiuspackage")) != 0)
			{
				Finish(false, TEXT("the package is still in the inventory after choice 1"));
				return;
			}
			if (!Controller->View().Choices.ContainsByPredicate([](const FMwDialogueChoice& Choice) { return Choice.Number == 3; }))
			{
				Finish(false, TEXT("no choice 3 after the package"));
				return;
			}
			Controller->Choose(3);
			if (State->JournalIndex(TEXT("A1_1_FindSpymaster")) != 14)
			{
				Finish(false, TEXT("the journal is not 14 after choice 3"));
				return;
			}
			Controller->AskTopic(TEXT("Orders"));
			if (State->JournalIndex(TEXT("A1_1_FindSpymaster")) != 18)
			{
				Finish(false, TEXT("the journal is not 18 after 'Orders'"));
				return;
			}
			if (State->Count(TEXT("gold_001")) != Gold0 + 200)
			{
				Finish(false, TEXT("the gold is not the initial + 200 after 'Orders'"));
				return;
			}
			Finish(true, nullptr);
		}, TEXT("mw.main_quest_opening_test"), 1800);
	}));

static FAutoConsoleCommandWithWorldAndArgs GMwGoto(
	TEXT("mw.goto"),
	TEXT("Moves the pawn to the ground under a reference and turns the camera onto it: mw.goto ref=<cellkey>:<refnum>"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		MwWhenWorldReady([Args](UWorld* World)
		{
			FString Ref;
			for (const FString& Arg : Args)
			{
				if (Arg.StartsWith(TEXT("ref=")))
				{
					Ref = Arg.Mid(4);
				}
			}
			int32 Colon = INDEX_NONE;
			if (!Ref.FindLastChar(TEXT(':'), Colon))
			{
				UE_LOG(LogMw, Warning, TEXT("goto: usage mw.goto ref=<cellkey>:<refnum>, for example ref=-2,-10:266939 (a ';' may stand for the comma)"));
				return;
			}
			const FString CellKey = Ref.Left(Colon).Replace(TEXT(";"), TEXT(","));
			const uint32 RefNum = static_cast<uint32>(FCString::Atoi(*Ref.Mid(Colon + 1)));
			UMwActivatableComponent* Component = MwFindActivatable(World, CellKey, RefNum);
			if (Component == nullptr)
			{
				UE_LOG(LogMw, Warning, TEXT("goto: no built component for %s"), *Ref);
				return;
			}
			APlayerController* PC = World->GetFirstPlayerController();
			APawn* Pawn = PC ? PC->GetPawn() : nullptr;
			if (PC == nullptr || Pawn == nullptr)
			{
				UE_LOG(LogMw, Warning, TEXT("goto: no pawn to move"));
				return;
			}
			// A step to the side of the reference and the ground under that point: the pawn is to stand, not to hang
			// in the air, and the capsule of the walk pawn is 95 cm half-height.
			const FVector To = Component->Bounds.Origin;
			FVector Stand = To + FVector(120.0, 0.0, 95.0);
			FHitResult Ground;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(MwGotoGround), false, Pawn);
			if (World->LineTraceSingleByChannel(Ground, To + FVector(120.0, 0.0, 200.0), To + FVector(120.0, 0.0, -400.0), ECC_Visibility, Params))
			{
				Stand = Ground.Location + FVector(0.0, 0.0, 95.0);
			}
			Pawn->SetActorLocation(Stand, /*bSweep =*/ false, nullptr, ETeleportType::TeleportPhysics);
			// The camera turns from the eye, not from the feet: the look ray starts at the eye, so aiming from the
			// capsule centre would look 95 cm over a small thing such as a lantern.
			const FVector Eye = Stand + FVector(0.0, 0.0, AMwWalkPawn::EyeAboveCentreCm());
			PC->SetControlRotation((To - Eye).GetSafeNormal().Rotation());
			UE_LOG(LogMw, Display, TEXT("goto: %s at %s, the pawn stands at %s"), *Component->Describe(), *To.ToString(), *Stand.ToString());
			// The world is held weak: an activation in these half a second can start a travel (OpenLevel), and a raw
			// pointer to the world then outlives it and crashes the look. When the world is gone there is no pawn
			// to log a look for, so the tick says so and stops.
			const TWeakObjectPtr<UWorld> WeakWorld(World);
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakWorld](float) -> bool
			{
				UWorld* LookWorld = WeakWorld.Get();
				if (LookWorld == nullptr)
				{
					UE_LOG(LogMw, Warning, TEXT("goto: the world went away (a travel began) before the look could be logged"));
					return false;
				}
				MwLogLook(LookWorld);
				return false;
			}), 0.5);
		}, TEXT("mw.goto"));
	}));

static FAutoConsoleCommandWithWorldAndArgs GMwFace(
	TEXT("mw.face"),
	TEXT("Turns the camera of the pawn onto a reference: mw.face ref=<cellkey>:<refnum> [after=<frames>] (ref=here:<refnum> uses the loaded interior)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		MwWhenWorldReady([Args](UWorld* World)
		{
		FString Ref;
		for (const FString& Arg : Args)
		{
			if (Arg.StartsWith(TEXT("ref=")))
			{
				Ref = Arg.Mid(4);
			}
		}
		int32 Colon = INDEX_NONE;
		if (!Ref.FindLastChar(TEXT(':'), Colon))
		{
			UE_LOG(LogMw, Warning, TEXT("face: usage mw.face ref=<cellkey>:<refnum>, for example ref=-2,-10:266939 (a ';' may stand for the comma)"));
			return;
		}
		FString CellKey = Ref.Left(Colon).Replace(TEXT(";"), TEXT(","));
		if (Ref.Left(Colon).Equals(TEXT("here"), ESearchCase::IgnoreCase))
		{
			// The interior the world loaded in, keyed as the world subsystem keys its build jobs (Job.StateKey).
			const AMwGameMode* Mode = World ? World->GetAuthGameMode<AMwGameMode>() : nullptr;
			if (!Mode || Mode->CellTarget().Kind != EMwCellKind::Interior)
			{
				UE_LOG(LogMw, Warning, TEXT("face: ref=here: needs an interior world, this one is not interior"));
				return;
			}
			CellKey = MwLeveled::CellKey(Mode->CellTarget().Name);
		}
		const uint32 RefNum = static_cast<uint32>(FCString::Atoi(*Ref.Mid(Colon + 1)));
		UMwActivatableComponent* Component = MwFindActivatable(World, CellKey, RefNum);
		FVector To = FVector::ZeroVector;
		FString Desc;
		if (Component != nullptr)
		{
			To = Component->Bounds.Origin;
			Desc = Component->Describe();
		}
		else
		{
			// Doors have no activatable component: look for the door component of the same reference on the loaded cells.
			for (TActorIterator<AMwCell> It(World); It; ++It)
			{
				TArray<UMwDoorComponent*> Doors;
				It->GetComponents<UMwDoorComponent>(Doors);
				for (const UMwDoorComponent* Door : Doors)
				{
					if (Door && Door->CellKey == CellKey && Door->RefNum == RefNum)
					{
						To = IsValid(Door->Box.Get()) ? Door->Box->Bounds.Origin : Door->Bounds.Origin;
						Desc = FString::Printf(TEXT("door %s:%u"), *CellKey, RefNum);
						break;
					}
				}
				if (!Desc.IsEmpty())
				{
					break;
				}
			}
			if (Desc.IsEmpty())
			{
				UE_LOG(LogMw, Warning, TEXT("face: no built component for %s"), *Ref);
				return;
			}
		}
		APlayerController* PC = World->GetFirstPlayerController();
		const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		if (PC == nullptr || Pawn == nullptr)
		{
			UE_LOG(LogMw, Warning, TEXT("face: no pawn to turn"));
			return;
		}
		const FVector From = Pawn->GetActorLocation() + FVector(0.0, 0.0, AMwWalkPawn::EyeAboveCentreCm());
		const FVector Dir = (To - From).GetSafeNormal();
		if (Dir.IsNearlyZero())
		{
			UE_LOG(LogMw, Warning, TEXT("face: the pawn stands where the reference is"));
			return;
		}
		PC->SetControlRotation(FRotationMatrix::MakeFromX(Dir).Rotator());
		UE_LOG(LogMw, Display, TEXT("face: %s at %s, %.0f cm from the pawn, the camera turns %.1f degrees"),
			*Desc, *To.ToString(), FVector::Dist(From, To),
			FRotationMatrix::MakeFromX(Dir).Rotator().Yaw);
		// The pawn traces again in the Tick after the camera turned: log what he sees then, so the label of the HUD
		// can be checked against what the frame shows.
		// The world is held weak: the pawn may activate a load door before this half second is up, and the travel
		// destroys the world the tick would otherwise read through a raw pointer (FWeakObjectPtr::Get crash).
		const TWeakObjectPtr<UWorld> WeakWorld(World);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakWorld](float) -> bool
		{
			UWorld* LookWorld = WeakWorld.Get();
			if (LookWorld == nullptr)
			{
				UE_LOG(LogMw, Warning, TEXT("face: the world went away (a travel began) before the look could be logged"));
				return false;
			}
			MwLogLook(LookWorld);
			return false;
		}), 0.5);
		}, TEXT("mw.face"), 1800, MwAfterArg(Args));
	}));

static FAutoConsoleCommandWithWorldAndArgs GMwFaceActor(
	TEXT("mw.face_actor"),
	TEXT("Turns the camera of the pawn onto the actor of a base id: mw.face_actor <actor_base_id> [after=<frames>]. The id may contain spaces; '_' is literal (creature ids have underscores)."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		FString Id;
		for (const FString& Arg : Args)
		{
			if (!Arg.StartsWith(TEXT("after=")))
			{
				if (!Id.IsEmpty())
				{
					Id += TEXT(" ");
				}
				Id += Arg;
			}
		}
		if (Id.IsEmpty())
		{
			UE_LOG(LogMw, Warning, TEXT("face_actor: usage mw.face_actor <actor_base_id> [after=<frames>]"));
			return;
		}
		const int32 After = MwAfterArg(Args);
		MwWhenWorldReady([Id, After](UWorld* World)
		{
			UMwWorldSubsystem* Loader = World ? World->GetSubsystem<UMwWorldSubsystem>() : nullptr;
			FMwLookTarget Target;
			if (!Loader || !Loader->LookTargetOfBase(Id, Target))
			{
				UE_LOG(LogMw, Warning, TEXT("face_actor: no look target for the base id %s"), *Id);
				return;
			}
			UMwActorColliderComponent* Actor = Target.Actor.Get();
			if (Actor == nullptr)
			{
				UE_LOG(LogMw, Warning, TEXT("face_actor: the look target for %s has no actor"), *Id);
				return;
			}
			APlayerController* PC = World->GetFirstPlayerController();
			if (PC == nullptr)
			{
				UE_LOG(LogMw, Warning, TEXT("face_actor: no player controller to turn"));
				return;
			}
			const APawn* Pawn = PC->GetPawn();
			if (Pawn == nullptr)
			{
				UE_LOG(LogMw, Warning, TEXT("face_actor: no pawn to turn"));
				return;
			}
			const FVector From = PC->PlayerCameraManager ? PC->PlayerCameraManager->GetCameraLocation()
				: Pawn->GetActorLocation() + FVector(0.0, 0.0, AMwWalkPawn::EyeAboveCentreCm());
			const FVector To = Actor->Bounds.Origin;
			const FVector Dir = (To - From).GetSafeNormal();
			if (Dir.IsNearlyZero())
			{
				UE_LOG(LogMw, Warning, TEXT("face_actor: the camera stands where the actor is"));
				return;
			}
			PC->SetControlRotation(FRotationMatrix::MakeFromX(Dir).Rotator());
			UE_LOG(LogMw, Display, TEXT("face_actor: %s at %s, %.0f cm from the view, the camera turns %.1f degrees"),
				*Id, *To.ToString(), FVector::Dist(From, To),
				FRotationMatrix::MakeFromX(Dir).Rotator().Yaw);
		}, TEXT("mw.face_actor"), 1800, After);
	}));

	// mw.equip: the equipment path of an inventory click (MwUiItemWindows::OnInventoryCellClicked) as a command.
	// It only toggles what the player already owns - TogglePlayerEquipment refuses an unowned id - and it checks
	// IsPlayerItemEquipped first, so a second call leaves the item equipped instead of unequipping it again.
	static FAutoConsoleCommandWithWorldAndArgs GMwEquip(
		TEXT("mw.equip"),
		TEXT("Equips an owned item the way an inventory click does: mw.equip <owned_item_base_id> [after=<frames>]."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
		{
			FString Id;
			for (const FString& Arg : Args)
			{
				if (!Arg.StartsWith(TEXT("after=")))
				{
					Id = Arg;
					break;
				}
			}
			if (Id.IsEmpty())
			{
				UE_LOG(LogMw, Warning, TEXT("equip: usage mw.equip <owned_item_base_id> [after=<frames>]"));
				return;
			}
			const int32 After = MwAfterArg(Args);
			MwWhenWorldReady([Id, After](UWorld* World)
			{
				UMwGameInstance* Instance = World ? World->GetGameInstance<UMwGameInstance>() : nullptr;
				if (!Instance || !Instance->Content.IsValid())
				{
					UE_LOG(LogMw, Warning, TEXT("equip: no game instance or content"));
					return;
				}
				UMwWorldState* State = UMwWorldState::Get(World);
				if (State == nullptr)
				{
					UE_LOG(LogMw, Warning, TEXT("equip: no world state"));
					return;
				}
				if (State->IsPlayerItemEquipped(Id))
				{
					UE_LOG(LogMw, Display, TEXT("equip: '%s' is already equipped"), *Id);
					return;
				}
				if (State->TogglePlayerEquipment(*Instance->Content, Id))
				{
					UE_LOG(LogMw, Display, TEXT("equip: equipped '%s'"), *Id);
				}
				else
				{
					UE_LOG(LogMw, Warning, TEXT("equip: '%s' is unavailable: not owned or not equippable"), *Id);
				}
			}, TEXT("mw.equip"), 1800, After);
		}));

namespace
{
	/* The scenario of roadmap stage 3, in one command (spec 6 of the runtime step 22 design: "the ring scenario
	   passes by a command"): the barrel of the character creation, its window, the ring in it, the inventory of the
	   player. Every step says PASS or FAIL and the run ends with "ring_test: PASS" or "ring_test: FAIL <step>";
	   with 'quit' a failure leaves exit code 1.

	   The steps run on the core ticker and wait for what the other commands wait for - the scene built and the
	   loader idle - so the game code holds no sleep: a step runs on the first settled frame after the one before
	   it, and a step that does not come in its frame budget fails the test instead of hanging.

	   world     the cells are ready and the pawn stands in the cell the barrel of the ring is in, and that barrel
	             is built as a container reference of its own (spec 4 of the design);
	   activate  the same MwActivate the Space key of the pawn calls (Game/MwActivate.h) opens the container, and
	             the container window is open with the ring and two cups in it;
	   take      the ring goes to the player through the function a click on its cell of the window calls
	             (MwItemGrid::TakeStack, the one FMwUiItemWindows::OnContainerCellClicked calls) and not through
	             UMwWorldState directly: the barrel no longer holds it and the inventory does;
	   close     the windows close the way the Close button of the container window closes them, the ring stays
	             with the player and the barrel keeps its two cups. */

	// The barrel the ring of the character creation stands in: cell -2,-9, reference 0x02a333.
	const TCHAR* RingCellKey = TEXT("-2,-9");
	constexpr uint32 RingBarrelRef = 172851;
	const TCHAR* RingBarrelId = TEXT("chargen barrel fatigue");
	const TCHAR* RingId = TEXT("ring_keley");
	const TCHAR* CupId = TEXT("misc_com_wood_cup_01");
	// Frames of a settled loader between two steps, and the budget of one step.
	constexpr int32 RingSettleFrames = 3;
	constexpr int32 RingStepFrames = 900;

	struct FRingTest
	{
		bool bQuit = false;
		// 0 world, 1 activate, 2 take, 3 close.
		int32 Step = 0;
		// Frames left for the current step, and the frames to wait before it runs.
		int32 Frames = RingStepFrames;
		int32 Settle = 0;
		// The first step that failed, empty while the scenario holds.
		FString Failed;
		TWeakObjectPtr<UMwActivatableComponent> Barrel;
	};

	const TCHAR* RingStepName(int32 Step)
	{
		switch (Step)
		{
		case 0: return TEXT("world");
		case 1: return TEXT("activate");
		case 2: return TEXT("take");
		default: return TEXT("close");
		}
	}

	void RingPass(const TCHAR* Step, const FString& Detail)
	{
		UE_LOG(LogMw, Display, TEXT("ring_test %s: PASS %s"), Step, *Detail);
	}

	void RingFail(FRingTest& Test, const TCHAR* Step, const FString& Detail)
	{
		UE_LOG(LogMw, Error, TEXT("ring_test %s: FAIL %s"), Step, *Detail);
		if (Test.Failed.IsEmpty())
		{
			Test.Failed = Step;
		}
	}

	// The last line of the run, and the exit code: only a forced exit keeps the status on Windows (CrawlDone).
	bool RingFinish(FRingTest& Test)
	{
		if (Test.Failed.IsEmpty())
		{
			UE_LOG(LogMw, Display, TEXT("ring_test: PASS"));
		}
		else
		{
			UE_LOG(LogMw, Error, TEXT("ring_test: FAIL %s"), *Test.Failed);
		}
		if (Test.bQuit)
		{
			const bool bFailed = !Test.Failed.IsEmpty();
			FPlatformMisc::RequestExitWithStatus(bFailed, bFailed ? 1 : 0);
		}
		return false;
	}

	// How many of an id the contents of the barrel hold, 0 when the container was never opened.
	int32 RingHolds(const MwItems::FContents* Contents, const TCHAR* Id)
	{
		int32 Count = 0;
		if (Contents != nullptr)
		{
			for (const MwLeveled::FInventoryEntry& Entry : Contents->Items)
			{
				if (Entry.Id == Id)
				{
					// A negative NPCO line takes away from the stack, the way items.py and containerstore.cpp read it.
					Count += Entry.Count;
				}
			}
		}
		return Count;
	}

	// The stacks of the barrel as one line, for the log.
	FString RingContentsLine(const MwItems::FContents* Contents)
	{
		if (Contents == nullptr)
		{
			return TEXT("nothing, the container was not opened");
		}
		TArray<FString> Parts;
		for (const MwLeveled::FInventoryEntry& Entry : Contents->Items)
		{
			Parts.Add(FString::Printf(TEXT("%s x%d"), *Entry.Id, Entry.Count));
		}
		return Parts.IsEmpty() ? TEXT("empty") : FString::Join(Parts, TEXT(", "));
	}

	// One frame of the scenario; false when it is over.
	bool RingStep(FRingTest& Test)
	{
		UWorld* World = GameWorld();
		const AMwGameMode* Mode = World ? Cast<AMwGameMode>(World->GetAuthGameMode()) : nullptr;
		UMwWorldSubsystem* Loader = World ? World->GetSubsystem<UMwWorldSubsystem>() : nullptr;
		if (!World || !Mode || !Mode->IsSceneReady() || !Loader || !Loader->IsIdle())
		{
			if (--Test.Frames > 0)
			{
				return true;
			}
			RingFail(Test, RingStepName(Test.Step), TEXT("the scene and the loader did not come ready"));
			return RingFinish(Test);
		}
		if (Test.Settle > 0)
		{
			--Test.Settle;
			return true;
		}

		UMwWorldState* State = UMwWorldState::Get(World);
		UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
		const UMwGameInstance* Game = World->GetGameInstance<UMwGameInstance>();
		if (State == nullptr || Ui == nullptr || Game == nullptr || !Game->Content.IsValid())
		{
			RingFail(Test, RingStepName(Test.Step), TEXT("no world state, no interface or no records"));
			return RingFinish(Test);
		}
		const TCHAR* Name = RingStepName(Test.Step);
		const MwItems::FContents* Contents = State->ContainerContents(RingCellKey, RingBarrelRef);

		switch (Test.Step)
		{
		case 0:
		{
			Test.Barrel = MwFindActivatable(World, RingCellKey, RingBarrelRef);
			UMwActivatableComponent* Barrel = Test.Barrel.Get();
			const APlayerController* PC = World->GetFirstPlayerController();
			const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
			FString PawnCell = TEXT("no pawn");
			if (Pawn != nullptr)
			{
				const FIntPoint Grid = MwCoords::GridOf(MwCoords::ToMwPosition(Pawn->GetActorLocation()));
				PawnCell = FString::Printf(TEXT("%d,%d"), Grid.X, Grid.Y);
			}
			if (Barrel == nullptr)
			{
				RingFail(Test, Name, FString::Printf(TEXT("no built component for %u of %s (the pawn is at %s, %s)"),
					RingBarrelRef, RingCellKey, *PawnCell, *CurrentCellText(World)));
				return RingFinish(Test);
			}
			if (Barrel->Kind != EMwActivatable::Container || Barrel->BaseId != RingBarrelId)
			{
				RingFail(Test, Name, FString::Printf(TEXT("the reference is %s, not a container named %s"),
					*Barrel->Describe(), RingBarrelId));
				return RingFinish(Test);
			}
			if (PawnCell != RingCellKey)
			{
				RingFail(Test, Name, FString::Printf(TEXT("the pawn stands at %s, not at %s"), *PawnCell, RingCellKey));
				return RingFinish(Test);
			}
			RingPass(Name, FString::Printf(TEXT("%s built at %s, the pawn at %s"), *Barrel->Describe(),
				*Barrel->GetComponentLocation().ToString(), *PawnCell));
			break;
		}
		case 1:
		{
			// The target Space gets: what the ray of the pawn stopped at. Here the reference is named, which is what
			// mw.activate ref= does; MwActivate itself is the code of the key.
			FMwLookTarget Target;
			Target.Activatable = Test.Barrel;
			const FString What = Target.Describe();
			FString Message;
			const bool bDone = MwActivate(World, Target, Message);
			if (!Message.IsEmpty())
			{
				// The pawn shows what the activation answered; the test does the same, so the run looks like the key.
				Ui->ShowMessage(Message);
			}
			Contents = State->ContainerContents(RingCellKey, RingBarrelRef);
			const int32 Rings = RingHolds(Contents, RingId);
			const int32 Cups = RingHolds(Contents, CupId);
			if (!bDone)
			{
				RingFail(Test, Name, FString::Printf(TEXT("%s did not activate"), *What));
				return RingFinish(Test);
			}
			if (!Ui->IsContainerOpen())
			{
				RingFail(Test, Name, TEXT("the container window did not open"));
				return RingFinish(Test);
			}
			if (Rings != 1 || Cups != 2)
			{
				RingFail(Test, Name, FString::Printf(TEXT("the barrel holds %s, not %s x1 and %s x2"),
					*RingContentsLine(Contents), RingId, CupId));
				return RingFinish(Test);
			}
			RingPass(Name, FString::Printf(TEXT("%s open with %s"), *What, *RingContentsLine(Contents)));
			break;
		}
		case 2:
		{
			// The click of a cell of the container window (UI/MwUiItemWindows.cpp OnContainerCellClicked) calls this
			// one function; the test calls it too instead of the world state under the window.
			const bool bTaken = MwItemGrid::TakeStack(*State, RingCellKey, RingBarrelRef, RingId);
			Contents = State->ContainerContents(RingCellKey, RingBarrelRef);
			const int32 Rings = RingHolds(Contents, RingId);
			const int32 Cups = RingHolds(Contents, CupId);
			if (!bTaken)
			{
				RingFail(Test, Name, FString::Printf(TEXT("the click took no %s out of %s"), RingId, *RingContentsLine(Contents)));
				return RingFinish(Test);
			}
			if (State->Count(RingId) != 1)
			{
				RingFail(Test, Name, FString::Printf(TEXT("the inventory holds %d %s, not 1"), State->Count(RingId), RingId));
				return RingFinish(Test);
			}
			if (Rings != 0 || Cups != 2)
			{
				RingFail(Test, Name, FString::Printf(TEXT("the barrel holds %s after the ring was taken"), *RingContentsLine(Contents)));
				return RingFinish(Test);
			}
			if (!Ui->IsContainerOpen())
			{
				RingFail(Test, Name, TEXT("the container window closed by itself"));
				return RingFinish(Test);
			}
			RingPass(Name, FString::Printf(TEXT("the inventory has %s x1, the barrel keeps %s"), RingId, *RingContentsLine(Contents)));
			break;
		}
		default:
		{
			// The Close button of the container window (and Esc, which closes the top of the stack): the two windows
			// are one mode in OpenMW, so the container takes the inventory with it.
			Ui->CloseContainer();
			Contents = State->ContainerContents(RingCellKey, RingBarrelRef);
			const int32 Rings = RingHolds(Contents, RingId);
			const int32 Cups = RingHolds(Contents, CupId);
			if (Ui->IsContainerOpen() || Ui->IsInventoryOpen())
			{
				RingFail(Test, Name, TEXT("a window is still open"));
				return RingFinish(Test);
			}
			if (State->Count(RingId) != 1)
			{
				RingFail(Test, Name, FString::Printf(TEXT("the inventory lost the ring: %d %s"), State->Count(RingId), RingId));
				return RingFinish(Test);
			}
			if (Rings != 0 || Cups != 2)
			{
				RingFail(Test, Name, FString::Printf(TEXT("the barrel holds %s with the windows closed"), *RingContentsLine(Contents)));
				return RingFinish(Test);
			}
			RingPass(Name, FString::Printf(TEXT("both windows closed, the ring with the player, the barrel at %s"),
				*RingContentsLine(Contents)));
			break;
		}
		}

		++Test.Step;
		Test.Frames = RingStepFrames;
		if (Test.Step > 3)
		{
			return RingFinish(Test);
		}
		Test.Settle = RingSettleFrames;
		return true;
	}
}

namespace
{
	/* The scenario of roadmap stage 4 in one command (spec 6 of the step 23 design): the conversation with Fargoth
	   that the Space key opens. Every step says PASS or FAIL and the run ends with "talk_test: PASS" or
	   "talk_test: FAIL <step>"; with 'quit' a failure leaves exit code 1. The steps run on the core ticker and
	   wait for the settled loader the way mw.ring_test does, so the run holds no sleep.

	   world     Fargoth is built as an actor reference of a loaded cell;
	   activate  MwActivate - the code of the Space key - opens the dialogue window, and the greeting is the one
	             tools/tes3tool/dialogue.py gives for the fixed player: the Greeting 5 INFO of the first scene,
	             which needs the journal condition, the globals and the locals of the filter answered;
	   topics    "ring" is a link of that greeting and a topic of the list on the right;
	   ask       the click of the topic (IMwDialogueController::AskTopic, what the window calls): the answer of
	             the ring quest arrives with the two buttons of its Choice;
	   choose    the click of a button (Choose): the answer of that choice is said and the buttons go away;
	   goodbye   Goodbye ends the talk and the window closes with it. */

	// The person of the first scene, and the id of the greeting of the reference report.
	const TCHAR* TalkNpcId = TEXT("fargoth");
	const TCHAR* TalkGreetingId = TEXT("31191105114705102");
	const TCHAR* TalkTopic = TEXT("ring");
	// The button of the ring answer a player without the ring takes (Choice "..." 2 of the INFO).
	constexpr int32 TalkChoice = 2;
	constexpr int32 TalkSettleFrames = 3;
	constexpr int32 TalkStepFrames = 900;

	struct FTalkTest
	{
		bool bQuit = false;
		// 0 world, 1 activate, 2 topics, 3 ask, 4 choices, 5 chosen, 6 goodbye.
		int32 Step = 0;
		int32 Frames = TalkStepFrames;
		int32 Settle = 0;
		FString Failed;
		TWeakObjectPtr<UMwActorColliderComponent> Actor;
		// The controller of the conversation: the same object the buttons and the links of the window call.
		TWeakPtr<IMwDialogueController> Controller;
		// History entries after the last action, so "a new line was said" is a comparison, not a guess.
		int32 LastEntries = 0;
	};

	const TCHAR* TalkStepName(int32 Step)
	{
		switch (Step)
		{
		case 0: return TEXT("world");
		case 1: return TEXT("activate");
		case 2: return TEXT("topics");
		case 3: return TEXT("ask");
		case 4: return TEXT("choices");
		case 5: return TEXT("choose");
		default: return TEXT("goodbye");
		}
	}

	void TalkPass(const TCHAR* Step, const FString& Detail)
	{
		UE_LOG(LogMw, Display, TEXT("talk_test %s: PASS %s"), Step, *Detail);
	}

	void TalkFail(FTalkTest& Test, const TCHAR* Step, const FString& Detail)
	{
		UE_LOG(LogMw, Error, TEXT("talk_test %s: FAIL %s"), Step, *Detail);
		if (Test.Failed.IsEmpty())
		{
			Test.Failed = Step;
		}
	}

	bool TalkFinish(FTalkTest& Test)
	{
		if (Test.Failed.IsEmpty())
		{
			UE_LOG(LogMw, Display, TEXT("talk_test: PASS"));
		}
		else
		{
			UE_LOG(LogMw, Error, TEXT("talk_test: FAIL %s"), *Test.Failed);
		}
		if (Test.bQuit)
		{
			const bool bFailed = !Test.Failed.IsEmpty();
			FPlatformMisc::RequestExitWithStatus(bFailed, bFailed ? 1 : 0);
		}
		return false;
	}

	// The text of one history entry: its runs joined, which is what the window draws.
	FString TalkEntryText(const FMwDialogueEntry& Entry)
	{
		FString Text;
		for (const FMwDialogueRun& Run : Entry.Runs)
		{
			Text += Run.Text;
		}
		return Text;
	}

	// True when one run of the entry is the link of that topic.
	bool TalkHasLink(const FMwDialogueEntry& Entry, const TCHAR* Topic)
	{
		for (const FMwDialogueRun& Run : Entry.Runs)
		{
			if (Run.Topic.Equals(Topic, ESearchCase::IgnoreCase))
			{
				return true;
			}
		}
		return false;
	}

	// The topics of the list as one line, for the log.
	FString TalkTopicLine(const FMwDialogueView& View)
	{
		return View.Topics.IsEmpty() ? TEXT("none") : FString::Join(View.Topics, TEXT(", "));
	}

	bool TalkStep(FTalkTest& Test)
	{
		UWorld* World = GameWorld();
		const AMwGameMode* Mode = World ? Cast<AMwGameMode>(World->GetAuthGameMode()) : nullptr;
		UMwWorldSubsystem* Loader = World ? World->GetSubsystem<UMwWorldSubsystem>() : nullptr;
		if (!World || !Mode || !Mode->IsSceneReady() || !Loader || !Loader->IsIdle())
		{
			if (--Test.Frames > 0)
			{
				return true;
			}
			TalkFail(Test, TalkStepName(Test.Step), TEXT("the scene and the loader did not come ready"));
			return TalkFinish(Test);
		}
		if (Test.Settle > 0)
		{
			--Test.Settle;
			return true;
		}

		UMwWorldState* State = UMwWorldState::Get(World);
		UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
		const TCHAR* Name = TalkStepName(Test.Step);
		const TSharedPtr<FMwUiDialogueWindow> Window = Ui != nullptr ? Ui->DialogueWindow() : nullptr;
		const TSharedPtr<IMwDialogueController> Controller = Test.Controller.Pin();

		switch (Test.Step)
		{
		case 0:
		{
			for (TObjectIterator<UMwActorColliderComponent> It; It; ++It)
			{
				if (It->GetWorld() == World && It->BaseId.Equals(TalkNpcId, ESearchCase::IgnoreCase))
				{
					Test.Actor = *It;
					break;
				}
			}
			UMwActorColliderComponent* Actor = Test.Actor.Get();
			if (Actor == nullptr)
			{
				TalkFail(Test, Name, FString::Printf(TEXT("no built actor of %s in the loaded cells (%s)"),
					TalkNpcId, *CurrentCellText(World)));
				return TalkFinish(Test);
			}
			if (State == nullptr || Ui == nullptr)
			{
				TalkFail(Test, Name, TEXT("no world state or no interface"));
				return TalkFinish(Test);
			}
			TalkPass(Name, FString::Printf(TEXT("%s of %s built, random100=%.0f"), *Actor->Describe(),
				*Actor->CellKey, State->Global(TEXT("random100"), -1.0)));
			break;
		}
		case 1:
		{
			// The Space key itself: MwActivate over the actor the ray of the pawn would stop at.
			FMwLookTarget Target;
			Target.Actor = Test.Actor;
			FString Message;
			const bool bDone = MwActivate(World, Target, Message);
			if (!bDone || !Ui->IsDialogueOpen())
			{
				TalkFail(Test, Name, TEXT("the conversation did not open"));
				return TalkFinish(Test);
			}
			const TSharedPtr<FMwUiDialogueWindow> Open = Ui->DialogueWindow();
			if (!Open.IsValid())
			{
				TalkFail(Test, Name, TEXT("the window has no controller"));
				return TalkFinish(Test);
			}
			Test.Controller = Open->ControllerRef();
			const FMwDialogueView& View = Open->ControllerRef()->View();
			if (View.History.IsEmpty())
			{
				TalkFail(Test, Name, TEXT("the window opened with an empty history"));
				return TalkFinish(Test);
			}
			const FString Got = TalkEntryText(View.History[0]);
			const UMwGameInstance* Game = World->GetGameInstance<UMwGameInstance>();
			const MwDialogue::FInfo* GreetingInfo = nullptr;
			if (State != nullptr && Game != nullptr && Game->Content.IsValid())
			{
				FString StoreError;
				const MwDialogue::FStore* Store = State->DialogueStore(*Game->Content, StoreError);
				if (Store != nullptr)
				{
					for (const MwDialogue::FInfo* Info : Store->InfosOf(TEXT("Greeting 5")))
					{
						if (Info != nullptr && Info->Id == TalkGreetingId)
						{
							GreetingInfo = Info;
							break;
						}
					}
				}
			}
			if (GreetingInfo == nullptr)
			{
				TalkFail(Test, Name, FString::Printf(TEXT("the greeting INFO %s is not in the store"), TalkGreetingId));
				return TalkFinish(Test);
			}
			if (Got != GreetingInfo->Text)
			{
				TalkFail(Test, Name, FString::Printf(TEXT("the greeting is '%s', not the reference's '%s'"),
					*Got, *GreetingInfo->Text));
				return TalkFinish(Test);
			}
			Test.LastEntries = View.History.Num();
			TalkPass(Name, FString::Printf(TEXT("%s: '%s'"), *Target.Describe(), *Got));
			break;
		}
		case 2:
		{
			if (!Controller.IsValid())
			{
				TalkFail(Test, Name, TEXT("the conversation is gone"));
				return TalkFinish(Test);
			}
			const FMwDialogueView& View = Controller->View();
			bool bInList = false;
			for (const FString& Topic : View.Topics)
			{
				if (Topic.Equals(TalkTopic, ESearchCase::IgnoreCase))
				{
					bInList = true;
					break;
				}
			}
			const bool bLink = !View.History.IsEmpty() && TalkHasLink(View.History[0], TalkTopic);
			if (!bInList || !bLink)
			{
				TalkFail(Test, Name, FString::Printf(TEXT("'%s' is %s in the list (%s) and %s a link of the greeting"),
					TalkTopic, bInList ? TEXT("there") : TEXT("not there"), *TalkTopicLine(View),
					bLink ? TEXT("is") : TEXT("is not")));
				return TalkFinish(Test);
			}
			TalkPass(Name, FString::Printf(TEXT("'%s' is a link and a topic of %d"), TalkTopic, View.Topics.Num()));
			break;
		}
		case 3:
		{
			// The click on the topic: the window's own handler calls the controller with the id of the row.
			Controller->AskTopic(TalkTopic);
			TalkPass(Name, FString::Printf(TEXT("asked '%s'"), TalkTopic));
			break;
		}
		case 4:
		{
			const FMwDialogueView& View = Controller->View();
			bool bAnswer = false;
			FString Answer;
			for (int32 I = Test.LastEntries; I < View.History.Num(); ++I)
			{
				if (View.History[I].Kind == FMwDialogueEntry::EKind::Answer)
				{
					bAnswer = true;
					Answer = TalkEntryText(View.History[I]);
					break;
				}
			}
			const int32 Buttons = Window.IsValid() ? Window->ChoiceCount() : -1;
			if (!bAnswer || View.Choices.IsEmpty() || Buttons != View.Choices.Num())
			{
				TalkFail(Test, Name, FString::Printf(TEXT("'%s' gave %s and %d buttons of %d the view offers"),
					TalkTopic, bAnswer ? TEXT("an answer") : TEXT("no answer"), Buttons, View.Choices.Num()));
				return TalkFinish(Test);
			}
			Test.LastEntries = View.History.Num();
			TalkPass(Name, FString::Printf(TEXT("%d buttons, the answer '%s'"), Buttons, *Answer));
			// The click of a button of the window.
			Controller->Choose(TalkChoice);
			break;
		}
		case 5:
		{
			const FMwDialogueView& View = Controller->View();
			const int32 Buttons = Window.IsValid() ? Window->ChoiceCount() : -1;
			if (View.History.Num() <= Test.LastEntries || Buttons != 0)
			{
				TalkFail(Test, Name, FString::Printf(TEXT("choice %d left %d entries and %d buttons"), TalkChoice,
					View.History.Num() - Test.LastEntries, Buttons));
				return TalkFinish(Test);
			}
			TalkPass(Name, FString::Printf(TEXT("choice %d said '%s'"), TalkChoice,
				*TalkEntryText(View.History.Last())));
			Controller->Goodbye();
			break;
		}
		default:
		{
			if (Ui->IsDialogueOpen())
			{
				TalkFail(Test, Name, TEXT("the window is still open after Goodbye"));
				return TalkFinish(Test);
			}
			TalkPass(Name, TEXT("the window closed"));
			break;
		}
		}

		++Test.Step;
		Test.Frames = TalkStepFrames;
		if (Test.Step > 6)
		{
			return TalkFinish(Test);
		}
		Test.Settle = TalkSettleFrames;
		return true;
	}
}

static FAutoConsoleCommandWithWorldAndArgs GMwTalkTest(
	TEXT("mw.talk_test"),
	TEXT("Plays the conversation with Fargoth of roadmap stage 4 in the running game - Space opens it, the greeting "
		"is the reference's, ring is a topic and a link, its answer offers the Choice buttons, a choice answers and "
		"Goodbye closes the window - and logs PASS or FAIL per step and at the end; 'quit' exits afterwards "
		"(code 1 on a failure)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
{
	FTalkTest Test;
	Test.bQuit = Args.Contains(TEXT("quit"));
	/* The roll of the global random100 is fixed for the run: the answer of a dialogue that tests it with
	   Function_Global has to be the same in every run of the test (mw.random100, World/MwWorldState.cpp). */
	if (IConsoleVariable* Cvar = IConsoleManager::Get().FindConsoleVariable(TEXT("mw.random100")))
	{
		Cvar->Set(0);
		UE_LOG(LogMw, Display, TEXT("talk_test: random100 is fixed to 0"));
	}
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Test](float) mutable -> bool
	{
		return TalkStep(Test);
	}));
}));

namespace
{
	/* The conversation of stage 4 again, but with the input of the player (runtime step 23 portion 5). The owner's
	   play run found that a dialogue window opened with Space answers to nothing: neither a click on "Goodbye" nor
	   Esc. mw.talk_test and the UI automation tests call MwActivate, AskTopic, Choose and Goodbye directly, so no
	   check of the project ever sent an event through Slate. This command sends the events themselves:

	   space   FSlateApplication::ProcessKeyDownEvent and ProcessKeyUpEvent with SpaceBar: the path a real key takes
	           from the OS window to the focused widget (the game viewport), to UGameViewportClient, to the input
	           component of the pawn and its Enhanced Input mapping, and only then to AMwWalkPawn::Activate;
	   click   ProcessMouseMoveEvent, ProcessMouseButtonDownEvent and ProcessMouseButtonUpEvent at the centre of the
	           button's cached geometry, which is where the pointer of the player lands;
	   esc     the same key events with Escape, which UI/MwUiWindow.h turns into the closing of the top window.

	   Two people, both of the cell the game starts in: "chargen boat guard 1", whose greeting leaves only
	   "Goodbye" (the goodbye-only state, the one the owner was stuck in), and fargoth, whose greeting offers
	   topics; the second window is closed with Esc. PASS is the window closed both times; the run log must also
	   carry "dialogue: goodbye to" twice. A failing step logs the state of the input stack, because the bug is in
	   that stack and not in the window. */

	/* Runtime step 25 portion 4, round 0: the boat guard runs CharGenBoatNPC, which reads OnActivate every frame
	   (`if ( OnActivate == 1 ) return endif`), so decision 3 and RefData::activate (mwworld_refdata.cpp:266-277)
	   say the Space key must NOT open his conversation: the reference switched to script activation, and the action
	   of the class belongs to the script's own `Activate`, which this script never says. The step reads the flag of
	   the frame reference too, because a window that stays shut is also what a key that never arrived looks like. */
	const TCHAR* TalkInputBoatGuardId = TEXT("chargen boat guard 1");
	/* Round 1: a person whose script does not read OnActivate. The chargen dock guard of step 23 is out - his
	   CharGenRaceNPC reads it too. `erene llenim` of the start cell has no script at all, answers "Greeting 1" and
	   knows no topic under CharGenState -1 (tools/tes3tool/dialogue.py: greeting_rows, topics_said_by), so her
	   conversation leaves only Goodbye - the state the owner was in. */
	const TCHAR* TalkInputGuardId = TEXT("erene llenim");
	constexpr int32 TalkInputStepFrames = 600;
	constexpr int32 TalkInputSettleFrames = 4;

	struct FTalkInputTest
	{
		bool bQuit = false;
		// 0 world, 1 face the guard, 2 space down, 3 space up, 4 find the Goodbye button, 5 click down,
		// 6 click up, 7 face fargoth, 8 space down, 9 space up, 10 esc down, 11 esc up.
		int32 Step = 0;
		int32 Frames = TalkInputStepFrames;
		int32 Settle = 0;
		FString Failed;
		TWeakObjectPtr<UMwActorColliderComponent> Actor;
		// The person of round 0, whose script reads OnActivate.
		TWeakObjectPtr<UMwActorColliderComponent> BoatGuard;
		// The point of the click, in the absolute units of the Slate window, taken from the button's geometry.
		FVector2D ClickPoint = FVector2D::ZeroVector;
		// True while the Space key of a round is held down: the release must go back the same way it came.
		bool bSpaceHeld = false;
	};

	const TCHAR* TalkInputStepName(int32 Step)
	{
		switch (Step)
		{
		case 0: return TEXT("world");
		case 1: return TEXT("face boat guard");
		case 2: return TEXT("space down");
		case 3: return TEXT("space up");
		case 4: return TEXT("face guard");
		case 5: return TEXT("space down 2");
		case 6: return TEXT("space up 2");
		case 7: return TEXT("goodbye button");
		case 8: return TEXT("click down");
		case 9: return TEXT("click up");
		case 10: return TEXT("face fargoth");
		case 11: return TEXT("space down 3");
		case 12: return TEXT("space up 3");
		case 13: return TEXT("esc down");
		default: return TEXT("esc up");
		}
	}

	/* What the input stack says at this moment, for the line of a failure: the capture mode of the viewport (the
	   mode of the input sets it: NoCapture when a window holds the input), whether the controller shows its own
	   cursor, the widget Slate has the keyboard on, whether any widget holds the pointer (a captor takes every
	   click of the screen before the hit test does), and the visibility of the window. */
	FString TalkInputInputState(UWorld* World, const TSharedPtr<SMwWindow>& Window)
	{
		FString Out;
		if (UGameViewportClient* VC = World ? World->GetGameViewport() : nullptr)
		{
			Out += FString::Printf(TEXT("capture=%s"), *StaticEnum<EMouseCaptureMode>()->GetNameStringByValue(
				static_cast<int64>(VC->GetMouseCaptureMode())));
		}
		if (const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr)
		{
			Out += FString::Printf(TEXT(" cursor=%d"), PC->bShowMouseCursor ? 1 : 0);
		}
		if (FSlateApplication::IsInitialized())
		{
			const TSharedPtr<SWidget> Focus = FSlateApplication::Get().GetKeyboardFocusedWidget();
			Out += FString::Printf(TEXT(" focus=%s any_captor=%d"),
				Focus.IsValid() ? *Focus->GetType().ToString() : TEXT("none"),
				FSlateApplication::Get().HasAnyMouseCaptor() ? 1 : 0);
		}
		if (Window.IsValid())
		{
			Out += FString::Printf(TEXT(" window_visible=%d"), Window->GetVisibility() == EVisibility::Visible ? 1 : 0);
		}
		return Out;
	}

	void TalkInputPass(const TCHAR* Step, const FString& Detail)
	{
		UE_LOG(LogMw, Display, TEXT("talk_input_test %s: PASS %s"), Step, *Detail);
	}

	void TalkInputFail(FTalkInputTest& Test, const TCHAR* Step, const FString& Detail, UWorld* World,
		const TSharedPtr<SMwWindow>& Window)
	{
		UE_LOG(LogMw, Error, TEXT("talk_input_test %s: FAIL %s | %s"), Step, *Detail,
			*TalkInputInputState(World, Window));
		if (Test.Failed.IsEmpty())
		{
			Test.Failed = Step;
		}
	}

	bool TalkInputFinish(FTalkInputTest& Test)
	{
		if (Test.Failed.IsEmpty())
		{
			UE_LOG(LogMw, Display, TEXT("talk_input_test: PASS"));
		}
		else
		{
			UE_LOG(LogMw, Error, TEXT("talk_input_test: FAIL %s"), *Test.Failed);
		}
		if (Test.bQuit)
		{
			const bool bFailed = !Test.Failed.IsEmpty();
			FPlatformMisc::RequestExitWithStatus(bFailed, bFailed ? 1 : 0);
		}
		return false;
	}

	// A key of the player: the same two events the OS window sends for one press of that key.
	bool TalkInputKey(const FKey& Key, bool bDown)
	{
		if (!FSlateApplication::IsInitialized())
		{
			return false;
		}
		const FKeyEvent Event(Key, FModifierKeysState(), 0u, false, 0u, 0u);
		return bDown ? FSlateApplication::Get().ProcessKeyDownEvent(Event)
			: FSlateApplication::Get().ProcessKeyUpEvent(Event);
	}

	// The pointer of the player at that point: a move, then the press or the release of the left button. The press
	// and the release go in different frames, as the fingers of a player put them.
	bool TalkInputPointer(UWorld* World, const TSharedPtr<SWidget>& Widget, const FVector2D& Point, bool bDown)
	{
		if (!FSlateApplication::IsInitialized())
		{
			return false;
		}
		FSlateApplication& App = FSlateApplication::Get();
		const TSet<FKey> NoKeys;
		App.ProcessMouseMoveEvent(FPointerEvent(0u, Point, Point, NoKeys, FKey(), 0.0f, FModifierKeysState()));
		if (!bDown)
		{
			return App.ProcessMouseButtonUpEvent(
				FPointerEvent(0u, Point, Point, NoKeys, EKeys::LeftMouseButton, 0.0f, FModifierKeysState()));
		}
		TSet<FKey> Held;
		Held.Add(EKeys::LeftMouseButton);
		// The platform window the click belongs to, the way the message handler of Windows names it.
		TSharedPtr<FGenericWindow> Native;
		if (Widget.IsValid())
		{
			if (const TSharedPtr<SWindow> SlateWindow = App.FindWidgetWindow(Widget.ToSharedRef()))
			{
				Native = SlateWindow->GetNativeWindow();
			}
		}
		return App.ProcessMouseButtonDownEvent(Native,
			FPointerEvent(0u, Point, Point, Held, EKeys::LeftMouseButton, 0.0f, FModifierKeysState()));
	}

	/* The player walks up to a person and looks at it: the pawn stands on the ground one of the offsets, the
	   camera turns to the middle of its box, and the look ray of the pawn is asked whether it really stopped at
	   that collider - the same ray AMwWalkPawn::Tick runs every frame before Space does anything. A candidate is
	   only taken when the real capsule of the pawn fits there: the ground trace must hit a walkable floor that
	   is not the target itself, and the collision capsule must not overlap any blocking shape (the pawn profile,
	   only the pawn ignored, a 2 cm skin above the floor so the capsule does not rest inside the ground).
	   Without that check the pawn teleports into a wall, AMwWalkPawn::MwLookedAt stays empty on every genuine
	   movement tick and Space never reaches the conversation.
	   The optional bExpandedProbe is for targets whose cell holds many meshes around a large collider (the
	   heart of Akulakhan): the candidate ring becomes 16 angles at physical radii 110..1950 cm plus a few in
	   between (the generated components are divided by DistanceScale first so the later multiply yields the
	   actual physical radii), the floor probe walks down from the target centre Z+1400 to Z-2000 in up to
	   10 layers instead of one trace, and a candidate only counts when a real straight 180 cm visibility
	   trace from the camera stops at the target collider - the same reach AMwWalkPawn::StrikeInput uses -
	   not merely the 300 cm Activatable trace. A 2300 cm visibility trace toward the exact hull runs for
	   every capsule-fitting candidate purely for diagnostics: the nearest visible stance and its distance
	   are logged on failure, and a stance beyond 180 cm is never reported as a pass. */
	bool TalkInputFace(UWorld* World, const UMwActorColliderComponent* Actor, double DistanceScale = 1.0,
		bool bExpandedProbe = false)
	{
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		AMwWalkPawn* Pawn = PC ? Cast<AMwWalkPawn>(PC->GetPawn()) : nullptr;
		if (PC == nullptr || Pawn == nullptr || Actor == nullptr)
		{
			return false;
		}
		const FVector To = Actor->Bounds.Origin;
		TArray<FVector> Offsets = {
			FVector(0.0, -150.0, 0.0), FVector(150.0, 0.0, 0.0), FVector(0.0, 150.0, 0.0),
			FVector(-150.0, 0.0, 0.0), FVector(106.0, -106.0, 0.0), FVector(-106.0, -106.0, 0.0),
			FVector(106.0, 106.0, 0.0), FVector(-106.0, 106.0, 0.0),
			// A second, closer ring and a wider one: the first ring can sit inside a wall or a prop of the cell.
			FVector(0.0, -115.0, 0.0), FVector(115.0, 0.0, 0.0), FVector(0.0, 115.0, 0.0),
			FVector(-115.0, 0.0, 0.0), FVector(81.0, -81.0, 0.0), FVector(-81.0, -81.0, 0.0),
			FVector(81.0, 81.0, 0.0), FVector(-81.0, 81.0, 0.0),
			FVector(0.0, -190.0, 0.0), FVector(190.0, 0.0, 0.0), FVector(0.0, 190.0, 0.0),
			FVector(-190.0, 0.0, 0.0), FVector(134.0, -134.0, 0.0), FVector(-134.0, -134.0, 0.0),
			FVector(134.0, 134.0, 0.0), FVector(-134.0, 134.0, 0.0),
		};
		if (bExpandedProbe)
		{
			// The expanded ring: 16 angles at physical radii 110..1950 cm, plus a few in between - the
			// 8 half-step angles at three of the radii. The components are divided by DistanceScale first so
			// the later Off * DistanceScale multiply produces the actual physical radii.
			const float Radii[] = {110.0f, 140.0f, 165.0f, 190.0f, 220.0f, 245.0f, 275.0f, 315.0f,
				375.0f, 450.0f, 560.0f, 700.0f, 900.0f, 1200.0f, 1500.0f, 1950.0f};
			const double InvScale = DistanceScale > 0.0 ? 1.0 / DistanceScale : 1.0;
			for (int32 Angle = 0; Angle < 16; ++Angle)
			{
				const float Rad = FMath::DegreesToRadians(Angle * 22.5f);
				for (const float RadiusCm : Radii)
				{
					Offsets.Add(FVector(FMath::Cos(Rad) * RadiusCm * InvScale,
						FMath::Sin(Rad) * RadiusCm * InvScale, 0.0));
				}
			}
			for (int32 Angle = 0; Angle < 8; ++Angle)
			{
				const float Rad = FMath::DegreesToRadians(11.25f + Angle * 22.5f);
				for (const float RadiusCm : {140.0f, 190.0f, 245.0f})
				{
					Offsets.Add(FVector(FMath::Cos(Rad) * RadiusCm * InvScale,
						FMath::Sin(Rad) * RadiusCm * InvScale, 0.0));
				}
			}
		}
		// The real capsule of the pawn, not the default: MwWalkPawn resizes it from the walk rules.
		UCapsuleComponent* Capsule = Pawn->GetCapsuleComponent();
		UCameraComponent* Camera = Pawn->FindComponentByClass<UCameraComponent>();
		if (Capsule == nullptr || Camera == nullptr)
		{
			return false;
		}
		const float Radius = Capsule->GetScaledCapsuleRadius();
		const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
		const FName CapsuleProfile = Capsule->GetCollisionProfileName();
		const float Skin = 2.0f;
		FString LastReason;
		int32 WalkableFloorCount = 0;
		int32 FitCount = 0;
		int32 ReachFailCount = 0;
		// Diagnostics for the expanded probe: the nearest candidate whose 2300 cm visibility trace toward the
		// exact hull stops at the target, and how far its capsule centre sits from the target.
		bool bNearestVisibleFound = false;
		float NearestVisibleDistance = TNumericLimits<float>::Max();
		FString NearestVisibleCentre;
		for (const FVector& Off : Offsets)
		{
			const FVector Stand = To + Off * DistanceScale;
			FHitResult Ground;
			bool bGroundFound = false;
			// Only the target and the pawn are ever left out of a trace: the cell holds many meshes and
			// ignoring it whole would hide the very floors and walls the probe must judge.
			if (bExpandedProbe)
			{
				// The expanded floor probe: from the candidate XY at the target centre Z+1400 down to
				// Z-2000. When the first blocking hit is not walkable, a new trace starts a few cm below
				// its impact, up to 10 layers deep.
				FCollisionQueryParams FloorParams(SCENE_QUERY_STAT(MwTalkInputFloor), false, Pawn);
				FloorParams.AddIgnoredComponent(Actor);
				FVector ProbeTop(Stand.X, Stand.Y, To.Z + 1400.0);
				const FVector ProbeBottom(Stand.X, Stand.Y, To.Z - 2000.0);
				for (int32 Layer = 0; Layer < 10; ++Layer)
				{
					FHitResult Hit;
					if (!World->LineTraceSingleByChannel(Hit, ProbeTop, ProbeBottom, ECC_Visibility, FloorParams))
					{
						break;
					}
					if (Hit.GetComponent() == Actor)
					{
						LastReason = FString::Printf(TEXT("offset %s: the floor probe hit the target itself"),
							*Off.ToString());
						break;
					}
					Ground = Hit;
					bGroundFound = true;
					if (Pawn->GetCharacterMovement() != nullptr
						&& Pawn->GetCharacterMovement()->IsWalkable(Hit))
					{
						break;
					}
					ProbeTop = Hit.Location - FVector(0.0, 0.0, 5.0);
					if (ProbeTop.Z < ProbeBottom.Z)
					{
						break;
					}
				}
			}
			else
			{
				FCollisionQueryParams Params(SCENE_QUERY_STAT(MwTalkInput), false, Pawn);
				Params.AddIgnoredComponent(Actor);
				if (!World->LineTraceSingleByChannel(Ground, Stand + FVector(0.0, 0.0, 200.0), Stand - FVector(0.0, 0.0, 400.0),
					ECC_Visibility, Params))
				{
					LastReason = FString::Printf(TEXT("offset %s: no ground under the spot"), *Off.ToString());
					continue;
				}
				if (Ground.GetComponent() == Actor)
				{
					LastReason = FString::Printf(TEXT("offset %s: the ground trace hit the target itself"), *Off.ToString());
					continue;
				}
				bGroundFound = true;
			}
			if (!bGroundFound)
			{
				LastReason = FString::Printf(TEXT("offset %s: no ground under the spot"), *Off.ToString());
				continue;
			}
			// The floor must be walkable for the real movement component, or at least not a wall.
			if (Pawn->GetCharacterMovement() != nullptr
				&& !Pawn->GetCharacterMovement()->IsWalkable(Ground))
			{
				LastReason = FString::Printf(TEXT("offset %s: the floor is not walkable"), *Off.ToString());
				continue;
			}
			if (Ground.Normal.Z < 0.6)
			{
				LastReason = FString::Printf(TEXT("offset %s: the floor normal is too steep"), *Off.ToString());
				continue;
			}
			++WalkableFloorCount;
			const FVector Centre = Ground.Location + FVector(0.0, 0.0, HalfHeight + Skin);
			// The capsule must fit: no blocking shape of the pawn profile may overlap it, only the pawn ignored.
			FCollisionQueryParams OverlapParams(SCENE_QUERY_STAT(MwTalkInputFit), false, Pawn);
			if (World->OverlapBlockingTestByProfile(Centre, FQuat::Identity, CapsuleProfile,
				FCollisionShape::MakeCapsule(Radius, HalfHeight), OverlapParams))
			{
				LastReason = FString::Printf(TEXT("offset %s: the capsule at %s overlaps a blocking shape"),
					*Off.ToString(), *Centre.ToString());
				continue;
			}
			++FitCount;
			if (bExpandedProbe)
			{
				// One 2300 cm visibility trace toward the exact hull for diagnostics only: it tracks the
				// nearest capsule centre whose trace stops at the target, even beyond melee reach. It never
				// decides the outcome - the 180 cm reach trace below still does.
				const FVector ToHull = (To - Centre).GetSafeNormal();
				if (!ToHull.IsNearlyZero())
				{
					FHitResult HullHit;
					FCollisionQueryParams HullParams(SCENE_QUERY_STAT(MwTalkInputHull), false, Pawn);
					if (World->LineTraceSingleByChannel(HullHit, Centre, Centre + ToHull * 2300.0,
						ECC_Visibility, HullParams) && HullHit.GetComponent() == Actor)
					{
						const float Dist = FVector::Dist(Centre, To);
						if (Dist < NearestVisibleDistance)
						{
							NearestVisibleDistance = Dist;
							NearestVisibleCentre = Centre.ToString();
							bNearestVisibleFound = true;
						}
					}
				}
			}
			Pawn->SetActorLocation(Centre, false, nullptr, ETeleportType::TeleportPhysics);
			const FVector Eye = Camera->GetComponentLocation();
			const FVector Direction = (To - Eye).GetSafeNormal();
			PC->SetControlRotation(Direction.Rotation());
			// The ray starts where the real camera is after the move and the turn, not at a computed eye height.
			const bool bLookOk = MwTraceActivatable(World, Eye, Direction, Pawn).Actor.Get() == Actor;
			bool bReachOk = true;
			if (bExpandedProbe)
			{
				// The 300 cm Activatable trace alone is not enough for the expanded runs: the strike of
				// AMwWalkPawn::StrikeInput reaches only 180 cm along the view, so a real straight
				// visibility trace with that same reach must stop at the target collider itself.
				FHitResult Reach;
				FCollisionQueryParams ReachParams(SCENE_QUERY_STAT(MwTalkInputReach), false, Pawn);
				bReachOk = World->LineTraceSingleByChannel(Reach, Eye, Eye + Direction * 180.0, ECC_Visibility, ReachParams)
					&& Reach.GetComponent() == Actor;
				if (!bReachOk)
				{
					++ReachFailCount;
				}
			}
			if (bLookOk && bReachOk)
			{
				UE_LOG(LogMw, Display, TEXT("talk_input_test: the pawn stands at %s and looks at %s"),
					*Centre.ToString(), *Actor->Describe());
				return true;
			}
			LastReason = bExpandedProbe && !bReachOk
				? FString::Printf(TEXT("offset %s: the 180 cm reach trace from %s did not stop at %s"),
					*Off.ToString(), *Eye.ToString(), *Actor->Describe())
				: FString::Printf(TEXT("offset %s: the look ray from %s did not stop at %s"),
					*Off.ToString(), *Eye.ToString(), *Actor->Describe());
		}
		if (bExpandedProbe)
		{
			UE_LOG(LogMw, Warning, TEXT("talk_input_test: expanded probe found no spot for %s - %d candidate(s) had a walkable floor, %d fit the capsule, %d failed the 180 cm reach; nearest visible stance %s; target at %s, physical bounds origin %s extent %s - %s"),
				*Actor->Describe(), WalkableFloorCount, FitCount, ReachFailCount,
				bNearestVisibleFound
					? *FString::Printf(TEXT("at %s, %.1f cm from the target centre (beyond the 180 cm melee reach, not a pass)"),
						*NearestVisibleCentre, NearestVisibleDistance)
					: TEXT("none: no capsule-fitting candidate's 2300 cm trace stopped at the target"),
				*To.ToString(), *Actor->Bounds.Origin.ToString(), *Actor->Bounds.BoxExtent.ToString(), *LastReason);
		}
		UE_LOG(LogMw, Warning, TEXT("talk_input_test: no standing spot fits %s - %s"),
			*Actor->Describe(), *LastReason);
		return false;
	}

	/* mw.combat_input_test: the left mouse button of the player strikes what the look ray stops at, through the
	   real input path (APlayerController::InputKey with the exact event the OS window sends), never through
	   ApplyActorCombatDamage directly. The pawn stands in front of the target with TalkInputFace, the health of
	   the reference is read with ActorCombatStats before and after the strike, and the test passes when the
	   current health went down. */
	void CombatInputFinish(const FString& Id, bool bQuit, bool bPass, const TCHAR* Reason)
	{
		if (bPass)
		{
			UE_LOG(LogMw, Display, TEXT("combat_input_test: PASS %s struck"), *Id);
		}
		else
		{
			UE_LOG(LogMw, Error, TEXT("combat_input_test: FAIL %s - %s"), *Id, Reason);
		}
		if (bQuit)
		{
			FPlatformMisc::RequestExitWithStatus(false, bPass ? 0 : 1);
		}
	}

	void CombatInputStart(const FString& Id, bool bQuit, int32 Args0)
	{
		MwWhenWorldReady([Id, bQuit](UWorld* World)
		{
			auto Fail = [Id, bQuit](const TCHAR* Reason) { CombatInputFinish(Id, bQuit, false, Reason); };
			if (!FParse::Param(FCommandLine::Get(), TEXT("MWCombatPilot")))
			{
				Fail(TEXT("run with -MWCombatPilot: without the flag the left mouse button is not mapped"));
				return;
			}
			UMwWorldSubsystem* Loader = World ? World->GetSubsystem<UMwWorldSubsystem>() : nullptr;
			UMwWorldState* State = UMwWorldState::Get(World);
			UMwGameInstance* Instance = World ? World->GetGameInstance<UMwGameInstance>() : nullptr;
			FMwLookTarget Target;
			if (!Loader || !State || !Instance || !Instance->Content.IsValid() || !Loader->LookTargetOfBase(Id, Target))
			{
				Fail(TEXT("no world state, content or look target for the id"));
				return;
			}
			UMwActorColliderComponent* Actor = Target.Actor.Get();
			if (Actor == nullptr || !TalkInputFace(World, Actor, 0.8))
			{
				Fail(TEXT("the pawn could not stand in front of the target"));
				return;
			}
			FMwActorStats Stats;
			if (!State->ActorCombatStats(*Instance->Content, Actor->CellKey, Actor->RefNum, Actor->BaseId, Stats)
				|| Stats.Health.Current <= 0.f)
			{
				Fail(TEXT("no combat stats or the target starts dead"));
				return;
			}
			const float Health0 = Stats.Health.Current;
			TWeakObjectPtr<UWorld> WeakWorld(World);
			TWeakObjectPtr<UMwActorColliderComponent> WeakActor(Actor);
			int32 Tick = 0;
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
				[Id, bQuit, Health0, WeakWorld, WeakActor, Tick](float) mutable -> bool
			{
				UWorld* W = WeakWorld.Get();
				UMwActorColliderComponent* Actor = WeakActor.Get();
				if (++Tick == 5)
				{
					APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
					AMwWalkPawn* Pawn = PC ? Cast<AMwWalkPawn>(PC->GetPawn()) : nullptr;
					if (PC == nullptr || Pawn == nullptr || Actor == nullptr
						|| Pawn->MwLookedAt().Actor.Get() != Actor)
					{
						CombatInputFinish(Id, bQuit, false, TEXT("the look ray no longer stops at the target"));
						return false;
					}
					PC->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, EKeys::LeftMouseButton,
						IE_Pressed, 1.0f, false, FPlatformTime::Cycles64()));
					return true;
				}
				if (Tick == 8)
				{
					if (APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr)
					{
						PC->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, EKeys::LeftMouseButton,
							IE_Released, 0.0f, false, FPlatformTime::Cycles64()));
					}
					return true;
				}
				if (Tick < 11)
				{
					return true;
				}
				UMwWorldState* State = UMwWorldState::Get(W);
				UMwGameInstance* Instance = W ? W->GetGameInstance<UMwGameInstance>() : nullptr;
				FMwActorStats Stats;
				if (State == nullptr || Instance == nullptr || !Instance->Content.IsValid() || Actor == nullptr
					|| !State->ActorCombatStats(*Instance->Content, Actor->CellKey, Actor->RefNum, Actor->BaseId,
						Stats))
				{
					CombatInputFinish(Id, bQuit, false, TEXT("the combat stats are gone after the strike"));
					return false;
				}
				CombatInputFinish(Id, bQuit, Stats.Health.Current < Health0,
					*FString::Printf(TEXT("health %.1f -> %.1f"), Health0, Stats.Health.Current));
				return false;
			}));
		}, TEXT("mw.combat_input_test"), 1800, Args0);
	}

	/* mw.strike: presses the left mouse button of the player for one game frame and releases it again, so the
	   strike happens exactly from the current aim and the native cooldown; no target is chosen and no state is
	   touched. Needs -MWCombatPilot, without the flag the left mouse button is not mapped. */
	void StrikeStart(int32 Args0)
	{
		MwWhenWorldReady([](UWorld* World)
		{
			if (!FParse::Param(FCommandLine::Get(), TEXT("MWCombatPilot")))
			{
				UE_LOG(LogMw, Error, TEXT("strike: run with -MWCombatPilot: without the flag the left mouse button is not mapped"));
				return;
			}
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			if (PC == nullptr)
			{
				UE_LOG(LogMw, Error, TEXT("strike: no player controller"));
				return;
			}
			TWeakObjectPtr<APlayerController> WeakPC(PC);
			int32 Tick = 0;
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
				[WeakPC, Tick](float) mutable -> bool
			{
				APlayerController* PC = WeakPC.Get();
				if (PC == nullptr)
				{
					return false;
				}
				if (++Tick == 1)
				{
					PC->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, EKeys::LeftMouseButton,
						IE_Pressed, 1.0f, false, FPlatformTime::Cycles64()));
					return true;
				}
				PC->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, EKeys::LeftMouseButton,
					IE_Released, 0.0f, false, FPlatformTime::Cycles64()));
				UE_LOG(LogMw, Display, TEXT("strike: pressed the left mouse button for one frame"));
				return false;
			}));
		}, TEXT("mw.strike"), 1800, Args0);
	}

	UMwActorColliderComponent* TalkInputFindActor(UWorld* World, const TCHAR* Id)
	{
		for (TObjectIterator<UMwActorColliderComponent> It; It; ++It)
		{
			if (It->GetWorld() == World && It->BaseId.Equals(Id, ESearchCase::IgnoreCase))
			{
				return *It;
			}
		}
		return nullptr;
	}

	/* The point of the click in the coordinates Slate hit-tests a click with. The geometry of a widget is absolute
	   in the window it is painted in; LocateWidgetInWindow asks the hit test grid of the paint with the position of
	   the screen and first checks that the point lies in the rect of the window. A window at 0,0 makes the two the
	   same number, a window that the owner moved does not - so the two are joined here. */
	FVector2D TalkInputScreenPoint(const TSharedPtr<SWidget>& Widget, const FVector2D& Absolute)
	{
		if (!FSlateApplication::IsInitialized() || !Widget.IsValid())
		{
			return Absolute;
		}
		const TSharedPtr<SWindow> SlateWindow = FSlateApplication::Get().FindWidgetWindow(Widget.ToSharedRef());
		if (!SlateWindow.IsValid())
		{
			return Absolute;
		}
		const FVector2D WindowScreen = SlateWindow->GetPositionInScreen();
		const FVector2D WindowAbsolute = SlateWindow->GetTickSpaceGeometry().GetAbsolutePosition();
		UE_LOG(LogMw, Display, TEXT("talk_input_test: slate window at screen %.0f,%.0f size %.0f,%.0f geometry %.0f,%.0f"),
			WindowScreen.X, WindowScreen.Y, SlateWindow->GetSizeInScreen().X, SlateWindow->GetSizeInScreen().Y,
			WindowAbsolute.X, WindowAbsolute.Y);
		return WindowScreen + (Absolute - WindowAbsolute);
	}

	/* What Slate itself finds under that point: the hit test grid of the last paint, the same one a real click is
	   routed with. The line of a failure names the widgets from the window down to the leaf, which says whether the
	   button is in the grid at all and what stands above it. */
	FString TalkInputHitPath(const FVector2D& Point)
	{
		if (!FSlateApplication::IsInitialized())
		{
			return FString(TEXT("no slate"));
		}
		FSlateApplication& App = FSlateApplication::Get();
		const FWidgetPath Path = App.LocateWindowUnderMouse(Point, App.GetInteractiveTopLevelWindows(), false, 0);
		if (!Path.IsValid())
		{
			return FString(TEXT("nothing under the point"));
		}
		FString Out;
		for (int32 I = Path.Widgets.Num() - 1; I >= 0; --I)
		{
			const FArrangedWidget& W = Path.Widgets[I];
			Out += FString::Printf(TEXT("%s@%.0f,%.0f %.0fx%.0f visible=%d "), *W.Widget->GetType().ToString(),
				W.Geometry.GetAbsolutePosition().X, W.Geometry.GetAbsolutePosition().Y, W.Geometry.Size.X,
				W.Geometry.Size.Y, W.Widget->GetVisibility() == EVisibility::Visible ? 1 : 0);
		}
		return Out;
	}

	bool TalkInputStep(FTalkInputTest& Test)
	{
		UWorld* World = GameWorld();
		const AMwGameMode* Mode = World ? Cast<AMwGameMode>(World->GetAuthGameMode()) : nullptr;
		UMwWorldSubsystem* Loader = World ? World->GetSubsystem<UMwWorldSubsystem>() : nullptr;
		if (!World || !Mode || !Mode->IsSceneReady() || !Loader || !Loader->IsIdle())
		{
			if (--Test.Frames > 0)
			{
				return true;
			}
			TalkInputFail(Test, TEXT("world"), TEXT("the scene and the loader did not come ready"), World, nullptr);
			return TalkInputFinish(Test);
		}
		if (Test.Settle > 0)
		{
			--Test.Settle;
			return true;
		}
		UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
		const TSharedPtr<FMwUiDialogueWindow> Window = Ui != nullptr ? Ui->DialogueWindow() : nullptr;
		const TSharedPtr<SMwWindow> Frame = Window.IsValid() ? Window->Widget() : nullptr;
		const TCHAR* Name = TalkInputStepName(Test.Step);

		switch (Test.Step)
		{
		case 0:
		{
			/* Runtime step 26 portion 1: the game starts as after the character creation, and that chain disables the
			   boat and its guard (CharGenClassNPC lines 36-37). What this check is about - the gate of RefData::activate
			   and the keys of a conversation - needs a person to stand there, so the test puts the guard back the way
			   the `Enable` of a script does: the flag of the world state and the components of the built cells. */
			if (UMwWorldState* BoatState = UMwWorldState::Get(World))
			{
				BoatState->SetDisabled(TalkInputBoatGuardId, false);
			}
			if (UMwWorldSubsystem* BoatLoader = World->GetSubsystem<UMwWorldSubsystem>())
			{
				BoatLoader->ApplyDisabled(TalkInputBoatGuardId, false);
			}
			Test.BoatGuard = TalkInputFindActor(World, TalkInputBoatGuardId);
			Test.Actor = TalkInputFindActor(World, TalkInputGuardId);
			if (Test.BoatGuard.Get() == nullptr || Test.Actor.Get() == nullptr || Ui == nullptr)
			{
				TalkInputFail(Test, Name, FString::Printf(TEXT("no built actor of %s or %s in %s"),
					TalkInputBoatGuardId, TalkInputGuardId, *CurrentCellText(World)), World, nullptr);
				return TalkInputFinish(Test);
			}
			TalkInputPass(Name, FString::Printf(TEXT("%s and %s of %s built"), *Test.BoatGuard->Describe(),
				*Test.Actor->Describe(), *CurrentCellText(World)));
			break;
		}
		case 1:
		{
			if (!TalkInputFace(World, Test.BoatGuard.Get()))
			{
				TalkInputFail(Test, Name, TEXT("the look ray of the pawn does not reach the boat guard"), World, nullptr);
				return TalkInputFinish(Test);
			}
			Test.Settle = TalkInputSettleFrames;
			TalkInputPass(Name, TEXT("the pawn looks at the boat guard"));
			break;
		}
		case 2:
		{
			const bool bSent = TalkInputKey(EKeys::SpaceBar, true);
			Test.bSpaceHeld = true;
			TalkInputPass(Name, FString::Printf(TEXT("SpaceBar down sent through Slate, handled=%d"), bSent ? 1 : 0));
			break;
		}
		case 3:
		{
			/* Round 0, the gate: his script reads OnActivate, so RefData::activate answers false and the action of
			   the class - the conversation - does not happen (mwworld_refdata.cpp:266-277, mwworld_worldimp.cpp
			   :3831-3841). The log line of Game/MwActivate.cpp says the same thing to a reader of the log. */
			const bool bSent = TalkInputKey(EKeys::SpaceBar, false);
			Test.bSpaceHeld = false;
			if (Ui->IsDialogueOpen())
			{
				TalkInputFail(Test, Name, FString::Printf(TEXT("SpaceBar up sent (handled=%d) and the window of the "
					"boat guard is open: the gate of RefData::activate did not hold it back"), bSent ? 1 : 0),
					World, Frame);
				return TalkInputFinish(Test);
			}
			{
				UMwWorldState* State = UMwWorldState::Get(World);
				FMwScriptWorld* Frame2 = State != nullptr ? State->GetScriptFrameWorld() : nullptr;
				MwScriptFrame::FFrameRef* Ref = Frame2 != nullptr
					? Frame2->FindFrameRef(TalkInputBoatGuardId) : nullptr;
				if (Ref == nullptr || !Ref->bActivateSuppressed)
				{
					TalkInputFail(Test, Name, TEXT("the frame reference of the boat guard does not carry the "
						"suppression his script's read of OnActivate leaves"), World, Frame);
					return TalkInputFinish(Test);
				}
				TalkInputPass(Name, TEXT("the Space key opened nothing: his script read OnActivate, so the "
					"reference suppresses the default action (see the log line \"activate: chargen boat guard 1: "
					"OnActivate in its script\")"));
			}
			break;
		}
		case 4:
		{
			if (!TalkInputFace(World, Test.Actor.Get()))
			{
				TalkInputFail(Test, Name, TEXT("the look ray of the pawn does not reach the guard"), World, nullptr);
				return TalkInputFinish(Test);
			}
			Test.Settle = TalkInputSettleFrames;
			TalkInputPass(Name, TEXT("the pawn looks at the guard"));
			break;
		}
		case 5:
		{
			const bool bSent = TalkInputKey(EKeys::SpaceBar, true);
			Test.bSpaceHeld = true;
			TalkInputPass(Name, FString::Printf(TEXT("SpaceBar down sent through Slate, handled=%d"), bSent ? 1 : 0));
			break;
		}
		case 6:
		{
			const bool bSent = TalkInputKey(EKeys::SpaceBar, false);
			Test.bSpaceHeld = false;
			if (!Ui->IsDialogueOpen())
			{
				TalkInputFail(Test, Name, FString::Printf(TEXT("SpaceBar up sent (handled=%d) and the window is still "
					"closed: the key never reached the pawn"), bSent ? 1 : 0), World, Frame);
				return TalkInputFinish(Test);
			}
			{
				/* Round 1: her script does not read OnActivate, so the action of the class runs and the talk opens.
				   At the old start the player knew no topic, so her greeting was the whole of the talk. The start of
				   runtime step 26 leaves the topics of the character creation known, so the filter of OpenMW answers her
				   topics too; the round checks that the talk opened with a greeting, not that the list is empty. */
				const FMwDialogueView& View = Window->ControllerRef()->View();
				if (View.History.Num() == 0)
				{
					TalkInputFail(Test, Name, FString::Printf(TEXT("the talk of %s shows no greeting at all"),
						TalkInputGuardId), World, Frame);
					return TalkInputFinish(Test);
				}
				TalkInputPass(Name, FString::Printf(TEXT("the Space key opened the window: %d entries, %d topics the "
					"player knows, %d choice buttons"), View.History.Num(), View.Topics.Num(), Window->ChoiceCount()));
			}
			break;
		}
		case 7:
		{
			/* The button the player clicks: the "Goodbye" the window writes under the history when the talk left
			   only that answer (the state the owner was in), and the Bye button of the frame otherwise. */
			const bool bFromChoice = Window.IsValid() && Window->ChoiceCount() > 0
				&& Window->ChoiceButtonCenter(0, Test.ClickPoint);
			if (!bFromChoice && !(Window.IsValid() && Window->GoodbyeButtonCenter(Test.ClickPoint)))
			{
				TalkInputFail(Test, Name, TEXT("the window has no Goodbye button to click"), World, Frame);
				return TalkInputFinish(Test);
			}
			TalkInputPass(Name, FString::Printf(TEXT("clicking the %s Goodbye button at %.0f,%.0f (window %.0f,%.0f)"),
				bFromChoice ? TEXT("history") : TEXT("frame"), Test.ClickPoint.X, Test.ClickPoint.Y,
				Frame.IsValid() ? Frame->GetTickSpaceGeometry().GetAbsolutePosition().X : -1.0f,
				Frame.IsValid() ? Frame->GetTickSpaceGeometry().GetAbsolutePosition().Y : -1.0f));
			if (Frame.IsValid())
			{
				Test.ClickPoint = TalkInputScreenPoint(Frame, Test.ClickPoint);
			}
			UE_LOG(LogMw, Display, TEXT("talk_input_test: under that point: %s"), *TalkInputHitPath(Test.ClickPoint));
			break;
		}
		case 8:
		{
			const bool bDown = TalkInputPointer(World, Frame, Test.ClickPoint, true);
			TalkInputPass(Name, FString::Printf(TEXT("mouse down at %.0f,%.0f sent, handled=%d held_pointer=%d"),
				Test.ClickPoint.X, Test.ClickPoint.Y, bDown ? 1 : 0,
				FSlateApplication::IsInitialized()
					&& FSlateApplication::Get().HasUserMouseCapture(0) ? 1 : 0));
			break;
		}
		case 9:
		{
			const bool bUp = TalkInputPointer(World, Frame, Test.ClickPoint, false);
			if (Ui->IsDialogueOpen())
			{
				TalkInputFail(Test, Name, FString::Printf(TEXT("mouse up sent (handled=%d) and the window is still "
					"open: the click never reached the button"), bUp ? 1 : 0), World, Frame);
				return TalkInputFinish(Test);
			}
			TalkInputPass(Name, TEXT("the click closed the window"));
			break;
		}
		case 10:
		{
			// The second round: fargoth, whose greeting offers topics, and the window closed with Esc.
			Test.Actor = TalkInputFindActor(World, TEXT("fargoth"));
			if (Test.Actor.Get() == nullptr || !TalkInputFace(World, Test.Actor.Get()))
			{
				TalkInputFail(Test, Name, TEXT("the pawn cannot be put in front of fargoth"), World, nullptr);
				return TalkInputFinish(Test);
			}
			Test.Settle = TalkInputSettleFrames;
			TalkInputPass(Name, TEXT("the pawn looks at fargoth"));
			break;
		}
		case 11:
		{
			const bool bSent = TalkInputKey(EKeys::SpaceBar, true);
			Test.bSpaceHeld = true;
			TalkInputPass(Name, FString::Printf(TEXT("SpaceBar down sent through Slate, handled=%d"), bSent ? 1 : 0));
			break;
		}
		case 12:
		{
			const bool bSent = TalkInputKey(EKeys::SpaceBar, false);
			Test.bSpaceHeld = false;
			if (!Ui->IsDialogueOpen())
			{
				TalkInputFail(Test, Name, FString::Printf(TEXT("SpaceBar up sent (handled=%d) and the window is still "
					"closed: the key never reached the pawn"), bSent ? 1 : 0), World, Frame);
				return TalkInputFinish(Test);
			}
			{
				const FMwDialogueView& View = Window->ControllerRef()->View();
				TalkInputPass(Name, FString::Printf(TEXT("the Space key opened the window: %d entries, %d topics, %d "
					"buttons, goodbye only=%d"), View.History.Num(), View.Topics.Num(), Window->ChoiceCount(),
					View.bGoodbyeOnly ? 1 : 0));
			}
			break;
		}
		case 13:
		{
			const bool bSent = TalkInputKey(EKeys::Escape, true);
			TalkInputPass(Name, FString::Printf(TEXT("Escape down sent through Slate, handled=%d"), bSent ? 1 : 0));
			break;
		}
		default:
		{
			const bool bSent = TalkInputKey(EKeys::Escape, false);
			if (Ui->IsDialogueOpen())
			{
				TalkInputFail(Test, Name, FString::Printf(TEXT("Escape up sent (handled=%d) and the window is still "
					"open: the key never reached the window"), bSent ? 1 : 0), World, Frame);
				return TalkInputFinish(Test);
			}
			TalkInputPass(Name, TEXT("Esc closed the window of fargoth"));
			++Test.Step;
			return TalkInputFinish(Test);
		}
		}

		++Test.Step;
		Test.Settle = TalkInputSettleFrames;
		return true;
	}
}

static FAutoConsoleCommandWithWorldAndArgs GMwTalkInputTest(
	TEXT("mw.talk_input_test"),
	TEXT("Presses Space at the chargen boat guard - whose script reads OnActivate, so nothing opens - then at a "
		"person whose script does not, clicks Goodbye with the mouse of the player, then opens the conversation of "
		"fargoth and closes it with the Escape key of the player; logs PASS or FAIL per step and at the end, and "
		"'quit' exits afterwards (code 1 on a failure)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
{
	FTalkInputTest Test;
	Test.bQuit = Args.Contains(TEXT("quit"));
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Test](float) mutable -> bool
	{
		return TalkInputStep(Test);
	}));
}));

static FAutoConsoleCommandWithWorldAndArgs GMwCombatInputTest(
	TEXT("mw.combat_input_test"),
	TEXT("Puts the pawn in front of the reference <actor id> and strikes it with the left mouse button of the "
		"player through the real input path; logs combat_input_test: PASS when the current health went down, "
		"FAIL otherwise, and 'quit' exits afterwards (code 1 on a failure); needs -MWCombatPilot"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
{
		if (Args.Num() < 1)
		{
			UE_LOG(LogMw, Error, TEXT("combat_input_test: usage mw.combat_input_test <actor id> [quit]"));
			return;
		}
		CombatInputStart(Args[0].Replace(TEXT("~"), TEXT(" ")), Args.Contains(TEXT("quit")), MwAfterArg(Args));
	}));

static FAutoConsoleCommandWithWorldAndArgs GMwStrike(
	TEXT("mw.strike"),
	TEXT("Presses the left mouse button of the player for one game frame and releases it, striking from the current "
		"aim through the real input path and the native cooldown; optional after=<frames> delays the press; "
		"needs -MWCombatPilot"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
{
		StrikeStart(MwAfterArg(Args));
	}));

	/* mw.melee_spacing: native input automation for a fair melee duel. One bounded ticker keeps the pawn in the
	   native strike band around one target - it walks back under ~174 cm and forward over ~196 cm with the real
	   AddMovementInput, aims the camera at the actor bounds exactly like mw.face_actor, and presses the left mouse
	   button through the real input path (the same FInputKeyEventArgs and ignores as mw.strike) only when the
	   horizontal center distance is within 200 cm, at most every 0.65 s of game time, and only
	   when the native 180 cm visibility ray from the camera stops at the target collider. When the retreat under
	   174 cm is blocked - a pawn-channel capsule sweep along the retreat direction hits geometry - the pawn takes
	   one bounded lateral step: it picks the perpendicular side with clearance (the alternate side on a sweep
	   tie, and still a bounded lateral step when neither side sweeps clear), keeps that side for 1 s of game
	   time and blends the backward move with the lateral one until the distance recovers or the retreat is clear
	   again. While the UI blocks game input (MwUiBlocksGameInput) the ticker releases any held button and neither
	   presses nor moves, so menus such as the inventory stay usable. The run stops and logs
	   when the pawn dies (player state read), when the target dies (ActorCombatStats read), or after 55 s of game
	   time. Nothing writes health, damage or positions and no gameplay rate is altered. Needs -MWCombatPilot. */
	namespace
	{
		struct FMwMeleeSpacing
		{
			TWeakObjectPtr<UWorld> World;
			TWeakObjectPtr<AMwWalkPawn> Pawn;
			TWeakObjectPtr<UMwActorColliderComponent> Actor;
			double Start = 0.0;
			double LastPress = -1e9;
			bool bHeld = false;
			// 0 with no lateral step; +1 left, -1 right of the target direction while strafing.
			int32 SideSign = 0;
			// Sign of the most recently chosen side, kept separately so a sweep tie flips to the other one.
			int32 LastSideSign = 0;
			// Game time until which the current side is kept (0.8..1.2 s window, fixed at 1.0 s).
			double StrafeUntil = -1e9;
		};

		/* True when a slightly shrunken pawn capsule swept at least one capsule radius along Dir2D on the pawn
		   channel touches no movement blocker. The pawn channel is used so the probe sees exactly the geometry
		   that blocks real movement, not merely visibility. Read-only; the pawn itself is the only ignore,
		   exactly like the strike ray. */
		bool MwMeleeSpacingSweepClear(const UWorld* W, AMwWalkPawn* Pawn, const FVector& Dir2D)
		{
			if (W == nullptr || Pawn == nullptr)
			{
				return false;
			}
			const UCapsuleComponent* Capsule = Pawn->GetCapsuleComponent();
			const double Half = Capsule ? Capsule->GetScaledCapsuleHalfHeight() : 44.0;
			const double Radius = Capsule ? Capsule->GetScaledCapsuleRadius() : 17.0;
			// Shrink only so the swept capsule clears the floor while still spanning enough height to catch walls.
			const FCollisionShape Shape = FCollisionShape::MakeCapsule(Radius * 0.9, FMath::Max(Radius * 0.9, Half * 0.85));
			// GetActorLocation is already the capsule centre; sweeping from the feet would start below the floor.
			const FVector Center = Pawn->GetActorLocation();
			FCollisionQueryParams Params(SCENE_QUERY_STAT(MwMeleeSpacingSweep), false, Pawn);
			TArray<FHitResult> Hits;
			return !W->SweepMultiByChannel(Hits, Center, Center + Dir2D * FMath::Max(Radius, 35.0), FQuat::Identity,
				ECC_Pawn, Shape, Params);
		}
	}

	void MeleeSpacingStart(const FString& Id, int32 Args0)
	{
		MwWhenWorldReady([Id, Args0](UWorld* World)
		{
			if (!FParse::Param(FCommandLine::Get(), TEXT("MWCombatPilot")))
			{
				UE_LOG(LogMw, Error, TEXT("melee_spacing: run with -MWCombatPilot: without the flag the left mouse button is not mapped"));
				return;
			}
			UMwWorldSubsystem* Loader = World ? World->GetSubsystem<UMwWorldSubsystem>() : nullptr;
			FMwLookTarget Target;
			if (!Loader || !Loader->LookTargetOfBase(Id, Target))
			{
				UE_LOG(LogMw, Warning, TEXT("melee_spacing: no look target for the base id %s"), *Id);
				return;
			}
			UMwActorColliderComponent* Actor = Target.Actor.Get();
			if (Actor == nullptr)
			{
				UE_LOG(LogMw, Warning, TEXT("melee_spacing: the look target for %s has no actor"), *Id);
				return;
			}
			APlayerController* PC = World->GetFirstPlayerController();
			AMwWalkPawn* Pawn = PC ? Cast<AMwWalkPawn>(PC->GetPawn()) : nullptr;
			if (Pawn == nullptr)
			{
				UE_LOG(LogMw, Warning, TEXT("melee_spacing: no pawn to move"));
				return;
			}
			TSharedRef<FMwMeleeSpacing> Run = MakeShared<FMwMeleeSpacing>();
			Run->World = World;
			Run->Pawn = Pawn;
			Run->Actor = Actor;
			Run->Start = World->GetTimeSeconds();
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
				[Id, Run](float) mutable -> bool
			{
				UWorld* W = Run->World.Get();
				AMwWalkPawn* Pawn = Run->Pawn.Get();
				UMwActorColliderComponent* Actor = Run->Actor.Get();
				APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
				if (W == nullptr || Pawn == nullptr || Actor == nullptr || PC == nullptr)
				{
					UE_LOG(LogMw, Display, TEXT("melee_spacing: %s stopped - the world, the pawn, the target or the controller is gone"), *Id);
					return false;
				}
				// A press is released on the following frame, exactly like mw.strike, before any stop check so a
				// target that died on the previous frame cannot leave the button held.
				if (Run->bHeld)
				{
					Run->bHeld = false;
					PC->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, EKeys::LeftMouseButton,
						IE_Released, 0.0f, false, FPlatformTime::Cycles64()));
					return true;
				}
				// While the UI blocks game input the pawn must stand still and no button may be pressed, so the
				// inventory, dialogue and journal stay usable; the held release above already ran this frame.
				if (MwUiBlocksGameInput(W))
				{
					return true;
				}
				const double Now = W->GetTimeSeconds();
				if (Now - Run->Start > 55.0)
				{
					UE_LOG(LogMw, Display, TEXT("melee_spacing: %s stopped - 55 s of game time passed"), *Id);
					return false;
				}
				UMwWorldState* State = UMwWorldState::Get(W);
				UMwGameInstance* Instance = W->GetGameInstance<UMwGameInstance>();
				if (State == nullptr || Instance == nullptr || !Instance->Content.IsValid())
				{
					UE_LOG(LogMw, Display, TEXT("melee_spacing: %s stopped - no world state or content"), *Id);
					return false;
				}
				// The pawn is alive while the player state still holds health (read only).
				if (State->PlayerStats(Instance->Content.Get()).Health.Current <= 0.f)
				{
					UE_LOG(LogMw, Display, TEXT("melee_spacing: %s stopped - the pawn died"), *Id);
					return false;
				}
				// The target is alive while its combat stats hold health (read only).
				FMwActorStats Stats;
				if (!State->ActorCombatStats(*Instance->Content, Actor->CellKey, Actor->RefNum, Actor->BaseId, Stats))
				{
					UE_LOG(LogMw, Display, TEXT("melee_spacing: %s stopped - the combat stats of the target are gone"), *Id);
					return false;
				}
				if (Stats.Health.Current <= 0.f)
				{
					UE_LOG(LogMw, Display, TEXT("melee_spacing: %s stopped - the target died"), *Id);
					return false;
				}
				// Aim the camera at the actor bounds, exactly like mw.face_actor.
				const FVector To = Actor->Bounds.Origin;
				const FVector From = PC->PlayerCameraManager ? PC->PlayerCameraManager->GetCameraLocation()
					: Pawn->GetActorLocation() + FVector(0.0, 0.0, AMwWalkPawn::EyeAboveCentreCm());
				const FVector Dir = (To - From).GetSafeNormal();
				if (Dir.IsNearlyZero())
				{
					return true;
				}
				PC->SetControlRotation(FRotationMatrix::MakeFromX(Dir).Rotator());
				// The horizontal center distance and the native range band: back under ~174 cm, forward over ~196 cm.
				const FVector ActorPos = Actor->GetComponentLocation();
				const FVector Flat = FVector(ActorPos.X - Pawn->GetActorLocation().X, ActorPos.Y - Pawn->GetActorLocation().Y, 0.0)
					.GetSafeNormal2D();
				const double Dist = FVector::Dist2D(Pawn->GetActorLocation(), ActorPos);
				if (Dist < 174.0)
				{
					const FVector Back = -Flat;
					// Re-evaluate the lateral step: keep the chosen side for up to 1 s, drop it as soon as the
					// retreat direction is clear again, and pick a fresh side when the capsule sweep along the
					// retreat hits geometry - a wall behind the pawn. On a sweep tie the alternate side is chosen
					// via the separately retained LastSideSign; even when neither side sweeps clear, a bounded
					// lateral step is still applied so the pawn never stands frozen against the wall.
					if (Run->SideSign != 0)
					{
						if (Now >= Run->StrafeUntil || MwMeleeSpacingSweepClear(W, Pawn, Back))
						{
							Run->SideSign = 0;
						}
					}
					if (Run->SideSign == 0 && !MwMeleeSpacingSweepClear(W, Pawn, Back))
					{
						const FVector Side = FVector(-Flat.Y, Flat.X, 0.0);
						const bool LeftClear = MwMeleeSpacingSweepClear(W, Pawn, Side);
						const bool RightClear = MwMeleeSpacingSweepClear(W, Pawn, -Side);
						int32 Chosen;
						if (LeftClear != RightClear)
						{
							Chosen = LeftClear ? 1 : -1;
						}
						else
						{
							const int32 Other = Run->LastSideSign == 1 ? -1 : 1;
							Chosen = Run->LastSideSign == 0 ? 1 : Other;
						}
						Run->SideSign = Chosen;
						Run->LastSideSign = Chosen;
						Run->StrafeUntil = Now + 1.0;
					}
					if (Run->SideSign != 0)
					{
						// Blend backward with the lateral step; the lateral weight fades as the distance recovers
						// toward the band (full at 156 cm, none at 186 cm), all through the real AddMovementInput.
						const double Lateral = FMath::Clamp((186.0 - Dist) / 30.0, 0.0, 1.0);
						Pawn->AddMovementInput(Back + FVector(-Flat.Y, Flat.X, 0.0) * (double)Run->SideSign * Lateral, 1.0f);
					}
					else
					{
						Pawn->AddMovementInput(Back, 1.0f);
					}
				}
				else
				{
					Run->SideSign = 0;
					if (Dist > 196.0)
					{
						Pawn->AddMovementInput(Flat, 1.0f);
					}
				}
				// Strike only within 200 cm - no minimum distance, so legitimate point-blank strikes land while
				// the pawn retreats or strafes - at most every 0.65 s of game time, and only when the native
				// 180 cm visibility ray from the camera stops at the target collider (the same reach and the
				// same ignores as AMwWalkPawn::StrikeInput: the pawn is the only ignore).
				if (Dist > 200.0 || Now - Run->LastPress < 0.65)
				{
					return true;
				}
				FHitResult Hit;
				FCollisionQueryParams Params(SCENE_QUERY_STAT(MwMeleeSpacing), false, Pawn);
				if (!W->LineTraceSingleByChannel(Hit, From, From + Dir * 180.0, ECC_Visibility, Params)
					|| Hit.GetComponent() != Actor)
				{
					return true;
				}
				Run->LastPress = Now;
				Run->bHeld = true;
				PC->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, EKeys::LeftMouseButton,
					IE_Pressed, 1.0f, false, FPlatformTime::Cycles64()));
				return true;
			}));
		}, TEXT("mw.melee_spacing"), 1800, Args0);
	}

	static FAutoConsoleCommandWithWorldAndArgs GMwMeleeSpacing(
		TEXT("mw.melee_spacing"),
		TEXT("Keeps the pawn in the native melee range band around one actor and strikes it through the real input "
			"path: mw.melee_spacing <actor_base_id> [after=<frames>]. Walks back under ~174 cm and forward over "
			"~196 cm, taking a bounded lateral step along a wall when the retreat is blocked, presses the left "
			"mouse button at up to 200 cm with a clear 180 cm visibility ray (no minimum distance, so point-blank "
			"strikes land while retreating or strafing), at most every 0.65 s of game "
			"time, and neither moves nor presses while the UI blocks game input; stops after 55 s or when the "
			"pawn or the target dies; needs -MWCombatPilot"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
		{
			FString Id;
			for (const FString& Arg : Args)
			{
				if (!Arg.StartsWith(TEXT("after=")))
				{
					if (!Id.IsEmpty())
					{
						Id += TEXT(" ");
					}
					Id += Arg;
				}
			}
			if (Id.IsEmpty())
			{
				UE_LOG(LogMw, Warning, TEXT("melee_spacing: usage mw.melee_spacing <actor_base_id> [after=<frames>]"));
				return;
			}
			MeleeSpacingStart(Id, MwAfterArg(Args));
		}));

namespace
{
	/* The state of one mw.main_quest_heart_test run: weak handles only, the heart is reacquired through
	   TalkInputFindActor when the weak pointer is gone. */
	struct FMwHeartStrikeTest
	{
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<UMwActorColliderComponent> Heart;
		int32 Presses = 0;
		int32 Settle = 5;
		bool bHeld = false;
		double LastPress = -1e9;
		double Start = 0.0;
	};
}

	/* mw.main_quest_heart_test: a targeted fixture for the main quest heart. It must be launched with
	   --start="Akulakhan's Chamber" - no journal or quest-state edits - gives Sunder, Keening and Wraithguard only when
	   the pack holds none of them, equips Wraithguard and Sunder through the real equipment API
	   (TogglePlayerEquipment) unless already equipped, and strikes the loaded "heart_akulakhan" with the real
	   left mouse button through APlayerController::InputKey: one Sunder press, then Keening presses at least
	   0.8 wall seconds apart (StrikeInput cools down 0.6 s on FPlatformTime::Seconds). At most 10 presses and
	   a 20 s timeout; nothing sets globals and nothing calls damage directly. PASS only when the world's own
	   global "heartdestroyed" reaches >= 1 from the heart's local script; a failure logs the count and why. */
	static FAutoConsoleCommandWithWorldAndArgs GMwMainQuestHeartTest(
		TEXT("mw.main_quest_heart_test"),
		TEXT("Strikes the heart of Akulakhan with Sunder and Keening through real input; launch with "
			TEXT("--start=\"Akulakhan's Chamber\": mw.main_quest_heart_test [quit]")),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
		{
			const bool bQuit = Args.Contains(TEXT("quit"));
			auto Finish = [bQuit](bool bPass, const TCHAR* Reason)
			{
				UE_LOG(LogMw, Display, TEXT("main_quest_heart_test: %s %s"), bPass ? TEXT("PASS") : TEXT("FAIL"), Reason);
				if (bQuit)
				{
					FPlatformMisc::RequestExitWithStatus(false, bPass ? 0 : 1);
				}
			};
			if (!FParse::Param(FCommandLine::Get(), TEXT("MWCombatPilot")))
			{
				Finish(false, TEXT("run with -MWCombatPilot: without the flag the left mouse button is not mapped"));
				return;
			}
			MwWhenWorldReady([Finish](UWorld* World)
			{
				UMwGameInstance* Instance = World ? World->GetGameInstance<UMwGameInstance>() : nullptr;
				if (!Instance || !Instance->Content.IsValid())
				{
					Finish(false, TEXT("no game instance or content"));
					return;
				}
				UMwWorldState* State = UMwWorldState::Get(World);
				if (State == nullptr)
				{
					Finish(false, TEXT("no world state"));
					return;
				}
				// The fixture is launched with --start="Akulakhan's Chamber": the exact heart actor proves the world.
				UMwActorColliderComponent* Heart = TalkInputFindActor(World, TEXT("heart_akulakhan"));
				if (Heart == nullptr)
				{
					Finish(false, TEXT("no heart_akulakhan actor: launch with --start=\"Akulakhan's Chamber\""));
					return;
				}
				for (const TCHAR* Id : {TEXT("sunder"), TEXT("keening"), TEXT("wraithguard")})
				{
					if (State->Count(Id) == 0)
					{
						State->Give(Id);
					}
				}
				for (const TCHAR* Id : {TEXT("wraithguard"), TEXT("sunder")})
				{
					if (!State->IsPlayerItemEquipped(Id))
					{
						State->TogglePlayerEquipment(*Instance->Content, Id);
					}
				}
				if (!TalkInputFace(World, Heart, 0.8, true))
				{
					Finish(false, TEXT("the pawn could not stand in front of the heart"));
					return;
				}
				TSharedRef<FMwHeartStrikeTest> Test = MakeShared<FMwHeartStrikeTest>();
				Test->World = World;
				Test->Heart = Heart;
				Test->Start = FPlatformTime::Seconds();
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
					[Finish, Test](float) mutable -> bool
				{
					UWorld* W = Test->World.Get();
					UMwWorldState* State = UMwWorldState::Get(W);
					UMwGameInstance* Instance = W ? W->GetGameInstance<UMwGameInstance>() : nullptr;
					const double Now = FPlatformTime::Seconds();
					const double Destroyed = State != nullptr ? State->GlobalValues().FindRef(TEXT("heartdestroyed")) : 0.0;
					if (Destroyed >= 1.0)
					{
						Finish(true, TEXT("the heart's own script set heartdestroyed"));
						return false;
					}
					if (Now - Test->Start > 20.0)
					{
						Finish(false, *FString::Printf(TEXT("20 s passed with %d press(es); heartdestroyed = %.0f"),
							Test->Presses, Destroyed));
						return false;
					}
					if (Test->Presses >= 10)
					{
						Finish(false, *FString::Printf(TEXT("10 presses spent; heartdestroyed = %.0f"), Destroyed));
						return false;
					}
					UMwActorColliderComponent* Heart = Test->Heart.Get();
					if (Heart == nullptr)
					{
						Heart = TalkInputFindActor(W, TEXT("heart_akulakhan"));
						Test->Heart = Heart;
						if (Heart == nullptr)
						{
							Finish(false, TEXT("the heart actor is gone mid-test"));
							return false;
						}
					}
					APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
					if (PC == nullptr)
					{
						Finish(false, TEXT("no player controller mid-test"));
						return false;
					}
					if (Test->bHeld)
					{
						PC->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, EKeys::LeftMouseButton,
							IE_Released, 0.0f, false, FPlatformTime::Cycles64()));
						Test->bHeld = false;
						Test->LastPress = Now;
						// The Sunder press is done: the next presses strike with Keening.
						if (Test->Presses == 1 && State != nullptr && Instance != nullptr && Instance->Content.IsValid()
							&& !State->IsPlayerItemEquipped(TEXT("keening")))
						{
							State->TogglePlayerEquipment(*Instance->Content, TEXT("keening"));
						}
						return true;
					}
					if (Test->Settle > 0)
					{
						--Test->Settle;
						return true;
					}
					if (Now - Test->LastPress < 0.8)
					{
						return true;
					}
					AMwWalkPawn* Pawn = Cast<AMwWalkPawn>(PC->GetPawn());
					if (Pawn == nullptr || Pawn->MwLookedAt().Actor.Get() != Heart)
					{
						if (!TalkInputFace(W, Heart, 0.8, true))
						{
							Finish(false, TEXT("the pawn could not face the heart again"));
							return false;
						}
					}
					PC->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, EKeys::LeftMouseButton,
						IE_Pressed, 1.0f, false, FPlatformTime::Cycles64()));
					Test->bHeld = true;
					++Test->Presses;
					return true;
				}));
			}, TEXT("mw.main_quest_heart_test"), 1800, MwAfterArg(Args));
		}));

static FAutoConsoleCommandWithWorldAndArgs GMwMainQuestEndingTest(
	TEXT("mw.main_quest_ending_test"),
	TEXT("Start in Dagoth Ur, Facility Cavern and check the original heart and ending scripts: mw.main_quest_ending_test [quit]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		const bool bQuit = Args.Contains(TEXT("quit"));
		const double Deadline = FPlatformTime::Seconds() + 75.0;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[bQuit, Deadline, Step = -2, bSawLock = false](float) mutable -> bool
		{
			UWorld* World = GameWorld();
			const AMwGameMode* Mode = World ? World->GetAuthGameMode<AMwGameMode>() : nullptr;
			UMwWorldSubsystem* Loader = World ? World->GetSubsystem<UMwWorldSubsystem>() : nullptr;
			UMwGameInstance* Game = World ? World->GetGameInstance<UMwGameInstance>() : nullptr;
			UMwWorldState* State = UMwWorldState::Get(World);
			const int32 Journal = State ? State->JournalIndex(TEXT("C3_DestroyDagoth")) : 0;
			auto Finish = [&](bool bPass) -> bool
			{
				UE_LOG(LogMw, Display, TEXT("main_quest_ending_test: %s step=%d journal=%d lock=%d"),
					bPass ? TEXT("PASS") : TEXT("FAIL"), Step, Journal, bSawLock ? 1 : 0);
				if (bQuit)
				{
					FPlatformMisc::RequestExitWithStatus(false, bPass ? 0 : 1);
				}
				return false;
			};
			if (FPlatformTime::Seconds() >= Deadline)
			{
				return Finish(false);
			}
			if (!Mode || !Mode->IsSceneReady() || !Loader || !Loader->IsIdle() || !Game || !State)
			{
				return true;
			}
			APlayerController* Controller = World->GetFirstPlayerController();
			APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
			AMwCell* Cell = Loader->FindInterior(Mode->CellTarget().File);
			if (!Pawn || !Cell)
			{
				return true;
			}
			if (Step == -2)
			{
				if (Mode->CellTarget().Name.Equals(TEXT("Dagoth Ur, Facility Cavern"), ESearchCase::IgnoreCase)
					&& State->IsDisabled(TEXT("azura spirit")))
				{
					TArray<UMwDoorComponent*> Doors;
					Cell->GetComponents(Doors);
					for (const UMwDoorComponent* Door : Doors)
					{
						if (Door && Door->Door.Cell.Equals(TEXT("Akulakhan's Chamber"), ESearchCase::IgnoreCase)
							&& MwUseDoor(World, Door))
						{
							Step = -1;
							break;
						}
					}
				}
				return true;
			}
			if (Step == -1)
			{
				if (TalkInputFindActor(World, TEXT("heart_akulakhan")) != nullptr)
				{
					IConsoleManager::Get().ProcessUserConsoleInput(TEXT("mw.main_quest_heart_test"), *GLog, World);
					Step = 0;
				}
				return true;
			}
			auto Approach = [&](uint32 RefNum) -> bool
			{
				const FMwScriptRefDesc* Ref = Loader->CollectScriptRefs().FindByPredicate(
					[RefNum, Cell](const FMwScriptRefDesc& Candidate)
					{ return Candidate.RefNum == RefNum && Candidate.Owner.Get() == Cell; });
				if (Ref == nullptr)
				{
					return false;
				}
				const FVector Near = MwCoords::ToUePosition(Ref->PosMw) + Cell->PlacementOffset + FVector(100, 0, 100);
				Pawn->SetActorLocation(Near, false, nullptr, ETeleportType::TeleportPhysics);
				return true;
			};
			if (Step == 0 && State->GlobalValues().FindRef(TEXT("heartdestroyed")) >= 1.0 && Approach(262016))
			{
				Step = 1;
			}
			if (Step == 1 && Journal == 20)
			{
				TArray<UMwDoorComponent*> Doors;
				Cell->GetComponents(Doors);
				for (const UMwDoorComponent* Door : Doors)
				{
					if (Door && Door->Door.Cell.Equals(TEXT("Dagoth Ur, Facility Cavern"), ESearchCase::IgnoreCase)
						&& MwUseDoor(World, Door))
					{
						UE_LOG(LogMw, Display, TEXT("main_quest_ending_test: journal=20, used the chamber exit"));
						Step = 2;
						return true;
					}
				}
			}
			if (Step == 2 && Mode->CellTarget().Name.Equals(TEXT("Dagoth Ur, Facility Cavern"), ESearchCase::IgnoreCase)
				&& Approach(425529))
			{
				Step = 3;
			}
			if (Step == 3)
			{
				bSawLock |= Game->ScriptPlayerControlsLocked();
				if (Journal == 50 && !Game->ScriptPlayerControlsLocked())
				{
					return Finish(bSawLock);
				}
			}
			return true;
		}));
	}));

static FAutoConsoleCommandWithWorldAndArgs GMwMainQuestCorprusTest(
	TEXT("mw.main_quest_corprus_test"),
	TEXT("Check the original Dagoth Gares death script from Ilunibi, Soul's Rattle: mw.main_quest_corprus_test [quit]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		const bool bQuit = Args.Contains(TEXT("quit"));
		auto Finish = [bQuit](bool bPass, const TCHAR* Reason) -> bool
		{
			UE_LOG(LogMw, Display, TEXT("main_quest_corprus_test: %s %s"), bPass ? TEXT("PASS") : TEXT("FAIL"), Reason);
			if (bQuit)
			{
				FPlatformMisc::RequestExitWithStatus(false, bPass ? 0 : 1);
			}
			return false;
		};
		MwWhenWorldReady([Finish](UWorld* World)
		{
			UMwWorldState* State = UMwWorldState::Get(World);
			UMwGameInstance* Game = World->GetGameInstance<UMwGameInstance>();
			UMwActorColliderComponent* Actor = TalkInputFindActor(World, TEXT("dagoth gares"));
			if (!State || !Game || !Game->Content.IsValid() || !Actor)
			{
				Finish(false, TEXT("start in Ilunibi, Soul's Rattle with Dagoth Gares alive"));
				return;
			}
			float Health = 0.f;
			bool bKilled = false;
			if (!State->ApplyActorCombatDamage(*Game->Content, Actor->CellKey, Actor->RefNum, Actor->BaseId,
				10000.f, Health, bKilled) || !bKilled)
			{
				Finish(false, TEXT("ordinary combat damage did not kill the placed Gares"));
				return;
			}
			const TWeakObjectPtr<UWorld> WeakWorld(World);
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
				[Finish, WeakWorld, Deadline = FPlatformTime::Seconds() + 8.0](float) -> bool
			{
				UWorld* Active = WeakWorld.Get();
				UMwWorldState* Current = Active ? UMwWorldState::Get(Active) : nullptr;
				FMwScriptWorld* Script = Current ? Current->GetScriptFrameWorld() : nullptr;
				UMwUiSubsystem* Ui = Active ? UMwUiSubsystem::Get(Active) : nullptr;
				bool bHasCorprus = false;
				if (Script && Script->GetKnownSpell(TEXT("player"), TEXT("corprus"), bHasCorprus)
					&& bHasCorprus && Current->JournalIndex(TEXT("A2_2_6thHouse")) == 50
					&& Ui && Ui->MessageBoxButtonCount() == 1)
				{
					return Finish(Ui->AnswerMessageBox(TEXT("Ok")) && Ui->MessageBoxButtonCount() == 0,
						TEXT("the original death script granted Corprus, set journal 50, and showed the dismissible modal"));
				}
				if (FPlatformTime::Seconds() >= Deadline)
				{
					return Finish(false, *FString::Printf(TEXT("disease=%d journal=%d buttons=%d"), bHasCorprus ? 1 : 0,
						Current ? Current->JournalIndex(TEXT("A2_2_6thHouse")) : 0, Ui ? Ui->MessageBoxButtonCount() : 0));
				}
				return true;
			}));
		}, TEXT("mw.main_quest_corprus_test"), 1800, MwAfterArg(Args));
	}));

static FAutoConsoleCommandWithWorldAndArgs GMwActorFollowWaterTest(
	TEXT("mw.actor_follow_water_test"),
	TEXT("Swim with one follower across the sea cell west of Seyda Neen: mw.actor_follow_water_test [quit]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		const bool bQuit = Args.Contains(TEXT("quit"));
		auto Finish = [bQuit](bool bPass, const TCHAR* Reason) -> bool
		{
			UE_LOG(LogMw, Display, TEXT("actor_follow_water_test: %s %s"), bPass ? TEXT("PASS") : TEXT("FAIL"), Reason);
			if (bQuit)
			{
				FPlatformMisc::RequestExitWithStatus(false, bPass ? 0 : 1);
			}
			return false;
		};
		MwWhenWorldReady([Finish](UWorld* World)
		{
			UMwWorldState* State = UMwWorldState::Get(World);
			FMwScriptWorld* Script = State ? State->GetScriptFrameWorld() : nullptr;
			UMwActorColliderComponent* Actor = TalkInputFindActor(World, TEXT("fargoth"));
			USkeletalMeshComponent* Model = Actor ? Actor->Visual.Get() : nullptr;
			if (!Script || !Model || Actor->CellKey != TEXT("-2,-9"))
			{
				Finish(false, TEXT("start outside in Seyda Neen with Fargoth's usual reference loaded"));
				return;
			}
			const FVector Start = MwCoords::ToUePosition(FVector(-15300, -72300, 0)) - FVector(0, 0, 65);
			const FVector Offset = Start - Model->GetComponentLocation();
			Actor->AddWorldOffset(Offset);
			Model->AddWorldOffset(Offset);
			if (!Script->BeginPlayerFollow(Actor->BaseId, TEXT("probe only"), FVector::ZeroVector))
			{
				Finish(false, TEXT("could not start the follower in the sea"));
				return;
			}
			const TWeakObjectPtr<UWorld> WeakWorld(World);
			const uint32 RefNum = Actor->RefNum;
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
				[Finish, WeakWorld, RefNum, Deadline = FPlatformTime::Seconds() + 40.0](float) -> bool
			{
				UWorld* Active = WeakWorld.Get();
				UMwWorldState* Current = Active ? UMwWorldState::Get(Active) : nullptr;
				APlayerController* Controller = Active ? Active->GetFirstPlayerController() : nullptr;
				APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
				UMwWorldSubsystem* Loader = Active ? Active->GetSubsystem<UMwWorldSubsystem>() : nullptr;
				const FMwActorFollow* Follow = Current ? Current->ActorFollowRecords().FindByPredicate(
					[RefNum](const FMwActorFollow& Row) { return Row.RefNum == RefNum && Row.BaseId == TEXT("fargoth"); }) : nullptr;
				if (!Follow || !Pawn || !Loader)
				{
					return Finish(false, TEXT("lost the original exterior follower or player"));
				}
				const double TargetX = FMath::Max(-16950.0, Follow->CurrentPosMw.X - 650.0);
				Pawn->SetActorLocation(MwCoords::ToUePosition(FVector(TargetX, -72300, -40)),
					false, nullptr, ETeleportType::TeleportPhysics);
				FMwLookTarget Look;
				if (Follow->CurrentCell == TEXT("-3,-9") && Follow->OriginCell == TEXT("-2,-9")
					&& Follow->CurrentPosMw.X < -16420 && Follow->CurrentPosMw.Z < 0
					&& Loader->LookTargetOfBase(TEXT("fargoth"), Look) && Look.Actor.IsValid()
					&& Look.Actor->RefNum == RefNum && Look.Actor->CellKey == Follow->CurrentCell)
				{
					return Finish(true, TEXT("the original follower swam from -2,-9 into -3,-9 and rebuilt with the same identity"));
				}
				if (FPlatformTime::Seconds() >= Deadline)
				{
					return Finish(false, *FString::Printf(TEXT("stalled in %s at %s"), *Follow->CurrentCell,
						*Follow->CurrentPosMw.ToString()));
				}
				return true;
			}));
		}, TEXT("mw.actor_follow_water_test"), 2400);
	}));

static FAutoConsoleCommandWithWorldAndArgs GMwActorFollowTest(
	TEXT("mw.actor_follow_test"), TEXT("Runs one real follow script and one door travel: mw.actor_follow_test <npc id> [quit]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		const bool bQuit = Args.Contains(TEXT("quit"));
		const FString Id = Args.IsEmpty() ? FString() : Args[0].Replace(TEXT("~"), TEXT(" "));
		auto Finish = [bQuit](bool bPass, const TCHAR* Reason)
		{
			UE_LOG(LogMw, Display, TEXT("actor_follow_test: %s %s"), bPass ? TEXT("PASS") : TEXT("FAIL"), Reason);
			if (bQuit)
			{
				FPlatformMisc::RequestExitWithStatus(false, bPass ? 0 : 1);
			}
		};
		MwWhenWorldReady([Id, Finish](UWorld* World)
		{
			UMwWorldState* State = UMwWorldState::Get(World);
			UMwWorldSubsystem* Loader = World->GetSubsystem<UMwWorldSubsystem>();
			const AMwGameMode* Mode = World->GetAuthGameMode<AMwGameMode>();
			FMwLookTarget Look;
			if (!State || !Loader || !Mode || !Loader->LookTargetOfBase(Id, Look) || !Look.Actor.IsValid())
			{
				Finish(false, TEXT("no actor or world"));
				return;
			}
			UMwActorColliderComponent* Actor = Look.Actor.Get();
			AMwCell* Cell = Cast<AMwCell>(Actor->GetOwner());
			FMwScriptWorld* ScriptWorld = State->GetScriptFrameWorld();
			if (!Cell || !ScriptWorld || !TalkInputFace(World, Actor))
			{
				Finish(false, TEXT("no actor placement or script world"));
				return;
			}
			TArray<UMwDoorComponent*> Doors;
			Cell->GetComponents(Doors);
			UMwDoorComponent* ExitDoor = nullptr;
			for (UMwDoorComponent* Door : Doors)
			{
				if (Door && !Door->bSwing && MwTravelFromDoor(Door->Door, Mode->GetScene().Index).PosMw.IsSet())
				{
					ExitDoor = Door;
					break;
				}
			}
			const FString Origin = Actor->CellKey;
			const uint32 RefNum = Actor->RefNum;
			const MwScript::FContext Context;
			const MwScript::FParseResult Parsed = MwScript::Parse(TEXT("AiFollowCell player \"probe destination\" 0 0 0 0\n"),
				TEXT("follow_test"), Context, false, nullptr);
			MwScriptRunner::FScriptInstance Locals(TEXT("follow_test"));
			MwScriptRunner::FInterpreter Interpreter(*ScriptWorld, Id, Locals);
			if (!Parsed.Ok() || !ExitDoor)
			{
				Finish(false, TEXT("no valid follow statement or exit door"));
				return;
			}
			const MwScriptRunner::FReport Result = Interpreter.Run(Parsed.Body);
			if (!Result.bCompleted || !Result.Unsupported.IsEmpty() || !MwUseDoor(World, ExitDoor))
			{
				Finish(false, TEXT("the follow script or exit failed"));
				return;
			}
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Id, Origin, RefNum, Finish, Left = 1200](float) mutable
			{
				UWorld* Active = GameWorld();
				UMwWorldSubsystem* Arrivals = Active ? Active->GetSubsystem<UMwWorldSubsystem>() : nullptr;
				FMwLookTarget Arrived;
				if (Arrivals && Arrivals->IsIdle() && Arrivals->LookTargetOfBase(Id, Arrived) && Arrived.Actor.IsValid()
					&& Arrived.Actor->RefNum == RefNum && !Arrived.Actor->CellKey.Equals(Origin, ESearchCase::IgnoreCase))
				{
					Finish(true, TEXT("the same actor is built in the destination"));
					return false;
				}
				if (--Left <= 0)
				{
					Finish(false, TEXT("the follower did not reach the new cell"));
					return false;
				}
				return true;
			}));
		}, TEXT("mw.actor_follow_test"), 1800, MwAfterArg(Args));
	}));

/* mw.main_quest_relocation_test [quit]: the narrowed fixture for the original prison relocation of the main
   quest opening. The fixture starts anywhere outside Vivec; the original line moves Mehra Milo into the
   Ministry of Truth holding cells (the Caius house side of the opening). The statement runs through the real
   parser and runner twice: first with SelfRef "mehra milo" while that actor is NOT loaded (LookTargetOfBase
   false), which must complete with nothing unsupported and leave exactly one FMwActorFollow record for the
   base - its CurrentCell changed from the origin, bFollowing false; then the same statement with SelfRef
   "player" through the actual interpreter, which carries the player into the destination. The ticker then
   polls GameWorld() for up to 1000 frames for the real physical actor of the record - the exact RefNum in
   the new physical cell - with the origins unchanged. This diagnostic never modifies quest state and never
   touches code outside this command. */
static FAutoConsoleCommandWithWorldAndArgs GMwMainQuestRelocationTest(
	TEXT("mw.main_quest_relocation_test"),
	TEXT("Runs the original prison relocation line of the main quest opening: mw.main_quest_relocation_test [quit]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		const bool bQuit = Args.Contains(TEXT("quit"));
		auto Finish = [bQuit](bool bPass, const TCHAR* Reason)
		{
			UE_LOG(LogMw, Display, TEXT("main_quest_relocation_test: %s %s"), bPass ? TEXT("PASS") : TEXT("FAIL"), Reason);
			if (bQuit)
			{
				FPlatformMisc::RequestExitWithStatus(false, bPass ? 0 : 1);
			}
		};
		MwWhenWorldReady([Finish](UWorld* World)
		{
			UMwWorldState* State = UMwWorldState::Get(World);
			UMwWorldSubsystem* Loader = World->GetSubsystem<UMwWorldSubsystem>();
			FMwScriptWorld* ScriptWorld = State ? State->GetScriptFrameWorld() : nullptr;
			if (!State || !Loader || !ScriptWorld)
			{
				Finish(false, TEXT("no world state or script world"));
				return;
			}
			// The fixture: Mehra Milo must not be loaded yet - the relocation resolves through the load order.
			FMwLookTarget Loaded;
			if (Loader->LookTargetOfBase(TEXT("mehra milo"), Loaded))
			{
				Finish(false, TEXT("mehra milo is already loaded"));
				return;
			}
			// The original parameters, without an explicit id prefix: SelfRef carries the reference, so the
			// parser needs no id context.
			const FString Statement = TEXT("PositionCell -680 -363 88 270 \"Ministry of Truth, Holding Cells\"");
			const MwScript::FContext Context;
			const MwScript::FParseResult Parsed = MwScript::Parse(Statement, TEXT("relocation_test"), Context, false, nullptr);
			if (!Parsed.Ok())
			{
				Finish(false, TEXT("the relocation statement does not parse"));
				return;
			}
			// First pass: the real runner with SelfRef "mehra milo" over the unloaded actor.
			{
				MwScriptRunner::FScriptInstance Locals(TEXT("relocation_test"));
				MwScriptRunner::FInterpreter Interpreter(*ScriptWorld, TEXT("mehra milo"), Locals);
				const MwScriptRunner::FReport Result = Interpreter.Run(Parsed.Body);
				if (!Result.bCompleted || !Result.Unsupported.IsEmpty())
				{
					Finish(false, TEXT("the mehra milo relocation did not complete"));
					return;
				}
				const FMwActorFollow* Match = nullptr;
				int32 Matches = 0;
				for (const FMwActorFollow& Follow : State->ActorFollowRecords())
				{
					if (Follow.BaseId.Equals(TEXT("mehra milo"), ESearchCase::IgnoreCase))
					{
						++Matches;
						Match = &Follow;
					}
				}
				if (Matches != 1 || Match->RefNum == 0 || Match->bFollowing
					|| Match->CurrentCell.Equals(Match->OriginCell, ESearchCase::IgnoreCase))
				{
					Finish(false, TEXT("the follow record of mehra milo is not the relocated one"));
					return;
				}
				const FString Origin = Match->OriginCell;
				const FString Destination = Match->CurrentCell;
				const uint32 RefNum = Match->RefNum;
				// Second pass: the same statement with SelfRef "player" through the actual interpreter.
				MwScriptRunner::FScriptInstance PlayerLocals(TEXT("relocation_test"));
				MwScriptRunner::FInterpreter PlayerInterpreter(*ScriptWorld, TEXT("player"), PlayerLocals);
				const MwScriptRunner::FReport PlayerResult = PlayerInterpreter.Run(Parsed.Body);
				if (!PlayerResult.bCompleted || !PlayerResult.Unsupported.IsEmpty())
				{
					Finish(false, TEXT("the player relocation did not complete"));
					return;
				}
				// Poll GameWorld() for the real physical actor of the record in the new cell.
				FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
					[Origin, Destination, RefNum, Finish, Left = 1000](float) mutable -> bool
				{
					UWorld* Active = GameWorld();
					UMwWorldState* ActiveState = Active ? UMwWorldState::Get(Active) : nullptr;
					UMwWorldSubsystem* Arrivals = Active ? Active->GetSubsystem<UMwWorldSubsystem>() : nullptr;
					FMwLookTarget Arrived;
					if (Arrivals && ActiveState && Arrivals->IsIdle() && Arrivals->LookTargetOfBase(TEXT("mehra milo"), Arrived)
						&& Arrived.Actor.IsValid() && Arrived.Actor->RefNum == RefNum
						&& Arrived.Actor->CellKey.Equals(Destination, ESearchCase::IgnoreCase))
					{
						const FMwActorFollow* Record = nullptr;
						for (const FMwActorFollow& Follow : ActiveState->ActorFollowRecords())
						{
							if (Follow.BaseId.Equals(TEXT("mehra milo"), ESearchCase::IgnoreCase)
								&& Follow.RefNum == RefNum)
							{
								Record = &Follow;
								break;
							}
						}
						if (Record && Record->OriginCell.Equals(Origin, ESearchCase::IgnoreCase)
							&& Record->CurrentCell.Equals(Destination, ESearchCase::IgnoreCase) && !Record->bFollowing)
						{
							Finish(true, TEXT("the same actor stands in the destination with the origins unchanged"));
							return false;
						}
						Finish(false, TEXT("the record or the origins changed on arrival"));
						return false;
					}
					if (--Left <= 0)
					{
						Finish(false, TEXT("mehra milo did not reach the destination"));
						return false;
					}
					return true;
				}));
			}
		}, TEXT("mw.main_quest_relocation_test"), 1800, MwAfterArg(Args));
	}));

static FAutoConsoleCommandWithWorldAndArgs GMwRingTest(
	TEXT("mw.ring_test"),
	TEXT("Plays the ring scenario of roadmap stage 3 in the running game - the barrel of the character creation, its "
		"window, the ring to the inventory, the windows closed - and logs PASS or FAIL per step and at the end; "
		"'quit' exits afterwards (code 1 on a failure)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
{
	FRingTest Test;
	Test.bQuit = Args.Contains(TEXT("quit"));
	// -ExecCmds runs before the game world exists: the ticker waits for it, as the other commands do.
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Test](float) mutable -> bool
	{
		return RingStep(Test);
	}));
}));

namespace
{
	/* The ring quest of roadmap stage 5 end to end with the input of a player (runtime step 24 portion 4,
	   decision 7 of docs/design/2026-10-22-runtime-step24-scripts-design.md). Every step goes through
	   FSlateApplication - a key event of the pawn or a move and a click of the mouse - and nothing calls the
	   game code of a window, a conversation or a script directly, as mw.talk_input_test does (spec 5 of the
	   step 23 design). The steps, each logged PASS or FAIL:

	   barrel    the barrel of the ring of mw.ring_test is built and the pawn is turned to it;
	   space     the Space key opens the container window, and the ring stands in its grid;
	   ring      a click on the cell of the ring takes it: the inventory of the player holds it;
	   close     a click on the Close button of the window closes it;
	   fargoth   the pawn is put in front of Fargoth and the Space key opens the conversation;
	   topic     a click on the row "ring" of the topic list: the answer is the INFO the Python reference
	             (tools/tes3tool/dialogue.py search) picks for this state - 2507536232473510507, which writes
	             the journal at 10 and offers the two choices;
	   choice    a click on "Yes, I found it! Here take it." (choice 2): the answer is the INFO the reference
	             picks with Function_Choice == 2 and the ring in the pack - 3245423813243151497 - and its
	             result script runs: the ring leaves the pack and reaches Fargoth, the journal stands at 100,
	             the disposition of Fargoth and of Arrille grew by 50 and 40 over the start, Fargoth's local
	             `state` is -1, and the lines the world had to say were said;
	   goodbye   a click on Goodbye closes the window.

	   ring again (step 25 portion 4d) the topic "ring" is clicked a second time in the SAME conversation: the
	   answer must be the INFO whose condition is Function_Local state == -1 (12942106023022017709) and no button
	   may wait; the local of Fargoth still stands at -1 in the state of the world; then Goodbye, 2 s of frames
	   (the frame scripts of Fargoth's reference run over the locals the conversation wrote), a NEW conversation
	   opened with Space and "ring" clicked again: the same INFO, again no button, the local still -1. The owner's
	   play test got the choice INFO again here, which is what these steps are for.

	   A failure logs what the input stack says at that moment (TalkInputInputState) and, with 'quit', leaves
	   exit code 1. */

	// The INFOs of the quest, by their INAM, as tools/tes3tool/dialogue.py names them.
	const TCHAR* RingAskInfoId = TEXT("2507536232473510507");
	const TCHAR* RingGiveInfoId = TEXT("3245423813243151497");
	// The answer of Fargoth once the ring is his: Function_Local state == -1, no result script.
	const TCHAR* RingThankInfoId = TEXT("12942106023022017709");
	const TCHAR* RingQuestTopic = TEXT("ring");
	const TCHAR* RingQuestJournal = TEXT("MS_FargothRing");
	constexpr int32 RingQuestSettleFrames = 3;
	constexpr int32 RingQuestStepFrames = 900;

	struct FRingQuestTest
	{
		bool bQuit = false;
		int32 Step = 0;
		int32 Frames = RingQuestStepFrames;
		int32 Settle = 0;
		/* The frames to let pass before the next step (step 25 portion 4d): about 2 s at the 60 fps the staged
		   game runs at, so the frame scripts of Fargoth's reference run over the locals the conversation wrote. */
		int32 WaitFrames = 0;
		FString Failed;
		// The point of the next click, in the screen pixels of the Slate window.
		FVector2D ClickPoint = FVector2D::ZeroVector;
		TWeakObjectPtr<UMwActivatableComponent> Barrel;
		TWeakObjectPtr<UMwActorColliderComponent> Fargoth;
		// The disposition of the two people before the quest, and the journal index.
		int32 FargothStart = 0;
		int32 ArrilleStart = 0;
	};

	const TCHAR* RingQuestStepName(int32 Step)
	{
		switch (Step)
		{
		case 0: return TEXT("barrel");
		case 1: return TEXT("face barrel");
		case 2: return TEXT("space down");
		case 3: return TEXT("space up");
		case 4: return TEXT("ring cell");
		case 5: return TEXT("ring down");
		case 6: return TEXT("ring up");
		case 7: return TEXT("close button");
		case 8: return TEXT("close down");
		case 9: return TEXT("close up");
		case 10: return TEXT("fargoth");
		case 11: return TEXT("space down 2");
		case 12: return TEXT("space up 2");
		case 13: return TEXT("topic row");
		case 14: return TEXT("topic down");
		case 15: return TEXT("topic up");
		case 16: return TEXT("choice button");
		case 17: return TEXT("choice down");
		case 18: return TEXT("choice up");
		case 19: return TEXT("quest state");
		case 20: return TEXT("ring row again");
		case 21: return TEXT("ring again down");
		case 22: return TEXT("ring again up");
		case 23: return TEXT("state after ask");
		case 24: return TEXT("goodbye button");
		case 25: return TEXT("goodbye down");
		case 26: return TEXT("goodbye up");
		case 27: return TEXT("two seconds");
		case 28: return TEXT("face fargoth 2");
		case 29: return TEXT("space down 3");
		case 30: return TEXT("space up 3");
		case 31: return TEXT("ring row new");
		case 32: return TEXT("ring new down");
		case 33: return TEXT("ring new up");
		default: return TEXT("state final");
		}
	}

	void RingQuestFail(FRingQuestTest& Test, const TCHAR* Step, const FString& Detail, UWorld* World,
		const TSharedPtr<SMwWindow>& Window)
	{
		UE_LOG(LogMw, Error, TEXT("ring_quest_test %s: FAIL %s | %s"), Step, *Detail,
			*TalkInputInputState(World, Window));
		if (Test.Failed.IsEmpty())
		{
			Test.Failed = Step;
		}
	}

	void RingQuestPass(const TCHAR* Step, const FString& Detail)
	{
		UE_LOG(LogMw, Display, TEXT("ring_quest_test %s: PASS %s"), Step, *Detail);
	}

	bool RingQuestFinish(FRingQuestTest& Test)
	{
		if (Test.Failed.IsEmpty())
		{
			UE_LOG(LogMw, Display, TEXT("ring_quest_test: PASS"));
		}
		else
		{
			UE_LOG(LogMw, Error, TEXT("ring_quest_test: FAIL %s"), *Test.Failed);
		}
		if (Test.bQuit)
		{
			const bool bFailed = !Test.Failed.IsEmpty();
			FPlatformMisc::RequestExitWithStatus(bFailed, bFailed ? 1 : 0);
		}
		return false;
	}

	/* The pawn stands in front of a reference of the cell and looks at it: the same trace mw.talk_input_test
	   asks of a person, here asked of a container (the box of the barrel is what the ray stops at). */
	bool RingQuestFace(UWorld* World, UPrimitiveComponent* Target)
	{
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		if (PC == nullptr || Pawn == nullptr || Target == nullptr)
		{
			return false;
		}
		const FVector To = Target->Bounds.Origin;
		const FVector Offsets[] = {
			FVector(0.0, -120.0, 0.0), FVector(120.0, 0.0, 0.0), FVector(0.0, 120.0, 0.0),
			FVector(-120.0, 0.0, 0.0), FVector(85.0, -85.0, 0.0), FVector(-85.0, -85.0, 0.0),
			FVector(85.0, 85.0, 0.0), FVector(-85.0, 85.0, 0.0),
			FVector(0.0, -200.0, 0.0), FVector(200.0, 0.0, 0.0),
		};
		const float HalfHeight = static_cast<float>(AMwWalkPawn::CapsuleHalfHeightCmDefault());
		for (const FVector& Off : Offsets)
		{
			const FVector Stand = To + Off;
			FVector GroundZ = Stand;
			FHitResult Ground;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(MwRingQuest), false, Pawn);
			if (World->LineTraceSingleByChannel(Ground, Stand + FVector(0.0, 0.0, 200.0),
				Stand - FVector(0.0, 0.0, 400.0), ECC_Visibility, Params))
			{
				GroundZ = Ground.Location;
			}
			const FVector Feet = GroundZ + FVector(0.0, 0.0, HalfHeight);
			Pawn->SetActorLocation(Feet, false, nullptr, ETeleportType::TeleportPhysics);
			const FVector Eye = Feet + FVector(0.0, 0.0, static_cast<float>(AMwWalkPawn::EyeAboveCentreCm()));
			const FVector Dir = (To - Eye).GetSafeNormal();
			PC->SetControlRotation(Dir.Rotation());
			const FMwLookTarget Hit = MwTraceActivatable(World, Eye, Dir, Pawn);
			if (Hit.Component() == Target || Hit.Activatable.Get() == Target)
			{
				UE_LOG(LogMw, Display, TEXT("ring_quest_test: the pawn stands at %s and looks at %s"),
					*Feet.ToString(), *Target->GetName());
				return true;
			}
		}
		return false;
	}

	// The text of the last answer of the history, the runs joined.
	// The last thing the window shows as said by the non-player character. The answer of a topic has the kind
	// Answer, the reply to a Choice the kind Choice (FMwDialogueSession::Choose).
	FString RingQuestLastAnswer(const FMwDialogueView& View)
	{
		for (int32 I = View.History.Num() - 1; I >= 0; --I)
		{
			if (View.History[I].Kind != FMwDialogueEntry::EKind::Answer
				&& View.History[I].Kind != FMwDialogueEntry::EKind::Choice)
			{
				continue;
			}
			FString Text;
			for (const FMwDialogueRun& Run : View.History[I].Runs)
			{
				Text += Run.Text;
			}
			return Text;
		}
		return FString();
	}

	/* The text of one INFO of the store, cut at the first '%' of its %variables: the window shows the text with
	   the names of the player and of the NPC put in (fixDefinesDialog), so the part before the first define is
	   what both the reference and the window say. */
	FString RingQuestInfoText(const MwDialogue::FStore* Store, const TCHAR* InfoId)
	{
		if (Store == nullptr)
		{
			return FString();
		}
		for (const FString& Key : Store->Order)
		{
			const MwDialogue::FDialogue* Topic = Store->Topics.Find(Key);
			if (Topic == nullptr)
			{
				continue;
			}
			for (const MwDialogue::FInfo& Info : Topic->Infos)
			{
				if (Info.Id == InfoId)
				{
					FString Text = Info.Text;
					int32 Percent = INDEX_NONE;
					if (Text.FindChar(TEXT('%'), Percent) && Percent > 0)
					{
						Text = Text.Left(Percent);
					}
					return Text.TrimStartAndEnd();
				}
			}
		}
		return FString();
	}

	// The controller of the window is the session of the game (UI/MwDialogueWindow.h keeps it as the interface).
	static const FMwDialogueSession* SessionOf(const TSharedPtr<IMwDialogueController>& Controller)
	{
		return Controller.IsValid() ? StaticCastSharedPtr<FMwDialogueSession>(Controller).Get() : nullptr;
	}

	// The dialogue store of the load order, for the text of an INFO.
	static const MwDialogue::FStore* QuestStore(UMwWorldState* State, const FMwContent& Content)
	{
		FString Error;
		return State->DialogueStore(Content, Error);
	}

	/* What the state of the world holds for the local `state` of the reference of fargoth - the value the filter
	   of a conversation reads for Function_Local. Step 25 portion 4d: a failure says what the state says. */
	FString RingQuestStateLocal(UMwWorldState* State)
	{
		const TMap<FString, double>* Locals = State->ScriptLocals(TEXT("fargoth"));
		return Locals == nullptr ? FString(TEXT("fargoth holds no locals at all"))
									 : FString::Printf(TEXT("the state of the world holds state=%.0f for fargoth"),
													  Locals->FindRef(TEXT("state")));
	}

	// The row of the topic "ring" in the list of the window, or INDEX_NONE when it is not there.
	int32 RingQuestTopicRow(const TSharedPtr<FMwUiDialogueWindow>& Dialogue)
	{
		for (int32 I = 0; I < Dialogue->TopicCount(); ++I)
		{
			if (Dialogue->TopicAt(I).Equals(RingQuestTopic, ESearchCase::IgnoreCase))
			{
				return I;
			}
		}
		return INDEX_NONE;
	}

	/* What the answer to an asking of "ring" after the ring was handed over must be: INFO RingThankInfoId, whose
	   condition is Function_Local state == -1, and no button waiting. Empty when the window says exactly that;
	   otherwise the reason, with what the state of the world holds for the local the filter reads. */
	FString RingQuestThankAnswer(const TSharedPtr<FMwUiDialogueWindow>& Dialogue, UMwWorldState* State,
								 const FMwContent& Content)
	{
		const FString Want = RingQuestInfoText(QuestStore(State, Content), RingThankInfoId);
		const FString Got = RingQuestLastAnswer(Dialogue->ControllerRef()->View());
		FString What;
		if (Want.IsEmpty() || !Got.StartsWith(Want.Left(24)))
		{
			What += FString::Printf(TEXT("the answer is not INFO %s (got \"%s\", the reference \"%s\"); "),
				RingThankInfoId, *Got.Left(80), *Want.Left(80));
		}
		if (Dialogue->ChoiceCount() != 0)
		{
			const TArray<FMwDialogueChoice>& Buttons = Dialogue->ControllerRef()->View().Choices;
			What += FString::Printf(TEXT("the reply still offers %d buttons, the first \"%s\"; "),
				Dialogue->ChoiceCount(), Buttons.Num() > 0 ? *Buttons[0].Text : TEXT("?"));
		}
		if (!What.IsEmpty())
		{
			What += RingQuestStateLocal(State) + TEXT("; ");
		}
		return What;
	}

	bool RingQuestStep(FRingQuestTest& Test)
	{
		UWorld* World = GameWorld();
		const AMwGameMode* Mode = World ? Cast<AMwGameMode>(World->GetAuthGameMode()) : nullptr;
		UMwWorldSubsystem* Loader = World ? World->GetSubsystem<UMwWorldSubsystem>() : nullptr;
		if (!World || !Mode || !Mode->IsSceneReady() || !Loader || !Loader->IsIdle())
		{
			if (--Test.Frames > 0)
			{
				return true;
			}
			RingQuestFail(Test, TEXT("world"), TEXT("the scene and the loader did not come ready"), World, nullptr);
			return RingQuestFinish(Test);
		}
		if (Test.Settle > 0)
		{
			--Test.Settle;
			return true;
		}
		if (Test.WaitFrames > 0)
		{
			--Test.WaitFrames;
			return true;
		}
		UMwWorldState* State = UMwWorldState::Get(World);
		UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
		const UMwGameInstance* Game = World->GetGameInstance<UMwGameInstance>();
		if (State == nullptr || Ui == nullptr || Game == nullptr || !Game->Content.IsValid())
		{
			RingQuestFail(Test, RingQuestStepName(Test.Step), TEXT("no world state, no interface or no records"),
				World, nullptr);
			return RingQuestFinish(Test);
		}
		const TSharedPtr<FMwUiDialogueWindow> Dialogue = Ui->DialogueWindow();
		const TSharedPtr<SMwWindow> Frame = Dialogue.IsValid() ? Dialogue->Widget() : nullptr;
		const TSharedPtr<SMwWindow> Container = Ui->ContainerWindowWidget();
		FMwUiItemWindows& Windows = Ui->ItemWindows();
		const TCHAR* Name = RingQuestStepName(Test.Step);

		switch (Test.Step)
		{
		case 0:
		{
			Test.Barrel = MwFindActivatable(World, RingCellKey, RingBarrelRef);
			Test.Fargoth = TalkInputFindActor(World, TEXT("fargoth"));
			if (Test.Barrel.Get() == nullptr)
			{
				RingQuestFail(Test, Name, FString::Printf(TEXT("no built container %u of %s"), RingBarrelRef,
					RingCellKey), World, nullptr);
				return RingQuestFinish(Test);
			}
			if (Test.Fargoth.Get() == nullptr)
			{
				RingQuestFail(Test, Name, TEXT("no built actor of fargoth"), World, nullptr);
				return RingQuestFinish(Test);
			}
			// The state before the quest: the disposition of the two people and the index of the journal.
			const MwDialogue::FNpcBrief FargothBrief = MwDialogue::ParseNpcBrief(
				*Game->Content->NpcRecords.Find(TEXT("fargoth")));
			const MwDialogue::FNpcBrief ArrilleBrief = MwDialogue::ParseNpcBrief(
				*Game->Content->NpcRecords.Find(TEXT("arrille")));
			Test.FargothStart = State->NpcDisposition(TEXT("fargoth"), FargothBrief);
			Test.ArrilleStart = State->NpcDisposition(TEXT("arrille"), ArrilleBrief);
			if (QuestStore(State, *Game->Content) == nullptr
				|| Game->Content->NpcRecords.Find(TEXT("fargoth")) == nullptr
				|| Game->Content->NpcRecords.Find(TEXT("arrille")) == nullptr)
			{
				RingQuestFail(Test, Name, TEXT("no dialogue store or no NPC_ record of fargoth / arrille"), World,
					nullptr);
				return RingQuestFinish(Test);
			}
			RingQuestPass(Name, FString::Printf(TEXT("%s built, fargoth built, fargoth %d, arrille %d, journal %d, "
				"the player carries %d of the ring"), *Test.Barrel->Describe(), Test.FargothStart, Test.ArrilleStart,
				State->JournalIndex(RingQuestJournal), State->Count(RingId)));
			break;
		}
		case 1: // face the barrel
		{
			if (!RingQuestFace(World, Test.Barrel.Get()))
			{
				RingQuestFail(Test, Name, TEXT("the look ray of the pawn does not reach the barrel"), World,
					nullptr);
				return RingQuestFinish(Test);
			}
			Test.Settle = RingQuestSettleFrames;
			RingQuestPass(Name, TEXT("the pawn looks at the barrel of the ring"));
			break;
		}
		case 2:
		{
			const bool bSent = TalkInputKey(EKeys::SpaceBar, true);
			RingQuestPass(Name, FString::Printf(TEXT("SpaceBar down sent through Slate, handled=%d"), bSent ? 1 : 0));
			break;
		}
		case 3:
		{
			const bool bSent = TalkInputKey(EKeys::SpaceBar, false);
			if (!Container.IsValid())
			{
				RingQuestFail(Test, Name, FString::Printf(TEXT("SpaceBar up sent (handled=%d) and no container window "
					"is open"), bSent ? 1 : 0), World, Container);
				return RingQuestFinish(Test);
			}
			RingQuestPass(Name, TEXT("the Space key opened the container window"));
			break;
		}
		case 4:
		{
			if (!Windows.ContainerCellCenter(RingId, Test.ClickPoint))
			{
				RingQuestFail(Test, Name, FString::Printf(TEXT("the grid of the container holds no %s"), RingId),
					World, Container);
				return RingQuestFinish(Test);
			}
			Test.ClickPoint = TalkInputScreenPoint(Container, Test.ClickPoint);
			RingQuestPass(Name, FString::Printf(TEXT("the cell of %s at %.0f,%.0f; under it: %s"), RingId,
				Test.ClickPoint.X, Test.ClickPoint.Y, *TalkInputHitPath(Test.ClickPoint)));
			break;
		}
		case 5:
		{
			const bool bDown = TalkInputPointer(World, Container, Test.ClickPoint, true);
			RingQuestPass(Name, FString::Printf(TEXT("mouse down at %.0f,%.0f sent, handled=%d"),
				Test.ClickPoint.X, Test.ClickPoint.Y, bDown ? 1 : 0));
			break;
		}
		case 6:
		{
			const bool bUp = TalkInputPointer(World, Container, Test.ClickPoint, false);
			if (State->Count(RingId) <= 0)
			{
				RingQuestFail(Test, Name, FString::Printf(TEXT("mouse up sent (handled=%d) and the player still has "
					"no %s"), bUp ? 1 : 0, RingId), World, Container);
				return RingQuestFinish(Test);
			}
			RingQuestPass(Name, FString::Printf(TEXT("the click took the ring: the player carries %d"),
				State->Count(RingId)));
			break;
		}
		case 7:
		{
			if (!Windows.ContainerCloseButtonCenter(Test.ClickPoint))
			{
				RingQuestFail(Test, Name, TEXT("the container window has no Close button"), World, Container);
				return RingQuestFinish(Test);
			}
			Test.ClickPoint = TalkInputScreenPoint(Container, Test.ClickPoint);
			RingQuestPass(Name, FString::Printf(TEXT("the Close button at %.0f,%.0f"), Test.ClickPoint.X,
				Test.ClickPoint.Y));
			break;
		}
		case 8:
		{
			TalkInputPointer(World, Container, Test.ClickPoint, true);
			RingQuestPass(Name, TEXT("mouse down on Close sent"));
			break;
		}
		case 9:
		{
			const bool bUp = TalkInputPointer(World, Container, Test.ClickPoint, false);
			if (Ui->ContainerWindowWidget().IsValid())
			{
				RingQuestFail(Test, Name, FString::Printf(TEXT("mouse up sent (handled=%d) and the container window "
					"is still open"), bUp ? 1 : 0), World, Container);
				return RingQuestFinish(Test);
			}
			RingQuestPass(Name, TEXT("the click closed the container window"));
			break;
		}
		case 10:
		{
			if (!TalkInputFace(World, Test.Fargoth.Get()))
			{
				RingQuestFail(Test, Name, TEXT("the pawn cannot be put in front of fargoth"), World, nullptr);
				return RingQuestFinish(Test);
			}
			Test.Settle = RingQuestSettleFrames;
			RingQuestPass(Name, TEXT("the pawn looks at fargoth"));
			break;
		}
		case 11:
		{
			const bool bSent = TalkInputKey(EKeys::SpaceBar, true);
			RingQuestPass(Name, FString::Printf(TEXT("SpaceBar down sent through Slate, handled=%d"), bSent ? 1 : 0));
			break;
		}
		case 12:
		{
			const bool bSent = TalkInputKey(EKeys::SpaceBar, false);
			if (!Ui->IsDialogueOpen() || !Dialogue.IsValid())
			{
				RingQuestFail(Test, Name, FString::Printf(TEXT("SpaceBar up sent (handled=%d) and the conversation "
					"did not open"), bSent ? 1 : 0), World, Frame);
				return RingQuestFinish(Test);
			}
			const FMwDialogueView& View = Dialogue->ControllerRef()->View();
			RingQuestPass(Name, FString::Printf(TEXT("the Space key opened the conversation: %d entries, %d topics, "
				"%d buttons"), View.History.Num(), View.Topics.Num(), Dialogue->ChoiceCount()));
			break;
		}
		case 13:
		{
			int32 Row = INDEX_NONE;
			for (int32 I = 0; I < Dialogue->TopicCount(); ++I)
			{
				if (Dialogue->TopicAt(I).Equals(RingQuestTopic, ESearchCase::IgnoreCase))
				{
					Row = I;
					break;
				}
			}
			if (Row == INDEX_NONE || !Dialogue->TopicButtonCenter(Row, Test.ClickPoint))
			{
				RingQuestFail(Test, Name, FString::Printf(TEXT("the topic list has no visible row %s (%d topics)"),
					RingQuestTopic, Dialogue->TopicCount()), World, Frame);
				return RingQuestFinish(Test);
			}
			Test.ClickPoint = TalkInputScreenPoint(Frame, Test.ClickPoint);
			RingQuestPass(Name, FString::Printf(TEXT("the row %s at %.0f,%.0f; under it: %s"), RingQuestTopic,
				Test.ClickPoint.X, Test.ClickPoint.Y, *TalkInputHitPath(Test.ClickPoint)));
			break;
		}
		case 14:
		{
			TalkInputPointer(World, Frame, Test.ClickPoint, true);
			RingQuestPass(Name, TEXT("mouse down on the topic sent"));
			break;
		}
		case 15:
		{
			const bool bUp = TalkInputPointer(World, Frame, Test.ClickPoint, false);
			const FMwDialogueView& View = Dialogue->ControllerRef()->View();
			const FString Want = RingQuestInfoText(QuestStore(State, *Game->Content), RingAskInfoId);
			const FString Got = RingQuestLastAnswer(View);
			if (Want.IsEmpty() || !Got.StartsWith(Want.Left(24)))
			{
				RingQuestFail(Test, Name, FString::Printf(TEXT("mouse up sent (handled=%d) and the answer is not the "
					"INFO %s of the reference: got \"%s\", the reference says \"%s\""), bUp ? 1 : 0,
					RingAskInfoId, *Got.Left(80), *Want.Left(80)), World, Frame);
				return RingQuestFinish(Test);
			}
			if (Dialogue->ChoiceCount() < 2 || State->JournalIndex(RingQuestJournal) != 10)
			{
				RingQuestFail(Test, Name, FString::Printf(TEXT("the reply offered %d choices and the journal stands at "
					"%d"), Dialogue->ChoiceCount(), State->JournalIndex(RingQuestJournal)), World, Frame);
				return RingQuestFinish(Test);
			}
			RingQuestPass(Name, FString::Printf(TEXT("the answer of INFO %s: \"%s...\", the journal is at 10, %d "
				"buttons"), RingAskInfoId, *Got.Left(40), Dialogue->ChoiceCount()));
			break;
		}
		case 16:
		{
			// The second button of the answer: "Yes, I found it! Here take it." (choice 2 of the INFO).
			if (!Dialogue->ChoiceButtonCenter(1, Test.ClickPoint))
			{
				RingQuestFail(Test, Name, TEXT("the answer has no second button to click"), World, Frame);
				return RingQuestFinish(Test);
			}
			Test.ClickPoint = TalkInputScreenPoint(Frame, Test.ClickPoint);
			RingQuestPass(Name, FString::Printf(TEXT("the choice at %.0f,%.0f; under it: %s"), Test.ClickPoint.X,
				Test.ClickPoint.Y, *TalkInputHitPath(Test.ClickPoint)));
			break;
		}
		case 17:
		{
			TalkInputPointer(World, Frame, Test.ClickPoint, true);
			RingQuestPass(Name, TEXT("mouse down on the choice sent"));
			break;
		}
		case 18:
		{
			const bool bUp = TalkInputPointer(World, Frame, Test.ClickPoint, false);
			RingQuestPass(Name, FString::Printf(TEXT("mouse up on the choice sent, handled=%d"), bUp ? 1 : 0));
			// The window reads the view on its own tick: the answer and what the script wrote are looked at a
			// settled frame later.
			Test.Settle = RingQuestSettleFrames;
			break;
		}
		case 19:
		{
			const FString Want = RingQuestInfoText(QuestStore(State, *Game->Content), RingGiveInfoId);
			const FString Got = RingQuestLastAnswer(Dialogue->ControllerRef()->View());
			const int32 Journal = State->JournalIndex(RingQuestJournal);
			const int32 PlayerRing = State->Count(RingId);
			const int32 FargothRing = State->NpcCount(TEXT("fargoth"), RingId);
			const MwDialogue::FNpcBrief FargothBrief = MwDialogue::ParseNpcBrief(
				*Game->Content->NpcRecords.Find(TEXT("fargoth")));
			const MwDialogue::FNpcBrief ArrilleBrief = MwDialogue::ParseNpcBrief(
				*Game->Content->NpcRecords.Find(TEXT("arrille")));
			const int32 FargothNow = State->NpcDisposition(TEXT("fargoth"), FargothBrief);
			const int32 ArrilleNow = State->NpcDisposition(TEXT("arrille"), ArrilleBrief);
			const TMap<FString, double>* Locals = State->ScriptLocals(TEXT("fargoth"));
			const double StateLocal = Locals != nullptr ? Locals->FindRef(TEXT("state")) : -999.0;
			FString Messages = TEXT("nothing");
			if (const FMwDialogueSession* Session = SessionOf(Dialogue->ControllerRef()))
			{
				Messages = FString::Join(Session->ScriptMessages(), TEXT(" | "));
			}
			FString What;
			if (Want.IsEmpty() || !Got.StartsWith(Want.Left(24)))
			{
				What += FString::Printf(TEXT("the answer is not INFO %s (got \"%s\", the reference \"%s\"); "),
					RingGiveInfoId, *Got.Left(60), *Want.Left(60));
			}
			if (PlayerRing != 0)
			{
				What += FString::Printf(TEXT("the player still carries %d of the ring; "), PlayerRing);
			}
			if (FargothRing <= 0)
			{
				What += FString::Printf(TEXT("fargoth holds %d of it; "), FargothRing);
			}
			if (Journal != 100)
			{
				What += FString::Printf(TEXT("the journal stands at %d, not 100; "), Journal);
			}
			if (FargothNow != Test.FargothStart + 50 || ArrilleNow != Test.ArrilleStart + 40)
			{
				What += FString::Printf(TEXT("the disposition is %d and %d, not %d and %d; "), FargothNow,
					ArrilleNow, Test.FargothStart + 50, Test.ArrilleStart + 40);
			}
			if (FMath::Abs(StateLocal - (-1.0)) > 1e-6)
			{
				What += FString::Printf(TEXT("the local state of fargoth is %.0f, not -1; "), StateLocal);
			}
			if (!Messages.Contains(TEXT("removed from your inventory")) || !Messages.Contains(TEXT("journal")))
			{
				What += FString::Printf(TEXT("the world said \"%s\"; "), *Messages);
			}
			if (!What.IsEmpty())
			{
				RingQuestFail(Test, Name, FString::Printf(TEXT("the choice was clicked: %s"), *What),
					World, Frame);
				return RingQuestFinish(Test);
			}
			RingQuestPass(Name, FString::Printf(TEXT("INFO %s ran: the ring is with fargoth (%d), the journal is at "
				"%d, fargoth %d->%d, arrille %d->%d, state %.0f, the world said \"%s\""), RingGiveInfoId,
				FargothRing, Journal, Test.FargothStart, FargothNow, Test.ArrilleStart, ArrilleNow, StateLocal,
				*Messages));
			break;
		}
		case 20:
		{
			const int32 Row = RingQuestTopicRow(Dialogue);
			if (Row == INDEX_NONE || !Dialogue->TopicButtonCenter(Row, Test.ClickPoint))
			{
				RingQuestFail(Test, Name, FString::Printf(TEXT("the topic list has no visible row %s (%d topics); %s"),
					RingQuestTopic, Dialogue->TopicCount(), *RingQuestStateLocal(State)), World, Frame);
				return RingQuestFinish(Test);
			}
			Test.ClickPoint = TalkInputScreenPoint(Frame, Test.ClickPoint);
			RingQuestPass(Name, FString::Printf(TEXT("the row %s at %.0f,%.0f; under it: %s"), RingQuestTopic,
				Test.ClickPoint.X, Test.ClickPoint.Y, *TalkInputHitPath(Test.ClickPoint)));
			break;
		}
		case 21:
		{
			TalkInputPointer(World, Frame, Test.ClickPoint, true);
			RingQuestPass(Name, TEXT("mouse down on the topic sent"));
			break;
		}
		case 22:
		{
			const bool bUp = TalkInputPointer(World, Frame, Test.ClickPoint, false);
			const FString What = RingQuestThankAnswer(Dialogue, State, *Game->Content);
			if (!What.IsEmpty())
			{
				RingQuestFail(Test, Name, FString::Printf(TEXT("mouse up sent (handled=%d) and \"ring\" asked again "
					"in the same conversation: %s"), bUp ? 1 : 0, *What), World, Frame);
				return RingQuestFinish(Test);
			}
			RingQuestPass(Name, FString::Printf(TEXT("INFO %s again, no button waits; %s"), RingThankInfoId,
				*RingQuestStateLocal(State)));
			break;
		}
		case 23:
		{
			const double StateLocal = State->ScriptLocals(TEXT("fargoth")) != nullptr
											? State->ScriptLocals(TEXT("fargoth"))->FindRef(TEXT("state"))
											: -999.0;
				if (FMath::Abs(StateLocal - (-1.0)) > 1e-6)
				{
					RingQuestFail(Test, Name, FString::Printf(TEXT("%s, not -1"), *RingQuestStateLocal(State)),
						World, Frame);
					return RingQuestFinish(Test);
				}
				RingQuestPass(Name, RingQuestStateLocal(State));
				break;
			}
		case 24:
		{
			if (!Dialogue->GoodbyeButtonCenter(Test.ClickPoint))
			{
				RingQuestFail(Test, Name, TEXT("the window has no Goodbye button to click"), World, Frame);
				return RingQuestFinish(Test);
			}
			Test.ClickPoint = TalkInputScreenPoint(Frame, Test.ClickPoint);
			RingQuestPass(Name, FString::Printf(TEXT("the Goodbye button at %.0f,%.0f"), Test.ClickPoint.X,
				Test.ClickPoint.Y));
			break;
		}
		case 25:
		{
			TalkInputPointer(World, Frame, Test.ClickPoint, true);
			RingQuestPass(Name, TEXT("mouse down on Goodbye sent"));
			break;
		}
		case 26:
		{
			const bool bUp = TalkInputPointer(World, Frame, Test.ClickPoint, false);
			if (Ui->IsDialogueOpen())
			{
				RingQuestFail(Test, Name, FString::Printf(TEXT("mouse up sent (handled=%d) and the conversation is "
					"still open"), bUp ? 1 : 0), World, Frame);
				return RingQuestFinish(Test);
			}
			RingQuestPass(Name, FString::Printf(TEXT("the click closed the conversation; %s"),
				*RingQuestStateLocal(State)));
			// 2 s of frames: the frame scripts of the reference of Fargoth run over what the conversation wrote.
			Test.WaitFrames = 120;
			break;
		}
		case 27:
		{
			RingQuestPass(Name, FString::Printf(TEXT("120 frames went by; %s"), *RingQuestStateLocal(State)));
			break;
		}
		case 28:
		{
			if (!TalkInputFace(World, Test.Fargoth.Get()))
			{
				RingQuestFail(Test, Name, TEXT("the pawn cannot be put in front of fargoth again"), World, nullptr);
				return RingQuestFinish(Test);
			}
			Test.Settle = RingQuestSettleFrames;
			RingQuestPass(Name, TEXT("the pawn looks at fargoth again"));
			break;
		}
		case 29:
		{
			const bool bSent = TalkInputKey(EKeys::SpaceBar, true);
			RingQuestPass(Name, FString::Printf(TEXT("SpaceBar down sent through Slate, handled=%d"), bSent ? 1 : 0));
			break;
		}
		case 30:
		{
			const bool bSent = TalkInputKey(EKeys::SpaceBar, false);
			if (!Ui->IsDialogueOpen() || !Dialogue.IsValid())
			{
				RingQuestFail(Test, Name, FString::Printf(TEXT("SpaceBar up sent (handled=%d) and a new conversation "
					"did not open"), bSent ? 1 : 0), World, Frame);
				return RingQuestFinish(Test);
			}
			const FMwDialogueView& View = Dialogue->ControllerRef()->View();
			RingQuestPass(Name, FString::Printf(TEXT("the Space key opened a new conversation: %d entries, %d "
				"topics, %d buttons; %s"), View.History.Num(), View.Topics.Num(), Dialogue->ChoiceCount(),
				*RingQuestStateLocal(State)));
			break;
		}
		case 31:
		{
			const int32 Row = RingQuestTopicRow(Dialogue);
			if (Row == INDEX_NONE || !Dialogue->TopicButtonCenter(Row, Test.ClickPoint))
			{
				RingQuestFail(Test, Name, FString::Printf(TEXT("the new conversation has no visible row %s "
					"(%d topics); %s"), RingQuestTopic, Dialogue->TopicCount(), *RingQuestStateLocal(State)),
					World, Frame);
				return RingQuestFinish(Test);
			}
			Test.ClickPoint = TalkInputScreenPoint(Frame, Test.ClickPoint);
			RingQuestPass(Name, FString::Printf(TEXT("the row %s at %.0f,%.0f; under it: %s"), RingQuestTopic,
				Test.ClickPoint.X, Test.ClickPoint.Y, *TalkInputHitPath(Test.ClickPoint)));
			break;
		}
		case 32:
		{
			TalkInputPointer(World, Frame, Test.ClickPoint, true);
			RingQuestPass(Name, TEXT("mouse down on the topic of the new conversation sent"));
			break;
		}
		case 33:
		{
			const bool bUp = TalkInputPointer(World, Frame, Test.ClickPoint, false);
			const FString What = RingQuestThankAnswer(Dialogue, State, *Game->Content);
			if (!What.IsEmpty())
			{
				RingQuestFail(Test, Name, FString::Printf(TEXT("mouse up sent (handled=%d) and \"ring\" asked in the "
					"new conversation: %s"), bUp ? 1 : 0, *What), World, Frame);
				return RingQuestFinish(Test);
			}
			RingQuestPass(Name, FString::Printf(TEXT("INFO %s in the new conversation too, no button waits; %s"),
				RingThankInfoId, *RingQuestStateLocal(State)));
			break;
		}
		default:
		{
			const double StateLocal = State->ScriptLocals(TEXT("fargoth")) != nullptr
											? State->ScriptLocals(TEXT("fargoth"))->FindRef(TEXT("state"))
											: -999.0;
			if (FMath::Abs(StateLocal - (-1.0)) > 1e-6)
			{
				RingQuestFail(Test, Name, FString::Printf(TEXT("%s, not -1"), *RingQuestStateLocal(State)),
					World, nullptr);
				return RingQuestFinish(Test);
			}
			RingQuestPass(Name, FString::Printf(TEXT("the local of fargoth is still -1 after the two "
				"conversations: %s"), *RingQuestStateLocal(State)));
			return RingQuestFinish(Test);
		}
		}

		++Test.Step;
		Test.Settle = RingQuestSettleFrames;
		return true;
	}
}

namespace
{
	/* Runtime step 25 portion 4: `mw.script_test` - the object scripts of the game, checked with the input of a
	   player (decision 6 of docs/design/2026-10-23-runtime-step25-object-scripts-design.md). Every step logs PASS
	   or FAIL, the run ends with one line, and with 'quit' the process leaves 1 on a failure. The steps:

	   flag      the world state holds the flag `CharGenDisable` left on its barriers, and the loaded cells hold 22
	             references of that record that run a script;
	   barrier   the capsule of the pawn goes through the place one of those references was written at;
	   rock on   an instance of a shared model that is built (a bitter coast rock): the capsule sweep through its
	             place is stopped by an instanced group;
	   rock off  `Disable` over that record hides instances of it and the same sweep is clear;
	   main      `Main` runs: ScriptRunning of it is 1 and Random100 changes over the frames;
	   stump     the tree stump of the MS_Lookout quest: with the journal at 20 and fargothwalk at 2 the Space key
	             reaches the script (decision 3), the script writes the journal to 40 and its `Activate` opens the
	             container, which the Escape key closes; with the journal at 10 the Space key opens the container
	             and the journal stays at 10;
	   far cell  the pawn is put four cells away and the cells that load there leave the instances of the disabled
	             record out - a cell built after the Disable honours the flag;
	   rock on2  `Enable` gives the instances back: no hidden instance is left and the sweep is stopped again;
	   lantern   step 26: a reference that was hidden when its cell was built (the lantern of the boats, disabled by
	             the chain of character creation before the game starts) is enabled, and its script runs again: over
	             five seconds its y angle leaves the angle the record wrote;
	   summary   the 10 s line of the script time exists and said errors=0 (decision 6).

	   "The pawn can walk through it" is asked as a sweep of the pawn's own capsule, not as a move of the pawn: a
	   move would need the movement component, a floor and a second of frames to answer the same question, and the
	   answer the test wants is whether anything blocks that shape at that place. */

	const TCHAR* ScriptTestBarrierId = TEXT("chargencollision - extra");
	const TCHAR* ScriptTestRockId = TEXT("terrain_rock_bc_14");
	const TCHAR* ScriptTestStumpId = TEXT("flora_treestump_unique");
	const TCHAR* ScriptTestJournal = TEXT("MS_Lookout");
	/* Portion 4c: the record of the boats that runs Sound_Boat_Creak, and a swaying sign that runs SignRotate -
	   2 degrees a second, in a cell the scripts see as active, so its script runs and turns the instance without
	   the pawn moving far. Step 26 portion 2: the sign of the boats is disabled by the chain of character creation
	   (CharGenClassNPC line 46), and the game starts after that chain, so the swing step takes a sign of Seyda Neen
	   that the chain leaves alone: of the references that run SignRotate in the cells of the town, the two of
	   `furn_sign_inn_arrille` stand closest to the start of config/start_after_chargen.json (2012 and 2534 units,
	   647 units apart), so the pawn stands between them and both are inside the 2000 units SignRotate asks for.
	   The disabled lantern stays in the test as the other half: `chargen_lantern_03_sway` is a reference that was
	   hidden when its cell was built, and its step is about its script coming back with the `Enable`. */
	const TCHAR* ScriptTestBoatId = TEXT("sound_boat_creak00");
	const TCHAR* ScriptTestSignId = TEXT("furn_sign_inn_arrille");
	const TCHAR* ScriptTestLanternId = TEXT("chargen_lantern_03_sway");
	// Five seconds: the cycle of SignRotate is four (1 s of +2, 2 s of -2, 1 s of +2, then the reset).
	constexpr int32 ScriptTestSignFrames = 300;
	// Five cells away, in the sea west of the starting cell: the ESM places 9 instances of the rock there, so the
	// cells built after the flag have something for the flag to hide. (-6,-8), first picked, holds none of them.
	const FIntPoint ScriptTestFarCell(-7, -7);
	constexpr int32 ScriptTestSettleFrames = 4;
	constexpr int32 ScriptTestStepFrames = 1200;

	struct FScriptTest
	{
		bool bQuit = false;
		int32 Step = 0;
		int32 Frames = ScriptTestStepFrames;
		int32 Settle = 0;
		FString Failed;
		// The place of the rock instance the sweep goes through, and the counts the flag left behind.
		FVector RockPlace = FVector::ZeroVector;
		TWeakObjectPtr<UPrimitiveComponent> RockGroup;
		int32 HiddenOff = 0;
		int32 HiddenFar = 0;
		// How many instances stopped the capsule sweep at the rock place, before and after the flag.
		int32 RockHits = 0;
		// Random100 when the `main` step started.
		double RandomStart = 0.0;
		/* Portion 4c: the swinging sign. Its starting angle (the cell record, what GetStartingAngle answers), the
		   angle it had when the step started, the frames it is watched over, and the two things the watch has to
		   have seen: the sign away from its starting angle (Rotate) and back on it (SetAngle). */
		double SignStart = 0.0;
		double SignRecord = 0.0;
		int32 SignFrames = 0;
		bool SignMoved = false;
		bool SignBack = false;
		/* Step 26 portion 2: the lantern that was hidden when its cell was built. The step enables it and watches
		   the same thing the sign is watched over: the angle leaving the angle the record wrote. */
		double LanternStart = 0.0;
		double LanternRecord = 0.0;
		int32 LanternFrames = 0;
		bool LanternMoved = false;
		int32 LanternHiddenBefore = 0;
	};

	const TCHAR* ScriptTestStepName(int32 Step)
	{
		switch (Step)
		{
		case 0: return TEXT("world");
		case 1: return TEXT("flag");
		case 2: return TEXT("barriers");
		case 3: return TEXT("barrier walk");
		case 4: return TEXT("rock on");
		case 5: return TEXT("rock off");
		case 6: return TEXT("main running");
		case 7: return TEXT("main random");
		case 8: return TEXT("boat creak");
		case 9: return TEXT("sign pre");
		case 10: return TEXT("sign swing");
		case 11: return TEXT("stump 10 pre");
		case 12: return TEXT("stump 1 space down");
		case 13: return TEXT("stump 1 space up");
		case 14: return TEXT("stump 1 check");
		case 15: return TEXT("stump 1 esc down");
		case 16: return TEXT("stump 1 esc up");
		case 17: return TEXT("stump 1 esc 2 down");
		case 18: return TEXT("stump 1 esc 2 up");
		case 19: return TEXT("stump 20 pre");
		case 20: return TEXT("stump 2 space down");
		case 21: return TEXT("stump 2 space up");
		case 22: return TEXT("stump 2 check");
		case 23: return TEXT("stump 2 esc down");
		case 24: return TEXT("stump 2 esc up");
		case 25: return TEXT("stump 2 esc 2 down");
		case 26: return TEXT("stump 2 esc 2 up");
		case 27: return TEXT("rock on 2");
		case 28: return TEXT("lantern pre");
		case 29: return TEXT("lantern swing");
		case 30: return TEXT("far cell");
		case 31: return TEXT("far cell built");
		case 32: return TEXT("boat off");
		default: return TEXT("summary");
		}
	}

	void ScriptTestPass(const TCHAR* Step, const FString& Detail)
	{
		UE_LOG(LogMw, Display, TEXT("script_test %s: PASS %s"), Step, *Detail);
	}

	void ScriptTestFail(FScriptTest& Test, const TCHAR* Step, const FString& Detail, UWorld* World)
	{
		UE_LOG(LogMw, Error, TEXT("script_test %s: FAIL %s | %s"), Step, *Detail,
			*TalkInputInputState(World, nullptr));
		if (Test.Failed.IsEmpty())
		{
			Test.Failed = Step;
		}
	}

	bool ScriptTestFinish(FScriptTest& Test)
	{
		if (Test.Failed.IsEmpty())
		{
			UE_LOG(LogMw, Display, TEXT("script_test: PASS"));
		}
		else
		{
			UE_LOG(LogMw, Error, TEXT("script_test: FAIL %s"), *Test.Failed);
		}
		if (Test.bQuit)
		{
			const bool bFailed = !Test.Failed.IsEmpty();
			FPlatformMisc::RequestExitWithStatus(bFailed, bFailed ? 1 : 0);
		}
		return false;
	}

	/* The sweep of the pawn's own capsule through that place, half a metre to each side: how many instances of one
	   mesh group stop it. The terrain is a plain component and is not what the flag takes away, and a neighbour of
	   another record stands in the same half metre, so the sweep is asked about the group that owns the instance
	   under test - the instance the flag takes out of that group is the hit that has to disappear. */
	int32 ScriptTestIsmSweep(UWorld* World, const FVector& Place, const UPrimitiveComponent* Only, FString& OutDetail)
	{
		const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		const UCapsuleComponent* Cap = Pawn ? Pawn->FindComponentByClass<UCapsuleComponent>() : nullptr;
		if (Cap == nullptr)
		{
			OutDetail = TEXT("no pawn capsule");
			return -1;
		}
		const float Radius = Cap->GetUnscaledCapsuleRadius();
		const float Half = Cap->GetUnscaledCapsuleHalfHeight();
		const FVector Start = Place + FVector(-250.0, 0.0, Half);
		const FVector End = Place + FVector(250.0, 0.0, Half);
		FCollisionQueryParams Params(SCENE_QUERY_STAT(MwScriptTest), false, Pawn);
		TArray<FHitResult> Hits;
		World->SweepMultiByChannel(Hits, Start, End, FQuat::Identity, ECC_Pawn,
			FCollisionShape::MakeCapsule(Radius, Half), Params);
		Hits.Sort([](const FHitResult& A, const FHitResult& B) { return A.Distance < B.Distance; });
		int32 N = 0;
		FString Nearest;
		for (const FHitResult& Hit : Hits)
		{
			const UPrimitiveComponent* Comp = Hit.GetComponent();
			if (Comp == nullptr || !Comp->IsA<UInstancedStaticMeshComponent>() || (Only != nullptr && Comp != Only))
			{
				continue;
			}
			++N;
			if (Nearest.IsEmpty())
			{
				Nearest = FString::Printf(TEXT("%s at %.0f cm"), *Comp->GetName(), Hit.Distance);
			}
		}
		OutDetail = N > 0 ? Nearest : FString::Printf(TEXT("%d hits, none of them an instance of that group"),
			Hits.Num());
		return N;
	}

	/* The pawn stands in front of the stump and looks at it: the same trace mw.talk_input_test asks of a person,
	   asked here of the box of a container. */
	bool ScriptTestFace(UWorld* World, UPrimitiveComponent* Target)
	{
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		if (PC == nullptr || Pawn == nullptr || Target == nullptr)
		{
			return false;
		}
		const FVector To = Target->Bounds.Origin;
		const FVector Offsets[] = {
			FVector(0.0, -120.0, 0.0), FVector(120.0, 0.0, 0.0), FVector(0.0, 120.0, 0.0),
			FVector(-120.0, 0.0, 0.0), FVector(85.0, -85.0, 0.0), FVector(-85.0, -85.0, 0.0),
			FVector(85.0, 85.0, 0.0), FVector(-85.0, 85.0, 0.0), FVector(0.0, -200.0, 0.0),
		};
		const float HalfHeight = static_cast<float>(AMwWalkPawn::CapsuleHalfHeightCmDefault());
		for (const FVector& Off : Offsets)
		{
			const FVector Stand = To + Off;
			FVector GroundZ = Stand;
			FHitResult Ground;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(MwScriptTest), false, Pawn);
			if (World->LineTraceSingleByChannel(Ground, Stand + FVector(0.0, 0.0, 200.0),
				Stand - FVector(0.0, 0.0, 400.0), ECC_Visibility, Params))
			{
				GroundZ = Ground.Location;
			}
			const FVector Feet = GroundZ + FVector(0.0, 0.0, HalfHeight);
			Pawn->SetActorLocation(Feet, false, nullptr, ETeleportType::TeleportPhysics);
			const FVector Eye = Feet + FVector(0.0, 0.0, static_cast<float>(AMwWalkPawn::EyeAboveCentreCm()));
			const FVector Dir = (To - Eye).GetSafeNormal();
			PC->SetControlRotation(Dir.Rotation());
			if (MwTraceActivatable(World, Eye, Dir, Pawn).Component() == Target)
			{
				UE_LOG(LogMw, Display, TEXT("script_test: the pawn stands at %s and looks at %s"),
					*Feet.ToString(), *Target->GetName());
				return true;
			}
		}
		return false;
	}

	/* Step 26 portion 2: the pawn goes to stand near a place - for a script that measures a distance to the player
	   (SignRotate returns beyond 2000 units) the pawn has to be within that distance, and a reference of shared
	   geometry has no component to stand in front of. The first of the places around it that has ground under the
   	 feet wins; the distance is answered so the step can say what the script sees. */
	bool ScriptTestStandNear(UWorld* World, const FVector& Target, FVector& OutFeet, FString& OutDetail)
	{
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		APawn* Pawn = PC ? PC->GetPawn() : nullptr;
		OutFeet = FVector::ZeroVector;
		OutDetail.Reset();
		if (Pawn == nullptr)
		{
			OutDetail = TEXT("no pawn to move");
			return false;
		}
		const FVector Offsets[] = {
			FVector(0.0, -600.0, 0.0), FVector(600.0, 0.0, 0.0), FVector(0.0, 600.0, 0.0),
			FVector(-600.0, 0.0, 0.0), FVector(420.0, -420.0, 0.0), FVector(-420.0, -420.0, 0.0),
			FVector(420.0, 420.0, 0.0), FVector(-420.0, 420.0, 0.0), FVector(0.0, -1200.0, 0.0),
			FVector(1200.0, 0.0, 0.0),
		};
		const float HalfHeight = static_cast<float>(AMwWalkPawn::CapsuleHalfHeightCmDefault());
		for (const FVector& Off : Offsets)
		{
			const FVector Stand = Target + Off;
			FHitResult Ground;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(MwScriptTest), false, Pawn);
			if (!World->LineTraceSingleByChannel(Ground, Stand + FVector(0.0, 0.0, 2000.0),
				Stand - FVector(0.0, 0.0, 2000.0), ECC_Visibility, Params))
			{
				continue;
			}
			OutFeet = Ground.Location + FVector(0.0, 0.0, HalfHeight);
			Pawn->SetActorLocation(OutFeet, false, nullptr, ETeleportType::TeleportPhysics);
			OutDetail = FString::Printf(TEXT("the pawn stands at %s, %.0f units from %s"), *OutFeet.ToString(),
				FVector::Dist(OutFeet, Target), *Target.ToString());
			UE_LOG(LogMw, Display, TEXT("script_test: %s"), *OutDetail);
			return true;
		}
		OutDetail = FString::Printf(TEXT("no ground under any of the %d places around %s"),
			static_cast<int32>(UE_ARRAY_COUNT(Offsets)), *Target.ToString());
		return false;
	}

	bool ScriptTestStep(FScriptTest& Test)
	{
		UWorld* World = GameWorld();
		const AMwGameMode* Mode = World ? Cast<AMwGameMode>(World->GetAuthGameMode()) : nullptr;
		UMwWorldSubsystem* Loader = World ? World->GetSubsystem<UMwWorldSubsystem>() : nullptr;
		if (!World || !Mode || !Mode->IsSceneReady() || !Loader || !Loader->IsIdle())
		{
			if (--Test.Frames > 0)
			{
				return true;
			}
			ScriptTestFail(Test, TEXT("world"), TEXT("the scene and the loader did not come ready"), World);
			return ScriptTestFinish(Test);
		}
		if (Test.Settle > 0)
		{
			--Test.Settle;
			return true;
		}
		UMwWorldState* State = UMwWorldState::Get(World);
		UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
		if (State == nullptr || Ui == nullptr)
		{
			ScriptTestFail(Test, ScriptTestStepName(Test.Step), TEXT("no world state or no interface"), World);
			return ScriptTestFinish(Test);
		}
		const TCHAR* Name = ScriptTestStepName(Test.Step);

		switch (Test.Step)
		{
		case 0:
			ScriptTestPass(Name, FString::Printf(TEXT("the scene is ready in %s"), *CurrentCellText(World)));
			break;
		case 1:
		{
			if (!State->IsDisabled(ScriptTestBarrierId))
			{
				ScriptTestFail(Test, Name, FString::Printf(TEXT("the world state does not hold the flag of %s: "
					"CharGenDisable did not run"), ScriptTestBarrierId), World);
				return ScriptTestFinish(Test);
			}
			ScriptTestPass(Name, FString::Printf(TEXT("the world state holds the flag of %s (%d records are "
				"disabled)"), ScriptTestBarrierId, State->DisabledRefs().Num()));
			break;
		}
		case 2:
		{
			const int32 Refs = Loader->CountScriptRefs(ScriptTestBarrierId);
			if (Refs != 22)
			{
				ScriptTestFail(Test, Name, FString::Printf(TEXT("the loaded cells hold %d references of %s that run "
					"a script, not 22"), Refs, ScriptTestBarrierId), World);
				return ScriptTestFinish(Test);
			}
			ScriptTestPass(Name, FString::Printf(TEXT("22 references of %s in the loaded cells, all covered by the "
				"flag; the flag hides %d instances of it"), ScriptTestBarrierId,
				Loader->NumHiddenInstances(ScriptTestBarrierId)));
			break;
		}
		case 3:
		{
			FVector Place;
			if (!Loader->ScriptRefPlace(ScriptTestBarrierId, Place))
			{
				ScriptTestFail(Test, Name, TEXT("no place known for a reference of that record"), World);
				return ScriptTestFinish(Test);
			}
			FString Detail;
			const int32 Blocked = ScriptTestIsmSweep(World, Place, nullptr, Detail);
			if (Blocked != 0)
			{
				ScriptTestFail(Test, Name, FString::Printf(TEXT("the capsule of the pawn is stopped at the place of "
					"a %s reference by %d instanced groups (%s)"), ScriptTestBarrierId, Blocked, *Detail), World);
				return ScriptTestFinish(Test);
			}
			ScriptTestPass(Name, FString::Printf(TEXT("the capsule of the pawn goes through %s: %s"),
				*Place.ToString(), *Detail));
			break;
		}
		case 4:
		{
			UPrimitiveComponent* RockGroup = nullptr;
			if (!Loader->InstancePlace(ScriptTestRockId, Test.RockPlace)
				|| !Loader->InstanceComponent(ScriptTestRockId, RockGroup))
			{
				ScriptTestFail(Test, Name, FString::Printf(TEXT("no built instance of %s in the loaded cells"),
					ScriptTestRockId), World);
				return ScriptTestFinish(Test);
			}
			Test.RockGroup = RockGroup;
			FString Detail;
			Test.RockHits = ScriptTestIsmSweep(World, Test.RockPlace, Test.RockGroup.Get(), Detail);
			if (Test.RockHits <= 0)
			{
				ScriptTestFail(Test, Name, FString::Printf(TEXT("the sweep through the instance of %s at %s is not "
					"stopped: %s"), ScriptTestRockId, *Test.RockPlace.ToString(), *Detail), World);
				return ScriptTestFinish(Test);
			}
			ScriptTestPass(Name, FString::Printf(TEXT("the capsule of the pawn is stopped at %s by the group %s"),
				*Test.RockPlace.ToString(), *Detail));
			break;
		}
		case 5:
		{
			State->SetDisabled(ScriptTestRockId, true);
			Loader->ApplyDisabled(ScriptTestRockId, true);
			Test.HiddenOff = Loader->NumHiddenInstances(ScriptTestRockId);
			FString Detail;
			const int32 Blocked = ScriptTestIsmSweep(World, Test.RockPlace, Test.RockGroup.Get(), Detail);
			if (Test.HiddenOff <= 0 || Blocked >= Test.RockHits)
			{
				ScriptTestFail(Test, Name, FString::Printf(TEXT("after the Disable of %s: %d instances hidden, the "
					"sweep is stopped by %d instanced groups where it was stopped by %d (%s)"), ScriptTestRockId,
					Test.HiddenOff, Blocked, Test.RockHits, *Detail), World);
				return ScriptTestFinish(Test);
			}
			ScriptTestPass(Name, FString::Printf(TEXT("%d instances of %s hidden; the capsule sweep through %s went "
				"from %d instanced groups stopping it to %d (%s)"), Test.HiddenOff, ScriptTestRockId,
				*Test.RockPlace.ToString(), Test.RockHits, Blocked, *Detail));
			break;
		}
		case 6:
		{
			FMwScriptWorld* Frame = State->GetScriptFrameWorld();
			Test.RandomStart = State->Global(TEXT("random100"));
			if (Frame == nullptr || !Frame->IsGlobalScriptRunning(TEXT("Main")))
			{
				ScriptTestFail(Test, Name, TEXT("ScriptRunning Main is 0"), World);
				return ScriptTestFinish(Test);
			}
			Test.Settle = 30;
			ScriptTestPass(Name, TEXT("ScriptRunning Main is 1"));
			break;
		}
		case 7:
		{
			const double Now = State->Global(TEXT("random100"));
			if (FMath::IsNearlyEqual(Now, Test.RandomStart))
			{
				ScriptTestFail(Test, Name, FString::Printf(TEXT("Random100 still %.0f after 30 frames"), Now), World);
				return ScriptTestFinish(Test);
			}
			ScriptTestPass(Name, FString::Printf(TEXT("Random100 went %.0f -> %.0f over 30 frames"),
				Test.RandomStart, Now));
			break;
		}
		case 8:
		{
			/* The loop of the boats (Sound_Boat_Creak on the references of the boats of Seyda Neen): asked of the
			   sound system of step 12, not of the log - `mw.sounds` is what answers, one line per sound that really
			   plays, with `loop` on the one that loops. */
			UMwSoundSubsystem* Sounds = World->GetGameInstance()
				? World->GetGameInstance()->GetSubsystem<UMwSoundSubsystem>() : nullptr;
			FString Found;
			int32 Lines = 0;
			if (Sounds != nullptr)
			{
				for (const FString& Line : Sounds->Describe())
				{
					++Lines;
					if (Line.Contains(TEXT("boat creak")) && Line.Contains(TEXT("loop")))
					{
						Found = Line;
						break;
					}
				}
			}
			FVector Boat;
			const bool bBoatNear = Loader->ScriptRefPlace(ScriptTestBoatId, Boat);
			const APawn* Pawn = World->GetFirstPlayerController() ? World->GetFirstPlayerController()->GetPawn() : nullptr;
			if (Found.IsEmpty())
			{
				ScriptTestFail(Test, Name, FString::Printf(TEXT("the sound system plays no loop of %s (%d sounds "
					"playing, a built reference of %s %s)"), ScriptTestBoatId, Lines, ScriptTestBoatId,
					bBoatNear ? TEXT("is loaded") : TEXT("is not loaded")), World);
				return ScriptTestFinish(Test);
			}
			ScriptTestPass(Name, FString::Printf(TEXT("the sound system plays the loop of %s: %s; a reference of the "
				"boats stands %.0f cm from the pawn"), ScriptTestBoatId, *Found,
				Pawn ? FVector::Dist(Boat, Pawn->GetActorLocation()) : -1.0));
			break;
		}
		case 9:
		{
			/* The swinging sign: SignRotate turns the y angle of its reference by 2 degrees a second, then back, and
			   puts it back with `SetAngle, y, GetStartingAngle, y`. The reference is shared geometry - one instance
			   of a mesh group, no component of its own - so what moves is that instance's transform.
			   Step 26 portion 2: the lantern of the boats, which this step watched before, is disabled by the chain of
			   character creation (CharGenClassNPC line 46) and the game starts after that chain, so the step takes the
			   sign of the inn of Seyda Neen that the chain leaves alone. SignRotate returns beyond 2000 units, and the
			   sign stands 2012 units from the start of the file, so the pawn goes to stand under it; the two signs of
			   that record are 647 units apart, so both are inside the distance and the one the angle is asked about
			   swings either way. */
			FVector SignPlace;
			FVector Feet;
			FString Stand;
			if (!Loader->ScriptRefPlace(ScriptTestSignId, SignPlace)
				|| !ScriptTestStandNear(World, SignPlace, Feet, Stand))
			{
				ScriptTestFail(Test, Name, FString::Printf(TEXT("the pawn cannot be put under a reference of %s (%s)"),
					ScriptTestSignId, *Stand), World);
				return ScriptTestFinish(Test);
			}
			if (!Loader->ScriptRefAngle(ScriptTestSignId, 1, Test.SignStart)
				|| !Loader->ScriptRefStartAngle(ScriptTestSignId, 1, Test.SignRecord))
			{
				ScriptTestFail(Test, Name, FString::Printf(TEXT("no built reference of %s in the loaded cells"),
					ScriptTestSignId), World);
				return ScriptTestFinish(Test);
			}
			Test.SignFrames = ScriptTestSignFrames;
			Test.SignMoved = FMath::Abs(Test.SignStart - Test.SignRecord) > 0.5;
			Test.SignBack = FMath::Abs(Test.SignStart - Test.SignRecord) < 0.25;
			UE_LOG(LogMw, Display, TEXT("script_test sign %s: y=%.4f, the record wrote %.4f"),
				ScriptTestSignId, Test.SignStart, Test.SignRecord);
			ScriptTestPass(Name, FString::Printf(TEXT("the y angle of %s starts at %.4f degrees (%.4f is the record), "
				"watched over %.1f s; %s"), ScriptTestSignId, Test.SignStart, Test.SignRecord,
				ScriptTestSignFrames / 60.0, *Stand));
			break;
		}
		case 10:
		{
			/* The step runs over frames: every half second the angle of the sign is logged, and the step ends when
			   the frames are through. SignRotate returns early when the player stands further than 2000 units away,
			   which the step before answered by putting the pawn under the sign. Five seconds
			   cover the four second cycle of the script, so the watch sees the swing and the SetAngle that ends it. */
			if (Test.SignFrames > 1)
			{
				--Test.SignFrames;
				double Angle = 0.0;
				if (Loader->ScriptRefAngle(ScriptTestSignId, 1, Angle))
				{
					Test.SignMoved |= FMath::Abs(Angle - Test.SignRecord) > 0.5;
					Test.SignBack |= FMath::Abs(Angle - Test.SignRecord) < 0.25;
					if (Test.SignFrames % 30 == 0)
					{
						UE_LOG(LogMw, Display, TEXT("script_test sign %s: y=%.4f (%d frames left)"),
							ScriptTestSignId, Angle, Test.SignFrames);
					}
				}
				return true;
			}
			double End = 0.0;
			Loader->ScriptRefAngle(ScriptTestSignId, 1, End);
			if (!Test.SignMoved || !Test.SignBack)
			{
				ScriptTestFail(Test, Name, FString::Printf(TEXT("over %d frames the y angle of %s (the record wrote "
					"%.4f) moved away from that angle: %s, and came back to it: %s (it is %.4f now)"),
					ScriptTestSignFrames, ScriptTestSignId, Test.SignRecord, Test.SignMoved ? TEXT("yes") : TEXT("no"),
					Test.SignBack ? TEXT("yes") : TEXT("no"), End), World);
				return ScriptTestFinish(Test);
			}
			ScriptTestPass(Name, FString::Printf(TEXT("over %d frames the y angle of %s left the %.4f degrees of the "
				"record (Rotate, degrees a second times the frame time) and came back on it (SetAngle, y, "
				"GetStartingAngle, y); it is %.4f now"), ScriptTestSignFrames, ScriptTestSignId, Test.SignRecord, End));
			break;
		}
		case 11:
		{
			/* The stump: the preconditions through the state of the world, then the pawn faces the container.
			   The round with the journal at 10 comes first: the Journal instruction of the script, like the one of
			   OpenMW, only ever moves a quest forward, so a test cannot put MS_Lookout back from 40 to 10. */
			State->SetJournalIndex(ScriptTestJournal, 10);
			State->SetGlobal(TEXT("fargothwalk"), 2.0);
			FMwLookTarget Target;
			if (!Loader->LookTargetOfBase(ScriptTestStumpId, Target) || !ScriptTestFace(World, Target.Component()))
			{
				ScriptTestFail(Test, Name, FString::Printf(TEXT("the pawn cannot be put in front of %s"),
					ScriptTestStumpId), World);
				return ScriptTestFinish(Test);
			}
			Test.Settle = ScriptTestSettleFrames;
			ScriptTestPass(Name, FString::Printf(TEXT("journal %s is %d, fargothwalk is 2, the stump is in front of "
				"the pawn"), ScriptTestJournal, State->JournalIndex(ScriptTestJournal)));
			break;
		}
		case 12:
			TalkInputKey(EKeys::SpaceBar, true);
			ScriptTestPass(Name, TEXT("SpaceBar down sent through Slate"));
			break;
		case 13:
			TalkInputKey(EKeys::SpaceBar, false);
			Test.Settle = 20;
			ScriptTestPass(Name, TEXT("SpaceBar up sent through Slate"));
			break;
		case 14:
		{
			const int32 Index = State->JournalIndex(ScriptTestJournal);
			const bool bOpen = Ui->IsContainerOpen();
			if (!bOpen || Index != 10)
			{
				ScriptTestFail(Test, Name, FString::Printf(TEXT("with the journal at 10: the container window is %s "
					"and the journal is %d (want open and 10)"), bOpen ? TEXT("open") : TEXT("closed"), Index), World);
				return ScriptTestFinish(Test);
			}
			ScriptTestPass(Name, TEXT("the Space key opened the container and the journal stayed at 10, below the 20 "
				"the script asks for"));
			break;
		}
		case 15:
			TalkInputKey(EKeys::Escape, true);
			ScriptTestPass(Name, TEXT("Escape down sent through Slate"));
			break;
		case 16:
			TalkInputKey(EKeys::Escape, false);
			if (Ui->IsContainerOpen())
			{
				ScriptTestFail(Test, Name, TEXT("Escape did not close the container window"), World);
				return ScriptTestFinish(Test);
			}
			ScriptTestPass(Name, TEXT("Esc closed the container window"));
			break;
		case 17:
			// A container opens the inventory beside it, as in OpenMW: the second Esc takes the other window.
			TalkInputKey(EKeys::Escape, true);
			ScriptTestPass(Name, TEXT("Escape down sent through Slate"));
			break;
		case 18:
			TalkInputKey(EKeys::Escape, false);
			if (Ui->IsContainerOpen() || Ui->IsInventoryOpen())
			{
				ScriptTestFail(Test, Name, TEXT("a window of the container is still open"), World);
				return ScriptTestFinish(Test);
			}
			ScriptTestPass(Name, FString::Printf(TEXT("both windows are closed and the keys go to the pawn again (%s)"),
				*TalkInputInputState(World, nullptr)));
			break;
		case 19:
		{
			State->SetJournalIndex(ScriptTestJournal, 20);
			FMwLookTarget Target;
			if (!Loader->LookTargetOfBase(ScriptTestStumpId, Target) || !ScriptTestFace(World, Target.Component()))
			{
				ScriptTestFail(Test, Name, TEXT("the pawn cannot face the stump again"), World);
				return ScriptTestFinish(Test);
			}
			Test.Settle = ScriptTestSettleFrames;
			ScriptTestPass(Name, FString::Printf(TEXT("journal %s is %d, fargothwalk is %d, the stump is in front of "
				"the pawn again"), ScriptTestJournal, State->JournalIndex(ScriptTestJournal),
				static_cast<int32>(State->Global(TEXT("fargothwalk")))));
			break;
		}
		case 20:
			TalkInputKey(EKeys::SpaceBar, true);
			ScriptTestPass(Name, TEXT("SpaceBar down sent through Slate"));
			break;
		case 21:
			TalkInputKey(EKeys::SpaceBar, false);
			Test.Settle = 20;
			ScriptTestPass(Name, TEXT("SpaceBar up sent through Slate"));
			break;
		case 22:
		{
			const int32 Index = State->JournalIndex(ScriptTestJournal);
			const bool bOpen = Ui->IsContainerOpen();
			if (Index != 40 || !bOpen)
			{
				ScriptTestFail(Test, Name, FString::Printf(TEXT("after Space: journal %s is %d (want 40), the "
					"container window is %s"), ScriptTestJournal, Index, bOpen ? TEXT("open") : TEXT("closed")), World);
				return ScriptTestFinish(Test);
			}
			ScriptTestPass(Name, TEXT("treestumpScript wrote the journal 20 -> 40 and its Activate opened the "
				"container"));
			break;
		}
		case 23:
			TalkInputKey(EKeys::Escape, true);
			ScriptTestPass(Name, TEXT("Escape down sent through Slate"));
			break;
		case 24:
			TalkInputKey(EKeys::Escape, false);
			if (Ui->IsContainerOpen())
			{
				ScriptTestFail(Test, Name, TEXT("Escape did not close the container window"), World);
				return ScriptTestFinish(Test);
			}
			ScriptTestPass(Name, TEXT("Esc closed the container window"));
			break;
		case 25:
			TalkInputKey(EKeys::Escape, true);
			ScriptTestPass(Name, TEXT("Escape down sent through Slate"));
			break;
		case 26:
			TalkInputKey(EKeys::Escape, false);
			if (Ui->IsContainerOpen() || Ui->IsInventoryOpen())
			{
				ScriptTestFail(Test, Name, TEXT("a window of the container is still open"), World);
				return ScriptTestFinish(Test);
			}
			ScriptTestPass(Name, TEXT("both windows are closed"));
			break;
		case 27:
		{
			// Enable while the cells that carry the tested place are still loaded: the same sweep that went through
			// the gap has to be stopped by the same group again.
			State->SetDisabled(ScriptTestRockId, false);
			Loader->ApplyDisabled(ScriptTestRockId, false);
			const int32 Left = Loader->NumHiddenInstances(ScriptTestRockId);
			FString Detail;
			const int32 Blocked = ScriptTestIsmSweep(World, Test.RockPlace, Test.RockGroup.Get(), Detail);
			if (Left != 0 || Blocked <= 0)
			{
				ScriptTestFail(Test, Name, FString::Printf(TEXT("after the Enable of %s: %d instances still hidden, "
					"the sweep through %s is stopped by %d instances of that group (%s)"), ScriptTestRockId, Left,
					*Test.RockPlace.ToString(), Blocked, *Detail), World);
				return ScriptTestFinish(Test);
			}
			ScriptTestPass(Name, FString::Printf(TEXT("no hidden instance of %s left, the sweep through %s is "
				"stopped by %d instances of that group again"), ScriptTestRockId, *Test.RockPlace.ToString(),
				Blocked));
			break;
		}
		case 28:
		{
			/* Step 26 portion 2: the reference that was hidden when its cell was built. The chain of character
			   creation disables the lantern of the boats (CharGenClassNPC line 46) before the game starts, so the cell
			   of -1,-9 was built with the flag on and AMwCell kept the instance in HiddenInstances. The script of the
			   reference is registered with the cell (CollectScriptRefs walks the references of the cell record, not
			   the built ones) but had no instance to turn; the `Enable` puts the instance back at the end of its group
			   and turns the instance stamp of the cell, which is what lets the script turn it from the next frame.
			   SignRotate again asks for a player within 2000 units, so the pawn goes under the lantern. */
			Test.LanternHiddenBefore = Loader->NumHiddenInstances(ScriptTestLanternId);
			FVector LanternPlace;
			FVector Feet;
			FString Stand;
			if (Test.LanternHiddenBefore <= 0)
			{
				ScriptTestFail(Test, Name, FString::Printf(TEXT("%d instances of %s are hidden in the loaded cells: the "
					"cell of the lantern was not built while the chain of character creation had it disabled"),
					Test.LanternHiddenBefore, ScriptTestLanternId), World);
				return ScriptTestFinish(Test);
			}
			if (!Loader->ScriptRefPlace(ScriptTestLanternId, LanternPlace)
				|| !ScriptTestStandNear(World, LanternPlace, Feet, Stand))
			{
				ScriptTestFail(Test, Name, FString::Printf(TEXT("the pawn cannot be put under a reference of %s (%s)"),
					ScriptTestLanternId, *Stand), World);
				return ScriptTestFinish(Test);
			}
			if (!Loader->ScriptRefAngle(ScriptTestLanternId, 1, Test.LanternStart)
				|| !Loader->ScriptRefStartAngle(ScriptTestLanternId, 1, Test.LanternRecord))
			{
				ScriptTestFail(Test, Name, FString::Printf(TEXT("no script reference of %s in the loaded cells"),
					ScriptTestLanternId), World);
				return ScriptTestFinish(Test);
			}
			// The enable the step is about: the flag of the world state and the built cells, as a script's Enable does.
			State->SetDisabled(ScriptTestLanternId, false);
			Loader->ApplyDisabled(ScriptTestLanternId, false);
			Test.LanternFrames = ScriptTestSignFrames;
			Test.LanternMoved = FMath::Abs(Test.LanternStart - Test.LanternRecord) > 0.5;
			ScriptTestPass(Name, FString::Printf(TEXT("%d hidden instance(s) of %s in the loaded cells; the pawn stands "
				"under it (%s); its y angle is %.4f degrees (the record wrote %.4f), watched over %.1f s after the "
				"Enable"), Test.LanternHiddenBefore, ScriptTestLanternId, *Stand, Test.LanternStart,
				Test.LanternRecord, ScriptTestSignFrames / 60.0));
			break;
		}
		case 29:
		{
			/* The same watch as the sign: the angle of the instance has to leave the angle of the record within the
			   five seconds, which only a running script does - nothing else turns an instance of a mesh group. */
			if (Test.LanternFrames > 1)
			{
				--Test.LanternFrames;
				double Angle = 0.0;
				if (Loader->ScriptRefAngle(ScriptTestLanternId, 1, Angle))
				{
					Test.LanternMoved |= FMath::Abs(Angle - Test.LanternRecord) > 0.5;
					if (Test.LanternFrames % 30 == 0)
					{
						UE_LOG(LogMw, Display, TEXT("script_test lantern %s: y=%.4f (%d frames left)"),
							ScriptTestLanternId, Angle, Test.LanternFrames);
					}
				}
				return true;
			}
			double End = 0.0;
			Loader->ScriptRefAngle(ScriptTestLanternId, 1, End);
			if (!Test.LanternMoved)
			{
				ScriptTestFail(Test, Name, FString::Printf(TEXT("over %d frames after the Enable the y angle of %s "
					"never left the %.4f degrees the record wrote (it is %.4f now, %d instances were hidden before the "
					"Enable)"), ScriptTestSignFrames, ScriptTestLanternId, Test.LanternRecord, End,
					Test.LanternHiddenBefore), World);
				return ScriptTestFinish(Test);
			}
			ScriptTestPass(Name, FString::Printf(TEXT("over %d frames after the Enable of %s its y angle left the "
				"%.4f degrees of the record: the script of a reference that was hidden when its cell was built runs "
				"again from the frame it is shown in (it is %.4f now)"), ScriptTestSignFrames, ScriptTestLanternId,
				Test.LanternRecord, End));
			break;
		}
		case 30:
		{
			// The flag comes back on, and the pawn goes five cells away: the cells that load there are built with
			// the flag already set, which is the question the task asks about a cell built after the flag.
			State->SetDisabled(ScriptTestRockId, true);
			Loader->ApplyDisabled(ScriptTestRockId, true);
			APlayerController* PC = World->GetFirstPlayerController();
			APawn* Pawn = PC ? PC->GetPawn() : nullptr;
			if (Pawn == nullptr)
			{
				ScriptTestFail(Test, Name, TEXT("no pawn to move"), World);
				return ScriptTestFinish(Test);
			}
			// CellOrigin already gives the Unreal place of the south-west corner of the cell; ToUePosition on top of
			// it would scale the cell number twice and drop the pawn in another cell altogether.
			const FVector Here = MwCoords::CellOrigin(ScriptTestFarCell);
			FHitResult Ground;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(MwScriptTest), false, Pawn);
			FVector Feet = Here + FVector(0.0, 0.0, 500.0);
			if (World->LineTraceSingleByChannel(Ground, Here + FVector(0.0, 0.0, 4000.0),
				Here - FVector(0.0, 0.0, 4000.0), ECC_Visibility, Params))
			{
				Feet = Ground.Location + FVector(0.0, 0.0,
					static_cast<float>(AMwWalkPawn::CapsuleHalfHeightCmDefault()));
			}
			Pawn->SetActorLocation(Feet, false, nullptr, ETeleportType::TeleportPhysics);
			ScriptTestPass(Name, FString::Printf(TEXT("the flag is on again and the pawn stands at %s"),
				*Feet.ToString()));
			break;
		}
		case 31:
		{
			Test.HiddenFar = Loader->NumHiddenInstances(ScriptTestRockId);
			if (Test.HiddenFar <= 0)
			{
				ScriptTestFail(Test, Name, FString::Printf(TEXT("the cells built after the Disable of %s hid %d "
					"instances"), ScriptTestRockId, Test.HiddenFar), World);
				return ScriptTestFinish(Test);
			}
			ScriptTestPass(Name, FString::Printf(TEXT("the cells around %d,%d built after the flag hide %d "
				"instances of %s"), ScriptTestFarCell.X, ScriptTestFarCell.Y, Test.HiddenFar, ScriptTestRockId));
			break;
		}
		case 32:
		{
			/* The other half of the loop of the boats: the pawn stands five cells away, the cells of Seyda Neen are
			   unloaded, and the loop is gone from the sound system. The frame world stops the sounds of a reference
			   that leaves the active cells (BeginFrame), and the sound system ends a placed sound whose owner - the
			   cell that built the reference - is destroyed (UpdatePlaying), which is OpenMW's stopSound(cell)
			   (soundmanagerimp.cpp:664-686). */
			UMwSoundSubsystem* Sounds = World->GetGameInstance()
				? World->GetGameInstance()->GetSubsystem<UMwSoundSubsystem>() : nullptr;
			FString Still;
			if (Sounds != nullptr)
			{
				for (const FString& Line : Sounds->Describe())
				{
					if (Line.Contains(TEXT("boat creak")))
					{
						Still = Line;
						break;
					}
				}
			}
			if (!Still.IsEmpty())
			{
				ScriptTestFail(Test, Name, FString::Printf(TEXT("the sound system still plays the loop of the boats "
					"five cells away: %s"), *Still), World);
				return ScriptTestFinish(Test);
			}
			ScriptTestPass(Name, TEXT("no loop of the boats plays in the sound system any more: the cells of Seyda "
				"Neen unloaded and took the loop with them"));
			break;
		}
		default:
		{
			double Mean = 0.0;
			double Max = 0.0;
			int32 Errors = -1;
			if (!Loader->LastScriptSummary(Mean, Max, Errors) || Errors != 0)
			{
				ScriptTestFail(Test, Name, FString::Printf(TEXT("the script summary said mean_ms=%.4f max_ms=%.4f "
					"errors=%d"), Mean, Max, Errors), World);
				return ScriptTestFinish(Test);
			}
			ScriptTestPass(Name, FString::Printf(TEXT("the script time line exists: mean_ms=%.4f max_ms=%.4f "
				"errors=0"), Mean, Max));
			++Test.Step;
			return ScriptTestFinish(Test);
		}
		}

		++Test.Step;
		Test.Settle = ScriptTestSettleFrames;
		return true;
	}
}

static FAutoConsoleCommandWithWorldAndArgs GMwScriptTest(
	TEXT("mw.script_test"),
	TEXT("Checks the object scripts of the game with the input of a player: the flag CharGenDisable leaves on its "
		"22 barriers, Disable and Enable over an instance of a shared model, the swing of a sign of Seyda Neen, the "
		"script of a reference that was hidden when its cell was built, the global script Main, the tree stump "
		"of MS_Lookout (its OnActivate, its Journal and its Activate), and the script time line. Logs PASS or FAIL "
		"per step and at the end; 'quit' exits afterwards (code 1 on a failure)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
{
	FScriptTest Test;
	Test.bQuit = Args.Contains(TEXT("quit"));
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Test](float) mutable -> bool
	{
		return ScriptTestStep(Test);
	}));
}));

static FAutoConsoleCommandWithWorldAndArgs GMwRingQuestTest(
	TEXT("mw.ring_quest_test"),
	TEXT("Plays the ring quest of roadmap stage 5 end to end with the input of a player: the barrel of the ring, "
		"a click on the ring, the conversation with Fargoth, the topic ring, the choice that hands the ring over, "
		"Goodbye - and checks the inventory, the journal, the disposition and the locals afterwards. Logs PASS or "
		"FAIL per step and at the end; 'quit' exits afterwards (code 1 on a failure)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
{
	FRingQuestTest Test;
	Test.bQuit = Args.Contains(TEXT("quit"));
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Test](float) mutable -> bool
	{
		return RingQuestStep(Test);
	}));
}));

namespace
{
	/* Runtime step 27 portion 3: `mw.journal_test` - the book of UI/MwJournalWindow.cpp opened with the J key of
	   the pawn and walked with the pointer of a player. Every step logs PASS or FAIL, the run ends with one line,
	   and with 'quit' the process leaves exit code 1 on a failure. The steps:

	   reference  the section text of the scenario of tools/tes3tool/journal.py, read from
	              runtime/cache/reports/journal_reference.json (the same file Tests/MwJournalTest.cpp compares);
	   seed       the ring quest of Fargoth in the journal of the world: the entry 10 on the first day and the
	              entry 100 two game days later (UMwWorldState::AddJournalEntry, the path of `Journal <topic>
	              <index>`), and the answer of Fargoth as the topic entry of "ring" (AddTopicEntry, the path of
	              Journal::addTopic) - the state mw.ring_quest_test reaches by playing;
	   j down/up  the J key through Slate: the book opens on its last page pair (onOpen, journalwindow.cpp:236-256);
	   pages      the opening spread shows the entries and dates of the reference;
	   link       a click on the link "ring" of the journal text opens the topic book of ring, which shows the
	              answer of Fargoth (createTopicBook);
	   journal    the Journal button pops back to the journal (notifyJournal);
	   options  the Options button shows the bookmark of the layout, which is hidden until then (setBookMode /
	              setOptionsMode), with the A-Z index of createLatinJournalIndex (26 letters, two columns); the
	              Topics button of the bookmark keeps that index up;
	   letter     a click on `( R )` shows the list of the topics of R, which holds "ring";
	   row        a click on that row opens the topic book again (notifyTopicClicked);
	   cancel     the Cancel button leaves the overlay (notifyCancel);
	   j close    the J key closes the book;
	   seed more  more journal entries, so the book has more than one pair of pages;
	   j open 2   the book opens on its last pair again;
	   prev/next  the two buttons move by two pages (notifyPrevPage / notifyNextPage);
	   j close 2  the J key closes it. */

	const TCHAR* JournalTestRingQuest = TEXT("MS_FargothRing");
	const TCHAR* JournalTestRingTopic = TEXT("ring");
	// The answer of Fargoth the reference keeps for the topic (journal_reference.json journal.topics).
	const TCHAR* JournalTestRingInfo = TEXT("2507536232473510507");
	// The extra entries of the paging steps: real journal INFOs of Morrowind.esm (town_aldruhn 5 ... 35).
	const TCHAR* JournalTestMoreQuest = TEXT("town_aldruhn");
	const int32 JournalTestMoreIndices[] = {5, 10, 15, 20, 25, 35};
	constexpr int32 JournalTestSettleFrames = 3;
	constexpr int32 JournalTestStepFrames = 900;

	struct FJournalTest
	{
		bool bQuit = false;
		int32 Step = 0;
		int32 Frames = JournalTestStepFrames;
		int32 Settle = 0;
		FString Failed;
		// The point of the next click, in the screen pixels of the Slate window.
		FVector2D ClickPoint = FVector2D::ZeroVector;
		int32 LinkIndex = INDEX_NONE;
		int32 PageBefore = 0;
		// The reference section text of the scenario, whitespace stripped.
		FString ReferenceText;
	};

	const TCHAR* JournalTestStepName(int32 Step)
	{
		switch (Step)
		{
		case 0: return TEXT("reference");
		case 1: return TEXT("seed");
		case 2: return TEXT("j down");
		case 3: return TEXT("j up");
		case 4: return TEXT("pages");
		case 5: return TEXT("link point");
		case 6: return TEXT("link down");
		case 7: return TEXT("link up");
		case 8: return TEXT("journal down");
		case 9: return TEXT("journal up");
		case 10: return TEXT("options down");
		case 11: return TEXT("options up");
		case 12: return TEXT("topics down");
		case 13: return TEXT("topics up");
		case 14: return TEXT("letter point");
		case 15: return TEXT("letter down");
		case 16: return TEXT("letter up");
		case 17: return TEXT("row point");
		case 18: return TEXT("row down");
		case 19: return TEXT("row up");
		case 20: return TEXT("cancel down");
		case 21: return TEXT("cancel up");
		case 22: return TEXT("j close down");
		case 23: return TEXT("j close up");
		case 24: return TEXT("seed more");
		case 25: return TEXT("j open 2 down");
		case 26: return TEXT("j open 2 up");
		case 27: return TEXT("prev down");
		case 28: return TEXT("prev up");
		case 29: return TEXT("next down");
		case 30: return TEXT("next up");
		default: return TEXT("j close 2");
		}
	}

	void JournalTestPass(const TCHAR* Step, const FString& Detail)
	{
		UE_LOG(LogMw, Display, TEXT("journal_test %s: PASS %s"), Step, *Detail);
	}

	void JournalTestFail(FJournalTest& Test, const TCHAR* Step, const FString& Detail, UWorld* World,
		const TSharedPtr<SMwWindow>& Window)
	{
		UE_LOG(LogMw, Error, TEXT("journal_test %s: FAIL %s | %s"), Step, *Detail,
			*TalkInputInputState(World, Window));
		if (Test.Failed.IsEmpty())
		{
			Test.Failed = Step;
		}
	}

	bool JournalTestFinish(FJournalTest& Test)
	{
		if (Test.Failed.IsEmpty())
		{
			UE_LOG(LogMw, Display, TEXT("journal_test: PASS"));
		}
		else
		{
			UE_LOG(LogMw, Error, TEXT("journal_test: FAIL %s"), *Test.Failed);
		}
		if (Test.bQuit)
		{
			const bool bFailed = !Test.Failed.IsEmpty();
			FPlatformMisc::RequestExitWithStatus(bFailed, bFailed ? 1 : 0);
		}
		return false;
	}

	/* The reference section text of the scenario: the runs of every section joined, whitespace stripped - the
	   same text SMwBookPage::PageText reads back, checked across the opening spread. */
	FString JournalTestVisibleText(const FString& Text)
	{
		FString Out;
		Out.Reserve(Text.Len());
		for (const TCHAR Ch : Text)
		{
			if (!FChar::IsWhitespace(Ch))
			{
				Out.AppendChar(Ch);
			}
		}
		return Out;
	}

	FString JournalTestReferenceText(FString& OutError)
	{
		FString Out;
		const FString Path = FMwCachePaths::FromCommandLine(FCommandLine::Get()).Root / TEXT("reports")
			/ TEXT("journal_reference.json");
		FString Text;
		if (!FFileHelper::LoadFileToString(Text, *Path))
		{
			OutError = FString::Printf(TEXT("%s cannot be read: write it with tools/tes3tool/journal.py"), *Path);
			return Out;
		}
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			OutError = FString::Printf(TEXT("%s is not the JSON of journal.py"), *Path);
			return Out;
		}
		const TSharedPtr<FJsonObject>* ViewField = nullptr;
		const TSharedPtr<FJsonObject>* JournalField = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* SectionValues = nullptr;
		if (!Root->TryGetObjectField(TEXT("views"), ViewField) || !(*ViewField)->TryGetObjectField(TEXT("journal"),
			JournalField) || !(*JournalField)->TryGetArrayField(TEXT("view_sections"), SectionValues))
		{
			OutError = TEXT("the reference has no views.journal.view_sections");
			return Out;
		}
		for (const TSharedPtr<FJsonValue>& SectionValue : *SectionValues)
		{
			const TSharedPtr<FJsonObject> SectionObject = SectionValue->AsObject();
			const TArray<TSharedPtr<FJsonValue>>* Runs = nullptr;
			if (SectionObject.IsValid() && SectionObject->TryGetArrayField(TEXT("runs"), Runs))
			{
				for (const TSharedPtr<FJsonValue>& RunValue : *Runs)
				{
					const TSharedPtr<FJsonObject> RunObject = RunValue->AsObject();
					FString RunText;
					if (RunObject.IsValid() && RunObject->TryGetStringField(TEXT("text"), RunText))
					{
						Out += RunText;
					}
				}
			}
		}
		return JournalTestVisibleText(Out);
	}

	// The clock of the scenario: 16 Last Seed, the first day of the world (journal_reference.json "start").
	FMwGameTime JournalTestDay(int32 DayOfMonth, int32 DaysPassed)
	{
		FMwGameTime Time;
		Time.Hour = 12.0;
		Time.Day = DayOfMonth;
		Time.Month = 7;
		Time.Year = 427;
		Time.DaysPassed = DaysPassed;
		return Time;
	}

	/* The journal of the reference scenario written into the world: the entry of config/start_after_chargen.json,
	   MS_FargothRing at 10 and 100, and the answer of Fargoth as the topic entry of "ring". The clock of the
	   scenario goes with them, so the date lines are those of journal_reference.json. Returns the detail line the
	   step logs, or an empty string when the world has no dialogue store. */
	FString JournalSeedRing(UWorld* World)
	{
		UMwWorldState* State = UMwWorldState::Get(World);
		const UMwGameInstance* Game = World ? World->GetGameInstance<UMwGameInstance>() : nullptr;
		if (State == nullptr || Game == nullptr || !Game->Content.IsValid())
		{
			return FString();
		}
		FString StoreError;
		const MwDialogue::FStore* Store = State->DialogueStore(*Game->Content, StoreError);
		if (Store == nullptr)
		{
			return FString();
		}
		/* The entry the game start put in carries the clock the game had at startup (Day 0, Morning Star), while
		   journal.py stamps it with 16 Last Seed, Day 1. Clearing and writing the entries again is what
		   Tests/MwJournalTest.cpp::Reference does, and it leaves the journal of the reference in the world. */
		FString StartError;
		const FMwStartState Start = MwStartState::LoadFromRepository(StartError);
		State->MutableJournalModel().Clear();
		State->SetGameClock(JournalTestDay(16, 1));
		int32 Seeded = 0;
		if (Start.bValid)
		{
			for (const FMwStartJournal& Entry : Start.Journal)
			{
				if (State->AddJournalEntry(*Store, Entry.Quest, Entry.Index, TEXT("player")).bAdded)
				{
					++Seeded;
				}
			}
		}
		const MwJournal::FAddResult Ten = State->AddJournalEntry(*Store, JournalTestRingQuest, 10, TEXT("fargoth"));
		State->SetGameClock(JournalTestDay(18, 3));
		const MwJournal::FAddResult Hundred = State->AddJournalEntry(*Store, JournalTestRingQuest, 100,
			TEXT("fargoth"));
		const bool bTopic = State->AddTopicEntry(*Store, JournalTestRingTopic, JournalTestRingInfo,
			TEXT("Fargoth"));
		if (!Ten.bAdded || !Hundred.bAdded || !bTopic)
		{
			return FString();
		}
		return FString::Printf(TEXT("%d entries (%d of the start state), %s is at %d, the topic %s has the answer "
			"INFO %s of Fargoth"), State->JournalEntries().Num(), Seeded, JournalTestRingQuest,
			State->JournalIndex(JournalTestRingQuest), JournalTestRingTopic, JournalTestRingInfo);
	}

	bool JournalTestStep(FJournalTest& Test)
	{
		UWorld* World = GameWorld();
		const AMwGameMode* Mode = World ? Cast<AMwGameMode>(World->GetAuthGameMode()) : nullptr;
		UMwWorldSubsystem* Loader = World ? World->GetSubsystem<UMwWorldSubsystem>() : nullptr;
		if (!World || !Mode || !Mode->IsSceneReady() || !Loader || !Loader->IsIdle())
		{
			if (--Test.Frames > 0)
			{
				return true;
			}
			JournalTestFail(Test, TEXT("world"), TEXT("the scene and the loader did not come ready"), World, nullptr);
			return JournalTestFinish(Test);
		}
		if (Test.Settle > 0)
		{
			--Test.Settle;
			return true;
		}
		UMwWorldState* State = UMwWorldState::Get(World);
		UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
		const UMwGameInstance* Game = World->GetGameInstance<UMwGameInstance>();
		if (State == nullptr || Ui == nullptr || Game == nullptr || !Game->Content.IsValid())
		{
			JournalTestFail(Test, JournalTestStepName(Test.Step), TEXT("no world state, no interface or no records"),
				World, nullptr);
			return JournalTestFinish(Test);
		}
		const TSharedPtr<FMwUiJournalWindow> Book = Ui->JournalWindow();
		const TSharedPtr<SMwWindow> Frame = Book.IsValid() ? Book->Widget() : nullptr;
		const TCHAR* Name = JournalTestStepName(Test.Step);

		switch (Test.Step)
		{
		case 0:
		{
			FString Error;
			Test.ReferenceText = JournalTestReferenceText(Error);
			if (Test.ReferenceText.IsEmpty())
			{
				JournalTestFail(Test, Name, Error.IsEmpty() ? TEXT("the reference section text is empty") : Error,
					World, nullptr);
				return JournalTestFinish(Test);
			}
			JournalTestPass(Name, FString::Printf(TEXT("%d characters of the reference section text"),
				Test.ReferenceText.Len()));
			break;
		}
		case 1:
		{
			const FString Detail = JournalSeedRing(World);
			if (Detail.IsEmpty())
			{
				JournalTestFail(Test, Name, TEXT("the journal of the reference scenario was not written"), World,
					nullptr);
				return JournalTestFinish(Test);
			}
			JournalTestPass(Name, Detail);
			break;
		}
		case 2:
		{
			const bool bSent = TalkInputKey(EKeys::J, true);
			JournalTestPass(Name, FString::Printf(TEXT("J down sent through Slate, handled=%d"), bSent ? 1 : 0));
			break;
		}
		case 3:
		{
			const bool bSent = TalkInputKey(EKeys::J, false);
			if (!Ui->IsJournalOpen() || !Book.IsValid())
			{
				JournalTestFail(Test, Name, FString::Printf(TEXT("J up sent (handled=%d) and the book did not open"),
					bSent ? 1 : 0), World, nullptr);
				return JournalTestFinish(Test);
			}
			JournalTestPass(Name, FString::Printf(TEXT("the J key opened the book: %d pages, showing page %d, "
				"%d windows in the stack"), Book->PageCount(), Book->Page(), Ui->WindowCount()));
			break;
		}
		case 4:
		{
			if (!Book.IsValid())
			{
				JournalTestFail(Test, Name, TEXT("the book is not open"), World, Frame);
				return JournalTestFinish(Test);
			}
			if (Book->Page() != 0)
			{
				JournalTestFail(Test, Name, FString::Printf(TEXT("the book is on page %d, not 0"), Book->Page()),
					World, Frame);
				return JournalTestFinish(Test);
			}
			const FString Left = Book->LeftPageText();
			const FString Right = Book->RightPageText();
			if (Left.IsEmpty())
			{
				JournalTestFail(Test, Name, TEXT("the left page of the opening spread is empty"), World, Frame);
				return JournalTestFinish(Test);
			}
			if (JournalTestVisibleText(Left + Right) != Test.ReferenceText)
			{
				JournalTestFail(Test, Name, FString::Printf(TEXT("the opening spread does not match the reference "
					"section text: left \"%s\"; right \"%s\""), *Left.Replace(TEXT("\n"), TEXT("|")),
					*Right.Replace(TEXT("\n"), TEXT("|"))), World, Frame);
				return JournalTestFinish(Test);
			}
			JournalTestPass(Name, FString::Printf(TEXT("the opening spread shows the content of the reference: the "
				"entries of %s, %d links on it"), JournalTestRingQuest, Book->LinkCount()));
			break;
		}
		case 5:
		{
			Test.LinkIndex = INDEX_NONE;
			for (int32 I = 0; I < Book->LinkCount(); ++I)
			{
				if (Book->LinkTopic(I).Equals(JournalTestRingTopic, ESearchCase::IgnoreCase))
				{
					Test.LinkIndex = I;
					break;
				}
			}
			if (Test.LinkIndex == INDEX_NONE || !Book->LinkCenter(Test.LinkIndex, Test.ClickPoint))
			{
				JournalTestFail(Test, Name, FString::Printf(TEXT("the journal text has no link %s (%d links)"),
					JournalTestRingTopic, Book->LinkCount()), World, Frame);
				return JournalTestFinish(Test);
			}
			Test.ClickPoint = TalkInputScreenPoint(Frame, Test.ClickPoint);
			JournalTestPass(Name, FString::Printf(TEXT("the link %s at %.0f,%.0f; under it: %s"),
				JournalTestRingTopic, Test.ClickPoint.X, Test.ClickPoint.Y,
				*TalkInputHitPath(Test.ClickPoint)));
			break;
		}
		case 6:
		{
			const bool bDown = TalkInputPointer(World, Frame, Test.ClickPoint, true);
			JournalTestPass(Name, FString::Printf(TEXT("mouse down on the link sent, handled=%d, depth %d"),
				bDown ? 1 : 0, Book->StateDepth()));
			break;
		}
		case 7:
		{
			const bool bUp = TalkInputPointer(World, Frame, Test.ClickPoint, false);
			if (Book->StateDepth() != 2)
			{
				JournalTestFail(Test, Name, FString::Printf(TEXT("mouse up sent (handled=%d) and the book of the "
					"topic is not on the stack (depth %d)"), bUp ? 1 : 0, Book->StateDepth()), World, Frame);
				return JournalTestFinish(Test);
			}
			const FString Page = Book->LeftPageText() + Book->RightPageText();
			if (!Page.Contains(TEXT("Fargoth")) || !Page.Contains(TEXT("engraved healing ring")))
			{
				JournalTestFail(Test, Name, FString::Printf(TEXT("the topic page does not show the answer of "
					"Fargoth: \"%s\""), *Page.Replace(TEXT("\n"), TEXT("|"))), World, Frame);
				return JournalTestFinish(Test);
			}
			JournalTestPass(Name, FString::Printf(TEXT("the link opened the book of %s: %d pages, \"%s...\""),
				JournalTestRingTopic, Book->PageCount(),
				*Page.Left(70).Replace(TEXT("\n"), TEXT("|"))));
			break;
		}
		case 8:
		case 9:
		{
			if (!Book->ButtonCenter(TEXT("JournalBTN"), Test.ClickPoint))
			{
				JournalTestFail(Test, Name, TEXT("the book has no Journal button to go back"), World, Frame);
				return JournalTestFinish(Test);
			}
			if (Test.Step == 8)
			{
				Test.ClickPoint = TalkInputScreenPoint(Frame, Test.ClickPoint);
				TalkInputPointer(World, Frame, Test.ClickPoint, true);
				JournalTestPass(Name, TEXT("mouse down on the Journal button sent"));
				break;
			}
			const bool bUp = TalkInputPointer(World, Frame, Test.ClickPoint, false);
			if (Book->StateDepth() != 1)
			{
				JournalTestFail(Test, Name, FString::Printf(TEXT("mouse up sent (handled=%d) and the topic book is "
					"still on the stack (depth %d)"), bUp ? 1 : 0, Book->StateDepth()), World, Frame);
				return JournalTestFinish(Test);
			}
			JournalTestPass(Name, TEXT("the Journal button popped back to the journal"));
			break;
		}
		case 10:
		case 11:
		{
			/* The bookmark of the layout is hidden until OptionsBTN is pressed (setOptionsMode,
			   journalwindow.cpp:289-317), so the A-Z index is reached through it. */
			if (!Book->ButtonCenter(TEXT("OptionsBTN"), Test.ClickPoint))
			{
				JournalTestFail(Test, Name, TEXT("the book has no Options button"), World, Frame);
				return JournalTestFinish(Test);
			}
			if (Test.Step == 10)
			{
				Test.ClickPoint = TalkInputScreenPoint(Frame, Test.ClickPoint);
				TalkInputPointer(World, Frame, Test.ClickPoint, true);
				JournalTestPass(Name, TEXT("mouse down on the Options button sent"));
				break;
			}
			const bool bUp = TalkInputPointer(World, Frame, Test.ClickPoint, false);
			if (!Book->OptionsMode() || Book->IndexLinkCount() != 26)
			{
				JournalTestFail(Test, Name, FString::Printf(TEXT("mouse up sent (handled=%d): options=%d, %d letters "
					"of the index"), bUp ? 1 : 0, Book->OptionsMode() ? 1 : 0, Book->IndexLinkCount()), World, Frame);
				return JournalTestFinish(Test);
			}
			/* The book picture of the layout is wider than the window and is clipped by it, not squeezed into the room
			   it has (s27-p4): JImage is arranged at 705x390, at -70 of the window. The bookmark is checked two steps
			   later, once it has been painted (a Collapsed widget has no geometry of its own). */
			FVector2D PictureBook, PictureBookmark;
			if (!Book->PictureSizes(PictureBook, PictureBookmark)
				|| FMath::Abs(PictureBook.X - 705.0) > 1.0 || FMath::Abs(PictureBook.Y - 390.0) > 1.0)
			{
				JournalTestFail(Test, Name, FString::Printf(TEXT("the book is not drawn at the size of the layout: %s"),
					*Book->PictureGeometryDebug()), World, Frame);
				return JournalTestFinish(Test);
			}
			JournalTestPass(Name, FString::Printf(TEXT("the Options button shows the bookmark with the A-Z index: 26 "
				"letters in two columns; the two pictures keep the box of the layout: %s"),
				*Book->PictureGeometryDebug()));
			break;
		}
		case 12:
		case 13:
		{
			// TopicsBTN sits in the bookmark (openmw_journal.layout:96); it shows the index again (notifyTopics).
			if (!Book->ButtonCenter(TEXT("TopicsBTN"), Test.ClickPoint))
			{
				JournalTestFail(Test, Name, TEXT("the bookmark has no Topics button"), World, Frame);
				return JournalTestFinish(Test);
			}
			if (Test.Step == 12)
			{
				Test.ClickPoint = TalkInputScreenPoint(Frame, Test.ClickPoint);
				TalkInputPointer(World, Frame, Test.ClickPoint, true);
				JournalTestPass(Name, TEXT("mouse down on the Topics button sent"));
				break;
			}
			const bool bUp = TalkInputPointer(World, Frame, Test.ClickPoint, false);
			if (!Book->OptionsMode() || Book->TopicsMode() || Book->IndexLinkCount() != 26)
			{
				JournalTestFail(Test, Name, FString::Printf(TEXT("mouse up sent (handled=%d): options=%d, topics=%d, "
					"%d letters of the index"), bUp ? 1 : 0, Book->OptionsMode() ? 1 : 0, Book->TopicsMode() ? 1 : 0,
					Book->IndexLinkCount()), World, Frame);
				return JournalTestFinish(Test);
			}
			/* The bookmark, painted since the Options step, keeps the box of the layout too: OptionsOverlay is
			   386x350 at 293,0, so it sticks 114 px out of the 565 wide window and the window cuts it. */
			FVector2D PictureBook, PictureBookmark;
			if (!Book->PictureSizes(PictureBook, PictureBookmark)
				|| FMath::Abs(PictureBookmark.X - 386.0) > 1.0 || FMath::Abs(PictureBookmark.Y - 350.0) > 1.0)
			{
				JournalTestFail(Test, Name, FString::Printf(TEXT("the bookmark is not drawn at the size of the layout: %s"),
					*Book->PictureGeometryDebug()), World, Frame);
				return JournalTestFinish(Test);
			}
			JournalTestPass(Name, FString::Printf(TEXT("the Topics button of the bookmark keeps the A-Z index up; %s"),
				*Book->PictureGeometryDebug()));
			break;
		}
		case 14:
		{
			// The letters of createLatinJournalIndex are the 26 links of the index book in the order A..Z, so R is
			// the 18th of them; the step below checks that the list it shows really is the list of R.
			constexpr int32 RingLetterRow = 17;
			if (Book->IndexLinkCount() <= RingLetterRow
				|| !Book->IndexLinkCenter(RingLetterRow, Test.ClickPoint))
			{
				JournalTestFail(Test, Name, TEXT("the index has no letter R to click"), World, Frame);
				return JournalTestFinish(Test);
			}
			Test.ClickPoint = TalkInputScreenPoint(Frame, Test.ClickPoint);
			JournalTestPass(Name, FString::Printf(TEXT("the letter R at %.0f,%.0f; under it: %s"), Test.ClickPoint.X,
				Test.ClickPoint.Y, *TalkInputHitPath(Test.ClickPoint)));
			break;
		}
		case 15:
		{
			TalkInputPointer(World, Frame, Test.ClickPoint, true);
			JournalTestPass(Name, TEXT("mouse down on the letter R sent"));
			break;
		}
		case 16:
		{
			const bool bUp = TalkInputPointer(World, Frame, Test.ClickPoint, false);
			if (Book->TopicRowCount() != 1 || !Book->TopicRow(0).Equals(JournalTestRingTopic))
			{
				JournalTestFail(Test, Name, FString::Printf(TEXT("mouse up sent (handled=%d) and the list of R holds "
					"%d rows: \"%s\""), bUp ? 1 : 0, Book->TopicRowCount(), *Book->TopicRow(0)), World, Frame);
				return JournalTestFinish(Test);
			}
			JournalTestPass(Name, TEXT("the letter R shows the topic list of the journal: \"ring\""));
			break;
		}
		case 17:
		{
			if (!Book->TopicRowCenter(0, Test.ClickPoint))
			{
				JournalTestFail(Test, Name, FString::Printf(TEXT("the row ring has no box to click: %d rows, options=%d, "
					"topics=%d, %s; under the letter: %s"), Book->TopicRowCount(), Book->OptionsMode() ? 1 : 0,
					Book->TopicsMode() ? 1 : 0, *Book->TopicListDebug(), *TalkInputHitPath(Test.ClickPoint)),
					World, Frame);
				return JournalTestFinish(Test);
			}
			Test.ClickPoint = TalkInputScreenPoint(Frame, Test.ClickPoint);
			JournalTestPass(Name, FString::Printf(TEXT("the row ring at %.0f,%.0f; under it: %s"), Test.ClickPoint.X,
				Test.ClickPoint.Y, *TalkInputHitPath(Test.ClickPoint)));
			break;
		}
		case 18:
		{
			TalkInputPointer(World, Frame, Test.ClickPoint, true);
			JournalTestPass(Name, TEXT("mouse down on the row ring sent"));
			break;
		}
		case 19:
		{
			const bool bUp = TalkInputPointer(World, Frame, Test.ClickPoint, false);
			const FString Page = Book->LeftPageText() + Book->RightPageText();
			if (Book->StateDepth() != 2 || !Page.Contains(TEXT("Fargoth")))
			{
				JournalTestFail(Test, Name, FString::Printf(TEXT("mouse up sent (handled=%d): depth %d, page \"%s\""),
					bUp ? 1 : 0, Book->StateDepth(), *Page.Replace(TEXT("\n"), TEXT("|"))), World, Frame);
				return JournalTestFinish(Test);
			}
			JournalTestPass(Name, FString::Printf(TEXT("the row opened the book of %s with the answer of Fargoth"),
				JournalTestRingTopic));
			break;
		}
		case 20:
		case 21:
		{
			if (!Book->ButtonCenter(TEXT("CancelBTN"), Test.ClickPoint))
			{
				JournalTestFail(Test, Name, TEXT("the overlay has no Cancel button"), World, Frame);
				return JournalTestFinish(Test);
			}
			if (Test.Step == 20)
			{
				Test.ClickPoint = TalkInputScreenPoint(Frame, Test.ClickPoint);
				TalkInputPointer(World, Frame, Test.ClickPoint, true);
				JournalTestPass(Name, TEXT("mouse down on Cancel sent"));
				break;
			}
			const bool bUp = TalkInputPointer(World, Frame, Test.ClickPoint, false);
			if (Book->OptionsMode())
			{
				JournalTestFail(Test, Name, FString::Printf(TEXT("mouse up sent (handled=%d) and the overlay is still "
					"up"), bUp ? 1 : 0), World, Frame);
				return JournalTestFinish(Test);
			}
			JournalTestPass(Name, TEXT("Cancel left the overlay; the book of the topic is still shown"));
			break;
		}
		case 22:
		{
			const bool bSent = TalkInputKey(EKeys::J, true);
			JournalTestPass(Name, FString::Printf(TEXT("J down sent through Slate, handled=%d"), bSent ? 1 : 0));
			break;
		}
		case 23:
		{
			const bool bSent = TalkInputKey(EKeys::J, false);
			if (Ui->IsJournalOpen())
			{
				JournalTestFail(Test, Name, FString::Printf(TEXT("J up sent (handled=%d) and the book is still "
					"open"), bSent ? 1 : 0), World, Frame);
				return JournalTestFinish(Test);
			}
			JournalTestPass(Name, FString::Printf(TEXT("the J key closed the book; %d windows in the stack"),
				Ui->WindowCount()));
			break;
		}
		case 24:
		{
			FString StoreError;
			const MwDialogue::FStore* Store = State->DialogueStore(*Game->Content, StoreError);
			int32 Added = 0;
			if (Store != nullptr)
			{
				for (const int32 Index : JournalTestMoreIndices)
				{
					if (State->AddJournalEntry(*Store, JournalTestMoreQuest, Index, TEXT("player")).bAdded)
					{
						++Added;
					}
				}
			}
			if (Added < 4)
			{
				JournalTestFail(Test, Name, FString::Printf(TEXT("only %d entries of %s were added"), Added,
					JournalTestMoreQuest), World, nullptr);
				return JournalTestFinish(Test);
			}
			JournalTestPass(Name, FString::Printf(TEXT("%d entries of %s more: the journal holds %d entries"), Added,
				JournalTestMoreQuest, State->JournalEntries().Num()));
			break;
		}
		case 25:
		{
			const bool bSent = TalkInputKey(EKeys::J, true);
			JournalTestPass(Name, FString::Printf(TEXT("J down sent again, handled=%d"), bSent ? 1 : 0));
			break;
		}
		case 26:
		{
			const bool bSent = TalkInputKey(EKeys::J, false);
			if (!Ui->IsJournalOpen() || !Book.IsValid() || Book->PageCount() < 4)
			{
				JournalTestFail(Test, Name, FString::Printf(TEXT("J up sent (handled=%d): open=%d, %d pages"),
					bSent ? 1 : 0, Ui->IsJournalOpen() ? 1 : 0, Book.IsValid() ? Book->PageCount() : -1), World,
					Frame);
				return JournalTestFinish(Test);
			}
			Test.PageBefore = Book->Page();
			JournalTestPass(Name, FString::Printf(TEXT("the book opened on its last pair again: %d pages, page %d"),
				Book->PageCount(), Book->Page()));
			break;
		}
		case 27:
		case 28:
		{
			if (!Book->ButtonCenter(TEXT("PrevPageBTN"), Test.ClickPoint))
			{
				JournalTestFail(Test, Name, TEXT("the book has no Prev button"), World, Frame);
				return JournalTestFinish(Test);
			}
			if (Test.Step == 27)
			{
				Test.ClickPoint = TalkInputScreenPoint(Frame, Test.ClickPoint);
				TalkInputPointer(World, Frame, Test.ClickPoint, true);
				JournalTestPass(Name, TEXT("mouse down on Prev sent"));
				break;
			}
			const bool bUp = TalkInputPointer(World, Frame, Test.ClickPoint, false);
			if (Book->Page() != Test.PageBefore - 2)
			{
				JournalTestFail(Test, Name, FString::Printf(TEXT("mouse up sent (handled=%d) and the page is %d, "
					"not %d"), bUp ? 1 : 0, Book->Page(), Test.PageBefore - 2), World, Frame);
				return JournalTestFinish(Test);
			}
			JournalTestPass(Name, FString::Printf(TEXT("Prev moved to page %d of %d"), Book->Page(),
				Book->PageCount()));
			break;
		}
		case 29:
		case 30:
		{
			if (!Book->ButtonCenter(TEXT("NextPageBTN"), Test.ClickPoint))
			{
				JournalTestFail(Test, Name, TEXT("the book has no Next button"), World, Frame);
				return JournalTestFinish(Test);
			}
			if (Test.Step == 29)
			{
				Test.ClickPoint = TalkInputScreenPoint(Frame, Test.ClickPoint);
				TalkInputPointer(World, Frame, Test.ClickPoint, true);
				JournalTestPass(Name, TEXT("mouse down on Next sent"));
				break;
			}
			const bool bUp = TalkInputPointer(World, Frame, Test.ClickPoint, false);
			if (Book->Page() != Test.PageBefore)
			{
				JournalTestFail(Test, Name, FString::Printf(TEXT("mouse up sent (handled=%d) and the page is %d, "
					"not %d"), bUp ? 1 : 0, Book->Page(), Test.PageBefore), World, Frame);
				return JournalTestFinish(Test);
			}
			JournalTestPass(Name, FString::Printf(TEXT("Next moved back to page %d of %d"), Book->Page(),
				Book->PageCount()));
			break;
		}
		default:
		{
			TalkInputKey(EKeys::J, true);
			const bool bSent = TalkInputKey(EKeys::J, false);
			if (Ui->IsJournalOpen())
			{
				JournalTestFail(Test, Name, FString::Printf(TEXT("J sent (handled=%d) and the book is still open"),
					bSent ? 1 : 0), World, Frame);
				return JournalTestFinish(Test);
			}
			JournalTestPass(Name, TEXT("the J key closed the book again"));
			return JournalTestFinish(Test);
		}
		}

		++Test.Step;
		Test.Settle = JournalTestSettleFrames;
		return true;
	}
}

static FAutoConsoleCommandWithWorldAndArgs GMwJournalTest(
	TEXT("mw.journal_test"),
	TEXT("Opens the journal book with the J key after the ring quest is in the journal, and walks it with the "
		"pointer of a player: checks the opening spread against the reference section "
		"text, the link ring, the Topics index, the letter R, the row ring, Cancel, Prev and Next, and the J key "
		"that closes. Logs PASS or FAIL per step and at the end; 'quit' exits afterwards (code 1 on a failure)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
{
	FJournalTest Test;
	Test.bQuit = Args.Contains(TEXT("quit"));
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Test](float) mutable -> bool
	{
		return JournalTestStep(Test);
	}));
}));


namespace
{
	using FDoorTest = FMwDoorTestState;
	using EDoorStage = FMwDoorTestState::EStage;

	// The census office of Seyda Neen and the island cell its door stands in.
	const TCHAR* OfficeName = TEXT("Seyda Neen, Census and Excise Office");
	const FIntPoint OfficeGrid(-2, -9);
	// A stage that takes longer (a map load included) fails the test.
	constexpr double StageTimeoutS = 120.0;
	constexpr double ArriveToleranceCm = 50.0;
	// Frames the pawn gets to see the door after it is put in front of it.
	constexpr int32 LookFrames = 30;

	void Enter(FDoorTest& Test, EDoorStage Stage)
	{
		Test.Stage = Stage;
		Test.Frames = 0;
		Test.StageStarted = FPlatformTime::Seconds();
	}

	void Finish(UMwGameInstance* Instance)
	{
		const bool bQuit = Instance->DoorTest->bQuit, bFailed = Instance->DoorTest->bFailed;
		UE_LOG(LogMw, Display, TEXT("door_test %s"), bFailed ? TEXT("FAILED") : TEXT("passed"));
		Instance->DoorTest.Reset();
		if (bQuit)
		{
			// As in CrawlDone: only a forced exit keeps the failure status on Windows.
			FPlatformMisc::RequestExitWithStatus(bFailed, bFailed ? 1 : 0);
		}
	}

	bool Fail(UMwGameInstance* Instance, const FString& Text)
	{
		UE_LOG(LogMw, Error, TEXT("door_test: %s"), *Text);
		Instance->DoorTest->bFailed = true;
		Finish(Instance);
		return false;
	}

	// Puts the pawn in front of the door, looking at the middle of its box: the first side (along the box axes)
	// from which the ray reaches the box and nothing stands between. False if no side is clear.
	bool PlaceInFront(UWorld* World, APawn* Pawn, const UMwDoorComponent* Door)
	{
		const UBoxComponent* Box = Door->Box;
		if (!Box || !Pawn->GetController())
		{
			return false;
		}
		const FVector Centre = Box->GetComponentLocation();
		const FVector Extent = Box->GetScaledBoxExtent();
		const FVector Axes[] = {Box->GetForwardVector(), -Box->GetForwardVector(), Box->GetRightVector(), -Box->GetRightVector()};
		const double Halves[] = {Extent.X, Extent.X, Extent.Y, Extent.Y};
		for (int32 Side = 0; Side < UE_ARRAY_COUNT(Axes); ++Side)
		{
			const FVector Flat = FVector(Axes[Side].X, Axes[Side].Y, 0.0).GetSafeNormal();
			const double Distance = Halves[Side] + 100.0;
			if (Flat.IsNearlyZero() || Distance > AMwFlyPawn::LookDistanceCm - 20.0)
			{
				continue;
			}
			const FVector From = Centre + Flat * Distance;
			FCollisionQueryParams Params(SCENE_QUERY_STAT(MwDoorTest), false, Pawn);
			FHitResult Hit;
			const bool bReaches = World->LineTraceSingleByChannel(Hit, From, Centre, ECC_Visibility, Params) && Hit.GetComponent() == Box;
			Params.AddIgnoredComponent(Box);
			if (!bReaches || World->LineTraceTestByChannel(Centre, From, ECC_Visibility, Params))
			{
				continue;
			}
			Pawn->SetActorLocation(From, false, nullptr, ETeleportType::TeleportPhysics);
			Pawn->GetController()->SetControlRotation((Centre - From).Rotation());
			return true;
		}
		return false;
	}

	// Waits until the pawn's ray finds the door, then goes through it as E does. False if the test failed here.
	bool LookAndUse(FDoorTest& Test, UWorld* World, AMwFlyPawn* Pawn, const AMwGameMode* Mode, EDoorStage Next)
	{
		UMwDoorComponent* Door = Cast<UMwDoorComponent>(Test.Door.ResolveObjectPtr());
		if (!Door)
		{
			UE_LOG(LogMw, Error, TEXT("door_test: the door is gone"));
			return false;
		}
		if (Pawn->GetLookedAtDoor() != Door && ++Test.Frames < LookFrames)
		{
			return true;
		}
		if (Pawn->GetLookedAtDoor() != Door)
		{
			// Goes on through the door: the travel is checked even if the look failed.
			UE_LOG(LogMw, Error, TEXT("door_test: the pawn's ray did not find the door at %s in %d frames"), *Door->GetComponentLocation().ToString(), LookFrames);
			Test.bFailed = true;
		}
		const UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
		const FMwTravelTarget Target = MwTravelFromDoor(Door->Door, Mode->GetScene().Index);
		Test.Label = MwDoorLabel(Door->Door, Mode->GetScene().Index);
		UE_LOG(LogMw, Display, TEXT("door_test: on %s pawn=%s looks at the door at %s to '%s' (HUD '%s')"),
			*UGameplayStatics::GetCurrentLevelName(World, true), *Pawn->GetActorLocation().ToString(), *Door->GetComponentLocation().ToString(),
			*Test.Label, Ui ? *Ui->LookLabel() : TEXT("no ui"));
		if (Target.Kind == EMwCellKind::None || !Target.PosMw.IsSet() || !Pawn->UseDoor(Door))
		{
			UE_LOG(LogMw, Error, TEXT("door_test: the door to '%s' does not travel"), *Door->Door.Cell);
			return false;
		}
		Test.Expected = MwPawnAt(Target.PosMw.GetValue());
		Test.FromWorld = FObjectKey(World);
		Test.Started = FPlatformTime::Seconds();
		Enter(Test, Next);
		return true;
	}

	// The travel has landed: the pawn against the door's destination at eye height, and how long it took.
	void Arrive(FDoorTest& Test, UWorld* World, const APawn* Pawn)
	{
		const double Seconds = FPlatformTime::Seconds() - Test.Started;
		const double Distance = FVector::Dist(Pawn->GetActorLocation(), Test.Expected);
		const bool bClose = Distance <= ArriveToleranceCm;
		UE_LOG(LogMw, Display, TEXT("door_test: arrived in '%s' on %s pawn=%s expected=%s distance=%.1f cm (%s) time=%.2f s"),
			*Test.Label, *UGameplayStatics::GetCurrentLevelName(World, true), *Pawn->GetActorLocation().ToString(), *Test.Expected.ToString(),
			Distance, bClose ? TEXT("ok") : TEXT("FAIL"), Seconds);
		Test.bFailed |= !bClose;
		Test.FromWorld = FObjectKey();
	}

	// The door of the world nearest to a point that leads to the island.
	UMwDoorComponent* NearestExit(UWorld* World, const FVector& From)
	{
		UMwDoorComponent* Best = nullptr;
		for (TActorIterator<AMwCell> It(World); It; ++It)
		{
			TArray<UMwDoorComponent*> Doors;
			It->GetComponents(Doors);
			for (UMwDoorComponent* Door : Doors)
			{
				if (Door->Door.Cell.IsEmpty() && (!Best || FVector::DistSquared(Door->GetComponentLocation(), From) < FVector::DistSquared(Best->GetComponentLocation(), From)))
				{
					Best = Door;
				}
			}
		}
		return Best;
	}

	// One step of mw.door_test; false when it is over. The state lives in the game instance across map loads.
	bool DoorTestStep()
	{
		UWorld* World = GameWorld();
		UMwGameInstance* Instance = World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
		if (!Instance)
		{
			return true;
		}
		if (!Instance->DoorTest.IsSet())
		{
			return false;
		}
		FDoorTest& Test = Instance->DoorTest.GetValue();
		if (FPlatformTime::Seconds() - Test.StageStarted > StageTimeoutS)
		{
			return Fail(Instance, FString::Printf(TEXT("stage %d took over %.0f s"), int32(Test.Stage), StageTimeoutS));
		}
		AMwGameMode* Mode = Cast<AMwGameMode>(World->GetAuthGameMode());
		if (Mode)
		{
			Mode->SetFlying(true);
		}
		AMwFlyPawn* Pawn = World->GetFirstPlayerController() ? Cast<AMwFlyPawn>(World->GetFirstPlayerController()->GetPawn()) : nullptr;
		// A travel in flight lands when the next map's scene is ready.
		if ((Test.FromWorld != FObjectKey() && FObjectKey(World) == Test.FromWorld) || !Mode || !Mode->IsSceneReady() || !Pawn)
		{
			return true;
		}
		switch (Test.Stage)
		{
		case EDoorStage::ToOffice:
		{
			const AMwCell* Cell = World->GetSubsystem<UMwWorldSubsystem>()->FindCell(OfficeGrid);
			if (!Cell)
			{
				if (Test.Frames > 0)
				{
					return Fail(Instance, FString::Printf(TEXT("cell %d,%d is not loaded after the travel to it"), OfficeGrid.X, OfficeGrid.Y));
				}
				// On the other map or far away: to the office's cell first.
				Test.Frames = 1;
				Test.FromWorld = FObjectKey(World);
				Instance->Travel(World, MwTravelTargetFor(Mode->GetScene().Index, FString::Printf(TEXT("%d,%d"), OfficeGrid.X, OfficeGrid.Y)));
				return true;
			}
			Test.FromWorld = FObjectKey();
			TArray<UMwDoorComponent*> Doors;
			Cell->GetComponents(Doors);
			UMwDoorComponent* const* Office = Doors.FindByPredicate([](const UMwDoorComponent* Door) { return Door->Door.Cell.Equals(OfficeName, ESearchCase::IgnoreCase); });
			if (!Office)
			{
				return Fail(Instance, FString::Printf(TEXT("no door to '%s' in cell %d,%d"), OfficeName, OfficeGrid.X, OfficeGrid.Y));
			}
			if (!PlaceInFront(World, Pawn, *Office))
			{
				return Fail(Instance, TEXT("no clear side in front of the office door"));
			}
			Test.Door = FObjectKey(*Office);
			Enter(Test, EDoorStage::LookOffice);
			return true;
		}
		case EDoorStage::LookOffice:
		case EDoorStage::LookExit:
			if (!LookAndUse(Test, World, Pawn, Mode, Test.Stage == EDoorStage::LookOffice ? EDoorStage::Entering : EDoorStage::Leaving))
			{
				return Fail(Instance, TEXT("stopped at a door"));
			}
			return true;
		case EDoorStage::Entering:
		{
			Arrive(Test, World, Pawn);
			UMwDoorComponent* Exit = NearestExit(World, Pawn->GetActorLocation());
			if (!Exit)
			{
				return Fail(Instance, TEXT("no door to the island in the office"));
			}
			if (!PlaceInFront(World, Pawn, Exit))
			{
				return Fail(Instance, TEXT("no clear side in front of the way out"));
			}
			Test.Door = FObjectKey(Exit);
			Enter(Test, EDoorStage::LookExit);
			return true;
		}
		case EDoorStage::Leaving:
			Arrive(Test, World, Pawn);
			Finish(Instance);
			return false;
		}
		return false;
	}
}

static FAutoConsoleCommandWithWorldAndArgs GMwDoorTest(
	TEXT("mw.door_test"),
	TEXT("Goes through the door of the Seyda Neen census office and out by its nearest door to the island, logging cells, positions, distances and times; 'quit' exits afterwards (code 1 on a failure)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		FDoorTest State;
		State.bQuit = Args.Contains(TEXT("quit"));
		State.StageStarted = FPlatformTime::Seconds();
		bool bArmed = false;
		// -ExecCmds runs before the game world exists: wait for its game instance, then step until the test is over.
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([State, bArmed](float) mutable
		{
			if (!bArmed)
			{
				UWorld* World = GameWorld();
				UMwGameInstance* Instance = World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
				if (!Instance)
				{
					return true;
				}
				// Both state machines travel: one at a time, as mw.crawl checks.
				if (Instance->DoorTest.IsSet() || Instance->Crawl.IsSet())
				{
					UE_LOG(LogMw, Warning, TEXT("mw.door_test: a door test or crawl is already running"));
					return false;
				}
				Instance->DoorTest = State;
				if (UWorld* W = GameWorld())
				{
					if (AMwGameMode* Mode = Cast<AMwGameMode>(W->GetAuthGameMode()))
					{
						Mode->SetFlying(true);
					}
				}
				bArmed = true;
			}
			return DoorTestStep();
		}));
	}));

namespace
{
	/* mw.start_test (runtime step 26 portion 1): the game starts in the state the character creation chain of
	   Morrowind.esm leaves. The steps ask what the design names: the pawn stands outside the Census and Excise
	   Office where its exit door puts the player; the inventory holds the package, the directions and the gold;
	   the journal knows A1_1_FindSpymaster 1; the door of the office opens into Sellus Gravius, whose greeting is
	   not the one that asks for papers and who answers the topic "duties"; and the door out of his room lets the
	   player out. The keys are the input of a player (Slate, as mw.talk_input_test sends them). */

	struct FStartTest
	{
		FString Failed;
		bool bQuit = false;
		int32 Step = 0;
		int32 Settle = 0;
		int32 Frames = 0;
		// The world the test travelled from: a new one means the travel is over.
		FObjectKey FromWorld;
		FWeakObjectPtr ExitDoor;
		// The person of Sellus Gravius and the frames the test has spent making the pawn look at him.
		TWeakObjectPtr<UMwActorColliderComponent> Captain;
		int32 FaceTries = 0;
	};

	constexpr int32 StartSettleFrames = 4;
	constexpr int32 StartStageFrames = 900;
	constexpr double StartArriveToleranceCm = 400.0;
	const TCHAR* StartCaptainId = TEXT("chargen captain");	// the NPC_ record of Sellus Gravius
	const TCHAR* StartPapersGreeting = TEXT("Who are you? Where are your papers?");
	const TCHAR* StartPackageId = TEXT("bk_a1_1_caiuspackage");
	const TCHAR* StartDirectionsId = TEXT("bk_a1_1_directionscaiuscosades");
	const TCHAR* StartGoldId = TEXT("gold_001");
	const TCHAR* StartQuestName = TEXT("A1_1_FindSpymaster");
	const TCHAR* StartTopicName = TEXT("duties");

	const TCHAR* StartStepName(int32 Step)
	{
		static const TCHAR* Names[] = {
			TEXT("start_position"), TEXT("inventory_and_journal"), TEXT("to_office"), TEXT("face_captain"),
			TEXT("space_down"), TEXT("space_up"), TEXT("greeting_and_topics"), TEXT("escape_down"),
			TEXT("escape_up"), TEXT("exit_door"), TEXT("door_space_down"), TEXT("door_space_up"), TEXT("outside")};
		return Step >= 0 && Step < UE_ARRAY_COUNT(Names) ? Names[Step] : TEXT("step");
	}

	void StartPass(const TCHAR* Name, const FString& Detail)
	{
		UE_LOG(LogMw, Display, TEXT("start_test %s: PASS %s"), Name, *Detail);
	}

	void StartFail(FStartTest& Test, const TCHAR* Name, const FString& Detail, UWorld* World)
	{
		Test.Failed = FString::Printf(TEXT("%s: %s"), Name, *Detail);
		UE_LOG(LogMw, Error, TEXT("start_test %s: FAIL %s | %s"), Name, *Detail,
			   World ? *CurrentCellText(World) : TEXT("no world"));
	}

	bool StartFinish(FStartTest& Test)
	{
		if (Test.Failed.IsEmpty())
		{
			UE_LOG(LogMw, Display, TEXT("start_test: PASS"));
		}
		else
		{
			UE_LOG(LogMw, Error, TEXT("start_test: FAIL %s"), *Test.Failed);
		}
		if (Test.bQuit)
		{
			const bool bFailed = !Test.Failed.IsEmpty();
			FPlatformMisc::RequestExitWithStatus(bFailed, bFailed ? 1 : 0);
		}
		return false;
	}

	// The text of the greeting the window shows first (FMwDialogueEntry::EKind::Greeting).
	FString StartGreeting(const FMwDialogueView& View)
	{
		for (const FMwDialogueEntry& Entry : View.History)
		{
			if (Entry.Kind != FMwDialogueEntry::EKind::Greeting)
			{
				continue;
			}
			FString Text;
			for (const FMwDialogueRun& Run : Entry.Runs)
			{
				Text += Run.Text;
			}
			return Text;
		}
		return FString();
	}

	bool StartStep(FStartTest& Test)
	{
		UWorld* World = GameWorld();
		const AMwGameMode* Mode = World ? Cast<AMwGameMode>(World->GetAuthGameMode()) : nullptr;
		UMwWorldSubsystem* Loader = World ? World->GetSubsystem<UMwWorldSubsystem>() : nullptr;
		UMwGameInstance* Instance = World ? World->GetGameInstance<UMwGameInstance>() : nullptr;
		if (!World || !Mode || !Mode->IsSceneReady() || !Loader || !Loader->IsIdle() || !Instance)
		{
			if (--Test.Frames > 0)
			{
				return true;
			}
			StartFail(Test, TEXT("world"), TEXT("the scene and the loader did not come ready"), World);
			return StartFinish(Test);
		}
		if (Test.Settle > 0)
		{
			--Test.Settle;
			return true;
		}
		UMwWorldState* State = UMwWorldState::Get(World);
		UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
		APawn* Pawn = World->GetFirstPlayerController() != nullptr
							? World->GetFirstPlayerController()->GetPawn()
							: nullptr;
		if (State == nullptr || Ui == nullptr || Pawn == nullptr)
		{
			StartFail(Test, StartStepName(Test.Step), TEXT("no world state, no interface or no walking pawn"), World);
			return StartFinish(Test);
		}
		const TCHAR* Name = StartStepName(Test.Step);

		switch (Test.Step)
		{
		case 0: // the pawn stands outside the office, where its exit door puts it
		{
			const FMwStartState& Start = State->StartAfterCharGen();
			if (!Start.bValid)
			{
				StartFail(Test, Name, TEXT("config/start_after_chargen.json was not read"), World);
				return StartFinish(Test);
			}
			const FVector At = MwCoords::ToMwPosition(Pawn->GetActorLocation());
			const FIntPoint Grid = MwCoords::GridOf(At);
			const FString Key = FString::Printf(TEXT("%d,%d"), Grid.X, Grid.Y);
			const double Away = FVector::Dist(FVector(At.X, At.Y, At.Z - MwPawnEyeCm),
													 FVector(Start.Pos.X, Start.Pos.Y, Start.Pos.Z));
			if (Key != Start.Cell || Away > StartArriveToleranceCm)
			{
				StartFail(Test, Name, FString::Printf(TEXT("the pawn is in %s %.0f cm from the door's place %s "
												   "%.1f,%.1f,%.1f"), *Key, Away, *Start.Cell,
												   Start.Pos.X, Start.Pos.Y, Start.Pos.Z), World);
				return StartFinish(Test);
			}
			StartPass(Name, FString::Printf(TEXT("the pawn stands in %s %.0f cm from %s"), *Key, Away, *Start.Cell));
			break;
		}
		case 1: // what the chain gives and does not take back, and the journal it writes
		{
			const int32 Package = State->Count(StartPackageId);
			const int32 Directions = State->Count(StartDirectionsId);
			const int32 Gold = State->Count(StartGoldId);
			const int32 Index = State->JournalIndex(StartQuestName);
			if (Package < 1 || Directions < 1 || Gold != 87 || Index != 1)
			{
				StartFail(Test, Name, FString::Printf(TEXT("package=%d directions=%d gold=%d journal %s=%d"), Package,
													 Directions, Gold, StartQuestName, Index), World);
				return StartFinish(Test);
			}
			if (!State->KnowsTopic(StartTopicName))
			{
				StartFail(Test, Name, TEXT("the player does not know the topic 'duties'"), World);
				return StartFinish(Test);
			}
			StartPass(Name, FString::Printf(TEXT("package=%d directions=%d gold=%d journal %s=%d, the topic "
											 "'duties' is known"), Package, Directions, Gold, StartQuestName, Index));
			break;
		}
		case 2: // into the office, through the game's own travel
		{
			Test.FromWorld = FObjectKey(World);
			Instance->Travel(World, MwTravelTargetFor(Mode->GetScene().Index, FString(OfficeName)));
			Test.Frames = StartStageFrames;
			break;
		}
		case 3: // the office is built: stand in front of Sellus Gravius and look at him
		{
			if (FObjectKey(World) == Test.FromWorld)
			{
				return true; // still the map the test left
			}
			Test.FromWorld = FObjectKey();
			UMwActorColliderComponent* Captain = TalkInputFindActor(World, StartCaptainId);
			if (Captain == nullptr)
			{
				StartFail(Test, Name, TEXT("no built person of 'chargen captain' in the office"), World);
				return StartFinish(Test);
			}
			if (!TalkInputFace(World, Captain))
			{
				StartFail(Test, Name, TEXT("the look ray of the pawn does not reach Sellus Gravius"), World);
				return StartFinish(Test);
			}
			Test.Captain = Captain;
			Test.Settle = StartSettleFrames;
			StartPass(Name, TEXT("the pawn looks at Sellus Gravius"));
			break;
		}
		case 4:
		{
			/* Space activates what the *pawn* sees, not what the test traced: AMwWalkPawn::Tick writes its own look
			   target from the camera every frame, and mw.talk_input_test shows the ray of the pawn is the one Space
			   answers to. So the step asks that target before it sends the key, and stands the pawn again when the
			   pawn has slid or fallen out of it. */
			const AMwWalkPawn* Walk = Cast<AMwWalkPawn>(Pawn);
			const FMwLookTarget Look = Walk != nullptr ? Walk->MwLookedAt() : FMwLookTarget();
			if (Look.Actor.Get() != Test.Captain.Get())
			{
				if (++Test.FaceTries > 8 || !TalkInputFace(World, Test.Captain.Get()))
				{
					StartFail(Test, Name, FString::Printf(TEXT("the pawn looks at %s, not at Sellus Gravius"),
															 Look.IsEmpty() ? TEXT("nothing") : *Look.Describe()), World);
					return StartFinish(Test);
				}
				Test.Settle = StartSettleFrames;
				return true;
			}
			const bool bSent = TalkInputKey(EKeys::SpaceBar, true);
			StartPass(Name, FString::Printf(TEXT("SpaceBar down sent through Slate, handled=%d; the pawn looks at %s"),
											  bSent ? 1 : 0, *Look.Describe()));
			break;
		}
		case 5:
		{
			const bool bSent = TalkInputKey(EKeys::SpaceBar, false);
			const TSharedPtr<FMwUiDialogueWindow> Window = Ui->DialogueWindow();
			if (!Window.IsValid())
			{
				StartFail(Test, Name, FString::Printf(TEXT("SpaceBar up sent (handled=%d) and no dialogue window is "
													   "open"), bSent ? 1 : 0), World);
				return StartFinish(Test);
			}
			Test.Settle = StartSettleFrames;
			StartPass(Name, TEXT("the Space key opened a conversation"));
			break;
		}
		case 6: // the greeting is not the one that asks for papers, and 'duties' is in the list
		{
			const TSharedPtr<FMwUiDialogueWindow> Window = Ui->DialogueWindow();
			if (!Window.IsValid())
			{
				StartFail(Test, Name, TEXT("the conversation closed"), World);
				return StartFinish(Test);
			}
			const FMwDialogueView& View = Window->ControllerRef()->View();
			const FString Greeting = StartGreeting(View);
			if (Greeting.IsEmpty())
			{
				StartFail(Test, Name, TEXT("the window shows no greeting"), World);
				return StartFinish(Test);
			}
			if (Greeting.Contains(StartPapersGreeting))
			{
				StartFail(Test, Name, FString::Printf(TEXT("the captain still asks for the papers: '%s'"), *Greeting),
						World);
				return StartFinish(Test);
			}
			if (!View.Topics.ContainsByPredicate([](const FString& Topic) { return Topic.Equals(StartTopicName, ESearchCase::IgnoreCase); }))
			{
				StartFail(Test, Name, FString::Printf(TEXT("'duties' is not in the %d topics the window lists"),
													 View.Topics.Num()), World);
				return StartFinish(Test);
			}
			StartPass(Name, FString::Printf(TEXT("'%s' (%d topics, 'duties' among them)"), *Greeting.Left(60),
											 View.Topics.Num()));
			break;
		}
		case 7:
		{
			TalkInputKey(EKeys::Escape, true);
			break;
		}
		case 8:
		{
			const bool bSent = TalkInputKey(EKeys::Escape, false);
			// The window of the conversation is closed by the stack, which sends goodbye; the subsystem answers whether
			// a conversation is open (the same question mw.talk_input_test asks).
			if (Ui->IsDialogueOpen())
			{
				StartFail(Test, Name, FString::Printf(TEXT("Escape sent (handled=%d) and the conversation is still "
												  "open"), bSent ? 1 : 0), World);
				return StartFinish(Test);
			}
			Test.Settle = StartSettleFrames;
			StartPass(Name, TEXT("the conversation is closed"));
			break;
		}
		case 9: // the door out of the captain's room, in front of the pawn
		{
			UMwDoorComponent* Door = NearestExit(World, Pawn->GetActorLocation());
			if (Door == nullptr)
			{
				StartFail(Test, Name, TEXT("no door to the island in the office"), World);
				return StartFinish(Test);
			}
			if (!PlaceInFront(World, Pawn, Door))
			{
				StartFail(Test, Name, TEXT("no clear side in front of the way out"), World);
				return StartFinish(Test);
			}
			Test.ExitDoor = Door;
			Test.FromWorld = FObjectKey(World);
			Test.Settle = StartSettleFrames;
			StartPass(Name, FString::Printf(TEXT("the pawn stands in front of the exit door at %s"),
											  *Door->GetComponentLocation().ToString()));
			break;
		}
		case 10:
		{
			TalkInputKey(EKeys::SpaceBar, true);
			break;
		}
		case 11:
		{
			const bool bSent = TalkInputKey(EKeys::SpaceBar, false);
			UE_LOG(LogMw, Display, TEXT("start_test: Space on the exit door sent through Slate, handled=%d"),
				   bSent ? 1 : 0);
			Test.Frames = StartStageFrames;
			break;
		}
		case 12: // the door let the player out: the island cell of its destination
		{
			if (FObjectKey(World) == Test.FromWorld)
			{
				return true;
			}
			const FVector At = MwCoords::ToMwPosition(Pawn->GetActorLocation());
			const FIntPoint Grid = MwCoords::GridOf(At);
			const FString Key = FString::Printf(TEXT("%d,%d"), Grid.X, Grid.Y);
			const FString Wanted = State->StartAfterCharGen().Cell;
			if (Key != Wanted)
			{
				StartFail(Test, Name, FString::Printf(TEXT("the exit door left the pawn in %s, not in %s"), *Key,
												 *Wanted), World);
				return StartFinish(Test);
			}
			StartPass(Name, FString::Printf(TEXT("the exit door changed the cell to %s"), *Key));
			break;
		}
		default:
			StartPass(Name, TEXT("every step passed"));
			return StartFinish(Test);
		}

		++Test.Step;
		Test.Settle = Test.Settle > 0 ? Test.Settle : 0;
		Test.Frames = StartStageFrames;
		return true;
	}
}

static FAutoConsoleCommandWithWorldAndArgs GMwStartTest(
	TEXT("mw.start_test"),
	TEXT("Checks that the game starts in the state the character creation chain leaves: the pawn outside the census "
		"office where its exit door puts it, the package, the directions and 87 gold in the inventory, the journal "
		"A1_1_FindSpymaster 1, a conversation with Sellus Gravius whose greeting does not ask for papers and whose "
		"topics hold 'duties', and the door out of his room letting the player out. The keys go through Slate as a "
		"player's do. Logs PASS or FAIL per step and at the end; 'quit' exits afterwards (code 1 on a failure)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
{
	FStartTest Test;
	Test.bQuit = Args.Contains(TEXT("quit"));
	Test.Frames = 1800;
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Test](float) mutable -> bool
	{
		return StartStep(Test);
	}));
}));

namespace
{
	// A step that takes longer (a map load included) fails: the crawl goes on to the next interior.
	constexpr double CrawlTimeoutS = 30.0;

	// mw.crawl lines. A cell fails when the game mode could not build it ("build: <reason>"), it did not become ready in
	// time ("timeout"), it is not the interior asked for ("wrong_cell"), it lost refs or doors on the way
	// (dropped= and dropped_doors= of its load stats), or the walking pawn fell ("fell" ...); failed= is 1 for the first four,
	// else the dropped count.
	void CrawlDone(UMwGameInstance* Instance)
	{
		FMwCrawlState& Crawl = Instance->Crawl.GetValue();
		TArray<double> Sorted = Crawl.TimesMs;
		Sorted.Sort();
		const int32 Cells = Sorted.Num();
		const double Median = Cells == 0 ? 0.0 : (Sorted[(Cells - 1) / 2] + Sorted[Cells / 2]) / 2.0;
		for (const FString& Line : Crawl.FailedList)
		{
			UE_LOG(LogMw, Display, TEXT("crawl failed %s"), *Line);
		}
		UE_LOG(LogMw, Display, TEXT("%s done cells=%d failed=%d median_ms=%.0f max_ms=%.0f"), Crawl.bStress ? TEXT("travel_stress") : TEXT("crawl"), Cells, Crawl.Failed, Median, Cells == 0 ? 0.0 : Sorted.Last());
		const bool bQuit = Crawl.bQuit, bFailed = Crawl.Failed > 0;
		Instance->Crawl.Reset();
		if (bQuit)
		{
			// A clean exit loses the status on Windows (PostQuitMessage is not the process exit code): force it on failure,
			// the log is flushed first.
			FPlatformMisc::RequestExitWithStatus(bFailed, bFailed ? 1 : 0);
		}
	}

	// One step of mw.crawl; false when it is over. The state lives in the game instance across map loads.
	bool CrawlStep()
	{
		UWorld* World = GameWorld();
		UMwGameInstance* Instance = World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
		if (!Instance)
		{
			return true;
		}
		if (!Instance->Crawl.IsSet())
		{
			return false;
		}
		FMwCrawlState& Crawl = Instance->Crawl.GetValue();
		const double Now = FPlatformTime::Seconds();
		if (Crawl.bSettling)
		{
			if (Now - Crawl.SettleStarted < 2.0)
			{
				return true;
			}
			const FString& Name = Crawl.Names[Crawl.Next];
			AMwWalkPawn* WalkPawn = nullptr;
			if (World->GetFirstPlayerController())
			{
				WalkPawn = Cast<AMwWalkPawn>(World->GetFirstPlayerController()->GetPawn());
			}
			int32 Failed = 0;
			FString Why;
			if (!WalkPawn)
			{
				Failed = 1;
				Why = TEXT(" fell: no_walk_pawn");
			}
			else
			{
				const double PawnZ = WalkPawn->GetActorLocation().Z;
				if (PawnZ < Crawl.CellMinZ - 100.0)
				{
					Failed = 1;
					Why = FString::Printf(TEXT(" fell: z=%.0f min_z=%.0f"), PawnZ, Crawl.CellMinZ);
				}
				else if (WalkPawn->GetRecoveries() > 0)
				{
					Failed = 1;
					Why = FString::Printf(TEXT(" fell: recoveries=%d"), WalkPawn->GetRecoveries());
				}
			}
			UE_LOG(LogMw, Display, TEXT("crawl %d %s ms=%.0f lights=%d doors=%d failed=%d%s"), Crawl.Next, *Name, Crawl.PendingMs, Crawl.PendingLights, Crawl.PendingDoors, Failed, *Why);
			if (Failed > 0)
			{
				Crawl.FailedList.Add(FString::Printf(TEXT("%d %s:%s"), Crawl.Next, *Name, *Why));
			}
			Crawl.TimesMs.Add(Crawl.PendingMs);
			Crawl.Failed += Failed > 0 ? 1 : 0;
			Crawl.bSettling = false;
			++Crawl.Next;
		}
		if (Crawl.bTravelling)
		{
			AMwGameMode* Mode = Cast<AMwGameMode>(World->GetAuthGameMode());
			if (Mode)
			{
				Mode->SetFlying(true);
			}
			const bool bTimedOut = Now - Crawl.Started > CrawlTimeoutS;
			const AMwFlyPawn* Pawn = World->GetFirstPlayerController() ? Cast<AMwFlyPawn>(World->GetFirstPlayerController()->GetPawn()) : nullptr;
			// A travel in flight lands when the next map's scene is ready.
			bool bLanded = Mode && Mode->HasScene() && FObjectKey(World) != Crawl.FromWorld && Mode->IsSceneReady() && Pawn;
			if (Crawl.bStress && Crawl.StressDelayMs >= 0.0)
			{
				// Leave while the map is still loading: the teardown must cope with work in flight.
				const bool bArrived = Mode && FObjectKey(World) != Crawl.FromWorld;
				if (bArrived && Crawl.ArrivedAt == 0.0)
				{
					Crawl.ArrivedAt = Now;
				}
				bLanded = bArrived && (Now - Crawl.ArrivedAt) * 1000.0 >= Crawl.StressDelayMs;
			}
			const bool bBuildFailed = !Crawl.BuildError.IsEmpty();
			if (!bLanded && !bTimedOut && !bBuildFailed)
			{
				return true;
			}
			const FString& Name = Crawl.Names[Crawl.Next];
			const double Ms = (Now - Crawl.Started) * 1000.0;
			int32 Failed = 0;
			int32 Lights = 0, Doors = 0;
			FString Why;
			if (bBuildFailed)
			{
				Failed = 1;
				Why = TEXT(" build: ") + Crawl.BuildError;
			}
			else if (!bLanded)
			{
				Failed = 1;
				Why = TEXT(" timeout");
			}
			else if (Crawl.bStress)
			{
				// Only the travel itself is under test: the map changed and its scene became ready.
			}
			else
			{
				const FMwLoadStats& Stats = World->GetSubsystem<UMwWorldSubsystem>()->GetStats();
				Lights = Stats.Lights;
				Doors = Stats.Doors;
				const AMwCell* Cell = nullptr;
				for (TActorIterator<AMwCell> It(World); It; ++It)
				{
					if (It->InteriorFile.Equals(Crawl.File, ESearchCase::IgnoreCase))
					{
						Cell = *It;
					}
				}
				Failed = Stats.DroppedRefs + Stats.DroppedDoors + (Cell ? 0 : 1);
				if (!Cell)
				{
					Why = TEXT(" wrong_cell");
				}
				else if (Failed > 0)
				{
					Why = FString::Printf(TEXT(" dropped=%d dropped_doors=%d"), Stats.DroppedRefs, Stats.DroppedDoors);
				}
				else
				{
					Crawl.CellMinZ = Cell->GetComponentsBoundingBox(true).Min.Z;
					Crawl.PendingMs = Ms;
					Crawl.PendingLights = Lights;
					Crawl.PendingDoors = Doors;
					if (Mode)
					{
						Mode->SetFlying(false);
					}
					Crawl.bSettling = true;
					Crawl.SettleStarted = Now;
					Crawl.bTravelling = false;
					return true;
				}
			}
			UE_LOG(LogMw, Display, TEXT("%s %d %s ms=%.0f lights=%d doors=%d failed=%d%s"), Crawl.bStress ? TEXT("travel_stress") : TEXT("crawl"), Crawl.Next, *Name, Ms, Lights, Doors, Failed, *Why);
			if (Failed > 0)
			{
				Crawl.FailedList.Add(FString::Printf(TEXT("%d %s:%s"), Crawl.Next, *Name, *Why));
			}
			Crawl.TimesMs.Add(Ms);
			Crawl.Failed += Failed > 0 ? 1 : 0;
			Crawl.bTravelling = false;
			Crawl.BuildError.Reset();
			++Crawl.Next;
		}
		if (Crawl.Next >= Crawl.End)
		{
			CrawlDone(Instance);
			return false;
		}
		const FMwTravelTarget& Target = Crawl.Targets[Crawl.Next];
		Crawl.File = Target.File;
		Crawl.FromWorld = FObjectKey(World);
		Crawl.Started = Now;
		Crawl.BuildError.Reset();
		Crawl.bTravelling = true;
		Crawl.ArrivedAt = 0.0;
		if (Crawl.bStress && Crawl.StressStallMs > 0.0)
		{
			const float Seconds = static_cast<float>(Crawl.StressStallMs / 1000.0);
			ENQUEUE_RENDER_COMMAND(MwStressStall)([Seconds](FRHICommandListImmediate&) { FPlatformProcess::Sleep(Seconds); });
		}
		Instance->Travel(World, Target);
		return true;
	}
}

static FAutoConsoleCommandWithWorldAndArgs GMwCrawl(
	TEXT("mw.crawl"),
	TEXT("Travels to every interior of the index in turn, alphabetically by original name, and logs per interior the time from Travel to ready, lights, doors and failures; after ready it switches to the walking pawn and waits 2 s for a floor check; from=<n>, count=<n>, filter=<word> (repeatable: only interiors whose name contains one of these words, case-insensitive - the console splits at spaces, so use one word of the name), 'quit' exits afterwards (code 1 when a cell failed)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		int32 From = 0, Count = MAX_int32;
		TArray<FString> Filters;
		for (const FString& Arg : Args)
		{
			FParse::Value(*Arg, TEXT("from="), From);
			FParse::Value(*Arg, TEXT("count="), Count);
			FString Filter;
			if (FParse::Value(*Arg, TEXT("filter="), Filter) && !Filter.IsEmpty())
			{
				Filters.Add(MoveTemp(Filter));
			}
		}
		const bool bQuit = Args.Contains(TEXT("quit"));
		bool bArmed = false;
		// -ExecCmds runs before the game world exists: wait for its game instance and scene, then step until the crawl is over.
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([From, Count, Filters, bQuit, bArmed](float) mutable
		{
			if (!bArmed)
			{
				UWorld* World = GameWorld();
				UMwGameInstance* Instance = World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
				const AMwGameMode* Mode = World ? Cast<AMwGameMode>(World->GetAuthGameMode()) : nullptr;
				if (!Instance || !Mode || !Mode->HasScene())
				{
					return true;
				}
				if (Instance->Crawl.IsSet() || Instance->DoorTest.IsSet())
				{
					UE_LOG(LogMw, Warning, TEXT("mw.crawl: a crawl or door test is already running"));
					return false;
				}
				FMwCrawlState State;
				Mode->GetScene().Index.InteriorDisplayNames.GenerateValueArray(State.Names);
				State.Names.Sort([](const FString& A, const FString& B) { return A.Compare(B, ESearchCase::IgnoreCase) < 0; });
				if (!Filters.IsEmpty())
				{
					// Only the interiors whose name holds one of the words: a heavy interior can be timed without
					// crawling all 1134 of them (mw.crawl filter=Rotheran).
					TArray<FString> Kept;
					for (const FString& Name : State.Names)
					{
						for (const FString& Filter : Filters)
						{
							if (Name.Contains(Filter, ESearchCase::IgnoreCase))
							{
								Kept.Add(Name);
								break;
							}
						}
					}
					UE_LOG(LogMw, Display, TEXT("crawl filter [%s ] interiors=%d of %d"), *FString::Join(Filters, TEXT(" ")), Kept.Num(), State.Names.Num());
					State.Names = MoveTemp(Kept);
				}
				State.Next = FMath::Clamp(From, 0, State.Names.Num());
				State.End = int32(FMath::Min<int64>(int64(State.Next) + FMath::Max(Count, 0), State.Names.Num()));
				State.bQuit = bQuit;
				for (const FString& Name : State.Names)
				{
					State.Targets.Add(MwTravelTargetFor(Mode->GetScene().Index, Name));
				}
				if (State.Next >= State.End)
				{
					UE_LOG(LogMw, Warning, TEXT("mw.crawl: nothing to crawl (interiors=%d from=%d count=%d)"), State.Names.Num(), From, Count);
					if (bQuit)
					{
						FPlatformMisc::RequestExitWithStatus(true, 1);
					}
					return false;
				}
				UE_LOG(LogMw, Display, TEXT("crawl start interiors=%d from=%d to=%d"), State.Names.Num(), State.Next, State.End);
				Instance->Crawl = State;
				if (UWorld* W = GameWorld())
				{
					if (AMwGameMode* Mode2 = Cast<AMwGameMode>(W->GetAuthGameMode()))
					{
						Mode2->SetFlying(true);
					}
				}
				bArmed = true;
			}
			return CrawlStep();
		}));
	}));

namespace
{
	// The route of mw.walk through Seyda Neen (cell -2,-9) as the game's first minutes go, points in Morrowind units read
	// off the cell's land and refs (runtime/cache/cells/-2_-9.cell.json and the office's interior file): the pier, the
	// census office's door, through the office to its yard, back in by the yard's door, out by the door to the town, three
	// street points west, the shore and the sea. A door step uses the door nearest its point: on the island the door to the
	// office by its own place, inside the door to the island by its destination.
	enum class EWalkKind : uint8 { Start, Goto, Office, Exit, Swim, SwimTo, Ashore };
	struct FWalkStep
	{
		const TCHAR* Label;
		EWalkKind Kind;
		double X, Y;
	};
	const FWalkStep WalkRoute[] = {
		{TEXT("start"), EWalkKind::Start, -9300.0, -72850.0},
		{TEXT("pier"), EWalkKind::Goto, -9700.0, -72600.0},
		{TEXT("office_door"), EWalkKind::Office, -9978.0, -72344.0},
		// Inside, the office's own units: the first room, its door to the hall, the hall's end, the back room.
		{TEXT("office_room"), EWalkKind::Goto, 64.0, -100.0},
		{TEXT("office_hall_door"), EWalkKind::Goto, 192.0, 300.0},
		{TEXT("office_hall"), EWalkKind::Goto, 192.0, 890.0},
		{TEXT("office_back_room"), EWalkKind::Goto, 580.0, 800.0},
		{TEXT("office_to_yard"), EWalkKind::Exit, -11056.0, -72286.0},
		{TEXT("yard_door"), EWalkKind::Office, -10659.0, -71944.0},
		{TEXT("office_side_room"), EWalkKind::Goto, 1230.0, -500.0},
		{TEXT("office_to_town"), EWalkKind::Exit, -10199.0, -71534.0},
		{TEXT("street_1"), EWalkKind::Goto, -11000.0, -71300.0},
		// South of a tree with shelf fungi (containers, they collide) on its trunk.
		{TEXT("street_2"), EWalkKind::Goto, -11650.0, -71800.0},
		{TEXT("street_3"), EWalkKind::Goto, -12600.0, -71500.0},
		{TEXT("shore"), EWalkKind::Goto, -13000.0, -72300.0},
		{TEXT("sea"), EWalkKind::Swim, -15600.0, -72300.0},
		// The swim fix of 10.11.2026: on to the point swimming, not sunk under the swim level, and back on the shore.
		{TEXT("sea_point"), EWalkKind::SwimTo, -15600.0, -72300.0},
		{TEXT("ashore"), EWalkKind::Ashore, -13000.0, -72300.0},
	};
	// Height of the drop point at the start, Morrowind units.
	constexpr double WalkStartZ = 400.0;
	constexpr double WalkStepTimeoutS = 60.0;
	constexpr double WalkReachCm = 100.0;
	// A door is used from this close (horizontal distance to its box centre).
	constexpr double WalkDoorReachCm = 160.0;
	// The pawn jumps when it has not moved this far in a second.
	constexpr double WalkStuckCm = 30.0;

	void WalkDone(UMwGameInstance* Instance)
	{
		const bool bQuit = Instance->Walk->bQuit, bFailed = Instance->Walk->bFailed;
		UE_LOG(LogMw, Display, TEXT("walk %s"), bFailed ? TEXT("FAILED") : TEXT("passed"));
		Instance->Walk.Reset();
		if (bQuit)
		{
			// As in CrawlDone: only a forced exit keeps the failure status on Windows.
			FPlatformMisc::RequestExitWithStatus(bFailed, bFailed ? 1 : 0);
		}
	}

	bool WalkFail(UMwGameInstance* Instance, const FString& Text)
	{
		UE_LOG(LogMw, Error, TEXT("walk: %s"), *Text);
		Instance->Walk->bFailed = true;
		WalkDone(Instance);
		return false;
	}

	void WalkNext(FMwWalkState& Walk, const FVector& At)
	{
		++Walk.Step;
		Walk.StepStarted = Walk.ProgressTime = FPlatformTime::Seconds();
		Walk.ProgressAt = At;
	}

	// The line of a finished step; a pawn that fell through the floor on the way fails the walk.
	void WalkReport(FMwWalkState& Walk, UWorld* World, const AMwWalkPawn* Pawn, double DistanceCm)
	{
		const FWalkStep& Step = WalkRoute[Walk.Step];
		const int32 Recoveries = Pawn->GetRecoveries();
		Walk.bFailed |= Recoveries > 0;
		UE_LOG(LogMw, Display, TEXT("walk %d %s on %s pos=%s distance=%.0f cm recoveries=%d time=%.1f s%s"), Walk.Step, Step.Label,
			*UGameplayStatics::GetCurrentLevelName(World, true), *Pawn->GetActorLocation().ToString(), DistanceCm, Recoveries,
			FPlatformTime::Seconds() - Walk.StepStarted, Recoveries > 0 ? TEXT(" FELL") : TEXT(""));
	}

	// Walks the pawn one frame towards a point (turning to it, jumping when stuck); the horizontal distance left.
	double WalkTowards(FMwWalkState& Walk, AMwWalkPawn* Pawn, const FVector& Target)
	{
		const FVector At = Pawn->GetActorLocation();
		const FVector Flat(Target.X - At.X, Target.Y - At.Y, 0.0);
		const double Now = FPlatformTime::Seconds();
		if (FVector::Dist2D(At, Walk.ProgressAt) > WalkStuckCm)
		{
			Walk.ProgressAt = At;
			Walk.ProgressTime = Now;
		}
		else if (Now - Walk.ProgressTime > 1.0)
		{
			Pawn->Jump();
			Walk.ProgressTime = Now;
		}
		if (AController* Controller = Pawn->GetController())
		{
			Controller->SetControlRotation(FRotator(0.0, Flat.Rotation().Yaw, 0.0));
		}
		// A swing door in the way (runtime step 10): open it and wait; step back from one that turned back on the pawn.
		const FVector Ahead = Flat.GetSafeNormal2D();
		if (UMwDoorComponent* Door = MwTraceDoor(Pawn->GetWorld(), Pawn->GetPawnViewLocation(), Ahead, Pawn))
		{
			if (Door->bSwing && Door->Swing.State != EMwDoorState::Open)
			{
				if (Door->Swing.State == EMwDoorState::Closed)
				{
					UE_LOG(LogMw, Display, TEXT("walk: opens the swing door at %s"), *Door->GetComponentLocation().ToString());
					Door->UseSwing();
				}
				else if (Door->Swing.State == EMwDoorState::Closing)
				{
					Pawn->AddMovementInput(-Ahead, 1.0f);
				}
				Walk.ProgressTime = Now;
				return Flat.Size2D();
			}
		}
		Pawn->AddMovementInput(Ahead, 1.0f);
		return Flat.Size2D();
	}

	// The door of the step nearest its point: on the island a door to the census office by its place, inside a door to
	// the island by its destination.
	UMwDoorComponent* WalkDoor(UWorld* World, const FWalkStep& Step)
	{
		UMwDoorComponent* Best = nullptr;
		const FVector2D Point(Step.X, Step.Y);
		for (TActorIterator<AMwCell> It(World); It; ++It)
		{
			TArray<UMwDoorComponent*> Doors;
			It->GetComponents(Doors);
			for (UMwDoorComponent* Door : Doors)
			{
				const bool bOffice = Step.Kind == EWalkKind::Office;
				if (bOffice ? !Door->Door.Cell.Equals(OfficeName, ESearchCase::IgnoreCase) : !Door->Door.Cell.IsEmpty())
				{
					continue;
				}
				// The door's place in Morrowind units (the cell's refs), or where it leads.
				const auto Where = [bOffice](const UMwDoorComponent* D)
				{
					return bOffice ? FVector2D(MwCoords::ToMwPosition(D->GetComponentLocation())) : FVector2D(D->Door.Pos);
				};
				if (!Best || FVector2D::Distance(Where(Door), Point) < FVector2D::Distance(Where(Best), Point))
				{
					Best = Door;
				}
			}
		}
		return Best;
	}

	// One step of mw.walk; false when it is over. The state lives in the game instance across map loads.
	bool WalkStep()
	{
		UWorld* World = GameWorld();
		UMwGameInstance* Instance = World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
		if (!Instance)
		{
			return true;
		}
		if (!Instance->Walk.IsSet())
		{
			return false;
		}
		FMwWalkState& Walk = Instance->Walk.GetValue();
		AMwGameMode* Mode = Cast<AMwGameMode>(World->GetAuthGameMode());
		APlayerController* PC = World->GetFirstPlayerController();
		if (FPlatformTime::Seconds() - Walk.StepStarted > WalkStepTimeoutS)
		{
			const APawn* Stuck = PC ? PC->GetPawn() : nullptr;
			return WalkFail(Instance, FString::Printf(TEXT("step %d %s took over %.0f s, pawn at %s"), Walk.Step, Walk.Step >= 0 ? WalkRoute[Walk.Step].Label : TEXT("travel"),
				WalkStepTimeoutS, Stuck ? *Stuck->GetActorLocation().ToString() : TEXT("none")));
		}
		if (Mode && Mode->IsSceneReady() && Mode->IsFlying())
		{
			Mode->SetFlying(false);
		}
		AMwWalkPawn* Pawn = PC ? Cast<AMwWalkPawn>(PC->GetPawn()) : nullptr;
		// A travel in flight lands when the next map's scene is ready.
		if ((Walk.FromWorld != FObjectKey() && FObjectKey(World) == Walk.FromWorld) || !Mode || !Mode->IsSceneReady() || !Pawn)
		{
			return true;
		}
		if (Walk.Step < 0)
		{
			// To the start: the island cell of the route, dropped above the first point.
			if (Walk.FromWorld == FObjectKey())
			{
				FMwTravelTarget Target = MwTravelTargetFor(Mode->GetScene().Index, FString::Printf(TEXT("%d,%d"), OfficeGrid.X, OfficeGrid.Y));
				if (Target.Kind == EMwCellKind::None)
				{
					return WalkFail(Instance, TEXT("the island cell of the route is not in the scene"));
				}
				Target.PosMw = FVector(WalkRoute[0].X, WalkRoute[0].Y, WalkStartZ);
				Walk.FromWorld = FObjectKey(World);
				Instance->Travel(World, Target);
				return true;
			}
			Walk.FromWorld = FObjectKey();
			WalkNext(Walk, Pawn->GetActorLocation());
		}
		const FWalkStep& Step = WalkRoute[Walk.Step];
		if (Walk.FromWorld != FObjectKey())
		{
			// Landed after a door: the step that used it is over.
			Walk.FromWorld = FObjectKey();
			WalkReport(Walk, World, Pawn, 0.0);
			WalkNext(Walk, Pawn->GetActorLocation());
			return true;
		}
		UCharacterMovementComponent* Movement = Pawn->GetCharacterMovement();
		if (Movement->MovementMode == MOVE_None)
		{
			// Waiting for solid ground under the pawn: not stuck.
			Walk.ProgressTime = FPlatformTime::Seconds();
			return true;
		}
		const FVector Point = MwCoords::ToUePosition(FVector(Step.X, Step.Y, 0.0));
		double Distance = 0.0;
		switch (Step.Kind)
		{
		case EWalkKind::Start:
			// Standing (on the ground or in water) after the drop.
			if (!Movement->IsMovingOnGround() && !Movement->IsSwimming())
			{
				return true;
			}
			WalkReport(Walk, World, Pawn, FVector::Dist2D(Pawn->GetActorLocation(), Point));
			break;
		case EWalkKind::Goto:
			Distance = WalkTowards(Walk, Pawn, Point);
			if (Distance > WalkReachCm)
			{
				return true;
			}
			WalkReport(Walk, World, Pawn, Distance);
			break;
		case EWalkKind::Swim:
			Distance = WalkTowards(Walk, Pawn, Point);
			if (!Movement->IsSwimming())
			{
				return true;
			}
			WalkReport(Walk, World, Pawn, Distance);
			break;
		case EWalkKind::SwimTo:
		{
			Distance = WalkTowards(Walk, Pawn, Point);
			const TOptional<double> Water = Pawn->GetWaterLevelZ();
			if (Water.IsSet() && Movement->IsSwimming())
			{
				const double Half = Pawn->GetSimpleCollisionHalfHeight();
				const double Below = MwWalkRules::SwimCentreZ(Water.GetValue(), Half) - Pawn->GetActorLocation().Z;
				if (Below > 0.5 * Half)
				{
					return WalkFail(Instance, FString::Printf(TEXT("step %s: sank %.0f cm under the swim level"), Step.Label, Below));
				}
			}
			if (Distance > WalkReachCm || !Movement->IsSwimming())
			{
				return true;
			}
			WalkReport(Walk, World, Pawn, Distance);
			break;
		}
		case EWalkKind::Ashore:
			Distance = WalkTowards(Walk, Pawn, Point);
			if (Distance > WalkReachCm || !Movement->IsMovingOnGround())
			{
				return true;
			}
			WalkReport(Walk, World, Pawn, Distance);
			break;
		case EWalkKind::Office:
		case EWalkKind::Exit:
		{
			UMwDoorComponent* Door = WalkDoor(World, Step);
			if (!Door || !Door->Box)
			{
				return WalkFail(Instance, FString::Printf(TEXT("no door for step %s"), Step.Label));
			}
			const FVector Centre = Door->Box->GetComponentLocation();
			if (WalkTowards(Walk, Pawn, Centre) > WalkDoorReachCm)
			{
				return true;
			}
			// Close: look at the door's middle and use it as E does, if the look ray finds it.
			const UCameraComponent* Camera = Pawn->FindComponentByClass<UCameraComponent>();
			const FVector Eye = Camera ? Camera->GetComponentLocation() : Pawn->GetPawnViewLocation();
			const FVector Dir = (Centre - Eye).GetSafeNormal();
			PC->SetControlRotation(Dir.Rotation());
			if (MwTraceDoor(World, Eye, Dir, Pawn) != Door)
			{
				return WalkFail(Instance, FString::Printf(TEXT("the look ray from %s does not find the door at %s"), *Eye.ToString(), *Centre.ToString()));
			}
			UE_LOG(LogMw, Display, TEXT("walk: uses the door at %s to '%s' from %s"), *Centre.ToString(), *MwDoorLabel(Door->Door, Mode->GetScene().Index), *Pawn->GetActorLocation().ToString());
			if (!MwUseDoor(World, Door))
			{
				return WalkFail(Instance, FString::Printf(TEXT("the door to '%s' does not travel"), *Door->Door.Cell));
			}
			Walk.FromWorld = FObjectKey(World);
			return true;
		}
		}
		WalkNext(Walk, Pawn->GetActorLocation());
		if (Walk.Step >= int32(UE_ARRAY_COUNT(WalkRoute)))
		{
			WalkDone(Instance);
			return false;
		}
		return true;
	}
}

static FAutoConsoleCommandWithWorldAndArgs GMwWalk(
	TEXT("mw.walk"),
	TEXT("Walks the pawn through Seyda Neen by its movement (no teleport after the start): the pier, the census office, its yard and back in, out to the town, three street points, the shore, into the sea until swimming, on to a point of the sea swimming and back ashore; logs per point the position, distance, fall recoveries and time; 'quit' exits afterwards (code 1 on a failure)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		FMwWalkState State;
		State.bQuit = Args.Contains(TEXT("quit"));
		bool bArmed = false;
		// -ExecCmds runs before the game world exists: wait for its game instance and scene, then step until the walk is over.
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([State, bArmed](float) mutable
		{
			if (!bArmed)
			{
				UWorld* World = GameWorld();
				UMwGameInstance* Instance = World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
				const AMwGameMode* Mode = World ? Cast<AMwGameMode>(World->GetAuthGameMode()) : nullptr;
				if (!Instance || !Mode || !Mode->HasScene())
				{
					return true;
				}
				if (Instance->Walk.IsSet() || Instance->DoorTest.IsSet() || Instance->Crawl.IsSet())
				{
					UE_LOG(LogMw, Warning, TEXT("mw.walk: a walk, door test or crawl is already running"));
					return false;
				}
				State.StepStarted = FPlatformTime::Seconds();
				Instance->Walk = State;
				bArmed = true;
			}
			return WalkStep();
		}));
	}));

namespace
{
	// mw.walk_route: a route of points given on the command line, walked by the same real movement as mw.walk
	// (WalkTowards, no teleport, no fly, no SetActorLocation). The state lives in the ticker's lambda.
	constexpr double WalkRouteLegTimeoutS = 60.0;
	constexpr double WalkRouteTotalTimeoutS = 360.0;
	// The local sidestep: a leg that gains less than 40 cm over 3 s steps around the obstacle by real movement.
	constexpr double WalkRouteStallWindowS = 3.0;
	constexpr double WalkRouteStallProgressCm = 40.0;
	constexpr int32 WalkRouteMaxDetours = 6;
	// The bound of one swim-ascent E hold interval, in seconds; re-armed only while the leg keeps stalling.
	constexpr double WalkRouteSwimEHoldS = 1.5;
	constexpr double WalkRouteDetourSweepCm = 450.0;
	constexpr double WalkRouteDetourSideCm = 650.0;
	constexpr double WalkRouteDetourS = 3.5;
	// QA-only: the forward blocker diagnostic sweep on the first stall, in centimetres; logging only.
	constexpr double WalkRouteBlockerSweepCm = 120.0;
	// The trek token, for long exterior travel without an escort: intermediate waypoints count as reached
	// within 380 cm (the final waypoint keeps the standard 100 cm), a leg stalled for the whole window may
	// bypass its blocked intermediate and proceed to the next point when it is within 650 cm of the pawn,
	// and a trek leg fails after 22 s instead of 60. Movement stays real: WalkTowards input only, no
	// teleport, no state edits, no quest success, no save on a bypass.
	constexpr double WalkRouteTrekReachCm = 380.0;
	constexpr double WalkRouteTrekBypassCm = 650.0;
	constexpr double WalkRouteTrekLegTimeoutS = 22.0;
	// Bumped by 'mw.walk_route cancel'; a running route ticker compares its captured copy and stops itself.
	uint64 WalkRouteCancelGeneration = 0;

	// The state of one mw.walk_route run, owned by the ticker's lambda.
	struct FMwWalkRouteState
	{
		bool bStarted = false;
		// The trek token of this run, captured here before the ticker lambda (which does not capture it).
		bool bTrek = false;
		FMwWalkState Walk;
		int32 Leg = 0;
		double LegStarted = 0.0;
		double RouteStarted = 0.0;
		// The stall monitor and the sidestep of the current leg; reset for each accepted waypoint.
		double SampleDist = 0.0;
		double SampleTime = 0.0;
		FVector DetourTarget = FVector::ZeroVector;
		double DetourUntil = 0.0;
		int32 DetourAttempts = 0;
		// The QA-only ordinary swim ascent hold: bSwimEHeld says E is held through the real input path so the
		// pawn's own Enhanced Input SwimUpInput acts; SwimCtrl remembers its controller for the guaranteed
		// release and SwimEHoldUntil bounds the single hold interval (re-armed while the stall continues).
		bool bSwimEHeld = false;
		TWeakObjectPtr<APlayerController> SwimCtrl;
		double SwimEHoldUntil = 0.0;
		// The opt-in escort= pause: the follow ref the route waits for (0 = off, the default behaviour),
		// whether the route is paused for that escort now, when the current pause episode started,
		// when its no-progress timer was last reset and the best distance seen in the episode.
		int32 EscortRef = 0;
		bool bEscortWaiting = false;
		double EscortWaitStarted = 0.0;
		double EscortWaitIdle = 0.0;
		double BestEscortDist = 0.0;
		// The QA-only tolerance= option: the reach distance (cm) the final and normal waypoints are
		// accepted within, default the standard WalkReachCm = 100 cm; the trek intermediate keeps 380 cm.
		double ToleranceCm = WalkReachCm;
	};

	// The escort= leash of mw.walk_route: pause above this XY distance from the followed actor, resume once
	// it is back within the hysteresis band, fail the route after 10 s without a new best distance or a
	// hard 30 s cap on any one pause episode.
	constexpr double WalkRouteEscortPauseCm = 440.0;
	constexpr double WalkRouteEscortResumeCm = 240.0;
	constexpr double WalkRouteEscortWaitTimeoutS = 10.0;
	constexpr double WalkRouteEscortHardWaitCapS = 30.0;
	constexpr double WalkRouteEscortProgressCm = 50.0;

	bool WalkRoutePoint(FString Arg, FVector& Out)
	{
		Arg = Arg.RightChop(6);
		const int32 Colon = Arg.Find(TEXT(":"), ESearchCase::IgnoreCase, ESearchDir::FromEnd);
		if (Colon == INDEX_NONE)
		{
			return false;
		}
		const FString X = Arg.Left(Colon), Y = Arg.Mid(Colon + 1);
		if (!X.IsNumeric() || !Y.IsNumeric())
		{
			return false;
		}
		const double Xv = FCString::Atod(*X), Yv = FCString::Atod(*Y);
		if (!FMath::IsFinite(Xv) || !FMath::IsFinite(Yv))
		{
			return false;
		}
		Out = FVector(Xv, Yv, 0.0);
		return true;
	}

	// The ground grid of mw.walk_ground_probe, shared with the optional probe of mw.walk_route: read-only, no
	// movement, no state, no save. Pawn and null validation stay here; the callers only locate the pawn.
	static void LogWalkGroundProbe(UWorld* World, AMwWalkPawn* Pawn, int32 GridRadius, bool bLayers = false, int32 SpacingCm = 180)
	{
		if (Pawn == nullptr)
		{
			UE_LOG(LogMw, Warning, TEXT("walk_ground_probe: no walk pawn to probe from"));
			return;
		}
		UCharacterMovementComponent* Movement = Pawn->GetCharacterMovement();
		if (Movement == nullptr)
		{
			UE_LOG(LogMw, Warning, TEXT("walk_ground_probe: the pawn has no character movement component"));
			return;
		}
		UCapsuleComponent* Capsule = Pawn->GetCapsuleComponent();
		if (Capsule == nullptr)
		{
			UE_LOG(LogMw, Warning, TEXT("walk_ground_probe: the pawn has no capsule component"));
			return;
		}
		// The real capsule of the pawn, not the default: MwWalkPawn resizes it from the walk rules.
		const float Radius = Capsule->GetScaledCapsuleRadius();
		const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
		const FName CapsuleProfile = Capsule->GetCollisionProfileName();
		// The immutable current pawn centre: the probe never moves the pawn, so one snapshot serves all 441 queries.
		const FVector Origin = Pawn->GetActorLocation();
		if (bLayers)
		{
			UE_LOG(LogMw, Display, TEXT("walk ground probe: origin=%s spacing=%d radius=%d layers=1"), *Origin.ToString(), SpacingCm, GridRadius);
		}
		else
		{
			UE_LOG(LogMw, Display, TEXT("walk ground probe: origin=%s spacing=%d radius=%d"), *Origin.ToString(), SpacingCm, GridRadius);
		}
		const int32 GridMin = -GridRadius;
		const int32 GridMax = GridRadius;
		// The wider the atlas, the deeper the probe: +950/-1400 at the default radius, +1900/-2800 beyond it.
		const double TraceUp = GridRadius > 10 ? 1900.0 : 950.0;
		const double TraceDown = GridRadius > 10 ? 2800.0 : 1400.0;
		// The verified real movement floor at the pawn centre, queried once before the loops: the top-down proxy
		// can take a nearby steep/overlapping triangle even where the pawn actually stands on a valid floor.
		FFindFloorResult CentreFloor;
		if (Movement->IsMovingOnGround())
		{
			Movement->FindFloor(Origin, CentreFloor, false);
		}
		for (int32 Gy = GridMin; Gy <= GridMax; ++Gy)
		{
			FString Row;
			for (int32 Gx = GridMin; Gx <= GridMax; ++Gx)
			{
				if (Gx > GridMin)
				{
					Row += TEXT("|");
				}
				const FVector Spot(Origin.X + Gx * SpacingCm, Origin.Y + Gy * SpacingCm, Origin.Z);
				if (!bLayers && Gx == 0 && Gy == 0 && CentreFloor.IsWalkableFloor() && CentreFloor.HitResult.IsValidBlockingHit())
				{
					// The real pawn already fits at the origin: report its actual floor Z, no capsule overlap recheck.
					Row += FString::Printf(TEXT("%.1f"), CentreFloor.HitResult.ImpactPoint.Z);
					continue;
				}
				// Up to 5 descending blocking floor hits per grid point, only the pawn ignored: from Z+TraceUp down to
				// Z-TraceDown on the pawn channel. The first hit may be an overhead ledge; when it is not walkable or
				// the candidate capsule overlaps, the top drops to Hit.ImpactPoint.Z-8 and the next layer is tried.
				// With bLayers the descent keeps past the first valid floor, keeps up to 8 hits over at most 10 traces
				// and logs every valid Z per token, '/'-separated in descending order, x if none.
				const int32 LayerCap = bLayers ? 10 : 5;
				FCollisionQueryParams Params(SCENE_QUERY_STAT(MwWalkGroundProbe), false, Pawn);
				FCollisionQueryParams OverlapParams(SCENE_QUERY_STAT(MwWalkGroundProbeFit), false, Pawn);
				const FVector Bottom(Spot.X, Spot.Y, Origin.Z - TraceDown);
				double Top = Origin.Z + TraceUp;
				bool bValid = false;
				double FloorZ = 0.0;
				TArray<double> LayerZs;
				// One candidate Z, deduplicated within 8 cm of the candidates already kept, capped at 8.
				auto AddLayerZ = [&](double Z)
				{
					if (LayerZs.Num() >= 8)
					{
						return;
					}
					for (const double Existing : LayerZs)
					{
						if (FMath::Abs(Z - Existing) < 8.0)
						{
							return;
						}
					}
					LayerZs.Add(Z);
				};
				if (bLayers && Gx == 0 && Gy == 0 && CentreFloor.IsWalkableFloor() && CentreFloor.HitResult.IsValidBlockingHit())
				{
					// The verified real movement floor at the origin stays one candidate among the traced layers.
					AddLayerZ(CentreFloor.HitResult.ImpactPoint.Z);
				}
				for (int32 Layer = 0; Layer < LayerCap; ++Layer)
				{
					FHitResult Ground;
					if (!World->LineTraceSingleByChannel(Ground, FVector(Spot.X, Spot.Y, Top), Bottom, ECC_Pawn, Params))
					{
						break;
					}
					if (Movement->IsWalkable(Ground))
					{
						const FVector Centre = Ground.Location + FVector(0.0, 0.0, HalfHeight + 4.0);
						// The capsule must fit: no blocking shape of the pawn profile may overlap it, only the pawn ignored.
						if (!World->OverlapBlockingTestByProfile(Centre, FQuat::Identity, CapsuleProfile,
							FCollisionShape::MakeCapsule(Radius, HalfHeight), OverlapParams))
						{
							if (!bLayers)
							{
								bValid = true;
								FloorZ = Ground.Location.Z;
								break;
							}
							AddLayerZ(Ground.Location.Z);
							if (LayerZs.Num() >= 8)
							{
								break;
							}
						}
					}
					// Next layer strictly below the previous top and above the bottom, or the descent stops.
					const double NextTop = Ground.ImpactPoint.Z - 8.0;
					if (NextTop <= Bottom.Z || NextTop >= Top)
					{
						break;
					}
					Top = NextTop;
				}
				if (bLayers)
				{
					if (LayerZs.Num() == 0)
					{
						Row += TEXT("x");
					}
					else
					{
						// The centre cell may seed the standing floor before the traces run.
						LayerZs.Sort([](double A, double B) { return A > B; });
						for (int32 i = 0; i < LayerZs.Num(); ++i)
						{
							if (i > 0)
							{
								Row += TEXT("/");
							}
							Row += FString::Printf(TEXT("%.1f"), LayerZs[i]);
						}
					}
				}
				else
				{
					Row += bValid ? FString::Printf(TEXT("%.1f"), FloorZ) : TEXT("x");
				}
			}
			UE_LOG(LogMw, Display, TEXT("%s"), *Row);
		}
	}

	// Releases a held swim-ascent E exactly once and only through the same real input path that pressed it;
	// called on leaving swimming, hold-interval expiry, waypoint acceptance and every route end, cancel and
	// error path, so a held E never survives the route (and never rests on land).
	static void ReleaseWalkRouteSwimE(FMwWalkRouteState& State)
	{
		if (State.bSwimEHeld)
		{
			if (State.SwimCtrl.IsValid())
			{
				State.SwimCtrl->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, EKeys::E,
					IE_Released, 0.0f, false, FPlatformTime::Cycles64()));
				UE_LOG(LogMw, Display, TEXT("walk_route: releases E (swim ascent hold)"));
			}
			State.bSwimEHeld = false;
		}
		State.SwimCtrl.Reset();
	}

	// One frame of the route; false when it is over. State and weak captures live in the ticker's lambda.
	bool WalkRouteStep(TWeakObjectPtr<UWorld> WorldPtr, TWeakObjectPtr<AMwWalkPawn> PawnPtr, FMwWalkRouteState& State,
		const TArray<FVector>& Points, const FString& SaveSlot, const FString& CheckpointPrefix, bool bQuit, bool bProbe)
	{
		UWorld* World = WorldPtr.Get();
		AMwWalkPawn* Pawn = PawnPtr.Get();
		const AMwGameMode* Mode = World ? Cast<AMwGameMode>(World->GetAuthGameMode()) : nullptr;
		if (!World || !Pawn || !Mode)
		{
			UE_LOG(LogMw, Error, TEXT("walk_route: the world, the pawn or the game mode is gone"));
			if (bQuit)
			{
				FPlatformMisc::RequestExitWithStatus(true, 1);
			}
			return false;
		}
		// The dead player: the route ends here, before any movement, wait or checkpoint of this frame.
		UMwWorldState* DeadCheckState = UMwWorldState::Get(World);
		UMwGameInstance* DeadCheckInstance = World->GetGameInstance<UMwGameInstance>();
		if (MwPlayerIsDead(DeadCheckState, DeadCheckInstance))
		{
			UE_LOG(LogMw, Error, TEXT("walk_route: the player died at point %d, the route stops"), State.Leg);
			if (bQuit)
			{
				FPlatformMisc::RequestExitWithStatus(1, 1);
			}
			return false;
		}
		const double Now = FPlatformTime::Seconds();
		// A trek leg is bounded to 22 s instead of 60; the standard route keeps the normal bound.
		const double LegTimeoutS = State.bTrek ? WalkRouteTrekLegTimeoutS : WalkRouteLegTimeoutS;
		// The active interior, looked up exactly as the save does (MwSaveGame.cpp); never iterate cached cells.
		UMwWorldSubsystem* Loader = World->GetSubsystem<UMwWorldSubsystem>();
		const AMwCell* Interior = nullptr;
		if (Mode->CellTarget().Kind == EMwCellKind::Interior)
		{
			Interior = Loader ? Loader->FindInterior(Mode->CellTarget().File) : nullptr;
			if (!Interior)
			{
				if (Now - State.RouteStarted > WalkRouteTotalTimeoutS || Now - State.LegStarted > LegTimeoutS)
				{
					UE_LOG(LogMw, Error, TEXT("walk_route: active interior '%s' is not built after %.0f s, pawn at %s"),
						*Mode->CellTarget().File, LegTimeoutS, *Pawn->GetActorLocation().ToString());
					if (bQuit)
					{
						FPlatformMisc::RequestExitWithStatus(1, 1);
					}
					return false;
				}
				// The interior is expected but not built yet: wait within the existing timeout.
				State.Walk.ProgressTime = Now;
				return true;
			}
		}
		if (Now - State.RouteStarted > WalkRouteTotalTimeoutS)
		{
			UE_LOG(LogMw, Error, TEXT("walk_route: the whole route took over %.0f s at point %d"), WalkRouteTotalTimeoutS, State.Leg);
			if (bQuit)
			{
				FPlatformMisc::RequestExitWithStatus(1, 1);
			}
			return false;
		}
		if (Now - State.LegStarted > LegTimeoutS)
		{
			UE_LOG(LogMw, Error, TEXT("walk_route: point %d took over %.0f s, pawn at %s"), State.Leg, LegTimeoutS,
				*Pawn->GetActorLocation().ToString());
			if (bQuit)
			{
				FPlatformMisc::RequestExitWithStatus(1, 1);
			}
			return false;
		}
		if (!Mode->IsSceneReady())
		{
			return true;
		}
		UCharacterMovementComponent* Movement = Pawn->GetCharacterMovement();
		if (State.bSwimEHeld)
		{
			// The hold ends the moment the pawn leaves swimming or the bounded interval runs out; MOVE_None
			// counts as leaving swimming too, so no E is ever left held on land.
			if (Movement->MovementMode != MOVE_Swimming || Now >= State.SwimEHoldUntil)
			{
				ReleaseWalkRouteSwimE(State);
			}
		}
		if (Movement->MovementMode == MOVE_None)
		{
			// Waiting for solid ground under the pawn: not stuck.
			State.Walk.ProgressTime = Now;
			return true;
		}
		if (State.EscortRef != 0)
		{
			// The opt-in escort: inspect the active follow record by ref and read only. The record's position
			// is in Morrowind units and comes to UE space through the same conversion as the interior points.
			const UMwWorldState* EscortState = UMwWorldState::Get(World);
			const FMwActorFollow* Escort = EscortState ? EscortState->ActorFollowRecords().FindByPredicate(
				[&State](const FMwActorFollow& Follow)
			{
				return Follow.RefNum == static_cast<uint32>(State.EscortRef) && Follow.bFollowing;
			}) : nullptr;
			// One read of the escort's XY distance in UE space (-1.0 while it is missing or not following).
			const double EscortDist = Escort != nullptr
				? FVector::Dist2D(Pawn->GetActorLocation(),
					MwCoords::ToUePosition(Escort->CurrentPosMw)
					+ (Interior ? Interior->PlacementOffset : FVector::ZeroVector))
				: -1.0;
			if (!State.bEscortWaiting && (Escort == nullptr || EscortDist > WalkRouteEscortPauseCm))
			{
				// Farther than the leash (or missing/inactive): pause the real input this frame and from
				// here on, logging the wait once for the episode.
				State.bEscortWaiting = true;
				State.EscortWaitStarted = Now;
				State.EscortWaitIdle = Now;
				// 0.0 marks "no best distance yet" (the escort is missing); only a real reading seeds it.
				State.BestEscortDist = Escort != nullptr ? EscortDist : 0.0;
				UE_LOG(LogMw, Display, TEXT("walk_route: escort %d is out of reach, pausing the route at point %d"),
					State.EscortRef, State.Leg);
			}
			if (State.bEscortWaiting)
			{
				if (Escort != nullptr && EscortDist <= WalkRouteEscortResumeCm)
				{
					// Back within the hysteresis band: resume with the leg stall window and its progress
					// reset, so the pause itself never counts as a stall; the route timeout stays.
					State.bEscortWaiting = false;
					State.LegStarted = Now;
					State.SampleTime = State.SampleDist = 0.0;
					UE_LOG(LogMw, Display, TEXT("walk_route: escort %d is back at %.0f cm, resuming the route"),
						State.EscortRef, EscortDist);
				}
				else
				{
					// A new best distance at least WalkRouteEscortProgressCm closer than the best so far
					// resets the no-progress timer, so steadily closing (e.g. 647 cm down to 318 cm) is not a
					// false timeout; a missing escort never registers progress and times out on its own.
					if (Escort != nullptr
						&& (State.BestEscortDist <= 0.0 || EscortDist <= State.BestEscortDist - WalkRouteEscortProgressCm))
					{
						State.BestEscortDist = EscortDist;
						State.EscortWaitIdle = Now;
					}
					if (Now - State.EscortWaitIdle > WalkRouteEscortWaitTimeoutS)
					{
						// No progress toward the leash (or missing/inactive) for the whole window: fail.
						UE_LOG(LogMw, Error, TEXT("walk_route: escort %d made no progress toward the leash for %.0f s, the route fails at point %d"),
							State.EscortRef, WalkRouteEscortWaitTimeoutS, State.Leg);
						if (bQuit)
						{
							FPlatformMisc::RequestExitWithStatus(true, 1);
						}
						return false;
					}
					if (Now - State.EscortWaitStarted > WalkRouteEscortHardWaitCapS)
					{
						// Oscillating escort: progress resets keep it alive, the hard cap ends the episode.
						UE_LOG(LogMw, Error, TEXT("walk_route: escort %d stayed out of reach for the %.0f s hard cap, the route fails at point %d"),
							State.EscortRef, WalkRouteEscortHardWaitCapS, State.Leg);
						if (bQuit)
						{
							FPlatformMisc::RequestExitWithStatus(true, 1);
						}
						return false;
					}
					// Still waiting: no movement command this frame, the real input stays paused.
					return true;
				}
			}
		}
		// Interior points are in cell space; the placement offset brings them to UE space, as the save does.
		const FVector Point = MwCoords::ToUePosition(Points[State.Leg]) + (Interior ? Interior->PlacementOffset : FVector::ZeroVector);
		if (Now < State.DetourUntil)
		{
			// The sidestep runs by the same real WalkTowards; the leg is still only reached at the real point.
			// This is the same arrival test the acceptance below uses, so it uses the tolerance= reach too.
			WalkTowards(State.Walk, Pawn, State.DetourTarget);
			if (FVector::Dist2D(Pawn->GetActorLocation(), Point) < State.ToleranceCm)
			{
				State.DetourUntil = 0.0;
			}
			else
			{
				return true;
			}
		}
		else if (State.SampleTime <= 0.0)
		{
			State.SampleTime = Now;
			State.SampleDist = FVector::Dist2D(Pawn->GetActorLocation(), Point);
		}
		const double Distance = WalkTowards(State.Walk, Pawn, Point);
		if (State.SampleTime > 0.0 && Now - State.SampleTime >= WalkRouteStallWindowS)
		{
			const double Progress = State.SampleDist - Distance;
			State.SampleTime = Now;
			State.SampleDist = Distance;
			if (Progress < WalkRouteStallProgressCm && Movement->MovementMode == MOVE_Swimming)
			{
				// QA-only ordinary swim ascent: a stalled leg in MOVE_Swimming cannot surface, because
				// WalkTowards pins pitch to 0 and gives horizontal input only, and the stuck Jump() does
				// nothing in swimming. Engage E through the real input path so the pawn's own Enhanced
				// Input SwimUpInput acts: a bounded hold interval, re-armed while the stall continues,
				// released on exit/waypoint/route end. No teleport, no fly, no state or velocity change;
				// the ordinary horizontal input and the detour below stay untouched.
				if (!State.bSwimEHeld)
				{
					if (APlayerController* SwimPC = Cast<APlayerController>(Pawn->GetController()))
					{
						State.SwimCtrl = SwimPC;
						SwimPC->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, EKeys::E,
							IE_Pressed, 1.0f, false, FPlatformTime::Cycles64()));
						State.bSwimEHeld = true;
						UE_LOG(LogMw, Display, TEXT("walk_route: point %d stalled while swimming, holding E for swim ascent"), State.Leg);
					}
				}
				State.SwimEHoldUntil = Now + WalkRouteSwimEHoldS;
			}
			if (Progress < WalkRouteStallProgressCm && State.bTrek && State.Leg + 1 < Points.Num())
			{
				// The trek bypass: the current intermediate leg is blocked and the next waypoint is within
				// 650 cm of the pawn, so the route proceeds to it by real movement from here on. Logged
				// distinctly, no save, no checkpoint and no quest success; the final waypoint is never
				// bypassed (State.Leg + 1 is the only candidate here).
				const FVector NextPoint = MwCoords::ToUePosition(Points[State.Leg + 1])
					+ (Interior ? Interior->PlacementOffset : FVector::ZeroVector);
				const double NextDist = FVector::Dist2D(Pawn->GetActorLocation(), NextPoint);
				if (NextDist <= WalkRouteTrekBypassCm)
				{
					UE_LOG(LogMw, Display, TEXT("walk_route: bypassing blocked intermediate %d (stalled %.0f cm in %.0f s, next point %d at %.0f cm), no save, no success"),
						State.Leg, Progress, WalkRouteStallWindowS, State.Leg + 1, NextDist);
					WalkNext(State.Walk, Pawn->GetActorLocation());
					++State.Leg;
					State.LegStarted = Now;
					State.SampleTime = State.SampleDist = 0.0;
					State.DetourTarget = FVector::ZeroVector;
					State.DetourUntil = 0.0;
					State.DetourAttempts = 0;
					return true;
				}
			}
			if (Progress < WalkRouteStallProgressCm && State.DetourAttempts == 0)
			{
				// QA-only blocker diagnostic on the first stall, before any detour: sweeps the pawn's own
				// capsule toward the waypoint (same shape, channel and ignore-self as the detour sweep)
				// and logs what is in the way. Logging only; no movement or gameplay effect.
				const FVector At = Pawn->GetActorLocation();
				const UCapsuleComponent* Capsule = Pawn->GetCapsuleComponent();
				const FCollisionShape Shape = FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleHalfHeight());
				FCollisionQueryParams Params(SCENE_QUERY_STAT(WalkRouteBlocker), false, Pawn);
				const FVector Start = At + FVector(0.0, 0.0, 10.0);
				const FVector Dir = (Point - Start).GetSafeNormal2D();
				FHitResult Hit;
				if (World->SweepSingleByChannel(Hit, Start, Start + Dir * WalkRouteBlockerSweepCm, FQuat::Identity, ECC_Pawn, Shape, Params) && Hit.bBlockingHit)
				{
					UE_LOG(LogMw, Display, TEXT("walk_route: blocker at point %d: actor %s (%s), component %s (%s), hit at %s, normal %s, start penetration %.1f cm, pawn at %s, target point %d at (%.0f, %.0f) pos=%s distance=%.0f cm"),
						State.Leg,
						Hit.GetActor() ? *Hit.GetActor()->GetName() : TEXT("none"),
						Hit.GetActor() ? *Hit.GetActor()->GetClass()->GetName() : TEXT("none"),
						Hit.GetComponent() ? *Hit.GetComponent()->GetName() : TEXT("none"),
						Hit.GetComponent() ? *Hit.GetComponent()->GetClass()->GetName() : TEXT("none"),
						*Hit.ImpactPoint.ToString(),
						*Hit.ImpactNormal.ToString(),
						Hit.bStartPenetrating ? Hit.PenetrationDepth : 0.0f,
						*At.ToString(),
						State.Leg,
						Point.X, Point.Y, *Point.ToString(), FVector::Dist2D(At, Point));
					/* QA-only mesh identity follow-up: the Morrowind mesh key the world subsystem tags every
					   created group with, the hit instance index and that instance's world transform, so a blocker
					   can be told apart by name, e.g. a stair jamb against an ornamental cobweb. Logging only. */
					FString TagText;
					if (const UActorComponent* HitComponent = Hit.GetComponent())
					{
						for (const FName& Tag : HitComponent->ComponentTags)
						{
							if (!TagText.IsEmpty())
							{
								TagText += TEXT(",");
							}
							TagText += Tag.ToString();
						}
					}
					FString InstanceText = TEXT("none");
					if (const UInstancedStaticMeshComponent* Group = Cast<UInstancedStaticMeshComponent>(Hit.GetComponent()))
					{
						FTransform InstanceTransform;
						if (Group->GetInstanceTransform(Hit.Item, InstanceTransform, true))
						{
							InstanceText = FString::Printf(TEXT("pos=%s"), *InstanceTransform.GetLocation().ToString());
						}
					}
					UE_LOG(LogMw, Display, TEXT("walk_route: blocker identity at point %d: component tags [%s], hit item %d, instance transform %s"),
						State.Leg, *TagText, Hit.Item, *InstanceText);
				}
				else
				{
					UE_LOG(LogMw, Display, TEXT("walk_route: blocker check at point %d: no hit within %.0f cm toward the waypoint (clear); pawn at %s, target (%.0f, %.0f) distance=%.0f cm"),
						State.Leg, WalkRouteBlockerSweepCm, *At.ToString(), Point.X, Point.Y, FVector::Dist2D(At, Point));
				}
			}
			if (Progress < WalkRouteStallProgressCm && State.DetourAttempts < WalkRouteMaxDetours)
			{
				// Sweeps the pawn's own capsule along both side directions and picks the clearer one.
				const FVector At = Pawn->GetActorLocation();
				FVector Forward = Pawn->GetActorForwardVector();
				Forward.Z = 0.0;
				Forward.Normalize();
				const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
				const FVector Sides[2] = { (Forward * 0.25 + Right).GetSafeNormal2D(), (Forward * 0.25 - Right).GetSafeNormal2D() };
				const UCapsuleComponent* Capsule = Pawn->GetCapsuleComponent();
				const FCollisionShape Shape = FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleHalfHeight());
				FCollisionQueryParams Params(SCENE_QUERY_STAT(WalkRouteDetour), false, Pawn);
				const FVector Start = At + FVector(0.0, 0.0, 10.0);
				double Frac[2] = { 1.0, 1.0 };
				for (int32 i = 0; i < 2; ++i)
				{
					FHitResult Hit;
					if (World->SweepSingleByChannel(Hit, Start, Start + Sides[i] * WalkRouteDetourSweepCm, FQuat::Identity, ECC_Pawn, Shape, Params) && Hit.bBlockingHit)
					{
						Frac[i] = Hit.Time;
					}
				}
				const int32 Side = Frac[0] > Frac[1] ? 0 : (Frac[1] > Frac[0] ? 1 : State.DetourAttempts % 2);
				++State.DetourAttempts;
				State.DetourTarget = At + Sides[Side] * WalkRouteDetourSideCm;
				State.DetourUntil = Now + WalkRouteDetourS;
				UE_LOG(LogMw, Display, TEXT("walk_route: point %d stalled (%.0f cm in %.0f s), detour %d to the %s side (clear %.2f vs %.2f)"),
					State.Leg, Progress, WalkRouteStallWindowS, State.DetourAttempts, Side == 0 ? TEXT("left") : TEXT("right"), Frac[0], Frac[1]);
			}
		}
		// The final waypoint needs the tolerance= reach (default the standard 100 cm); a trek intermediate
		// counts within 380 cm, untouched by tolerance=.
		const double Reach = (State.bTrek && State.Leg < Points.Num() - 1) ? WalkRouteTrekReachCm : State.ToleranceCm;
		if (Distance > Reach)
		{
			return true;
		}
		UE_LOG(LogMw, Display, TEXT("walk_route: reached point %d (%.0f, %.0f) pos=%s distance=%.0f cm time=%.1f s"),
			State.Leg, Points[State.Leg].X, Points[State.Leg].Y, *Pawn->GetActorLocation().ToString(), Distance, Now - State.LegStarted);
		WalkNext(State.Walk, Pawn->GetActorLocation());
		// The accepted waypoint ends the leg's hold interval: release E here, before the next leg or the
		// done branch below, so the hold never crosses a waypoint (and never persists on land).
		ReleaseWalkRouteSwimE(State);
		if (++State.Leg >= Points.Num())
		{
			UE_LOG(LogMw, Display, TEXT("walk_route: done"));
			if (bProbe)
			{
				LogWalkGroundProbe(World, Pawn, 20);
			}
			if (!SaveSlot.IsEmpty())
			{
				// The normal save of the frame's queue, as mw.save does; no fabricated state.
				if (Loader)
				{
					Loader->QueueSave(SaveSlot);
					UE_LOG(LogMw, Display, TEXT("walk_route: saves the slot %s"), *SaveSlot);
				}
				else
				{
					UE_LOG(LogMw, Error, TEXT("walk_route: no world subsystem to save %s"), *SaveSlot);
				}
			}
			if (bQuit)
			{
				if (APlayerController* Controller = Cast<APlayerController>(Pawn->GetController()))
				{
					Controller->ConsoleCommand(TEXT("mw.quit_after 10"));
				}
			}
			return false;
		}
		if (!CheckpointPrefix.IsEmpty())
		{
			// A real checkpoint after each accepted leg but the last; the final leg keeps the save= slot only,
			// so no duplicate final save. The save goes through the normal queue, no fabricated state.
			if (Loader)
			{
				const FString Checkpoint = FString::Printf(TEXT("%s-%d"), *CheckpointPrefix, State.Leg);
				Loader->QueueSave(Checkpoint);
				UE_LOG(LogMw, Display, TEXT("walk_route: checkpoint saves the slot %s"), *Checkpoint);
			}
			else
			{
				UE_LOG(LogMw, Error, TEXT("walk_route: no world subsystem to save checkpoint %s-%d"), *CheckpointPrefix, State.Leg);
			}
		}
		State.LegStarted = Now;
		State.SampleTime = State.SampleDist = 0.0;
		State.DetourTarget = FVector::ZeroVector;
		State.DetourUntil = 0.0;
		State.DetourAttempts = 0;
		return true;
	}
}

static FAutoConsoleCommandWithWorldAndArgs GMwWalkRoute(
	TEXT("mw.walk_route"),
	TEXT("Walks the live pawn through points given as point=<x>:<y> in Morrowind units (1..64, no commas) by its own movement (no teleport, fly or SetActorLocation); "
		 "optional after=<frames> delay, save=<slot> saves the game normally on success, checkpoints=<safe-slot-prefix> saves <prefix>-<1-based-leg> after each real leg "
		 "except the final one (which uses save= only), quit exits afterwards (code 1 on a failure), "
		 "escort=<ref> pauses the route while the active follow record of that ref is missing, not following "
		 "or farther than 440 cm (XY) from the pawn and resumes it within 240 cm, failing after 10 s without a new best distance 50 cm closer or after a hard 30 s cap, "
		 "trek enables long exterior travel without escort: intermediate waypoints count within 380 cm (the final keeps 100 cm), a stalled leg may bypass a blocked intermediate when the next point is within 650 cm, and a leg fails after 22 s instead of 60, "
		 "tolerance=<cm> sets the reach the final (and normal) waypoints are accepted within to a finite number within 20..200 (default 100; the trek intermediate keeps 380), "
		 "sprint holds Shift through the route via the real input path and releases it when the route ends, "
		 "probe logs the read-only walk_ground_probe grid at radius 20 once the final waypoint succeeds, "
		 "cancel stops the running route without a save or a quit"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		if (Args.Num() == 1 && Args[0] == TEXT("cancel"))
		{
			++WalkRouteCancelGeneration;
			UE_LOG(LogMw, Display, TEXT("walk_route: cancel requested (generation %llu)"), WalkRouteCancelGeneration);
			return;
		}
		TArray<FVector> Points;
		FString SaveSlot;
		FString CheckpointPrefix;
		int32 After = 0;
		bool bQuit = false;
		bool bSprint = false;
		bool bProbe = false;
		bool bTrek = false;
		int32 EscortRef = 0;
		double Tolerance = WalkReachCm;
		for (const FString& Arg : Args)
		{
			if (Arg.StartsWith(TEXT("point="), ESearchCase::IgnoreCase))
			{
				FVector Point;
				if (!WalkRoutePoint(Arg, Point))
				{
					UE_LOG(LogMw, Error, TEXT("walk_route: malformed point '%s'"), *Arg);
					return;
				}
				Points.Add(Point);
			}
			else if (Arg.StartsWith(TEXT("after="), ESearchCase::IgnoreCase))
			{
				if (!Arg.RightChop(6).IsNumeric())
				{
					UE_LOG(LogMw, Error, TEXT("walk_route: after= takes a number of frames, got '%s'"), *Arg);
					return;
				}
				After = FCString::Atoi(*Arg.RightChop(6));
			}
			else if (Arg.StartsWith(TEXT("save="), ESearchCase::IgnoreCase))
			{
				SaveSlot = Arg.RightChop(5);
				if (!MwSaveGame::IsSafeSlotName(SaveSlot))
				{
					UE_LOG(LogMw, Error, TEXT("walk_route: '%s' is not a safe slot name"), *SaveSlot);
					return;
				}
			}
			else if (Arg.StartsWith(TEXT("checkpoints="), ESearchCase::IgnoreCase))
			{
				CheckpointPrefix = Arg.RightChop(12);
				if (!MwSaveGame::IsSafeSlotName(CheckpointPrefix))
				{
					UE_LOG(LogMw, Error, TEXT("walk_route: '%s' is not a safe slot name"), *CheckpointPrefix);
					return;
				}
			}
			else if (Arg.StartsWith(TEXT("escort="), ESearchCase::IgnoreCase))
			{
				// LexTryParseString stops at the first non-digit, so also reject any trailing characters.
				const FString EscortNum = Arg.RightChop(7);
				int32 ParsedRef = 0;
				bool bAllDigits = !EscortNum.IsEmpty();
				for (const TCHAR C : EscortNum)
				{
					bAllDigits &= FChar::IsDigit(C);
				}
				if (!bAllDigits || !LexTryParseString(ParsedRef, *EscortNum) || ParsedRef <= 0)
				{
					UE_LOG(LogMw, Error, TEXT("walk_route: escort= needs a positive follow ref, got '%s'"), *Arg);
					return;
				}
				EscortRef = ParsedRef;
			}
			else if (Arg.StartsWith(TEXT("tolerance="), ESearchCase::IgnoreCase))
			{
				// Strict numeric: reject non-numbers, non-finite values and anything outside 20..200 cm.
				const FString TolNum = Arg.RightChop(10);
				if (!TolNum.IsNumeric())
				{
					UE_LOG(LogMw, Error, TEXT("walk_route: tolerance= takes a number of cm, got '%s'"), *Arg);
					return;
				}
				const double Tol = FCString::Atod(*TolNum);
				if (!FMath::IsFinite(Tol) || Tol < 20.0 || Tol > 200.0)
				{
					UE_LOG(LogMw, Error, TEXT("walk_route: tolerance= needs a finite number of cm within 20..200, got '%s'"), *Arg);
					return;
				}
				Tolerance = Tol;
			}
			else if (Arg == TEXT("quit"))
			{
				bQuit = true;
			}
			else if (Arg == TEXT("sprint"))
			{
				bSprint = true;
			}
			else if (Arg == TEXT("probe"))
			{
				bProbe = true;
			}
			else if (Arg == TEXT("trek"))
			{
				bTrek = true;
			}
			else
			{
				UE_LOG(LogMw, Error, TEXT("walk_route: unknown argument '%s'"), *Arg);
				return;
			}
		}
		if (Points.Num() == 0 || Points.Num() > 64)
		{
			UE_LOG(LogMw, Error, TEXT("walk_route: needs 1..64 point=<x>:<y> arguments, got %d"), Points.Num());
			return;
		}
		// The route runs on the ticker: it waits for the world, the scene and a live walk pawn, then walks each
		// point by real movement; the route state is owned by the ticker's lambda, the world and pawn weakly.
		TSharedRef<FMwWalkRouteState, ESPMode::ThreadSafe> State = MakeShared<FMwWalkRouteState, ESPMode::ThreadSafe>();
		// The follow ref and the trek token go into the state here, before the ticker lambda, which does not
		// capture them; WalkRouteStep reads both from the state.
		State->EscortRef = EscortRef;
		State->bTrek = bTrek;
		State->ToleranceCm = Tolerance;
		TWeakObjectPtr<UWorld> WorldPtr;
		TWeakObjectPtr<AMwWalkPawn> PawnPtr;
		// The sprint token only holds Shift through the real input path; the controller stays weak and the
		// press happens once the world, the pawn and the loader are ready, the release when the route ends.
		TWeakObjectPtr<APlayerController> SprintCtrl;
		const uint64 CancelGeneration = WalkRouteCancelGeneration;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[Points, SaveSlot, CheckpointPrefix, bQuit, bSprint, bProbe, After, State, WorldPtr, PawnPtr, SprintCtrl, CancelGeneration](float) mutable -> bool
		{
			// The same Shift release as the normal stop, shared with the cancelled stop below.
			auto ReleaseSprint = [&SprintCtrl]()
			{
				if (SprintCtrl.IsValid())
				{
					SprintCtrl->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, EKeys::LeftShift,
						IE_Released, 0.0f, false, FPlatformTime::Cycles64()));
					UE_LOG(LogMw, Display, TEXT("walk_route: releases Shift"));
					SprintCtrl.Reset();
				}
			};
			if (CancelGeneration != WalkRouteCancelGeneration)
			{
				// Cancelled: release any held Shift and swim E, and stop before any movement; no save, no quit.
				ReleaseWalkRouteSwimE(*State);
				ReleaseSprint();
				UE_LOG(LogMw, Display, TEXT("walk_route: cancelled at point %d, no save, no quit"), State->Leg);
				return false;
			}
			UWorld* World = GameWorld();
			if (!State->bStarted)
			{
				if (!World)
				{
					return true;
				}
				const AMwGameMode* Mode = Cast<AMwGameMode>(World->GetAuthGameMode());
				APlayerController* PC = World->GetFirstPlayerController();
				AMwWalkPawn* Pawn = PC ? Cast<AMwWalkPawn>(PC->GetPawn()) : nullptr;
				const UMwWorldSubsystem* Loader = World->GetSubsystem<UMwWorldSubsystem>();
				if (!Mode || !Mode->IsSceneReady() || !Pawn || !Loader || !Loader->IsIdle())
				{
					return true;
				}
				if (After > 0)
				{
					--After;
					return true;
				}
				State->bStarted = true;
				State->Walk.StepStarted = State->Walk.ProgressTime = FPlatformTime::Seconds();
				State->Walk.ProgressAt = Pawn->GetActorLocation();
				WorldPtr = World;
				PawnPtr = Pawn;
				State->LegStarted = State->RouteStarted = State->Walk.ProgressTime;
				UE_LOG(LogMw, Display, TEXT("walk_route: starts at %s with %d point(s)"), *Pawn->GetActorLocation().ToString(), Points.Num());
				if (bSprint && PC)
				{
					SprintCtrl = PC;
					PC->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, EKeys::LeftShift,
						IE_Pressed, 1.0f, false, FPlatformTime::Cycles64()));
					UE_LOG(LogMw, Display, TEXT("walk_route: holds Shift through the route"));
				}
			}
			const bool bContinueRoute = WalkRouteStep(WorldPtr, PawnPtr, *State, Points, SaveSlot, CheckpointPrefix, bQuit, bProbe);
			if (!bContinueRoute)
			{
				// Every stop that is not a cancel (done, timeout or error) releases a held swim E too.
				ReleaseWalkRouteSwimE(*State);
				ReleaseSprint();
			}
			return bContinueRoute;
		}));
	}));

/* mw.walk_ground_probe: a read-only developer probe of the ground around the pawn. It moves nothing, changes no
   state and writes no save: it only line traces a 21x21 grid of offsets at 180 cm spacing from the immutable
   current pawn centre, judges each hit with the real movement component's IsWalkable and the real capsule
   profile, and logs one row per grid line. No grid pathfinding happens here. */

static FAutoConsoleCommandWithWorldAndArgs GMwWalkGroundProbe(
	TEXT("mw.walk_ground_probe"),
	TEXT("Logs the walkable ground Z under a grid of offsets (-10..10 at 180 cm, default 21x21) around the pawn; "
		 "each row is one pipe-delimited token per column, the floor Z in UE cm or x where the spot is rejected; "
		 "optional radius=<10..20> grid half-width, spacing=<20..180> grid spacing in cm (default 180), "
		 "after=<frames> delay and the bare layers flag, which keeps up "
		 "to 8 valid floor Zs per spot ('/'-separated, descending, x if none) over at most 10 traces. "
		 "Read-only: no movement, no state, no save."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		int32 After = 0;
		int32 GridRadius = 10;
		bool bLayers = false;
		int32 SpacingCm = 180;
		for (const FString& Arg : Args)
		{
			if (Arg.Equals(TEXT("layers"), ESearchCase::IgnoreCase))
			{
				bLayers = true;
			}
			else if (Arg.StartsWith(TEXT("spacing="), ESearchCase::IgnoreCase))
			{
				if (!Arg.RightChop(8).IsNumeric())
				{
					UE_LOG(LogMw, Error, TEXT("walk_ground_probe: spacing= takes a number, got '%s'"), *Arg);
					return;
				}
				SpacingCm = FCString::Atoi(*Arg.RightChop(8));
				if (SpacingCm < 20 || SpacingCm > 180)
				{
					UE_LOG(LogMw, Error, TEXT("walk_ground_probe: spacing= must be 20..180, got %d"), SpacingCm);
					return;
				}
			}
			else if (Arg.StartsWith(TEXT("radius="), ESearchCase::IgnoreCase))
			{
				if (!Arg.RightChop(7).IsNumeric())
				{
					UE_LOG(LogMw, Error, TEXT("walk_ground_probe: radius= takes a number, got '%s'"), *Arg);
					return;
				}
				GridRadius = FCString::Atoi(*Arg.RightChop(7));
				if (GridRadius < 10 || GridRadius > 20)
				{
					UE_LOG(LogMw, Error, TEXT("walk_ground_probe: radius= must be 10..20, got %d"), GridRadius);
					return;
				}
			}
			else if (Arg.StartsWith(TEXT("after="), ESearchCase::IgnoreCase))
			{
				if (!Arg.RightChop(6).IsNumeric())
				{
					UE_LOG(LogMw, Error, TEXT("walk_ground_probe: after= takes a number of frames, got '%s'"), *Arg);
					return;
				}
				After = FCString::Atoi(*Arg.RightChop(6));
			}
			else
			{
				UE_LOG(LogMw, Error, TEXT("walk_ground_probe: unknown argument '%s', it takes only radius=<10..20>, spacing=<20..180>, after=<frames> and the bare layers flag"), *Arg);
				return;
			}
		}
		MwWhenWorldReady([GridRadius, bLayers, SpacingCm](UWorld* World)
		{
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			AMwWalkPawn* Pawn = PC ? Cast<AMwWalkPawn>(PC->GetPawn()) : nullptr;
			LogWalkGroundProbe(World, Pawn, GridRadius, bLayers, SpacingCm);
		}, TEXT("mw.walk_ground_probe"), 1800, After);
	}));

/* mw.levitation_move: the confirmation harness of the actual levitating pawn motion. It moves nothing itself: it
   only holds the up or down movement input while the real levitation dose is active and the pawn really flies, and
   the normal movement physics carries the pawn. No velocity, no relocation, no mode change, no fake effect, no stat
   change; the world and the pawn stay weak across the ticker. */

// The conditions of mw.levitation_move, checked at the start and on every tick: a real walk pawn, a ready scene,
// an active levitation dose and the pawn really in MOVE_Flying. Why carries the reason they fail.
static bool MwLevitationMoveReady(UWorld* World, AMwWalkPawn*& Pawn, FString& Why)
{
	const AMwGameMode* Mode = World ? Cast<AMwGameMode>(World->GetAuthGameMode()) : nullptr;
	const UMwWorldSubsystem* Loader = World ? World->GetSubsystem<UMwWorldSubsystem>() : nullptr;
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	Pawn = PC ? Cast<AMwWalkPawn>(PC->GetPawn()) : nullptr;
	const UMwWorldState* State = UMwWorldState::Get(World);
	UCharacterMovementComponent* Movement = Pawn ? Pawn->GetCharacterMovement() : nullptr;
	if (!Mode || !Mode->IsSceneReady())
	{
		Why = TEXT("the scene is not ready");
		return false;
	}
	if (!Loader || !Loader->IsIdle())
	{
		Why = TEXT("the loader is not idle");
		return false;
	}
	if (!Pawn)
	{
		Why = TEXT("there is no walk pawn");
		return false;
	}
	if (MwUiBlocksGameInput(World))
	{
		Why = TEXT("the interface holds the input");
		return false;
	}
	const UMwGameInstance* Game = World ? World->GetGameInstance<UMwGameInstance>() : nullptr;
	if (Game && Game->ScriptPlayerControlsLocked())
	{
		Why = TEXT("the script holds the player controls");
		return false;
	}
	if (!State || State->PlayerLevitationMagnitude() <= 0.f)
	{
		Why = TEXT("the player carries no levitation dose");
		return false;
	}
	if (!Movement || Movement->MovementMode != MOVE_Flying)
	{
		Why = TEXT("the pawn is not in MOVE_Flying");
		return false;
	}
	return true;
}

static FAutoConsoleCommandWithWorldAndArgs GMwLevitationMove(
	TEXT("mw.levitation_move"),
	TEXT("Holds the up or down movement input for seconds=<0.1..5> on the live levitating walk pawn (real movement physics only, "
		 "no velocity, no relocation, no mode change); optional after=<frames> delay; logs the Z at the start and the end and the delta in cm"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		bool bUp = false;
		bool bDirection = false;
		float Seconds = 0.0f;
		for (const FString& Arg : Args)
		{
			if (Arg == TEXT("up"))
			{
				if (bDirection)
				{
					UE_LOG(LogMw, Error, TEXT("levitation_move: up and down given twice"));
					return;
				}
				bUp = true;
				bDirection = true;
			}
			else if (Arg == TEXT("down"))
			{
				if (bDirection)
				{
					UE_LOG(LogMw, Error, TEXT("levitation_move: up and down given twice"));
					return;
				}
				bUp = false;
				bDirection = true;
			}
			else if (Arg.StartsWith(TEXT("seconds="), ESearchCase::IgnoreCase))
			{
				if (!Arg.RightChop(8).IsNumeric())
				{
					UE_LOG(LogMw, Error, TEXT("levitation_move: seconds= takes a number, got '%s'"), *Arg);
					return;
				}
				Seconds = static_cast<float>(FCString::Atof(*Arg.RightChop(8)));
			}
			else if (Arg.StartsWith(TEXT("after=")))
			{
				// Handled by MwAfterArg; not an unknown argument.
			}
			else
			{
				UE_LOG(LogMw, Error, TEXT("levitation_move: unknown argument '%s'"), *Arg);
				return;
			}
		}
		if (!bDirection)
		{
			UE_LOG(LogMw, Error, TEXT("levitation_move: needs up or down"));
			return;
		}
		if (!(Seconds >= 0.1f && Seconds <= 5.0f))
		{
			UE_LOG(LogMw, Error, TEXT("levitation_move: seconds= must be 0.1..5, got %.2f"), Seconds);
			return;
		}
		const FVector Direction = bUp ? FVector::UpVector : FVector::DownVector;
		const TCHAR* Word = bUp ? TEXT("up") : TEXT("down");
		MwWhenWorldReady([Direction, Word, Seconds](UWorld* World)
		{
			AMwWalkPawn* Pawn = nullptr;
			FString Why;
			if (!MwLevitationMoveReady(World, Pawn, Why))
			{
				UE_LOG(LogMw, Warning, TEXT("levitation_move: stops at the start: %s"), *Why);
				return;
			}
			const TWeakObjectPtr<UWorld> WeakWorld(World);
			const TWeakObjectPtr<AMwWalkPawn> WeakPawn(Pawn);
			const double Started = FPlatformTime::Seconds();
			const double StartZ = Pawn->GetActorLocation().Z;
			UE_LOG(LogMw, Display, TEXT("levitation_move: starts %s at Z %.1f cm for %.2f s"), Word, StartZ, Seconds);
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
				[Direction, Word, Seconds, Started, StartZ, WeakWorld, WeakPawn](float) mutable -> bool
			{
				AMwWalkPawn* CurrentPawn = nullptr;
				FString StopReason;
				UWorld* CurrentWorld = WeakWorld.Get();
				if (!MwLevitationMoveReady(CurrentWorld, CurrentPawn, StopReason))
				{
					UE_LOG(LogMw, Warning, TEXT("levitation_move: stops after %.1f s: %s"), FPlatformTime::Seconds() - Started, *StopReason);
					return false;
				}
				if (CurrentPawn != WeakPawn.Get())
				{
					UE_LOG(LogMw, Warning, TEXT("levitation_move: stops after %.1f s: the pawn changed"),
						FPlatformTime::Seconds() - Started);
					return false;
				}
				if (FPlatformTime::Seconds() - Started >= Seconds)
				{
					const double EndZ = CurrentPawn->GetActorLocation().Z;
					UE_LOG(LogMw, Display, TEXT("levitation_move: done %s: Z %.1f -> %.1f cm, delta %.1f cm"),
						Word, StartZ, EndZ, EndZ - StartZ);
					return false;
				}
				// The real movement physics carries the pawn: only the movement input, no velocity, no relocation.
				CurrentPawn->AddMovementInput(Direction, 1.0f);
				return true;
			}));
		}, TEXT("mw.levitation_move"), 1800, MwAfterArg(Args));
	}));

static FAutoConsoleCommandWithWorldAndArgs GMwVerifyBsa(
TEXT("mw.verify_bsa"),
TEXT("Verifies BSA archive and writes JSON with names and SHA1 hashes; path=<bsa> out=<json> [quit]"),
FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
{
	FString Path;
	FString Out;
	bool bQuit = false;
	for (const FString& Arg : Args)
	{
		FParse::Value(*Arg, TEXT("path="), Path);
		FParse::Value(*Arg, TEXT("out="), Out);
		if (Arg == TEXT("quit"))
		{
			bQuit = true;
		}
	}
	if (Path.IsEmpty() || Out.IsEmpty())
	{
		UE_LOG(LogMw, Error, TEXT("verify_bsa: missing path or out"));
		if (bQuit)
		{
			FPlatformMisc::RequestExitWithStatus(1, 1);
		}
		return;
	}
	bool bArmed = false;
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Path, Out, bQuit, bArmed](float) mutable
	{
		if (!bArmed)
		{
			UWorld* World = GameWorld();
			if (!World)
			{
				return true;
			}
			bArmed = true;
		}
		FMwBsa Bsa;
		FString Error;
		if (!Bsa.Open(Path, Error))
		{
			UE_LOG(LogMw, Error, TEXT("verify_bsa: %s"), *Error);
			if (bQuit)
			{
				FPlatformMisc::RequestExitWithStatus(1, 1);
			}
			return false;
		}
		TArray<FString> Names = Bsa.Names();
		TMap<FString, FString> Sha1Map;
		for (const FString& Name : Names)
		{
			TArray<uint8> Data;
			if (Bsa.Read(Name, Data))
			{
				uint8 Hash[20];
				FSHA1::HashBuffer(Data.GetData(), Data.Num(), Hash);
				FString Hex;
				for (uint8 Byte : Hash)
				{
					Hex += FString::Printf(TEXT("%02x"), Byte);
				}
				Sha1Map.Add(Name, Hex);
			}
			else
			{
				Sha1Map.Add(Name, TEXT(""));
			}
		}
		// Names hold backslashes: the serializer escapes them.
		TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
		Root->SetStringField(TEXT("archive"), Path);
		TArray<TSharedPtr<FJsonValue>> NameValues;
		for (const FString& Name : Names)
		{
			NameValues.Add(MakeShared<FJsonValueString>(Name));
		}
		Root->SetArrayField(TEXT("names"), NameValues);
		TSharedRef<FJsonObject> Hashes = MakeShared<FJsonObject>();
		for (const TPair<FString, FString>& Pair : Sha1Map)
		{
			Hashes->SetStringField(Pair.Key, Pair.Value);
		}
		Root->SetObjectField(TEXT("sha1"), Hashes);
		FString Json;
		const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json);
		FJsonSerializer::Serialize(Root, Writer);
		if (FFileHelper::SaveStringToFile(Json, *Out))
		{
			UE_LOG(LogMw, Display, TEXT("verify_bsa wrote %d names to %s"), Names.Num(), *Out);
		}
		else
		{
			UE_LOG(LogMw, Error, TEXT("verify_bsa: failed to write %s"), *Out);
			if (bQuit)
			{
				FPlatformMisc::RequestExitWithStatus(1, 1);
			}
			return false;
		}
		if (bQuit)
		{
			FPlatformMisc::RequestExitWithStatus(0, 0);
		}
		return false;
	}));
})
);

namespace
{
	// One cell of mw.verify_content: the cache document against the one built from the ESM; false when they differ.
	bool VerifyCell(const FString& Label, const FString& CacheFile, bool bBuilt, const FMwCellDoc& Built, int32& Shown, int32 MaxShown, int32& BadCache, int32& Missing)
	{
		FString Text, Error;
		FMwCellDoc Cached;
		if (!FFileHelper::LoadFileToString(Text, *CacheFile) || !MwParseCellDoc(Text, Cached, Error))
		{
			++BadCache;
			UE_LOG(LogMw, Warning, TEXT("verify_content bad_cache %s: %s"), *Label, Error.IsEmpty() ? *CacheFile : *Error);
			return false;
		}
		if (!bBuilt)
		{
			++Missing;
			UE_LOG(LogMw, Warning, TEXT("verify_content missing_in_esm %s"), *Label);
			return false;
		}
		const TArray<FString> Diff = MwCellDocDiff(Cached, Built);
		if (Diff.IsEmpty())
		{
			return true;
		}
		if (Shown++ < MaxShown)
		{
			for (const FString& Line : Diff)
			{
				UE_LOG(LogMw, Warning, TEXT("verify_content diff %s: %s"), *Label, *Line);
			}
		}
		return false;
	}
}

static FAutoConsoleCommandWithWorldAndArgs GMwDataSources(
	TEXT("mw.data_sources"),
	TEXT("Lists every Data Files folder (-MWDataDirs) and archive (-MWArchives) in load order with the names it provides, how many of them a later source overrides and how many it wins; a file name argument prints the source chain of that name, winner first; 'quit' exits"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		const bool bQuit = Args.Contains(TEXT("quit"));
		FString Name;
		for (const FString& Arg : Args)
		{
			if (Arg != TEXT("quit"))
			{
				Name = Arg;
			}
		}
		// -ExecCmds runs before the game world exists: wait for the game instance.
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Name, bQuit](float)
		{
			UWorld* World = GameWorld();
			UMwGameInstance* Instance = World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
			if (!Instance)
			{
				return true;
			}
			const FMwCachePaths Paths = FMwCachePaths::FromCommandLine(FCommandLine::Get());
			if (!Instance->EnsureDataFiles(Paths.DataDirs, Paths.Archives) || !Instance->DataFiles.IsValid())
			{
				UE_LOG(LogMw, Error, TEXT("data_sources: no data files: %s"), *Instance->DataFilesError);
				if (bQuit)
				{
					FPlatformMisc::RequestExitWithStatus(1, 1);
				}
				return false;
			}
			const FMwDataFiles& Files = *Instance->DataFiles;
			if (!Name.IsEmpty())
			{
				const TArray<FString> Chain = Files.ChainOf(Name);
				UE_LOG(LogMw, Display, TEXT("data_sources: chain %s sources=%d"), *Name, Chain.Num());
				for (const FString& Source : Chain)
				{
					UE_LOG(LogMw, Display, TEXT("data_sources:   %s"), *Source);
				}
				if (Chain.IsEmpty())
				{
					UE_LOG(LogMw, Warning, TEXT("data_sources: no source has %s"), *Name);
				}
			}
			else
			{
				for (int32 I = 0; I < Files.Sources().Num(); ++I)
				{
					const FMwDataSource& Source = Files.Sources()[I];
					UE_LOG(LogMw, Display, TEXT("data_sources: %s %d \"%s\" files=%d overridden=%d wins=%d"),
						Source.bArchive ? TEXT("archive") : TEXT("dir"), I + 1, *Source.Path, Source.Files, Source.Overridden, Source.Wins);
				}
				UE_LOG(LogMw, Display, TEXT("data_sources: total names=%d loose=%d"), Files.TotalNames(), Files.LooseFiles());
			}
			if (bQuit)
			{
				FPlatformMisc::RequestExit(false, TEXT("mw.data_sources"));
			}
			return false;
		}));
	}));

static FAutoConsoleCommandWithWorldAndArgs GMwVerifyContent(
	TEXT("mw.verify_content"),
	TEXT("Compares every island cell and interior of the scene index built from the ESM (-MWContent) with the cache JSON, field by field; max_lines=<cells shown, default 50>, 'quit' exits (code 1 on any difference)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		int32 MaxShown = 50;
		for (const FString& Arg : Args)
		{
			FParse::Value(*Arg, TEXT("max_lines="), MaxShown);
		}
		const bool bQuit = Args.Contains(TEXT("quit"));
		// -ExecCmds runs before the game world exists: wait for the game instance and the scene.
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([MaxShown, bQuit](float)
		{
			UWorld* World = GameWorld();
			UMwGameInstance* Instance = World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
			const AMwGameMode* Mode = World ? Cast<AMwGameMode>(World->GetAuthGameMode()) : nullptr;
			if (!Instance || !Mode || !Mode->HasScene())
			{
				return true;
			}
			const FMwCachePaths Paths = FMwCachePaths::FromCommandLine(FCommandLine::Get());
			if (!Instance->EnsureContent(Paths.ContentFiles) || !Instance->Content.IsValid())
			{
				UE_LOG(LogMw, Error, TEXT("verify_content: no content (pass -MWContent, e.g. game.py run --esm): %s"), *Instance->ContentError);
				if (bQuit)
				{
					FPlatformMisc::RequestExitWithStatus(true, 1);
				}
				return false;
			}
			const FMwContent& Content = *Instance->Content;
			const FMwCellIndex& Index = Mode->GetScene().Index;
			int32 Exteriors = 0, Interiors = 0, Differ = 0, Shown = 0, BadCache = 0, Missing = 0;
			for (const FIntPoint& Grid : Index.ExteriorGrids)
			{
				FMwCellDoc Built;
				const bool bBuilt = MwCellDocFromContent(Content, Grid, Built);
				++Exteriors;
				Differ += VerifyCell(FString::Printf(TEXT("%d,%d"), Grid.X, Grid.Y), Paths.CellPath(Grid), bBuilt, Built, Shown, MaxShown, BadCache, Missing) ? 0 : 1;
			}
			for (const TPair<FString, FString>& Pair : Index.InteriorFiles)
			{
				FMwCellDoc Built;
				const bool bBuilt = MwCellDocFromContent(Content, Pair.Key, Built);
				++Interiors;
				Differ += VerifyCell(Pair.Key, Paths.InteriorPath(Pair.Value), bBuilt, Built, Shown, MaxShown, BadCache, Missing) ? 0 : 1;
			}
			// Differ counts every cell that failed; the two other counts say why some did.
			Differ -= BadCache + Missing;
			UE_LOG(LogMw, Display, TEXT("verify_content done exteriors=%d interiors=%d differ=%d missing_in_esm=%d bad_cache=%d"), Exteriors, Interiors, Differ, Missing, BadCache);
			if (bQuit)
			{
				const bool bFailed = Differ + Missing + BadCache > 0;
				FPlatformMisc::RequestExitWithStatus(bFailed, bFailed ? 1 : 0);
			}
			return false;
		}));
	}));

static FAutoConsoleCommandWithWorldAndArgs GMwVerifyTextures(
	TEXT("mw.verify_textures"),
	TEXT("Verifies textures from Data Files against cache PNGs; max_lines=<n>, 'quit' exits (code 1 on failures)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		int32 MaxLines = 50;
		for (const FString& Arg : Args)
		{
			FParse::Value(*Arg, TEXT("max_lines="), MaxLines);
		}
		const bool bQuit = Args.Contains(TEXT("quit"));
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([MaxLines, bQuit](float)
		{
			UWorld* World = GameWorld();
			UMwGameInstance* Instance = World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
			if (!Instance)
			{
				return true;
			}
			const FMwCachePaths Paths = FMwCachePaths::FromCommandLine(FCommandLine::Get());
			if (!Instance->EnsureDataFiles(Paths.DataDirs, Paths.Archives) || !Instance->DataFiles.IsValid())
			{
				UE_LOG(LogMw, Error, TEXT("verify_textures: no data files (%s): %s"), *Paths.DataDir, *Instance->DataFilesError);
				if (bQuit)
				{
					FPlatformMisc::RequestExitWithStatus(true, 1);
				}
				return false;
			}
			const FMwDataFiles& Files = *Instance->DataFiles;
			const FString TexturesRoot = Paths.Root + TEXT("/textures");
			TArray<FString> JsonFiles;
			IFileManager::Get().FindFilesRecursive(JsonFiles, *TexturesRoot, TEXT("*.json"), true, false);
			int32 Textures = 0;
			int32 Bc = 0;
			int32 Rgba = 0;
			int32 Unpacked = 0;
			int32 Differ = 0;
			int32 Missing = 0;
			int32 BadCache = 0;
			double WorstMean = 0.0;
			double WorstMax = 0.0;
			int32 Shown = 0;
			for (const FString& JsonPath : JsonFiles)
			{
				FString FileName = FPaths::GetCleanFilename(JsonPath);
				if (FileName.StartsWith(TEXT("_")))
				{
					continue;
				}
				++Textures;
				FString JsonText;
				if (!FFileHelper::LoadFileToString(JsonText, *JsonPath))
				{
					++BadCache;
					if (Shown++ < MaxLines)
					{
						UE_LOG(LogMw, Warning, TEXT("verify_textures diff %s: bad cache (read)"), *JsonPath);
					}
					continue;
				}
				TSharedPtr<FJsonObject> JsonObj;
				TSharedRef<TJsonReader<TCHAR>> Reader = TJsonReaderFactory<TCHAR>::Create(JsonText);
				if (!FJsonSerializer::Deserialize(Reader, JsonObj) || !JsonObj.IsValid())
				{
					++BadCache;
					if (Shown++ < MaxLines)
					{
						UE_LOG(LogMw, Warning, TEXT("verify_textures diff %s: bad cache (parse)"), *JsonPath);
					}
					continue;
				}
				FString Source;
				int32 Width = 0;
				int32 Height = 0;
				double Opaque = 1.0;
				double Clear = 0.0;
				double Partial = 0.0;
				if (JsonObj->TryGetStringField(TEXT("source"), Source) &&
				    JsonObj->TryGetNumberField(TEXT("width"), Width) &&
				    JsonObj->TryGetNumberField(TEXT("height"), Height))
				{
					const TSharedPtr<FJsonObject>* AlphaPtr = nullptr;
					if (JsonObj->TryGetObjectField(TEXT("alpha"), AlphaPtr))
					{
						(*AlphaPtr)->TryGetNumberField(TEXT("opaque"), Opaque);
						(*AlphaPtr)->TryGetNumberField(TEXT("clear"), Clear);
						(*AlphaPtr)->TryGetNumberField(TEXT("partial"), Partial);
					}
				}
				else
				{
					++BadCache;
					if (Shown++ < MaxLines)
					{
						UE_LOG(LogMw, Warning, TEXT("verify_textures diff %s: bad cache (missing fields)"), *JsonPath);
					}
					continue;
				}
				FString PngPath = JsonPath;
				PngPath.ReplaceInline(TEXT(".json"), TEXT(".png"));
				TArray<uint8> PngBytes;
				if (!FFileHelper::LoadFileToArray(PngBytes, *PngPath))
				{
					++BadCache;
					if (Shown++ < MaxLines)
					{
						UE_LOG(LogMw, Warning, TEXT("verify_textures diff %s: bad cache (png missing)"), *JsonPath);
					}
					continue;
				}
				FMwImage PngImage;
				FString PngError;
				if (!MwDecodePng(PngBytes, PngImage, PngError))
				{
					++BadCache;
					if (Shown++ < MaxLines)
					{
						UE_LOG(LogMw, Warning, TEXT("verify_textures diff %s: bad cache (png decode)"), *JsonPath);
					}
					continue;
				}
				FMwLoadedTexture Loaded;
				FString LoadError;
				if (!MwLoadTexture(Files, Source, Loaded, LoadError))
				{
					++Missing;
					if (Shown++ < MaxLines)
					{
						UE_LOG(LogMw, Warning, TEXT("verify_textures diff %s: missing"), *Source);
					}
					continue;
				}
				if (Loaded.Format != PF_Unknown)
				{
					++Bc;
				}
				else
				{
					++Rgba;
				}
				if (Loaded.bUnpacked)
				{
					++Unpacked;
				}
				int32 LoadedWidth = 0;
				int32 LoadedHeight = 0;
				if (Loaded.Format == PF_Unknown)
				{
					if (Loaded.Image.Mips.Num() == 0)
					{
						++BadCache;
						continue;
					}
					LoadedWidth = Loaded.Image.Mips[0].Width;
					LoadedHeight = Loaded.Image.Mips[0].Height;
				}
				else
				{
					if (Loaded.Blocks.Num() == 0)
					{
						++BadCache;
						continue;
					}
					LoadedWidth = Loaded.Blocks[0].Width;
					LoadedHeight = Loaded.Blocks[0].Height;
				}
				bool bFail = false;
				FString Reason;
				if (LoadedWidth != Width || LoadedHeight != Height)
				{
					bFail = true;
					Reason = TEXT("size mismatch");
				}
				TArray<uint8> LoadedBgra;
				FString DecodeError;
				if (Loaded.Format == PF_Unknown)
				{
					LoadedBgra = Loaded.Image.Mips[0].Bgra;
				}
				else
				{
					EMwDdsFormat DdsFormat = EMwDdsFormat::Unsupported;
					if (Loaded.Format == PF_DXT1)
					{
						DdsFormat = EMwDdsFormat::BC1;
					}
					else if (Loaded.Format == PF_DXT3)
					{
						DdsFormat = EMwDdsFormat::BC2;
					}
					else if (Loaded.Format == PF_DXT5)
					{
						DdsFormat = EMwDdsFormat::BC3;
					}
					FMwDds Dds;
					Dds.Format = DdsFormat;
					FMwDdsMip Mip;
					Mip.Width = LoadedWidth;
					Mip.Height = LoadedHeight;
					Mip.Data = Loaded.Blocks[0].Blocks;
					Dds.Mips.Add(Mip);
					if (!MwDecodeDdsMip(Dds, 0, LoadedBgra, DecodeError))
					{
						++BadCache;
						if (Shown++ < MaxLines)
						{
							UE_LOG(LogMw, Warning, TEXT("verify_textures diff %s: decode failed"), *Source);
						}
						continue;
					}
				}
				const TArray<uint8>& PngBgra = PngImage.Mips[0].Bgra;
				if (LoadedBgra.Num() != PngBgra.Num())
				{
					bFail = true;
					Reason = TEXT("pixel size mismatch");
				}
				else
				{
					double SumAbs = 0.0;
					int32 MaxAbs = 0;
					const int32 PixelCount = LoadedBgra.Num() / 4;
					for (int32 i = 0; i < PixelCount; ++i)
					{
						for (int32 c = 0; c < 4; ++c)
						{
							int32 Diff = FMath::Abs((int)LoadedBgra[i*4 + c] - (int)PngBgra[i*4 + c]);
							SumAbs += Diff;
							MaxAbs = FMath::Max(MaxAbs, Diff);
						}
					}
					double Mean = SumAbs / (PixelCount * 4);
					if (Mean > 2.0 || MaxAbs > 8)
					{
						bFail = true;
						Reason = FString::Printf(TEXT("pixel diff format=%d mean=%.2f max=%d"), (int32)Loaded.Format, Mean, MaxAbs);
					}
					if (Mean > WorstMean)
					{
						WorstMean = Mean;
					}
					if (MaxAbs > WorstMax)
					{
						WorstMax = MaxAbs;
					}
				}
				if (!bFail)
				{
					double DiffOpaque = FMath::Abs(Loaded.Info.Opaque - Opaque);
					double DiffClear = FMath::Abs(Loaded.Info.Clear - Clear);
					double DiffPartial = FMath::Abs(Loaded.Info.Partial - Partial);
					if (DiffOpaque > 1e-6 || DiffClear > 1e-6 || DiffPartial > 1e-6)
					{
						bFail = true;
						Reason = TEXT("alpha mismatch");
					}
				}
				if (bFail)
				{
					++Differ;
					if (Shown++ < MaxLines)
					{
						UE_LOG(LogMw, Warning, TEXT("verify_textures diff %s: %s"), *Source, *Reason);
					}
				}
			}
			UE_LOG(LogMw, Display, TEXT("verify_textures done textures=%d bc=%d rgba=%d unpacked=%d differ=%d missing=%d bad_cache=%d max_mean=%.3f max_abs=%.0f"),
				Textures, Bc, Rgba, Unpacked, Differ, Missing, BadCache, WorstMean, WorstMax);
			if (bQuit)
			{
				const bool bFailed = Differ + Missing + BadCache > 0;
				FPlatformMisc::RequestExitWithStatus(bFailed, bFailed ? 1 : 0);
			}
			return false;
		}));
	}));

// Runtime step 8: every NIF of <cache>/nif read by MwParseNif against the es3 reference of
// tools/tes3tool/nif_reference.py (<cache>/reports/nif_ref.json).
static FAutoConsoleCommandWithWorldAndArgs GMwVerifyNif(
	TEXT("mw.verify_nif"),
	TEXT("Reads every NIF of <cache>/nif and compares it with reports/nif_ref.json; max_lines=<n>, 'quit' exits (code 1 on differences)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		int32 MaxLines = 50;
		for (const FString& Arg : Args)
		{
			FParse::Value(*Arg, TEXT("max_lines="), MaxLines);
		}
		const bool bQuit = Args.Contains(TEXT("quit"));
		const FMwCachePaths Paths = FMwCachePaths::FromCommandLine(FCommandLine::Get());
		FString Text;
		TSharedPtr<FJsonObject> Ref;
		if (!FFileHelper::LoadFileToString(Text, *(Paths.Root / TEXT("reports/nif_ref.json"))) ||
			!FJsonSerializer::Deserialize(TJsonReaderFactory<TCHAR>::Create(Text), Ref) || !Ref.IsValid())
		{
			UE_LOG(LogMw, Error, TEXT("verify_nif: no reports/nif_ref.json"));
			if (bQuit)
			{
				FPlatformMisc::RequestExitWithStatus(true, 1);
			}
			return;
		}
		int32 Files = 0, Failed = 0, Differ = 0, Shown = 0, Blocks = 0;
		double ParseMs = 0.0;
		auto Report = [&](const FString& Line)
		{
			if (Shown++ < MaxLines)
			{
				UE_LOG(LogMw, Warning, TEXT("verify_nif %s"), *Line);
			}
		};
		auto Near = [](double A, double B) { return FMath::Abs(A - B) <= 0.01 + 1e-5 * FMath::Abs(B); };
		auto Ints = [](const TSharedPtr<FJsonObject>& O, const TCHAR* Field)
		{
			TArray<int32> Out;
			const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
			if (O->TryGetArrayField(Field, Values))
			{
				for (const TSharedPtr<FJsonValue>& V : *Values)
				{
					Out.Add(static_cast<int32>(V->AsNumber()));
				}
			}
			return Out;
		};
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : Ref->Values)
		{
			++Files;
			const TSharedPtr<FJsonObject> FileRef = Entry.Value->AsObject();
			TArray<uint8> Bytes;
			FMwNif Nif;
			FString Error;
			const double Start = FPlatformTime::Seconds();
			const bool bOk = FFileHelper::LoadFileToArray(Bytes, *(Paths.Root / TEXT("nif") / Entry.Key)) && MwParseNif(Bytes, Nif, Error);
			ParseMs += (FPlatformTime::Seconds() - Start) * 1000.0;
			if (!bOk)
			{
				++Failed;
				Report(FString::Printf(TEXT("%s: failed: %s"), *Entry.Key, *Error));
				continue;
			}
			const TArray<TSharedPtr<FJsonValue>>& RefBlocks = FileRef->GetArrayField(TEXT("blocks"));
			TArray<FString> Diffs;
			if (RefBlocks.Num() != Nif.Blocks.Num())
			{
				Diffs.Add(FString::Printf(TEXT("blocks %d vs %d"), Nif.Blocks.Num(), RefBlocks.Num()));
			}
			if (Ints(FileRef, TEXT("roots")) != Nif.Roots)
			{
				Diffs.Add(TEXT("roots"));
			}
			for (int32 I = 0; I < FMath::Min(RefBlocks.Num(), Nif.Blocks.Num()); ++I)
			{
				const TSharedPtr<FJsonObject> R = RefBlocks[I]->AsObject();
				const FMwNifBlock& B = Nif.Blocks[I];
				++Blocks;
				auto Diff = [&](const TCHAR* What) { Diffs.Add(FString::Printf(TEXT("block %d %s: %s"), I, *B.Type, What)); };
				if (R->GetStringField(TEXT("type")) != B.Type) { Diff(TEXT("type")); continue; }
				FString Name;
				if (R->TryGetStringField(TEXT("name"), Name) && Name != B.Name) Diff(TEXT("name"));
				double Num = 0.0;
				if (R->TryGetNumberField(TEXT("flags"), Num) && int32(Num) != B.Flags) Diff(TEXT("flags"));
				if (R->HasField(TEXT("translation")))
				{
					const TArray<TSharedPtr<FJsonValue>>& T = R->GetArrayField(TEXT("translation"));
					const TArray<TSharedPtr<FJsonValue>>& Rot = R->GetArrayField(TEXT("rotation"));
					bool bSame = Near(B.Scale, R->GetNumberField(TEXT("scale")));
					for (int32 K = 0; K < 3; ++K) bSame &= Near(B.Translation[K], T[K]->AsNumber());
					for (int32 K = 0; K < 9; ++K) bSame &= Near(B.Rotation[K], Rot[K]->AsNumber());
					if (!bSame) Diff(TEXT("transform"));
					if (Ints(R, TEXT("properties")) != B.Properties) Diff(TEXT("properties"));
				}
				if (R->HasField(TEXT("children")) && Ints(R, TEXT("children")) != B.Children) Diff(TEXT("children"));
				if (R->TryGetNumberField(TEXT("data"), Num) && int32(Num) != B.Data) Diff(TEXT("data"));
				if (R->TryGetNumberField(TEXT("skin"), Num) && int32(Num) != B.Skin) Diff(TEXT("skin"));
				if (R->TryGetNumberField(TEXT("vertices"), Num))
				{
					double V = 0, N = 0, C = 0, U = 0;
					int64 T = 0;
					for (const FVector3f& P : B.Vertices) V += double(P.X) + P.Y + P.Z;
					for (const FVector3f& P : B.Normals) N += double(P.X) + P.Y + P.Z;
					for (const FVector4f& P : B.Colors) C += double(P.X) + P.Y + P.Z + P.W;
					for (const FVector2f& P : B.Uvs) U += double(P.X) + P.Y;
					for (uint16 Index : B.Triangles) T += Index;
					if (int32(Num) != B.Vertices.Num()) Diff(TEXT("vertex count"));
					if (!Near(V, R->GetNumberField(TEXT("vertex_sum")))) Diff(TEXT("vertices"));
					if (!Near(N, R->GetNumberField(TEXT("normal_sum")))) Diff(TEXT("normals"));
					if (!Near(C, R->GetNumberField(TEXT("color_sum")))) Diff(TEXT("colors"));
					if (!Near(U, R->GetNumberField(TEXT("uv_sum")))) Diff(TEXT("uvs"));
					if (int32(R->GetNumberField(TEXT("triangles"))) != B.Triangles.Num() / 3) Diff(TEXT("triangle count"));
					if (int64(R->GetNumberField(TEXT("triangle_sum"))) != T) Diff(TEXT("triangles"));
				}
				if (R->TryGetNumberField(TEXT("base_texture"), Num) && int32(Num) != B.BaseTexture) Diff(TEXT("base texture"));
				FString FileName;
				if (R->TryGetStringField(TEXT("filename"), FileName) && FileName != B.FileName) Diff(TEXT("filename"));
				if (R->TryGetNumberField(TEXT("test_ref"), Num) && int32(Num) != B.TestRef) Diff(TEXT("test ref"));
				if (R->TryGetNumberField(TEXT("root"), Num) && int32(Num) != B.SkinRoot) Diff(TEXT("skin root"));
				if (R->HasField(TEXT("bones")) && Ints(R, TEXT("bones")) != B.Bones) Diff(TEXT("bones"));
				if (R->HasField(TEXT("bone_weights")))
				{
					TArray<int32> Counts;
					double Sum = 0.0;
					for (const FMwNifBoneData& Bone : B.BoneData)
					{
						Counts.Add(Bone.Weights.Num());
						for (const TPair<uint16, float>& W : Bone.Weights) Sum += W.Value;
					}
					if (Counts != Ints(R, TEXT("bone_weights")) || !Near(Sum, R->GetNumberField(TEXT("weight_sum")))) Diff(TEXT("bone weights"));
				}
			}
			if (Diffs.Num())
			{
				++Differ;
				Report(FString::Printf(TEXT("%s: %s"), *Entry.Key, *FString::Join(Diffs, TEXT("; ")).Left(400)));
			}
		}
		UE_LOG(LogMw, Display, TEXT("verify_nif done files=%d blocks=%d failed=%d differ=%d parse_ms=%.1f"), Files, Blocks, Failed, Differ, ParseMs);
		if (bQuit)
		{
			const bool bFailed = Failed + Differ > 0;
			FPlatformMisc::RequestExitWithStatus(bFailed, bFailed ? 1 : 0);
		}
	}));

// Runtime step 3a: every .nif name the data sources provide (FMwDataFiles, the winning file of each name) read
// by MwParseNif. One line per failure, then the count per error text.
static FAutoConsoleCommandWithWorldAndArgs GMwVerifyDataNifs(
	TEXT("mw.verify_data_nifs"),
	TEXT("Parses every NIF of the data sources with the reader; filter=<substring>, max_lines=<n>, 'quit' exits (code 1 on failures)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		int32 MaxLines = 50;
		FString Filter;
		for (const FString& Arg : Args)
		{
			FParse::Value(*Arg, TEXT("max_lines="), MaxLines);
			FParse::Value(*Arg, TEXT("filter="), Filter);
		}
		const bool bQuit = Args.Contains(TEXT("quit"));
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([MaxLines, Filter, bQuit](float)
		{
			UWorld* World = GameWorld();
			UMwGameInstance* Instance = World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
			if (!Instance)
			{
				return true;
			}
			const FMwCachePaths Paths = FMwCachePaths::FromCommandLine(FCommandLine::Get());
			if (!Instance->EnsureDataFiles(Paths.DataDirs, Paths.Archives) || !Instance->DataFiles.IsValid())
			{
				UE_LOG(LogMw, Error, TEXT("verify_data_nifs: no data files: %s"), *Instance->DataFilesError);
				if (bQuit)
				{
					FPlatformMisc::RequestExitWithStatus(true, 1);
				}
				return false;
			}
			const FMwDataFiles& Files = *Instance->DataFiles;
			const TArray<FString> Names = Files.List(TEXT("meshes"), TEXT("nif"));
			int32 FilesParsed = 0, Ok = 0, Failed = 0, Shown = 0;
			TMap<FString, int32> Kinds;
			for (const FString& Name : Names)
			{
				if (!Filter.IsEmpty() && !Name.Contains(Filter))
				{
					continue;
				}
				++FilesParsed;
				TArray<uint8> Bytes;
				FMwNif Nif;
				FString Error;
				if (!Files.Read(Name, Bytes) || !MwParseNif(Bytes, Nif, Error))
				{
					++Failed;
					Kinds.Add(Error, Kinds.FindRef(Error) + 1);
					if (Shown++ < MaxLines)
					{
						UE_LOG(LogMw, Warning, TEXT("verify_data_nifs %s [%s]: %s"), *Name, *Files.SourceOf(Name), *Error);
					}
				}
				else
				{
					++Ok;
				}
			}
			UE_LOG(LogMw, Display, TEXT("verify_data_nifs: files=%d ok=%d failed=%d"), FilesParsed, Ok, Failed);
			for (const TPair<FString, int32>& Pair : Kinds)
			{
				UE_LOG(LogMw, Display, TEXT("verify_data_nifs error %d x: %s"), Pair.Value, *Pair.Key);
			}
			if (bQuit)
			{
				FPlatformMisc::RequestExitWithStatus(Failed > 0, Failed > 0 ? 1 : 0);
			}
			return false;
		}));
	}));

// Runtime step 8: every GLB of <cache>/meshes against the mesh MwNifToMesh makes from the NIF in Data Files.
static FAutoConsoleCommandWithWorldAndArgs GMwVerifyMeshes(
	TEXT("mw.verify_meshes"),
	TEXT("Compares every cached GLB with the mesh built from its NIF in Data Files; max_lines=<n>, filter=<substring>, 'quit' exits (code 1 on differences)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		int32 MaxLines = 50;
		FString Filter;
		FMwMeshCompareTolerance Tol;
		for (const FString& Arg : Args)
		{
			FParse::Value(*Arg, TEXT("max_lines="), MaxLines);
			FParse::Value(*Arg, TEXT("filter="), Filter);
			FParse::Value(*Arg, TEXT("normal_tol="), Tol.Normal);
			FParse::Value(*Arg, TEXT("pos_tol="), Tol.PositionCm);
			FParse::Value(*Arg, TEXT("uv_tol="), Tol.Uv);
			FParse::Value(*Arg, TEXT("color_tol="), Tol.Color);
		}
		const bool bQuit = Args.Contains(TEXT("quit"));
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([MaxLines, Filter, bQuit, Tol](float)
		{
			UWorld* World = GameWorld();
			UMwGameInstance* Instance = World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
			if (!Instance)
			{
				return true;
			}
			const FMwCachePaths Paths = FMwCachePaths::FromCommandLine(FCommandLine::Get());
			if (!Instance->EnsureDataFiles(Paths.DataDirs, Paths.Archives) || !Instance->DataFiles.IsValid())
			{
				UE_LOG(LogMw, Error, TEXT("verify_meshes: no data files: %s"), *Instance->DataFilesError);
				if (bQuit)
				{
					FPlatformMisc::RequestExitWithStatus(true, 1);
				}
				return false;
			}
			const FString MeshesRoot = Paths.Root / TEXT("meshes");
			TArray<FString> Glbs;
			IFileManager::Get().FindFilesRecursive(Glbs, *MeshesRoot, TEXT("*.glb"), true, false);
			Glbs.Sort();
			int32 Meshes = 0, Missing = 0, Failed = 0, Differ = 0, BadCache = 0, Shown = 0;
			double WorstPos = 0, WorstNormal = 0, WorstUv = 0, WorstColor = 0, NifMs = 0;
			TMap<FString, int32> Kinds;
			auto Report = [&](const FString& Line)
			{
				if (Shown++ < MaxLines)
				{
					UE_LOG(LogMw, Warning, TEXT("verify_meshes %s"), *Line);
				}
			};
			for (const FString& Glb : Glbs)
			{
				FString Rel = Glb.RightChop(MeshesRoot.Len() + 1).Replace(TEXT("\\"), TEXT("/"));
				Rel = FPaths::ChangeExtension(Rel, TEXT("nif"));
				// Terrain GLBs are made by tools/tes3tool/terrain.py, not from a NIF.
				if (Rel.StartsWith(TEXT("terrain/")) || (!Filter.IsEmpty() && !Rel.Contains(Filter)))
				{
					continue;
				}
				++Meshes;
				TArray<uint8> Bytes;
				FString Text, Error;
				FMwGlbMesh Cached;
				TMap<FName, FMwSlotDesc> CachedSlots;
				if (!FFileHelper::LoadFileToArray(Bytes, *Glb) || !MwParseGlb(Bytes, Cached, Error) ||
					!FFileHelper::LoadFileToString(Text, *FPaths::ChangeExtension(Glb, TEXT("materials.json"))) || !MwParseSlots(Text, CachedSlots, Error))
				{
					++BadCache;
					Report(FString::Printf(TEXT("%s: bad cache: %s"), *Rel, *Error));
					continue;
				}
				TArray<uint8> NifBytes;
				if (!Instance->DataFiles->Read(TEXT("meshes/") + Rel, NifBytes))
				{
					++Missing;
					Report(FString::Printf(TEXT("%s: missing"), *Rel));
					continue;
				}
				const double Start = FPlatformTime::Seconds();
				FMwNif Nif;
				FMwGlbMesh Built;
				TMap<FName, FMwSlotDesc> BuiltSlots;
				const bool bBuilt = MwParseNif(NifBytes, Nif, Error) && MwNifToMesh(Nif, Built, BuiltSlots, Error);
				NifMs += (FPlatformTime::Seconds() - Start) * 1000.0;
				if (!bBuilt)
				{
					++Failed;
					Report(FString::Printf(TEXT("%s: failed: %s"), *Rel, *Error));
					continue;
				}
				if (!Filter.IsEmpty())
				{
					for (const FMwGlbMesh* M : {&Cached, &Built})
					{
						FString Line;
						for (const FMwGlbSection& S : M->Sections)
						{
							Line += FString::Printf(TEXT(" %s=%d"), *S.Slot.ToString(), S.Indices.Num() / 3);
							for (int32 K = 0; K < S.Indices.Num(); ++K)
							{
								const uint32 V = S.Indices[K];
								Line += FString::Printf(TEXT(" [p %s n %s uv %s c %s]"), *S.Positions[V].ToString(), *S.Normals[V].ToString(),
									S.UVs.IsValidIndex(V) ? *S.UVs[V].ToString() : TEXT("-"), S.Colors.IsValidIndex(V) ? *S.Colors[V].ToString() : TEXT("-"));
							}
						}
						UE_LOG(LogMw, Display, TEXT("verify_meshes %s %s:%s"), *Rel, M == &Cached ? TEXT("glb") : TEXT("nif"), *Line);
					}
				}
				const FMwMeshCompareResult Result = MwCompareMeshes(Cached, CachedSlots, Built, BuiltSlots, Tol);
				WorstPos = FMath::Max(WorstPos, Result.MaxPositionCm);
				WorstNormal = FMath::Max(WorstNormal, Result.MaxNormal);
				WorstUv = FMath::Max(WorstUv, Result.MaxUv);
				WorstColor = FMath::Max(WorstColor, Result.MaxColor);
				if (!Result.bEqual)
				{
					++Differ;
					for (const FString& D : Result.Differences)
					{
						// Kind of difference without numbers, for the summary.
						FString Kind = D;
						for (TCHAR& C : Kind) { if (FChar::IsDigit(C)) C = TEXT('#'); }
						const int32 Colon = Kind.Find(TEXT(":"));
						++Kinds.FindOrAdd(Colon >= 0 ? Kind.RightChop(Colon + 1).TrimStart() : Kind);
					}
					Report(FString::Printf(TEXT("%s: %s"), *Rel, *FString::Join(Result.Differences, TEXT("; ")).Left(300)));
				}
			}
			for (const TPair<FString, int32>& Kind : Kinds)
			{
				UE_LOG(LogMw, Display, TEXT("verify_meshes kind %d x %s"), Kind.Value, *Kind.Key);
			}
			UE_LOG(LogMw, Display, TEXT("verify_meshes done meshes=%d differ=%d missing=%d failed=%d bad_cache=%d max_pos_cm=%.4f max_normal=%.4f max_uv=%.5f max_color=%.4f nif_ms=%.1f"),
				Meshes, Differ, Missing, Failed, BadCache, WorstPos, WorstNormal, WorstUv, WorstColor, NifMs);
			if (bQuit)
			{
				const bool bFailed = Differ + Missing + Failed + BadCache > 0;
				FPlatformMisc::RequestExitWithStatus(bFailed, bFailed ? 1 : 0);
			}
			return false;
		}));
	}));

// Runtime step 9: the scene built from the scene file and the content against <cache>/scenes/<name>.json.
static FAutoConsoleCommandWithWorldAndArgs GMwVerifyScene(
	TEXT("mw.verify_scene"),
	TEXT("Compares the scene of -MWSceneFile and the content with the scene description of the cache; quit exits (code 1 on differences)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		const bool bQuit = Args.Contains(TEXT("quit"));
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([bQuit](float)
		{
			UWorld* World = GameWorld();
			UMwGameInstance* Instance = World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
			if (!Instance)
			{
				return true;
			}
			const FMwCachePaths Paths = FMwCachePaths::FromCommandLine(FCommandLine::Get());
			FString Text, Error;
			FMwSceneDesc Cached;
			TArray<FString> Diffs;
			if (!Instance->EnsureContent(Paths.ContentFiles) || !Instance->EnsureScene(Paths.SceneFile))
			{
				Diffs.Add(TEXT("failed: ") + (Instance->SceneError.IsEmpty() ? Instance->ContentError : Instance->SceneError));
			}
			else if (!FFileHelper::LoadFileToString(Text, *Paths.ScenePath()) || !MwParseScene(Text, Cached, Error))
			{
				Diffs.Add(TEXT("bad cache: ") + Paths.ScenePath() + TEXT(" ") + Error);
			}
			else
			{
				Diffs = MwSceneDiff(*Instance->SceneData, Cached);
				UE_LOG(LogMw, Display, TEXT("verify_scene cells=%d interiors=%d exterior_names=%d entries=%d"), Cached.Cells.Num(),
					Cached.Index.InteriorFiles.Num(), Cached.Index.ExteriorNames.Num(), Cached.Index.InteriorEntries.Num());
			}
			for (const FString& Diff : Diffs)
			{
				UE_LOG(LogMw, Warning, TEXT("verify_scene diff %s"), *Diff);
			}
			UE_LOG(LogMw, Display, TEXT("verify_scene done differ=%d"), Diffs.Num());
			if (bQuit)
			{
				FPlatformMisc::RequestExitWithStatus(Diffs.Num() > 0, Diffs.Num() > 0 ? 1 : 0);
			}
			return false;
		}));
	}));

// Runtime step 9: the terrain of every cell of the scene built from LAND against the terrain GLB of the cache.
static FAutoConsoleCommandWithWorldAndArgs GMwVerifyTerrain(
	TEXT("mw.verify_terrain"),
	TEXT("Compares the terrain built from LAND with the cache GLB for every cell of the cached scene; max_lines=<n>, quit exits (code 1 on differences)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		int32 MaxLines = 50;
		for (const FString& Arg : Args)
		{
			FParse::Value(*Arg, TEXT("max_lines="), MaxLines);
		}
		const bool bQuit = Args.Contains(TEXT("quit"));
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([MaxLines, bQuit](float)
		{
			UWorld* World = GameWorld();
			UMwGameInstance* Instance = World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
			if (!Instance)
			{
				return true;
			}
			const FMwCachePaths Paths = FMwCachePaths::FromCommandLine(FCommandLine::Get());
			FString Text, Error;
			FMwSceneDesc Scene;
			int32 Cells = 0, Differ = 0, Failed = 0, BadCache = 0, NoLand = 0, Shown = 0;
			double WorstPos = 0, WorstNormal = 0, WorstUv = 0, WorstColor = 0, BuildMs = 0;
			auto Report = [&](const FString& Line)
			{
				if (Shown++ < MaxLines)
				{
					UE_LOG(LogMw, Warning, TEXT("verify_terrain %s"), *Line);
				}
			};
			if (!Instance->EnsureContent(Paths.ContentFiles) || !FFileHelper::LoadFileToString(Text, *Paths.ScenePath()) || !MwParseScene(Text, Scene, Error))
			{
				UE_LOG(LogMw, Error, TEXT("verify_terrain: no content or cached scene: %s %s"), *Instance->ContentError, *Error);
				if (bQuit)
				{
					FPlatformMisc::RequestExitWithStatus(true, 1);
				}
				return false;
			}
			const FMwContent& Content = *Instance->Content;
			const TSet<FIntPoint> LandCells = MwTerrainLandCells(Content, Scene.Cells);
			for (const FIntPoint& Cell : Scene.Cells)
			{
				const FString Key = MwTerrainKey(Cell);
				const FString Glb = Paths.MeshPath(Key);
				const bool bCached = FPaths::FileExists(Glb);
				if (!LandCells.Contains(Cell))
				{
					++NoLand;
					if (bCached)
					{
						++Differ;
						Report(FString::Printf(TEXT("%s: cached terrain but no LAND"), *Key));
					}
					continue;
				}
				++Cells;
				TArray<uint8> Bytes;
				FMwGlbMesh Cached, Built;
				TMap<FName, FMwSlotDesc> CachedSlots, BuiltSlots;
				if (!FFileHelper::LoadFileToArray(Bytes, *Glb) || !MwParseGlb(Bytes, Cached, Error) ||
					!FFileHelper::LoadFileToString(Text, *Paths.MaterialDescPath(Key)) || !MwParseSlots(Text, CachedSlots, Error))
				{
					++BadCache;
					Report(FString::Printf(TEXT("%s: bad cache: %s"), *Key, *Error));
					continue;
				}
				const double Start = FPlatformTime::Seconds();
				const bool bBuilt = MwBuildTerrain(Content, Cell, MwTerrainOpenSides(LandCells, Cell), Built, BuiltSlots, Error);
				BuildMs += (FPlatformTime::Seconds() - Start) * 1000.0;
				if (!bBuilt)
				{
					++Failed;
					Report(FString::Printf(TEXT("%s: failed: %s"), *Key, *Error));
					continue;
				}
				const FMwMeshCompareResult Result = MwCompareMeshes(Cached, CachedSlots, Built, BuiltSlots, FMwMeshCompareTolerance());
				WorstPos = FMath::Max(WorstPos, Result.MaxPositionCm);
				WorstNormal = FMath::Max(WorstNormal, Result.MaxNormal);
				WorstUv = FMath::Max(WorstUv, Result.MaxUv);
				WorstColor = FMath::Max(WorstColor, Result.MaxColor);
				if (!Result.bEqual)
				{
					++Differ;
					Report(FString::Printf(TEXT("%s: %s"), *Key, *FString::Join(Result.Differences, TEXT("; ")).Left(300)));
				}
			}
			UE_LOG(LogMw, Display, TEXT("verify_terrain done cells=%d no_land=%d differ=%d failed=%d bad_cache=%d max_pos_cm=%.4f max_normal=%.4f max_uv=%.5f max_color=%.4f build_ms=%.1f"),
				Cells, NoLand, Differ, Failed, BadCache, WorstPos, WorstNormal, WorstUv, WorstColor, BuildMs);
			if (bQuit)
			{
				const bool bFailed = Differ + Failed + BadCache > 0;
				FPlatformMisc::RequestExitWithStatus(bFailed, bFailed ? 1 : 0);
			}
			return false;
		}));
	}));

// Runtime step 10: many travels in a row in a random order, to provoke the crash on map change.
static FAutoConsoleCommandWithWorldAndArgs GMwTravelStress(
	TEXT("mw.travel_stress"),
	TEXT("Travels count=<n> times (default 100) between random interiors and named island cells, seed=<n>; waits for each scene to be ready, or with delay_ms=<n> leaves that long after the map opened; stall_ms=<n> makes the render thread sleep that long before each travel; quit exits afterwards (code 1 when a travel failed)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		int32 Count = 100, Seed = 1;
		double DelayMs = -1.0, StallMs = 0.0;
		for (const FString& Arg : Args)
		{
			FParse::Value(*Arg, TEXT("count="), Count);
			FParse::Value(*Arg, TEXT("seed="), Seed);
			FParse::Value(*Arg, TEXT("delay_ms="), DelayMs);
			FParse::Value(*Arg, TEXT("stall_ms="), StallMs);
		}
		const bool bQuit = Args.Contains(TEXT("quit"));
		bool bArmed = false;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Count, Seed, DelayMs, StallMs, bQuit, bArmed](float) mutable
		{
			if (!bArmed)
			{
				UWorld* World = GameWorld();
				UMwGameInstance* Instance = World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
				AMwGameMode* Mode = World ? Cast<AMwGameMode>(World->GetAuthGameMode()) : nullptr;
				if (!Instance || !Mode || !Mode->HasScene())
				{
					return true;
				}
				if (Instance->Crawl.IsSet() || Instance->DoorTest.IsSet())
				{
					UE_LOG(LogMw, Warning, TEXT("mw.travel_stress: a crawl or door test is already running"));
					return false;
				}
				const FMwCellIndex& Index = Mode->GetScene().Index;
				TArray<FString> Pool;
				Index.InteriorDisplayNames.GenerateValueArray(Pool);
				TArray<FString> Islands;
				Index.ExteriorDisplayNames.GenerateValueArray(Islands);
				Pool.Append(Islands);
				Pool.Sort();
				FMwCrawlState State;
				State.bStress = true;
				State.StressDelayMs = DelayMs;
				State.StressStallMs = StallMs;
				State.bQuit = bQuit;
				FRandomStream Random(Seed);
				for (int32 I = 0; I < FMath::Max(Count, 0) && Pool.Num() > 0; ++I)
				{
					const FString& Name = Pool[Random.RandRange(0, Pool.Num() - 1)];
					State.Names.Add(Name);
					State.Targets.Add(MwTravelTargetFor(Index, Name));
				}
				State.End = State.Names.Num();
				if (State.End == 0)
				{
					UE_LOG(LogMw, Warning, TEXT("mw.travel_stress: nothing to travel to"));
					if (bQuit)
					{
						FPlatformMisc::RequestExitWithStatus(true, 1);
					}
					return false;
				}
				UE_LOG(LogMw, Display, TEXT("travel_stress start travels=%d pool=%d seed=%d"), State.End, Pool.Num(), Seed);
				Instance->Crawl = State;
				Mode->SetFlying(true);
				bArmed = true;
			}
			return CrawlStep();
		}));
	}));

// Runtime step 10: a swing door of the current interior is a wall when closed, opens in a second when used, lets the
// pawn through and closes again.
static FAutoConsoleCommandWithWorldAndArgs GMwDoorSwingTest(
	TEXT("mw.door_swing_test"),
	TEXT("In an interior (start the game with -MWStart=<interior>): walks into the nearest closed swing door, opens it, walks through and closes it; quit exits afterwards (code 1 on a failure)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		const bool bQuit = Args.Contains(TEXT("quit"));
		enum class EStage : uint8 { Wait, Blocked, Opening, Through, Closing };
		struct FState
		{
			EStage Stage = EStage::Wait;
			TWeakObjectPtr<UMwDoorComponent> Door;
			FVector Centre = FVector::ZeroVector;
			FVector Normal = FVector::ZeroVector;
			double Started = 0.0;
			double OpenSeconds = 0.0;
		};
		TSharedRef<FState> State = MakeShared<FState>();
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([bQuit, State](float)
		{
			auto Finish = [bQuit](const FString& Failure)
			{
				if (Failure.IsEmpty())
				{
					UE_LOG(LogMw, Display, TEXT("door_swing_test passed"));
				}
				else
				{
					UE_LOG(LogMw, Error, TEXT("door_swing_test FAILED: %s"), *Failure);
				}
				if (bQuit)
				{
					FPlatformMisc::RequestExitWithStatus(!Failure.IsEmpty(), Failure.IsEmpty() ? 0 : 1);
				}
				return false;
			};
			UWorld* World = GameWorld();
			AMwGameMode* Mode = World ? Cast<AMwGameMode>(World->GetAuthGameMode()) : nullptr;
			if (!Mode || !Mode->HasScene() || !Mode->IsSceneReady())
			{
				return true;
			}
			FState& S = *State;
			const double Now = FPlatformTime::Seconds();
			AMwWalkPawn* Pawn = World->GetFirstPlayerController() ? Cast<AMwWalkPawn>(World->GetFirstPlayerController()->GetPawn()) : nullptr;
			if (S.Stage == EStage::Wait)
			{
				if (!Pawn)
				{
					Mode->SetFlying(false);
					return true;
				}
				// Every colliding body must be there: a door without its body would let the pawn through.
				UMwDoorComponent* Nearest = nullptr;
				for (TActorIterator<AMwCell> It(World); It; ++It)
				{
					if (!It->IsSolid())
					{
						return true;
					}
					TArray<UMwDoorComponent*> Doors;
					It->GetComponents(Doors);
					for (UMwDoorComponent* Door : Doors)
					{
						if (Door->bSwing && Door->Box && (!Nearest || FVector::DistSquared(Door->Box->Bounds.Origin, Pawn->GetActorLocation()) <
							FVector::DistSquared(Nearest->Box->Bounds.Origin, Pawn->GetActorLocation())))
						{
							Nearest = Door;
						}
					}
				}
				if (!Nearest)
				{
					return Finish(TEXT("no swing door in this cell"));
				}
				// The thin horizontal side of the door is its normal; the pawn starts 120 cm in front of it, on the floor.
				const FVector Extent = Nearest->Box->GetScaledBoxExtent();
				const FVector Local = Extent.X < Extent.Y ? FVector::ForwardVector : FVector::RightVector;
				S.Door = Nearest;
				S.Centre = Nearest->Box->Bounds.Origin;
				S.Normal = Nearest->Box->GetComponentQuat().RotateVector(Local).GetSafeNormal2D();
				FVector Start = S.Centre + S.Normal * 120.0;
				Start.Z = Pawn->GetActorLocation().Z;
				Pawn->SetActorLocation(Start, false, nullptr, ETeleportType::TeleportPhysics);
				UE_LOG(LogMw, Display, TEXT("door_swing_test door at %s normal %s extent %s hinge %s"), *S.Centre.ToString(), *S.Normal.ToString(), *Extent.ToString(), *Nearest->GetComponentLocation().ToString());
				S.Stage = EStage::Blocked;
				S.Started = Now;
				return true;
			}
			UMwDoorComponent* Door = S.Door.Get();
			if (!Door || !Pawn)
			{
				return Finish(TEXT("the door or the walking pawn is gone"));
			}
			// How far the pawn is past the plane of the door, cm (negative in front of it).
			const double Past = -FVector::DotProduct(Pawn->GetActorLocation() - S.Centre, S.Normal);
			auto WalkOn = [&]()
			{
				Pawn->GetController()->SetControlRotation((-S.Normal).Rotation());
				Pawn->AddMovementInput(-S.Normal, 1.0f);
			};
			switch (S.Stage)
			{
			case EStage::Blocked:
				WalkOn();
				if (Past > 0.0)
				{
					return Finish(FString::Printf(TEXT("the closed door let the pawn through (%.0f cm past it)"), Past));
				}
				if (Now - S.Started > 3.0)
				{
					UE_LOG(LogMw, Display, TEXT("door_swing_test closed door held the pawn for 3 s at %.0f cm"), Past);
					// Back off out of the swing first: a door that would move into the player turns back.
					// (this door is 192 cm wide: its edge sweeps that far from the wall).
					FVector Back = S.Centre + S.Normal * 260.0;
					Back.Z = Pawn->GetActorLocation().Z;
					Pawn->SetActorLocation(Back, false, nullptr, ETeleportType::TeleportPhysics);
					if (MwTraceDoor(World, Pawn->GetPawnViewLocation(), -S.Normal, Pawn) != Door || !MwUseDoor(World, Door))
					{
						return Finish(TEXT("the pawn does not look at the door, or it cannot be used"));
					}
					S.Stage = EStage::Opening;
					S.Started = Now;
				}
				return true;
			case EStage::Opening:
				if (Door->Swing.State == EMwDoorState::Open)
				{
					S.OpenSeconds = Now - S.Started;
					UE_LOG(LogMw, Display, TEXT("door_swing_test open in %.2f s"), S.OpenSeconds);
					S.Stage = EStage::Through;
					S.Started = Now;
				}
				else if (Now - S.Started > 5.0)
				{
					return Finish(FString::Printf(TEXT("the door did not open in 5 s (angle %.0f, state %d, ticking %d, pawn %.0f cm past, pawn at %s)"), Door->Swing.AngleDeg,
						int32(Door->Swing.State), Door->IsComponentTickEnabled() ? 1 : 0, Past, *Pawn->GetActorLocation().ToString()));
				}
				return true;
			case EStage::Through:
				WalkOn();
				if (Past > 120.0)
				{
					UE_LOG(LogMw, Display, TEXT("door_swing_test through in %.2f s"), Now - S.Started);
					Door->UseSwing();
					S.Stage = EStage::Closing;
					S.Started = Now;
				}
				else if (Now - S.Started > 10.0)
				{
					return Finish(FString::Printf(TEXT("the pawn did not get through the open door (%.0f cm past it)"), Past));
				}
				return true;
			case EStage::Closing:
				if (Door->Swing.State == EMwDoorState::Closed)
				{
					if (!Door->GetComponentQuat().Equals(Door->ClosedRotation, 1e-4))
					{
						return Finish(TEXT("the closed door is not at its placed rotation"));
					}
					UE_LOG(LogMw, Display, TEXT("door_swing_test closed in %.2f s"), Now - S.Started);
					return Finish(S.OpenSeconds > 1.5 ? FString::Printf(TEXT("opening took %.2f s, over 1.5 s"), S.OpenSeconds) : FString());
				}
				if (Now - S.Started > 5.0)
				{
					return Finish(TEXT("the door did not close in 5 s"));
				}
				return true;
			default:
				return true;
			}
		}));
	}));

namespace
{
	// The people of the loaded cells, whoever they are: the components of the cells, since a person is drawn by its
	// own cell and goes with it (runtime step 14).
	void DevNpcComponents(UWorld* World, TArray<UMwNpcComponent*>& Out)
	{
		for (TActorIterator<AMwCell> It(World); It; ++It)
		{
			TInlineComponentArray<UMwNpcComponent*> People(*It);
			Out.Append(People);
		}
	}

	// What mw.npcs logs: one line per person of the loaded cells, built or failed, and a line for the whole world.
	void DevLogNpcs(UWorld* World)
	{
		UMwWorldSubsystem* Loader = World->GetSubsystem<UMwWorldSubsystem>();
		if (!Loader)
		{
			UE_LOG(LogMw, Warning, TEXT("mw.npcs: no cell loader"));
			return;
		}
		TArray<UMwNpcComponent*> People;
		DevNpcComponents(World, People);
		TSet<FString> Cells;
		for (const UMwNpcComponent* Npc : People)
		{
			const AMwCell* Cell = Npc->GetOwner() ? Cast<AMwCell>(Npc->GetOwner()) : nullptr;
			const FString CellKey = Cell ? Cell->CellKey() : FString(TEXT("none"));
			Cells.Add(CellKey);
			UE_LOG(LogMw, Display, TEXT("npc cell=%s id=%s base=%s race=%s sex=%s skeleton=%s parts=%d worn=%s built=1"),
				*CellKey, *Npc->Id, *Npc->BaseId, *Npc->Race, Npc->bFemale ? TEXT("female") : TEXT("male"),
				*Npc->Skeleton, Npc->Parts, Npc->Worn.IsEmpty() ? TEXT("none") : *Npc->Worn);
			UE_LOG(LogMw, Display, TEXT("npc parts cell=%s id=%s base=%s parts=%s"), *CellKey, *Npc->Id, *Npc->BaseId,
				Npc->PartList.IsEmpty() ? TEXT("none") : *Npc->PartList);
		}
		for (const UMwWorldSubsystem::FNpcFailure& Failure : Loader->NpcFailures())
		{
			if (Failure.bCreature)
			{
				continue;	// mw.creatures names the creatures that have no model
			}
			Cells.Add(Failure.CellKey);
			UE_LOG(LogMw, Display, TEXT("npc cell=%s id=%s base=%s built=0 reason=%s"), *Failure.CellKey,
				*Failure.Id, *Failure.BaseId, *Failure.Reason);
		}
		const FMwLoadStats& Stats = Loader->GetStats();
		UE_LOG(LogMw, Display, TEXT("npcs cells=%d shown=%d failed=%d npcs=%d npc_build_ms=%.1f models=%d nifs=%d skipped_actor=%d"),
			Cells.Num(), People.Num(), Loader->NpcFailures().Num(), Stats.Npcs, Stats.NpcBuildMs,
			Loader->NpcModelCount(), Loader->NpcNifCount(), Stats.Skipped.FindRef(TEXT("actor")));
	}

	// The creatures of the loaded cells, like the people above: each is drawn by its own cell and goes with it
	// (runtime step 15).
	void DevCreatureComponents(UWorld* World, TArray<UMwCreatureComponent*>& Out)
	{
		for (TActorIterator<AMwCell> It(World); It; ++It)
		{
			TInlineComponentArray<UMwCreatureComponent*> Creatures(*It);
			Out.Append(Creatures);
		}
	}

	// What mw.creatures logs: one line per creature of the loaded cells, built or failed, and a line for the world.
	void DevLogCreatures(UWorld* World)
	{
		UMwWorldSubsystem* Loader = World->GetSubsystem<UMwWorldSubsystem>();
		if (!Loader)
		{
			UE_LOG(LogMw, Warning, TEXT("mw.creatures: no cell loader"));
			return;
		}
		TArray<UMwCreatureComponent*> Creatures;
		DevCreatureComponents(World, Creatures);
		TSet<FString> Cells;
		int32 WithBox = 0;
		for (const UMwCreatureComponent* Creature : Creatures)
		{
			const AMwCell* Cell = Creature->GetOwner() ? Cast<AMwCell>(Creature->GetOwner()) : nullptr;
			const FString CellKey = Cell ? Cell->CellKey() : FString(TEXT("none"));
			Cells.Add(CellKey);
			const UBoxComponent* Box = Creature->Collider.Get();
			if (Box)
			{
				++WithBox;
			}
			UE_LOG(LogMw, Display,
				TEXT("creature cell=%s id=%s base=%s list=%s model=%s as_npc=%d built=1 box=%s half=%.0f,%.0f,%.0f"),
				*CellKey, *Creature->Id, *Creature->BaseId, *Creature->ListId, *Creature->Model,
				Creature->bBuiltAsNpc ? 1 : 0, Box ? TEXT("1") : TEXT("0"),
				Box ? Box->GetScaledBoxExtent().X : 0.0, Box ? Box->GetScaledBoxExtent().Y : 0.0,
				Box ? Box->GetScaledBoxExtent().Z : 0.0);
		}
		for (const UMwWorldSubsystem::FNpcFailure& Failure : Loader->NpcFailures())
		{
			if (!Failure.bCreature)
			{
				continue;
			}
			Cells.Add(Failure.CellKey);
			UE_LOG(LogMw, Display, TEXT("creature cell=%s id=%s base=%s built=0 reason=%s"), *Failure.CellKey,
				*Failure.Id, *Failure.BaseId, *Failure.Reason);
		}
		const FMwLoadStats& Stats = Loader->GetStats();
		UE_LOG(LogMw, Display,
			TEXT("creatures cells=%d shown=%d failed=%d creatures=%d leveled_none=%d boxes=%d npc_build_ms=%.1f models=%d nifs=%d"),
			Cells.Num(), Creatures.Num(), Stats.CreaturesFailed, Stats.Creatures, Stats.LeveledNone, WithBox,
			Stats.NpcBuildMs, Loader->NpcModelCount(), Loader->NpcNifCount());
	}

	// How far from the person the frame looks for the others of its company: a frame of a crowd, not of one.
	inline constexpr double NpcShotGroupCm = 600.0;

	// The names an actor of the cells keeps: a person and a creature share only the mesh component, so the frame of
	// mw.npc_shot asks them this way (runtime step 15).
	struct FDevActorNames
	{
		FString Id;		// the reference in the cell
		FString BaseId;	// the record it names: NPC_ or CREA
		FString Kind = TEXT("none");
		// What a person wears and what it is drawn with (runtime step 19); empty for a creature.
		FString Worn;
		FString PartList;
	};

	FDevActorNames DevActorNames(const USkeletalMeshComponent* Actor)
	{
		if (const UMwCreatureComponent* Creature = Cast<UMwCreatureComponent>(Actor))
		{
			return {Creature->Id, Creature->BaseId, TEXT("creature")};
		}
		if (const UMwNpcComponent* Npc = Cast<UMwNpcComponent>(Actor))
		{
			return {Npc->Id, Npc->BaseId, TEXT("npc"), Npc->Worn, Npc->PartList};
		}
		return {};
	}

	// The camera of mw.npc_shot: Dist back along the flat way Forward, Up above the ground the people stand on,
	// looking at the centre of the box they fill (the view of the step 13 probe, at the distance asked for).
	FTransform DevNpcShotView(const FBox& Bounds, const FVector& Forward, double Dist, double Up)
	{
		FVector Flat = FVector(Forward.X, Forward.Y, 0.0).GetSafeNormal();
		if (Flat.IsNearlyZero())
		{
			Flat = FVector::ForwardVector;
		}
		const FVector Centre = Bounds.GetCenter();
		// Back far enough for the whole box to stand in front of the lens: the people of a group lie along a street,
		// and a distance smaller than the box would put the camera inside it, with a person around the lens.
		const double Back = FMath::Max(Dist, Bounds.GetExtent().Size() * 1.6);
		const FVector From = FVector(Centre.X, Centre.Y, Bounds.Min.Z + Up) - Flat * Back;
		return FTransform((Centre - From).Rotation(), From);
	}
}

static FAutoConsoleCommandWithWorldAndArgs GMwNpcs(
	TEXT("mw.npcs"),
	TEXT("Logs the people of the loaded cells: id, race, sex, skeleton, parts, and built or failed (why). "
		"Waits for the cells to be built; 'quit' exits afterwards"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const bool bQuit = Args.Contains(TEXT("quit"));
		TWeakObjectPtr<UWorld> WeakWorld = World;
		int32 WaitFrames = 3600;
		// -ExecCmds runs before the world is up: wait for the scene and for the loader to be idle, so the people
		// standing in the loaded cells are the ones the command names.
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([=](float) mutable
		{
			UWorld* W = WeakWorld.Get();
			if (!W)
			{
				return false;
			}
			const AMwGameMode* Mode = Cast<AMwGameMode>(W->GetAuthGameMode());
			UMwWorldSubsystem* Loader = W->GetSubsystem<UMwWorldSubsystem>();
			if (!Mode || !Mode->IsSceneReady() || !Loader || !Loader->IsIdle())
			{
				if (--WaitFrames > 0)
				{
					return true;
				}
				UE_LOG(LogMw, Warning, TEXT("mw.npcs: the cells of the scene are not built"));
				if (bQuit)
				{
					FPlatformMisc::RequestExitWithStatus(true, 1);
				}
				return false;
			}
			DevLogNpcs(W);
			if (bQuit)
			{
				FPlatformMisc::RequestExit(false, TEXT("mw.npcs"));
			}
			return false;
		}));
	}));

static FAutoConsoleCommandWithWorldAndArgs GMwCreatures(
	TEXT("mw.creatures"),
	TEXT("Logs the creatures of the loaded cells: id, the record behind it, the leveled list that drew it, its model "
		"and its collider, and built or failed (why). Waits for the cells to be built; 'quit' exits afterwards"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const bool bQuit = Args.Contains(TEXT("quit"));
		TWeakObjectPtr<UWorld> WeakWorld = World;
		int32 WaitFrames = 3600;
		// -ExecCmds runs before the world is up: wait for the scene and for the loader to be idle, so the creatures
		// standing in the loaded cells are the ones the command names.
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([=](float) mutable
		{
			UWorld* W = WeakWorld.Get();
			if (!W)
			{
				return false;
			}
			const AMwGameMode* Mode = Cast<AMwGameMode>(W->GetAuthGameMode());
			UMwWorldSubsystem* Loader = W->GetSubsystem<UMwWorldSubsystem>();
			if (!Mode || !Mode->IsSceneReady() || !Loader || !Loader->IsIdle())
			{
				if (--WaitFrames > 0)
				{
					return true;
				}
				UE_LOG(LogMw, Warning, TEXT("mw.creatures: the cells of the scene are not built"));
				if (bQuit)
				{
					FPlatformMisc::RequestExitWithStatus(true, 1);
				}
				return false;
			}
			DevLogCreatures(W);
			if (bQuit)
			{
				FPlatformMisc::RequestExit(false, TEXT("mw.creatures"));
			}
			return false;
		}));
	}));

namespace
{
	// What mw.bump walks into: one actor of the loaded cells and the box it collides with.
	struct FBumpTarget
	{
		TWeakObjectPtr<USkeletalMeshComponent> Actor;
		TWeakObjectPtr<UBoxComponent> Box;
		FString Name;
	};

	// The nearest actor of the loaded cells to From: a person or a creature, with its box (runtime step 15).
	FBumpTarget DevNearestActor(UWorld* World, const FVector& From, const FString& WantId)
	{
		FBumpTarget Best;
		double BestDistance = TNumericLimits<double>::Max();
		for (TActorIterator<AMwCell> It(World); It; ++It)
		{
			TArray<USkeletalMeshComponent*> Actors;
			It->GetComponents(Actors);
			for (USkeletalMeshComponent* Actor : Actors)
			{
				const FString Id = Actor->IsA<UMwCreatureComponent>()
					? static_cast<UMwCreatureComponent*>(Actor)->Id
					: static_cast<UMwNpcComponent*>(Actor)->Id;
				const FString Base = Actor->IsA<UMwCreatureComponent>()
					? static_cast<UMwCreatureComponent*>(Actor)->BaseId
					: static_cast<UMwNpcComponent*>(Actor)->BaseId;
				if (!WantId.IsEmpty() && !Id.Equals(WantId, ESearchCase::IgnoreCase) && !Base.Equals(WantId, ESearchCase::IgnoreCase))
				{
					continue;
				}
				const double Distance = FVector::Dist2D(Actor->GetComponentLocation(), From);
				if (Distance >= BestDistance)
				{
					continue;
				}
				BestDistance = Distance;
				Best.Actor = Actor;
				Best.Box = Actor->IsA<UMwCreatureComponent>()
					? static_cast<UMwCreatureComponent*>(Actor)->Collider.Get()
					: static_cast<UMwNpcComponent*>(Actor)->Collider.Get();
				Best.Name = FString::Printf(TEXT("cell=%s id=%s base=%s"), *It->CellKey(), *Id, *Base);
			}
		}
		return Best;
	}

	// How far a point is from a box, cm (0.0 inside it), measured in the frame of the box: what the pawn has walked
	// through when the distance is smaller than its capsule radius.
	double DevBoxDistance(const UBoxComponent* Box, const FVector& At)
	{
		const FVector Local = Box->GetComponentQuat().UnrotateVector(At - Box->GetComponentLocation());
		const FVector Half = Box->GetScaledBoxExtent();
		const FVector Outside(FMath::Max(FMath::Abs(Local.X) - Half.X, 0.0),
			FMath::Max(FMath::Abs(Local.Y) - Half.Y, 0.0),
			FMath::Max(FMath::Abs(Local.Z) - Half.Z, 0.0));
		return Outside.Size();
	}
}

static FAutoConsoleCommandWithWorldAndArgs GMwBump(
	TEXT("mw.bump"),
	TEXT("From the start, walks the pawn into the nearest actor of the loaded cells and logs whether the actor's box "
		"stopped it: [actor=<reference id or record id>] [seconds=<n, default 20>] [quit]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const bool bQuit = Args.Contains(TEXT("quit"));
		FString WantId;
		double Seconds = 20.0;
		for (const FString& Arg : Args)
		{
			if (Arg.StartsWith(TEXT("actor=")))
			{
				WantId = Arg.Mid(6);
			}
			else if (Arg.StartsWith(TEXT("seconds=")))
			{
				Seconds = FCString::Atod(*Arg.Mid(8));
			}
		}
		struct FBumpState
		{
			int32 Stage = 0;		// 0 waiting for the world, 1 walking, 2 done
			int32 WaitFrames = 3600;
			FBumpTarget Target;
			FVector From = FVector::ZeroVector;
			double Started = 0.0;
			double Limit = 20.0;
			FVector ProgressAt = FVector::ZeroVector;
			double ProgressTime = 0.0;
		};
		TSharedPtr<FBumpState> State = MakeShared<FBumpState>();
		State->Limit = Seconds;
		TWeakObjectPtr<UWorld> WeakWorld = World;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([=](float) mutable -> bool
		{
			UWorld* W = WeakWorld.Get();
			if (!W)
			{
				return false;
			}
			auto Finish = [&](const TCHAR* Verdict, double ToActor, double ToBox, double Radius)
			{
				const AMwWalkPawn* Pawn = W->GetFirstPlayerController() ? Cast<AMwWalkPawn>(W->GetFirstPlayerController()->GetPawn()) : nullptr;
				UE_LOG(LogMw, Display,
					TEXT("bump done %s pawn=%s actor=%.0f cm box=%.0f cm capsule=%.0f cm verdict=%s"),
					*State->Target.Name, Pawn ? *Pawn->GetActorLocation().ToString() : TEXT("gone"), ToActor, ToBox, Radius, Verdict);
				if (bQuit)
				{
					FPlatformMisc::RequestExit(false, TEXT("mw.bump"));
				}
				return false;
			};
			const AMwGameMode* Mode = Cast<AMwGameMode>(W->GetAuthGameMode());
			UMwWorldSubsystem* Loader = W->GetSubsystem<UMwWorldSubsystem>();
			AMwWalkPawn* Pawn = W->GetFirstPlayerController() ? Cast<AMwWalkPawn>(W->GetFirstPlayerController()->GetPawn()) : nullptr;
			if (State->Stage == 0)
			{
				// The cells and their actors have to be there, and the pawn on the ground: the same wait mw.npcs does.
				if (!Mode || !Mode->IsSceneReady() || !Loader || !Loader->IsIdle() || !Pawn)
				{
					if (--State->WaitFrames > 0)
					{
						return true;
					}
					UE_LOG(LogMw, Warning, TEXT("mw.bump: the cells of the scene are not built"));
					if (bQuit)
					{
						FPlatformMisc::RequestExitWithStatus(true, 1);
					}
					return false;
				}
				State->Target = DevNearestActor(W, Pawn->GetActorLocation(), WantId);
				if (!State->Target.Actor.IsValid())
				{
					UE_LOG(LogMw, Warning, TEXT("mw.bump: no actor of the loaded cells%s"), WantId.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(" named %s"), *WantId));
					if (bQuit)
					{
						FPlatformMisc::RequestExitWithStatus(true, 1);
					}
					return false;
				}
				const UBoxComponent* Box = State->Target.Box.Get();
				const FString Half = Box ? Box->GetScaledBoxExtent().ToString() : FString(TEXT("none"));
				UE_LOG(LogMw, Display, TEXT("bump %s actor_at=%s pawn=%s distance=%.0f cm box=%s half=%s"), *State->Target.Name,
					*State->Target.Actor->GetComponentLocation().ToString(), *Pawn->GetActorLocation().ToString(),
					FVector::Dist2D(State->Target.Actor->GetComponentLocation(), Pawn->GetActorLocation()),
					Box ? TEXT("1") : TEXT("none"), *Half);
				State->From = Pawn->GetActorLocation();
				State->ProgressAt = State->From;
				State->ProgressTime = State->Started = FPlatformTime::Seconds();
				State->Stage = 1;
				return true;
			}
			USkeletalMeshComponent* Actor = State->Target.Actor.Get();
			if (!Actor || !Pawn)
			{
				return Finish(TEXT("the actor or the pawn is gone"), -1.0, -1.0, 0.0);
			}
			const FVector At = Pawn->GetActorLocation();
			const FVector ToActor = Actor->GetComponentLocation() - At;
			const double Radius = Pawn->GetCapsuleComponent()->GetScaledCapsuleRadius();
			const UBoxComponent* Box = State->Target.Box.Get();
			const double ToBox = Box ? DevBoxDistance(Box, At) : -1.0;
			const double Now = FPlatformTime::Seconds();
			// Stuck: no ground under the way, or the box. The walk of step 10 calls this progress; here the same
			// measure says when the pawn has stopped moving into the actor.
			if (FVector::Dist(At, State->ProgressAt) > 10.0)
			{
				State->ProgressAt = At;
				State->ProgressTime = Now;
			}
			if (Box && ToBox < 0.5 * Radius)
			{
				return Finish(TEXT("the pawn is inside the box: it walked through the actor"), FVector::Dist2D(ToActor, FVector::ZeroVector), ToBox, Radius);
			}
			if (Now - State->ProgressTime > 1.5)
			{
				if (Box && ToBox < 2.5 * Radius)
				{
					return Finish(TEXT("stopped at the box"), FVector::Dist2D(ToActor, FVector::ZeroVector), ToBox, Radius);
				}
				return Finish(TEXT("stopped before reaching the actor's box"), FVector::Dist2D(ToActor, FVector::ZeroVector), ToBox, Radius);
			}
			if (Now - State->Started > State->Limit)
			{
				return Finish(TEXT("out of time"), FVector::Dist2D(ToActor, FVector::ZeroVector), ToBox, Radius);
			}
			const FVector Ahead = FVector(ToActor.X, ToActor.Y, 0.0).GetSafeNormal2D();
			if (AController* Controller = Pawn->GetController())
			{
				Controller->SetControlRotation(FRotator(0.0, Ahead.Rotation().Yaw, 0.0));
			}
			Pawn->AddMovementInput(Ahead, 1.0f);
			return true;
		}));
	}));

static FAutoConsoleCommandWithWorldAndArgs GMwNpcShot(
	TEXT("mw.npc_shot"),
	TEXT("Frames the actors of the loaded cells, people and creatures: file=<file.png, under <cache>/reports when "
		"relative> [npc=<NPC_ id>] [creature=<CREA id>] [dist=<cm, default 700>] [up=<cm, default 150>] "
		"[settle=<frames, default 240>] [at=<x;y;z> yaw=<deg> pitch=<deg>] [hide_file=<file.png>] [quit]; an id with a "
		"space writes it as '_'; the camera is "
		"put before the actor of either kind nearest to the pawn (or before npc= or creature=), or at the point asked "
		"for; hide_file= takes a second frame of the same camera with the actors hidden"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		FString File, HideFile, NpcId, CreatureId;
		double Dist = 700.0, Up = 150.0, Yaw = 0.0, Pitch = 0.0;
		int32 Settle = 240;
		// at=<x,y,z>: the camera where it is asked for instead of before the people (a frame to compare with).
		FString At;
		for (const FString& Arg : Args)
		{
			// hide_file= first: FParse::Value finds "file=" inside it and would take the second name for the first.
			if (Arg.StartsWith(TEXT("hide_file=")))
			{
				HideFile = Arg.Mid(FCString::Strlen(TEXT("hide_file=")));
				continue;
			}
			FParse::Value(*Arg, TEXT("file="), File);
			FParse::Value(*Arg, TEXT("npc="), NpcId);
			FParse::Value(*Arg, TEXT("creature="), CreatureId);
			FParse::Value(*Arg, TEXT("dist="), Dist);
			FParse::Value(*Arg, TEXT("up="), Up);
			FParse::Value(*Arg, TEXT("settle="), Settle);
			FParse::Value(*Arg, TEXT("at="), At);
			FParse::Value(*Arg, TEXT("yaw="), Yaw);
			FParse::Value(*Arg, TEXT("pitch="), Pitch);
		}
		FVector AtPoint = FVector::ZeroVector;
		bool bAt = false;
		if (!At.IsEmpty())
		{
			// ';' rather than ',': the comma separates the commands of -ExecCmds, so a point of three numbers would
			// otherwise be cut in three. Both are accepted, so the command also reads well typed at the console.
			At.ReplaceInline(TEXT(";"), TEXT(","));
			TArray<FString> Parts;
			At.ParseIntoArray(Parts, TEXT(","), true);
			if (Parts.Num() == 3)
			{
				AtPoint = FVector(FCString::Atod(*Parts[0]), FCString::Atod(*Parts[1]), FCString::Atod(*Parts[2]));
				bAt = true;
			}
		}
		const bool bQuit = Args.Contains(TEXT("quit"));
		if (File.IsEmpty())
		{
			UE_LOG(LogMw, Warning, TEXT("mw.npc_shot: file=<file.png> [npc=<id>] [creature=<id>] [dist=] [up=] [settle=] [at=<x;y;z> yaw= pitch=] [quit]"));
			return;
		}
		if (!FPaths::IsRelative(File))
		{
			File = FPaths::ConvertRelativePathToFull(File);
		}
		else
		{
			File = FPaths::ConvertRelativePathToFull(FMwCachePaths::FromCommandLine(FCommandLine::Get()).Root / TEXT("reports") / File);
		}
		// hide_file=: a second frame of the same camera with the people of the frame hidden. Two runs of the same
		// camera are not pixel-identical (Lumen, exposure and streaming differ from run to run), so the people are
		// proved by the difference of two frames taken one after the other in the same run.
		TArray<FString> Files{File};
		if (!HideFile.IsEmpty())
		{
			if (!FPaths::IsRelative(HideFile))
			{
				Files.Add(FPaths::ConvertRelativePathToFull(HideFile));
			}
			else
			{
				Files.Add(FPaths::ConvertRelativePathToFull(FMwCachePaths::FromCommandLine(FCommandLine::Get()).Root / TEXT("reports") / HideFile));
			}
		}
		// An id with a space cannot be typed in -ExecCmds (the space splits the command in two), so it is written
		// with '_', the way mw.talk above takes it; the '_' goes back to a space before the lookup.
		NpcId = NpcId.Replace(TEXT("_"), TEXT(" ")).ToLower();
		CreatureId = CreatureId.Replace(TEXT("_"), TEXT(" ")).ToLower();
		TWeakObjectPtr<UWorld> WeakWorld = World;
		TWeakObjectPtr<ACameraActor> Camera;
		// The actors the frame is put around: kept so the run can say whether they were really drawn.
		TArray<TWeakObjectPtr<USkeletalMeshComponent>> Group;
		// 0: wait for the cells and their people, 1: place the camera and settle, 2: the frame is asked for.
		int32 Stage = 0, Frames = 0, Shot = 0;
		// The frames the command is willing to wait for the world to be built: a run that never gets there must end.
		int32 WaitFrames = 3600;
		bool bPending = false;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([=](float) mutable
		{
			UWorld* W = WeakWorld.Get();
			if (!W)
			{
				return false;
			}
			const AMwGameMode* Mode = Cast<AMwGameMode>(W->GetAuthGameMode());
			UMwWorldSubsystem* Loader = W->GetSubsystem<UMwWorldSubsystem>();
			if (!Mode || !Mode->IsSceneReady() || !Loader || !Loader->IsIdle())
			{
				if (--WaitFrames > 0)
				{
					return true;
				}
				UE_LOG(LogMw, Warning, TEXT("mw.npc_shot: the cells of the scene are not built"));
				if (bQuit)
				{
					FPlatformMisc::RequestExitWithStatus(true, 1);
				}
				return false;
			}
			if (Stage == 0)
			{
				// The actors to frame: npc= and creature= name one of them, and without either it is the one of either
				// kind nearest to the pawn. Around that one, everyone within NpcShotGroupCm: a crowd, not one actor.
				TArray<UMwNpcComponent*> People;
				DevNpcComponents(W, People);
				TArray<UMwCreatureComponent*> Creatures;
				DevCreatureComponents(W, Creatures);
				TArray<USkeletalMeshComponent*> Actors;
				for (UMwNpcComponent* Person : People)
				{
					Actors.Add(Person);
				}
				for (UMwCreatureComponent* Creature : Creatures)
				{
					Actors.Add(Creature);
				}
				// Where the player is: the frame is put between the player and the people.
				FVector From = FVector::ZeroVector;
				if (const APlayerController* PC = W->GetFirstPlayerController())
				{
					if (const APawn* Pawn = PC->GetPawn())
					{
						From = Pawn->GetActorLocation();
					}
					else if (PC->PlayerCameraManager)
					{
						From = PC->PlayerCameraManager->GetCameraLocation();
					}
				}
				USkeletalMeshComponent* Near = nullptr;
				double Best = TNumericLimits<double>::Max();
				// creature= looks for a CREA id, npc= for a NPC_ id; either also matches the id of the reference, so a
				// frame can name the one creature of a leveled list that mw.creatures printed.
				const FString WantedId = !CreatureId.IsEmpty() ? CreatureId : NpcId;
				for (USkeletalMeshComponent* Actor : Actors)
				{
					if (!WantedId.IsEmpty())
					{
						const FDevActorNames Names = DevActorNames(Actor);
						if (!Near && (Names.BaseId.Equals(WantedId, ESearchCase::IgnoreCase)
							|| Names.Id.Equals(WantedId, ESearchCase::IgnoreCase)))
						{
							Near = Actor;
						}
						continue;
					}
					// at= names the camera, so the actors are named by their distance to it, not to the pawn.
					const double Distance = FVector::DistSquared(Actor->Bounds.Origin, bAt ? AtPoint : From);
					if (Distance < Best)
					{
						Best = Distance;
						Near = Actor;
					}
				}
				if (!Near && !bAt)
				{
					const FString Wanted = WantedId.IsEmpty() ? FString() : FString::Printf(TEXT(" with id %s"), *WantedId);
					UE_LOG(LogMw, Warning, TEXT("mw.npc_shot: no actor of the loaded cells%s"), *Wanted);
					if (bQuit)
					{
						FPlatformMisc::RequestExitWithStatus(true, 1);
					}
					return false;
				}
				FBox Bounds = Near ? Near->Bounds.GetBox() : FBox(AtPoint - FVector(50.0), AtPoint + FVector(50.0));
				Group.Reset();
				if (Near)
				{
					Group.Add(Near);
				}
				int32 Grouped = Near ? 1 : 0;
				for (USkeletalMeshComponent* Actor : Actors)
				{
					if (Actor != Near && FVector::DistSquared(Actor->Bounds.Origin, Bounds.GetCenter()) <= FMath::Square(NpcShotGroupCm))
					{
						Bounds += Actor->Bounds.GetBox();
						Group.Add(Actor);
						++Grouped;
					}
				}
				// The camera between the pawn and the people, looking back at them; at= names it instead, so the very
				// same frame can be taken with the people and without them.
				const FVector Away = FVector(Bounds.GetCenter().X - From.X, Bounds.GetCenter().Y - From.Y, 0.0);
				const FTransform View = bAt ? FTransform(FRotator(Pitch, Yaw, 0.0), AtPoint)
					: DevNpcShotView(Bounds, -Away, Dist, Up);
				ACameraActor* Cam = W->SpawnActor<ACameraActor>();
				if (!Cam)
				{
					UE_LOG(LogMw, Warning, TEXT("mw.npc_shot: no camera to frame the people with"));
					if (bQuit)
					{
						FPlatformMisc::RequestExitWithStatus(true, 1);
					}
					return false;
				}
				Cam->SetActorTransform(View);
				Cam->GetCameraComponent()->PostProcessSettings.bOverride_MotionBlurAmount = true;
				Cam->GetCameraComponent()->SetConstraintAspectRatio(false);
				Cam->GetCameraComponent()->SetFieldOfView(90.f);
				W->GetFirstPlayerController()->SetViewTarget(Cam);
				// The pawn out of the way: it would else stand in the frame it is not meant to be in.
				if (APawn* Pawn = W->GetFirstPlayerController()->GetPawn())
				{
					Pawn->SetActorLocation(View.GetLocation(), false, nullptr, ETeleportType::TeleportPhysics);
				}
				Camera = Cam;
				Stage = 1;
				Frames = FMath::Max(Settle, 1);
				const FDevActorNames NearNames = DevActorNames(Near);
				UE_LOG(LogMw, Display, TEXT("mw.npc_shot actor=%s kind=%s group=%d bounds=%s at=%s yaw=%.1f pitch=%.1f file=%s"),
					Near ? *NearNames.Id : TEXT("none"), Near ? *NearNames.Kind : TEXT("none"), Grouped, *Bounds.ToString(), *View.GetLocation().ToString(),
					View.Rotator().Yaw, View.Rotator().Pitch, *File);
				if (Near && NearNames.Kind == TEXT("npc"))
				{
					// What the frame is meant to show: the clothes of the person and the parts they draw
					// (runtime step 19); the owner judges the picture, the log says what stands in it.
					UE_LOG(LogMw, Display, TEXT("mw.npc_shot actor=%s worn=%s parts=%s"), *NearNames.Id,
						NearNames.Worn.IsEmpty() ? TEXT("none") : *NearNames.Worn,
						NearNames.PartList.IsEmpty() ? TEXT("none") : *NearNames.PartList);
				}
				return true;
			}
			if (!bPending)
			{
				// The ring around the new point loads first, as mw.shots waits for, and Lumen and exposure need the
				// settle after the camera cut.
				if (!Loader->IsIdle())
				{
					return true;
				}
				if (--Frames > 0)
				{
					return true;
				}
				IFileManager::Get().MakeDirectory(*FPaths::GetPath(Files[Shot]), true);
				// Whether the people of the frame are really drawn: seen by the renderer and inside the viewport, the
				// proof the step 13 probe used for its copies.
				APlayerController* PC = W->GetFirstPlayerController();
				int32 SizeX = 0, SizeY = 0;
				if (PC)
				{
					PC->GetViewportSize(SizeX, SizeY);
				}
				int32 Drawn = 0, OnScreen = 0;
				for (const TWeakObjectPtr<USkeletalMeshComponent>& Weak : Group)
				{
					const USkeletalMeshComponent* Npc = Weak.Get();
					const FDevActorNames Names = DevActorNames(Npc);
					const bool bSeen = Npc && Npc->WasRecentlyRendered(0.5f);
					FVector2D Projected = FVector2D::ZeroVector;
					const bool bOn = Npc && PC && PC->ProjectWorldLocationToScreen(Npc->Bounds.Origin, Projected)
						&& Projected.X >= 0 && Projected.Y >= 0 && Projected.X < SizeX && Projected.Y < SizeY;
					Drawn += bSeen ? 1 : 0;
					OnScreen += bOn ? 1 : 0;
					// What the component is when nothing of it is drawn: the state the renderer is asked for.
					UE_LOG(LogMw, Display, TEXT("mw.npc_shot drawn actor=%s kind=%s rendered=%d screen=%.0f,%.0f on_screen=%d "
						"registered=%d visible=%d hidden=%d render_state=%d mobility=%d mesh=%s materials=%d lod=%d bounds=%s"),
						Npc ? *Names.BaseId : TEXT("gone"), Npc ? *Names.Kind : TEXT("gone"), bSeen ? 1 : 0, Projected.X, Projected.Y, bOn ? 1 : 0,
						Npc && Npc->IsRegistered() ? 1 : 0, Npc && Npc->IsVisible() ? 1 : 0,
						Npc && Npc->bHiddenInGame ? 1 : 0, Npc && Npc->IsRenderStateCreated() ? 1 : 0,
						Npc ? int32(Npc->GetMobility()) : -1,
						Npc && Npc->GetSkeletalMeshAsset() ? *Npc->GetSkeletalMeshAsset()->GetName() : TEXT("none"),
						Npc ? Npc->GetNumMaterials() : -1, Npc ? Npc->GetPredictedLODLevel() : -1,
						Npc ? *Npc->Bounds.ToString() : TEXT("none"));
				}
				// The control: the group of instances nearest to the camera, which the frame shows for certain. Its
				// numbers say whether the lines above measure the renderer or only the state of the person.
				UPrimitiveComponent* Control = nullptr;
				double ControlDistance = TNumericLimits<double>::Max();
				const FVector Eye = Camera.IsValid() ? Camera->GetActorLocation() : FVector::ZeroVector;
				for (TActorIterator<AMwCell> It(W); It; ++It)
				{
					TInlineComponentArray<UPrimitiveComponent*> Prims(*It);
					for (UPrimitiveComponent* Prim : Prims)
					{
						if (!Prim || !Prim->IsRenderStateCreated())
						{
							continue;
						}
						const double Distance = Prim->Bounds.GetBox().ComputeSquaredDistanceToPoint(Eye);
						if (Distance < ControlDistance)
						{
							ControlDistance = Distance;
							Control = Prim;
						}
					}
				}
				if (Control)
				{
					FVector2D ControlScreen = FVector2D::ZeroVector;
					const bool bControlOn = PC && PC->ProjectWorldLocationToScreen(Control->Bounds.Origin, ControlScreen)
						&& ControlScreen.X >= 0 && ControlScreen.Y >= 0 && ControlScreen.X < SizeX && ControlScreen.Y < SizeY;
					UE_LOG(LogMw, Display, TEXT("mw.npc_shot control prim=%s instances_rendered=%d screen=%.0f,%.0f on_screen=%d "
						"last_render=%.2f world_time=%.2f viewport=%dx%d"),
						*Control->GetName(), Control->WasRecentlyRendered(0.5f) ? 1 : 0, ControlScreen.X, ControlScreen.Y,
						bControlOn ? 1 : 0, Control->GetLastRenderTime(), W->GetTimeSeconds(), SizeX, SizeY);
				}
				if (!Drawn)
				{
					// A hint, not a proof: the renderer writes the last render time of a primitive lazily, and the line
					// of the control below shows the same 0 for the instances the frame certainly shows.
					UE_LOG(LogMw, Display, TEXT("mw.npc_shot: no actor of the frame was seen by the renderer recently"));
				}
				UE_LOG(LogMw, Display, TEXT("mw.npc_shot drawn group=%d rendered=%d on_screen=%d"), Group.Num(), Drawn, OnScreen);
				FScreenshotRequest::RequestScreenshot(Files[Shot], false, false);
				UE_LOG(LogMw, Display, TEXT("mw.npc_shot shot file=%s"), *Files[Shot]);
				bPending = true;
				Frames = 30;
				return true;
			}
			if (--Frames > 0)
			{
				return true;
			}
			bPending = false;
			++Shot;
			if (Shot < Files.Num())
			{
				// The same camera again, the actors hidden: what the two frames differ by is the actors.
				for (const TWeakObjectPtr<USkeletalMeshComponent>& Weak : Group)
				{
					if (USkeletalMeshComponent* Actor = Weak.Get())
					{
						Actor->SetVisibility(false);
					}
				}
				UE_LOG(LogMw, Display, TEXT("mw.npc_shot hidden=%d file=%s"), Group.Num(), *Files[Shot]);
				Frames = 60;
				return true;
			}
			if (APlayerController* PC = W->GetFirstPlayerController())
			{
				PC->SetViewTarget(PC->GetPawn());
			}
			if (Camera.IsValid())
			{
				Camera->Destroy();
			}
			if (bQuit)
			{
				FPlatformMisc::RequestExit(false, TEXT("mw.npc_shot"));
			}
			return false;
		}));
	}));

// The text widget of the interface over the game (runtime step 21): a frame of one string drawn by SMwText with
// one of the bitmap fonts of Data Files/Fonts, so the glyph layout can be looked at and not only tested.
static FAutoConsoleCommandWithWorldAndArgs GMwUiTextShot(
	TEXT("mw.ui_text_shot"),
	TEXT("Frames a line of interface text over the game: text=\"...\" [font=<name, default century_gothic_font_regular>] "
		"[scale=<whole number, default 1>] [wrap=<px, default 0 for no wrap>] [align=<left|center|right>] "
		"[color=<r;g;b of 0..1, default white>] [file=<file.png, under <cache>/reports when relative>] "
		"[settle=<frames, default 120>] [quit]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
{
	FString Text, FontName = TEXT("century_gothic_font_regular"), File, Align, Color;
	float Wrap = 0.0f;
	int32 Scale = 1, Settle = 120;
	for (const FString& Arg : Args)
	{
		FParse::Value(*Arg, TEXT("text="), Text);
		FParse::Value(*Arg, TEXT("font="), FontName);
		FParse::Value(*Arg, TEXT("file="), File);
		FParse::Value(*Arg, TEXT("scale="), Scale);
		FParse::Value(*Arg, TEXT("wrap="), Wrap);
		FParse::Value(*Arg, TEXT("align="), Align);
		FParse::Value(*Arg, TEXT("color="), Color);
	}
	const bool bQuit = Args.Contains(TEXT("quit"));
	if (Text.IsEmpty() || File.IsEmpty())
	{
		UE_LOG(LogMw, Warning, TEXT("mw.ui_text_shot: text=\"...\" file=<file.png> [font=] [scale=] [wrap=] [align=] [color=] [quit]"));
		return;
	}
	if (!FPaths::IsRelative(File))
	{
		File = FPaths::ConvertRelativePathToFull(File);
	}
	else
	{
		File = FPaths::ConvertRelativePathToFull(FMwCachePaths::FromCommandLine(FCommandLine::Get()).Root / TEXT("reports") / File);
	}
	// color=r;g;b: ';' rather than ',', which separates the commands of -ExecCmds.
	FLinearColor Ink = FLinearColor::White;
	if (!Color.IsEmpty())
	{
		Color.ReplaceInline(TEXT(";"), TEXT(","));
		TArray<FString> Parts;
		Color.ParseIntoArray(Parts, TEXT(","), true);
		if (Parts.Num() == 3)
		{
			Ink = FLinearColor(FCString::Atof(*Parts[0]), FCString::Atof(*Parts[1]), FCString::Atof(*Parts[2]));
		}
	}
	const EMwTextAlign Alignment = Align.Equals(TEXT("center"), ESearchCase::IgnoreCase) ? EMwTextAlign::Center
		: Align.Equals(TEXT("right"), ESearchCase::IgnoreCase) ? EMwTextAlign::Right : EMwTextAlign::Left;

	TWeakObjectPtr<UWorld> WeakWorld = World;
	TWeakObjectPtr<UGameViewportClient> Viewport;
	TSharedPtr<SWidget> Root;
	TSharedPtr<SMwText> Widget;
	// 0: load the font and put the widget on the viewport, 1: settle, 2: the frame is asked for.
	int32 Stage = 0, Frames = 0, WaitFrames = 3600;
	bool bPending = false;
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([=](float) mutable
	{
		UWorld* W = WeakWorld.Get();
		if (!W)
		{
			return false;
		}
		const AMwGameMode* Mode = Cast<AMwGameMode>(W->GetAuthGameMode());
		UMwWorldSubsystem* Loader = W->GetSubsystem<UMwWorldSubsystem>();
		if (!Mode || !Mode->IsSceneReady() || !Loader || !Loader->IsIdle())
		{
			if (--WaitFrames > 0)
			{
				return true;
			}
			UE_LOG(LogMw, Warning, TEXT("mw.ui_text_shot: the cells of the scene are not built"));
			if (bQuit)
			{
				FPlatformMisc::RequestExitWithStatus(true, 1);
			}
			return false;
		}
		if (Stage == 0)
		{
			UMwGameInstance* Instance = Cast<UMwGameInstance>(W->GetGameInstance());
			if (!Instance || !Instance->DataFiles.IsValid())
			{
				UE_LOG(LogMw, Warning, TEXT("mw.ui_text_shot: no Data Files to read the font from"));
				if (bQuit)
				{
					FPlatformMisc::RequestExitWithStatus(true, 1);
				}
				return false;
			}
			FString Error;
			UMwUiAssets& Assets = UMwUiAssets::Get();
			const TSharedPtr<const FMwBitmapFont> Face = Assets.LoadFont(*Instance->DataFiles, FontName, Error);
			UTexture2D* Atlas = Face.IsValid() ? Assets.FontAtlas(*Face, Error) : nullptr;
			if (!Atlas)
			{
				UE_LOG(LogMw, Warning, TEXT("mw.ui_text_shot: %s"), *Error);
				if (bQuit)
				{
					FPlatformMisc::RequestExitWithStatus(true, 1);
				}
				return false;
			}
			UGameViewportClient* VC = W->GetGameViewport();
			if (!VC)
			{
				UE_LOG(LogMw, Warning, TEXT("mw.ui_text_shot: no game viewport to draw on"));
				if (bQuit)
				{
					FPlatformMisc::RequestExitWithStatus(true, 1);
				}
				return false;
			}
			const TSharedRef<SMwText> TextWidget = SNew(SMwText)
				.Text(FText::FromString(Text))
				.Color(Ink)
				.WrapWidth(Wrap)
				.Scale(Scale)
				.Alignment(Alignment);
			TextWidget->SetFont(Face, Atlas);
			// In the middle of the screen, as the label under the crosshair of the HUD will sit.
			Root = SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Center)[TextWidget];
			Widget = TextWidget;
			Viewport = VC;
			VC->AddViewportWidgetContent(Root.ToSharedRef(), 100);
			const FVector2D Box = TextWidget->GetTextDesiredSize();
			UE_LOG(LogMw, Display, TEXT("mw.ui_text_shot font=%s size=%.0f bitmap=%dx%d scale=%d wrap=%.0f align=%s "
				"glyphs=%d lines=%d box=%.0fx%.0f viewport=%dx%d text=\"%s\" file=%s"), *Face->Name, Face->Size,
				Face->Texture.IsValid() ? Face->Texture->Width : 0, Face->Texture.IsValid() ? Face->Texture->Height : 0,
				Scale, Wrap, Align.IsEmpty() ? TEXT("left") : *Align, TextWidget->GetLayout().Glyphs.Num(),
				TextWidget->GetLayout().Lines, Box.X, Box.Y, VC->Viewport ? VC->Viewport->GetSizeXY().X : 0,
				VC->Viewport ? VC->Viewport->GetSizeXY().Y : 0, *Text, *File);
			Stage = 1;
			Frames = FMath::Max(1, Settle);
			return true;
		}
		if (!bPending)
		{
			if (--Frames > 0)
			{
				return true;
			}
			IFileManager::Get().MakeDirectory(*FPaths::GetPath(File), true);
			// The DPI scale of the window the widget is in says how the Slate units of the layout land on the
			// pixels of the frame: 0.667 means one Slate unit is two thirds of a pixel, so the text of a
			// box=306x16 widget is 204 px wide in the frame. Worth having next to the file.
			float WindowDpi = 1.0f;
			if (FSlateApplication::IsInitialized())
			{
				if (const TSharedPtr<SWindow> Window = FSlateApplication::Get().FindWidgetWindow(Root.ToSharedRef()))
				{
					WindowDpi = Window->GetDPIScaleFactor();
				}
			}
			// bShowUI: the text is Slate content of the viewport, so the frame must be taken with the interface on.
			FScreenshotRequest::RequestScreenshot(File, true, false);
			UE_LOG(LogMw, Display, TEXT("mw.ui_text_shot shot file=%s window_dpi=%.3f"), *File, WindowDpi);
			bPending = true;
			Frames = 30;
			return true;
		}
		if (--Frames > 0)
		{
			return true;
		}
		if (UGameViewportClient* VC = Viewport.Get())
		{
			VC->RemoveViewportWidgetContent(Root.ToSharedRef());
		}
		Root.Reset();
		Widget.Reset();
		if (bQuit)
		{
			FPlatformMisc::RequestExit(false, TEXT("mw.ui_text_shot"));
		}
		return false;
	}));
}));

/* mw.start_menu of runtime step 40 (spec 4 and 7): the buttons of the start screen without a pointer.
   press=<continue|newgame|load|exit> answers one of them; open and close put the screen up and take it away.
   -ExecCmds runs before the game mode has read the scene and shown the screen, so the command waits for the
   screen the way the other commands of a run wait for the world. */
static FAutoConsoleCommandWithWorldAndArgs GMwStartMenu(
	TEXT("mw.start_menu"),
	TEXT("mw.start_menu open|close|press=<continue|newgame|load|exit> [after=<frames>]: the start screen of spec 4 of runtime step 40"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		/* after=<frames>: press this many frames after the screen is up. A run that frames the screen before it
		 answers it says after= on the press, so the picture is taken while the buttons are still there. */
		int32 After = 0;
		for (const FString& Arg : Args)
		{
			FParse::Value(*Arg, TEXT("after="), After);
		}
		After = FMath::Max(0, After);
		TWeakObjectPtr<UWorld> WeakWorld = World;
		int32 Frames = 1200;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Args, After, WeakWorld, Frames](float) mutable -> bool
		{
			UWorld* W = WeakWorld.Get();
			UMwUiSubsystem* Ui = W ? UMwUiSubsystem::Get(W) : nullptr;
			if (Ui == nullptr)
			{
				return --Frames > 0;
			}
			if (Ui->IsStartScreenOpen())
			{
				FString Press;
				for (const FString& Arg : Args)
				{
					FParse::Value(*Arg, TEXT("press="), Press);
				}
				if (!Press.IsEmpty())
				{
					if (After > 0)
					{
						--After;
						return --Frames > 0;
					}
					MwStart::Press(W, Press);
					return false;
				}
				const FString What = Args.Num() > 0 ? Args[0] : TEXT("open");
				if (What.Equals(TEXT("close"), ESearchCase::IgnoreCase))
				{
					MwStart::CloseScreen(W);
				}
				else if (!What.Equals(TEXT("open"), ESearchCase::IgnoreCase))
				{
					UE_LOG(LogMw, Warning, TEXT("mw.start_menu: open, close or press=<continue|newgame|load|exit>"));
				}
				return false;
			}
			/* The screen is not up and the world has its scene: this run started without a screen, and a command
			 that presses its buttons has nothing to press. */
			const AMwGameMode* Mode = Cast<AMwGameMode>(W->GetAuthGameMode());
			const UMwGameInstance* Game = W ? Cast<UMwGameInstance>(W->GetGameInstance()) : nullptr;
			if (Mode != nullptr && Game != nullptr && Mode->HasScene() && !Game->StartScreenShown())
			{
				UE_LOG(LogMw, Warning, TEXT("mw.start_menu: this run has no start screen, pass --menu to get one"));
				return false;
			}
			if (--Frames > 0)
			{
				return true;
			}
			UE_LOG(LogMw, Warning, TEXT("mw.start_menu: the start screen never opened"));
			return false;
		}));
	}));

/* mw.menu of roadmap stage 9 portion S5 (spec 6.4): the main menu of the game without a mouse. open and close are
   the menu itself; press=<button> answers one of its five buttons (return, newgame, save, load, exit), which is
   how the dialogs of saving and loading are reached from the console. */
static FAutoConsoleCommandWithWorldAndArgs GMwMenu(
	TEXT("mw.menu"),
	TEXT("mw.menu open|close|press=<return|newgame|save|load|exit>: the main menu of spec 6.4 and its buttons"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
		if (Ui == nullptr)
		{
			UE_LOG(LogMw, Warning, TEXT("mw.menu: no ui subsystem"));
			return;
		}
		FString Press;
		for (const FString& Arg : Args)
		{
			FParse::Value(*Arg, TEXT("press="), Press);
		}
		if (!Press.IsEmpty())
		{
			MwMenu::Press(World, Press);
			return;
		}
		const FString What = Args.Num() > 0 ? Args[0] : TEXT("open");
		if (What.Equals(TEXT("open"), ESearchCase::IgnoreCase))
		{
			Ui->OpenMainMenu();
		}
		else if (What.Equals(TEXT("close"), ESearchCase::IgnoreCase))
		{
			Ui->CloseMainMenu();
		}
		else
		{
			UE_LOG(LogMw, Warning, TEXT("mw.menu: open, close or press=<return|newgame|save|load|exit>"));
		}
	}));

/* mw.key <name>: one press and one release of a keyboard key through Slate, the way the window of the operating
   system sends it (runtime step 23 portion 4 uses the same path for the dialogue window). It is how the Esc of
   the main menu of spec 6.4 is checked without a mouse. */
static FAutoConsoleCommandWithWorldAndArgs GMwKey(
	TEXT("mw.key"),
	TEXT("mw.key <Escape|Tab|J|F5|F9>: one key press and release through Slate"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		if (Args.IsEmpty() || !FSlateApplication::IsInitialized())
		{
			UE_LOG(LogMw, Warning, TEXT("mw.key: a key name is needed"));
			return;
		}
		const FKey Key(*Args[0]);
		if (!Key.IsValid())
		{
			UE_LOG(LogMw, Warning, TEXT("mw.key: no such key %s"), *Args[0]);
			return;
		}
		const FKeyEvent Event(Key, FModifierKeysState(), 0u, false, 0u, 0u);
		const bool bHandled = FSlateApplication::Get().ProcessKeyDownEvent(Event);
		FSlateApplication::Get().ProcessKeyUpEvent(Event);
		UE_LOG(LogMw, Display, TEXT("mw.key %s: down handled=%d"), *Args[0], bHandled ? 1 : 0);
	}));

/* mw.ui_press <save|load> <Save|Load|Delete|Cancel> [name=<slot>]: presses one button of the save or the load
   dialog of spec 6.4 without a pointer, so the run of the acceptance can walk the whole path of a save and a
   load from the menu. -ExecCmds arrives before the run has opened the window the command names, so the press waits
   for it - the same wait mw.start_menu has for the start screen of runtime step 40. */
static FAutoConsoleCommandWithWorldAndArgs GMwUiPress(
	TEXT("mw.ui_press"),
	TEXT("mw.ui_press <save|load> <Save|Load|Delete|Cancel> [name=<slot>]: one button of the save or load dialog; "
		"mw.ui_press msgbox <button>: the answer of the MessageBox that is open now"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const FString Which = Args.Num() > 0 ? Args[0] : FString();
		const FString Button = Args.Num() > 1 ? Args[1] : TEXT("Cancel");
		/* after=<frames>: press this many frames after the window is open. A run that frames the dialog and then
		 answers it needs the frame first (runtime step 40: Load, the picture of the window, Cancel, the picture of
		 the screen again). */
		int32 After = 0;
		for (const FString& Arg : Args)
		{
			FParse::Value(*Arg, TEXT("after="), After);
		}
		After = FMath::Max(0, After);
		TWeakObjectPtr<UWorld> WeakWorld = World;
		int32 Frames = 1200;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Which, Button, Args, After, WeakWorld, Frames](float) mutable -> bool
		{
			UWorld* W = WeakWorld.Get();
			UMwUiSubsystem* Ui = W ? UMwUiSubsystem::Get(W) : nullptr;
			/* The confirmation boxes of spec 6.4 (a new game, an exit, a deleted slot) have no Esc and the run has no
			 pointer: this is how the acceptance presses them. */
			if (Which.Equals(TEXT("msgbox"), ESearchCase::IgnoreCase))
			{
				if (Ui != nullptr && Ui->AnswerMessageBox(Button))
				{
					if (After > 0)
					{
						--After;
						return --Frames > 0;
					}
					UE_LOG(LogMw, Display, TEXT("mw.ui_press msgbox %s"), *Button);
					return false;
				}
			}
			else
			{
				FMwUiSaveLoadDialog* Dialog = MwSaveLoad::Current();
				if (Dialog != nullptr && Ui != nullptr && Ui->IsWindowOpen(Dialog->Window))
				{
					if (After > 0)
					{
						--After;
						return --Frames > 0;
					}
					FString Name;
					for (const FString& Arg : Args)
					{
						FParse::Value(*Arg, TEXT("name="), Name);
					}
					if (!Name.IsEmpty())
					{
						Dialog->SetSlotName(Name);
					}
					UE_LOG(LogMw, Display, TEXT("mw.ui_press %s %s name=%s"), *Which, *Button, *Name);
					if (Button.Equals(TEXT("Save"), ESearchCase::IgnoreCase))
					{
						Dialog->OnSave();
					}
					else if (Button.Equals(TEXT("Load"), ESearchCase::IgnoreCase))
					{
						Dialog->OnLoad();
					}
					else if (Button.Equals(TEXT("Delete"), ESearchCase::IgnoreCase))
					{
						Dialog->OnDelete();
					}
					else
					{
						Dialog->OnCancel();
					}
					return false;
				}
			}
			if (--Frames > 0)
			{
				return true;
			}
			UE_LOG(LogMw, Warning, TEXT("mw.ui_press %s %s: no window of the run is open to press"), *Which, *Button);
			return false;
		}));
	}));

/* mw.save_damage slot=<name> from=<slot> kind=<truncate|plugins>: a slot made on purpose for the checks of runtime
   step 40 (Review Focus 1 and 2 of docs/design/2026-11-20-runtime-step40-plan.md). It writes <name> as a copy of
   <from> and breaks the copy in one of two ways: kind=truncate keeps the first half of the file, so the JSON does
   not read at all; kind=plugins keeps the file and adds Fake.esp to the list of content files of its header, so the
   load is a question about the content files of the run. The copy is stamped with the clock of this run, so it is
   the newest row of ListSlots and the Continue button of the start screen reads it. A tool of the check, not a part
   of the save game of the spec: nothing else writes over a slot here. */
static FAutoConsoleCommandWithWorldAndArgs GMwSaveDamage(
	TEXT("mw.save_damage"),
	TEXT("mw.save_damage slot=<name> from=<slot> kind=<truncate|plugins>: a copy of a slot, broken on purpose"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		FString Slot, From, Kind;
		for (const FString& Arg : Args)
		{
			FParse::Value(*Arg, TEXT("slot="), Slot);
			FParse::Value(*Arg, TEXT("from="), From);
			FParse::Value(*Arg, TEXT("kind="), Kind);
		}
		if (Slot.IsEmpty() || From.IsEmpty())
		{
			UE_LOG(LogMw, Warning, TEXT("mw.save_damage: slot=<name> from=<slot> kind=<truncate|plugins>"));
			return;
		}
		if (!MwSaveGame::IsSafeSlotName(Slot))
		{
			UE_LOG(LogMw, Warning, TEXT("mw.save_damage: %s is not a slot name"), *Slot);
			return;
		}
		const FString FromPath = MwSaveGame::SlotPath(From);
		const FString Path = MwSaveGame::SlotPath(Slot);
		const FString Now = FDateTime::Now().ToString(TEXT("%Y-%m-%d %H:%M:%S"));
		if (Kind.Equals(TEXT("plugins"), ESearchCase::IgnoreCase))
		{
			MwSave::FSnapshot Snapshot;
			FString Error, WriteError;
			TArray<FString> Warnings;
			if (!MwSave::ReadFile(FromPath, Snapshot, Error, Warnings))
			{
				UE_LOG(LogMw, Error, TEXT("mw.save_damage %s from %s: %s"), *Slot, *From, *Error);
				return;
			}
			Snapshot.Header.Slot = Slot;
			Snapshot.Header.SavedAt = Now;
			Snapshot.Header.ContentFiles.Add(TEXT("Fake.esp"));
			if (!MwSave::WriteFile(Path, Snapshot, WriteError))
			{
				UE_LOG(LogMw, Error, TEXT("mw.save_damage %s: %s"), *Slot, *WriteError);
				return;
			}
			UE_LOG(LogMw, Display, TEXT("mw.save_damage %s from %s kind=plugins: %s %lld bytes content_files=%d "
					"(the slot had %d) saved_at=%s"), *Slot, *From, *Path, IFileManager::Get().FileSize(*Path),
					static_cast<int32>(Snapshot.Header.ContentFiles.Num()),
					static_cast<int32>(Snapshot.Header.ContentFiles.Num() - 1), *Now);
			return;
		}
		if (Kind.Equals(TEXT("truncate"), ESearchCase::IgnoreCase))
		{
			FString Text;
			if (!FFileHelper::LoadFileToString(Text, *FromPath))
			{
				UE_LOG(LogMw, Error, TEXT("mw.save_damage %s from %s: cannot read %s"), *Slot, *From, *FromPath);
				return;
			}
			const FString Half = Text.Left(Text.Len() / 2);
			if (!FFileHelper::SaveStringToFile(Half, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
			{
				UE_LOG(LogMw, Error, TEXT("mw.save_damage %s: cannot write %s"), *Slot, *Path);
				return;
			}
			UE_LOG(LogMw, Display, TEXT("mw.save_damage %s from %s kind=truncate: %s %d of %d characters saved_at=%s"),
				*Slot, *From, *Path, Half.Len(), Text.Len(), *Now);
			return;
		}
		UE_LOG(LogMw, Warning, TEXT("mw.save_damage: kind is truncate or plugins, got %s"), *Kind);
	}));

// The interface of the game over the game (runtime step 21, portion 2): a frame of one of the windows of
// UI/MwUiSubsystem, built from the elements of UI/MwUiWidgets over the textures of the game.
static TSharedRef<SWidget> MwUiDemoContent(UMwUiSubsystem& Ui)
{
	FMwUiTheme& Theme = Ui.Theme();
	const TSharedPtr<FMwUiTheme> Shared = Ui.ThemeShared();
	TArray<TSharedPtr<FString>> Rows;
	for (int32 I = 1; I <= 30; ++I)
	{
		Rows.Add(MakeShared<FString>(FString::Printf(TEXT("Seyda Neen, cell %02d"), I)));
	}
	const TSharedRef<SMwList> List = SNew(SMwList).Theme(Shared).Items(Rows);
	List->SetSelection(2);
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 6, 0)
			[
				SNew(SMwButton).Theme(Shared).Text(FText::FromString(TEXT("Take")))
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SMwButton).Theme(Shared).Text(FText::FromString(TEXT("Cancel")))
			]
		]
		+ SVerticalBox::Slot().FillHeight(1.f)
		[
			List
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
		[
			// The bar of the game at 60 %, the colour of health (openmw_hud_energybar.skin.xml).
			SNew(SMwBar).Theme(Shared).FillColor(Theme.BarHealth()).Fraction(0.6f)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 0)
		[
			SNew(SMwTooltip).Theme(Shared).Text(FText::FromString(TEXT("Seyda Neen, Census and Excise Office")))
		];
}

static FAutoConsoleCommandWithWorldAndArgs GMwUiShot(
	TEXT("mw.ui_shot"),
	TEXT("Frames an interface window over the game: window=<celllist|demo|msgbox|hud|loading|start|inventory|stats|rest|levelup|book|training|container|dialogue|journal> "
		"file=<file.png> "
		"[scale=<mw.UI.Scale for the run>] [settle=<frames, default 120>] [after=<frames to wait before the window is opened>] [quit]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
{
	FString WindowName, File;
	int32 Settle = 120, Delay = 0;
	float UserScale = 0.0f;
	for (const FString& Arg : Args)
	{
		FParse::Value(*Arg, TEXT("window="), WindowName);
		FParse::Value(*Arg, TEXT("file="), File);
		FParse::Value(*Arg, TEXT("scale="), UserScale);
		FParse::Value(*Arg, TEXT("settle="), Settle);
		FParse::Value(*Arg, TEXT("after="), Delay);
	}
	const bool bQuit = Args.Contains(TEXT("quit"));
	if (WindowName.IsEmpty() || File.IsEmpty())
	{
		UE_LOG(LogMw, Warning, TEXT("mw.ui_shot: window=<celllist|demo|msgbox|hud|loading|start|inventory|stats|rest|levelup|book|training|container|dialogue|journal> file=<file.png> [ref=<cellkey>:<refnum>] [ask=<topic>] [scale=] [settle=] [quit]"));
		return;
	}
	if (!FPaths::IsRelative(File))
	{
		File = FPaths::ConvertRelativePathToFull(File);
	}
	else
	{
		File = FPaths::ConvertRelativePathToFull(FMwCachePaths::FromCommandLine(FCommandLine::Get()).Root / TEXT("reports") / File);
	}
	if (UserScale > 0.0f)
	{
		SetMwUiUserScale(UserScale);
	}

	TWeakObjectPtr<UWorld> WeakWorld = World;
	TSharedPtr<SMwWindow> Window;
	TWeakObjectPtr<UGameViewportClient> Viewport;
	// 0: open the window, 1: settle, 2: the frame is asked for.
	int32 Stage = 0, Frames = 0, WaitFrames = 3600;
	bool bPending = false;
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([=](float) mutable
	{
		UWorld* W = WeakWorld.Get();
		if (!W)
		{
			return false;
		}
		const AMwGameMode* Mode = Cast<AMwGameMode>(W->GetAuthGameMode());
		UMwWorldSubsystem* Loader = W->GetSubsystem<UMwWorldSubsystem>();
		UMwUiSubsystem* Ui = UMwUiSubsystem::Get(W);
		/* Runtime step 40: a run that frames the start screen, then its dialog, then the screen again says after= on
		 the later frames, so they wait for the buttons the earlier ones pressed. */
		if (Delay > 0)
		{
			--Delay;
			return true;
		}
		/* The start screen of runtime step 40 is shown before any cell is built, so it is the one frame a run can
		 ask for without a ready scene. */
		const bool bStartScreen = WindowName.Equals(TEXT("start"), ESearchCase::IgnoreCase);
		/* Runtime step 40: while the start screen is up no cell is built, so the gate of the scene does not apply
		 to any of its frames - the load dialog of spec 4 is opened over the screen, not over a world. */
		const bool bScreenUp = Ui != nullptr && Ui->IsStartScreenOpen();
		if (bStartScreen && !bScreenUp)
		{
			// The screen is put up by the game mode at the start of the run: the frame waits for it.
			if (--WaitFrames > 0)
			{
				return true;
			}
			UE_LOG(LogMw, Warning, TEXT("mw.ui_shot: the start screen is not open in this run, pass --menu"));
			if (bQuit)
			{
				FPlatformMisc::RequestExitWithStatus(true, 1);
			}
			return false;
		}
		if (!bScreenUp && (!Mode || !Mode->IsSceneReady() || !Loader || !Loader->IsIdle()))
		{
			if (--WaitFrames > 0)
			{
				return true;
			}
			UE_LOG(LogMw, Warning, TEXT("mw.ui_shot: the cells of the scene are not built"));
			if (bQuit)
			{
				FPlatformMisc::RequestExitWithStatus(true, 1);
			}
			return false;
		}
		if (Stage == 0)
		{
			if (!Ui)
			{
				UE_LOG(LogMw, Warning, TEXT("mw.ui_shot: no ui subsystem"));
				if (bQuit)
				{
					FPlatformMisc::RequestExitWithStatus(true, 1);
				}
				return false;
			}
			if (WindowName.Equals(TEXT("celllist"), ESearchCase::IgnoreCase))
			{
				SMwCellList::Open(W->GetFirstPlayerController(), Mode->GetScene().Index);
				Window = SMwCellList::Current;
			}
			else if (WindowName.Equals(TEXT("demo"), ESearchCase::IgnoreCase))
			{
				FMwUiWindowDesc Desc;
				Desc.Title = FText::FromString(TEXT("Inventory"));
				Desc.Content = MwUiDemoContent(*Ui);
				Desc.Size = FVector2D(420.0, 420.0);
				Desc.bModal = true;
				Window = Ui->OpenWindow(Desc);
			}
			else if (WindowName.Equals(TEXT("msgbox"), ESearchCase::IgnoreCase))
			{
				Window = Ui->ShowMessageBox(FText::FromString(TEXT("You have come this far, but the road ends here. Will you try again?")),
					{ TEXT("Yes"), TEXT("No"), TEXT("Cancel") },
					[](int32 Answer) { UE_LOG(LogMw, Display, TEXT("mw.ui_shot msgbox callback got %d"), Answer); });
			}
			else if (WindowName.Equals(TEXT("hud"), ESearchCase::IgnoreCase))
			{
				// The crosshair is always there; the label and the two messages are what the frame has to show.
				Ui->SetLookLabel(TEXT("Seyda Neen, Census and Excise Office"));
				Ui->ShowMessage(TEXT("You have 25 gold coins."));
				Ui->ShowMessage(TEXT("The door is locked."));
			}
			else if (WindowName.Equals(TEXT("loading"), ESearchCase::IgnoreCase))
			{
				Ui->ShowLoading(TEXT("Loading Seyda Neen"));
				Ui->SetLoadingProgress(0.62f);
			}
			else if (WindowName.Equals(TEXT("start"), ESearchCase::IgnoreCase))
			{
				/* The screen of spec 4 of runtime step 40 is a layer, not a window: the frame is the whole viewport,
				 and the buttons are the ones the screen built. */
				const TSharedPtr<SMwStartScreen> Screen = Ui->StartScreenWidget();
				UE_LOG(LogMw, Display, TEXT("mw.ui_shot start: %d button(s), splash %s"),
					Screen.IsValid() ? Screen->ButtonCount() : 0,
					Screen.IsValid() && !Screen->SplashName().IsEmpty() ? *Screen->SplashName() : TEXT("none"));
			}
			else if (WindowName.Equals(TEXT("rest"), ESearchCase::IgnoreCase))
			{
				// Runtime step 42: the rest window of T.
				Ui->OpenRestWindow(false);
				Window = Ui->RestWindowWidget();
			}
			else if (WindowName.Equals(TEXT("training"), ESearchCase::IgnoreCase))
			{
				// Runtime step 42: the training window opened before (mw.train <npc>).
				Window = Ui->TrainingWindowWidget();
			}
			else if (WindowName.Equals(TEXT("barter"), ESearchCase::IgnoreCase))
			{
				// Runtime step 43: the barter window opened before (mw.barter <npc>).
				Window = Ui->BarterWindowWidget();
			}
			else if (WindowName.Equals(TEXT("count"), ESearchCase::IgnoreCase))
			{
				// Runtime step 43: the count window of a stack (mw.barter <npc> buy=<item> with a stack).
				Window = Ui->CountWindowWidget();
			}
			else if (WindowName.Equals(TEXT("travel"), ESearchCase::IgnoreCase))
			{
				// Runtime step 43: the travel window opened before (mw.travel <npc>).
				Window = Ui->TravelWindowWidget();
			}
			else if (WindowName.Equals(TEXT("book"), ESearchCase::IgnoreCase))
			{
				// Runtime step 42: the book window opened before (mw.read_book <id> window).
				Window = Ui->BookWindowWidget();
			}
			else if (WindowName.Equals(TEXT("levelup"), ESearchCase::IgnoreCase))
			{
				Ui->OpenLevelUpWindow();
				Window = Ui->LevelUpWindowWidget();
			}
			else if (WindowName.Equals(TEXT("stats"), ESearchCase::IgnoreCase))
			{
				// Runtime step 41: the menu mode of Tab - the stats window with the inventory beside it.
				Ui->OpenInventory();
				Window = Ui->StatsWindowWidget();
			}
			else if (WindowName.Equals(TEXT("inventory"), ESearchCase::IgnoreCase))
			{
				// The windows of roadmap stage 3 (UI/MwUiItemWindows.h): the inventory of the player alone.
				Ui->OpenInventory();
				Window = Ui->InventoryWindowWidget();
			}
			else if (WindowName.Equals(TEXT("container"), ESearchCase::IgnoreCase))
			{
				/* The contents of one reference beside the inventory. The default is the barrel the ring of the
				   character creation stands in (cell -2,-9, reference 0x02a333), which is the container the ring
				   test of the step uses; mw.ui_shot window=container ref=<cellkey>:<refnum> names another. */
				FString Ref = TEXT("-2,-9:172851");
				for (const FString& Arg : Args)
				{
					FParse::Value(*Arg, TEXT("ref="), Ref);
				}
				FString CellKey, BaseId;
				uint32 RefNum = 0;
				const UMwGameInstance* Game = W->GetGameInstance<UMwGameInstance>();
				if (MwUiParseContainerRef(Ref, CellKey, RefNum) && Game && Game->Content.IsValid())
				{
					MwUiContainerBaseId(*Game->Content, CellKey, RefNum, BaseId);
					if (!BaseId.IsEmpty())
					{
						Ui->OpenContainer(CellKey, RefNum, BaseId);
					}
				}
				Window = Ui->ContainerWindowWidget();
			}
			else if (WindowName.Equals(TEXT("dialogue"), ESearchCase::IgnoreCase))
			{
				/* The dialogue window of runtime step 23 over the game, drawn from the fake conversation of
				   UI/MwDialogueFake.h. ask=<topic> asks that topic before the frame is taken, so the frames can
				   show a conversation - the answer and the buttons of a Choice - and not only the greeting. */
				FString Ask;
				for (const FString& Arg : Args)
				{
					FParse::Value(*Arg, TEXT("ask="), Ask);
				}
				const TSharedRef<FMwDialogueFake> Fake = MakeShared<FMwDialogueFake>();
				if (!Ask.IsEmpty())
				{
					Fake->AskTopic(Ask);
				}
				Ui->OpenDialogue(Fake);
				Window = Ui->DialogueWindowWidget();
			}
			else if (WindowName.Equals(TEXT("menu"), ESearchCase::IgnoreCase))
			{
				// The main menu of roadmap stage 9 portion S5 (UI/MwMainMenu.h): the five buttons of spec 6.4.
				Ui->OpenMainMenu();
				Window = Ui->MainMenuWindow();
			}
			else if (WindowName.Equals(TEXT("save"), ESearchCase::IgnoreCase))
			{
				// The save dialog of spec 6.4: the list of the slots, the field of the name, Save / Delete / Cancel.
				MwSaveLoad::OpenSaveWindow(W);
				Window = MwSaveLoad::CurrentWindow();
			}
			else if (WindowName.Equals(TEXT("load"), ESearchCase::IgnoreCase))
			{
				/* Runtime step 40: the Load button of the start screen has already opened the dialog. A frame of it
				 takes the window that is open instead of opening a second one, so the run can still press Cancel of
				 the same dialog and go back to the screen. */
				Window = MwSaveLoad::CurrentWindow();
				if (!Window.IsValid() || !Ui->IsWindowOpen(Window))
				{
					MwSaveLoad::OpenLoadWindow(W);
					Window = MwSaveLoad::CurrentWindow();
				}
			}
			else if (WindowName.Equals(TEXT("plugins"), ESearchCase::IgnoreCase))
			{
				/* Spec 6.2 point 2: the window that asks what to do with a slot made with other content files.
				   slot=<slot> names the slot to check; the run of the acceptance makes it with mw.save_fake_plugins. */
				FString Slot = TEXT("quicksave");
				for (const FString& Arg : Args)
				{
					FParse::Value(*Arg, TEXT("slot="), Slot);
				}
				Window = MwSaveLoad::OpenPluginWarning(W, Slot);
			}
			else if (WindowName.Equals(TEXT("journal"), ESearchCase::IgnoreCase))
			{
				/* The book of runtime step 27 portion 3 (UI/MwJournalWindow.h): the journal of the world as it is.
				   seed=ring writes the journal of the reference scenario first (the same entries as
				   mw.journal_test), and book=<journal|index|topic> [topic=ring] shows the A-Z index or the book of
				   one topic, so the frames can show the three views of the window. */
				FString Seed, BookMode, TopicName;
				for (const FString& Arg : Args)
				{
					FParse::Value(*Arg, TEXT("seed="), Seed);
					FParse::Value(*Arg, TEXT("book="), BookMode);
					FParse::Value(*Arg, TEXT("topic="), TopicName);
				}
				if (Seed.Equals(TEXT("ring"), ESearchCase::IgnoreCase))
				{
					UE_LOG(LogMw, Display, TEXT("mw.ui_shot: the journal of the reference: %s"),
						*JournalSeedRing(W));
				}
				Ui->OpenJournal();
				if (const TSharedPtr<FMwUiJournalWindow> Book = Ui->JournalWindow())
				{
					if (BookMode.Equals(TEXT("index"), ESearchCase::IgnoreCase))
					{
						Book->NotifyOptions();
					}
					else if (BookMode.Equals(TEXT("topic"), ESearchCase::IgnoreCase))
					{
						Book->OpenTopic(TopicName.IsEmpty() ? TEXT("ring") : TopicName);
					}
				}
				Window = Ui->JournalWindowWidget();
			}
			else
			{
				UE_LOG(LogMw, Warning, TEXT("mw.ui_shot: unknown window '%s'"), *WindowName);
				if (bQuit)
				{
					FPlatformMisc::RequestExitWithStatus(true, 1);
				}
				return false;
			}
			if (!Window.IsValid() && (WindowName.Equals(TEXT("celllist"), ESearchCase::IgnoreCase)
				|| WindowName.Equals(TEXT("demo"), ESearchCase::IgnoreCase)
				|| WindowName.Equals(TEXT("msgbox"), ESearchCase::IgnoreCase)
				|| WindowName.Equals(TEXT("inventory"), ESearchCase::IgnoreCase)
				|| WindowName.Equals(TEXT("stats"), ESearchCase::IgnoreCase)
				|| WindowName.Equals(TEXT("rest"), ESearchCase::IgnoreCase)
				|| WindowName.Equals(TEXT("levelup"), ESearchCase::IgnoreCase)
				|| WindowName.Equals(TEXT("book"), ESearchCase::IgnoreCase)
				|| WindowName.Equals(TEXT("training"), ESearchCase::IgnoreCase)
				|| WindowName.Equals(TEXT("container"), ESearchCase::IgnoreCase)
				|| WindowName.Equals(TEXT("dialogue"), ESearchCase::IgnoreCase)
				|| WindowName.Equals(TEXT("journal"), ESearchCase::IgnoreCase)
				|| WindowName.Equals(TEXT("menu"), ESearchCase::IgnoreCase)
				|| WindowName.Equals(TEXT("save"), ESearchCase::IgnoreCase)
				|| WindowName.Equals(TEXT("load"), ESearchCase::IgnoreCase)
				|| WindowName.Equals(TEXT("plugins"), ESearchCase::IgnoreCase)))
			{
				UE_LOG(LogMw, Warning, TEXT("mw.ui_shot: the window did not open"));
				if (bQuit)
				{
					FPlatformMisc::RequestExitWithStatus(true, 1);
				}
				return false;
			}
			Viewport = W->GetGameViewport();
			const FIntPoint Size = W->GetGameViewport() && W->GetGameViewport()->Viewport
				? W->GetGameViewport()->Viewport->GetSizeXY() : FIntPoint::ZeroValue;
			UE_LOG(LogMw, Display, TEXT("mw.ui_shot window=%s ui_scale=%.3f viewport=%dx%d windows=%d"),
				*WindowName, Ui->Scale(), Size.X, Size.Y, Ui->WindowCount());
			Stage = 1;
			Frames = FMath::Max(1, Settle);
			return true;
		}
		if (!bPending)
		{
			if (--Frames > 0)
			{
				return true;
			}
			IFileManager::Get().MakeDirectory(*FPaths::GetPath(File), true);
			// The geometry of the window says how the units of the interface land on the pixels of the frame:
			// Scale is the engine's DPI scale times ours, so a 420 wide window at Scale 1 is 420 px wide. The HUD
			// and the loading screen are layers, not windows: they have no box of their own to log.
			if (Window.IsValid())
			{
				const FGeometry Geo = Window->GetCachedGeometry();
				UE_LOG(LogMw, Display, TEXT("mw.ui_shot window box=%.0fx%.0f at %.0f,%.0f slate_scale=%.3f"),
					Geo.Size.X, Geo.Size.Y, Geo.AbsolutePosition.X, Geo.AbsolutePosition.Y, Geo.Scale);
				// The two pictures of openmw_journal.layout stick out of the window and are clipped by it, so the box
				// they were arranged in is not the box that is visible: log it, so a frame can be read against the
				// layout (JImage 705x390 at -70,0 of the window, OptionsOverlay 386x350 at 293,0).
				if (Ui && WindowName.Equals(TEXT("journal"), ESearchCase::IgnoreCase))
				{
					if (const TSharedPtr<FMwUiJournalWindow> Book = Ui->JournalWindow())
					{
						UE_LOG(LogMw, Display, TEXT("mw.ui_shot journal pictures: %s"), *Book->PictureGeometryDebug());
					}
				}
			}
			// bShowUI: the window is Slate content of the viewport.
			FScreenshotRequest::RequestScreenshot(File, true, false);
			UE_LOG(LogMw, Display, TEXT("mw.ui_shot shot file=%s"), *File);
			bPending = true;
			Frames = 30;
			return true;
		}
		if (--Frames > 0)
		{
			return true;
		}
		if (UMwUiSubsystem* StillUi = UMwUiSubsystem::Get(W))
		{
			if (WindowName.Equals(TEXT("dialogue"), ESearchCase::IgnoreCase))
			{
				// The dialogue window is watched by its own code: it has to be closed through the subsystem.
				StillUi->CloseDialogue();
			}
			else if (WindowName.Equals(TEXT("journal"), ESearchCase::IgnoreCase))
			{
				StillUi->CloseJournal();
			}
			else if (StillUi->IsStartScreenOpen())
			{
				/* Runtime step 40: the start screen stays up and the dialog opened from it is closed by its own
				 Cancel, not by the frame that looked at it. */
			}
			else
			{
				StillUi->CloseWindow(Window);
			}
			if (WindowName.Equals(TEXT("loading"), ESearchCase::IgnoreCase))
			{
				StillUi->HideLoading();
			}
		}
		Window.Reset();
		if (bQuit)
		{
			FPlatformMisc::RequestExit(false, TEXT("mw.ui_shot"));
		}
		return false;
	}));
}));

// A line of the message stack of the HUD (runtime step 21, portion 3): the text shows at the bottom of the
// screen and fades out after a few seconds, the way the game's "You have 25 gold coins." lines do.
static FAutoConsoleCommandWithWorldAndArgs GMwMsg(
	TEXT("mw.msg"),
	TEXT("Puts a line in the message stack of the HUD: mw.msg \"<text>\""),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
{
	const FString Text = Args.Num() > 0 ? FString::Join(Args, TEXT(" ")) : FString();
	if (Text.IsEmpty())
	{
		UE_LOG(LogMw, Warning, TEXT("mw.msg: mw.msg \"<text>\""));
		return;
	}
	UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
	if (!Ui)
	{
		UE_LOG(LogMw, Warning, TEXT("mw.msg: no ui subsystem"));
		return;
	}
	Ui->ShowMessage(Text);
}));

// The MessageBox of the game (runtime step 21, portion 3): a modal window with the text and 1..n buttons; the
// answer goes to the caller of UMwUiSubsystem::ShowMessageBox, here it is only logged.
static FAutoConsoleCommandWithWorldAndArgs GMwMsgBox(
	TEXT("mw.msgbox"),
	TEXT("Opens the MessageBox of the game: mw.msgbox \"<text>\" <button> <button>..."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
{
	TArray<FString> Buttons;
	FString Text;
	for (const FString& Arg : Args)
	{
		if (Text.IsEmpty() && Arg.StartsWith(TEXT("\"")))
		{
			Text = Arg;
			Text.TrimQuotesInline();
			continue;
		}
		FString Button = Arg;
		Button.TrimQuotesInline();
		if (!Button.IsEmpty())
		{
			Buttons.Add(Button);
		}
	}
	if (Text.IsEmpty() || Buttons.IsEmpty())
	{
		UE_LOG(LogMw, Warning, TEXT("mw.msgbox: mw.msgbox \"<text>\" <button> <button>..."));
		return;
	}
	UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
	if (!Ui)
	{
		UE_LOG(LogMw, Warning, TEXT("mw.msgbox: no ui subsystem"));
		return;
	}
	Ui->ShowMessageBox(FText::FromString(Text), Buttons, [](int32 Answer)
	{
		UE_LOG(LogMw, Display, TEXT("mw.msgbox callback got %d"), Answer);
	});
}));

// The dialogue window of runtime step 23 (UI/MwDialogueWindow.h) over the fake conversation of
// UI/MwDialogueFake.h: the window is the thing under test, the talk is not. mw.ui_shot window=dialogue frames
// the same conversation; the real one comes with World/MwDialogueSession and mw.talk.
static FAutoConsoleCommandWithWorldAndArgs GMwDialogueDemo(
	TEXT("mw.dialogue_demo"),
	TEXT("Opens the dialogue window over a fake conversation: mw.dialogue_demo [ask=<topic>] [goodbye] [quit]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
{
	UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
	if (Ui == nullptr)
	{
		UE_LOG(LogMw, Warning, TEXT("mw.dialogue_demo: no ui subsystem"));
		return;
	}
	FString Ask;
	for (const FString& Arg : Args)
	{
		FParse::Value(*Arg, TEXT("ask="), Ask);
	}
	const TSharedRef<FMwDialogueFake> Fake = MakeShared<FMwDialogueFake>();
	if (!Ask.IsEmpty())
	{
		Fake->AskTopic(Ask);
	}
	const bool bOpen = Ui->OpenDialogue(Fake);
	UE_LOG(LogMw, Display, TEXT("mw.dialogue_demo: %s, %d windows in the stack"),
		bOpen ? TEXT("open") : TEXT("failed"), Ui->WindowCount());
	if (Args.Contains(TEXT("goodbye")))
	{
		// The controller ends the talk; the watch of the window closes it, which is the path a result script's
		// Goodbye takes.
		Fake->Goodbye();
	}
	if (Args.Contains(TEXT("quit")) && !bOpen)
	{
		FPlatformMisc::RequestExitWithStatus(true, 1);
	}
}));

/* Runtime step 28 portion 2: the quest routes of tools/tes3tool/quest_routes.py played in the running game. The
   executor is World/MwQuestRun.h/.cpp; these two commands only put it on the console. */
static FAutoConsoleCommandWithWorldAndArgs GMwQuestRun(
	TEXT("mw.quest_run"),
	TEXT("Plays the route of one quest of runtime/cache/reports/quest_routes.json: mw.quest_run <quest id> [quit]. "
		"The world is first reset to the state a new game starts in, the pawn is teleported to every reference of "
		"the route, the conversation goes through FMwDialogueSession and the activation through MwActivate. One log "
		"line per step and one for the quest; 'quit' exits with code 1 when the quest failed."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		MwWhenWorldReady([Args](UWorld*) { MwQuestRun::Start(Args, false); }, TEXT("mw.quest_run"), 1800,
			MwAfterArg(Args));
	}));

static FAutoConsoleCommandWithWorldAndArgs GMwQuestBatch(
	TEXT("mw.quest_batch"),
	TEXT("Plays a file of quest ids one after the other in one game: mw.quest_batch <file> [quit]. The file is "
		"config/quest_set_first.json (its \"quests\" array) or one id per line. The world is reset before each quest; "
		"the batch ends with quest_batch: <passed>/<total>."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		MwWhenWorldReady([Args](UWorld*) { MwQuestRun::Start(Args, true); }, TEXT("mw.quest_batch"), 1800,
			MwAfterArg(Args));
	}));

/* mw.run seconds=<s> jumps=<n> [after=<frames>] (runtime step 42): the walk pawn runs forward for that long with
   Shift held and jumps n times on the way (AMwWalkPawn::StartScriptRun); the pawn logs "run: done" with the
   fatigue and the progress of Athletics and Acrobatics before and after. */
static FAutoConsoleCommandWithWorldAndArgs GMwRun(
	TEXT("mw.run"),
	TEXT("mw.run seconds=<s> jumps=<n> [after=<frames>]: the walk pawn runs forward and jumps; logs fatigue and skill progress"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		float Seconds = 10.f;
		int32 Jumps = 0;
		float Yaw = -10000.f;
		for (const FString& Arg : Args)
		{
			FParse::Value(*Arg, TEXT("seconds="), Seconds);
			FParse::Value(*Arg, TEXT("jumps="), Jumps);
			FParse::Value(*Arg, TEXT("yaw="), Yaw);
		}
		MwWhenWorldReady([Seconds, Jumps, Yaw](UWorld* World)
		{
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			AMwWalkPawn* Walk = PC ? Cast<AMwWalkPawn>(PC->GetPawn()) : nullptr;
			if (!Walk)
			{
				UE_LOG(LogMw, Warning, TEXT("mw.run: no walk pawn"));
				return;
			}
			if (Yaw > -1000.f && PC)
			{
				PC->SetControlRotation(FRotator(0.0, Yaw, 0.0));
			}
			Walk->StartScriptRun(Seconds, Jumps);
		}, TEXT("mw.run"), 1800 + MwAfterArg(Args), MwAfterArg(Args));
	}));
/* mw.rest [hours=<n>] [sleep=<0|1>] [window] [bed] [after=<frames>] (runtime step 42): "window" opens the rest
   window the way T does ("bed": the way ShowRestMenu of a bed does); otherwise the hours start at once, a sleep
   by default. The flow logs "rest: ..." lines; a sleep that ends with enough progress opens the level-up window. */
static FAutoConsoleCommandWithWorldAndArgs GMwRest(
	TEXT("mw.rest"),
	TEXT("mw.rest [hours=<n>] [sleep=<0|1>] [window] [bed] [after=<frames>]: the rest window or the hours of a rest"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		int32 Hours = 8;
		int32 Sleep = 1;
		for (const FString& Arg : Args)
		{
			FParse::Value(*Arg, TEXT("hours="), Hours);
			FParse::Value(*Arg, TEXT("sleep="), Sleep);
		}
		const bool bWindow = Args.Contains(TEXT("window")) || Args.Contains(TEXT("bed"));
		const bool bBed = Args.Contains(TEXT("bed"));
		MwWhenWorldReady([Hours, Sleep, bWindow, bBed](UWorld* World)
		{
			UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
			if (!Ui)
			{
				UE_LOG(LogMw, Warning, TEXT("mw.rest: no interface"));
				return;
			}
			const bool bOk = bWindow ? Ui->OpenRestWindow(bBed) : Ui->StartRest(Hours, Sleep != 0);
			UE_LOG(LogMw, Display, TEXT("mw.rest: %s %s"), bWindow ? TEXT("window") : TEXT("hours"), bOk ? TEXT("started") : TEXT("refused"));
		}, TEXT("mw.rest"), 1800 + MwAfterArg(Args), MwAfterArg(Args));
	}));

/* mw.levelup [open] [pick=<a+b+c>] [ok] [after=<frames>] (runtime step 42): the level-up window - "open" opens it
   whatever the progress, "pick" clicks the attributes (0 Strength .. 7 Luck), "ok" presses OK. */
static FAutoConsoleCommandWithWorldAndArgs GMwLevelUp(
	TEXT("mw.levelup"),
	TEXT("mw.levelup [open] [pick=<a+b+c>] [ok] [after=<frames>]: the level-up window"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		FString Picks;
		for (const FString& Arg : Args)
		{
			FParse::Value(*Arg, TEXT("pick="), Picks);
		}
		const bool bOpen = Args.Contains(TEXT("open"));
		const bool bOk = Args.Contains(TEXT("ok"));
		MwWhenWorldReady([Picks, bOpen, bOk](UWorld* World)
		{
			UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
			if (!Ui)
			{
				return;
			}
			if (bOpen)
			{
				Ui->OpenLevelUpWindow();
			}
			TArray<FString> Parts;
			Picks.ParseIntoArray(Parts, TEXT("+"));
			for (const FString& Part : Parts)
			{
				Ui->LevelUpToggle(FCString::Atoi(*Part));
			}
			if (bOk)
			{
				UE_LOG(LogMw, Display, TEXT("mw.levelup: ok %s"), Ui->LevelUpConfirm() ? TEXT("accepted") : TEXT("refused"));
			}
		}, TEXT("mw.levelup"), 1800 + MwAfterArg(Args), MwAfterArg(Args));
	}));

/* mw.read_book <book id> [after=<frames>] (runtime step 42): the player reads the book; the flow logs
   "read_book: <id> skill <n> <raised|not raised>, base <n>, level progress <n>" and shows the book message
   and the level-up-ready message. */
static FAutoConsoleCommandWithWorldAndArgs GMwReadBook(
	TEXT("mw.read_book"),
	TEXT("mw.read_book <book id> [window] [after=<frames>]: the player reads the book (window: in the book window); logs the skill that went up"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		const FString Id = Args.Num() > 0 ? Args[0] : FString();
		if (Id.IsEmpty())
		{
			UE_LOG(LogMw, Warning, TEXT("mw.read_book: a book id is needed"));
			return;
		}
		const bool bWindow = Args.Contains(TEXT("window"));
		MwWhenWorldReady([Id, bWindow](UWorld* World)
		{
			if (Id.Equals(TEXT("close"), ESearchCase::IgnoreCase))
			{
				if (UMwUiSubsystem* CloseUi = UMwUiSubsystem::Get(World))
				{
					UE_LOG(LogMw, Display, TEXT("read_book: close (%s)"), CloseUi->IsBookOpen() ? TEXT("was open") : TEXT("none open"));
					CloseUi->CloseBookWindow();
				}
				return;
			}
			if (bWindow)
			{
				// The book window reads the book itself (UMwUiSubsystem::OpenBookWindow).
				UMwUiSubsystem* BookUi = UMwUiSubsystem::Get(World);
				const bool bOpen = BookUi && BookUi->OpenBookWindow(Id, nullptr);
				UE_LOG(LogMw, Display, TEXT("read_book: %s window %s, pages: %s"), *Id, bOpen ? TEXT("open") : TEXT("refused"),
					bOpen ? *BookUi->BookText().Left(300) : TEXT(""));
				return;
			}
			UMwGameInstance* Instance = Cast<UMwGameInstance>(World->GetGameInstance());
			UMwWorldState* State = Instance ? Instance->GetSubsystem<UMwWorldState>() : nullptr;
			if (!State || !Instance->Content.IsValid())
			{
				UE_LOG(LogMw, Warning, TEXT("mw.read_book: no world state"));
				return;
			}
			int32 Skill = -1;
			bool bReady = false;
			const bool bRaised = State->ReadBook(*Instance->Content, Id, Skill, bReady);
			UE_LOG(LogMw, Display, TEXT("read_book: %s skill %d %s, base %d, level progress %d"), *Id, Skill, bRaised ? TEXT("raised") : TEXT("not raised"), Skill >= 0 ? State->PlayerStats(Instance->Content.Get()).Skills[Skill].Base : 0, State->PlayerProgress().Progress);
			if (bRaised || bReady)
			{
				UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
				if (Ui)
				{
					if (bRaised)
					{
						const int32 NewBase = State->PlayerStats(Instance->Content.Get()).Skills[Skill].Base;
						Ui->ShowMessage(MwGrowth::SkillRaisedMessage(*Instance->Content, Skill, NewBase, true));
					}
					if (bReady)
					{
						Ui->ShowMessage(MwGrowth::LevelUpReadyMessage(*Instance->Content));
					}
				}
			}
		}, TEXT("mw.read_book"), 1800 + MwAfterArg(Args), MwAfterArg(Args));
	}));


/* mw.train <npc id> [skill=<n>] [after=<frames>] (runtime step 42): the training window of that NPC, with the
   disposition of its record; skill= then takes the lesson as a click on that skill would. */
static FAutoConsoleCommandWithWorldAndArgs GMwTrain(
	TEXT("mw.train"),
	TEXT("mw.train <npc id> [skill=<0..26>] [after=<frames>]: the training window of a trainer; skill= takes a lesson"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		if (Args.IsEmpty())
		{
			UE_LOG(LogMw, Warning, TEXT("mw.train: an NPC id is needed"));
			return;
		}
		FString Id = Args[0];
		int32 Skill = -1;
		for (const FString& Arg : Args)
		{
			FParse::Value(*Arg, TEXT("skill="), Skill);
		}
		// "ababael timsar-dadisun": an id with a space comes as two words before the first key=value.
		for (int32 I = 1; I < Args.Num() && !Args[I].Contains(TEXT("=")); ++I)
		{
			Id += TEXT(" ") + Args[I];
		}
		MwWhenWorldReady([Id, Skill](UWorld* World)
		{
			UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
			UMwGameInstance* Instance = Cast<UMwGameInstance>(World->GetGameInstance());
			if (!Ui || !Instance || !Instance->Content.IsValid())
			{
				return;
			}
			const FMwEsmNpc* Npc = Instance->Content->Npcs.Find(Id.ToLower());
			Ui->CloseTrainingWindow();
			const bool bOpen = Ui->OpenTrainingWindow(Id, Npc ? Npc->Disposition : 50);
			UE_LOG(LogMw, Display, TEXT("mw.train: %s window %s"), *Id, bOpen ? TEXT("open") : TEXT("refused"));
			if (bOpen && Skill >= 0)
			{
				UE_LOG(LogMw, Display, TEXT("mw.train: skill %d %s"), Skill, Ui->TrainSkill(Skill) ? TEXT("trained") : TEXT("refused"));
			}
		}, TEXT("mw.train"), 1800 + MwAfterArg(Args), MwAfterArg(Args));
	}));

/* Runtime step 43: the barter window of a merchant without the conversation, and the steps of an offer:
   buy=<item>[:<n>] and sell=<item>[:<n>] put a stack into the offer (without :n a stack of more than one opens the
   count window, as a click does), adjust=<n> presses + n times (- for a negative n), max presses Max Sale, and
   offer=<roll> presses Offer with that roll of the dice (0 rolls them). The log names every step. */
static FAutoConsoleCommandWithWorldAndArgs GMwBarter(
	TEXT("mw.barter"),
	TEXT("mw.barter <npc id> [buy=<item>[:<n>]] [sell=<item>[:<n>]] [adjust=<n>] [max] [offer=<roll>] [after=<frames>] (item ids may use %20 for spaces)"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		if (Args.IsEmpty())
		{
			UE_LOG(LogMw, Warning, TEXT("mw.barter: an NPC id is needed"));
			return;
		}
		FString Id = Args[0];
		for (int32 I = 1; I < Args.Num() && !Args[I].Contains(TEXT("=")) && !Args[I].Equals(TEXT("max"), ESearchCase::IgnoreCase); ++I)
		{
			Id += TEXT(" ") + Args[I];
		}
		const TArray<FString> Steps = Args;
		MwWhenWorldReady([Id, Steps](UWorld* World)
		{
			UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
			UMwGameInstance* Instance = Cast<UMwGameInstance>(World->GetGameInstance());
			if (!Ui || !Instance || !Instance->Content.IsValid())
			{
				return;
			}
			const FMwEsmNpc* Npc = Instance->Content->Npcs.Find(Id.ToLower());
			Ui->CloseBarterWindow();
			const bool bOpen = Ui->OpenBarterWindow(Id, Npc ? Npc->Disposition : 50);
			UE_LOG(LogMw, Display, TEXT("mw.barter: %s window %s"), *Id, bOpen ? TEXT("open") : TEXT("refused"));
			if (!bOpen)
			{
				return;
			}
			auto ItemAndCount = [](const FString& Value, FString& Item, int32& Count)
			{
				Count = 0;
				Item = Value;
				Item.ReplaceInline(TEXT("%20"), TEXT(" "), ESearchCase::CaseSensitive);
				FString Left;
				FString Right;
				if (Item.Split(TEXT(":"), &Left, &Right, ESearchCase::IgnoreCase, ESearchDir::FromEnd) && Right.IsNumeric())
				{
					Item = Left;
					Count = FCString::Atoi(*Right);
				}
			};
			for (const FString& Arg : Steps)
			{
				FString Value;
				if (FParse::Value(*Arg, TEXT("buy="), Value))
				{
					FString Item;
					int32 Count = 0;
					ItemAndCount(Value, Item, Count);
					UE_LOG(LogMw, Display, TEXT("mw.barter: buy %s:%d %s, balance %d"), *Item, Count,
						Ui->BarterBuy(Item, Count) ? TEXT("ok") : TEXT("refused"), Ui->BarterBalance());
				}
				else if (FParse::Value(*Arg, TEXT("sell="), Value))
				{
					FString Item;
					int32 Count = 0;
					ItemAndCount(Value, Item, Count);
					UE_LOG(LogMw, Display, TEXT("mw.barter: sell %s:%d %s, balance %d"), *Item, Count,
						Ui->BarterSell(Item, Count) ? TEXT("ok") : TEXT("refused"), Ui->BarterBalance());
				}
				else if (FParse::Value(*Arg, TEXT("adjust="), Value))
				{
					const int32 N = FCString::Atoi(*Value);
					for (int32 I = 0; I < FMath::Abs(N); ++I)
					{
						Ui->BarterAdjust(N > 0 ? 1 : -1);
					}
					UE_LOG(LogMw, Display, TEXT("mw.barter: adjust %d, balance %d"), N, Ui->BarterBalance());
				}
				else if (Arg.Equals(TEXT("max"), ESearchCase::IgnoreCase))
				{
					Ui->BarterMaxSale();
					UE_LOG(LogMw, Display, TEXT("mw.barter: max sale, balance %d"), Ui->BarterBalance());
				}
				else if (FParse::Value(*Arg, TEXT("offer="), Value))
				{
					UE_LOG(LogMw, Display, TEXT("mw.barter: offer %s"), Ui->BarterOffer(FCString::Atoi(*Value)) ? TEXT("taken") : TEXT("refused"));
				}
			}
		}, TEXT("mw.barter"), 1800 + MwAfterArg(Args), MwAfterArg(Args));
	}));

/* Runtime step 43: the travel window of an NPC without the conversation; to=<n> takes the trip of row n. */
static FAutoConsoleCommandWithWorldAndArgs GMwTravel(
	TEXT("mw.travel"),
	TEXT("mw.travel <npc id> [to=<row>] [after=<frames>]: the travel window of an NPC; to= takes that trip"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		if (Args.IsEmpty())
		{
			UE_LOG(LogMw, Warning, TEXT("mw.travel: an NPC id is needed"));
			return;
		}
		FString Id = Args[0];
		int32 Row = -1;
		for (const FString& Arg : Args)
		{
			FParse::Value(*Arg, TEXT("to="), Row);
		}
		for (int32 I = 1; I < Args.Num() && !Args[I].Contains(TEXT("=")); ++I)
		{
			Id += TEXT(" ") + Args[I];
		}
		MwWhenWorldReady([Id, Row](UWorld* World)
		{
			UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
			UMwGameInstance* Instance = Cast<UMwGameInstance>(World->GetGameInstance());
			if (!Ui || !Instance || !Instance->Content.IsValid())
			{
				return;
			}
			const FMwEsmNpc* Npc = Instance->Content->Npcs.Find(Id.ToLower());
			Ui->CloseTravelWindow();
			const bool bOpen = Ui->OpenTravelWindow(Id, Npc ? Npc->Disposition : 50);
			UE_LOG(LogMw, Display, TEXT("mw.travel: %s window %s"), *Id, bOpen ? TEXT("open") : TEXT("refused"));
			if (bOpen && Row >= 0)
			{
				UE_LOG(LogMw, Display, TEXT("mw.travel: row %d %s"), Row, Ui->TravelTo(Row) ? TEXT("travelled") : TEXT("refused"));
			}
		}, TEXT("mw.travel"), 1800 + MwAfterArg(Args), MwAfterArg(Args));
	}));

/* mw.train_input_test <npc id> [quit] (runtime step 42, owner acceptance points 5 and 6): the path the owner was
   stuck on, with the mouse of the player where a click matters. Round 1: talk, a real click on the Training row, a
   lesson; the talk ends. Round 2: no gold, talk, a real click on Training, the dear lesson is refused, Cancel, a real
   click on Goodbye - the dialogue window must close. Then a save and a load of slot s42_train_check: the trained skill,
   the gold and a read book come back. PASS or FAIL per step and at the end. */
static FAutoConsoleCommandWithWorldAndArgs GMwTrainInputTest(
	TEXT("mw.train_input_test"),
	TEXT("mw.train_input_test <npc id> [quit]: training, Cancel and Goodbye with real clicks, then a save and a load"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		FString Id;
		bool bQuit = false;
		for (const FString& Arg : Args)
		{
			if (Arg.Equals(TEXT("quit"), ESearchCase::IgnoreCase)) { bQuit = true; }
			else if (!Arg.StartsWith(TEXT("after="))) { Id = Arg.Replace(TEXT("_"), TEXT(" ")); }
		}
		MwWhenWorldReady([Id, bQuit](UWorld* StartWorld)
		{
			struct FState
			{
				int32 Step = 0;
				int32 Wait = 0;
				int32 Skill = -1;
				int32 SkillAfter = 0;
				int32 GoldAfter = 0;
				FString Failed;
				FVector2D Point = FVector2D::ZeroVector;
			};
			TSharedRef<FState> S = MakeShared<FState>();
			TWeakObjectPtr<UWorld> WeakWorld = StartWorld;
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([S, Id, bQuit, WeakWorld](float) mutable -> bool
			{
				UWorld* World = WeakWorld.Get();
				// A load travels to the saved cell, which may be a new world: the test follows the game world.
				if (World == nullptr && GEngine != nullptr)
				{
					for (const FWorldContext& Context : GEngine->GetWorldContexts())
					{
						if (Context.WorldType == EWorldType::Game && Context.World() != nullptr)
						{
							World = Context.World();
							WeakWorld = World;
							break;
						}
					}
				}
				UMwUiSubsystem* Ui = World ? UMwUiSubsystem::Get(World) : nullptr;
				UMwGameInstance* Game = World ? World->GetGameInstance<UMwGameInstance>() : nullptr;
				UMwWorldState* State = Game ? Game->GetSubsystem<UMwWorldState>() : nullptr;
				auto Finish = [&](bool bOk) -> bool
				{
					if (bOk) { UE_LOG(LogMw, Display, TEXT("train_input_test: PASS")); }
					else { UE_LOG(LogMw, Error, TEXT("train_input_test: FAIL %s"), *S->Failed); }
					if (bQuit && World) { GEngine->Exec(World, TEXT("quit")); }
					return false;
				};
				auto Fail = [&](const FString& Why) -> bool
				{
					S->Failed = FString::Printf(TEXT("step %d: %s"), S->Step, *Why);
					return Finish(false);
				};
				if (Ui == nullptr || State == nullptr || !Game->Content.IsValid())
				{
					// The frames of the travel of a load have no game world yet.
					if (S->Step == 14 && ++S->Wait > -1200) { S->Wait -= 2; return true; }
					return Fail(TEXT("no world, ui or content"));
				}
				if (S->Wait > 0) { --S->Wait; return true; }
				const TSharedPtr<FMwUiDialogueWindow> Dialogue = Ui->DialogueWindow();
				const bool bDialogue = Dialogue.IsValid() && Dialogue->IsOpen();
				const bool bTraining = Ui->TrainingWindowWidget().IsValid() && Ui->IsWindowOpen(Ui->TrainingWindowWidget());
				auto Talk = [&]() -> bool
				{
					FMwLookTarget Target;
					for (TObjectIterator<UMwActorColliderComponent> It; It; ++It)
					{
						if (It->GetWorld() == World && It->BaseId.Equals(Id, ESearchCase::IgnoreCase)) { Target.Actor = *It; break; }
					}
					FString Message;
					return !Target.IsEmpty() && MwActivate(World, Target, Message);
				};
				auto Next = [&](int32 Frames) -> bool { ++S->Step; S->Wait = Frames; return true; };
				switch (S->Step)
				{
				case 0: case 6:
					if (S->Step == 6)
					{
						State->Remove(TEXT("gold_001"), State->Count(TEXT("gold_001")));
					}
					else
					{
						State->Give(TEXT("gold_001"), 1000);
					}
					if (!Talk()) { return Fail(TEXT("the talk did not open")); }
					UE_LOG(LogMw, Display, TEXT("train_input_test: talk with %s, gold %d"), *Id, State->Count(TEXT("gold_001")));
					return Next(30);
				case 1: case 7:
					if (!bDialogue) { return Fail(TEXT("no dialogue window")); }
					UE_LOG(LogMw, Display, TEXT("train_input_test: row 0 is '%s'"), *Dialogue->TopicAt(0));
					if (!Dialogue->TopicButtonCenter(0, S->Point)) { return Fail(TEXT("no Training row to click")); }
					TalkInputPointer(World, Dialogue->Widget(), S->Point, true);
					return Next(2);
				case 2: case 8:
					TalkInputPointer(World, Dialogue.IsValid() ? TSharedPtr<SWidget>(Dialogue->Widget()) : nullptr, S->Point, false);
					return Next(30);
				case 3: case 9:
				{
					if (!bTraining) { return Fail(TEXT("the click on Training opened no training window")); }
					FMwActorStats Trainer;
					State->ActorStats(*Game->Content, Id, Trainer);
					const TArray<int32> Skills = MwGrowth::TrainerSkills(Trainer);
					if (Skills.IsEmpty()) { return Fail(TEXT("the trainer has no skills")); }
					S->Skill = Skills[0];
					const bool bTrained = Ui->TrainSkill(S->Skill);
					UE_LOG(LogMw, Display, TEXT("train_input_test: step %d lesson of skill %d %s"), S->Step, S->Skill,
						bTrained ? TEXT("given") : TEXT("refused"));
					if (S->Step == 3 && !bTrained) { return Fail(TEXT("the first lesson was refused")); }
					if (S->Step == 9 && bTrained) { return Fail(TEXT("a lesson without gold was given")); }
					if (S->Step == 3) { S->SkillAfter = State->PlayerStats(Game->Content.Get()).Skills[S->Skill].Base; }
					return Next(30);
				}
				case 4:
					if (bDialogue || bTraining) { return Fail(TEXT("the lesson did not end the talk")); }
					UE_LOG(LogMw, Display, TEXT("train_input_test: after the lesson skill %d = %d, no window open"), S->Skill, S->SkillAfter);
					S->Step = 6;
					S->Wait = 30;
					return true;
				case 10:
					// Cancel: what the button of the training window calls.
					Ui->CloseTrainingWindow();
					return Next(30);
				case 11:
					if (!bDialogue) { return Fail(TEXT("Cancel closed the dialogue window too")); }
					if (!Dialogue->GoodbyeButtonCenter(S->Point)) { return Fail(TEXT("no Goodbye button")); }
					TalkInputPointer(World, Dialogue->Widget(), S->Point, true);
					return Next(2);
				case 12:
					TalkInputPointer(World, Dialogue.IsValid() ? TSharedPtr<SWidget>(Dialogue->Widget()) : nullptr, S->Point, false);
					return Next(30);
				case 13:
				{
					if (bDialogue) { return Fail(TEXT("the dialogue window stays open after a click on Goodbye")); }
					UE_LOG(LogMw, Display, TEXT("train_input_test: Goodbye after Cancel closed the dialogue window"));
					State->Give(TEXT("gold_001"), 123);
					State->PlayerReadBooks().Add(TEXT("bookskill_mercantile1"));
					S->GoldAfter = State->Count(TEXT("gold_001"));
					FString Message;
					if (!MwSaveGame::WriteSlot(World, TEXT("s42_train_check"), Message)) { return Fail(TEXT("save: ") + Message); }
					UE_LOG(LogMw, Display, TEXT("train_input_test: saved: %s"), *Message);
					// What the load must undo.
					State->MutablePlayerStats(Game->Content.Get()).Skills[S->Skill].Base = 1;
					State->Remove(TEXT("gold_001"), S->GoldAfter);
					State->PlayerReadBooks().Reset();
					if (!MwSaveGame::LoadSlot(World, TEXT("s42_train_check"), Message)) { return Fail(TEXT("load: ") + Message); }
					UE_LOG(LogMw, Display, TEXT("train_input_test: loaded: %s"), *Message);
					return Next(300);
				}
				case 14:
				{
					const int32 SkillNow = State->PlayerStats(Game->Content.Get()).Skills[S->Skill].Base;
					const int32 GoldNow = State->Count(TEXT("gold_001"));
					const bool bBook = State->PlayerReadBooks().Contains(TEXT("bookskill_mercantile1"));
					UE_LOG(LogMw, Display, TEXT("train_input_test: after the load skill %d = %d (saved %d), gold %d (saved %d), book %d"),
						S->Skill, SkillNow, S->SkillAfter, GoldNow, S->GoldAfter, bBook ? 1 : 0);
					if (SkillNow != S->SkillAfter || GoldNow != S->GoldAfter || !bBook) { return Fail(TEXT("the load did not bring the state back")); }
					return Finish(true);
				}
				default:
					return Fail(TEXT("unknown step"));
				}
			}));
		}, TEXT("mw.train_input_test"), 1800, 0);
	}));

/* mw.trade_input_test barter|travel <npc id> [quit] (runtime step 43): the trade with the mouse of the player where a
   click matters, as mw.train_input_test does for training.
   barter: talk, a real click on the Barter row, a real click on a good of the merchant, Offer (what the button calls);
   the good is the player's and the gold moved. Then the barter window again: a good chosen and Cancel - nothing moves,
   the inventory beside it closes, and a real click on Goodbye closes the dialogue. Then a save and a load of slot
   s43_trade_check: the good, the gold and the pool of the merchant come back.
   travel: talk, a real click on the Travel row, the first row the player can pay for; the player stands in the new
   cell near the destination, the gold went down and the clock went on. Then a save and a load of slot
   s43_travel_check: the gold and the place come back. PASS or FAIL per step and at the end. */
static FAutoConsoleCommandWithWorldAndArgs GMwTradeInputTest(
	TEXT("mw.trade_input_test"),
	TEXT("mw.trade_input_test barter|travel <npc id> [quit]: the barter or the travel service with real clicks, then a save and a load"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		FString Mode;
		FString Id;
		bool bQuit = false;
		for (const FString& Arg : Args)
		{
			if (Arg.Equals(TEXT("quit"), ESearchCase::IgnoreCase)) { bQuit = true; }
			else if (Mode.IsEmpty()) { Mode = Arg.ToLower(); }
			else if (!Arg.StartsWith(TEXT("after="))) { Id = Arg.Replace(TEXT("_"), TEXT(" ")); }
		}
		const bool bTravel = Mode == TEXT("travel");
		MwWhenWorldReady([Id, bQuit, bTravel](UWorld* StartWorld)
		{
			struct FState
			{
				int32 Step = 0;
				int32 Wait = 0;
				int32 Row = -1;
				FString Good;
				int32 GoodBefore = 0;
				int32 GoldBefore = 0;
				int32 GoldAfter = 0;
				int32 GoodAfter = 0;
				int32 PoolAfter = 0;
				double HoursBefore = 0.0;
				FVector DestMw = FVector::ZeroVector;
				FString Failed;
				FVector2D Point = FVector2D::ZeroVector;
			};
			TSharedRef<FState> S = MakeShared<FState>();
			TWeakObjectPtr<UWorld> WeakWorld = StartWorld;
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([S, Id, bQuit, bTravel, WeakWorld](float) mutable -> bool
			{
				UWorld* World = WeakWorld.Get();
				// A trip and a load travel to another map: the test follows the game world.
				if (World == nullptr && GEngine != nullptr)
				{
					for (const FWorldContext& Context : GEngine->GetWorldContexts())
					{
						if (Context.WorldType == EWorldType::Game && Context.World() != nullptr)
						{
							World = Context.World();
							WeakWorld = World;
							break;
						}
					}
				}
				UMwUiSubsystem* Ui = World ? UMwUiSubsystem::Get(World) : nullptr;
				UMwGameInstance* Game = World ? World->GetGameInstance<UMwGameInstance>() : nullptr;
				UMwWorldState* State = Game ? Game->GetSubsystem<UMwWorldState>() : nullptr;
				const TCHAR* Name = bTravel ? TEXT("trade_input_test travel") : TEXT("trade_input_test barter");
				auto Finish = [&](bool bOk) -> bool
				{
					if (bOk) { UE_LOG(LogMw, Display, TEXT("%s: PASS"), Name); }
					else { UE_LOG(LogMw, Error, TEXT("%s: FAIL %s"), Name, *S->Failed); }
					if (bQuit && World) { GEngine->Exec(World, TEXT("quit")); }
					return false;
				};
				auto Fail = [&](const FString& Why) -> bool
				{
					S->Failed = FString::Printf(TEXT("step %d: %s"), S->Step, *Why);
					return Finish(false);
				};
				if (Ui == nullptr || State == nullptr || Game == nullptr || !Game->Content.IsValid())
				{
					// The frames of a map change have no game world yet.
					if (S->Wait > -1200) { --S->Wait; return true; }
					return Fail(TEXT("no world, ui or content"));
				}
				if (S->Wait > 0) { --S->Wait; return true; }
				S->Wait = 0;
				const FMwContent& Content = *Game->Content;
				const TSharedPtr<FMwUiDialogueWindow> Dialogue = Ui->DialogueWindow();
				const bool bDialogue = Dialogue.IsValid() && Dialogue->IsOpen();
				const bool bBarter = Ui->BarterWindowWidget().IsValid() && Ui->IsWindowOpen(Ui->BarterWindowWidget());
				const bool bTravelOpen = Ui->TravelWindowWidget().IsValid() && Ui->IsWindowOpen(Ui->TravelWindowWidget());
				auto Talk = [&]() -> bool
				{
					FMwLookTarget Target;
					for (TObjectIterator<UMwActorColliderComponent> It; It; ++It)
					{
						if (It->GetWorld() == World && It->BaseId.Equals(Id, ESearchCase::IgnoreCase)) { Target.Actor = *It; break; }
					}
					FString Message;
					return !Target.IsEmpty() && MwActivate(World, Target, Message);
				};
				auto Next = [&](int32 Frames) -> bool { ++S->Step; S->Wait = Frames; return true; };
				auto PlayerMw = [&]() -> FVector
				{
					APlayerController* PC = World->GetFirstPlayerController();
					return PC && PC->GetPawn() ? MwCoords::ToMwPosition(PC->GetPawn()->GetActorLocation()) : FVector::ZeroVector;
				};
				const FString ServiceTitle = bTravel ? Content.GmstText(TEXT("sTravel"), TEXT("Travel")) : Content.GmstText(TEXT("sBarter"), TEXT("Barter"));
				switch (S->Step)
				{
				case 0:
					State->Give(TEXT("gold_001"), 1000);
					if (!Talk()) { return Fail(TEXT("the talk did not open (is the NPC in the cell?)")); }
					UE_LOG(LogMw, Display, TEXT("%s: talk with %s, gold %d"), Name, *Id, State->Count(TEXT("gold_001")));
					return Next(30);
				case 1: case 10:
				{
					if (!bDialogue) { return Fail(TEXT("no dialogue window")); }
					int32 Row = INDEX_NONE;
					for (int32 I = 0; I < Dialogue->TopicCount(); ++I)
					{
						if (Dialogue->TopicAt(I) == ServiceTitle) { Row = I; break; }
					}
					if (Row == INDEX_NONE || !Dialogue->TopicButtonCenter(Row, S->Point)) { return Fail(TEXT("no service row ") + ServiceTitle); }
					UE_LOG(LogMw, Display, TEXT("%s: click on row %d '%s'"), Name, Row, *ServiceTitle);
					TalkInputPointer(World, Dialogue->Widget(), S->Point, true);
					return Next(2);
				}
				case 2: case 11:
					TalkInputPointer(World, Dialogue.IsValid() ? TSharedPtr<SWidget>(Dialogue->Widget()) : nullptr, S->Point, false);
					return Next(30);
				default:
					break;
				}
				if (bTravel)
				{
					switch (S->Step)
					{
					case 3:
					{
						if (!bTravelOpen) { return Fail(TEXT("the click on Travel opened no travel window")); }
						const FMwEsmNpc* Npc = Content.Npcs.Find(Id.ToLower());
						if (Npc == nullptr || Npc->Destinations.IsEmpty()) { return Fail(TEXT("no destinations")); }
						S->Row = 0;
						S->DestMw = Npc->Destinations[0].PosMw;
						S->GoldBefore = State->Count(TEXT("gold_001"));
						S->HoursBefore = State->GameHoursTotal();
						// What a click on the row calls.
						if (!Ui->TravelTo(S->Row)) { return Fail(TEXT("the trip was refused")); }
						UE_LOG(LogMw, Display, TEXT("%s: trip of row 0 to %.0f,%.0f taken"), Name, S->DestMw.X, S->DestMw.Y);
						return Next(600);
					}
					case 4:
					{
						const FVector At = PlayerMw();
						const double Dist = FVector::Dist2D(At, S->DestMw);
						S->GoldAfter = State->Count(TEXT("gold_001"));
						UE_LOG(LogMw, Display, TEXT("%s: after the trip at %.0f,%.0f,%.0f (%.0f from the destination), gold %d -> %d, hours %.2f -> %.2f, dialogue %d"),
							Name, At.X, At.Y, At.Z, Dist, S->GoldBefore, S->GoldAfter, S->HoursBefore, State->GameHoursTotal(), bDialogue ? 1 : 0);
						if (Dist > 1000.0) { return Fail(TEXT("the player is not at the destination")); }
						if (S->GoldAfter >= S->GoldBefore) { return Fail(TEXT("no gold was paid")); }
						if (State->GameHoursTotal() <= S->HoursBefore) { return Fail(TEXT("the clock did not go on")); }
						if (bDialogue || bTravelOpen) { return Fail(TEXT("a window stayed open after the trip")); }
						FString Message;
						if (!MwSaveGame::WriteSlot(World, TEXT("s43_travel_check"), Message)) { return Fail(TEXT("save: ") + Message); }
						State->Remove(TEXT("gold_001"), S->GoldAfter);
						if (!MwSaveGame::LoadSlot(World, TEXT("s43_travel_check"), Message)) { return Fail(TEXT("load: ") + Message); }
						UE_LOG(LogMw, Display, TEXT("%s: saved and loaded"), Name);
						return Next(600);
					}
					case 5:
					{
						const FVector At = PlayerMw();
						UE_LOG(LogMw, Display, TEXT("%s: after the load at %.0f,%.0f, gold %d (saved %d)"), Name, At.X, At.Y,
							State->Count(TEXT("gold_001")), S->GoldAfter);
						if (State->Count(TEXT("gold_001")) != S->GoldAfter) { return Fail(TEXT("the load did not bring the gold back")); }
						if (FVector::Dist2D(At, S->DestMw) > 1000.0) { return Fail(TEXT("the load did not bring the place back")); }
						return Finish(true);
					}
					default:
						return Fail(TEXT("unknown step"));
					}
				}
				switch (S->Step)
				{
				case 3:
				{
					if (!bBarter) { return Fail(TEXT("the click on Barter opened no barter window")); }
					S->Good = Ui->BarterFirstGood();
					if (S->Good.IsEmpty() || !Ui->BarterGoodCenter(S->Good, S->Point)) { return Fail(TEXT("no good to click")); }
					S->GoodBefore = State->Count(S->Good);
					S->GoldBefore = State->Count(TEXT("gold_001"));
					UE_LOG(LogMw, Display, TEXT("%s: click on the good %s"), Name, *S->Good);
					TalkInputPointer(World, Ui->BarterWindowWidget(), S->Point, true);
					return Next(2);
				}
				case 4:
					TalkInputPointer(World, Ui->BarterWindowWidget(), S->Point, false);
					return Next(30);
				case 5:
				{
					if (Ui->CountWindowWidget().IsValid() && Ui->IsWindowOpen(Ui->CountWindowWidget()))
					{
						UE_LOG(LogMw, Display, TEXT("%s: the count window asked, OK"), Name);
						Ui->CountWindowOk();
					}
					const int32 Balance = Ui->BarterBalance();
					if (Balance >= 0) { return Fail(FString::Printf(TEXT("the click chose nothing to buy (balance %d)"), Balance)); }
					const int32 Pool = State->MerchantGold(Content, Id);
					// What the Offer button calls; the offer of the merchant itself is taken at any roll.
					if (!Ui->BarterOffer(50)) { return Fail(TEXT("the offer was refused")); }
					S->GoodAfter = State->Count(S->Good);
					S->GoldAfter = State->Count(TEXT("gold_001"));
					S->PoolAfter = State->MerchantGold(Content, Id);
					UE_LOG(LogMw, Display, TEXT("%s: bought %s: %d -> %d, gold %d -> %d (balance %d), pool %d -> %d"), Name, *S->Good,
						S->GoodBefore, S->GoodAfter, S->GoldBefore, S->GoldAfter, Balance, Pool, S->PoolAfter);
					if (S->GoodAfter <= S->GoodBefore) { return Fail(TEXT("the good is not the player's")); }
					if (S->GoldAfter != S->GoldBefore + Balance || S->PoolAfter != Pool - Balance) { return Fail(TEXT("the gold did not add up")); }
					return Next(30);
				}
				case 6:
				{
					if (bBarter) { return Fail(TEXT("the barter window stayed open after the deal")); }
					if (!bDialogue) { return Fail(TEXT("the deal closed the conversation")); }
					// Cancel: a good chosen, then what the Cancel button calls.
					if (!Ui->OpenBarterWindow(Id, 50)) { return Fail(TEXT("the barter window did not open again")); }
					const FString Good = Ui->BarterFirstGood();
					Ui->BarterBuy(Good, 1);
					Ui->CloseBarterWindow();
					return Next(30);
				}
				case 7:
				{
					if (bBarter || Ui->IsInventoryOpen()) { return Fail(TEXT("Cancel left a trade window open")); }
					if (State->Count(S->Good) != S->GoodAfter || State->Count(TEXT("gold_001")) != S->GoldAfter) { return Fail(TEXT("Cancel moved something")); }
					if (!bDialogue || !Dialogue->GoodbyeButtonCenter(S->Point)) { return Fail(TEXT("no Goodbye button after Cancel")); }
					TalkInputPointer(World, Dialogue->Widget(), S->Point, true);
					return Next(2);
				}
				case 8:
					TalkInputPointer(World, Dialogue.IsValid() ? TSharedPtr<SWidget>(Dialogue->Widget()) : nullptr, S->Point, false);
					return Next(30);
				case 9:
				{
					if (bDialogue) { return Fail(TEXT("the dialogue window stays open after a click on Goodbye")); }
					FString Message;
					if (!MwSaveGame::WriteSlot(World, TEXT("s43_trade_check"), Message)) { return Fail(TEXT("save: ") + Message); }
					State->Remove(S->Good, State->Count(S->Good));
					State->Remove(TEXT("gold_001"), S->GoldAfter);
					State->SetMerchantGold(Content, Id, 1);
					if (!MwSaveGame::LoadSlot(World, TEXT("s43_trade_check"), Message)) { return Fail(TEXT("load: ") + Message); }
					UE_LOG(LogMw, Display, TEXT("%s: saved and loaded"), Name);
					S->Step = 12;
					S->Wait = 300;
					return true;
				}
				case 12:
				{
					UE_LOG(LogMw, Display, TEXT("%s: after the load %s %d (saved %d), gold %d (saved %d), pool %d (saved %d)"), Name, *S->Good,
						State->Count(S->Good), S->GoodAfter, State->Count(TEXT("gold_001")), S->GoldAfter, State->MerchantGold(Content, Id), S->PoolAfter);
					if (State->Count(S->Good) != S->GoodAfter || State->Count(TEXT("gold_001")) != S->GoldAfter
						|| State->MerchantGold(Content, Id) != S->PoolAfter)
					{
						return Fail(TEXT("the load did not bring the state back"));
					}
					return Finish(true);
				}
				default:
					return Fail(TEXT("unknown step"));
				}
			}));
		}, TEXT("mw.trade_input_test"), 1800, 0);
	}));

namespace
{
	FString SaveProbeCell(const AMwGameMode& Mode, const UMwWorldSubsystem& Loader, const FVector& Position)
	{
		if (Mode.CellTarget().Kind == EMwCellKind::Interior)
		{
			return Loader.DialogueCellName(Mode.CellTarget().File);
		}
		const FIntPoint Grid = MwCoords::GridOf(MwCoords::ToMwPosition(Position));
		return FString::Printf(TEXT("%d,%d"), Grid.X, Grid.Y);
	}

	void RunDoorSaveProbe(UWorld* World)
	{
		const FString Slot = TEXT("c4_probe_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		const auto Finish = [Slot](const FString& Error)
		{
			IFileManager::Get().Delete(*MwSaveGame::SlotPath(Slot), false, true);
			if (!Error.IsEmpty())
			{
				UE_LOG(LogMw, Error, TEXT("door_save: FAIL %s"), *Error);
			}
			FPlatformMisc::RequestExitWithStatus(false, Error.IsEmpty() ? 0 : 1);
		};

		UMwGameInstance* Game = World->GetGameInstance<UMwGameInstance>();
		const AMwGameMode* Mode = World->GetAuthGameMode<AMwGameMode>();
		const UMwWorldSubsystem* Loader = World->GetSubsystem<UMwWorldSubsystem>();
		const APlayerController* Controller = World->GetFirstPlayerController();
		const APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
		if (!Game || !Mode || !Loader || !Pawn)
		{
			Finish(TEXT("missing initial scene state"));
			return;
		}

		FVector Position = Pawn->GetActorLocation();
		if (Mode->CellTarget().Kind == EMwCellKind::Interior)
		{
			const AMwCell* Interior = Loader->FindInterior(Mode->CellTarget().File);
			if (!Interior)
			{
				Finish(TEXT("active interior is missing"));
				return;
			}
			Position -= Interior->PlacementOffset;
		}
		const FString Cell = SaveProbeCell(*Mode, *Loader, Position);
		const double Yaw = Pawn->GetActorRotation().Yaw;
		FString Message;
		if (!MwSaveGame::WriteSlot(World, Slot, Message))
		{
			Finish(TEXT("write slot: ") + Message);
			return;
		}

		const MwSaveGame::FSlotCheck Check = MwSaveGame::CheckSlot(World, Slot);
		const MwSave::FPlayerSection& Saved = Check.Snapshot.Player;
		const FVector ExpectedMw = MwCoords::ToMwPosition(Position);
		if (Check.Result != MwSaveGame::ESlotCheck::Ok
			|| !Saved.CellKey.Equals(Cell, ESearchCase::IgnoreCase) || !Saved.Pos.Equals(ExpectedMw, 1.0))
		{
			Finish(FString::Printf(TEXT("snapshot expected cell=%s pos=%s, got cell=%s pos=%s"), *Cell,
				*ExpectedMw.ToString(), *Saved.CellKey, *Saved.Pos.ToString()));
			return;
		}
		if (!MwSaveGame::LoadSlot(World, Slot, Message))
		{
			Finish(TEXT("load slot: ") + Message);
			return;
		}

		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([
			Instance = TWeakObjectPtr<UMwGameInstance>(Game), Previous = TWeakObjectPtr<UWorld>(World),
			Deadline = FPlatformTime::Seconds() + 180.0, Position, Yaw, Cell, Finish, SettledFrames = 0](float) mutable
		{
			if (!Instance.IsValid() || FPlatformTime::Seconds() >= Deadline)
			{
				Finish(TEXT("loaded world did not become ready"));
				return false;
			}
			UWorld* Loaded = Instance->GetWorld();
			const AMwGameMode* Mode = Loaded ? Loaded->GetAuthGameMode<AMwGameMode>() : nullptr;
			if (!Mode || Loaded == Previous.Get() || !Mode->IsSceneReady() || ++SettledFrames < 30)
			{
				return true;
			}
			const APlayerController* Controller = Loaded->GetFirstPlayerController();
			const APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
			const UMwWorldSubsystem* Loader = Loaded->GetSubsystem<UMwWorldSubsystem>();
			if (!Pawn || !Loader)
			{
				Finish(TEXT("missing loaded scene state"));
				return false;
			}
			const FVector At = Pawn->GetActorLocation();
			const FString LoadedCell = SaveProbeCell(*Mode, *Loader, At);
			const double XY = FVector::Dist2D(Position, At);
			const double Z = FMath::Abs(Position.Z - At.Z);
			const double DeltaYaw = FMath::Abs(FMath::FindDeltaAngleDegrees(Yaw, Pawn->GetActorRotation().Yaw));
			if (!Cell.Equals(LoadedCell, ESearchCase::IgnoreCase) || XY > 20.0 || Z > 160.0 || DeltaYaw > 2.0)
			{
				Finish(FString::Printf(TEXT("load expected %s, got %s, delta_xy=%.1f delta_z=%.1f delta_yaw=%.1f"),
					*Cell, *LoadedCell, XY, Z, DeltaYaw));
				return false;
			}
			UE_LOG(LogMw, Display, TEXT("door_save: PASS cell=%s delta_xy=%.1f delta_z=%.1f delta_yaw=%.1f"),
				*Cell, XY, Z, DeltaYaw);
			Finish(FString());
			return false;
		}));
	}
}

/* mw.door_timing <interior name> [n=<runs>] [in] [shot] [expect=0|1] [route=<a+out+b>] [rest=<hours>] [take=<refnum>] [savecheck] [quit] (runtime step 44): through the door of the cell the player stands in
   that leads to that interior (a part of its name: -ExecCmds splits on commas), and back out through a door of the interior that leads outside, n times (5 by
   default). Every transition logs its "door timing" line (UMwGameInstance::DoorTimingShown); at the end the summary
   of MwOneWorld::Summary. Spaces of the name may be written as underscores. A route step may carry an authored landing
   point as a suffix: <destination>@<authored-landing-x>:<authored-landing-y> (e.g. out@148997:27500); the door is then
   picked among those within 16 TES units of the point, and several such doors fail as ambiguous. */
static FAutoConsoleCommandWithWorldAndArgs GMwDoorTiming(
	TEXT("mw.door_timing"),
	TEXT("mw.door_timing <interior name> [n=<runs>] [in] [shot] [expect=0|1] [route=<a+out+b>] [rest=<hours>] [take=<refnum>] [savecheck] [quest=<id>] [quit]: time doors, check saves, or run a quest after the last door; a route step may end in @<x>:<y> to pick the door landing near that authored point"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		FString Name;
		FString RouteText;
		FString Quest;
		int32 RestHours = 0;
		uint32 TakeRef = 0;
		int32 Runs = 5;
		int32 ExpectedOneWorld = INDEX_NONE;
		bool bEnterOnly = false;
		bool bShot = false;
		bool bSaveCheck = false;
		bool bQuit = false;
		for (const FString& Arg : Args)
		{
			if (Arg.Equals(TEXT("quit"), ESearchCase::IgnoreCase)) { bQuit = true; }
			else if (Arg.Equals(TEXT("in"), ESearchCase::IgnoreCase)) { bEnterOnly = true; }
			else if (Arg.Equals(TEXT("savecheck"), ESearchCase::IgnoreCase)) { bSaveCheck = true; }
			else if (Arg.Equals(TEXT("shot"), ESearchCase::IgnoreCase)) { bShot = true; }
			else if (FParse::Value(*Arg, TEXT("n="), Runs) || FParse::Value(*Arg, TEXT("expect="), ExpectedOneWorld)
				|| FParse::Value(*Arg, TEXT("route="), RouteText) || FParse::Value(*Arg, TEXT("rest="), RestHours)
				|| FParse::Value(*Arg, TEXT("take="), TakeRef) || FParse::Value(*Arg, TEXT("quest="), Quest)) {}
			else if (!Arg.StartsWith(TEXT("after="))) { Name += (Name.IsEmpty() ? TEXT("") : TEXT(" ")) + Arg.Replace(TEXT("_"), TEXT(" ")); }
		}
		TArray<FString> Route;
		RouteText.ParseIntoArray(Route, TEXT("+"), true);
		for (FString& Step : Route) { Step.ReplaceInline(TEXT("_"), TEXT(" ")); }
		const int32 Transitions = !Route.IsEmpty() ? Route.Num() : (bEnterOnly ? 1 : FMath::Clamp(Runs, 1, 1000) * 2);
		MwWhenWorldReady([Name, Route, Quest, RestHours, TakeRef, Transitions, ExpectedOneWorld, bShot, bSaveCheck, bQuit](UWorld* StartWorld)
		{
			struct FState
			{
				int32 Done = 0;
				int32 RecoveriesBefore = INDEX_NONE;
				int32 Wait = 120;
				bool bInside = false;
				bool bInFlight = false;
				bool bShotRequested = false;
				bool bRestStarted = false;
				FString TakenCell;
				int32 Frames = 0;
			};
			TSharedRef<FState> S = MakeShared<FState>();
			// Start from the cell the world loaded in, so a route can begin inside (route=out from a loaded interior).
			{
				const AMwGameMode* Mode = StartWorld->GetAuthGameMode<AMwGameMode>();
				S->bInside = Mode && Mode->CellTarget().Kind == EMwCellKind::Interior;
			}
			if (UMwGameInstance* Game = StartWorld->GetGameInstance<UMwGameInstance>())
			{
				Game->DoorRuns.Reset();
			}
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([S, Name, Route, Quest, RestHours, TakeRef, Transitions, ExpectedOneWorld, bShot, bSaveCheck, bQuit, InitialWorld = TWeakObjectPtr<UWorld>(StartWorld)](float) -> bool
			{
				UWorld* World = nullptr;
				if (GEngine != nullptr)
				{
					for (const FWorldContext& Context : GEngine->GetWorldContexts())
					{
						if (Context.WorldType == EWorldType::Game && Context.World() != nullptr)
						{
							World = Context.World();
							break;
						}
					}
				}
				UMwGameInstance* Game = World ? World->GetGameInstance<UMwGameInstance>() : nullptr;
				UMwUiSubsystem* Ui = World ? UMwUiSubsystem::Get(World) : nullptr;
				auto Finish = [&](const FString& Why) -> bool
				{
					if (!Why.IsEmpty()) { UE_LOG(LogMw, Error, TEXT("door_timing: FAIL %s"), *Why); }
					if (Game)
					{
						for (const FString& Line : MwOneWorld::Summary(Game->DoorRuns))
						{
							UE_LOG(LogMw, Display, TEXT("%s"), *Line);
						}
					}
					UE_LOG(LogMw, Display, TEXT("door_timing: done %d transitions"), S->Done);
					if (bQuit && World)
					{
						if (Why.IsEmpty()) { GEngine->Exec(World, TEXT("quit")); }
						else { FPlatformMisc::RequestExitWithStatus(false, 1); }
					}
					return false;
				};
				if (++S->Frames > 60 * 600) { return Finish(TEXT("timeout")); }
				if (Game == nullptr || Ui == nullptr) { return true; }
				// A transition is over when the loading screen is off and the timing was logged.
				if (S->bInFlight)
				{
					if (Game->bDoorTimingActive || Ui->bLoadingVisible()) { return true; }
					if (Game->DoorRuns.Num() <= S->Done) { return Finish(TEXT("missing door timing")); }
					const FMwDoorTiming& Timing = Game->DoorRuns.Last();
					if (ExpectedOneWorld != INDEX_NONE
						&& (Timing.bOneWorld != (ExpectedOneWorld != 0)
							|| (World == InitialWorld.Get()) != (ExpectedOneWorld != 0)))
					{
						return Finish(TEXT("entry took the wrong travel path"));
					}
					S->bInFlight = false;
					const AMwGameMode* Mode = World ? World->GetAuthGameMode<AMwGameMode>() : nullptr;
					S->bInside = Mode && Mode->CellTarget().Kind == EMwCellKind::Interior;
					++S->Done;
					if (S->Done == 5 || S->Done == 10)
					{
						const UMwWorldSubsystem* Loader = World ? World->GetSubsystem<UMwWorldSubsystem>() : nullptr;
						UE_LOG(LogMw, Display, TEXT("door_timing mem transitions=%d %s"), S->Done, Loader ? *Loader->MemLineString() : TEXT("no loader"));
					}
					S->Wait = 60;
				}
				if (S->Wait > 0) { --S->Wait; return true; }
				if (TakeRef != 0 && S->bInside && S->Done == 1 && S->TakenCell.IsEmpty())
				{
					const AMwGameMode* Mode = World->GetAuthGameMode<AMwGameMode>();
					const UMwWorldSubsystem* Loader = World->GetSubsystem<UMwWorldSubsystem>();
					const AMwCell* Cell = Mode && Loader ? Loader->FindInterior(Mode->CellTarget().File) : nullptr;
					TArray<UMwActivatableComponent*> Items;
					if (Cell) { Cell->GetComponents(Items); }
					for (UMwActivatableComponent* Item : Items)
					{
						if (Item->RefNum != TakeRef) { continue; }
						const FString ItemCell = Item->CellKey;
						FMwLookTarget Look;
						Look.Activatable = Item;
						FString Message;
						if (!MwActivate(World, Look, Message)) { return Finish(TEXT("taking probe item failed")); }
						S->TakenCell = ItemCell;
						UE_LOG(LogMw, Display, TEXT("door_timing: took ref=%u cell=%s"), TakeRef, *S->TakenCell);
						break;
					}
					if (S->TakenCell.IsEmpty()) { return Finish(TEXT("probe item absent on first entry")); }
				}
				if (S->Done >= Transitions)
				{
					if (TakeRef != 0 && !S->bShotRequested)
					{
						const AMwGameMode* Mode = World->GetAuthGameMode<AMwGameMode>();
						const UMwWorldSubsystem* Loader = World->GetSubsystem<UMwWorldSubsystem>();
						const AMwCell* Cell = Mode && Loader && S->bInside ? Loader->FindInterior(Mode->CellTarget().File) : nullptr;
						const UMwWorldState* State = UMwWorldState::Get(World);
						TArray<UMwActivatableComponent*> Items;
						if (Cell) { Cell->GetComponents(Items); }
						if (!Cell || !State || Game->DoorRuns.Last().bCached
							|| !Loader->DialogueCellName(Cell->InteriorFile).Equals(S->TakenCell, ESearchCase::IgnoreCase)
							|| !State->IsTaken(S->TakenCell, TakeRef)
							|| Items.ContainsByPredicate([TakeRef](const UMwActivatableComponent* Item) { return Item->RefNum == TakeRef; }))
						{
							return Finish(TEXT("taken item probe failed on cold reentry"));
						}
						UE_LOG(LogMw, Display, TEXT("door_timing: taken ref=%u still absent after cold reentry"), TakeRef);
					}

					if (ExpectedOneWorld == 1 && S->bInside)
					{
						const APlayerController* PC = World->GetFirstPlayerController();
						const AMwWalkPawn* Walk = PC ? Cast<AMwWalkPawn>(PC->GetPawn()) : nullptr;
						const AMwGameMode* Mode = World->GetAuthGameMode<AMwGameMode>();
						const UMwWorldSubsystem* Loader = World->GetSubsystem<UMwWorldSubsystem>();
						const AMwCell* Cell = Mode && Loader ? Loader->FindInterior(Mode->CellTarget().File) : nullptr;
						if (!Walk || !Cell || Walk->GetRecoveries() != S->RecoveriesBefore
							|| (!Walk->GetCharacterMovement()->IsMovingOnGround() && !Walk->GetCharacterMovement()->IsSwimming())
							|| !Cell->GetComponentsBoundingBox(true).ExpandBy(50.0).IsInsideOrOn(Walk->GetActorLocation()))
						{
							return Finish(TEXT("walking pawn did not stay on the destination floor"));
						}
					}
					if (!Quest.IsEmpty())
					{
						UE_LOG(LogMw, Display, TEXT("door_timing: starting quest %s after %d transitions"), *Quest, S->Done);
						const TArray<FString> QuestArgs = { Quest, TEXT("quit") };
						MwQuestRun::Start(QuestArgs, false);
						return false;
					}
					if (bSaveCheck)
					{
						RunDoorSaveProbe(World);
						return false;
					}
					if (bShot && !S->bShotRequested)
					{
						const FString Folder = FMwCachePaths::FromCommandLine(FCommandLine::Get()).Root / TEXT("reports/s44");
						IFileManager::Get().MakeDirectory(*Folder, true);
						const FString File = Folder / (S->bInside ? (Game->DoorRuns.Last().bOneWorld ? TEXT("inside.png") : TEXT("inside-map.png")) : FString::Printf(TEXT("outside_after%d.png"), S->Done / 2));
						FScreenshotRequest::RequestScreenshot(File, false, false);
						UE_LOG(LogMw, Display, TEXT("door_timing: shot %s"), *File);
						S->bShotRequested = true;
						S->Wait = 30;
						return true;
					}
					return Finish(FString());
				}
				if (S->bInside && RestHours > 0 && !S->bRestStarted)
				{
					S->bRestStarted = true;
					if (!Ui->StartRest(RestHours, false)) { return Finish(TEXT("rest refused")); }
				}
				if (Ui->IsResting()) { return true; }
				FString Next = Route.IsEmpty() ? Name : Route[S->Done];
				// A step may carry an authored landing point after '@': <destination>@<x>:<y> in TES units.
				FString NamePart = Next;
				bool bHasLanding = false;
				FVector2D Landing = FVector2D::ZeroVector;
				if (const int32 At = Next.Find(TEXT("@"), ESearchCase::IgnoreCase, ESearchDir::FromEnd); At != INDEX_NONE)
				{
					NamePart = Next.Left(At);
					const FString LandingText = Next.Mid(At + 1);
					TArray<FString> Parts;
					LandingText.ParseIntoArray(Parts, TEXT(":"), false);
					if (NamePart.TrimStart().TrimEnd().IsEmpty())
					{
						return Finish(*FString::Printf(TEXT("invalid route landing coordinates '%s'"), *LandingText));
					}
					if (Parts.Num() != 2 || !Parts[0].IsNumeric() || !Parts[1].IsNumeric())
					{
						return Finish(*FString::Printf(TEXT("invalid route landing coordinates '%s'"), *LandingText));
					}
					const double LandingX = FCString::Atod(*Parts[0]);
					const double LandingY = FCString::Atod(*Parts[1]);
					if (!FMath::IsFinite(LandingX) || !FMath::IsFinite(LandingY))
					{
						return Finish(*FString::Printf(TEXT("invalid route landing coordinates '%s'"), *LandingText));
					}
					bHasLanding = true;
					Landing = FVector2D(LandingX, LandingY);
				}
				const bool bGoOut = Route.IsEmpty() ? S->bInside : NamePart.Equals(TEXT("out"), ESearchCase::IgnoreCase);
				const UMwDoorComponent* Door = nullptr;
				int32 LandingMatches = 0;
				for (TObjectIterator<UMwDoorComponent> It; It; ++It)
				{
					const AMwCell* Cell = Cast<AMwCell>(It->GetOwner());
					if (It->GetWorld() != World || It->bSwing || !Cell || Cell->IsHidden()
						|| S->bInside != !Cell->InteriorFile.IsEmpty())
					{
						continue;
					}
					const bool bMatch = bGoOut ? It->Door.Cell.IsEmpty() : It->Door.Cell.Contains(NamePart, ESearchCase::IgnoreCase);
					if (!bMatch) { continue; }
					if (bHasLanding)
					{
						if (FVector2D::Distance(FVector2D(It->Door.Pos), Landing) > 16.0) { continue; }
						++LandingMatches;
						Door = *It;
					}
					else
					{
						Door = *It;
						break;
					}
				}
				if (bHasLanding && LandingMatches > 1)
				{
					return Finish(*FString::Printf(TEXT("ambiguous route landing '%s': %d doors within 16 units"), *Next, LandingMatches));
				}
				if (Door == nullptr) { return Finish(bGoOut ? TEXT("no door leads outside") : TEXT("no door leads to ") + NamePart); }
				if (S->Done == 0 && ExpectedOneWorld == 1)
				{
					const APlayerController* PC = World->GetFirstPlayerController();
					const AMwWalkPawn* Walk = PC ? Cast<AMwWalkPawn>(PC->GetPawn()) : nullptr;
					S->RecoveriesBefore = Walk ? Walk->GetRecoveries() : INDEX_NONE;
				}
				if (!MwUseDoor(World, Door)) { return Finish(TEXT("the door did not open")); }
				S->bInFlight = true;
				return true;
			}));
		}, TEXT("mw.door_timing"), 1800, MwAfterArg(Args));
	}));


static FAutoConsoleCommandWithWorldAndArgs GMwDoorHoldProbe(
	TEXT("mw.door_hold_probe"),
	TEXT("mw.door_hold_probe [space|release|hold] [quit]: test the walking input at Arrille's back door"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
	{
		const FString Probe = Args.IsEmpty() ? TEXT("hold") : Args[0];
		const bool bQuit = Args.Contains(TEXT("quit"));
		MwWhenWorldReady([Probe, bQuit](UWorld* InitialWorld)
		{
			struct FState
			{
				int32 Frames = 0;
				double Pressed = 0.0;
				double Contact = 0.0;
				double Released = 0.0;
				double StartX = 0.0;
				bool bSawProgress = false;
				bool bShot = false;
			};
			const TSharedRef<FState> State = MakeShared<FState>();
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([State, Probe, bQuit](float)
			{
				UWorld* World = GameWorld();
				AMwGameMode* Mode = World ? World->GetAuthGameMode<AMwGameMode>() : nullptr;
				APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
				AMwWalkPawn* Pawn = PC ? Cast<AMwWalkPawn>(PC->GetPawn()) : nullptr;
				auto Finish = [&](const TCHAR* Error)
				{
					TalkInputKey(EKeys::W, false);
					TalkInputKey(EKeys::SpaceBar, false);
					if (Error) { UE_LOG(LogMw, Error, TEXT("door_hold_probe: FAIL %s"), Error); }
					else { UE_LOG(LogMw, Display, TEXT("door_hold_probe: PASS %s"), *Probe); }
					if (bQuit) { FPlatformMisc::RequestExitWithStatus(Error != nullptr, Error ? 1 : 0); }
					return false;
				};
				FState& S = *State;
				if (++S.Frames > 480) { return Finish(TEXT("timeout")); }
				if (!Mode || !Pawn || !Mode->IsSceneReady()) { return true; }
				const double Now = FPlatformTime::Seconds();
				const UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
				const float Progress = Ui ? Ui->DoorHoldProgress() : 0.0f;
				S.bSawProgress |= Progress > 0.0f;
				if (S.Frames == 1)
				{
					// The back door's exterior return point, east of its leaf. Coordinates are from its DODT.
					FVector At = MwCoords::ToUePosition(FVector(-11670.0, -70101.546875, 316.3467));
					At.Z += Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2.0;
					Pawn->SetActorLocation(At, false, nullptr, ETeleportType::TeleportPhysics);
					PC->SetControlRotation(FRotator(0.0, 180.0, 0.0));
					S.StartX = At.X;
					return true;
				}
				if (S.Frames < 15) { return true; }
				if (!S.Pressed)
				{
					const UMwDoorComponent* Door = MwTraceDoor(World, Pawn->GetPawnViewLocation(), -FVector::ForwardVector, Pawn);
					if (!Door || Door->bSwing || !Door->Door.Cell.Contains(TEXT("Tradehouse"))) { return Finish(TEXT("wrong starting aim")); }
					TalkInputKey(Probe == TEXT("space") ? EKeys::SpaceBar : EKeys::W, true);
					S.Pressed = Now;
					return true;
				}
				if (Probe == TEXT("space")) { TalkInputKey(EKeys::SpaceBar, false); }
				if (Mode->CellTarget().Kind == EMwCellKind::Interior)
				{
					if (!Mode->CellTarget().Name.Contains(TEXT("Tradehouse"))) { return Finish(TEXT("wrong destination")); }
					if (Probe == TEXT("release")) { return Finish(TEXT("transition after release")); }
					if (Probe == TEXT("hold") && (!S.Contact || Now - S.Contact < 0.25 || !S.bSawProgress)) { return Finish(TEXT("early transition or no ring")); }
					if (Progress > 0.0f) { return Finish(TEXT("ring survived transition")); }
					return Finish(nullptr);
				}
				if (!S.Contact && S.StartX - Pawn->GetActorLocation().X > 15.0 && Pawn->GetVelocity().Size2D() < 4.0)
				{
					S.Contact = Now;
					UE_LOG(LogMw, Display, TEXT("door_hold_probe: contact"));
				}
				if (Probe == TEXT("release") && !S.Released && Progress >= 0.30f)
				{
					TalkInputKey(EKeys::W, false);
					S.Released = Now;
				}
				if (Probe == TEXT("hold") && !S.bShot && Progress >= 0.40f)
				{
					const FString Folder = FMwCachePaths::FromCommandLine(FCommandLine::Get()).Root / TEXT("reports/door-hold");
					IFileManager::Get().MakeDirectory(*Folder, true);
					if (!FParse::Param(FCommandLine::Get(), TEXT("MWDoorHoldProbeNoShot")))
					{
						FScreenshotRequest::RequestScreenshot(Folder / TEXT("hold-ring.png"), true, false);
					}
					S.bShot = true;
					UE_LOG(LogMw, Display, TEXT("door_hold_probe: ring progress=%.3f"), Progress);
				}
				if (S.Released && Now - S.Released >= 0.7)
				{
					return Finish(S.bSawProgress && Progress == 0.0f ? nullptr : TEXT("ring did not show and clear on release"));
				}
				if (Now - S.Pressed >= 4.0) { return Finish(TEXT("no expected transition")); }
				return true;
			}));
		}, TEXT("mw.door_hold_probe"), 1800, 10);
	}));
