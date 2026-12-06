#include "World/MwCellStreamer.h"
#include "Data/MwCoords.h"
#include "Data/MwRing.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "MwLog.h"
#include "RHI.h"
#include "RenderTimer.h"
#include "UObject/UObjectGlobals.h"
#include "World/MwWorldSubsystem.h"

static TAutoConsoleVariable<int32> CVarRingRadius(TEXT("mw.Ring.Radius"), -1, TEXT("Cells loaded around the player: 2 is 5x5; -1 takes the graphics preset (classic 2, remaster 3)"));
static TAutoConsoleVariable<int32> CVarKeepRadius(TEXT("mw.Ring.KeepRadius"), -1, TEXT("Cells beyond this are unloaded; -1 is mw.Ring.Radius + 1"));
static TAutoConsoleVariable<float> CVarHitchMs(TEXT("mw.HitchMs"), 50.f, TEXT("A frame longer than this is counted as a hitch, ms"));

// What the collector did, kept from the engine's own delegates (runtime step 20, portion 1): a garbage collection is
// the kind of frame that passes mw.HitchMs and the engine never says so in a warning. Both delegates run on the game
// thread, and the subsystem of the world registers them while it lives.
static double GGcStart = 0.0; // when the collection that is running began; 0 between collections
static double GGcMs = -1.0;   // ms of the last collection that finished
static double GGcEnd = 0.0;   // when it finished

bool UMwCellStreamer::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UMwCellStreamer::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UMwCellStreamer, STATGROUP_Tickables);
}

void UMwCellStreamer::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	GcPreHandle = FCoreUObjectDelegates::GetPreGarbageCollectDelegate().AddLambda([]()
	{
		GGcStart = FPlatformTime::Seconds();
	});
	GcPostHandle = FCoreUObjectDelegates::GetPostGarbageCollect().AddLambda([]()
	{
		GGcMs = FPlatformTime::ToMilliseconds(FPlatformTime::Seconds() - GGcStart);
		GGcEnd = FPlatformTime::Seconds();
		GGcStart = 0.0;
	});
}

void UMwCellStreamer::Deinitialize()
{
	FCoreUObjectDelegates::GetPreGarbageCollectDelegate().Remove(GcPreHandle);
	FCoreUObjectDelegates::GetPostGarbageCollect().Remove(GcPostHandle);
	GcPreHandle.Reset();
	GcPostHandle.Reset();
	Super::Deinitialize();
}

void UMwCellStreamer::Start(const TArray<FIntPoint>& InSceneCells, FIntPoint StartCell)
{
	SceneCells = TSet<FIntPoint>(InSceneCells);
	bStarted = true;
	SetCenter(StartCell);
}

void UMwCellStreamer::SetFollowPawn(bool bInFollow)
{
	bFollow = bInFollow;
	LastTick = 0.0;
	Hitches = 0;
}

void UMwCellStreamer::SetCenter(FIntPoint Cell)
{
	Center = Cell;
	UMwWorldSubsystem* Loader = GetWorld()->GetSubsystem<UMwWorldSubsystem>();
	for (const FIntPoint& Far : MwRing::Outside(Center, MwRing::KeepRadius(), Loader->LoadedOrPending()))
	{
		Loader->UnloadCell(Far);
	}
	for (const FIntPoint& Near : MwRing::Wanted(Center, MwRing::Radius(), SceneCells))
	{
		Loader->RequestCell(Near);
	}
	Loader->Prioritize(Center);
}

void UMwCellStreamer::Tick(float DeltaTime)
{
	if (!bStarted || !bFollow)
	{
		return;
	}
	const double Now = FPlatformTime::Seconds();
	const double FrameMs = LastTick > 0.0 ? (Now - LastTick) * 1000.0 : 0.0;
	LastTick = Now;
	if (FrameMs > CVarHitchMs.GetValueOnGameThread())
	{
		++Hitches;
		UMwWorldSubsystem* Loader = GetWorld()->GetSubsystem<UMwWorldSubsystem>();
		// The last finished frame times: the GPU time lags the hitch frame by a frame or two, and so does the work
		// that caused it - which is what the loader says about the people it was building.
		// What the frame was (runtime step 20, portion 1): gc= whether the collector ran in it ("running" - it is
		// still going, so the hitch is the collection itself; "frame" - one finished inside the frame; "none") and
		// gc_ms its time, running or done; cells_unloaded / cell_destroy_ms what the ring unloaded in the frame and
		// what destroying those actors took (the components leave the scene here, the objects go with the next
		// collection); rt_wait_ms / gt_wait_ms / present_ms are the engine's own per-frame counters of the last
		// presented frame (RenderTimer.h): GRenderThreadWaitTime is the time the render thread waited, which is the
		// sum of GRenderThreadIdle (sleep + the GPU query + the present) that FSlateRHIRenderer::Present zeroes, so
		// the GPU part of it cannot be read from the game thread; GSwapBufferTime is that present wait on its own,
		// and GGameThreadWaitTime the wait of the game thread.
		const double FrameStart = Now - FrameMs;
		const TCHAR* Gc = GGcStart > 0.0 ? TEXT("running") : (GGcEnd > FrameStart ? TEXT("frame") : TEXT("none"));
		const double GcMs = GGcStart > 0.0 ? FPlatformTime::ToMilliseconds(Now - GGcStart) : GGcMs;
		int32 UnloadedCells = 0;
		double UnloadMs = 0.0;
		if (Loader)
		{
			Loader->FrameUnloadStats(UnloadedCells, UnloadMs);
		}
		UE_LOG(LogMw, Warning, TEXT("hitch %.1f ms at cell %d,%d gpu_ms=%.2f gt_ms=%.2f rt_ms=%.2f gc=%s gc_ms=%.1f"
			" cells_unloaded=%d cell_destroy_ms=%.1f rt_wait_ms=%.1f gt_wait_ms=%.1f present_ms=%.1f scripts_ms=%.2f %s"),
			FrameMs, Center.X, Center.Y,
			FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()), FPlatformTime::ToMilliseconds(GGameThreadTime),
			FPlatformTime::ToMilliseconds(GRenderThreadTime), Gc, GcMs, UnloadedCells, UnloadMs,
			FPlatformTime::ToMilliseconds(GRenderThreadWaitTime), FPlatformTime::ToMilliseconds(GGameThreadWaitTime),
			FPlatformTime::ToMilliseconds(GSwapBufferTime),
			Loader ? Loader->LastScriptMs() : 0.0,
			Loader ? *Loader->NpcFrameString() : TEXT("npc_meshes=?"));
	}
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!Pawn)
	{
		return;
	}
	const FIntPoint Cell = MwCoords::GridOf(MwCoords::ToMwPosition(Pawn->GetActorLocation()));
	if (Cell != Center)
	{
		SetCenter(Cell);
	}
}
