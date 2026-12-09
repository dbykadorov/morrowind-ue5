#include "Data/MwOneWorld.h"
#include "Data/MwCellPlan.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwOneWorldTest, "MorrowindUE.Data.OneWorld", MW_TEST_FLAGS)

bool FMwOneWorldTest::RunTest(const FString&)
{
	// The switch on the command line.
	TestTrue(TEXT("switch on"), MwOneWorld::SwitchOn(TEXT("-MWOneWorld")));
	TestTrue(TEXT("switch among flags"), MwOneWorld::SwitchOn(TEXT("-foo -MWOneWorld -bar=1")));
	TestFalse(TEXT("no switch"), MwOneWorld::SwitchOn(TEXT("-foo")));
	TestFalse(TEXT("empty command line"), MwOneWorld::SwitchOn(TEXT("")));

	// The interior's place in the one world.
	TestEqual(TEXT("interior offset Z"), MwOneWorld::InteriorOffset().Z, -1000000.0);
	TestEqual(TEXT("interior offset slot 1 X"), MwOneWorld::InteriorOffset(1).X, 1000000.0);
	TestEqual(TEXT("interior offset slot 3 X"), MwOneWorld::InteriorOffset(3).X, 3000000.0);
	TestEqual(TEXT("interior offset slot 3 Z matches slot 0"), MwOneWorld::InteriorOffset(3).Z, MwOneWorld::InteriorOffset(0).Z);

	FMwCellDoc Doc;
	Doc.Interior.Emplace();
	FMwRef& Door = Doc.Refs.AddDefaulted_GetRef();
	Door.Id = TEXT("1");
	Door.RecordType = TEXT("DOOR");
	Door.ModelPath = TEXT("d\\door.nif");
	Door.Pos = FVector(10.0, 20.0, 30.0);
	Door.Door.Emplace();
	Door.Door->Pos = FVector(40.0, 50.0, 60.0);
	Doc.Npcs.Add({TEXT("2"), TEXT("npc"), FVector(1.0, 2.0, 3.0)});
	const FVector Offset = MwOneWorld::InteriorOffset();
	const FMwCellPlan Original = MwPlanCell(Doc, {}, {});
	const FMwCellPlan Shifted = MwPlanCell(Doc, {}, {}, nullptr, Offset);
	if (TestEqual(TEXT("one teleport door"), Shifted.Doors.Num(), 1)
		&& TestEqual(TEXT("one unshifted teleport door"), Original.Doors.Num(), 1))
	{
		TestEqual(TEXT("door mesh moved with interior"), Shifted.Doors[0].Transform.GetLocation(),
			Original.Doors[0].Transform.GetLocation() + Offset);
		TestEqual(TEXT("door destination stayed in TES3 coordinates"), Shifted.Doors[0].Door.Pos, Door.Door->Pos);
	}
	if (TestEqual(TEXT("one NPC"), Shifted.Npcs.Num(), 1))
	{
		TestEqual(TEXT("NPC moved with interior"), Shifted.Npcs[0].Transform.GetLocation(),
			Original.Npcs[0].Transform.GetLocation() + Offset);
	}

	// One log line of a transition.
	FMwDoorTiming T;
	T.From = TEXT("-2,-9");
	T.To = TEXT("Seyda Neen, Arrille's Tradehouse");
	T.bOneWorld = true;
	T.bCached = false;
	T.OpenLevelMs = 1.25;
	T.BuildMs = 230.0;
	T.WaitMs = 10.0;
	T.HoldMs = 750.04;
	T.TotalMs = 1191.3;
	TestEqual(
		TEXT("timing line"),
		MwOneWorld::TimingLine(T),
		TEXT("door timing from=-2,-9 to=Seyda Neen, Arrille's Tradehouse one_world=1 cached=0 open_level=1.2 build=230.0 wait=10.0 hold=750.0 total=1191.3"));

	// The summary over a set of runs.
	TArray<FMwDoorTiming> Runs;
	FMwDoorTiming R;
	R.bOneWorld = false; R.bCached = false; R.TotalMs = 8000.0; Runs.Add(R);
	R.bOneWorld = false; R.bCached = false; R.TotalMs = 7000.0; Runs.Add(R);
	R.bOneWorld = true; R.bCached = false; R.TotalMs = 1000.0; Runs.Add(R);
	R.bOneWorld = true; R.bCached = true; R.TotalMs = 200.0; Runs.Add(R);
	const TArray<FString> Lines = MwOneWorld::Summary(Runs);
	TestEqual(TEXT("summary line count"), Lines.Num(), 3);
	TestEqual(TEXT("summary line 1"), Lines[0], TEXT("door timing summary one_world=0 cached=0 runs=2 avg=7500.0 max=8000.0"));
	TestEqual(TEXT("summary line 2"), Lines[1], TEXT("door timing summary one_world=1 cached=0 runs=1 avg=1000.0 max=1000.0"));
	TestEqual(TEXT("summary line 3"), Lines[2], TEXT("door timing summary one_world=1 cached=1 runs=1 avg=200.0 max=200.0"));
	TestEqual(TEXT("summary of no runs"), MwOneWorld::Summary(TArray<FMwDoorTiming>()).Num(), 0);

	// The interior cache.
	FMwInteriorCache Cache;
	TestEqual(TEXT("touch a"), Cache.Touch(TEXT("a")), FString());
	TestEqual(TEXT("touch b"), Cache.Touch(TEXT("b")), FString());
	TestEqual(TEXT("touch c"), Cache.Touch(TEXT("c")), FString());
	TestEqual(TEXT("touch d evicts a"), Cache.Touch(TEXT("d")), FString(TEXT("a")));
	TestEqual(TEXT("keys after d"), Cache.Keys().Num(), 3);
	TestTrue(TEXT("keys after d[0]"), Cache.Keys()[0] == TEXT("d"));
	TestTrue(TEXT("keys after d[1]"), Cache.Keys()[1] == TEXT("c"));
	TestTrue(TEXT("keys after d[2]"), Cache.Keys()[2] == TEXT("b"));
	TestEqual(TEXT("touch B (case-insensitive)"), Cache.Touch(TEXT("B")), FString());
	TestEqual(TEXT("keys after B"), Cache.Keys().Num(), 3);
	TestTrue(TEXT("keys after B[0]"), Cache.Keys()[0] == TEXT("B"));
	TestTrue(TEXT("keys after B[1]"), Cache.Keys()[1] == TEXT("d"));
	TestTrue(TEXT("keys after B[2]"), Cache.Keys()[2] == TEXT("c"));
	TestTrue(TEXT("contains C"), Cache.Contains(TEXT("C")));
	Cache.Remove(TEXT("c"));
	TestEqual(TEXT("keys after remove c"), Cache.Keys().Num(), 2);
	TestTrue(TEXT("keys after remove c[0]"), Cache.Keys()[0] == TEXT("B"));
	TestTrue(TEXT("keys after remove c[1]"), Cache.Keys()[1] == TEXT("d"));
	TestFalse(TEXT("contains a"), Cache.Contains(TEXT("a")));

	return true;
}
