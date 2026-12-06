#include "Data/MwSkin.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSkinTest, "MorrowindUE.Data.Skin", MW_TEST_FLAGS)

namespace
{
	constexpr double SkinTol = 1e-9;

	// A fixture transform dict ("rotation" 9 numbers, "translation" 3, "scale") into an FTransform3; a
	// missing key keeps the identity value, as the Python helpers do.
	MwSkin::FTransform3 SkinReadTransform(const TSharedPtr<FJsonObject>& Object)
	{
		MwSkin::FTransform3 Transform;
		if (!Object.IsValid())
		{
			return Transform;
		}
		const TArray<TSharedPtr<FJsonValue>>* Rotation = nullptr;
		if (Object->TryGetArrayField(TEXT("rotation"), Rotation) && Rotation->Num() == 9)
		{
			for (int32 I = 0; I < 9; ++I)
			{
				Transform.R[I] = (*Rotation)[I]->AsNumber();
			}
		}
		const TArray<TSharedPtr<FJsonValue>>* Translation = nullptr;
		if (Object->TryGetArrayField(TEXT("translation"), Translation) && Translation->Num() == 3)
		{
			Transform.T = MwTest::Vec(*Translation);
		}
		if (Object->HasField(TEXT("scale")))
		{
			Transform.S = Object->GetNumberField(TEXT("scale"));
		}
		return Transform;
	}

	// Every number of the transform: the nine rotation entries, the translation and the scale.
	void SkinExpectTransform(FAutomationTestBase& Test, const FString& Name, const MwSkin::FTransform3& Actual, const MwSkin::FTransform3& Expected)
	{
		for (int32 I = 0; I < 9; ++I)
		{
			Test.TestEqual(FString::Printf(TEXT("%s r%d"), *Name, I), Actual.R[I], Expected.R[I], SkinTol);
		}
		Test.TestEqual(FString::Printf(TEXT("%s tx"), *Name), Actual.T.X, Expected.T.X, SkinTol);
		Test.TestEqual(FString::Printf(TEXT("%s ty"), *Name), Actual.T.Y, Expected.T.Y, SkinTol);
		Test.TestEqual(FString::Printf(TEXT("%s tz"), *Name), Actual.T.Z, Expected.T.Z, SkinTol);
		Test.TestEqual(FString::Printf(TEXT("%s scale"), *Name), Actual.S, Expected.S, SkinTol);
	}

	// A fixture weight pair [vertex, weight].
	TPair<int32, double> SkinReadWeight(const TSharedPtr<FJsonValue>& Value)
	{
		const TArray<TSharedPtr<FJsonValue>>& Pair = Value->AsArray();
		return TPair<int32, double>(static_cast<int32>(Pair[0]->AsNumber()), Pair[1]->AsNumber());
	}
}

bool FMwSkinTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("skinning.json"));
	if (!TestNotNull(TEXT("skinning.json"), Json.Get()))
	{
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>& TransformValues = Json->GetArrayField(TEXT("transforms"));
	if (!TestTrue(TEXT("transforms not empty"), TransformValues.Num() > 0))
	{
		return false;
	}
	TArray<MwSkin::FTransform3> Transforms;
	for (const TSharedPtr<FJsonValue>& Value : TransformValues)
	{
		Transforms.Add(SkinReadTransform(Value->AsObject()));
	}

	// applies: the point mapped by a transform.
	const TArray<TSharedPtr<FJsonValue>>& Applies = Json->GetArrayField(TEXT("applies"));
	if (!TestTrue(TEXT("applies not empty"), Applies.Num() > 0))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : Applies)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const int32 Index = Case->GetIntegerField(TEXT("transform"));
		if (!TestTrue(FString::Printf(TEXT("apply transform index %d in range"), Index), Index >= 0 && Index < Transforms.Num()))
		{
			continue;
		}
		const FVector Point = MwTest::Vec(Case->GetArrayField(TEXT("point")));
		const FVector Expected = MwTest::Vec(Case->GetArrayField(TEXT("result")));
		const FVector Actual = MwSkin::Apply(Transforms[Index], Point);
		const FString Name = FString::Printf(TEXT("apply %d"), Index);
		TestEqual(Name + TEXT(" x"), Actual.X, Expected.X, SkinTol);
		TestEqual(Name + TEXT(" y"), Actual.Y, Expected.Y, SkinTol);
		TestEqual(Name + TEXT(" z"), Actual.Z, Expected.Z, SkinTol);
	}

	// composes: inner first, then outer.
	const TArray<TSharedPtr<FJsonValue>>& Composes = Json->GetArrayField(TEXT("composes"));
	if (!TestTrue(TEXT("composes not empty"), Composes.Num() > 0))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : Composes)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const int32 Outer = Case->GetIntegerField(TEXT("outer"));
		const int32 Inner = Case->GetIntegerField(TEXT("inner"));
		if (!TestTrue(FString::Printf(TEXT("compose indices %d %d in range"), Outer, Inner),
				Outer >= 0 && Outer < Transforms.Num() && Inner >= 0 && Inner < Transforms.Num()))
		{
			continue;
		}
		const MwSkin::FTransform3 Actual = MwSkin::Compose(Transforms[Outer], Transforms[Inner]);
		SkinExpectTransform(*this, FString::Printf(TEXT("compose %d %d"), Outer, Inner), Actual, SkinReadTransform(Case->GetObjectField(TEXT("result"))));
	}

	// nodes and their world transforms.
	const TArray<TSharedPtr<FJsonValue>>& NodeValues = Json->GetArrayField(TEXT("nodes"));
	if (!TestTrue(TEXT("nodes not empty"), NodeValues.Num() > 0))
	{
		return false;
	}
	TArray<MwSkin::FNode> Nodes;
	for (const TSharedPtr<FJsonValue>& Value : NodeValues)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		MwSkin::FNode Node;
		Node.Parent = Case->HasField(TEXT("parent")) ? Case->GetIntegerField(TEXT("parent")) : -1;
		Node.Transform = SkinReadTransform(Case->GetObjectField(TEXT("transform")));
		Nodes.Add(Node);
	}

	const TArray<TSharedPtr<FJsonValue>>& Worlds = Json->GetArrayField(TEXT("worlds"));
	if (!TestTrue(TEXT("worlds not empty"), Worlds.Num() > 0))
	{
		return false;
	}
	if (!TestTrue(TEXT("one world per node"), Worlds.Num() == Nodes.Num()))
	{
		return false;
	}
	for (int32 I = 0; I < Nodes.Num(); ++I)
	{
		SkinExpectTransform(*this, FString::Printf(TEXT("node world %d"), I), MwSkin::NodeWorld(Nodes, I), SkinReadTransform(Worlds[I]->AsObject()));
	}

	// An index out of range is the identity, as is a parent cycle.
	const MwSkin::FTransform3 Identity;
	SkinExpectTransform(*this, TEXT("node world past the end"), MwSkin::NodeWorld(Nodes, Nodes.Num()), Identity);
	SkinExpectTransform(*this, TEXT("node world before the start"), MwSkin::NodeWorld(Nodes, -2), Identity);

	// bones: their World is the world of the node they name.
	const TArray<TSharedPtr<FJsonValue>>& BoneValues = Json->GetArrayField(TEXT("bones"));
	if (!TestTrue(TEXT("bones not empty"), BoneValues.Num() > 0))
	{
		return false;
	}
	TArray<MwSkin::FBone> Bones;
	for (const TSharedPtr<FJsonValue>& Value : BoneValues)
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		MwSkin::FBone Bone;
		const int32 NodeIndex = Case->GetIntegerField(TEXT("node"));
		Bone.World = MwSkin::NodeWorld(Nodes, NodeIndex);
		Bone.InvBind = SkinReadTransform(Case->GetObjectField(TEXT("inv_bind")));
		for (const TSharedPtr<FJsonValue>& Weight : Case->GetArrayField(TEXT("weights")))
		{
			Bone.Weights.Add(SkinReadWeight(Weight));
		}
		Bones.Add(Bone);
	}

	// skinned: every vertex after the bones that weight it.
	const TArray<TSharedPtr<FJsonValue>>& ShapePoints = Json->GetArrayField(TEXT("shape_points"));
	if (!TestTrue(TEXT("shape_points not empty"), ShapePoints.Num() > 0))
	{
		return false;
	}
	TArray<FVector> Points;
	for (const TSharedPtr<FJsonValue>& Value : ShapePoints)
	{
		Points.Add(MwTest::Vec(Value->AsArray()));
	}
	const TArray<FVector> Skinned = MwSkin::SkinPoints(Points, Bones);

	const TArray<TSharedPtr<FJsonValue>>& ExpectedSkinned = Json->GetArrayField(TEXT("skinned"));
	if (!TestTrue(TEXT("skinned not empty"), ExpectedSkinned.Num() > 0))
	{
		return false;
	}
	if (!TestTrue(TEXT("one skinned point per shape point"), Skinned.Num() == ExpectedSkinned.Num() && Points.Num() == ExpectedSkinned.Num()))
	{
		return false;
	}
	for (int32 I = 0; I < ExpectedSkinned.Num(); ++I)
	{
		const FVector Expected = MwTest::Vec(ExpectedSkinned[I]->AsArray());
		const FString Name = FString::Printf(TEXT("skinned %d"), I);
		TestEqual(Name + TEXT(" x"), Skinned[I].X, Expected.X, SkinTol);
		TestEqual(Name + TEXT(" y"), Skinned[I].Y, Expected.Y, SkinTol);
		TestEqual(Name + TEXT(" z"), Skinned[I].Z, Expected.Z, SkinTol);
	}

	// weight_totals: the unnormalised weight sum of every vertex.
	const TArray<TSharedPtr<FJsonValue>>& WeightTotals = Json->GetArrayField(TEXT("weight_totals"));
	if (!TestTrue(TEXT("weight_totals not empty"), WeightTotals.Num() > 0))
	{
		return false;
	}
	const TArray<double> Totals = MwSkin::WeightTotals(Points.Num(), Bones);
	if (!TestTrue(TEXT("one total per vertex"), Totals.Num() == WeightTotals.Num()))
	{
		return false;
	}
	for (int32 I = 0; I < WeightTotals.Num(); ++I)
	{
		TestEqual(FString::Printf(TEXT("weight total %d"), I), Totals[I], WeightTotals[I]->AsNumber(), SkinTol);
	}

	return true;
}
