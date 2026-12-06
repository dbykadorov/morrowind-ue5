#include "Data/MwCellDoc.h"
#include "Data/MwCoords.h"
#include "Data/MwScene.h"
#include "Game/MwGameInstance.h"
#include "Misc/AutomationTest.h"
#include "Tests/MwTestUtil.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwDoorTest, "MorrowindUE.Game.Door", MW_TEST_FLAGS)

bool FMwDoorTest::RunTest(const FString&)
{
	FString Text, Error;
	FMwSceneDesc Scene;
	TestTrue(TEXT("scene file"), FFileHelper::LoadFileToString(Text, *FPaths::Combine(MwTest::FixtureDir(), TEXT("cache/scenes/fixture.json"))));
	TestTrue(TEXT("scene parses"), MwParseScene(Text, Scene, Error));
	FMwCellDoc Room;
	TestTrue(TEXT("room file"), FFileHelper::LoadFileToString(Text, *FPaths::Combine(MwTest::FixtureDir(), TEXT("cache/cells/interior/test_room_4fd8df83.cell.json"))));
	TestTrue(TEXT("room parses"), MwParseCellDoc(Text, Room, Error));
	TArray<FMwDoorDesc> Doors;
	for (const FMwRef& Ref : Room.Refs)
	{
		if (Ref.Door.IsSet())
		{
			Doors.Add(Ref.Door.GetValue());
		}
	}
	if (!TestTrue(TEXT("the room has its three doors"), Doors.Num() == 3))
	{
		return false;
	}
	const FMwCellIndex& Index = Scene.Index;

	// The way out of Test Room: the island at 4096,4096 - cell 0,0, named "Fixture" in the index.
	const FMwDoorDesc& Out = Doors[0];
	TestEqual(TEXT("exit label: island name by grid"), MwDoorLabel(Out, Index), FString(TEXT("Fixture")));
	const FMwTravelTarget Exit = MwTravelFromDoor(Out, Index);
	TestTrue(TEXT("exit: island"), Exit.Kind == EMwCellKind::Exterior);
	TestEqual(TEXT("exit: grid of the destination"), Exit.Grid, FIntPoint(0, 0));
	TestEqual(TEXT("exit: name"), Exit.Name, FString(TEXT("Fixture")));
	TestTrue(TEXT("exit: position"), Exit.PosMw.IsSet() && Exit.PosMw.GetValue().Equals(FVector(4096, 4096, 100)));
	TestTrue(TEXT("exit: rotation"), Exit.RotDeg.IsSet() && Exit.RotDeg.GetValue().Equals(FVector(0, 0, 90)));
	TestEqual(TEXT("exit: map"), MwTravelMap(Exit), FString(MwExteriorMap));

	// A door into a cell the index does not know: "unknown cell", no travel.
	TestEqual(TEXT("unknown label"), MwDoorLabel(Doors[1], Index), FString(TEXT("unknown cell")));
	TestTrue(TEXT("unknown: no travel"), MwTravelFromDoor(Doors[1], Index).Kind == EMwCellKind::None);

	// A door into the room itself (any case in the record): the interior's name as in the ESM, its file.
	FMwDoorDesc In;
	In.Cell = TEXT("test ROOM");
	In.Pos = FVector(10, -20, 30);
	In.RotDeg = FVector(0, 0, 180);
	TestEqual(TEXT("interior label"), MwDoorLabel(In, Index), FString(TEXT("Test Room")));
	const FMwTravelTarget Enter = MwTravelFromDoor(In, Index);
	TestTrue(TEXT("enter: interior"), Enter.Kind == EMwCellKind::Interior);
	TestEqual(TEXT("enter: name"), Enter.Name, FString(TEXT("Test Room")));
	TestEqual(TEXT("enter: file"), Enter.File, FString(TEXT("interior/test_room_4fd8df83.cell.json")));
	TestTrue(TEXT("enter: position"), Enter.PosMw.IsSet() && Enter.PosMw.GetValue().Equals(FVector(10, -20, 30)));
	TestTrue(TEXT("enter: rotation"), Enter.RotDeg.IsSet() && Enter.RotDeg.GetValue().Equals(FVector(0, 0, 180)));

	// An island door to a cell of the scene without a name: the grid. The fixture's only cell is named, so the
	// index gets one more cell of the scene, as a scene with unnamed wilderness cells has.
	FMwCellIndex Wilderness = Index;
	Wilderness.ExteriorGrids.Add(FIntPoint(-1, 2));
	FMwDoorDesc Wild;
	Wild.Pos = FVector(-100, 2.5 * MwCoords::CellSize, 0);
	TestEqual(TEXT("unnamed island cell"), MwDoorLabel(Wild, Wilderness), FString(TEXT("-1,2")));
	const FMwTravelTarget WildTarget = MwTravelFromDoor(Wild, Wilderness);
	TestTrue(TEXT("unnamed: island"), WildTarget.Kind == EMwCellKind::Exterior);
	TestEqual(TEXT("unnamed: grid"), WildTarget.Grid, FIntPoint(-1, 2));
	TestEqual(TEXT("unnamed: no name"), WildTarget.Name, FString());

	// An island door to a grid outside the scene: "unknown cell", no travel.
	TestEqual(TEXT("grid outside the scene: label"), MwDoorLabel(Wild, Index), FString(TEXT("unknown cell")));
	TestTrue(TEXT("grid outside the scene: no travel"), MwTravelFromDoor(Wild, Index).Kind == EMwCellKind::None);

	// Where the pawn stands after the travel: the destination at eye height.
	TestEqual(TEXT("pawn at eye height"), MwPawnAt(FVector(4096, 4096, 100)), MwCoords::ToUePosition(FVector(4096, 4096, 100)) + FVector(0, 0, 120));
	return true;
}
