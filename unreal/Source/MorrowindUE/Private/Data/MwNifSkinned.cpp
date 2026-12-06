#include "Data/MwNifSkinned.h"
#include "Data/MwCoords.h"
#include "Data/MwNif.h"
#include "Data/MwNifMesh.h"

namespace
{
	// Node types io_scene_mw descends into (as the static path, MwNifMesh.cpp).
	bool SkinnedIsNode(const FString& Type)
	{
		return Type == TEXT("NiNode") || Type == TEXT("NiBSAnimationNode") || Type == TEXT("NiLODNode") ||
			Type == TEXT("NiSwitchNode") || Type == TEXT("NiCollisionSwitch");
	}

	constexpr uint16 SkinnedHiddenFlag = 0x1;
	constexpr uint16 SkinnedAlphaBlendFlag = 0x1;
	constexpr uint16 SkinnedAlphaTestFlag = 0x200;

	struct FSkinnedShape
	{
		int32 Block = INDEX_NONE;
		// The lower-cased names of the shape and of the nodes above it.
		TArray<FString> Names;
		// The node of the NIF's own tree the shape hangs from.
		int32 ParentNode = INDEX_NONE;
		TMap<FString, int32> Properties;
	};

	// The nodes of a NIF in an order where a parent comes first, and its visible shapes.
	struct FSkinnedTree
	{
		TArray<int32> NodeBlocks;
		TMap<int32, int32> NodeOfBlock;
		TArray<MwSkin::FNode> Nodes;
		// Lower-cased node names; the first node of a name wins.
		TMap<FString, int32> NodeOfName;
		TArray<FSkinnedShape> Shapes;
	};

	void SkinnedWalk(const FMwNif& Nif, FSkinnedTree& Tree)
	{
		const TArray<FMwNifBlock>& Blocks = Nif.Blocks;
		struct FVisit { int32 Block; int32 ParentNode; TMap<FString, int32> Properties; bool bHidden; TArray<FString> Names; };
		TArray<FVisit> Stack;
		for (int32 Index = Nif.Roots.Num() - 1; Index >= 0; --Index)
		{
			if (Blocks.IsValidIndex(Nif.Roots[Index]))
			{
				Stack.Add({Nif.Roots[Index], INDEX_NONE, {}, false, {}});
			}
		}
		TSet<int32> Seen;
		while (Stack.Num())
		{
			FVisit Visit = Stack.Pop();
			const FMwNifBlock& B = Blocks[Visit.Block];
			const bool bShape = B.Type == TEXT("NiTriShape");
			if (!bShape && !SkinnedIsNode(B.Type))
			{
				continue;
			}
			FVisit Child{INDEX_NONE, Visit.ParentNode, Visit.Properties, Visit.bHidden || (B.Flags & SkinnedHiddenFlag) != 0, Visit.Names};
			Child.Names.Add(B.Name.ToLower());
			for (const int32 Property : B.Properties)
			{
				if (Blocks.IsValidIndex(Property))
				{
					Child.Properties.Add(Blocks[Property].Type, Property);
				}
			}
			if (bShape)
			{
				if (!Child.bHidden && !B.Name.ToLower().StartsWith(TEXT("tri shadow")) && Blocks.IsValidIndex(B.Data))
				{
					Tree.Shapes.Add({Visit.Block, Child.Names, Visit.ParentNode, Child.Properties});
				}
				continue;
			}
			// A node is a bone, hidden or not: skins may hang on hidden nodes.
			const int32 Node = Tree.NodeBlocks.Add(Visit.Block);
			Tree.NodeOfBlock.Add(Visit.Block, Node);
			Tree.Nodes.Add({Visit.ParentNode, MwNifTransformOf(B.Rotation, B.Translation, B.Scale)});
			if (!Tree.NodeOfName.Contains(B.Name.ToLower()))
			{
				Tree.NodeOfName.Add(B.Name.ToLower(), Node);
			}
			Child.ParentNode = Node;
			for (int32 I = B.Children.Num() - 1; I >= 0; --I)
			{
				const int32 C = B.Children[I];
				if (Blocks.IsValidIndex(C) && !Seen.Contains(C))
				{
					Seen.Add(C);
					Child.Block = C;
					Stack.Add(Child);
				}
			}
		}
	}

	MwSkin::FTransform3 SkinnedTurnOnly(MwSkin::FTransform3 Transform)
	{
		Transform.T = FVector::ZeroVector;
		Transform.S = 1.0;
		return Transform;
	}

	// A shape's points and normals in Morrowind space and its influences on the skeleton's bones.
	struct FSkinnedPoints
	{
		TArray<FVector> Points;
		TArray<FVector> Normals;
		TArray<TArray<TPair<int32, float>>> Influences;
	};

	bool SkinnedPlace(const FMwNif& Nif, const FSkinnedTree& Own, const FSkinnedShape& Shape, const FSkinnedTree& Skeleton,
		int32 AttachBone, bool bMirror, FSkinnedPoints& Out, FString& Error)
	{
		const TArray<FMwNifBlock>& Blocks = Nif.Blocks;
		const FMwNifBlock& B = Blocks[Shape.Block];
		const FMwNifBlock& Data = Blocks[B.Data];
		TArray<FVector> Points;
		TArray<FVector> Normals;
		for (int32 I = 0; I < Data.Vertices.Num(); ++I)
		{
			Points.Add(FVector(Data.Vertices[I]));
			Normals.Add(Data.Normals.IsValidIndex(I) ? FVector(Data.Normals[I]) : FVector::UpVector);
		}
		Out.Influences.SetNum(Points.Num());
		const FMwNifBlock* Skin = Blocks.IsValidIndex(B.Skin) ? &Blocks[B.Skin] : nullptr;
		const FMwNifBlock* SkinData = Skin && Blocks.IsValidIndex(Skin->Data) ? &Blocks[Skin->Data] : nullptr;
		if (SkinData && SkinData->BoneData.Num() == Skin->Bones.Num())
		{
			// OpenMW's rule: the sum over the bones of weight * BoneWorld(InvBind(v)), the bones found by name in the
			// skeleton; normals by the same blend without translations.
			TArray<MwSkin::FBone> Bones, Turns;
			for (int32 I = 0; I < Skin->Bones.Num(); ++I)
			{
				const FString Name = Blocks.IsValidIndex(Skin->Bones[I]) ? Blocks[Skin->Bones[I]].Name.ToLower() : FString();
				const int32* Bone = Skeleton.NodeOfName.Find(Name);
				if (!Bone)
				{
					Error = FString::Printf(TEXT("%s: bone '%s' is not in the skeleton"), *B.Name, *Name);
					return false;
				}
				const FMwNifBoneData& Bd = SkinData->BoneData[I];
				MwSkin::FBone& Placed = Bones.AddDefaulted_GetRef();
				Placed.World = MwSkin::NodeWorld(Skeleton.Nodes, *Bone);
				Placed.InvBind = MwNifTransformOf(Bd.Rotation, Bd.Translation, Bd.Scale);
				for (const TPair<uint16, float>& W : Bd.Weights)
				{
					Placed.Weights.Add({int32(W.Key), double(W.Value)});
					if (Out.Influences.IsValidIndex(W.Key))
					{
						Out.Influences[W.Key].Add({*Bone, W.Value});
					}
				}
				MwSkin::FBone& Turn = Turns.Add_GetRef(Placed);
				Turn.World = SkinnedTurnOnly(Turn.World);
				Turn.InvBind = SkinnedTurnOnly(Turn.InvBind);
			}
			Out.Points = MwSkin::SkinPoints(Points, Bones);
			Out.Normals = MwSkin::SkinPoints(Normals, Turns);
		}
		else
		{
			// Rigid: the shape under its own nodes, hung on the attach bone of the skeleton (or on the skeleton's
			// root space for the skeleton's own shapes).
			MwSkin::FTransform3 Local = MwSkin::Compose(MwSkin::NodeWorld(Own.Nodes, Shape.ParentNode),
				MwNifTransformOf(B.Rotation, B.Translation, B.Scale));
			if (bMirror)
			{
				// x -> -x: the first row of the rotation and the x of the translation change sign.
				Local.R[0] = -Local.R[0];
				Local.R[1] = -Local.R[1];
				Local.R[2] = -Local.R[2];
				Local.T.X = -Local.T.X;
			}
			const MwSkin::FTransform3 World = AttachBone == INDEX_NONE ? Local : MwSkin::Compose(MwSkin::NodeWorld(Skeleton.Nodes, AttachBone), Local);
			const MwSkin::FTransform3 Turn = SkinnedTurnOnly(World);
			int32 Follow = AttachBone;
			if (Follow == INDEX_NONE && &Own == &Skeleton)
			{
				Follow = Shape.ParentNode;
			}
			for (int32 I = 0; I < Points.Num(); ++I)
			{
				Out.Points.Add(MwSkin::Apply(World, Points[I]));
				Out.Normals.Add(MwSkin::Apply(Turn, Normals[I]));
				Out.Influences[I].Add({FMath::Max(Follow, 0), 1.f});
			}
		}
		for (FVector& N : Out.Normals)
		{
			N = N.GetSafeNormal();
		}
		return true;
	}
}

MwSkin::FTransform3 MwNifTransformOf(const float Rotation[9], const FVector3f& Translation, float Scale)
{
	MwSkin::FTransform3 Out;
	for (int32 I = 0; I < 9; ++I)
	{
		Out.R[I] = Rotation[I];
	}
	Out.T = FVector(Translation);
	Out.S = Scale;
	return Out;
}

FTransform MwSkinToUe(const MwSkin::FTransform3& Transform)
{
	// U = M R M with M = diag(1, -1, 1); Unreal matrices take row vectors: element [Col][Row] holds U[Row][Col].
	FMatrix Matrix = FMatrix::Identity;
	for (int32 Row = 0; Row < 3; ++Row)
	{
		for (int32 Col = 0; Col < 3; ++Col)
		{
			const double Sign = ((Row == 1) != (Col == 1)) ? -1.0 : 1.0;
			Matrix.M[Col][Row] = Transform.R[Row * 3 + Col] * Sign;
		}
	}
	return FTransform(FQuat(Matrix).GetNormalized(), MwCoords::ToUePosition(Transform.T), FVector(Transform.S));
}

bool MwNifSkinnedPoints(const FMwNif& Nif, TArray<int32>& OutShapeBlocks, TArray<TArray<FVector>>& OutPoints, FString& Error)
{
	FSkinnedTree Tree;
	SkinnedWalk(Nif, Tree);
	for (const FSkinnedShape& Shape : Tree.Shapes)
	{
		FSkinnedPoints Placed;
		if (!SkinnedPlace(Nif, Tree, Shape, Tree, INDEX_NONE, false, Placed, Error))
		{
			return false;
		}
		OutShapeBlocks.Add(Shape.Block);
		OutPoints.Add(MoveTemp(Placed.Points));
	}
	return true;
}

bool MwPartsToSkinned(const FMwNif& SkeletonNif, TConstArrayView<FMwSkinnedPart> Parts, FMwSkinnedMesh& Out, TMap<FName, FMwSlotDesc>& Slots, FString& Error)
{
	FSkinnedTree Skeleton;
	SkinnedWalk(SkeletonNif, Skeleton);
	if (Skeleton.NodeBlocks.IsEmpty())
	{
		Error = TEXT("the skeleton has no nodes");
		return false;
	}
	TSet<FName> UsedNames;
	for (int32 I = 0; I < Skeleton.NodeBlocks.Num(); ++I)
	{
		FMwSkinnedBone& Bone = Out.Bones.AddDefaulted_GetRef();
		// Bone names must be unique; a nameless or repeated node gets its block index.
		FString Name = SkeletonNif.Blocks[Skeleton.NodeBlocks[I]].Name;
		if (Name.IsEmpty() || UsedNames.Contains(FName(*Name)))
		{
			Name = FString::Printf(TEXT("%s#%d"), *Name, Skeleton.NodeBlocks[I]);
		}
		Bone.Name = FName(*Name);
		UsedNames.Add(Bone.Name);
		Bone.Parent = Skeleton.Nodes[I].Parent;
		Bone.LocalPose = MwSkinToUe(Skeleton.Nodes[I].Transform);
	}
	for (const FMwSkinnedPart& Part : Parts)
	{
		if (!Part.Nif)
		{
			continue;
		}
		const bool bSelf = Part.Nif == &SkeletonNif;
		FSkinnedTree Own;
		if (!bSelf)
		{
			SkinnedWalk(*Part.Nif, Own);
		}
		const FSkinnedTree& Tree = bSelf ? Skeleton : Own;
		int32 AttachBone = INDEX_NONE;
		if (!Part.AttachBone.IsEmpty())
		{
			const int32* Found = Skeleton.NodeOfName.Find(Part.AttachBone.ToLower());
			if (!Found)
			{
				Error = FString::Printf(TEXT("attach bone '%s' is not in the skeleton"), *Part.AttachBone);
				return false;
			}
			AttachBone = *Found;
		}
		const TArray<FMwNifBlock>& Blocks = Part.Nif->Blocks;
		const bool bMirror = Part.AttachBone.Contains(TEXT("Left"), ESearchCase::CaseSensitive);
		const FString Filter = Part.Filter.ToLower();
		for (const FSkinnedShape& Shape : Tree.Shapes)
		{
			const FMwNifBlock& ShapeBlock = Blocks[Shape.Block];
			const bool bSkinned = Blocks.IsValidIndex(ShapeBlock.Skin);
			if (bSkinned && !Filter.IsEmpty() && !Shape.Names.ContainsByPredicate([&Filter](const FString& Name)
			{
				return Name.StartsWith(Filter) || Name.StartsWith(TEXT("tri ") + Filter);
			}))
			{
				continue;
			}
			FSkinnedPoints Placed;
			if (!SkinnedPlace(*Part.Nif, Tree, Shape, Skeleton, AttachBone, bMirror && !bSkinned, Placed, Error))
			{
				return false;
			}
			const FMwNifBlock& Data = Blocks[Blocks[Shape.Block].Data];
			// The material description of the static path (material_record of blender_nif_to_glb.py).
			FString Texture;
			FString Alpha = TEXT("opaque");
			TOptional<double> Threshold;
			bool bVertexColors = false;
			if (Shape.Properties.Num())
			{
				bVertexColors = Data.Colors.Num() == Data.Vertices.Num();
				if (const int32* Tex = Shape.Properties.Find(TEXT("NiTexturingProperty")))
				{
					const int32 Source = Blocks[*Tex].BaseTexture;
					if (Blocks.IsValidIndex(Source) && !Blocks[Source].FileName.IsEmpty())
					{
						Texture = MwNifTexturePath(Blocks[Source].FileName);
					}
				}
				if (const int32* AlphaProp = Shape.Properties.Find(TEXT("NiAlphaProperty")))
				{
					const FMwNifBlock& A = Blocks[*AlphaProp];
					if (A.Flags & SkinnedAlphaBlendFlag)
					{
						Alpha = TEXT("blend");
					}
					else if (A.Flags & SkinnedAlphaTestFlag)
					{
						Alpha = TEXT("test");
						Threshold = A.TestRef / 255.0;
					}
				}
			}
			const FName Slot = MwSlotName(MwSlotRecordJson(Texture, Alpha, Threshold, bVertexColors, false));
			Slots.Add(Slot, FMwSlotDesc{Alpha, Texture, bVertexColors, false});
			FMwSkinnedSection& Section = Out.Sections.AddDefaulted_GetRef();
			Section.Slot = Slot;
			for (int32 V = 0; V < Placed.Points.Num(); ++V)
			{
				Section.Positions.Add(FVector3f(MwCoords::ToUePosition(Placed.Points[V])));
				Section.Normals.Add(FVector3f(Placed.Normals[V].X, -Placed.Normals[V].Y, Placed.Normals[V].Z));
				Section.UVs.Add(Data.Uvs.IsValidIndex(V) ? Data.Uvs[V] : FVector2f(0.f, 1.f));
			}
			Section.Influences = MoveTemp(Placed.Influences);
			for (int32 I = 0; I + 2 < Data.Triangles.Num(); I += 3)
			{
				// A mirrored part turns its faces inside out: keep them facing out by reversing the corners.
				const bool bFlip = bMirror && !bSkinned;
				Section.Indices.Add(Data.Triangles[I]);
				Section.Indices.Add(Data.Triangles[bFlip ? I + 2 : I + 1]);
				Section.Indices.Add(Data.Triangles[bFlip ? I + 1 : I + 2]);
			}
		}
	}
	if (Out.Sections.IsEmpty())
	{
		Error = TEXT("no visible shapes");
		return false;
	}
	return true;
}

bool MwNifToSkinned(const FMwNif& Nif, FMwSkinnedMesh& Out, TMap<FName, FMwSlotDesc>& Slots, FString& Error)
{
	const FMwSkinnedPart Self{&Nif, FString()};
	return MwPartsToSkinned(Nif, TConstArrayView<FMwSkinnedPart>(&Self, 1), Out, Slots, Error);
}
