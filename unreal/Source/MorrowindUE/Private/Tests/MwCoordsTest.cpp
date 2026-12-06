#include "Data/MwCoords.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwCoordsTest, "MorrowindUE.Data.Coords", MW_TEST_FLAGS)

bool FMwCoordsTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("coords.json"));
	if (!TestNotNull(TEXT("coords.json"), Json.Get()))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : Json->GetArrayField(TEXT("cases")))
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const FVector Pos = MwTest::Vec(Case->GetArrayField(TEXT("pos")));
		const FVector Rot = MwTest::Vec(Case->GetArrayField(TEXT("rot")));
		const FTransform T = MwCoords::RefTransform(Pos, Rot, Case->GetNumberField(TEXT("scale")));
		const FString Name = Rot.ToString();
		TestTrue(Name + TEXT(" loc"), T.GetLocation().Equals(MwTest::Vec(Case->GetArrayField(TEXT("loc"))), 1e-3));
		const TArray<TSharedPtr<FJsonValue>>& Q = Case->GetArrayField(TEXT("quat"));
		const FQuat Expected(Q[0]->AsNumber(), Q[1]->AsNumber(), Q[2]->AsNumber(), Q[3]->AsNumber());
		TestTrue(Name + TEXT(" quat"), T.GetRotation().Equals(Expected, 1e-6));
		TestEqual(Name + TEXT(" scale"), T.GetScale3D().X, Case->GetNumberField(TEXT("ue_scale")), 1e-9);
	}
	for (const TSharedPtr<FJsonValue>& Value : Json->GetArrayField(TEXT("cells")))
	{
		const TSharedPtr<FJsonObject> Cell = Value->AsObject();
		const TArray<TSharedPtr<FJsonValue>>& G = Cell->GetArrayField(TEXT("grid"));
		const FVector Origin = MwCoords::CellOrigin(FIntPoint(G[0]->AsNumber(), G[1]->AsNumber()));
		TestTrue(TEXT("cell origin"), Origin.Equals(MwTest::Vec(Cell->GetArrayField(TEXT("origin"))), 1e-3));
	}
	for (const TSharedPtr<FJsonValue>& Value : Json->GetArrayField(TEXT("yaw")))
	{
		const TSharedPtr<FJsonObject> Yaw = Value->AsObject();
		TestEqual(TEXT("player yaw"), MwCoords::PlayerYaw(Yaw->GetNumberField(TEXT("rot_z"))), Yaw->GetNumberField(TEXT("yaw")), 1e-9);
	}
	for (const TSharedPtr<FJsonValue>& Value : Json->GetArrayField(TEXT("inverse")))
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const FVector Mw = MwCoords::ToMwPosition(MwTest::Vec(Case->GetArrayField(TEXT("ue"))));
		TestTrue(TEXT("ue to mw"), Mw.Equals(MwTest::Vec(Case->GetArrayField(TEXT("mw"))), 1e-6));
		const TArray<TSharedPtr<FJsonValue>>& G = Case->GetArrayField(TEXT("grid"));
		TestEqual(TEXT("grid of"), MwCoords::GridOf(Mw), FIntPoint(G[0]->AsNumber(), G[1]->AsNumber()));
	}
	/* Runtime step 25 portion 3: the angles of a built component back to the degrees of the cell record. The
	   loader places a reference with RefTransform(pos, rot, scale) and the frame world reads its rotation back
	   with ToMwRotation, so the three degrees have to come back through the quaternion. A pitch of exactly
	   +-90 is the gimbal lock of the parameterisation and does not round-trip on its own; the file does not
	   write one (the angles of a reference are the rot of ESM::Position, and the model does not animate them). The
	   decomposition reads the angles back with asin and atan2, so it answers the principal value: 359.5 and -0.5
	   are the same angle, and the comparison wraps the difference into [-180, 180]. */
	static const FVector Rots[] = {
		FVector(0.0, 0.0, 0.0), FVector(0.0, 0.0, 90.0), FVector(0.0, 0.0, -45.0),
		FVector(30.0, -20.0, 170.0), FVector(90.0, 0.0, 0.0), FVector(-90.0, 15.0, 60.0),
		FVector(179.5, 89.5, -179.5), FVector(45.0, 45.0, 45.0), FVector(-0.5, -89.5, 359.5),
	};
	for (const FVector& Rot : Rots)
	{
		const FVector Back = MwCoords::ToMwRotation(MwCoords::ToUeRotation(Rot));
		auto Near = [](double A, double B)
		{
			double D = FMath::Fmod(A - B, 360.0);
			if (D > 180.0) { D -= 360.0; }
			if (D < -180.0) { D += 360.0; }
			return FMath::IsNearlyEqual(D, 0.0, 1e-3);
		};
		const FString Name = FString::Printf(TEXT("rot %s -> %s"), *Rot.ToString(), *Back.ToString());
		TestTrue(Name + TEXT(" x"), Near(Back.X, Rot.X));
		TestTrue(Name + TEXT(" y"), Near(Back.Y, Rot.Y));
		TestTrue(Name + TEXT(" z"), Near(Back.Z, Rot.Z));
	}
	return true;
}
