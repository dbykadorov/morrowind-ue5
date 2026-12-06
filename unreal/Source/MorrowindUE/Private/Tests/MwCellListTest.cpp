#include "Data/MwScene.h"
#include "Game/MwCellListWidget.h"
#include "Misc/AutomationTest.h"
#include "Tests/MwTestUtil.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwCellListTest, "MorrowindUE.Game.CellList", MW_TEST_FLAGS)

bool FMwCellListTest::RunTest(const FString&)
{
	FMwCellIndex Index;
	auto Interior = [&](const TCHAR* Name)
	{
		Index.InteriorFiles.Add(FString(Name).ToLower(), TEXT("interior/x.cell.json"));
		Index.InteriorDisplayNames.Add(FString(Name).ToLower(), Name);
	};
	auto Island = [&](const TCHAR* Name)
	{
		Index.ExteriorNames.Add(FString(Name).ToLower(), FIntPoint(0, 0));
		Index.ExteriorDisplayNames.Add(FString(Name).ToLower(), Name);
	};
	Interior(TEXT("Vivec, Arena"));
	Interior(TEXT("Arena Hidden Area"));
	Interior(TEXT("Vivec, Arena Pit"));
	Interior(TEXT("Balmora, Council Club"));
	Island(TEXT("Vivec"));
	Island(TEXT("Seyda Neen"));

	// Empty query: everything, alphabetical, interiors and islands together.
	const TArray<FString> All = MwFilterCells(Index, TEXT(""));
	if (!TestEqual(TEXT("all names"), All.Num(), 6))
	{
		return false;
	}
	TestEqual(TEXT("first"), All[0], FString(TEXT("Arena Hidden Area")));
	TestEqual(TEXT("last"), All.Last(), FString(TEXT("Vivec, Arena Pit")));
	TestEqual(TEXT("island before its interiors"), All[3], FString(TEXT("Vivec")));

	const TArray<FString> Arena = MwFilterCells(Index, TEXT("arena"));
	TestEqual(TEXT("arena"), Arena.Num(), 3);
	// Case-insensitive, original casing kept, interiors and an island together.
	TestEqual(TEXT("VIVEC"), MwFilterCells(Index, TEXT("VIVEC")), TArray<FString>({TEXT("Vivec"), TEXT("Vivec, Arena"), TEXT("Vivec, Arena Pit")}));
	TestEqual(TEXT("no match"), MwFilterCells(Index, TEXT("zzz")).Num(), 0);

	// At most 500, the first 500 alphabetically.
	FMwCellIndex Big;
	for (int32 I = 0; I < 700; ++I)
	{
		const FString Name = FString::Printf(TEXT("Cell %04d"), I);
		Big.InteriorFiles.Add(Name.ToLower(), TEXT("x"));
		Big.InteriorDisplayNames.Add(Name.ToLower(), Name);
	}
	const TArray<FString> Capped = MwFilterCells(Big, TEXT(""));
	TestEqual(TEXT("capped"), Capped.Num(), 500);
	TestEqual(TEXT("capped last"), Capped.Last(), FString(TEXT("Cell 0499")));
	TestEqual(TEXT("filter caps too"), MwFilterCells(Big, TEXT("cell")).Num(), 500);
	return true;
}
