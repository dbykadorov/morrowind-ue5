#include "Data/MwActorBox.h"
#include "Data/MwCoords.h"
#include "Data/MwNif.h"
#include "Data/MwNifSkinned.h"

namespace
{
	// One NiBoxBV, exactly as bulletnifloader.cpp stores it: the numbers of the file, no transform applied.
	struct FActorBoxBound
	{
		int32 Block = INDEX_NONE;
		FString Node;
		int32 Flags = 0;
		FVector Center = FVector::ZeroVector;
		FVector Half = FVector::ZeroVector;
		// Where the node hangs and how big it is: the loader uses neither for the box.
		FVector NodeTranslation = FVector::ZeroVector;
		double NodeScale = 1.0;
	};

	// The counts of what the file stores, over every block (not only the reachable ones).
	void ActorBoxCounts(const FMwNif& Nif, FMwActorBox& Out)
	{
		for (const FMwNifBlock& B : Nif.Blocks)
		{
			if (B.Type == TEXT("RootCollisionNode"))
			{
				++Out.RootCollisionNodes;
			}
			if (B.BoundKind == 0)
			{
				++Out.SphereNodes;
			}
			else if (B.BoundKind == 1)
			{
				++Out.BoxNodes;
			}
		}
	}

	// bulletnifloader.cpp:262-286 over one root: depth first over the children links, in link order. Every
	// BOX_BV stores its centre and extents over the previous one; a node that has a bounding volume and the
	// BBox collision flag ends the search, with whatever box is standing at that moment. Visited guards the
	// walk against a child listed twice or against a cycle; no Morrowind mesh has one.
	bool WalkForBoundingBox(const FMwNif& Nif, int32 Root, TArray<bool>& Visited, FActorBoxBound& Last,
		bool& OutHaveLast)
	{
		TArray<int32> Stack;
		Stack.Add(Root);
		while (Stack.Num() > 0)
		{
			const int32 I = Stack.Pop();
			if (Visited[I])
			{
				continue;
			}
			Visited[I] = true;
			const FMwNifBlock& B = Nif.Blocks[I];
			if (B.BoundKind >= 0) // node.hasBounds
			{
				if (B.BoundKind == 1) // Nif::NiBoundingVolume::Type::BOX_BV
				{
					FActorBoxBound Bound;
					Bound.Block = I;
					Bound.Node = B.Name;
					Bound.Flags = B.Flags;
					Bound.Center = FVector(B.BoundCenter.X, B.BoundCenter.Y, B.BoundCenter.Z);
					Bound.Half = FVector(B.BoundExtents.X, B.BoundExtents.Y, B.BoundExtents.Z);
					Bound.NodeTranslation = FVector(B.Translation.X, B.Translation.Y, B.Translation.Z);
					Bound.NodeScale = B.Scale;
					Last = MoveTemp(Bound);
					OutHaveLast = true;
				}
				// A NiSphereBV or a NiUnionBV is only logged by OpenMW ("Unsupported NiBoundingVolume type");
				// the box the walk carries stays as it is.
				if (MwActorBoxRules::HasBBoxCollision(B.Flags))
				{
					return true;
				}
			}
			for (auto It = B.Children.rbegin(); It != B.Children.rend(); ++It)
			{
				if (*It >= 0 && *It < Nif.Blocks.Num())
				{
					Stack.Add(*It);
				}
			}
		}
		return false;
	}

	// The bounds of the drawn shapes in the bind pose: what this project reads when the mesh has no NiBoxBV.
	// OpenMW reads the bounds of the collision shape instead, which it builds from RootCollisionNode subgraphs.
	// The shapes here are the ones a renderer draws (visible, not "Tri Shadow", reachable from a root);
	// tools/tes3tool/actor_box.py walks every geometry block of the file. No model of Morrowind.esm comes here,
	// so the two agree in practice.
	void ActorBoxMeshBounds(const FMwNif& Nif, FMwActorBox& Out)
	{
		TArray<int32> ShapeBlocks;
		TArray<TArray<FVector>> Points;
		FString Error;
		if (!MwNifSkinnedPoints(Nif, ShapeBlocks, Points, Error))
		{
			return;
		}
		FVector Low(0.0, 0.0, 0.0);
		FVector High(0.0, 0.0, 0.0);
		for (const TArray<FVector>& Shape : Points)
		{
			for (const FVector& Point : Shape)
			{
				if (Out.MeshVertices == 0)
				{
					Low = High = Point;
				}
				++Out.MeshVertices;
				Low = FVector(FMath::Min(Low.X, Point.X), FMath::Min(Low.Y, Point.Y), FMath::Min(Low.Z, Point.Z));
				High = FVector(FMath::Max(High.X, Point.X), FMath::Max(High.Y, Point.Y), FMath::Max(High.Z, Point.Z));
			}
		}
		if (Out.MeshVertices == 0)
		{
			return;
		}
		Out.MeshHalf = (High - Low) * 0.5;
		// actor.cpp:47 puts the fallback box at (0, 0, half z): it stands on the actor.
		Out.MeshCenter = FVector(0.0, 0.0, Out.MeshHalf.Z);
	}
}

namespace MwActorBoxRules
{
	bool HasBBoxCollision(uint16 Flags)
	{
		return (Flags & BBoxCollisionFlag) != 0;
	}

	const TCHAR* ShapeName(EMwActorCollisionShape Shape)
	{
		switch (Shape)
		{
		case EMwActorCollisionShape::Aabb:
			return TEXT("aabb");
		case EMwActorCollisionShape::RotatingBox:
			return TEXT("rotating_box");
		case EMwActorCollisionShape::Cylinder:
			return TEXT("cylinder");
		}
		return TEXT("aabb");
	}

	bool ShapeOf(const FString& Name, EMwActorCollisionShape& Out)
	{
		if (Name.Equals(TEXT("aabb"), ESearchCase::CaseSensitive))
		{
			Out = EMwActorCollisionShape::Aabb;
			return true;
		}
		if (Name.Equals(TEXT("rotating_box"), ESearchCase::CaseSensitive))
		{
			Out = EMwActorCollisionShape::RotatingBox;
			return true;
		}
		if (Name.Equals(TEXT("cylinder"), ESearchCase::CaseSensitive))
		{
			Out = EMwActorCollisionShape::Cylinder;
			return true;
		}
		return false;
	}

	EMwActorCollisionShape PickShape(const FVector& Center, const FVector& Half, EMwActorCollisionShape Configured,
		bool& OutInvariant)
	{
		// actor.cpp:62, with the same exact test on the centre the C++ does.
		if (Center.X == 0.0 && Center.Y == 0.0 && FMath::Abs(Half.X - Half.Y) < XyTolerance)
		{
			OutInvariant = Configured != EMwActorCollisionShape::RotatingBox;
			return Configured;
		}
		OutInvariant = false;
		return EMwActorCollisionShape::RotatingBox;
	}
}

void MwActorBoxOf(const FMwNif& Nif, const FMwActorBoxOptions& Options, FMwActorBox& Out)
{
	Out = FMwActorBox{};
	Out.ConfiguredShape = Options.ConfiguredShape;
	Out.bIsNpc = Options.bIsNpc;
	ActorBoxCounts(Nif, Out);
	ActorBoxMeshBounds(Nif, Out);

	// bulletnifloader.cpp:199-213: the roots in the order of the root table, the first one whose walk answers
	// yes wins. mCollisionBox is not reset between the roots, so a box an earlier walk stored stands when the
	// later ones read none.
	FActorBoxBound Last;
	bool bHaveLast = false;
	// One visited set for the whole search: a child listed under two roots is walked once, which is the same
	// thing tools/tes3tool/actor_box.py does (no Morrowind actor mesh shares a node between roots).
	TArray<bool> Visited;
	Visited.Init(false, Nif.Blocks.Num());
	for (const int32 Root : Nif.Roots)
	{
		if (Root < 0 || Root >= Nif.Blocks.Num())
		{
			continue;
		}
		if (WalkForBoundingBox(Nif, Root, Visited, Last, bHaveLast))
		{
			Out.bWalkStopped = true;
			break;
		}
	}

	if (bHaveLast)
	{
		Out.Source = Out.bWalkStopped ? TEXT("nibv") : TEXT("nibv_unflagged");
		Out.Node = Last.Node;
		Out.Center = Last.Center;
		Out.Half = Last.Half;
		Out.NodeFlags = Last.Flags;
		Out.NodeTranslation = Last.NodeTranslation;
		Out.NodeScale = Last.NodeScale;
	}
	else if (!Options.bIsNpc && Out.MeshVertices > 0)
	{
		// actor.cpp:34-48, for an actor that is not a NPC only.
		Out.Source = TEXT("mesh_bounds");
		Out.Center = Out.MeshCenter;
		Out.Half = Out.MeshHalf;
	}
	else
	{
		// A NPC gets no fallback, and a mesh with no shape has no bounds: OpenMW keeps a zero box and, for a
		// creature, logs "Error: Failed to calculate bounding box for actor".
		Out.Source = TEXT("none");
	}

	Out.Shape = MwActorBoxRules::PickShape(Out.Center, Out.Half, Options.ConfiguredShape, Out.bRotationallyInvariant);
	Out.CenterUe = MwCoords::ToUePosition(Out.Center);
	Out.HalfUe = FVector(FMath::Abs(Out.Half.X), FMath::Abs(Out.Half.Y), FMath::Abs(Out.Half.Z))
		* MwCoords::UnitsToCm;
}

FMwActorBox MwActorBoxScaled(const FMwActorBox& Box, const FVector& Scale)
{
	FMwActorBox Out = Box;
	// actor.cpp updateScale: componentMultiply by the actor scale, for the offset and the half extents alike.
	Out.Center = Box.Center * Scale;
	Out.Half = Box.Half * Scale;
	Out.CenterUe = MwCoords::ToUePosition(Out.Center);
	Out.HalfUe = FVector(FMath::Abs(Out.Half.X), FMath::Abs(Out.Half.Y), FMath::Abs(Out.Half.Z))
		* MwCoords::UnitsToCm;
	Out.Shape = MwActorBoxRules::PickShape(Out.Center, Out.Half, Box.ConfiguredShape, Out.bRotationallyInvariant);
	return Out;
}
