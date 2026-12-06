#include "World/MwCell.h"
#include "World/MwWorldSubsystem.h"
#include "Data/MwCachePaths.h"
#include "EngineUtils.h"
#include "HAL/PlatformProcess.h"
#include "Tests/MwTestUtil.h"
#include "Tests/MwTestWorld.h"
#include "Misc/AutomationTest.h"

namespace
{
	void PumpToIdle(UMwWorldSubsystem* Loader)
	{
		for (int32 Step = 0; Step < 2000 && !Loader->IsIdle(); ++Step)
		{
			Loader->Pump(50.0);
			MwProcessGameThreadTasks();
			FPlatformProcess::Sleep(0.001f);
		}
	}

	int32 CellActors(UWorld* World)
	{
		int32 N = 0;
		for (TActorIterator<AMwCell> It(World); It; ++It)
		{
			N += IsValid(*It) ? 1 : 0;
		}
		return N;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwUnloadTest, "MorrowindUE.World.Unload", MW_TEST_FLAGS)

bool FMwUnloadTest::RunTest(const FString&)
{
	FMwTestWorld TestWorld;
	UMwWorldSubsystem* Loader = TestWorld.World->GetSubsystem<UMwWorldSubsystem>();
	FMwCachePaths Paths;
	Paths.Root = FPaths::Combine(MwTest::FixtureDir(), TEXT("cache"));
	Paths.Scene = TEXT("fixture");
	// The fixture cell refers to a missing model; it fails once and stays failed.
	AddExpectedErrorPlain(TEXT("mesh x/missing.glb: GLB not found"), EAutomationExpectedErrorFlags::Contains, 1);
	FString Error;
	TestTrue(TEXT("configure"), Loader->Configure(Paths, {TEXT("x/skipped.nif")}, {TEXT("x/grass.nif")}, Error));

	// Load and unload: everything the cell used is freed.
	Loader->RequestCell(FIntPoint(0, 0));
	PumpToIdle(Loader);
	TestNotNull(TEXT("cell loaded"), Loader->FindCell(FIntPoint(0, 0)));
	TestTrue(TEXT("meshes live"), Loader->NumLiveMeshes() > 0);
	TestTrue(TEXT("textures live"), Loader->NumLiveTextures() > 0);
	TestTrue(TEXT("instances live"), Loader->NumLiveInstances() > 0);
	Loader->UnloadCell(FIntPoint(0, 0));
	Loader->SweepIfIdle();
	TestNull(TEXT("cell gone"), Loader->FindCell(FIntPoint(0, 0)));
	TestEqual(TEXT("no cell actors"), CellActors(TestWorld.World), 0);
	TestEqual(TEXT("meshes freed"), Loader->NumLiveMeshes(), 0);
	TestEqual(TEXT("textures freed"), Loader->NumLiveTextures(), 0);
	TestEqual(TEXT("instances freed"), Loader->NumLiveInstances(), 0);
	TestEqual(TEXT("unloaded"), Loader->GetStats().CellsUnloaded, 1);

	// Unload right after the request: the job is cancelled, nothing stays.
	Loader->RequestCell(FIntPoint(0, 0));
	Loader->UnloadCell(FIntPoint(0, 0));
	PumpToIdle(Loader);
	Loader->SweepIfIdle();
	TestEqual(TEXT("cancelled"), Loader->GetStats().CellsCancelled, 1);
	TestEqual(TEXT("nothing pending"), Loader->LoadedOrPending().Num(), 0);
	TestEqual(TEXT("no actors after cancel"), CellActors(TestWorld.World), 0);
	TestEqual(TEXT("no meshes after cancel"), Loader->NumLiveMeshes(), 0);

	// Unload while the actor is being filled: pump until the actor exists, then unload.
	Loader->RequestCell(FIntPoint(0, 0));
	for (int32 Step = 0; Step < 2000 && CellActors(TestWorld.World) == 0; ++Step)
	{
		Loader->Pump(0.0);
		FPlatformProcess::Sleep(0.001f);
	}
	TestEqual(TEXT("actor spawned"), CellActors(TestWorld.World), 1);
	Loader->UnloadCell(FIntPoint(0, 0));
	PumpToIdle(Loader);
	Loader->SweepIfIdle();
	TestEqual(TEXT("no actor after unloading mid-build"), CellActors(TestWorld.World), 0);
	TestEqual(TEXT("cancelled twice"), Loader->GetStats().CellsCancelled, 2);
	TestTrue(TEXT("placed never negative"), Loader->GetStats().Placed >= 0);

	// Destroyed by someone else: the loader forgets the cell and can build it again.
	Loader->RequestCell(FIntPoint(0, 0));
	PumpToIdle(Loader);
	AMwCell* Cell = Loader->FindCell(FIntPoint(0, 0));
	if (TestNotNull(TEXT("cell again"), Cell))
	{
		Cell->Destroy();
		TestEqual(TEXT("forgotten"), Loader->LoadedOrPending().Num(), 0);
		Loader->RequestCell(FIntPoint(0, 0));
		PumpToIdle(Loader);
		TestNotNull(TEXT("built again"), Loader->FindCell(FIntPoint(0, 0)));
	}
	return true;
}
