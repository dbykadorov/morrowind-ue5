#include "CoreMinimal.h"
#include "Data/MwCellDoc.h"
#include "Data/MwCellPlan.h"
#include "Data/MwContent.h"
#include "Data/MwEsmParse.h"
#include "Misc/AutomationTest.h"
#include "Tests/MwTestUtil.h"

/* Which references of a cell the player can activate (runtime step 22, spec 4): the choice the plan makes, and the
   taken references it leaves out. No viewport and no world: FMwCellDoc and FMwContent are filled here, the way the
   loader hands them to MwPlanCell. */

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwActivatableTest, "MorrowindUE.Data.Activatables", MW_TEST_FLAGS)

namespace
{
	FMwRef Ref(const FString& Id, const FString& BaseId, const FString& RecordType, const FString& Model)
	{
		FMwRef R;
		R.Id = Id;
		R.BaseId = BaseId;
		R.RecordType = RecordType;
		R.ModelPath = Model;
		return R;
	}

	FMwEsmItem Item(const FString& Id, const FString& Record, const FString& Name)
	{
		FMwEsmItem It;
		It.Record = Record;
		It.Id = Id;
		It.Name = Name;
		return It;
	}

	FMwEsmNamed Named(const FString& Id, const FString& Record, const FString& Name)
	{
		FMwEsmNamed N;
		N.Record = Record;
		N.Id = Id;
		N.Name = Name;
		return N;
	}
}

bool FMwActivatableTest::RunTest(const FString&)
{
	// The records: one item of an ordinary class, one carryable light, one container, one activator with a name and
	// one without, one lamp without the Carry flag (Data/MwContent.h keeps it in LightsStatic, not in Items).
	FMwContent Content;
	Content.Items.Add(TEXT("ring_keley"), Item(TEXT("ring_keley"), TEXT("WEAP"), TEXT("Keley ring")));
	Content.Items.Add(TEXT("candle"), Item(TEXT("candle"), TEXT("LIGH"), TEXT("Candle")));
	Content.Wearables.Add(TEXT("test_shield"), FMwEsmWearable{});
	Content.Wearables.Add(TEXT("test_robe"), FMwEsmWearable{});
	TestTrue(TEXT("placed armor is an item"), MwActivatableOf(TEXT("ARMO"), TEXT("test_shield"), &Content) == EMwActivatable::Item);
	TestTrue(TEXT("placed clothing is an item"), MwActivatableOf(TEXT("CLOT"), TEXT("test_robe"), &Content) == EMwActivatable::Item);
	Content.Containers.Add(TEXT("my_barrel"), FMwEsmContainer{});
	Content.Containers[TEXT("my_barrel")].Id = TEXT("my_barrel");
	Content.Named.Add(TEXT("my_lever"), Named(TEXT("my_lever"), TEXT("ACTI"), TEXT("The lever")));
	Content.Named.Add(TEXT("plain_box"), Named(TEXT("plain_box"), TEXT("ACTI"), FString()));
	Content.Named.Add(TEXT("a_statue"), Named(TEXT("a_statue"), TEXT("STAT"), TEXT("A statue")));

	FMwCellDoc Doc;
	Doc.Grid = FIntPoint(0, 0);
	Doc.Refs = {
		Ref(TEXT("101"), TEXT("ring_keley"), TEXT("WEAP"), TEXT("x/ring.NIF")),
		Ref(TEXT("102"), TEXT("candle"), TEXT("LIGH"), TEXT("x/candle.NIF")),
		Ref(TEXT("103"), TEXT("my_barrel"), TEXT("CONT"), TEXT("x/barrel.NIF")),
		Ref(TEXT("104"), TEXT("my_lever"), TEXT("ACTI"), TEXT("x/lever.NIF")),
		Ref(TEXT("105"), TEXT("plain_box"), TEXT("ACTI"), TEXT("x/box.NIF")),
		Ref(TEXT("106"), TEXT("a_statue"), TEXT("STAT"), TEXT("x/box.NIF")),
		Ref(TEXT("107"), TEXT("a_lamp"), TEXT("LIGH"), TEXT("x/lamp.NIF")),
	};
	// Both lights light the cell: the candle is a carryable light (an item whose model stands around its own
	// source), the lamp of 107 is not (Data/MwContent.h keeps it in LightsStatic, not in Items).
	FMwLightDesc CandleLight;
	CandleLight.Radius = 5.0;
	Doc.Refs[1].Light = CandleLight;
	FMwLightDesc LampLight;
	LampLight.Radius = 10.0;
	Doc.Refs[6].Light = LampLight;

	const FMwCellPlan Plan = MwPlanCell(Doc, {}, {}, &Content);

	// The four references the player can activate, and nothing else.
	TestEqual(TEXT("four activatable references"), Plan.Activatables.Num(), 4);
	if (Plan.Activatables.Num() == 4)
	{
		TestTrue(TEXT("the weapon is an item"), Plan.Activatables[0].Kind == EMwActivatable::Item);
		TestTrue(TEXT("the carryable light is an item"), Plan.Activatables[1].Kind == EMwActivatable::Item);
		TestTrue(TEXT("the barrel is a container"), Plan.Activatables[2].Kind == EMwActivatable::Container);
		TestTrue(TEXT("the named activator is an activator"), Plan.Activatables[3].Kind == EMwActivatable::Activator);
		TestEqual(TEXT("the reference number of the ring"), Plan.Activatables[0].RefNum, 101u);
		TestEqual(TEXT("the base id is lower-cased"), Plan.Activatables[0].BaseId, FString(TEXT("ring_keley")));
		TestEqual(TEXT("the model key of the barrel"), Plan.Activatables[2].MeshKey, FString(TEXT("x/barrel.glb")));
		// A CONT and an ACTI are walls to walk against (Data/MwSceneRules.h); an item is not, and the model of a
		// carryable light neither.
		TestTrue(TEXT("the barrel collides"), Plan.Activatables[2].bCollision);
		TestTrue(TEXT("the lever collides"), Plan.Activatables[3].bCollision);
		TestFalse(TEXT("the ring does not collide"), Plan.Activatables[0].bCollision);
		TestFalse(TEXT("the candle does not collide"), Plan.Activatables[1].bCollision);
		TestFalse(TEXT("the candle casts no shadow: it stands around its own light"), Plan.Activatables[1].bCastShadow);
	}
	// What stays geometry: the nameless activator and the statue, which share one model, and the lamp of the cell.
	TestEqual(TEXT("the nameless activator and the statue stay instances of one group"),
		Plan.Meshes.FindRef(TEXT("x/box.glb")).Num(), 2);
	TestEqual(TEXT("the lamp is the model of a light"), Plan.MeshesNoShadow.FindRef(TEXT("x/lamp.glb")).Num(), 1);
	TestEqual(TEXT("both lights light the cell"), Plan.Lights.Num(), 2);
	TestEqual(TEXT("nothing went to the plain group"), Plan.MeshesNoCollision.Num(), 0);
	TestEqual(TEXT("every reference is placed"), Plan.Placed, 7);

	// Without the records the type alone decides: every ACTI counts, and no item is known.
	const FMwCellPlan NoContent = MwPlanCell(Doc, {}, {}, nullptr);
	TestEqual(TEXT("without the content: the container and the two activators"), NoContent.Activatables.Num(), 3);

	// A reference the player has taken is not built at all when the cell loads again (World/MwWorldState.h).
	TArray<FMwPlacedActivatable> ToBuild;
	const int32 Skipped = MwActivatablesToBuild(Plan, [](const FMwPlacedActivatable& Placed)
	{
		return Placed.RefNum == 101u || Placed.RefNum == 103u;
	}, ToBuild);
	TestEqual(TEXT("two references were taken"), Skipped, 2);
	TestEqual(TEXT("two are left to build"), ToBuild.Num(), 2);
	if (ToBuild.Num() == 2)
	{
		TestEqual(TEXT("the candle"), ToBuild[0].RefNum, 102u);
		TestEqual(TEXT("the lever"), ToBuild[1].RefNum, 104u);
	}
	// The number of a reference is the id of the document, which is the FRMR number in decimal.
	TestEqual(TEXT("the number of the barrel of Seyda Neen"), MwRefNumOf(TEXT("172851")), 172851u);
	TestEqual(TEXT("no id is no number"), MwRefNumOf(FString()), 0u);
	return true;
}
