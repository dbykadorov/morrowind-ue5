#include "World/MwCellStreamer.h"
#include "World/MwWorldSubsystem.h"
#include "Data/MwCachePaths.h"
#include "HAL/PlatformProcess.h"
#include "Tests/MwTestUtil.h"
#include "Tests/MwTestWorld.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwStreamerTest, "MorrowindUE.World.Streamer", MW_TEST_FLAGS)

bool FMwStreamerTest::RunTest(const FString&)
{
	FMwTestWorld TestWorld;
	UMwWorldSubsystem* Loader = TestWorld.World->GetSubsystem<UMwWorldSubsystem>();
	UMwCellStreamer* Streamer = TestWorld.World->GetSubsystem<UMwCellStreamer>();
	if (!TestNotNull(TEXT("streamer"), Streamer))
	{
		return false;
	}
	FMwCachePaths Paths;
	Paths.Root = FPaths::Combine(MwTest::FixtureDir(), TEXT("cache"));
	Paths.Scene = TEXT("fixture");
	AddExpectedErrorPlain(TEXT("mesh x/missing.glb: GLB not found"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("1_0.cell.json: file not found"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("9_9.cell.json: file not found"), EAutomationExpectedErrorFlags::Contains, 1);
	FString Error;
	TestTrue(TEXT("configure"), Loader->Configure(Paths, {TEXT("x/skipped.nif")}, {TEXT("x/grass.nif")}, Error));

	// Scene: 0,0 (in the cache), 1,0 (no file), 9,9 (far away).
	Streamer->Start({FIntPoint(0, 0), FIntPoint(1, 0), FIntPoint(9, 9)}, FIntPoint(0, 0));
	TArray<FIntPoint> Pending = Loader->LoadedOrPending();
	Pending.Sort([](const FIntPoint& A, const FIntPoint& B) { return A.X < B.X; });
	TestEqual(TEXT("ring requested: only scene cells within 5x5"), Pending, TArray<FIntPoint>({FIntPoint(0, 0), FIntPoint(1, 0)}));
	for (int32 Step = 0; Step < 2000 && !Loader->IsIdle(); ++Step)
	{
		Loader->Pump(50.0);
		MwProcessGameThreadTasks();
		FPlatformProcess::Sleep(0.001f);
	}
	TestNotNull(TEXT("0,0 built"), Loader->FindCell(FIntPoint(0, 0)));

	// Move to 9,9: 0,0 is outside 7x7 and goes away, 9,9 comes in.
	Streamer->SetCenter(FIntPoint(9, 9));
	TestNull(TEXT("0,0 unloaded"), Loader->FindCell(FIntPoint(0, 0)));
	TestTrue(TEXT("9,9 requested"), Loader->LoadedOrPending().Contains(FIntPoint(9, 9)));
	// 9,9 has no file: let its job fail inside the test, not after it.
	for (int32 Step = 0; Step < 2000 && !Loader->IsIdle(); ++Step)
	{
		Loader->Pump(50.0);
		MwProcessGameThreadTasks();
		FPlatformProcess::Sleep(0.001f);
	}

	// Off the island: nothing new is asked for.
	Streamer->SetCenter(FIntPoint(500, 500));
	TestEqual(TEXT("nothing near 500,500"), Loader->LoadedOrPending().Num(), 0);
	return true;
}
