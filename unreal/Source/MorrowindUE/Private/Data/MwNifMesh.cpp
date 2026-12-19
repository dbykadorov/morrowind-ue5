#include "Data/MwNifMesh.h"
#include "Data/MwCoords.h"
#include "Data/MwNif.h"
#include "Misc/SecureHash.h"
#include "Algo/Sort.h"

namespace
{
	// Node types io_scene_mw descends into; any other type (RootCollisionNode, NiBSParticleNode, AvoidNode,
	// NiTextureEffect, particles) is dropped with everything under it.
	bool IsNode(const FString& Type)
	{
		return Type == TEXT("NiNode") || Type == TEXT("NiBSAnimationNode") || Type == TEXT("NiLODNode") ||
			Type == TEXT("NiSwitchNode") || Type == TEXT("NiCollisionSwitch");
	}

	constexpr uint16 HiddenFlag = 0x1;
	constexpr uint16 AlphaBlendFlag = 0x1;
	constexpr uint16 AlphaTestFlag = 0x200;

	// v' = R * v * S + T with R row-major as stored.
	struct FMwXform
	{
		FMatrix44d M = FMatrix44d::Identity;

		static FMwXform Of(const FMwNifBlock& B)
		{
			FMwXform X;
			for (int32 Row = 0; Row < 3; ++Row)
			{
				for (int32 Col = 0; Col < 3; ++Col)
				{
					// Unreal matrices transform row vectors: element [Col][Row] holds R[Row][Col].
					X.M.M[Col][Row] = double(B.Rotation[Row * 3 + Col]) * B.Scale;
				}
			}
			X.M.M[3][0] = B.Translation.X;
			X.M.M[3][1] = B.Translation.Y;
			X.M.M[3][2] = B.Translation.Z;
			return X;
		}
		static FMwXform Of(const float Rotation[9], const FVector3f& Translation, float Scale)
		{
			FMwNifBlock B;
			FMemory::Memcpy(B.Rotation, Rotation, sizeof(B.Rotation));
			B.Translation = Translation;
			B.Scale = Scale;
			return Of(B);
		}
		// This transform applied after Inner (parent * child).
		FMwXform operator*(const FMwXform& Inner) const
		{
			FMwXform X;
			X.M = Inner.M * M;
			return X;
		}
		FVector3d Point(const FVector3f& P) const { return M.TransformPosition(FVector3d(P)); }
		FVector3d Dir(const FVector3f& D) const { return M.TransformVector(FVector3d(D)); }
	};

	struct FShapeRef
	{
		int32 Shape;
		FMwXform World;
		// The nearest property of each type, from the shape up to the root.
		TMap<FString, int32> Properties;
	};

	FVector3f ToUe(const FVector3d& Nif)
	{
		// GLB = NIF * 0.01 in Blender axes (x, y, z) exported y-up; MwCoords::GlbToUe gives (x, -y, z) * GlbToCm.
		return FVector3f(float(Nif.X * 0.01 * MwCoords::GlbToCm), float(-Nif.Y * 0.01 * MwCoords::GlbToCm), float(Nif.Z * 0.01 * MwCoords::GlbToCm));
	}

	FVector3f DirToUe(const FVector3d& Nif)
	{
		const FVector3d N = Nif.GetSafeNormal();
		return FVector3f(float(N.X), float(-N.Y), float(N.Z));
	}

	// io_scene_mw's "remove doubles" (nif_utils.unique_rows, precision 0.001 in Blender units): vertices whose
	// positions (NIF units * 0.01 as float32, times the world scale of the shape) and skin weights round to the same
	// grid point become the first of them. Returns for each vertex the vertex whose position it takes.
	TArray<int32> MergedVertices(const TArray<FVector3f>& Vertices, const FVector3d& Scale, const TArray<TArray<float>>& Weights)
	{
		const int32 Num = Vertices.Num();
		TArray<int32> Map;
		Map.SetNum(Num);
		TMap<FString, int32> First;
		for (int32 V = 0; V < Num; ++V)
		{
			FString Key;
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				// float32 throughout, as numpy computes it (vertices, matrices and weights are float32).
				const float Value = Vertices[V][Axis] * 0.01f * float(Scale[Axis]) / 0.001f;
				Key += FString::Printf(TEXT("%lld,"), int64(FMath::RoundHalfToEven(Value)));
			}
			for (const TArray<float>& Bone : Weights)
			{
				Key += FString::Printf(TEXT("%lld,"), int64(FMath::RoundHalfToEven(Bone[V] / 0.001f)));
			}
			Map[V] = First.FindOrAdd(Key, V);
		}
		// Only when it merges something and keeps more than 3 vertices.
		if (First.Num() >= Num || First.Num() <= 3)
		{
			for (int32 V = 0; V < Num; ++V)
			{
				Map[V] = V;
			}
		}
		return Map;
	}

	// Blender keeps a NIF vertex colour as an sRGB byte and the glTF export writes it linear.
	FVector4f GlbColor(const FVector4f& Nif)
	{
		auto Byte = [](float C) { return FMath::Clamp(FMath::FloorToFloat(C * 255.f + 0.5f), 0.f, 255.f) / 255.f; };
		auto Linear = [](float C) { return C <= 0.04045f ? C / 12.92f : FMath::Pow((C + 0.055f) / 1.055f, 2.4f); };
		return FVector4f(Linear(Byte(Nif.X)), Linear(Byte(Nif.Y)), Linear(Byte(Nif.Z)), Byte(Nif.W));
	}

	// Python's repr of round(x, 4).
	FString PythonFloat(double Value)
	{
		FString S = FString::Printf(TEXT("%.4f"), FMath::RoundToDouble(Value * 10000.0) / 10000.0);
		while (S.EndsWith(TEXT("0")) && !S.EndsWith(TEXT(".0")))
		{
			S.LeftChopInline(1);
		}
		return S;
	}

	FString JsonString(const FString& S)
	{
		FString Out = TEXT("\"");
		for (TCHAR C : S)
		{
			if (C == TEXT('"') || C == TEXT('\\'))
			{
				Out.AppendChar(TEXT('\\'));
				Out.AppendChar(C);
			}
			else if (C < 0x20 || C > 0x7e)
			{
				Out += FString::Printf(TEXT("\\u%04x"), int32(C));
			}
			else
			{
				Out.AppendChar(C);
			}
		}
		return Out + TEXT("\"");
	}
}

FString MwNifTexturePath(const FString& FileName)
{
	FString Path = FileName.ToLower().Replace(TEXT("\\"), TEXT("/"));
	TArray<FString> Parts;
	Path.ParseIntoArray(Parts, TEXT("/"), true);
	if (Parts.Num() && Parts[0] == TEXT("data files"))
	{
		Parts.RemoveAt(0);
	}
	if (Parts.Num() && Parts[0] == TEXT("textures"))
	{
		Parts.RemoveAt(0);
	}
	return TEXT("textures/") + FString::Join(Parts, TEXT("/"));
}

FString MwSlotRecordJson(const FString& Texture, const FString& Alpha, TOptional<double> AlphaThreshold, bool bVertexColors, bool bTwoSided)
{
	return FString::Printf(TEXT("{\"alpha\": %s, \"alpha_threshold\": %s, \"texture\": %s, \"two_sided\": %s, \"vertex_colors\": %s}"),
		*JsonString(Alpha), AlphaThreshold.IsSet() ? *PythonFloat(*AlphaThreshold) : TEXT("null"), *JsonString(Texture),
		bTwoSided ? TEXT("true") : TEXT("false"),
		bVertexColors ? TEXT("true") : TEXT("false"));
}

FName MwSlotName(const FString& RecordJson)
{
	const FTCHARToUTF8 Utf8(*RecordJson);
	FSHA1 Sha;
	Sha.Update(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
	Sha.Final();
	uint8 Hash[20];
	Sha.GetHash(Hash);
	return FName(TEXT("mw_") + BytesToHex(Hash, 6).ToLower());
}

bool MwNifToMesh(const FMwNif& Nif, FMwGlbMesh& Out, TMap<FName, FMwSlotDesc>& Slots, FString& Error)
{
	const TArray<FMwNifBlock>& Blocks = Nif.Blocks;
	auto Valid = [&Blocks](int32 Index) { return Blocks.IsValidIndex(Index); };

	// Walk from the roots as Importer.resolve_nodes; the first root's own transform is discarded.
	TArray<FShapeRef> Shapes;
	bool bAllCameraOnlyCollision = true;
	struct FVisit { int32 Block; FMwXform Parent; TMap<FString, int32> Properties; bool bHidden; bool bRoot; bool bMarkers; bool bCameraOnlyCollision; };
	TArray<FVisit> Stack;
	for (int32 Index = Nif.Roots.Num() - 1; Index >= 0; --Index)
	{
		if (Valid(Nif.Roots[Index]))
		{
			Stack.Add({Nif.Roots[Index], FMwXform(), {}, false, Index == 0, false, false});
		}
	}
	TSet<int32> Seen;
	while (Stack.Num())
	{
		FVisit Visit = Stack.Pop();
		const FMwNifBlock& B = Blocks[Visit.Block];
		const bool bShape = B.Type == TEXT("NiTriShape");
		if (!bShape && !IsNode(B.Type))
		{
			continue;
		}
		FMwXform Local = FMwXform::Of(B);
		if (Visit.bRoot && IsNode(B.Type))
		{
			Local = FMwXform();
		}
		FVisit Child{-1, Visit.Parent * Local, Visit.Properties, Visit.bHidden || (B.Flags & HiddenFlag) != 0, false,
			Visit.bMarkers, Visit.bCameraOnlyCollision};
		// OpenMW 0.48 nifloader.cpp: a NiStringExtraData "MRK" marks the node and everything below it, and a shape
		// of that subtree whose name starts with "tri editormarker" is not drawn. An "NCC" extra data (the "NC"
		// prefix case insensitively, the third letter an upper case 'C', as in furn_de_tapestry_12.nif) marks the
		// node and everything below it camera-only collision. Both are detected in the same bounded walk.
		if (!Child.bMarkers || !Child.bCameraOnlyCollision)
		{
			for (int32 Extra = B.ExtraData, Links = 0; Valid(Extra) && Links < 64; Extra = Blocks[Extra].ExtraData, ++Links)
			{
				if (Blocks[Extra].Type != TEXT("NiStringExtraData"))
				{
					continue;
				}
				const FString& ExtraName = Blocks[Extra].Name;
				if (!Child.bMarkers && ExtraName == TEXT("MRK"))
				{
					Child.bMarkers = true;
				}
				if (!Child.bCameraOnlyCollision && ExtraName.Len() >= 3 &&
					(ExtraName[0] == TEXT('N') || ExtraName[0] == TEXT('n')) &&
					(ExtraName[1] == TEXT('C') || ExtraName[1] == TEXT('c')) && ExtraName[2] == TEXT('C'))
				{
					Child.bCameraOnlyCollision = true;
				}
			}
		}
		for (int32 Property : B.Properties)
		{
			if (Valid(Property))
			{
				Child.Properties.Add(Blocks[Property].Type, Property);
			}
		}
		if (bShape)
		{
			if (!Child.bHidden && !B.Name.ToLower().StartsWith(TEXT("tri shadow"))
				&& !(Child.bMarkers && B.Name.ToLower().StartsWith(TEXT("tri editormarker"))))
			{
				Shapes.Add({Visit.Block, Child.Parent, Child.Properties});
				bAllCameraOnlyCollision &= Child.bCameraOnlyCollision;
			}
			continue;
		}
		// NiLODNode: osg::LOD shows one child by distance; the mesh keeps the near level, the range with the
		// smallest minRange (the far levels are the distant view, step B).
		int32 NearChild = -1;
		if (B.Type == TEXT("NiLODNode") && B.LodRanges.Num() > 1)
		{
			int32 Best = 0;
			for (int32 L = 1; L < B.LodRanges.Num(); ++L)
			{
				if (B.LodRanges[L].X < B.LodRanges[Best].X)
				{
					Best = L;
				}
			}
			if (Best < B.Children.Num())
			{
				NearChild = B.Children[Best];
			}
		}
		for (int32 I = B.Children.Num() - 1; I >= 0; --I)
		{
			const int32 C = B.Children[I];
			if (NearChild >= 0 && C != NearChild)
			{
				continue;
			}
			if (Valid(C) && !Seen.Contains(C))
			{
				Seen.Add(C);
				Child.Block = C;
				Stack.Add(Child);
			}
		}
	}
	if (Shapes.IsEmpty())
	{
		Error = TEXT("no visible mesh objects");
		return false;
	}
	// Only when every visible shape carries the marker is the whole mesh camera-only; a mixed mesh stays solid.
	Out.bCameraOnlyCollision = bAllCameraOnlyCollision;

	// The joined mesh exports the colour layer of the active object, the first visible mesh by name
	// (bpy.data.objects is sorted by name): without colours there, the GLB has none (white).
	const FShapeRef* First = nullptr;
	for (const FShapeRef& Ref : Shapes)
	{
		if (!First || Blocks[Ref.Shape].Name.Compare(Blocks[First->Shape].Name, ESearchCase::IgnoreCase) < 0)
		{
			First = &Ref;
		}
	}
	const FMwNifBlock& FirstShape = Blocks[First->Shape];
	const bool bColorsExported = Valid(FirstShape.Data) && Blocks[FirstShape.Data].Colors.Num() > 0 &&
		Blocks[FirstShape.Data].Colors.Num() == Blocks[FirstShape.Data].Vertices.Num();
	bool bAnyUvs = false;
	// One shape into a mesh; true when the shape ends up with Blender's own normals (see Mesh.validate below).
	auto BuildShape = [&](const FShapeRef& Ref, bool bForceOwn, FMwGlbMesh& MeshOut, TMap<FName, FMwSlotDesc>& SlotsOut,
		TMap<FName, int32>& SectionsOut) -> bool
	{
		const FMwNifBlock& Shape = Blocks[Ref.Shape];
		if (!Valid(Shape.Data) || Blocks[Shape.Data].Type != TEXT("NiTriShapeData"))
		{
			return false;
		}
		const FMwNifBlock& Data = Blocks[Shape.Data];
		const int32 NumVertices = Data.Vertices.Num();
		if (NumVertices == 0 || Data.Triangles.Num() == 0)
		{
			return false;
		}
		bAnyUvs |= Data.Uvs.Num() == NumVertices;

		// Positions and normals in the space of the root: the skin pose (bones at frame 0) or the shape's transform.
		TArray<FVector3d> Positions;
		TArray<FVector3d> Normals;
		Positions.SetNumZeroed(NumVertices);
		Normals.SetNumZeroed(Data.Normals.Num() == NumVertices ? NumVertices : 0);
		const FMwNifBlock* Skin = Valid(Shape.Skin) ? &Blocks[Shape.Skin] : nullptr;
		const FMwNifBlock* SkinData = Skin && Valid(Skin->Data) ? &Blocks[Skin->Data] : nullptr;
		if (SkinData && SkinData->BoneData.Num() == Skin->Bones.Num() && Skin->Bones.Num() > 0)
		{
			// World of each bone: its chain of node transforms up to the root (the root's transform discarded).
			TMap<int32, int32> ParentOf;
			for (int32 I = 0; I < Blocks.Num(); ++I)
			{
				for (int32 C : Blocks[I].Children)
				{
					ParentOf.FindOrAdd(C, I);
				}
			}
			const int32 FirstRoot = Nif.Roots.Num() ? Nif.Roots[0] : -1;
			auto WorldOf = [&](int32 Node)
			{
				FMwXform World;
				for (int32 N = Node; Valid(N); N = ParentOf.Contains(N) ? ParentOf[N] : -1)
				{
					World = (N == FirstRoot ? FMwXform() : FMwXform::Of(Blocks[N])) * World;
				}
				return World;
			};
			const FMwXform SkinXform = FMwXform::Of(SkinData->Rotation, SkinData->Translation, SkinData->Scale);
			for (int32 I = 0; I < Skin->Bones.Num(); ++I)
			{
				const FMwNifBoneData& Bone = SkinData->BoneData[I];
				const FMwXform M = WorldOf(Skin->Bones[I]) * FMwXform::Of(Bone.Rotation, Bone.Translation, Bone.Scale) * SkinXform;
				for (const TPair<uint16, float>& W : Bone.Weights)
				{
					if (W.Key < NumVertices)
					{
						Positions[W.Key] += M.Point(Data.Vertices[W.Key]) * W.Value;
						if (Normals.Num())
						{
							Normals[W.Key] += M.Dir(Data.Normals[W.Key]) * W.Value;
						}
					}
				}
			}
		}
		else
		{
			for (int32 V = 0; V < NumVertices; ++V)
			{
				Positions[V] = Ref.World.Point(Data.Vertices[V]);
				if (Normals.Num())
				{
					Normals[V] = Ref.World.Dir(Data.Normals[V].GetSafeNormal());
				}
			}
		}

		// Remove doubles with the world scale of the shape (rows of its 3x3, negative for a mirroring transform).
		FVector3d WorldScale;
		for (int32 Axis = 0; Axis < 3; ++Axis)
		{
			WorldScale[Axis] = FVector3d(Ref.World.M.M[0][Axis], Ref.World.M.M[1][Axis], Ref.World.M.M[2][Axis]).Size();
		}
		if (Ref.World.M.Determinant() < 0)
		{
			WorldScale = -WorldScale;
		}
		TArray<TArray<float>> Weights;
		if (SkinData && SkinData->BoneData.Num() == Skin->Bones.Num())
		{
			for (const FMwNifBoneData& Bone : SkinData->BoneData)
			{
				TArray<float>& Column = Weights.AddZeroed_GetRef();
				Column.SetNumZeroed(NumVertices);
				for (const TPair<uint16, float>& W : Bone.Weights)
				{
					if (W.Key < NumVertices)
					{
						Column[W.Key] = W.Value;
					}
				}
			}
		}
		const TArray<int32> Merged = MergedVertices(Data.Vertices, WorldScale, Weights);

		// The material description (material_record of blender_nif_to_glb.py).
		FString Texture;
		FString Alpha = TEXT("opaque");
		TOptional<double> Threshold;
		bool bVertexColors = false;
		bool bTwoSided = false;
		if (Ref.Properties.Num())
		{
			bVertexColors = Data.Colors.Num() == NumVertices;
			if (const int32* Stencil = Ref.Properties.Find(TEXT("NiStencilProperty")))
			{
				// nifloader.cpp:1875 drawMode 3 turns GL_CULL_FACE off: both faces of the shape are drawn.
				bTwoSided = Blocks[*Stencil].DrawMode == 3;
			}
			if (const int32* Tex = Ref.Properties.Find(TEXT("NiTexturingProperty")))
			{
				const int32 Source = Blocks[*Tex].BaseTexture;
				if (Valid(Source) && !Blocks[Source].FileName.IsEmpty())
				{
					Texture = MwNifTexturePath(Blocks[Source].FileName);
				}
			}
			if (const int32* AlphaProp = Ref.Properties.Find(TEXT("NiAlphaProperty")))
			{
				const FMwNifBlock& A = Blocks[*AlphaProp];
				if (A.Flags & AlphaBlendFlag)
				{
					Alpha = TEXT("blend");
				}
				else if (A.Flags & AlphaTestFlag)
				{
					Alpha = TEXT("test");
					Threshold = A.TestRef / 255.0;
				}
			}
		}
		const FName Slot = MwSlotName(MwSlotRecordJson(Texture, Alpha, Threshold, bVertexColors, bTwoSided));
		if (!SlotsOut.Contains(Slot))
		{
			SlotsOut.Add(Slot, FMwSlotDesc{Alpha, Texture, bVertexColors, bTwoSided});
		}
		int32* SectionIndex = SectionsOut.Find(Slot);
		if (!SectionIndex)
		{
			SectionIndex = &SectionsOut.Add(Slot, MeshOut.Sections.Num());
			MeshOut.Sections.AddDefaulted_GetRef().Slot = Slot;
		}
		FMwGlbSection& Section = MeshOut.Sections[*SectionIndex];
		// Faces as Blender gets them (calc_geometry_data): corners on merged vertices; a face with the same vertices
		// as an earlier one gets its own copies of them.
		struct FFace { int32 V[3]; int32 Src[3]; };
		TArray<FFace> Faces;
		TSet<FIntVector> SeenFaces;
		int32 NextVertex = NumVertices;
		for (int32 T = 0; T + 2 < Data.Triangles.Num(); T += 3)
		{
			FFace F;
			bool bInRange = true;
			for (int32 K = 0; K < 3; ++K)
			{
				F.Src[K] = Data.Triangles[T + K];
				bInRange &= F.Src[K] < NumVertices;
				F.V[K] = bInRange ? Merged[F.Src[K]] : 0;
			}
			if (!bInRange)
			{
				continue;
			}
			int32 Sorted[3] = {F.V[0], F.V[1], F.V[2]};
			Algo::Sort(Sorted);
			bool bAlreadyInSet = false;
			SeenFaces.Add(FIntVector(Sorted[0], Sorted[1], Sorted[2]), &bAlreadyInSet);
			if (bAlreadyInSet)
			{
				for (int32 K = 0; K < 3; ++K)
				{
					F.V[K] = NextVertex++;
				}
			}
			Faces.Add(F);
		}
		// Mesh.validate: a face with a repeated vertex is removed, and then the NIF normals are not used (Blender's
		// own normals instead); the same without NIF normals.
		const int32 Before = Faces.Num();
		Faces.RemoveAll([](const FFace& F) { return F.V[0] == F.V[1] || F.V[1] == F.V[2] || F.V[0] == F.V[2]; });
		const bool bOwnNormals = bForceOwn || Faces.Num() != Before || Normals.IsEmpty();
		auto PositionOf = [&](const FFace& F, int32 K) { return Positions[Merged[F.Src[K]]]; };
		TArray<FVector3d> VertexNormals;
		TArray<FVector3d> FaceNormals;
		if (bOwnNormals)
		{
			// Vertex normals weighted by the corner angles of the faces; a flat face (equal NIF normals at its corners,
			// or none) uses its face normal.
			VertexNormals.SetNumZeroed(NextVertex);
			for (const FFace& F : Faces)
			{
				const FVector3d P[3] = {PositionOf(F, 0), PositionOf(F, 1), PositionOf(F, 2)};
				const FVector3d N = ((P[1] - P[0]) ^ (P[2] - P[0])).GetSafeNormal();
				FaceNormals.Add(N);
				for (int32 K = 0; K < 3; ++K)
				{
					const FVector3d E1 = (P[(K + 1) % 3] - P[K]).GetSafeNormal();
					const FVector3d E2 = (P[(K + 2) % 3] - P[K]).GetSafeNormal();
					VertexNormals[F.V[K]] += N * FMath::Acos(FMath::Clamp(E1 | E2, -1.0, 1.0));
				}
			}
		}
		for (int32 FaceIndex = 0; FaceIndex < Faces.Num(); ++FaceIndex)
		{
			const FFace& F = Faces[FaceIndex];
			bool bSmooth = true;
			if (bOwnNormals && Normals.Num())
			{
				const FVector3f& N0 = Data.Normals[F.Src[0]];
				const FVector3f& N1 = Data.Normals[F.Src[1]];
				const FVector3f& N2 = Data.Normals[F.Src[2]];
				bSmooth = !(N0.Equals(N1, 1e-4f) && N1.Equals(N2, 1e-4f));
			}
			for (int32 K = 0; K < 3; ++K)
			{
				const int32 V = F.Src[K];
				FVector3d N;
				if (!bOwnNormals)
				{
					N = Normals[V];
				}
				else
				{
					N = bSmooth ? VertexNormals[F.V[K]] : FaceNormals[FaceIndex];
				}
				Section.Indices.Add(Section.Positions.Num());
				Section.Positions.Add(ToUe(PositionOf(F, K)));
				Section.Normals.Add(DirToUe(N));
				// A shape without UVs joined with shapes that have them gets (0, 0), exported as (0, 1).
				Section.UVs.Add(Data.Uvs.Num() == NumVertices ? Data.Uvs[V] : FVector2f(0.f, 1.f));
				Section.Colors.Add(bColorsExported && Data.Colors.Num() == NumVertices ? GlbColor(Data.Colors[V]) : FVector4f(1, 1, 1, 1));
			}
		}
			return bOwnNormals;
	};
	// Custom normals need auto smooth, which the joined mesh takes from the active object (the first by name): when
	// that shape has Blender's own normals, every shape has them.
	FMwGlbMesh FirstMesh;
	TMap<FName, FMwSlotDesc> FirstSlots;
	TMap<FName, int32> FirstSections;
	const bool bAllOwn = BuildShape(*First, false, FirstMesh, FirstSlots, FirstSections);
	TMap<FName, int32> SectionOf;
	for (const FShapeRef& Ref : Shapes)
	{
		BuildShape(Ref, bAllOwn, Out, Slots, SectionOf);
	}
	if (Out.Sections.IsEmpty())
	{
		Error = TEXT("no visible mesh objects");
		return false;
	}
	if (!bAnyUvs)
	{
		// No UV layer at all: the GLB has no texture coordinates (read as zeros).
		for (FMwGlbSection& Section : Out.Sections)
		{
			for (FVector2f& Uv : Section.UVs)
			{
				Uv = FVector2f::ZeroVector;
			}
		}
	}
	return true;
}
