#include "Data/MwSceneRules.h"
#include "Data/MwSceneSource.h"
#include "Data/MwTerrain.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

// Runtime step 9. The terrain and the scene themselves are checked against the cache of the whole game by
// mw.verify_terrain and mw.verify_scene; this test covers the rules around them. Interior file names are the values
// of tools/tes3tool/scene.py interior_file_name.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwNoCacheTest, "MorrowindUE.Data.NoCache", MW_TEST_FLAGS)

bool FMwNoCacheTest::RunTest(const FString&)
{
	TestEqual(TEXT("interior file"), MwInteriorFileName(TEXT("Seyda Neen, Census and Excise Office")),
		FString(TEXT("interior/seyda_neen_census_and_excise_office_aefcae0a.cell.json")));
	TestEqual(TEXT("interior file with dots"), MwInteriorFileName(TEXT("Vivec, St. Olms Haunted Manor")),
		FString(TEXT("interior/vivec_st_olms_haunted_manor_7cd51363.cell.json")));
	TestEqual(TEXT("interior file with an apostrophe"), MwInteriorFileName(TEXT("ken's test hole")),
		FString(TEXT("interior/ken_s_test_hole_2790bab8.cell.json")));

	FIntPoint Grid;
	TestTrue(TEXT("terrain key parses"), MwTerrainGridOfKey(MwTerrainKey(FIntPoint(-2, -9)), Grid));
	TestEqual(TEXT("terrain grid"), Grid, FIntPoint(-2, -9));
	TestTrue(TEXT("positive terrain key parses"), MwTerrainGridOfKey(TEXT("terrain/terrain_12_3.glb"), Grid));
	TestEqual(TEXT("positive terrain grid"), Grid, FIntPoint(12, 3));
	TestFalse(TEXT("a model key is no terrain"), MwTerrainGridOfKey(TEXT("x/ex_common_house.glb"), Grid));
	TestFalse(TEXT("a broken terrain key"), MwTerrainGridOfKey(TEXT("terrain/terrain_a_b.glb"), Grid));

	const TSet<FIntPoint> Land = {FIntPoint(0, 0), FIntPoint(1, 0), FIntPoint(0, 1)};
	TestEqual(TEXT("open sides of the corner cell"), int32(MwTerrainOpenSides(Land, FIntPoint(0, 0))), int32(MwSideSouth | MwSideWest));
	TestEqual(TEXT("open sides of the east cell"), int32(MwTerrainOpenSides(Land, FIntPoint(1, 0))), int32(MwSideNorth | MwSideEast | MwSideSouth));
	TestEqual(TEXT("open sides of a lone cell"), int32(MwTerrainOpenSides(Land, FIntPoint(5, 5))),
		int32(MwSideNorth | MwSideEast | MwSideSouth | MwSideWest));

	FMwContent Empty;
	FMwGlbMesh Mesh;
	TMap<FName, FMwSlotDesc> Slots;
	FString Error;
	TestFalse(TEXT("no LAND fails"), MwBuildTerrain(Empty, FIntPoint(0, 0), 0, Mesh, Slots, Error));
	TestFalse(TEXT("no LAND has an error"), Error.IsEmpty());
	FMwSceneDesc Scene;
	Error.Reset();
	TestFalse(TEXT("broken scene file fails"), MwSceneFromConfig(TEXT("{"), Empty, Scene, Error));
	TestFalse(TEXT("broken scene file has an error"), Error.IsEmpty());
	Error.Reset();
	TestFalse(TEXT("unknown cell fails"), MwSceneFromConfig(TEXT("{\"name\": \"s\", \"cells\": [[1, 2]]}"), Empty, Scene, Error));
	TestTrue(TEXT("unknown cell is named"), Error.Contains(TEXT("1,2")));
	return true;
}
