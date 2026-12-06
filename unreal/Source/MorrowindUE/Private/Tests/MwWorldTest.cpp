#include "World/MwCell.h"
#include "World/MwWorldSubsystem.h"
#include "Data/MwCachePaths.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Tests/MwTestUtil.h"
#include "Tests/MwTestWorld.h"
#include "WaterTerrainComponent.h"
#include "HAL/PlatformProcess.h"
#include "Misc/AutomationTest.h"
#include "Misc/OutputDevice.h"
#include <atomic>

namespace
{
	// Counts "load summary" lines of LogMw while alive. Display-level expected messages of the automation
	// framework are not verified (only Warning and above are), so the test counts them itself.
	struct FMwSummaryCounter : public FOutputDevice
	{
		std::atomic<int32> Count{0};

		FMwSummaryCounter() { GLog->AddOutputDevice(this); }
		virtual ~FMwSummaryCounter() override { GLog->RemoveOutputDevice(this); }

		int32 Get()
		{
			GLog->Flush();
			return Count.load();
		}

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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwWorldTest, "MorrowindUE.World.Subsystem", MW_TEST_FLAGS)

bool FMwWorldTest::RunTest(const FString&)
{
	FMwTestWorld TestWorld;
	UMwWorldSubsystem* Loader = TestWorld.World->GetSubsystem<UMwWorldSubsystem>();
	if (!TestNotNull(TEXT("subsystem in a game world"), Loader))
	{
		return false;
	}
	FMwCachePaths Paths;
	Paths.Root = FPaths::Combine(MwTest::FixtureDir(), TEXT("cache"));
	Paths.Scene = TEXT("fixture");
	// The bad data of the fixture is reported as errors in the log; each must happen exactly once.
	AddExpectedErrorPlain(TEXT("5_5.cell.json: file not found"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("mesh x/missing.glb: GLB not found"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("7_7.cell.json: file not found"), EAutomationExpectedErrorFlags::Contains, 1);
	// The one person of the fixture cell has no NPC_ record to build from: the loader runs without content here.
	AddExpectedErrorPlain(TEXT("cell 0,0: npc npc not built: no content"), EAutomationExpectedErrorFlags::Contains, 1);
	FMwSummaryCounter Summaries;
	FString Error;
	TestTrue(TEXT("configure: ") + Error, Loader->Configure(Paths, {TEXT("x/skipped.nif")}, {TEXT("x/grass.nif")}, Error));
	Loader->RequestCell(FIntPoint(0, 0));
	Loader->RequestCell(FIntPoint(5, 5)); // no such file in the cache
	for (int32 Step = 0; Step < 2000 && !Loader->IsIdle(); ++Step)
	{
		Loader->Pump(50.0);
		MwProcessGameThreadTasks();
		FPlatformProcess::Sleep(0.001f);
	}
	TestTrue(TEXT("idle"), Loader->IsIdle());
	TestEqual(TEXT("one load summary"), Summaries.Get(), 1);

	AMwCell* Cell = Loader->FindCell(FIntPoint(0, 0));
	if (!TestNotNull(TEXT("cell 0,0"), Cell))
	{
		return false;
	}
	TestNull(TEXT("cell 5,5"), Loader->FindCell(FIntPoint(5, 5)));
	TestEqual(TEXT("instances: two boxes and the lantern mesh"), Cell->NumInstances(), 3);
	const FMwLoadStats& Stats = Loader->GetStats();
	TestEqual(TEXT("cells ready"), Stats.CellsReady, 1);
	TestEqual(TEXT("cells failed"), Stats.CellsFailed, 1);
	TestEqual(TEXT("missing model dropped"), Stats.DroppedRefs, 1);
	TestEqual(TEXT("missing mesh counted"), Stats.MeshesFailed, 1);
	TestEqual(TEXT("absent texture counted"), Stats.TexturesFailed, 1);
	// Every actor reference of the document stands in its npcs or its creatures list now (runtime steps 14 and 15),
	// so none of them is a skipped actor: the people and the creatures wait in the queue for their model.
	TestEqual(TEXT("no actor skipped"), Stats.Skipped.FindRef(TEXT("actor")), 0);
	TestEqual(TEXT("npcs of the document"), Stats.Npcs, 1);
	TestEqual(TEXT("npcs shown"), Stats.NpcsBuilt, 0);
	TestEqual(TEXT("npcs failed without content"), Stats.NpcsFailed, 1);
	TestEqual(TEXT("creatures of the document"), Stats.Creatures, 2);
	TestEqual(TEXT("creatures shown"), Stats.CreaturesBuilt, 0);
	TestEqual(TEXT("creatures failed without content"), Stats.CreaturesFailed, 2);
	TestEqual(TEXT("no leveled reference drew nothing"), Stats.LeveledNone, 0);
	TestEqual(TEXT("marker skipped"), Stats.Skipped.FindRef(TEXT("marker")), 1);
	TestEqual(TEXT("skip list"), Stats.Skipped.FindRef(TEXT("skip_list")), 1);

	TArray<UInstancedStaticMeshComponent*> Groups;
	Cell->GetComponents(Groups);
	// The boxes collide, the lantern with the same model does not: two groups of one mesh.
	if (TestEqual(TEXT("two mesh groups"), Groups.Num(), 2))
	{
		TestEqual(TEXT("one mesh for both groups"), Groups[0]->GetStaticMesh(), Groups[1]->GetStaticMesh());
		for (const UInstancedStaticMeshComponent* Group : Groups)
		{
			UMaterialInterface* Textured = Group->GetMaterial(0);
			UMaterialInterface* Absent = Group->GetMaterial(1);
			TestTrue(TEXT("textured slot is a dynamic instance"), Cast<UMaterialInstanceDynamic>(Textured) != nullptr);
			TestEqual(TEXT("absent texture slot is neutral"), Absent ? Absent->GetName() : FString(), FString(TEXT("M_Neutral")));
		}
		// Runtime step 16: the model of the lantern stands around the light of its own record, so it casts no shadow
		// and stays out of ray tracing (MegaLights traces its shadows there); the boxes of the same mesh do both.
		int32 NoShadow = 0;
		for (const UInstancedStaticMeshComponent* Group : Groups)
		{
			if (!Group->CastShadow)
			{
				++NoShadow;
				TestFalse(TEXT("the light model is out of ray tracing too"), Group->bVisibleInRayTracing);
				TestEqual(TEXT("the light model is one instance"), Group->GetInstanceCount(), 1);
				TestTrue(TEXT("the light model does not collide"), Group->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
			}
			else
			{
				TestTrue(TEXT("the boxes cast shadows"), Group->bVisibleInRayTracing);
			}
		}
		TestEqual(TEXT("one group is the model of the lantern"), NoShadow, 1);
	}
	TArray<UWaterTerrainComponent*> Ground;
	Cell->GetComponents(Ground);
	if (TestEqual(TEXT("terrain is ground for the water"), Ground.Num(), 1))
	{
		// Only the terrain is ground for the water, not the mesh groups of the cell.
		const TArray<UPrimitiveComponent*> Primitives = Ground[0]->GetTerrainPrimitives();
		if (TestEqual(TEXT("one ground primitive"), Primitives.Num(), 1))
		{
			TestTrue(TEXT("ground primitive is the terrain mesh"), Primitives[0] != nullptr && Primitives[0]->IsA<UStaticMeshComponent>() && !Primitives[0]->IsA<UInstancedStaticMeshComponent>());
		}
		TestTrue(TEXT("ground bounds"), Ground[0]->GetTerrainBounds().bIsValid);
	}

	// The last job to finish is a failed cell: the load summary is still logged.
	Loader->RequestCell(FIntPoint(7, 7)); // no such file in the cache
	for (int32 Step = 0; Step < 2000 && !Loader->IsIdle(); ++Step)
	{
		Loader->Pump(50.0);
		MwProcessGameThreadTasks();
		FPlatformProcess::Sleep(0.001f);
	}
	TestTrue(TEXT("idle after a failed cell"), Loader->IsIdle());
	TestEqual(TEXT("a summary also when the last job failed"), Summaries.Get(), 2);
	TestEqual(TEXT("cells failed after the second load"), Loader->GetStats().CellsFailed, 2);
	return true;
}
