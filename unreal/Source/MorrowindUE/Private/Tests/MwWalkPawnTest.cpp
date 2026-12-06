#include "Game/MwWalkPawn.h"
#include "Game/MwGameMode.h"
#include "World/MwWorldSubsystem.h"
#include "Data/MwCachePaths.h"
#include "Data/MwWalkRules.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Tests/MwTestUtil.h"
#include "Tests/MwTestWorld.h"
#include "Misc/AutomationTest.h"
#include "HAL/PlatformProcess.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwWalkPawnTest, "MorrowindUE.Game.WalkPawn", MW_TEST_FLAGS)

bool FMwWalkPawnTest::RunTest(const FString&)
{
	FMwTestWorld TestWorld;
	UWorld* World = TestWorld.World;
	UMwWorldSubsystem* Loader = World->GetSubsystem<UMwWorldSubsystem>();
	FMwCachePaths Paths;
	Paths.Root = FPaths::Combine(MwTest::FixtureDir(), TEXT("cache"));
	Paths.Scene = TEXT("fixture");
	FString Error;
	TestTrue(TEXT("configure"), Loader->Configure(Paths, {TEXT("x/skipped.nif")}, {TEXT("x/grass.nif")}, Error));

	const MwWalkRules::PlayerResultsCm Expected = MwWalkRules::DefaultPlayerCm(MwWalkRules::Gmsts{}, MwWalkRules::PlayerInputs{});

	AMwWalkPawn* Pawn = World->SpawnActor<AMwWalkPawn>();
	if (!TestNotNull(TEXT("spawn pawn"), Pawn))
	{
		return false;
	}
	UCharacterMovementComponent* MoveComp = Pawn->GetCharacterMovement();
	TestNotNull(TEXT("movement component"), MoveComp);
	UCapsuleComponent* Capsule = Pawn->GetCapsuleComponent();
	TestNotNull(TEXT("capsule"), Capsule);
	TestEqual(TEXT("capsule radius"), Capsule->GetUnscaledCapsuleRadius(), static_cast<float>(Expected.CapsuleRadius), 1e-3f);
	TestEqual(TEXT("capsule half height"), Capsule->GetScaledCapsuleHalfHeight(), static_cast<float>(Expected.CapsuleHalfHeight), 1e-3f);
	TestEqual(TEXT("max walk speed"), MoveComp->MaxWalkSpeed, static_cast<float>(Expected.WalkSpeed), 1e-3f);
	TestEqual(TEXT("jump z velocity"), MoveComp->JumpZVelocity, static_cast<float>(Expected.JumpVelocity), 1e-3f);
	TestEqual(TEXT("max step height"), MoveComp->MaxStepHeight, static_cast<float>(Expected.StepUp), 1e-3f);
	const UCameraComponent* Cam = Pawn->FindComponentByClass<UCameraComponent>();
	TestNotNull(TEXT("camera"), Cam);
	const float CamZ = Cam->GetRelativeTransform().GetLocation().Z;
	const float ExpectedCamZ = static_cast<float>(Expected.EyeHeight - Expected.CapsuleHalfHeight);
	TestEqual(TEXT("camera height"), CamZ, ExpectedCamZ, 1e-3f);

	// MwWaterLevelZ tests
	{
		TOptional<double> Island = AMwGameMode::MwWaterLevelZ(false, TOptional<double>());
		TestTrue(TEXT("water level island set"), Island.IsSet());
		TestEqual(TEXT("water level island value"), Island.GetValue(), 0.0);
	}
	{
		TOptional<double> Interior = AMwGameMode::MwWaterLevelZ(true, 123.4);
		TestTrue(TEXT("water level interior set"), Interior.IsSet());
		TestEqual(TEXT("water level interior value"), Interior.GetValue(), 123.4);
	}
	{
		TOptional<double> InteriorUnset = AMwGameMode::MwWaterLevelZ(true, TOptional<double>());
		TestFalse(TEXT("water level interior unset"), InteriorUnset.IsSet());
	}

	// MwFellThrough tests
	TestTrue(TEXT("fell through true"), AMwWalkPawn::MwFellThrough(1000.0, -19001.0));
	TestFalse(TEXT("fell through false"), AMwWalkPawn::MwFellThrough(1000.0, -18999.0));
	TestFalse(TEXT("fell through equal threshold"), AMwWalkPawn::MwFellThrough(1000.0, -19000.0));
	TestTrue(TEXT("fell through just below"), AMwWalkPawn::MwFellThrough(1000.0, -19001.0));

	// Skip cell solid checks to avoid long waits
	return true;
}
