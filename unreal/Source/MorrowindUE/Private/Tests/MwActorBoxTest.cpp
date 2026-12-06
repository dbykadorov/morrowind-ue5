#include "Data/MwActorBox.h"
#include "Data/MwCoords.h"
#include "Data/MwNif.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

// The collision box of an actor (runtime step 15): Data/MwActorBox.cpp against the cases of
// tests/runtime_fixtures.py (tests/fixtures/runtime/actor_boxes.json), which tools/tes3tool/actor_box.py
// computes from the same NIF bytes. Morrowind units and axes for the box, Unreal cm for what a collider gets.
namespace
{
	// A NIF float is 32 bit and the box travels through a few doubles on the way: that is the room allowed.
	constexpr double ActorBoxTol = 1e-3;

	void ActorBoxExpectVector(FAutomationTestBase& Test, const FString& Name, const FVector& Actual,
		const TArray<TSharedPtr<FJsonValue>>& Expected)
	{
		if (!Test.TestEqual(FString::Printf(TEXT("%s: three numbers"), *Name), Expected.Num(), 3))
		{
			return;
		}
		Test.TestEqual(FString::Printf(TEXT("%s x"), *Name), Actual.X, Expected[0]->AsNumber(), ActorBoxTol);
		Test.TestEqual(FString::Printf(TEXT("%s y"), *Name), Actual.Y, Expected[1]->AsNumber(), ActorBoxTol);
		Test.TestEqual(FString::Printf(TEXT("%s z"), *Name), Actual.Z, Expected[2]->AsNumber(), ActorBoxTol);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwActorBoxTest, "MorrowindUE.Data.ActorBox", MW_TEST_FLAGS)

bool FMwActorBoxTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("actor_boxes.json"));
	if (!TestNotNull(TEXT("actor_boxes.json"), Json.Get()))
	{
		return false;
	}
	TestEqual(TEXT("the tolerance of actor.cpp:62"), Json->GetNumberField(TEXT("tolerance")),
			  MwActorBoxRules::XyTolerance, 0.0);
	TestEqual(TEXT("the default of CollisionShapeType (settings-default.cfg: 0)"),
			  FString(Json->GetStringField(TEXT("default_shape"))),
			  FString(MwActorBoxRules::ShapeName(MwActorBoxRules::DefaultShape)));
	TestEqual(TEXT("the flag bulletnifloader.cpp:282 reads as hasBBoxCollision"),
			  Json->GetNumberField(TEXT("bbox_collision_flag")),
			  static_cast<double>(MwActorBoxRules::BBoxCollisionFlag));
	TestEqual(TEXT("the flag is on, and only on, that bit"), MwActorBoxRules::HasBBoxCollision(0x0100), true);
	TestEqual(TEXT("0x0002 and 0x0004, what the box nodes of Morrowind.esm carry, are not it"),
			  MwActorBoxRules::HasBBoxCollision(0x0006), false);
	TestEqual(TEXT("and 0x0200 (bounding sphere) is not it either"), MwActorBoxRules::HasBBoxCollision(0x0200),
			  false);

	const TArray<TSharedPtr<FJsonValue>>* Cases = nullptr;
	if (!TestTrue(TEXT("actor_boxes.json has cases"), Json->TryGetArrayField(TEXT("cases"), Cases)))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : *Cases)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("a case"), Exp.Get()))
		{
			continue;
		}
		const FString Name = Exp->GetStringField(TEXT("name"));
		const TArray<uint8> Bytes = MwTest::HexToBytes(Exp->GetStringField(TEXT("hex")));

		FMwNif Nif;
		FString Error;
		if (!TestTrue(FString::Printf(TEXT("%s: the NIF reads"), *Name), MwParseNif(Bytes, Nif, Error)))
		{
			AddError(FString::Printf(TEXT("%s: %s"), *Name, *Error));
			continue;
		}
		// The reader keeps the NiBoxBV and the NiSphereBV it used to skip past.
		int32 KeptBoxes = 0, KeptSpheres = 0;
		for (const FMwNifBlock& B : Nif.Blocks)
		{
			KeptBoxes += B.BoundKind == 1 ? 1 : 0;
			KeptSpheres += B.BoundKind == 0 ? 1 : 0;
		}
		TestEqual(FString::Printf(TEXT("%s: the NiBoxBV of the file"), *Name), KeptBoxes,
				static_cast<int32>(Exp->GetNumberField(TEXT("box_nodes"))));
		TestEqual(FString::Printf(TEXT("%s: the NiSphereBV of the file"), *Name), KeptSpheres,
				static_cast<int32>(Exp->GetNumberField(TEXT("sphere_nodes"))));

		FMwActorBoxOptions Options;
		Options.bIsNpc = Exp->GetBoolField(TEXT("is_npc"));
		const FString Configured = Exp->GetStringField(TEXT("configured"));
		if (!TestTrue(FString::Printf(TEXT("%s: the setting name %s"), *Name, *Configured),
					  MwActorBoxRules::ShapeOf(Configured, Options.ConfiguredShape)))
		{
			continue;
		}

		FMwActorBox Box;
		MwActorBoxOf(Nif, Options, Box);
		TestEqual(FString::Printf(TEXT("%s: source"), *Name), Box.Source, Exp->GetStringField(TEXT("source")));
		TestEqual(FString::Printf(TEXT("%s: node"), *Name), Box.Node, Exp->GetStringField(TEXT("node")));
		TestEqual(FString::Printf(TEXT("%s: the walk stopped at the flag"), *Name), Box.bWalkStopped,
				  Exp->GetBoolField(TEXT("walk_stopped")));
		TestEqual(FString::Printf(TEXT("%s: the flags of the box node"), *Name), Box.NodeFlags,
				  static_cast<int32>(Exp->GetNumberField(TEXT("flags"))));
		ActorBoxExpectVector(*this, FString::Printf(TEXT("%s: centre"), *Name), Box.Center,
			Exp->GetArrayField(TEXT("center")));
		ActorBoxExpectVector(*this, FString::Printf(TEXT("%s: half extents"), *Name), Box.Half,
			Exp->GetArrayField(TEXT("half")));
		TestEqual(FString::Printf(TEXT("%s: the bottom of the box"), *Name), Box.BottomZ(),
				  Exp->GetNumberField(TEXT("min_z")), ActorBoxTol);
		ActorBoxExpectVector(*this, FString::Printf(TEXT("%s: UE centre (cm)"), *Name), Box.CenterUe,
			Exp->GetArrayField(TEXT("ue_center")));
		ActorBoxExpectVector(*this, FString::Printf(TEXT("%s: UE half extents (cm)"), *Name), Box.HalfUe,
			Exp->GetArrayField(TEXT("ue_half")));
		TestEqual(FString::Printf(TEXT("%s: shape"), *Name), FString(MwActorBoxRules::ShapeName(Box.Shape)),
				  Exp->GetStringField(TEXT("shape")));
		TestEqual(FString::Printf(TEXT("%s: turns with the actor"), *Name), Box.bRotationallyInvariant,
				  Exp->GetBoolField(TEXT("rotationally_invariant")));
		TestEqual(FString::Printf(TEXT("%s: box bounds"), *Name), Box.BoxNodes,
				  static_cast<int32>(Exp->GetNumberField(TEXT("box_nodes"))));
		TestEqual(FString::Printf(TEXT("%s: sphere bounds"), *Name), Box.SphereNodes,
				  static_cast<int32>(Exp->GetNumberField(TEXT("sphere_nodes"))));
		TestEqual(FString::Printf(TEXT("%s: collision nodes"), *Name), Box.RootCollisionNodes,
				  static_cast<int32>(Exp->GetNumberField(TEXT("root_collision_nodes"))));
		TestEqual(FString::Printf(TEXT("%s: mesh vertices"), *Name), Box.MeshVertices,
				  static_cast<int32>(Exp->GetNumberField(TEXT("mesh_vertices"))));
	}

	// The rule of actor.cpp:61-88 on its own: the setting only for a box centred on x and y whose half extents
	// agree within 2.2, a rotating box for every other one.
	bool bInvariant = false;
	TestEqual(TEXT("a centred square box takes the setting"),
		(int)MwActorBoxRules::PickShape(FVector(0.0, 0.0, 66.5), FVector(29.28, 28.48, 66.5),
			EMwActorCollisionShape::Cylinder, bInvariant), (int)EMwActorCollisionShape::Cylinder);	TestEqual(TEXT("and does not turn"), bInvariant, true);
	TestEqual(TEXT("2.2 apart is not within 2.2"),
		(int)MwActorBoxRules::PickShape(FVector(0.0, 0.0, 66.5), FVector(30.0, 32.2, 66.5),
			EMwActorCollisionShape::Cylinder, bInvariant), (int)EMwActorCollisionShape::RotatingBox);
	TestEqual(TEXT("and turns"), bInvariant, false);
	TestEqual(TEXT("a hair off the centre forces a rotating box"),
		(int)MwActorBoxRules::PickShape(FVector(0.0001, 0.0, 66.5), FVector(30.0, 30.0, 66.5),
			EMwActorCollisionShape::Aabb, bInvariant), (int)EMwActorCollisionShape::RotatingBox);
	TestEqual(TEXT("a rotating box turns"), bInvariant, false);

	// The scale of the reference: the offset and the half extents alike (actor.cpp updateScale).
	FMwActorBox Base;
	Base.Center = FVector(0.0, 0.0, 66.5);
	Base.Half = FVector(29.28, 28.48, 66.5);
	const FMwActorBox Scaled = MwActorBoxScaled(Base, FVector(2.0, 2.0, 2.0));
	ActorBoxExpectVector(*this, TEXT("scaled centre"), Scaled.Center,
		TArray<TSharedPtr<FJsonValue>>{MakeShared<FJsonValueNumber>(0.0), MakeShared<FJsonValueNumber>(0.0),
			MakeShared<FJsonValueNumber>(133.0)});
	ActorBoxExpectVector(*this, TEXT("scaled half extents"), Scaled.Half,
		TArray<TSharedPtr<FJsonValue>>{MakeShared<FJsonValueNumber>(58.56), MakeShared<FJsonValueNumber>(56.96),
			MakeShared<FJsonValueNumber>(133.0)});
	TestEqual(TEXT("the scaled box is still in cm"), Scaled.HalfUe.Z, 133.0 * MwCoords::UnitsToCm, ActorBoxTol);

	TestEqual(TEXT("no such shape name"), MwActorBoxRules::ShapeOf(TEXT("capsule"), Base.ConfiguredShape), false);
	return true;
}
