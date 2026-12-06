// Copyright (c) Morrowind Contributors. See LICENSE.

/* The data behind the distant statics of runtime step 35 P3c: what the cells the streamer does not build would
   put on the island, and which of those instances are big enough to be worth a silhouette. No UObject, no mesh:
   the next portion turns the groups it selects into instanced static meshes drawn in the haze of the distant land. */

#include "Data/MwDistantStatics.h"

#include "Data/MwCellDoc.h"
#include "Data/MwCellPlan.h"
#include "Data/MwCellSource.h"

namespace
{
	// The order of the cell grids: the same list every run, whatever order the maps of the content came in.
	// The name is prefixed (Data/MwDistantLand.cpp has an anonymous namespace CellLess of its own, and the two files
	// now sit in one unity chunk of Private/Data, where a bare name would be a redefinition - runtime step 35 P3c).
	bool DistantStaticsCellLess(const FIntPoint& A, const FIntPoint& B)
	{
		return A.X != B.X ? A.X < B.X : A.Y < B.Y;
	}

	// Every instance of every group of one cell, groups by key, instances in the order the plan put them in.
	void AppendGroups(const TMap<FString, TArray<FMwPlacedInstance>>& Groups, FIntPoint Grid,
		TArray<FMwDistantStaticRef>& Out)
	{
		TArray<FString> Keys;
		Groups.GetKeys(Keys);
		Keys.Sort();
		for (const FString& Key : Keys)
		{
			const TArray<FMwPlacedInstance>* Instances = Groups.Find(Key);
			if (Instances == nullptr)
			{
				continue;
			}
			for (const FMwPlacedInstance& Instance : *Instances)
			{
				Out.Add(FMwDistantStaticRef{Key, Instance.Transform, Grid});
			}
		}
	}

	// The largest absolute scale axis of a transform: how much the model is blown up where it stands.
	float LargestScale(const FTransform& Transform)
	{
		const FVector Scale = Transform.GetScale3D();
		return FMath::Max(FMath::Max(FMath::Abs(float(Scale.X)), FMath::Abs(float(Scale.Y))), FMath::Abs(float(Scale.Z)));
	}
}

TArray<FMwDistantStaticRef> MwDistantStaticRefs(const FMwContent& Content)
{
	TArray<FMwDistantStaticRef> Refs;

	// The exterior cells of the content, in grid order. Exteriors is keyed by the grid, so everything in it is
	// outside; the interiors of Interiors are keyed by name and have no statics beyond the ring.
	TArray<FIntPoint> Grids;
	Content.Exteriors.GetKeys(Grids);
	Grids.Sort(DistantStaticsCellLess);

	Refs.Reserve(128 * 1024);
	for (const FIntPoint& Grid : Grids)
	{
		FMwCellDoc Doc;
		if (!MwCellDocFromContent(Content, Grid, Doc))
		{
			continue;
		}
		// The plan of the cell as the game would build it: nothing skipped, no key forced out of collision.
		const FMwCellPlan Plan = MwPlanCell(Doc, TSet<FString>(), TSet<FString>(), &Content);
		// The instances that are drawn in full today: the colliding ones and the plain ones. MeshesNoShadow is the
		// models of the lights, which have nothing to haze and are not silhouettes.
		AppendGroups(Plan.Meshes, Grid, Refs);
		AppendGroups(Plan.MeshesNoCollision, Grid, Refs);
	}
	return Refs;
}

float MwGlbRadiusCm(const FMwGlbMesh& Mesh)
{
	FVector3f Min(TNumericLimits<float>::Max(), TNumericLimits<float>::Max(), TNumericLimits<float>::Max());
	FVector3f Max(-TNumericLimits<float>::Max(), -TNumericLimits<float>::Max(), -TNumericLimits<float>::Max());
	int32 Count = 0;
	for (const FMwGlbSection& Section : Mesh.Sections)
	{
		for (const FVector3f& Position : Section.Positions)
		{
			Min.X = FMath::Min(Min.X, Position.X);
			Min.Y = FMath::Min(Min.Y, Position.Y);
			Min.Z = FMath::Min(Min.Z, Position.Z);
			Max.X = FMath::Max(Max.X, Position.X);
			Max.Y = FMath::Max(Max.Y, Position.Y);
			Max.Z = FMath::Max(Max.Z, Position.Z);
			++Count;
		}
	}
	if (Count == 0)
	{
		return 0.0f;
	}
	// Half the diagonal of the box: the farthest point of the model from its centre, in cm.
	const FVector3f Extent = Max - Min;
	return 0.5f * FMath::Sqrt(Extent.X * Extent.X + Extent.Y * Extent.Y + Extent.Z * Extent.Z);
}

TArray<FMwDistantStaticGroup> MwSelectDistantStatics(const TArray<FMwDistantStaticRef>& Refs,
	TFunctionRef<float(const FString&)> ModelRadiusCm, float MinRadiusCm)
{
	// The radius asked for, by key: one call per distinct key, however many refs of that key there are.
	TMap<FString, float> Radii;
	// Which group a key has, while the groups are still being filled.
	TMap<FString, int32> Slot;
	TArray<FMwDistantStaticGroup> Groups;

	for (const FMwDistantStaticRef& Ref : Refs)
	{
		float Radius;
		if (const float* Known = Radii.Find(Ref.GlbKey))
		{
			Radius = *Known;
		}
		else
		{
			Radius = ModelRadiusCm(Ref.GlbKey);
			Radii.Add(Ref.GlbKey, Radius);
		}
		// A model we cannot measure is never drawn: its silhouette would be a guess.
		if (Radius < 0.0f)
		{
			continue;
		}
		// The model at its own scale must reach MinRadiusCm; a small model blown up is still small.
		if (Radius * LargestScale(Ref.Transform) < MinRadiusCm)
		{
			continue;
		}
		int32* Index = Slot.Find(Ref.GlbKey);
		if (Index == nullptr)
		{
			Groups.AddDefaulted();
			FMwDistantStaticGroup& Fresh = Groups.Last();
			Fresh.GlbKey = Ref.GlbKey;
			Fresh.ModelRadiusCm = Radius;
			Slot.Add(Ref.GlbKey, Groups.Num() - 1);
			Index = Slot.Find(Ref.GlbKey);
		}
		FMwDistantStaticGroup& Group = Groups[*Index];
		Group.Transforms.Add(Ref.Transform);
		Group.Cells.Add(Ref.Cell);
	}

	// One instanced static mesh per group, in a stable order.
	Groups.Sort([](const FMwDistantStaticGroup& A, const FMwDistantStaticGroup& B) { return A.GlbKey < B.GlbKey; });
	return Groups;
}
