#include "Data/MwCoords.h"
#include "Misc/AutomationTest.h"
#include "Tests/MwTestUtil.h"
#include "World/MwFlyPlan.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwFlyPlanTest, "MorrowindUE.World.FlyPlan", MW_TEST_FLAGS)

namespace
{
	// Cells the straight line From-To flies over, sampled every quarter cell (the distance is UE cm, a cell is
	// CellSize Morrowind units = CellSize * UnitsToCm cm).
	int32 FlyCellsCrossed(const FVector& From, const FVector& To)
	{
		const int32 Steps = FMath::Max(1, FMath::CeilToInt(FVector::Distance(From, To) / (MwCoords::CellSize * MwCoords::UnitsToCm * 0.25)));
		TSet<FIntPoint> Cells;
		for (int32 Step = 0; Step <= Steps; ++Step)
		{
			const FVector Point = FMath::Lerp(From, To, static_cast<double>(Step) / Steps);
			Cells.Add(MwCoords::GridOf(MwCoords::ToMwPosition(Point)));
		}
		return Cells.Num();
	}

	void FlyPlanLegs(FAutomationTestBase& T, const TArray<FString>& Args, int32 ExpectedLegs)
	{
		const FString Text = FString::Join(Args, TEXT(" "));
		const FMwFlyPlan Plan = MwFlyPlanFor(Args, FMwFlyDefaultSpeed);
		T.TestEqual(TEXT("legs of [") + Text + TEXT("]"), Plan.Legs, ExpectedLegs);
		T.TestEqual(TEXT("mode of [") + Text + TEXT("]"), Plan.Mode, FString(TEXT("full")));
		T.TestEqual(TEXT("no short leg of [") + Text + TEXT("]"), Plan.ShortCm, 0.0);
	}
}

bool FMwFlyPlanTest::RunTest(const FString&)
{
	// Plain mw.fly: the whole route, as before the short mode.
	FlyPlanLegs(*this, {}, FMwFlyFullLegs);
	FlyPlanLegs(*this, { TEXT("quit") }, FMwFlyFullLegs);
	FlyPlanLegs(*this, { TEXT("speed=5000") }, FMwFlyFullLegs);
	// A legs= that is not a leg of the route changes nothing: the whole route stays.
	FlyPlanLegs(*this, { TEXT("legs=") }, FMwFlyFullLegs);
	FlyPlanLegs(*this, { TEXT("legs=two") }, FMwFlyFullLegs);
	FlyPlanLegs(*this, { TEXT("legs=0") }, FMwFlyFullLegs);
	FlyPlanLegs(*this, { TEXT("legs=-2") }, FMwFlyFullLegs);
	FlyPlanLegs(*this, { TEXT("legs=99") }, FMwFlyFullLegs);
	// 'short' is a word of its own, not a prefix and not a value.
	FlyPlanLegs(*this, { TEXT("shorty=1") }, FMwFlyFullLegs);
	FlyPlanLegs(*this, { TEXT("legs=short") }, FMwFlyFullLegs);

	for (int32 Legs = 1; Legs <= FMwFlyFullLegs; ++Legs)
	{
		FlyPlanLegs(*this, { FString::Printf(TEXT("legs=%d"), Legs) }, Legs);
	}
	// The last legs= wins, like speed=.
	FlyPlanLegs(*this, { TEXT("legs=3"), TEXT("legs=2") }, 2);

	// short: one leg of FMwFlyShortSeconds seconds at the speed of the run.
	{
		const FMwFlyPlan Plan = MwFlyPlanFor({ TEXT("short") }, FMwFlyDefaultSpeed);
		TestEqual(TEXT("short mode"), Plan.Mode, FString(TEXT("short")));
		TestEqual(TEXT("short is one leg"), Plan.Legs, 1);
		TestEqual(TEXT("short seconds at the default speed"), Plan.ShortCm / FMwFlyDefaultSpeed, FMwFlyShortSeconds, 1e-6);
	}
	{
		const FMwFlyPlan Plan = MwFlyPlanFor({ TEXT("short"), TEXT("speed=3000") }, 3000.0);
		TestEqual(TEXT("short length at speed=3000"), Plan.ShortCm, FMwFlyShortSeconds * 3000.0, 1e-6);
	}
	{
		// short wins over legs=.
		const FMwFlyPlan Plan = MwFlyPlanFor({ TEXT("legs=3"), TEXT("short") }, FMwFlyDefaultSpeed);
		TestEqual(TEXT("short over legs=: mode"), Plan.Mode, FString(TEXT("short")));
		TestEqual(TEXT("short over legs=: legs"), Plan.Legs, 1);
		TestEqual(TEXT("short over legs=: length"), Plan.ShortCm, FMwFlyShortSeconds * FMwFlyDefaultSpeed, 1e-6);
	}

	// The route and the short leg.
	{
		TestEqual(TEXT("legs of the route table"), static_cast<int32>(UE_ARRAY_COUNT(MwFlyRoute)) - 1, FMwFlyFullLegs);
		const FMwFlyPlan Plan = MwFlyPlanFor({ TEXT("short") }, FMwFlyDefaultSpeed);
		const FVector Start = MwFlyWaypointUe(MwFlyRoute[0]);
		const FVector End = MwFlyShortTarget(Plan);
		TestEqual(TEXT("the short leg is the planned length"), FVector::Distance(Start, End), Plan.ShortCm, 1e-3);
		// The first leg of the route is only 40 s at the default speed, so the short leg runs past its end point.
		TestTrue(TEXT("the short leg runs past the first leg of the route"),
			FVector::Distance(Start, End) > FVector::Distance(Start, MwFlyWaypointUe(MwFlyRoute[1])));
		// Enough cells to load and unload on it.
		const int32 Cells = FlyCellsCrossed(Start, End);
		TestTrue(*(TEXT("the short leg crosses at least 8 cells, got ") + FString::FromInt(Cells)), Cells >= 8);
		// The whole route is unchanged: about 6 minutes at the default speed.
		double Seconds = 0.0;
		for (int32 Point = 1; Point < static_cast<int32>(UE_ARRAY_COUNT(MwFlyRoute)); ++Point)
		{
			Seconds += FVector::Distance(MwFlyWaypointUe(MwFlyRoute[Point - 1]), MwFlyWaypointUe(MwFlyRoute[Point])) / FMwFlyDefaultSpeed;
		}
		TestEqual(TEXT("seconds of the whole route"), Seconds, 352.0, 10.0);
	}
	return true;
}
