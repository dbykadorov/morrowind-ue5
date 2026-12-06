#include "Data/MwScene.h"
#include "Data/MwCellDoc.h"
#include "Data/MwLight.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSceneTest, "MorrowindUE.Data.Scene", MW_TEST_FLAGS)

bool FMwSceneTest::RunTest(const FString&)
{
	FString Text, Error;
	FFileHelper::LoadFileToString(Text, *FPaths::Combine(MwTest::FixtureDir(), TEXT("cache/scenes/fixture.json")));
	FMwSceneDesc Scene;
	TestTrue(TEXT("scene parses"), MwParseScene(Text, Scene, Error));
	TestEqual(TEXT("name"), Scene.Name, FString(TEXT("fixture")));
	TestEqual(TEXT("cells"), Scene.Cells.Num(), 1);
	TestEqual(TEXT("start"), Scene.PlayerStartMw, FVector(100, 200, 50));
	TestEqual(TEXT("rot_z"), Scene.PlayerRotZ, 90.0);
	TestTrue(TEXT("skip"), Scene.SkipKeys.Contains(TEXT("x/skipped.nif")));
	TestEqual(TEXT("no collision models"), Scene.NoCollisionKeys.Num(), 1);
	TestTrue(TEXT("no collision model"), Scene.NoCollisionKeys.Contains(TEXT("x/grass.nif")));
	TestEqual(TEXT("index interiors"), Scene.Index.InteriorFiles.Num(), 1);
	TestTrue(TEXT("interior file under cells/interior"), Scene.Index.InteriorFiles.FindRef(TEXT("test room")).StartsWith(TEXT("interior/test_room_")));
	TestEqual(TEXT("exterior name"), Scene.Index.ExteriorNames.FindRef(TEXT("fixture")), FIntPoint(0, 0));
	TestTrue(TEXT("exterior grid"), Scene.Index.ExteriorGrids.Contains(FIntPoint(0, 0)));
	{
		const FMwDoorDesc* Entry = Scene.Index.InteriorEntries.Find(TEXT("test room"));
		TestTrue(TEXT("entry exists"), Entry != nullptr);
		if (Entry)
		{
			TestEqual(TEXT("entry pos"), Entry->Pos, FVector(100, 200, 50));
			TestEqual(TEXT("entry rot"), Entry->RotDeg, FVector(0, 0, 90));
		}
	}

	// A scene description of the previous format is rejected with the way out.
	FMwSceneDesc Old;
	TestFalse(TEXT("scene v1"), MwParseScene(TEXT("{\"format_version\": 1, \"name\": \"x\", \"cells\": []}"), Old, Error));
	TestTrue(TEXT("scene v1 says run extract"), Error.Contains(TEXT("run pipeline.py extract")));

	// MwFindCell: names (any case, interiors first), grids of the scene, nothing else.
	FMwSceneDesc World;
	TestTrue(TEXT("index scene parses"), MwParseScene(TEXT("{\"format_version\": 3, \"name\": \"w\", \"cells\": [[-2, -9], [3, 4]], \"index\": {"
		"\"interiors\": [{\"name\": \"Vivec, Arena\", \"file\": \"interior/vivec_arena_1.cell.json\"}, {\"name\": \"Vivec\", \"file\": \"interior/vivec_2.cell.json\"}],"
		"\"exterior_names\": [{\"name\": \"Vivec\", \"grid\": [3, 4]}, {\"name\": \"Seyda Neen\", \"grid\": [-2, -9]}]}}"), World, Error));
	FMwCellLookup Hit = MwFindCell(World.Index, TEXT("vivec, arena"));
	TestTrue(TEXT("interior by lower-case name"), Hit.Kind == EMwCellKind::Interior && Hit.File == TEXT("interior/vivec_arena_1.cell.json"));
	TestEqual(TEXT("interior name keeps its case"), Hit.Name, FString(TEXT("Vivec, Arena")));
	Hit = MwFindCell(World.Index, TEXT("VIVEC, ARENA"));
	TestTrue(TEXT("interior in any case"), Hit.Kind == EMwCellKind::Interior);
	Hit = MwFindCell(World.Index, TEXT("Vivec"));
	TestTrue(TEXT("interior wins over the island name"), Hit.Kind == EMwCellKind::Interior && Hit.File == TEXT("interior/vivec_2.cell.json"));
	Hit = MwFindCell(World.Index, TEXT("Seyda Neen"));
	TestTrue(TEXT("island name"), Hit.Kind == EMwCellKind::Exterior && Hit.Grid == FIntPoint(-2, -9));
	TestEqual(TEXT("island name keeps its case"), Hit.Name, FString(TEXT("Seyda Neen")));
	Hit = MwFindCell(World.Index, TEXT("-2,-9"));
	TestTrue(TEXT("grid with comma"), Hit.Kind == EMwCellKind::Exterior && Hit.Grid == FIntPoint(-2, -9));
	TestEqual(TEXT("a grid has no name"), Hit.Name, FString());
	Hit = MwFindCell(World.Index, TEXT("-2 -9"));
	TestTrue(TEXT("grid with space"), Hit.Kind == EMwCellKind::Exterior && Hit.Grid == FIntPoint(-2, -9));
	Hit = MwFindCell(World.Index, TEXT("3, 4"));
	TestTrue(TEXT("unnamed grid of the scene"), Hit.Kind == EMwCellKind::Exterior && Hit.Grid == FIntPoint(3, 4));
	TestTrue(TEXT("unknown name"), MwFindCell(World.Index, TEXT("Nowhere")).Kind == EMwCellKind::None);
	TestTrue(TEXT("grid outside the scene"), MwFindCell(World.Index, TEXT("999,999")).Kind == EMwCellKind::None);
	TestTrue(TEXT("empty"), MwFindCell(World.Index, TEXT("")).Kind == EMwCellKind::None);

	FMwSceneDesc Broken;
	TestFalse(TEXT("not json"), MwParseScene(TEXT("{not json"), Broken, Error));
	TestFalse(TEXT("error text"), Error.IsEmpty());
	TestFalse(TEXT("wrong version"), MwParseScene(TEXT("{\"format_version\": 7, \"name\": \"x\", \"cells\": []}"), Broken, Error));

	FFileHelper::LoadFileToString(Text, *FPaths::Combine(MwTest::FixtureDir(), TEXT("cache/cells/0_0.cell.json")));
	FMwCellDoc Cell;
	TestTrue(TEXT("cell parses"), MwParseCellDoc(Text, Cell, Error));
	TestEqual(TEXT("refs"), Cell.Refs.Num(), 11);
	TestTrue(TEXT("grid"), Cell.Grid.IsSet() && *Cell.Grid == FIntPoint(0, 0));
	TestFalse(TEXT("island has no interior"), Cell.Interior.IsSet());
	TestTrue(TEXT("land"), Cell.bHasLand);
	TestEqual(TEXT("ref rot"), Cell.Refs[0].RotDeg, FVector(0, 0, 45));
	if (TestTrue(TEXT("lantern light"), Cell.Refs[7].Light.IsSet()))
	{
		TestEqual(TEXT("light radius"), Cell.Refs[7].Light->Radius, 256.0);
		TestTrue(TEXT("light color"), Cell.Refs[7].Light->Color.Equals(FLinearColor(1.0f, 0.5f, 0.25f)));
		TestEqual(TEXT("light flags"), Cell.Refs[7].Light->Flags, MwLight::Flicker);
	}
	TestFalse(TEXT("box has no light"), Cell.Refs[0].Light.IsSet());
	TestFalse(TEXT("box has no door"), Cell.Refs[0].Door.IsSet());
	FMwCellDoc OldCell;
	TestFalse(TEXT("cell v1 rejected"), MwParseCellDoc(TEXT("{\"format_version\": 1, \"grid\": {\"x\": 0, \"y\": 0}, \"refs\": []}"), OldCell, Error));
	TestFalse(TEXT("cell v2 rejected"), MwParseCellDoc(TEXT("{\"format_version\": 2, \"grid\": {\"x\": 0, \"y\": 0}, \"refs\": []}"), OldCell, Error));
	TestTrue(TEXT("cell v2 says run extract"), Error.Contains(TEXT("run pipeline.py extract")));

	// An interior: no grid, environment, doors.
	FFileHelper::LoadFileToString(Text, *FPaths::Combine(MwTest::FixtureDir(), TEXT("cache/cells"), Scene.Index.InteriorFiles.FindRef(TEXT("test room"))));
	FMwCellDoc Room;
	const bool bRoomOk = MwParseCellDoc(Text, Room, Error);
	TestTrue(TEXT("interior parses: ") + Error, bRoomOk);
	TestFalse(TEXT("interior has no grid"), Room.Grid.IsSet());
	TestFalse(TEXT("interior has no land"), Room.bHasLand);
	if (TestTrue(TEXT("interior environment"), Room.Interior.IsSet()))
	{
		TestEqual(TEXT("name"), Room.Interior->Name, FString(TEXT("Test Room")));
		TestTrue(TEXT("ambient"), Room.Interior->Ambient.Equals(FLinearColor(0.1f, 0.2f, 0.3f)));
		TestEqual(TEXT("fog density"), Room.Interior->FogDensity, 1.09);
		TestTrue(TEXT("water"), Room.Interior->WaterHeight.IsSet() && *Room.Interior->WaterHeight == 48.0);
	}
	TestEqual(TEXT("interior refs"), Room.Refs.Num(), 9);
	if (TestTrue(TEXT("light without model"), Room.Refs[0].Light.IsSet()))
	{
		TestEqual(TEXT("light flags"), Room.Refs[0].Light->Flags, MwLight::PulseSlow | MwLight::Negative);
	}
	TestEqual(TEXT("off by default bit"), Room.Refs[1].Light->Flags, MwLight::OffByDefault);
	if (TestTrue(TEXT("door out"), Room.Refs[2].Door.IsSet()))
	{
		TestEqual(TEXT("door out target"), Room.Refs[2].Door->Cell, FString());
		TestEqual(TEXT("door out pos"), Room.Refs[2].Door->Pos, FVector(4096, 4096, 100));
		TestEqual(TEXT("door out rot"), Room.Refs[2].Door->RotDeg, FVector(0, 0, 90));
	}
	if (TestTrue(TEXT("door far"), Room.Refs[3].Door.IsSet()))
	{
		TestEqual(TEXT("door far target"), Room.Refs[3].Door->Cell, FString(TEXT("Nowhere Cell")));
	}
	FMwCellDoc Dry;
	TestTrue(TEXT("water_height null parses"), MwParseCellDoc(TEXT("{\"format_version\": 3, \"grid\": null, \"interior\": {\"name\": \"n\", \"ambient\": [0, 0, 0], \"sunlight\": [0, 0, 0], \"fog_color\": [0, 0, 0], \"fog_density\": 0, \"water_height\": null}, \"refs\": []}"), Dry, Error));
	TestTrue(TEXT("dry interior"), Dry.Interior.IsSet() && !Dry.Interior->WaterHeight.IsSet());

	// Valid JSON, bad structure: must be rejected with a message, never crash.
	const TCHAR* BadScenes[] = {
		TEXT("{\"format_version\": 3, \"name\": \"x\", \"cells\": [[0]]}"),
		TEXT("{\"format_version\": 3, \"name\": \"x\", \"cells\": [5]}"),
		TEXT("{\"format_version\": 3, \"cells\": []}"),
		TEXT("{\"format_version\": 3, \"name\": \"x\"}"),
		TEXT("{\"format_version\": 3, \"name\": \"x\", \"cells\": []}"), // no index
		TEXT("{\"format_version\": 3, \"name\": \"x\", \"cells\": [], \"index\": {\"interiors\": [{\"name\": \"a\"}], \"exterior_names\": []}}"),
		TEXT("{\"format_version\": 3, \"name\": \"x\", \"cells\": [], \"index\": {\"interiors\": [], \"exterior_names\": [{\"name\": \"a\", \"grid\": [1]}]}}"),
	};
	for (const TCHAR* Bad : BadScenes)
	{
		Error.Empty();
		TestFalse(Bad, MwParseScene(Bad, Broken, Error));
		TestFalse(FString(Bad) + TEXT(" error"), Error.IsEmpty());
	}
	const TCHAR* BadCells[] = {
		TEXT("{\"format_version\": 3, \"refs\": []}"),
		TEXT("{\"format_version\": 3, \"grid\": {\"x\": 0, \"y\": 0}, \"refs\": {}}"),
		TEXT("{\"format_version\": 3, \"grid\": {\"x\": 0, \"y\": 0}}"),
		TEXT("{\"format_version\": 3, \"grid\": {\"x\": 0, \"y\": 0}, \"refs\": [3]}"),
		TEXT("{\"format_version\": 3, \"grid\": {\"x\": 0, \"y\": 0}, \"refs\": [{\"id\": \"a\", \"base_id\": \"a\", \"record_type\": \"STAT\", \"model_path\": \"m.nif\", \"rot\": {\"x\": 0, \"y\": 0, \"z\": 0}}]}"),
		TEXT("{\"format_version\": 3, \"grid\": null, \"refs\": []}"),
		TEXT("{\"format_version\": 3, \"grid\": null, \"interior\": {\"name\": \"n\"}, \"refs\": []}"),
		TEXT("{\"format_version\": 3, \"grid\": {\"x\": 0, \"y\": 0}, \"refs\": [{\"id\": \"a\", \"base_id\": \"a\", \"record_type\": \"LIGH\", \"model_path\": \"\", \"pos\": {\"x\": 0, \"y\": 0, \"z\": 0}, \"rot\": {\"x\": 0, \"y\": 0, \"z\": 0}, \"light\": {\"radius\": 1}}]}"),
		TEXT("{\"format_version\": 3, \"grid\": {\"x\": 0, \"y\": 0}, \"refs\": [{\"id\": \"a\", \"base_id\": \"a\", \"record_type\": \"DOOR\", \"model_path\": \"d.nif\", \"pos\": {\"x\": 0, \"y\": 0, \"z\": 0}, \"rot\": {\"x\": 0, \"y\": 0, \"z\": 0}, \"door\": {\"pos\": {\"x\": 0, \"y\": 0, \"z\": 0}}}]}"),
	};
	for (const TCHAR* Bad : BadCells)
	{
		Error.Empty();
		FMwCellDoc BadCell;
		TestFalse(Bad, MwParseCellDoc(Bad, BadCell, Error));
		TestFalse(FString(Bad) + TEXT(" error"), Error.IsEmpty());
	}
	return true;
}
