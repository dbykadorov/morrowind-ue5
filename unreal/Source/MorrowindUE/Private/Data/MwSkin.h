#pragma once

#include "CoreMinimal.h"

// The rules by which OpenMW places the vertices of a skinned NIF shape (tools/tes3tool/skinning.py, tag
// openmw-0.48.0, components/sceneutil/riggeometry.cpp): a vertex is the sum over the bones that weight it of
// weight * BoneWorld(InvBind(vertex)). Morrowind units and axes.
namespace MwSkin
{
	// A NIF transform: a point v goes to R v * S + T, R stored row by row.
	struct FTransform3
	{
		double R[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
		FVector T = FVector::ZeroVector;
		double S = 1.0;
	};

	FVector Apply(const FTransform3& Transform, const FVector& Point);
	// Inner first, then Outer: R = Ro * Ri, S = So * Si, T = Apply(Outer, Ti).
	FTransform3 Compose(const FTransform3& Outer, const FTransform3& Inner);

	struct FNode
	{
		int32 Parent = -1;
		FTransform3 Transform;
	};
	// From the node's space to the space of the root's parent (the root's transform outermost).
	FTransform3 NodeWorld(TConstArrayView<FNode> Nodes, int32 Index);

	struct FBone
	{
		FTransform3 World;
		FTransform3 InvBind;
		// (vertex index, weight); weights are not normalised.
		TArray<TPair<int32, double>> Weights;
	};
	// The vertices after every bone that weights them has moved them; a vertex no bone lists keeps its point.
	TArray<FVector> SkinPoints(TConstArrayView<FVector> Points, TConstArrayView<FBone> Bones);
	// For vertices 0 .. Count - 1 the sum of their weights over all bones.
	TArray<double> WeightTotals(int32 Count, TConstArrayView<FBone> Bones);
}
