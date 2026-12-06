#include "World/MwCell.h"
#include "World/MwWorldSubsystem.h"
#include "Data/MwCachePaths.h"
#include "Data/MwCellSource.h"
#include "Data/MwContent.h"
#include "HAL/PlatformProcess.h"
#include "Tests/MwTestUtil.h"
#include "Tests/MwTestWorld.h"
#include "Misc/AutomationTest.h"
#include "Misc/OutputDevice.h"
#include <atomic>

namespace
{
	struct FMwEsmSummaryCounter : public FOutputDevice
	{
		std::atomic<int32> Count{0};
		FMwEsmSummaryCounter() { GLog->AddOutputDevice(this); }
		virtual ~FMwEsmSummaryCounter() override { GLog->RemoveOutputDevice(this); }
		int32 Get() { GLog->Flush(); return Count.load(); }
		virtual void Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			if (Category == FName(TEXT("LogMw")) && FCString::Strstr(V, TEXT("load summary:")))
			{
				++Count;
			}
		}
		virtual bool CanBeUsedOnAnyThread() const override { return true; }
		virtual bool CanBeUsedOnMultipleThreads() const override { return true; }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwCellSourceWorldTest, "MorrowindUE.World.CellSource", MW_TEST_FLAGS)

bool FMwCellSourceWorldTest::RunTest(const FString&)
{
	FMwTestWorld TestWorld;
	UMwWorldSubsystem* Loader = TestWorld.World->GetSubsystem<UMwWorldSubsystem>();
	if (!TestNotNull(TEXT("subsystem in a game world"), Loader))
	{
		return false;
	}
	// Configure with dummy paths; content will be supplied via Configure content pointer.
	FMwCachePaths Paths;
	Paths.Root = FPaths::Combine(MwTest::FixtureDir(), TEXT("cache"));
	Paths.Scene = TEXT("fixture");
	// The cells of this test come from the fixture ESM, not from the cache JSON next to it.
	Paths.bCellsFromEsm = true;
	FString Error;
	TestTrue(TEXT("configure"), Loader->Configure(Paths, {}, {}, Error, nullptr));
	// For this test we need content from fixture content/M.esm.
	// Build content manually using MwLoadContent.
	TArray<FString> Files;
	Files.Add(FPaths::Combine(MwTest::FixtureDir(), TEXT("content/M.esm")));
	// The game instance build is not used here; we build content directly.
	// We'll create a temporary game instance to build content.
	// Simpler: use the same content building as game instance.
	// We'll just configure loader with content built on the fly.
	FMwContent Content;
	FString ContentError;
	// MwLoadContent expects full paths.
	if (!MwLoadContent(Files, Content, ContentError))
	{
		AddExpectedErrorPlain(ContentError, EAutomationExpectedErrorFlags::Contains, 1);
		return false;
	}
	// Reconfigure loader with content
	const TSharedRef<const FMwContent> Shared = MakeShared<const FMwContent>(MoveTemp(Content));
	Loader->Configure(Paths, {}, {}, Error, Shared);
	// The fixture cache has none of the mini ESM's models: they are dropped, with an error each.
	AddExpectedError(TEXT("GLB not found"), EAutomationExpectedErrorFlags::Contains, 0);
	FMwCellDoc Doc;
	TestTrue(TEXT("cell 0,0 in the content"), MwCellDocFromContent(*Shared, FIntPoint(0, 0), Doc));
	FMwEsmSummaryCounter Summaries;
	Loader->RequestCell(FIntPoint(0, 0));
	for (int32 Step = 0; Step < 2000 && !Loader->IsIdle(); ++Step)
	{
		Loader->Pump(50.0);
		MwProcessGameThreadTasks();
		FPlatformProcess::Sleep(0.001f);
	}
	TestTrue(TEXT("idle"), Loader->IsIdle());
	TestEqual(TEXT("one load summary"), Summaries.Get(), 1);

	AMwCell* Cell = Loader->FindCell(FIntPoint(0, 0));
	if (!TestNotNull(TEXT("cell 0,0 exists"), Cell))
	{
		return false;
	}
	const FMwLoadStats& Stats = Loader->GetStats();
	TestEqual(TEXT("cells ready"), Stats.CellsReady, 1);
	// Every ref of the document is placed or dropped (or skipped by the scene rules: none here).
	TestEqual(TEXT("placed + dropped == refs of the document"), Stats.Placed + Stats.DroppedRefs, Doc.Refs.Num());
	return true;
}
