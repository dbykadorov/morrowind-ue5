#include "Data/MwRing.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwRingTest, "MorrowindUE.Data.Ring", MW_TEST_FLAGS)

bool FMwRingTest::RunTest(const FString&)
{
	TSet<FIntPoint> Scene;
	for (int32 X = -3; X <= 3; ++X)
	{
		for (int32 Y = -3; Y <= 3; ++Y)
		{
			Scene.Add(FIntPoint(X, Y));
		}
	}
	const TArray<FIntPoint> Full = MwRing::Wanted(FIntPoint(0, 0), 2, Scene);
	TestEqual(TEXT("5x5 inside the scene"), Full.Num(), 25);
	TestEqual(TEXT("nearest first"), Full[0], FIntPoint(0, 0));
	TestEqual(TEXT("then the four sides"), FIntPoint(FMath::Abs(Full[1].X) + FMath::Abs(Full[1].Y), 0), FIntPoint(1, 0));
	TestEqual(TEXT("corners last"), FIntPoint(FMath::Abs(Full.Last().X), FMath::Abs(Full.Last().Y)), FIntPoint(2, 2));
	for (int32 I = 1; I < Full.Num(); ++I)
	{
		TestTrue(TEXT("sorted by distance"), (Full[I - 1] - FIntPoint(0, 0)).SizeSquared() <= (Full[I] - FIntPoint(0, 0)).SizeSquared());
	}
	TestEqual(TEXT("same order every time"), MwRing::Wanted(FIntPoint(0, 0), 2, Scene), Full);

	TestEqual(TEXT("cut by the edge of the scene"), MwRing::Wanted(FIntPoint(3, 3), 2, Scene).Num(), 9);
	TestEqual(TEXT("outside the island: nothing"), MwRing::Wanted(FIntPoint(100, 100), 2, Scene).Num(), 0);
	TestEqual(TEXT("empty scene"), MwRing::Wanted(FIntPoint(0, 0), 2, TSet<FIntPoint>()).Num(), 0);

	const TArray<FIntPoint> Loaded = {FIntPoint(0, 0), FIntPoint(3, 0), FIntPoint(4, 0), FIntPoint(-4, 4), FIntPoint(3, -3)};
	const TArray<FIntPoint> Out = MwRing::Outside(FIntPoint(0, 0), 3, Loaded);
	TestEqual(TEXT("outside 7x7"), Out, TArray<FIntPoint>({FIntPoint(4, 0), FIntPoint(-4, 4)}));
	TestEqual(TEXT("nothing loaded"), MwRing::Outside(FIntPoint(0, 0), 3, {}).Num(), 0);
	return true;
}
