#include "Data/MwDoorSwing.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwDoorSwingTest, "MorrowindUE.Data.DoorSwing", MW_TEST_FLAGS)

bool FMwDoorSwingTest::RunTest(const FString&)
{
	FMwDoorSwing Door;

	// MwDoorUse transitions
	Door.State = EMwDoorState::Closed;
	MwDoorUse(Door);
	TestEqual(TEXT("use Closed -> Opening"), (int)Door.State, (int)EMwDoorState::Opening);

	Door.State = EMwDoorState::Open;
	MwDoorUse(Door);
	TestEqual(TEXT("use Open -> Closing"), (int)Door.State, (int)EMwDoorState::Closing);

	Door.State = EMwDoorState::Opening;
	MwDoorUse(Door);
	TestEqual(TEXT("use Opening -> Closing"), (int)Door.State, (int)EMwDoorState::Closing);

	Door.State = EMwDoorState::Closing;
	MwDoorUse(Door);
	TestEqual(TEXT("use Closing -> Opening"), (int)Door.State, (int)EMwDoorState::Opening);

	// Closed door step does not move
	Door.State = EMwDoorState::Closed;
	Door.AngleDeg = 0.0;
	bool Moving = MwDoorStep(Door, 1.0, false);
	TestFalse(TEXT("closed step returns false"), Moving);
	TestEqual(TEXT("closed angle unchanged"), Door.AngleDeg, 0.0, 1e-9);
	TestEqual(TEXT("closed state unchanged"), (int)Door.State, (int)EMwDoorState::Closed);

	// Opening with 0.25 s steps reaches 90 after 4 steps
	Door.State = EMwDoorState::Opening;
	Door.AngleDeg = 0.0;
	Moving = MwDoorStep(Door, 0.25, false);
	TestTrue(TEXT("step1 moving"), Moving);
	TestEqual(TEXT("angle step1"), Door.AngleDeg, 22.5, 1e-9);
	Moving = MwDoorStep(Door, 0.25, false);
	TestTrue(TEXT("step2 moving"), Moving);
	TestEqual(TEXT("angle step2"), Door.AngleDeg, 45.0, 1e-9);
	Moving = MwDoorStep(Door, 0.25, false);
	TestTrue(TEXT("step3 moving"), Moving);
	TestEqual(TEXT("angle step3"), Door.AngleDeg, 67.5, 1e-9);
	Moving = MwDoorStep(Door, 0.25, false);
	TestFalse(TEXT("step4 not moving"), Moving);
	TestEqual(TEXT("angle step4"), Door.AngleDeg, 90.0, 1e-9);
	TestEqual(TEXT("state Open"), (int)Door.State, (int)EMwDoorState::Open);

	// Step larger than rest clamps at 90
	Door.State = EMwDoorState::Opening;
	Door.AngleDeg = 0.0;
	Moving = MwDoorStep(Door, 2.0, false);
	TestFalse(TEXT("large step finished"), Moving);
	TestEqual(TEXT("angle clamped"), Door.AngleDeg, 90.0, 1e-9);
	TestEqual(TEXT("state Open after large step"), (int)Door.State, (int)EMwDoorState::Open);

	// Closing symmetric to 0
	Door.State = EMwDoorState::Closing;
	Door.AngleDeg = 90.0;
	Moving = MwDoorStep(Door, 0.25, false);
	TestTrue(TEXT("close step1 moving"), Moving);
	TestEqual(TEXT("close angle1"), Door.AngleDeg, 67.5, 1e-9);
	Moving = MwDoorStep(Door, 0.25, false);
	TestTrue(TEXT("close step2 moving"), Moving);
	TestEqual(TEXT("close angle2"), Door.AngleDeg, 45.0, 1e-9);
	Moving = MwDoorStep(Door, 0.25, false);
	TestTrue(TEXT("close step3 moving"), Moving);
	TestEqual(TEXT("close angle3"), Door.AngleDeg, 22.5, 1e-9);
	Moving = MwDoorStep(Door, 0.25, false);
	TestFalse(TEXT("close step4 finished"), Moving);
	TestEqual(TEXT("close angle4"), Door.AngleDeg, 0.0, 1e-9);
	TestEqual(TEXT("state Closed"), (int)Door.State, (int)EMwDoorState::Closed);

	// Blocked while opening at 45
	Door.State = EMwDoorState::Opening;
	Door.AngleDeg = 45.0;
	Moving = MwDoorStep(Door, 0.1, true);
	TestTrue(TEXT("blocked moving"), Moving);
	TestEqual(TEXT("angle stays on block"), Door.AngleDeg, 45.0, 1e-9);
	TestEqual(TEXT("state flipped to Closing"), (int)Door.State, (int)EMwDoorState::Closing);
	// then closes
	Moving = MwDoorStep(Door, 0.5, false);
	TestFalse(TEXT("closes to zero"), Moving);
	TestEqual(TEXT("angle zero after close"), Door.AngleDeg, 0.0, 1e-9);
	TestEqual(TEXT("state Closed after close"), (int)Door.State, (int)EMwDoorState::Closed);

	// Blocked while closing becomes Opening
	Door.State = EMwDoorState::Closing;
	Door.AngleDeg = 30.0;
	Moving = MwDoorStep(Door, 0.1, true);
	TestTrue(TEXT("blocked closing moving"), Moving);
	TestEqual(TEXT("angle stays on block close"), Door.AngleDeg, 30.0, 1e-9);
	TestEqual(TEXT("state Opening after block"), (int)Door.State, (int)EMwDoorState::Opening);

	// Use while opening at 30 then stepping goes down
	Door.State = EMwDoorState::Opening;
	Door.AngleDeg = 30.0;
	MwDoorUse(Door);
	TestEqual(TEXT("use flips to Closing"), (int)Door.State, (int)EMwDoorState::Closing);
	Moving = MwDoorStep(Door, 0.1, false);
	TestTrue(TEXT("moving down after use"), Moving);
	TestTrue(TEXT("angle decreased"), Door.AngleDeg < 30.0);

	// Labels
	Door.State = EMwDoorState::Closed;
	TestEqual(TEXT("label Closed"), MwDoorUseLabel(Door), TEXT("Open"));
	Door.State = EMwDoorState::Closing;
	TestEqual(TEXT("label Closing"), MwDoorUseLabel(Door), TEXT("Open"));
	Door.State = EMwDoorState::Opening;
	TestEqual(TEXT("label Opening"), MwDoorUseLabel(Door), TEXT("Close"));
	Door.State = EMwDoorState::Open;
	TestEqual(TEXT("label Open"), MwDoorUseLabel(Door), TEXT("Close"));

	return true;
}
