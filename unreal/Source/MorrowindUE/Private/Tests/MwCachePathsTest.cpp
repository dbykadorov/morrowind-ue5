#include "Data/MwCachePaths.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwCachePathsTest, "MorrowindUE.Data.CachePaths", MW_TEST_FLAGS)

bool FMwCachePathsTest::RunTest(const FString&)
{
	const FMwCachePaths Given = FMwCachePaths::FromCommandLine(TEXT("-MWCache=\"D:/Some Dir/cache\" -MWScene=balmora"));
	TestEqual(TEXT("root"), Given.Root, FString(TEXT("D:/Some Dir/cache")));
	TestEqual(TEXT("scene"), Given.Scene, FString(TEXT("balmora")));
	TestEqual(TEXT("scene path"), Given.ScenePath(), FString(TEXT("D:/Some Dir/cache/scenes/balmora.json")));
	TestEqual(TEXT("cell path"), Given.CellPath(FIntPoint(-2, -9)), FString(TEXT("D:/Some Dir/cache/cells/-2_-9.cell.json")));
	TestEqual(TEXT("interior"), Given.InteriorPath(TEXT("interior/seyda_neen_aefcae0a.cell.json")), FString(TEXT("D:/Some Dir/cache/cells/interior/seyda_neen_aefcae0a.cell.json")));
	TestEqual(TEXT("mesh"), Given.MeshPath(TEXT("x/ex_de_ship.glb")), FString(TEXT("D:/Some Dir/cache/meshes/x/ex_de_ship.glb")));
	TestEqual(TEXT("slots"), Given.MaterialDescPath(TEXT("x/ex_de_ship.glb")), FString(TEXT("D:/Some Dir/cache/meshes/x/ex_de_ship.materials.json")));
	TestEqual(TEXT("png"), Given.TexturePngPath(TEXT("a/tx_b")), FString(TEXT("D:/Some Dir/cache/textures/a/tx_b.png")));
	TestEqual(TEXT("info"), Given.TextureInfoPath(TEXT("a/tx_b")), FString(TEXT("D:/Some Dir/cache/textures/a/tx_b.json")));

	const FMwCachePaths Default = FMwCachePaths::FromCommandLine(TEXT(""));
	TestEqual(TEXT("default scene"), Default.Scene, FString(TEXT("vvardenfell")));
	TestTrue(TEXT("default root is runtime/cache"), Default.Root.EndsWith(TEXT("runtime/cache")));
	return true;
}
