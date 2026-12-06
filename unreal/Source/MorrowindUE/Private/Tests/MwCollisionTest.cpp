#include "World/MwCell.h"
#include "World/MwDoorComponent.h"
#include "World/MwWorldSubsystem.h"
#include "Data/MwCachePaths.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "HAL/PlatformProcess.h"
#include "Tests/MwTestUtil.h"
#include "Tests/MwTestWorld.h"
#include "Misc/AutomationTest.h"

namespace
{
	// A short ray across the first triangle of the fixture box (the plane y = 0 of the mesh, x + z < 142.875 cm),
	// in the space of Transform: it hits the box wherever and however the box is placed.
	FHitResult TraceAcrossBox(UWorld* World, const FTransform& Transform)
	{
		const FVector From = Transform.TransformPosition(FVector(30.0, 50.0, 30.0));
		const FVector To = Transform.TransformPosition(FVector(30.0, -50.0, 30.0));
		FHitResult Hit;
		World->LineTraceSingleByChannel(Hit, From, To, ECC_Pawn);
		return Hit;
	}

	FHitResult TraceDown(UWorld* World, const FVector& Point)
	{
		FHitResult Hit;
		World->LineTraceSingleByChannel(Hit, Point + FVector(0, 0, 5000), Point - FVector(0, 0, 5000), ECC_Pawn);
		return Hit;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwCollisionTest, "MorrowindUE.World.Collision", MW_TEST_FLAGS)

bool FMwCollisionTest::RunTest(const FString&)
{
	FMwTestWorld TestWorld;
	UWorld* World = TestWorld.World;
	UMwWorldSubsystem* Loader = World->GetSubsystem<UMwWorldSubsystem>();
	FMwCachePaths Paths;
	Paths.Root = FPaths::Combine(MwTest::FixtureDir(), TEXT("cache"));
	Paths.Scene = TEXT("fixture");
	AddExpectedErrorPlain(TEXT("mesh x/missing.glb: GLB not found"), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedErrorPlain(TEXT("mesh x/missing_door.glb: GLB not found"), EAutomationExpectedErrorFlags::Contains, 1);
	FString Error;
	TestTrue(TEXT("configure"), Loader->Configure(Paths, {TEXT("x/skipped.nif")}, {TEXT("x/grass.nif")}, Error));

	// Without game-thread tasks no cook comes back: the complete cell is visible but not solid.
	Loader->RequestCell(FIntPoint(0, 0));
	for (int32 Step = 0; Step < 2000 && !Loader->FindCell(FIntPoint(0, 0)); ++Step)
	{
		Loader->Pump(50.0);
		FPlatformProcess::Sleep(0.001f);
	}
	AMwCell* Cell = Loader->FindCell(FIntPoint(0, 0));
	if (!TestNotNull(TEXT("cell 0,0 complete"), Cell))
	{
		return false;
	}
	// UE y is minus Morrowind y: this point lies in cell 0,0.
	const FVector Ground(5000.0, -5000.0, 0.0);
	TestFalse(TEXT("not solid before the bodies are cooked"), Cell->IsSolid());
	TestFalse(TEXT("not solid at a point of the cell"), Loader->IsSolidAt(Ground));
	TestFalse(TEXT("loader busy while cooking"), Loader->IsIdle());
	TestFalse(TEXT("no floor before cooking"), TraceDown(World, Ground).bBlockingHit);

	for (int32 Step = 0; Step < 2000 && !Loader->IsIdle(); ++Step)
	{
		Loader->Pump(50.0);
		MwProcessGameThreadTasks();
		FPlatformProcess::Sleep(0.001f);
	}
	TestTrue(TEXT("idle"), Loader->IsIdle());
	TestTrue(TEXT("solid after cooking"), Cell->IsSolid());
	TestTrue(TEXT("solid at a point of the cell"), Loader->IsSolidAt(Ground));
	TestFalse(TEXT("no cell, not solid"), Loader->IsSolidAt(FVector(1.0e7, 1.0e7, 0.0)));
	const FMwLoadStats& Stats = Loader->GetStats();
	TestEqual(TEXT("solid cells"), Stats.SolidCellsTotal, 1);
	TestEqual(TEXT("no failed collision"), Stats.CollisionFailed, 0);
	// The boxes collide, the lantern alone does not: one mesh, kept with its CPU copy, and the terrain.
	TestEqual(TEXT("meshes with a CPU copy"), Stats.CpuMeshes, 2);
	TestEqual(TEXT("nothing waits for a body"), Cell->PendingCollision.Num(), 0);

	// A ray down hits the terrain.
	const FHitResult Floor = TraceDown(World, Ground);
	TestTrue(TEXT("ray down hits the terrain"), Floor.bBlockingHit && Floor.GetComponent() && !Floor.GetComponent()->IsA<UInstancedStaticMeshComponent>());
	TestEqual(TEXT("terrain at z 0"), Floor.ImpactPoint.Z, 0.0, 0.1);

	// The boxes (STAT) block a ray, the lantern (LIGH) with the same model does not.
	TArray<UInstancedStaticMeshComponent*> Groups;
	Cell->GetComponents(Groups);
	if (TestEqual(TEXT("two groups"), Groups.Num(), 2))
	{
		for (UInstancedStaticMeshComponent* Group : Groups)
		{
			const bool bCollides = Group->GetCollisionEnabled() != ECollisionEnabled::NoCollision;
			TestEqual(TEXT("instances of the group"), Group->GetInstanceCount(), bCollides ? 2 : 1);
			for (int32 Instance = 0; Instance < Group->GetInstanceCount(); ++Instance)
			{
				FTransform Transform;
				Group->GetInstanceTransform(Instance, Transform, true);
				const FHitResult Hit = TraceAcrossBox(World, Transform);
				if (bCollides)
				{
					TestTrue(TEXT("ray hits a box"), Hit.bBlockingHit && Hit.GetComponent() == Group);
				}
				else
				{
					TestFalse(TEXT("ray goes through the lantern"), Hit.bBlockingHit && Hit.GetComponent() == Group);
					TestFalse(TEXT("nothing blocks at the lantern"), Hit.bBlockingHit);
				}
			}
		}
	}

	// A door blocks: its mesh collides.
	TArray<UMwDoorComponent*> Doors;
	Cell->GetComponents(Doors);
	if (TestEqual(TEXT("one door"), Doors.Num(), 1))
	{
		const FHitResult Hit = TraceAcrossBox(World, Doors[0]->GetComponentTransform());
		TestTrue(TEXT("ray hits the door"), Hit.bBlockingHit && Hit.GetComponent() == Doors[0]);
	}

	// Unloaded: the bodies go with the meshes.
	Loader->UnloadCell(FIntPoint(0, 0));
	Loader->SweepIfIdle();
	TestEqual(TEXT("meshes freed"), Loader->NumLiveMeshes(), 0);
	TestFalse(TEXT("no floor after unloading"), TraceDown(World, Ground).bBlockingHit);

	// A mesh built without the CPU copy (the box listed as no collision) and needed later with collision: the
	// colliding use gets a variant built with it, and the cell still becomes solid with the box colliding.
	TestTrue(TEXT("configure: box without collision"), Loader->Configure(Paths, {TEXT("x/skipped.nif")}, {TEXT("x/box.nif")}, Error));
	Loader->RequestCell(FIntPoint(0, 0));
	for (int32 Step = 0; Step < 2000 && !Loader->IsIdle(); ++Step)
	{
		Loader->Pump(50.0);
		MwProcessGameThreadTasks();
		FPlatformProcess::Sleep(0.001f);
	}
	TestTrue(TEXT("configure: box with collision"), Loader->Configure(Paths, {TEXT("x/skipped.nif")}, {}, Error));
	Loader->RequestInterior(TEXT("interior/test_room_4fd8df83.cell.json"));
	for (int32 Step = 0; Step < 2000 && !Loader->IsIdle(); ++Step)
	{
		Loader->Pump(50.0);
		MwProcessGameThreadTasks();
		FPlatformProcess::Sleep(0.001f);
	}
	AMwCell* Room = Loader->FindInterior(TEXT("interior/test_room_4fd8df83.cell.json"));
	if (TestNotNull(TEXT("interior"), Room))
	{
		TestTrue(TEXT("interior solid"), Room->IsSolid());
		TArray<UInstancedStaticMeshComponent*> RoomGroups;
		Room->GetComponents(RoomGroups);
		for (UInstancedStaticMeshComponent* Group : RoomGroups)
		{
			if (Group->GetCollisionEnabled() != ECollisionEnabled::NoCollision)
			{
				TestTrue(TEXT("colliding chair mesh has the CPU copy"), Group->GetStaticMesh()->bAllowCPUAccess);
				FTransform Transform;
				Group->GetInstanceTransform(0, Transform, true);
				TestTrue(TEXT("ray hits the chair"), TraceAcrossBox(World, Transform).GetComponent() == Group);
			}
		}
	}
	TestEqual(TEXT("no failed collision with the variant"), Loader->GetStats().CollisionFailed, 0);
	return true;
}
