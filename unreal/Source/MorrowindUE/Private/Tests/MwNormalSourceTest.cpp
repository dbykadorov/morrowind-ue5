#include "Misc/AutomationTest.h"
#include "Tests/MwTestUtil.h"
#include "World/MwNormals.h"

// Where the learned normal maps of the remaster come from (runtime step 33 M1): the folder of their PNGs under
// <cache>/materials for a NormalSource, and the Kind of the source written in the stamp of the BC5 cache.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwNormalSourceTest, "MorrowindUE.World.NormalSource", MW_TEST_FLAGS)

bool FMwNormalSourceTest::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("source 0 has no learned PNG folder"), MwLearnedNormalFolder(0) == nullptr);
	TestTrue(TEXT("source 1 takes the DeepBump PNGs of materials/db"), FCString::Strcmp(MwLearnedNormalFolder(1), TEXT("db")) == 0);
	TestTrue(TEXT("source 2 takes the PBRify PNGs of materials/pb"), FCString::Strcmp(MwLearnedNormalFolder(2), TEXT("pb")) == 0);
	TestTrue(TEXT("source 3 has no learned PNG folder"), MwLearnedNormalFolder(3) == nullptr);
	TestTrue(TEXT("source -1 has no learned PNG folder"), MwLearnedNormalFolder(-1) == nullptr);

	TestEqual(TEXT("a mod's normal map is kind 3"), MwNormalKind(true, 2, true), 3u);
	TestEqual(TEXT("a DeepBump PNG is kind 2"), MwNormalKind(false, 1, true), 2u);
	TestEqual(TEXT("a PBRify PNG is kind 4"), MwNormalKind(false, 2, true), 4u);
	TestEqual(TEXT("no PBRify PNG falls back to the luminance, kind 1"), MwNormalKind(false, 2, false), 1u);
	TestEqual(TEXT("source 0 is the luminance, kind 1"), MwNormalKind(false, 0, true), 1u);
	TestEqual(TEXT("no DeepBump PNG falls back to the luminance, kind 1"), MwNormalKind(false, 1, false), 1u);
	return true;
}
