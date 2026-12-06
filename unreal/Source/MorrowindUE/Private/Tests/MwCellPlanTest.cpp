#include "Data/MwCellPlan.h"
#include "Data/MwCellDoc.h"
#include "Data/MwCoords.h"
#include "Data/MwLight.h"
#include "Data/MwScene.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwCellPlanTest, "MorrowindUE.Data.CellPlan", MW_TEST_FLAGS)

namespace
{
	FLinearColor Color(const TArray<TSharedPtr<FJsonValue>>& A)
	{
		return FLinearColor(float(A[0]->AsNumber()), float(A[1]->AsNumber()), float(A[2]->AsNumber()));
	}

	bool SameTransform(const FTransform& Got, const TSharedPtr<FJsonObject>& Item)
	{
		const TArray<TSharedPtr<FJsonValue>>& Q = Item->GetArrayField(TEXT("quat"));
		const FQuat Expected(Q[0]->AsNumber(), Q[1]->AsNumber(), Q[2]->AsNumber(), Q[3]->AsNumber());
		return Got.GetLocation().Equals(MwTest::Vec(Item->GetArrayField(TEXT("loc"))), 1e-3)
			&& Got.GetRotation().Equals(Expected, 1e-6)
			&& FMath::IsNearlyEqual(Got.GetScale3D().X, Item->GetNumberField(TEXT("scale")), 1e-9);
	}
}

static void CheckGroups(FAutomationTestBase& T, const TMap<FString, TArray<FMwPlacedInstance>>& Got, const TSharedPtr<FJsonObject>& Meshes, const FString& What)
{
	T.TestEqual(What + TEXT(" mesh groups"), Got.Num(), Meshes->Values.Num());
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Meshes->Values)
	{
		const TArray<FMwPlacedInstance>* Instances = Got.Find(Pair.Key);
		if (!T.TestNotNull(What + TEXT(" ") + Pair.Key, Instances))
		{
			continue;
		}
		const TArray<TSharedPtr<FJsonValue>>& Items = Pair.Value->AsArray();
		T.TestEqual(What + TEXT(" ") + Pair.Key + TEXT(" count"), Instances->Num(), Items.Num());
		for (int32 I = 0; I < FMath::Min(Instances->Num(), Items.Num()); ++I)
		{
			T.TestTrue(What + TEXT(" ") + Pair.Key + TEXT(" transform"), SameTransform((*Instances)[I].Transform, Items[I]->AsObject()));
		}
	}
}

// The plan of a cache cell against the Python reference (tests/runtime_fixtures.py) in <PlanFile>.
static void CheckPlan(FMwCellPlanTest& T, const TCHAR* CellFile, const TCHAR* PlanFile, int32 ExpectedPlaced)
{
	FString Text, Error;
	FFileHelper::LoadFileToString(Text, *FPaths::Combine(MwTest::FixtureDir(), CellFile));
	FMwCellDoc Cell;
	const bool bCellOk = MwParseCellDoc(Text, Cell, Error);
	T.TestTrue(FString(CellFile) + TEXT(" parses: ") + Error, bCellOk);
	const FMwCellPlan Plan = MwPlanCell(Cell, {TEXT("x/skipped.nif")}, {TEXT("x/grass.nif")});
	const TSharedPtr<FJsonObject> Expected = MwTest::LoadJson(PlanFile);
	if (!T.TestNotNull(PlanFile, Expected.Get()))
	{
		return;
	}

	CheckGroups(T, Plan.Meshes, Expected->GetObjectField(TEXT("meshes")), TEXT("collide"));
	CheckGroups(T, Plan.MeshesNoCollision, Expected->GetObjectField(TEXT("meshes_no_collision")), TEXT("no collision"));
	CheckGroups(T, Plan.MeshesNoShadow, Expected->GetObjectField(TEXT("meshes_no_shadow")), TEXT("no shadow"));
	if (Expected->HasTypedField<EJson::Null>(TEXT("terrain")))
	{
		T.TestTrue(TEXT("no terrain"), Plan.TerrainKey.IsEmpty());
	}
	else
	{
		const TSharedPtr<FJsonObject> Terrain = Expected->GetObjectField(TEXT("terrain"));
		T.TestEqual(TEXT("terrain key"), Plan.TerrainKey, Terrain->GetStringField(TEXT("key")));
		T.TestTrue(TEXT("terrain loc"), Plan.TerrainTransform.GetLocation().Equals(MwTest::Vec(Terrain->GetArrayField(TEXT("loc"))), 1e-3));
	}
	const TSharedPtr<FJsonObject> ExpectedSkipped = Expected->GetObjectField(TEXT("skipped"));
	T.TestEqual(TEXT("skipped kinds"), Plan.Skipped.Num(), ExpectedSkipped->Values.Num());
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : ExpectedSkipped->Values)
	{
		T.TestEqual(Pair.Key, Plan.Skipped.FindRef(Pair.Key), int32(Pair.Value->AsNumber()));
	}
	T.TestEqual(TEXT("placed"), Plan.Placed, ExpectedPlaced);

	const TArray<TSharedPtr<FJsonValue>>& Lights = Expected->GetArrayField(TEXT("lights"));
	T.TestEqual(TEXT("lights"), Plan.Lights.Num(), Lights.Num());
	for (int32 I = 0; I < FMath::Min(Plan.Lights.Num(), Lights.Num()); ++I)
	{
		const TSharedPtr<FJsonObject> Item = Lights[I]->AsObject();
		const FMwPlacedLight& Got = Plan.Lights[I];
		T.TestTrue(TEXT("light transform"), SameTransform(Got.Transform, Item));
		T.TestEqual(TEXT("light radius"), Got.Light.Radius, Item->GetNumberField(TEXT("radius")), 1e-9);
		T.TestEqual(TEXT("light radius in cm"), Got.Light.Radius * MwCoords::UnitsToCm, Item->GetNumberField(TEXT("radius_cm")), 1e-6);
		T.TestTrue(TEXT("light color"), Got.Light.Color.Equals(Color(Item->GetArrayField(TEXT("color"))), 1e-6f));
		T.TestEqual(TEXT("light flags"), Got.Light.Flags, uint32(Item->GetNumberField(TEXT("flags"))));
	}
	const TArray<TSharedPtr<FJsonValue>>& Doors = Expected->GetArrayField(TEXT("doors"));
	T.TestEqual(TEXT("doors"), Plan.Doors.Num(), Doors.Num());
	for (int32 I = 0; I < FMath::Min(Plan.Doors.Num(), Doors.Num()); ++I)
	{
		const TSharedPtr<FJsonObject> Item = Doors[I]->AsObject();
		const FMwPlacedDoor& Got = Plan.Doors[I];
		T.TestEqual(TEXT("door mesh"), Got.MeshKey, Item->GetStringField(TEXT("key")));
		T.TestTrue(TEXT("door transform"), SameTransform(Got.Transform, Item));
		T.TestTrue(TEXT("door pos"), Got.Door.Pos.Equals(MwTest::Vec(Item->GetArrayField(TEXT("pos"))), 1e-9));
		T.TestTrue(TEXT("door rot"), Got.Door.RotDeg.Equals(MwTest::Vec(Item->GetArrayField(TEXT("rot"))), 1e-9));
		const FString Target = Item->HasTypedField<EJson::Null>(TEXT("cell")) ? FString() : Item->GetStringField(TEXT("cell"));
		T.TestEqual(TEXT("door target"), Got.Door.Cell, Target);
	}
	const TArray<TSharedPtr<FJsonValue>>& SwingDoors = Expected->GetArrayField(TEXT("swing_doors"));
	T.TestEqual(TEXT("swing doors"), Plan.SwingDoors.Num(), SwingDoors.Num());
	for (int32 I = 0; I < FMath::Min(Plan.SwingDoors.Num(), SwingDoors.Num()); ++I)
	{
		const TSharedPtr<FJsonObject> Item = SwingDoors[I]->AsObject();
		const FMwPlacedSwingDoor& Got = Plan.SwingDoors[I];
		T.TestEqual(TEXT("swing door mesh"), Got.MeshKey, Item->GetStringField(TEXT("key")));
		T.TestTrue(TEXT("swing door transform"), SameTransform(Got.Transform, Item));
		T.TestEqual(TEXT("swing door id"), Got.Id, Item->GetStringField(TEXT("id")));
	}
	// The people of the cell: an actor of its own, at the place of its reference and with its scale kept apart
	// from the scale of the race, which the plan cannot know (runtime step 14).
	const TArray<TSharedPtr<FJsonValue>>* Npcs = nullptr;
	if (Expected->TryGetArrayField(TEXT("npcs"), Npcs))
	{
		T.TestEqual(TEXT("npcs"), Plan.Npcs.Num(), Npcs->Num());
		for (int32 I = 0; I < FMath::Min(Plan.Npcs.Num(), Npcs->Num()); ++I)
		{
			const TSharedPtr<FJsonObject> Item = (*Npcs)[I]->AsObject();
			const FMwPlacedNpc& Got = Plan.Npcs[I];
			const FString Who = FString::Printf(TEXT("npc %d"), I);
			T.TestEqual(Who + TEXT(" id"), Got.Id, Item->GetStringField(TEXT("id")));
			T.TestEqual(Who + TEXT(" base"), Got.BaseId, Item->GetStringField(TEXT("base_id")).ToLower());
			T.TestEqual(Who + TEXT(" ref scale"), Got.RefScale, Item->GetNumberField(TEXT("ref_scale")), 1e-9);
			T.TestTrue(Who + TEXT(" transform"), SameTransform(Got.Transform, Item));
		}
	}
	// The creatures of the cell (runtime step 15): the reference of a CREA or a LEVC record, an actor of its own like
	// a person, with the scale of the reference kept apart from the scale the record behind it brings.
	const TArray<TSharedPtr<FJsonValue>>* Creatures = nullptr;
	if (Expected->TryGetArrayField(TEXT("creatures"), Creatures))
	{
		T.TestEqual(TEXT("creatures"), Plan.Creatures.Num(), Creatures->Num());
		for (int32 I = 0; I < FMath::Min(Plan.Creatures.Num(), Creatures->Num()); ++I)
		{
			const TSharedPtr<FJsonObject> Item = (*Creatures)[I]->AsObject();
			const FMwPlacedCreature& Got = Plan.Creatures[I];
			const FString Who = FString::Printf(TEXT("creature %d"), I);
			T.TestEqual(Who + TEXT(" id"), Got.Id, Item->GetStringField(TEXT("id")));
			T.TestEqual(Who + TEXT(" base"), Got.BaseId, Item->GetStringField(TEXT("base_id")).ToLower());
			T.TestEqual(Who + TEXT(" ref scale"), Got.RefScale, Item->GetNumberField(TEXT("ref_scale")), 1e-9);
			T.TestTrue(Who + TEXT(" transform"), SameTransform(Got.Transform, Item));
		}
	}
	if (Expected->HasTypedField<EJson::Null>(TEXT("interior")))
	{
		T.TestFalse(TEXT("no interior"), Plan.Interior.IsSet());
	}
	else if (T.TestTrue(TEXT("interior"), Plan.Interior.IsSet()))
	{
		const TSharedPtr<FJsonObject> Env = Expected->GetObjectField(TEXT("interior"));
		T.TestEqual(TEXT("interior name"), Plan.Interior->Name, Env->GetStringField(TEXT("name")));
		T.TestTrue(TEXT("ambient"), Plan.Interior->Ambient.Equals(Color(Env->GetArrayField(TEXT("ambient"))), 1e-6f));
		T.TestTrue(TEXT("sunlight"), Plan.Interior->Sunlight.Equals(Color(Env->GetArrayField(TEXT("sunlight"))), 1e-6f));
		T.TestTrue(TEXT("fog color"), Plan.Interior->FogColor.Equals(Color(Env->GetArrayField(TEXT("fog_color"))), 1e-6f));
		T.TestEqual(TEXT("fog density"), Plan.Interior->FogDensity, Env->GetNumberField(TEXT("fog_density")), 1e-9);
		if (T.TestTrue(TEXT("water"), Plan.Interior->WaterHeight.IsSet()))
		{
			T.TestEqual(TEXT("water height"), *Plan.Interior->WaterHeight, Env->GetNumberField(TEXT("water_height")), 1e-9);
		}
	}
}

bool FMwCellPlanTest::RunTest(const FString&)
{
	// Island: two boxes, a missing mesh and a lantern (mesh and a flickering light).
	CheckPlan(*this, TEXT("cache/cells/0_0.cell.json"), TEXT("cell_plan.json"), 4);

	FString Text, Error;
	FFileHelper::LoadFileToString(Text, *FPaths::Combine(MwTest::FixtureDir(), TEXT("cache/cells/0_0.cell.json")));
	FMwCellDoc Island;
	MwParseCellDoc(Text, Island, Error);
	const FMwCellPlan IslandPlan = MwPlanCell(Island, {TEXT("x/skipped.nif")}, {TEXT("x/grass.nif")});
	if (TestEqual(TEXT("one light"), IslandPlan.Lights.Num(), 1))
	{
		TestEqual(TEXT("lantern flicker bit"), IslandPlan.Lights[0].Light.Flags, MwLight::Flicker);
	}
	TestEqual(TEXT("a light is no skip"), IslandPlan.Skipped.FindRef(TEXT("no_model")), 0);
	TestFalse(TEXT("island has no interior"), IslandPlan.Interior.IsSet());
	// The boxes (STAT) collide, the lantern (LIGH) with the same model is the model of a light: no collision and no
	// shadow, so that it does not shadow its own light (runtime step 16).
	TestEqual(TEXT("boxes collide"), IslandPlan.Meshes.FindRef(TEXT("x/box.glb")).Num(), 2);
	// An instance of a shared model knows the record it was built from (runtime step 25 portion 4): that is the
	// key a script's `Disable` uses to find the one instance of the shared geometry it has to hide.
	const TArray<FMwPlacedInstance>& Boxes = IslandPlan.Meshes.FindRef(TEXT("x/box.glb"));
	TestEqual(TEXT("the first box instance knows its record"), Boxes.Num() > 0 ? Boxes[0].BaseId : FString(),
		FString(TEXT("box_a")));
	TestEqual(TEXT("the second box instance knows its own"), Boxes.Num() > 1 ? Boxes[1].BaseId : FString(),
		FString(TEXT("box_b")));
	TestEqual(TEXT("lantern model casts no shadow"), IslandPlan.MeshesNoShadow.FindRef(TEXT("x/box.glb")).Num(), 1);
	TestEqual(TEXT("lantern model is out of the colliding and the plain groups"), IslandPlan.MeshesNoCollision.FindRef(TEXT("x/box.glb")).Num(), 0);
	// The scene's no_collision_models take a colliding type out.
	const FMwCellPlan NoBoxes = MwPlanCell(Island, {TEXT("x/skipped.nif")}, {TEXT("x/box.nif")});
	TestEqual(TEXT("listed model does not collide"), NoBoxes.MeshesNoCollision.FindRef(TEXT("x/box.glb")).Num(), 2);
	TestEqual(TEXT("the light model stays without shadow"), NoBoxes.MeshesNoShadow.FindRef(TEXT("x/box.glb")).Num(), 1);
	TestFalse(TEXT("listed model leaves the colliding groups"), NoBoxes.Meshes.Contains(TEXT("x/box.glb")));

	// Interior: a negative and a steady light without a model, an off-by-default light (mesh only), three doors
	// (one without its GLB), a chair, a door without a teleport (a mesh that does not collide).
	FFileHelper::LoadFileToString(Text, *FPaths::Combine(MwTest::FixtureDir(), TEXT("cache/scenes/fixture.json")));
	FMwSceneDesc Scene;
	const bool bSceneOk = MwParseScene(Text, Scene, Error);
	TestTrue(TEXT("scene parses: ") + Error, bSceneOk);
	const FMwCellLookup Room = MwFindCell(Scene.Index, TEXT("Test Room"));
	if (TestTrue(TEXT("interior in the index"), Room.Kind == EMwCellKind::Interior))
	{
		CheckPlan(*this, *(FString(TEXT("cache/cells/")) + Room.File), TEXT("interior_plan.json"), 4);
	}
	return true;
}
