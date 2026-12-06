#include "Data/MwSkin.h"

namespace MwSkin
{
	FVector Apply(const FTransform3& Transform, const FVector& Point)
	{
		// apply(): (R v) * S + T, the rotation stored row by row.
		const double X = Point.X;
		const double Y = Point.Y;
		const double Z = Point.Z;
		return FVector(
			(Transform.R[0] * X + Transform.R[1] * Y + Transform.R[2] * Z) * Transform.S + Transform.T.X,
			(Transform.R[3] * X + Transform.R[4] * Y + Transform.R[5] * Z) * Transform.S + Transform.T.Y,
			(Transform.R[6] * X + Transform.R[7] * Y + Transform.R[8] * Z) * Transform.S + Transform.T.Z);
	}

	FTransform3 Compose(const FTransform3& Outer, const FTransform3& Inner)
	{
		// compose(): inner first, then outer.
		FTransform3 Result;
		for (int32 Row = 0; Row < 3; ++Row)
		{
			for (int32 Col = 0; Col < 3; ++Col)
			{
				double Sum = 0.0;
				for (int32 K = 0; K < 3; ++K)
				{
					Sum += Outer.R[Row * 3 + K] * Inner.R[K * 3 + Col];
				}
				Result.R[Row * 3 + Col] = Sum;
			}
		}
		Result.T = Apply(Outer, Inner.T);
		Result.S = Outer.S * Inner.S;
		return Result;
	}

	FTransform3 NodeWorld(TConstArrayView<FNode> Nodes, int32 Index)
	{
		// node_world(): the chain of nodes up to the root, then composed with the root outermost. A parent
		// cycle or an index out of range is the identity here (Python raises; this must not crash).
		TArray<int32> Chain;
		TSet<int32> Seen;
		int32 Walk = Index;
		while (Walk != -1)
		{
			if (Walk < 0 || Walk >= Nodes.Num() || Seen.Contains(Walk))
			{
				return FTransform3();
			}
			Seen.Add(Walk);
			Chain.Add(Walk);
			Walk = Nodes[Walk].Parent;
		}

		FTransform3 World;
		for (int32 I = Chain.Num() - 1; I >= 0; --I)
		{
			World = Compose(World, Nodes[Chain[I]].Transform);
		}
		return World;
	}

	TArray<FVector> SkinPoints(TConstArrayView<FVector> Points, TConstArrayView<FBone> Bones)
	{
		// skin_points(): the sum over the bones that weight a vertex of weight * BoneWorld(InvBind(v)); a
		// vertex no bone lists keeps its own point. A vertex index out of range is skipped.
		TArray<FVector> Skinned;
		Skinned.SetNum(Points.Num());
		TArray<bool> Weighted;
		Weighted.Init(false, Points.Num());
		for (const FBone& Bone : Bones)
		{
			for (const TPair<int32, double>& Entry : Bone.Weights)
			{
				const int32 Vertex = Entry.Key;
				if (Vertex < 0 || Vertex >= Points.Num())
				{
					continue;
				}
				const FVector Moved = Apply(Bone.World, Apply(Bone.InvBind, Points[Vertex]));
				if (!Weighted[Vertex])
				{
					Skinned[Vertex] = Moved * Entry.Value;
					Weighted[Vertex] = true;
				}
				else
				{
					Skinned[Vertex] += Moved * Entry.Value;
				}
			}
		}
		for (int32 I = 0; I < Points.Num(); ++I)
		{
			if (!Weighted[I])
			{
				Skinned[I] = Points[I];
			}
		}
		return Skinned;
	}

	TArray<double> WeightTotals(int32 Count, TConstArrayView<FBone> Bones)
	{
		// weight_totals(): the unnormalised sum of the weights of every vertex.
		TArray<double> Totals;
		if (Count > 0)
		{
			Totals.Init(0.0, Count);
		}
		for (const FBone& Bone : Bones)
		{
			for (const TPair<int32, double>& Entry : Bone.Weights)
			{
				if (Entry.Key >= 0 && Entry.Key < Totals.Num())
				{
					Totals[Entry.Key] += Entry.Value;
				}
			}
		}
		return Totals;
	}
}
