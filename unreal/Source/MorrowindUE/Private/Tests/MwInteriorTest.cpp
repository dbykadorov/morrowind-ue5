#include "World/MwCell.h"
#include "World/MwDoorComponent.h"
#include "World/MwWorldSubsystem.h"
#include "Data/MwCachePaths.h"
#include "Data/MwCoords.h"
#include "Data/MwLight.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "Tests/MwTestUtil.h"
#include "Tests/MwTestWorld.h"
#include "Misc/AutomationTest.h"

namespace
{
	const TCHAR* RoomFile = TEXT("interior/test_room_4fd8df83.cell.json");

	void PumpRoomToIdle(UMwWorldSubsystem* Loader)
	{
		for (int32 Step = 0; Step < 2000 && !Loader->IsIdle(); ++Step)
		{
			Loader->Pump(50.0);
			MwProcessGameThreadTasks();
			FPlatformProcess::Sleep(0.001f);
		}
	}

	// A vertical ray through Point.
	FHitResult TraceDown(UWorld* World, const FVector& Point, ECollisionChannel Channel)
	{
		FHitResult Hit;
		World->LineTraceSingleByChannel(Hit, Point + FVector(0, 0, 5000), Point - FVector(0, 0, 5000), Channel);
		return Hit;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwInteriorTest, "MorrowindUE.World.Interior", MW_TEST_FLAGS)

bool FMwInteriorTest::RunTest(const FString&)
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
	const float Scale = IConsoleManager::Get().FindConsoleVariable(TEXT("mw.Light.Scale"))->GetFloat();

	// The interior: a negative pulsing light and a steady torch, both without a model, an off-by-default candle
	// (its model stays), two doors, a door without its GLB, a chair.
	Loader->RequestInterior(RoomFile);
	TestEqual(TEXT("interior is not part of the ring"), Loader->LoadedOrPending().Num(), 0);
	PumpRoomToIdle(Loader);
	AMwCell* Room = Loader->FindInterior(RoomFile);
	if (!TestNotNull(TEXT("interior loaded"), Room))
	{
		return false;
	}
	TestNull(TEXT("not an island cell"), Loader->FindCell(FIntPoint(0, 0)));
	TestEqual(TEXT("cell knows its file"), Room->InteriorFile, FString(RoomFile));
	TestEqual(TEXT("instances: the chair, the model of the unlit candle and the door without a teleport with no collision"), Room->NumInstances(), 3);
	const FMwLoadStats& Stats = Loader->GetStats();
	// Doors are not placed refs: the door without its GLB leaves Placed and DroppedRefs alone.
	TestEqual(TEXT("placed: doors with a teleport are not counted"), Stats.Placed, 4);
	TestEqual(TEXT("no dropped refs"), Stats.DroppedRefs, 0);
	TestEqual(TEXT("door without its GLB dropped"), Stats.DroppedDoors, 1);
	// UE light colour is an FColor and Intensity <= 0 removes a light from the scene: no negative light.
	TestEqual(TEXT("negative light skipped"), Stats.Skipped.FindRef(TEXT("negative_light")), 1);
	TArray<UPointLightComponent*> RoomLights;
	Room->GetComponents(RoomLights);
	TestEqual(TEXT("lights counted"), Stats.Lights, 1);
	if (TestEqual(TEXT("one light: the torch without a model (negative skipped, off by default not planned)"), RoomLights.Num(), 1))
	{
		const UPointLightComponent* Torch = RoomLights[0];
		TestTrue(TEXT("torch at its ref"), Torch->GetComponentLocation().Equals(FVector(0.0, 100.0, 150.0) * MwCoords::UnitsToCm, 1e-3));
		TestEqual(TEXT("torch radius"), Torch->AttenuationRadius, static_cast<float>(MwLight::CutoffRadiusFactor * 128.0 * MwCoords::UnitsToCm), 1e-3f);
		TestEqual(TEXT("steady torch intensity"), Torch->Intensity, static_cast<float>(MwLight::FitFalloff(128.0).Intensity * Scale), 1e-5f);
		// The record's byte / 255 is the linear colour, as the ambient and the sun (OpenMW: colourFromRGB for all).
		const FLinearColor TorchColor = Torch->GetLightColor();
		TestEqual(TEXT("torch colour red"), TorchColor.R, 1.0f, 0.01f);
		TestEqual(TEXT("torch colour green"), TorchColor.G, 0.75f, 0.01f);
		TestEqual(TEXT("torch colour blue"), TorchColor.B, 0.5f, 0.01f);
		// No pawn in the test world: the policy has not run, and a new light casts no shadow.
		TestFalse(TEXT("no shadow before the policy"), Torch->CastShadows);
		TestEqual(TEXT("policy: nearest 8 of one light"), MwApplyShadowPolicy(World, FVector::ZeroVector, 8), 1);
		TestTrue(TEXT("torch casts shadows"), Torch->CastShadows);
		TestEqual(TEXT("policy: none"), MwApplyShadowPolicy(World, FVector::ZeroVector, 0), 0);
		TestFalse(TEXT("torch shadow off again"), Torch->CastShadows);
		// The maximum: every light with MegaLights, mw.Light.MaxShadowed without.
		IConsoleVariable* MegaLights = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MegaLights.EnableForProject"));
		// Value and priority come back as they were: a SetByCode left behind would beat the ini and the console.
		const int32 Saved = MegaLights->GetInt();
		const EConsoleVariableFlags SavedFlags = MegaLights->GetFlags();
		MegaLights->Set(1, ECVF_SetByCode);
		TestEqual(TEXT("MegaLights: all lights"), MwMaxShadowedLights(), -1);
		MegaLights->Set(0, ECVF_SetByCode);
		TestEqual(TEXT("no MegaLights: mw.Light.MaxShadowed"), MwMaxShadowedLights(), IConsoleManager::Get().FindConsoleVariable(TEXT("mw.Light.MaxShadowed"))->GetInt());
		TestEqual(TEXT("mw.Light.MaxShadowed default"), IConsoleManager::Get().FindConsoleVariable(TEXT("mw.Light.MaxShadowed"))->GetInt(), 8);
		MegaLights->Set(Saved, ECVF_SetByCode);
		MegaLights->SetFlags(SavedFlags);
		TestEqual(TEXT("MegaLights priority restored"), MegaLights->GetFlags() & ECVF_SetByMask, SavedFlags & ECVF_SetByMask);
	}
	TestFalse(TEXT("no flicker, no tick"), Room->IsActorTickEnabled());

	TArray<UMwDoorComponent*> AllDoors;
	Room->GetComponents(AllDoors);
	// The door without a teleport is a swing door: the same component, movable, closed, not ticking; using it starts
	// the swing and a tick turns it around its Z axis.
	TArray<UMwDoorComponent*> Doors = AllDoors.FilterByPredicate([](const UMwDoorComponent* Door) { return !Door->bSwing; });
	TArray<UMwDoorComponent*> SwingDoors = AllDoors.FilterByPredicate([](const UMwDoorComponent* Door) { return Door->bSwing; });
	TestEqual(TEXT("swing doors counted"), Stats.SwingDoors, 1);
	if (TestEqual(TEXT("one swing door"), SwingDoors.Num(), 1))
	{
		UMwDoorComponent* Swing = SwingDoors[0];
		TestEqual(TEXT("swing door is movable"), Swing->Mobility.GetValue(), EComponentMobility::Movable);
		TestEqual(TEXT("swing door collides"), Swing->GetCollisionEnabled(), ECollisionEnabled::QueryAndPhysics);
		TestNotNull(TEXT("swing door box"), Swing->Box.Get());
		TestFalse(TEXT("closed door does not tick"), Swing->IsComponentTickEnabled());
		TestTrue(TEXT("closed at its placed rotation"), Swing->GetComponentQuat().Equals(Swing->ClosedRotation, 1e-6));
		Swing->UseSwing();
		TestEqual(TEXT("used: opening"), Swing->Swing.State, EMwDoorState::Opening);
		TestTrue(TEXT("opening door ticks"), Swing->IsComponentTickEnabled());
		Swing->TickComponent(0.5f, LEVELTICK_All, nullptr);
		TestEqual(TEXT("half a second: 45 degrees"), Swing->Swing.AngleDeg, 45.0);
		const FQuat Turn = Swing->ClosedRotation.Inverse() * Swing->GetComponentQuat();
		TestTrue(TEXT("turned 45 degrees around its up axis"), Turn.Equals(FQuat(FVector::UpVector, FMath::DegreesToRadians(45.0)), 1e-4));
		Swing->TickComponent(1.f, LEVELTICK_All, nullptr);
		TestEqual(TEXT("open"), Swing->Swing.State, EMwDoorState::Open);
		TestEqual(TEXT("open at 90 degrees"), Swing->Swing.AngleDeg, 90.0);
		TestFalse(TEXT("open door does not tick"), Swing->IsComponentTickEnabled());
		Swing->UseSwing();
		Swing->TickComponent(2.f, LEVELTICK_All, nullptr);
		TestEqual(TEXT("closed again"), Swing->Swing.State, EMwDoorState::Closed);
		TestTrue(TEXT("back at its placed rotation"), Swing->GetComponentQuat().Equals(Swing->ClosedRotation, 1e-6));
	}
	TestEqual(TEXT("doors counted"), Stats.Doors, 2);
	if (TestEqual(TEXT("two doors"), Doors.Num(), 2))
	{
		Doors.Sort([](const UMwDoorComponent& A, const UMwDoorComponent& B) { return A.Door.Cell < B.Door.Cell; });
		TestEqual(TEXT("door outside"), Doors[0]->Door.Cell, FString());
		TestEqual(TEXT("door outside target"), Doors[0]->Door.Pos, FVector(4096.0, 4096.0, 100.0));
		TestEqual(TEXT("door far"), Doors[1]->Door.Cell, FString(TEXT("Nowhere Cell")));
		TestEqual(TEXT("door far rotation"), Doors[1]->Door.RotDeg, FVector(0.0, 0.0, 45.0));
		for (UMwDoorComponent* Door : Doors)
		{
			TestNotNull(TEXT("door mesh"), Door->GetStaticMesh().Get());
			// A closed door is a wall; look rays go to the box.
			TestEqual(TEXT("door mesh collides"), Door->GetCollisionEnabled(), ECollisionEnabled::QueryAndPhysics);
			TestEqual(TEXT("door mesh ignores look rays"), Door->GetCollisionResponseToChannel(ECC_Visibility), ECR_Ignore);
			TestEqual(TEXT("door mesh blocks a pawn"), Door->GetCollisionResponseToChannel(ECC_Pawn), ECR_Block);
			if (!TestNotNull(TEXT("door box"), Door->Box.Get()))
			{
				continue;
			}
			TestEqual(TEXT("box query only"), Door->Box->GetCollisionEnabled(), ECollisionEnabled::QueryOnly);
			const FVector Center = Door->Box->Bounds.Origin;
			const FHitResult Hit = TraceDown(World, Center, ECC_Visibility);
			TestTrue(TEXT("visibility ray hits the door box"), Hit.bBlockingHit && Hit.GetComponent() == Door->Box);
			TestFalse(TEXT("camera ray ignores the door box"), TraceDown(World, Center, ECC_Camera).bBlockingHit);
		}
	}
	TArray<UInstancedStaticMeshComponent*> Groups;
	Room->GetComponents(Groups);
	// The chair (STAT) collides, the unlit candle (LIGH) with the same model does not.
	if (TestEqual(TEXT("three mesh groups"), Groups.Num(), 3))
	{
		const int32 Colliding = (Groups[0]->GetCollisionEnabled() != ECollisionEnabled::NoCollision) + (Groups[1]->GetCollisionEnabled() != ECollisionEnabled::NoCollision);
		TestEqual(TEXT("one colliding group"), Colliding, 0);
	}
	TestTrue(TEXT("interior solid"), Room->IsSolid());
	TestTrue(TEXT("solid anywhere while in the interior"), Loader->IsSolidAt(FVector(1.0e6, 1.0e6, 0.0)));
	TestTrue(TEXT("box mesh live"), Loader->NumLiveMeshes() > 0);

	// The interior goes away: its meshes, door meshes included, are swept.
	Room->Destroy();
	TestNull(TEXT("interior forgotten"), Loader->FindInterior(RoomFile));
	Loader->SweepIfIdle();
	TestEqual(TEXT("meshes freed"), Loader->NumLiveMeshes(), 0);

	// The island cell's lantern flickers: the cell ticks and the light changes between two ticks 0.5 s apart.
	Loader->RequestCell(FIntPoint(0, 0));
	PumpRoomToIdle(Loader);
	AMwCell* Cell = Loader->FindCell(FIntPoint(0, 0));
	if (!TestNotNull(TEXT("cell 0,0"), Cell))
	{
		return false;
	}
	TArray<UPointLightComponent*> Lights;
	Cell->GetComponents(Lights);
	TestEqual(TEXT("lights counted: the torch and the lantern"), Loader->GetStats().Lights, 2);
	if (!TestEqual(TEXT("one light"), Lights.Num(), 1))
	{
		return false;
	}
	UPointLightComponent* Light = Lights[0];
	const MwLight::FFalloffFit Fit = MwLight::FitFalloff(256.0);
	TestFalse(TEXT("no inverse squared falloff"), static_cast<bool>(Light->bUseInverseSquaredFalloff));
	TestEqual(TEXT("attenuation radius: cutoff in cm"), Light->AttenuationRadius, static_cast<float>(MwLight::CutoffRadiusFactor * 256.0 * MwCoords::UnitsToCm), 1e-3f);
	TestEqual(TEXT("falloff exponent"), Light->LightFalloffExponent, static_cast<float>(Fit.Exponent), 1e-6f);
	TestFalse(TEXT("no shadows yet"), static_cast<bool>(Light->CastShadows));
	TestTrue(TEXT("light at the ref"), Light->GetComponentLocation().Equals(FVector(300.0, 400.0, 120.0) * MwCoords::UnitsToCm, 1e-3));
	TestTrue(TEXT("cell with a flickering light ticks"), Cell->IsActorTickEnabled());
	MwLight::FFlicker Expected(MwLight::Flicker, MwLight::PhaseOf(TEXT("0,0"), TEXT("8")));
	Cell->Tick(0.1f);
	const float First = Light->Intensity;
	TestEqual(TEXT("intensity at 0.1 s"), First, static_cast<float>(Fit.Intensity * Scale * Expected.Advance(0.1)), 1e-5f);
	Cell->Tick(0.5f);
	const float Second = Light->Intensity;
	TestEqual(TEXT("intensity at 0.6 s"), Second, static_cast<float>(Fit.Intensity * Scale * Expected.Advance(0.6)), 1e-5f);
	TestNotEqual(TEXT("flicker changes the intensity"), First, Second);
	return true;
}
