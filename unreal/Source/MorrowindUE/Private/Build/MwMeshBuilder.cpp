#include "Build/MwMeshBuilder.h"
#include "Data/MwGlb.h"
#include "MwLog.h"
#include "Engine/StaticMesh.h"
#include "MeshDescription.h"
#include "Data/MwTangents.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshAttributes.h"

UStaticMesh* FMwMeshBuilder::Build(UObject* WorldOuter, const FMwGlbMesh& Mesh, EMwMeshCollision Collision, FString& Error)
{
	if (Mesh.NumTriangles() == 0)
	{
		Error = TEXT("mesh has no triangles");
		return nullptr;
	}
	FMeshDescription Desc;
	FStaticMeshAttributes Attrs(Desc);
	Attrs.Register();
	TVertexAttributesRef<FVector3f> Positions = Attrs.GetVertexPositions();
	TVertexInstanceAttributesRef<FVector3f> Normals = Attrs.GetVertexInstanceNormals();
	TVertexInstanceAttributesRef<FVector2f> UVs = Attrs.GetVertexInstanceUVs();
	TVertexInstanceAttributesRef<FVector4f> Colors = Attrs.GetVertexInstanceColors();
	// The fast build copies the tangents as they are: without them a normal map does nothing (runtime step 33, M0).
	TVertexInstanceAttributesRef<FVector3f> Tangents = Attrs.GetVertexInstanceTangents();
	TVertexInstanceAttributesRef<float> BinormalSigns = Attrs.GetVertexInstanceBinormalSigns();
	TPolygonGroupAttributesRef<FName> SlotNames = Attrs.GetPolygonGroupMaterialSlotNames();

	UStaticMesh* Static = NewObject<UStaticMesh>(WorldOuter, NAME_None);
	for (const FMwGlbSection& Section : Mesh.Sections)
	{
		const FPolygonGroupID Group = Desc.CreatePolygonGroup();
		SlotNames[Group] = Section.Slot;
		FStaticMaterial Material(nullptr, Section.Slot);
		// Texture streaming asks for it; without it an ensure fires on the first frame.
		Material.UVChannelData.bInitialized = true;
		Static->GetStaticMaterials().Add(Material);

		TArray<FVector3f> SectionTangents;
		TArray<float> SectionSigns;
		MwComputeTangents(Section.Positions, Section.Normals, Section.UVs, Section.Indices, SectionTangents, SectionSigns);

		TArray<FVertexID> Verts;
		Verts.SetNum(Section.Positions.Num());
		for (int32 V = 0; V < Section.Positions.Num(); ++V)
		{
			Verts[V] = Desc.CreateVertex();
			Positions[Verts[V]] = Section.Positions[V];
		}
		for (int32 F = 0; F + 2 < Section.Indices.Num(); F += 3)
		{
			TArray<FVertexInstanceID, TInlineAllocator<3>> Corners;
			for (int32 K = 0; K < 3; ++K)
			{
				const uint32 I = Section.Indices[F + K];
				const FVertexInstanceID VI = Desc.CreateVertexInstance(Verts[I]);
				if (Section.Normals.IsValidIndex(I))
				{
					Normals[VI] = Section.Normals[I];
				}
				UVs.Set(VI, 0, Section.UVs[I]);
				Tangents[VI] = SectionTangents[I];
				BinormalSigns[VI] = SectionSigns[I];
				Colors[VI] = Section.Colors[I];
				Corners.Add(VI);
			}
			Desc.CreateTriangle(Group, Corners);
		}
	}
	const bool bCollision = Collision != EMwMeshCollision::None;
	Static->bAllowCPUAccess = bCollision;
	UStaticMesh::FBuildMeshDescriptionsParams Params;
	Params.bBuildSimpleCollision = false;
	Params.bAllowCpuAccess = bCollision;
	Params.bFastBuild = true;
	Static->BuildFromMeshDescriptions({&Desc}, Params);

	if (!bCollision)
	{
		return Static;
	}
	if (!Static->GetBodySetup())
	{
		Static->CreateBodySetup();
	}
	UBodySetup* Body = Static->GetBodySetup();
	Body->CollisionTraceFlag = CTF_UseComplexAsSimple;
	Body->bNeverNeedsCookedCollisionData = false;
	Body->InvalidatePhysicsData();
	if (Collision == EMwMeshCollision::Deferred)
	{
		return Static;
	}
	Body->CreatePhysicsMeshes();
	if (Body->TriMeshGeometries.Num() == 0)
	{
		UE_LOG(LogMw, Warning, TEXT("mesh %s has no collision"), *Static->GetName());
	}
	return Static;
}
