#include "Build/MwSkeletalMeshBuilder.h"
#include "Data/MwTangents.h"
#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"
#include "Rendering/SkeletalMeshLODRenderData.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "ReferenceSkeleton.h"
#include "StaticMeshResources.h"

namespace
{
	// The bones a section names: the bones its vertices are weighted to.
	void SkelSectionBones(const FMwSkinnedSection& Section, TSet<int32>& Out)
	{
		for (const TArray<TPair<int32, float>>& Influences : Section.Influences)
		{
			for (const TPair<int32, float>& Influence : Influences)
			{
				Out.Add(Influence.Key);
			}
		}
	}

	// The vertices of one section after those of another, with its indices moved to them. A shape has as many
	// normals and uvs as vertices (MwNifSkinned fills them all); a short array is filled with what Build uses for a
	// missing value first, so the join does not move a default onto another vertex.
	void SkelAppendSection(FMwSkinnedSection& Into, FMwSkinnedSection&& From)
	{
		while (Into.Normals.Num() < Into.Positions.Num())
		{
			Into.Normals.Add(FVector3f::UpVector);
		}
		while (Into.UVs.Num() < Into.Positions.Num())
		{
			Into.UVs.Add(FVector2f::ZeroVector);
		}
		const uint32 Base = static_cast<uint32>(Into.Positions.Num());
		Into.Positions.Append(From.Positions);
		Into.Normals.Append(From.Normals);
		Into.UVs.Append(From.UVs);
		Into.Influences.Append(From.Influences);
		for (const uint32 Index : From.Indices)
		{
			Into.Indices.Add(Base + Index);
		}
	}
}

int32 FMwSkeletalMeshBuilder::MergeSectionsByMaterial(FMwSkinnedMesh& Mesh, int32 MaxSectionBones)
{
	const int32 Before = Mesh.Sections.Num();
	if (Before < 2)
	{
		return Before;
	}
	// The bone map of a section is the whole mesh and the skin weight buffer of the engine holds its index in 8 bits
	// up to 255 bones and in 16 bits above that: no section may name more bones than the map of that width holds.
	const int32 Limit = MaxSectionBones > 0 ? MaxSectionBones
		: (Mesh.Bones.Num() > 255 ? MaxSectionBones16 : MaxSectionBones8);

	TArray<FMwSkinnedSection> Joined;
	Joined.Reserve(Before);
	// The bones every joined section already names, so a join can stop before it goes past the map.
	TArray<TSet<int32>> Bones;
	Bones.Reserve(Before);
	for (FMwSkinnedSection& Source : Mesh.Sections)
	{
		TSet<int32> Mine;
		SkelSectionBones(Source, Mine);
		int32 Into = INDEX_NONE;
		for (int32 J = 0; J < Joined.Num(); ++J)
		{
			if (Joined[J].Slot != Source.Slot)
			{
				continue;
			}
			int32 Union = Bones[J].Num();
			for (const int32 Bone : Mine)
			{
				if (!Bones[J].Contains(Bone))
				{
					++Union;
				}
			}
			if (Union <= Limit)
			{
				Into = J;
				break;
			}
		}
		if (Into == INDEX_NONE)
		{
			Into = Joined.AddDefaulted();
			Joined[Into].Slot = Source.Slot;
			Bones.Add(TSet<int32>());
		}
		SkelAppendSection(Joined[Into], MoveTemp(Source));
		Bones[Into].Append(Mine);
	}
	Mesh.Sections = MoveTemp(Joined);
	return Before;
}

USkeletalMesh* FMwSkeletalMeshBuilder::Build(UObject* Outer, const FMwSkinnedMesh& In, FString& Error)
{
	if (In.Bones.Num() == 0 || In.Sections.Num() == 0)
	{
		Error = TEXT("no bones or no sections");
		return nullptr;
	}
	for (int32 I = 0; I < In.Bones.Num(); ++I)
	{
		if (In.Bones[I].Parent >= I)
		{
			Error = FString::Printf(TEXT("bone %d comes before its parent"), I);
			return nullptr;
		}
	}
	USkeletalMesh* Mesh = NewObject<USkeletalMesh>(Outer, NAME_None, RF_Transient);

	// The reference skeleton: the file's node pose.
	FReferenceSkeleton RefSkeleton;
	{
		FReferenceSkeletonModifier Modifier(RefSkeleton, nullptr);
		for (const FMwSkinnedBone& Bone : In.Bones)
		{
			Modifier.Add(FMeshBoneInfo(Bone.Name, Bone.Name.ToString(), Bone.Parent), Bone.LocalPose);
		}
	}
	Mesh->SetRefSkeleton(RefSkeleton);
	Mesh->CalculateInvRefMatrices();
	USkeleton* Skeleton = NewObject<USkeleton>(Mesh, NAME_None, RF_Transient);
	Skeleton->MergeAllBonesToBoneTree(Mesh, false);
	Mesh->SetSkeleton(Skeleton);

	// One LOD of render data, filled by hand.
	Mesh->AllocateResourceForRendering();
	FSkeletalMeshRenderData* RenderData = Mesh->GetResourceForRendering();
	FSkeletalMeshLODRenderData* Lod = new FSkeletalMeshLODRenderData();
	RenderData->LODRenderData.Add(Lod);

	TArray<FStaticMeshBuildVertex> Vertices;
	TArray<FSkinWeightInfo> Weights;
	TArray<uint32> Indices;
	FBox Bounds(ForceInit);
	TArray<FBoneIndexType> AllBones;
	for (int32 B = 0; B < In.Bones.Num(); ++B)
	{
		AllBones.Add(static_cast<FBoneIndexType>(B));
	}
	TArray<FSkeletalMaterial> Materials;
	for (int32 S = 0; S < In.Sections.Num(); ++S)
	{
		const FMwSkinnedSection& Source = In.Sections[S];
		const int32 Count = Source.Positions.Num();
		if (Count == 0 || Source.Indices.Num() % 3 != 0 || Source.Influences.Num() != Count)
		{
			Error = FString::Printf(TEXT("section %d: %d vertices, %d indices, %d influence lists"), S, Count, Source.Indices.Num(), Source.Influences.Num());
			return nullptr;
		}
		FSkelMeshRenderSection& Section = Lod->RenderSections.AddDefaulted_GetRef();
		Section.MaterialIndex = static_cast<uint16>(S);
		Section.BaseIndex = Indices.Num();
		Section.NumTriangles = Source.Indices.Num() / 3;
		Section.BaseVertexIndex = Vertices.Num();
		Section.NumVertices = Count;
		Section.MaxBoneInfluences = MaxInfluences;
		Section.BoneMap = AllBones;
		Section.bCastShadow = true;
		// In ray tracing, as the engine default says: the ray tracing geometry of a skinned component is built section
		// by section (SkeletalRenderGPUSkin.cpp:1342, Segment.bEnabled = ... && Section.bVisibleInRayTracing), so a
		// section kept out of it makes the actor invisible to Lumen however the flag of the component is set (runtime
		// step 16, decision 3: the actors are back in ray tracing).
		Section.bVisibleInRayTracing = true;
		Section.bRecomputeTangent = false;
		TMap<int32, TArray<int32>> NoOverlaps;
		Section.DuplicatedVerticesBuffer.Init(Count, NoOverlaps);
		// The tangent basis of the UVs (runtime step 33 M3c), as the static meshes have it since M0: the normal maps of the
		// remaster follow the texture on people and creatures too.
		TArray<FVector3f> Tangents;
		TArray<float> Signs;
		MwComputeTangents(Source.Positions, Source.Normals, Source.UVs, Source.Indices, Tangents, Signs);
		for (int32 V = 0; V < Count; ++V)
		{
			FStaticMeshBuildVertex& Vertex = Vertices.AddDefaulted_GetRef();
			Vertex.Position = Source.Positions[V];
			Vertex.TangentZ = Source.Normals.IsValidIndex(V) ? Source.Normals[V] : FVector3f::UpVector;
			Vertex.TangentX = Tangents[V];
			Vertex.TangentY = (FVector3f::CrossProduct(Vertex.TangentZ.GetSafeNormal(), Tangents[V]) * Signs[V]).GetSafeNormal();
			Vertex.UVs[0] = Source.UVs.IsValidIndex(V) ? Source.UVs[V] : FVector2f::ZeroVector;
			Vertex.Color = FColor::White;
			Bounds += FVector(Source.Positions[V]);

			// The strongest influences, weights scaled to 16 bits summing to 65535.
			TArray<TPair<int32, float>> Kept = Source.Influences[V];
			Kept.Sort([](const TPair<int32, float>& A, const TPair<int32, float>& B) { return A.Value > B.Value; });
			Kept.SetNum(FMath::Min(Kept.Num(), MaxInfluences));
			float Total = 0.f;
			for (const TPair<int32, float>& Influence : Kept)
			{
				Total += Influence.Value;
			}
			FSkinWeightInfo& Weight = Weights.AddZeroed_GetRef();
			int32 Given = 0;
			for (int32 K = 0; K < Kept.Num(); ++K)
			{
				Weight.InfluenceBones[K] = static_cast<FBoneIndexType>(FMath::Clamp(Kept[K].Key, 0, In.Bones.Num() - 1));
				const int32 Share = K + 1 == Kept.Num() ? 65535 - Given : FMath::RoundToInt32(65535.f * Kept[K].Value / FMath::Max(Total, 1e-6f));
				Weight.InfluenceWeights[K] = static_cast<uint16>(FMath::Clamp(Share, 0, 65535));
				Given += Weight.InfluenceWeights[K];
			}
			if (Kept.Num() == 0)
			{
				// A vertex no bone weights follows the root.
				Weight.InfluenceBones[0] = 0;
				Weight.InfluenceWeights[0] = 65535;
			}
		}
		for (const uint32 Index : Source.Indices)
		{
			if (Index >= static_cast<uint32>(Count))
			{
				Error = FString::Printf(TEXT("section %d: index %u past %d vertices"), S, Index, Count);
				return nullptr;
			}
			Indices.Add(Section.BaseVertexIndex + Index);
		}
		Materials.Add(FSkeletalMaterial(nullptr, Source.Slot));
	}

	Lod->StaticVertexBuffers.PositionVertexBuffer.Init(Vertices);
	Lod->StaticVertexBuffers.StaticMeshVertexBuffer.Init(Vertices, 1);
	Lod->SkinWeightVertexBuffer.SetMaxBoneInfluences(MaxInfluences);
	Lod->SkinWeightVertexBuffer.SetUse16BitBoneIndex(In.Bones.Num() > 255);
	Lod->SkinWeightVertexBuffer.SetUse16BitBoneWeight(true);
	Lod->SkinWeightVertexBuffer = Weights;
	Lod->MultiSizeIndexContainer.RebuildIndexBuffer(sizeof(uint32), Indices);
	Lod->ActiveBoneIndices = AllBones;
	Lod->RequiredBones = AllBones;

	Mesh->SetMaterials(Materials);
	Mesh->ResetLODInfo();
	FSkeletalMeshLODInfo& LodInfo = Mesh->AddLODInfo();
	LodInfo.LODHysteresis = 0.02f;
	LodInfo.ScreenSize = 1.f;
	Mesh->SetImportedBounds(FBoxSphereBounds(Bounds.ExpandBy(1.0)));
	Mesh->InitResources();
	return Mesh;
}
