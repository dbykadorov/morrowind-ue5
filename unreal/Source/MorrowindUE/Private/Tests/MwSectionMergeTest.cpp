#include "Build/MwSkeletalMeshBuilder.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/AutomationTest.h"
#include "Rendering/SkeletalMeshLODRenderData.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Tests/MwTestUtil.h"

// Runtime step 18: the shapes of a skinned mesh that draw with the same material are joined into one section, so an
// actor costs one draw per material instead of one per shape.

namespace
{
	// A shape of the fixture: Count vertices along x from First, one triangle per three of them, every vertex
	// weighted to one bone.
	FMwSkinnedSection MwMergeFixtureSection(const TCHAR* Slot, int32 First, int32 Count, int32 Bone)
	{
		FMwSkinnedSection Section;
		Section.Slot = FName(Slot);
		for (int32 V = 0; V < Count; ++V)
		{
			Section.Positions.Add(FVector3f(float(First + V), 0.f, 0.f));
			Section.Normals.Add(FVector3f(0.f, 0.f, 1.f));
			Section.UVs.Add(FVector2f(0.f, 1.f));
			Section.Influences.Add({{Bone, 1.f}});
		}
		for (int32 V = 0; V + 2 < Count; V += 3)
		{
			Section.Indices.Add(static_cast<uint32>(V));
			Section.Indices.Add(static_cast<uint32>(V + 1));
			Section.Indices.Add(static_cast<uint32>(V + 2));
		}
		return Section;
	}

	// Three shapes on three bones: two of the body material, one of the hair material between them.
	FMwSkinnedMesh MwMergeFixtureMesh()
	{
		FMwSkinnedMesh Mesh;
		Mesh.Bones.Add({FName(TEXT("root")), INDEX_NONE, FTransform::Identity});
		Mesh.Bones.Add({FName(TEXT("Bip01")), 0, FTransform(FVector(0.0, 0.0, 10.0))});
		Mesh.Bones.Add({FName(TEXT("Bip01 Head")), 1, FTransform::Identity});
		Mesh.Sections.Add(MwMergeFixtureSection(TEXT("mw_body"), 0, 3, 0));
		Mesh.Sections.Add(MwMergeFixtureSection(TEXT("mw_hair"), 10, 4, 1));
		Mesh.Sections.Add(MwMergeFixtureSection(TEXT("mw_body"), 20, 5, 2));
		return Mesh;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSectionMergeTest, "MorrowindUE.Build.SectionMerge", MW_TEST_FLAGS)

bool FMwSectionMergeTest::RunTest(const FString&)
{
	FMwSkinnedMesh Mesh = MwMergeFixtureMesh();
	const int32 Before = FMwSkeletalMeshBuilder::MergeSectionsByMaterial(Mesh);
	TestEqual(TEXT("sections before the join"), Before, 3);
	TestEqual(TEXT("the two shapes of one material make one section"), Mesh.Sections.Num(), 2);
	if (Mesh.Sections.Num() != 2)
	{
		return false;
	}
	TestEqual(TEXT("the joined section keeps the material of its shapes"), Mesh.Sections[0].Slot, FName(TEXT("mw_body")));
	TestEqual(TEXT("the joined section has the vertices of both shapes"), Mesh.Sections[0].Positions.Num(), 8);
	TestEqual(TEXT("and the influence list of every one of them"), Mesh.Sections[0].Influences.Num(), 8);
	TestEqual(TEXT("and the triangles of both"), Mesh.Sections[0].Indices.Num(), 6);
	TestEqual(TEXT("the shape of another material keeps its section"), Mesh.Sections[1].Slot, FName(TEXT("mw_hair")));
	TestEqual(TEXT("with its own vertices"), Mesh.Sections[1].Positions.Num(), 4);
	// The indices of the second shape point at its own vertices, which follow those of the first.
	TestEqual(TEXT("the first index of the first shape"), int32(Mesh.Sections[0].Indices[0]), 0);
	TestEqual(TEXT("the first index of the joined shape moved past them"), int32(Mesh.Sections[0].Indices[3]), 3);
	TestEqual(TEXT("and its last one too"), int32(Mesh.Sections[0].Indices[5]), 5);
	// The bones of the joined shapes are still the bones of the mesh.
	TestEqual(TEXT("the bone of a vertex of the first shape"), Mesh.Sections[0].Influences[0][0].Key, 0);
	TestEqual(TEXT("the bone of a vertex of the joined shape"), Mesh.Sections[0].Influences[7][0].Key, 2);

	FString Error;
	USkeletalMesh* Built = FMwSkeletalMeshBuilder::Build(GetTransientPackage(), Mesh, Error);
	if (!TestNotNull(TEXT("the built mesh: ") + Error, Built))
	{
		return false;
	}
	FSkeletalMeshRenderData* RenderData = Built->GetResourceForRendering();
	if (!TestNotNull(TEXT("render data"), RenderData) || RenderData->LODRenderData.Num() != 1)
	{
		return false;
	}
	const FSkeletalMeshLODRenderData& Lod = RenderData->LODRenderData[0];
	TestEqual(TEXT("two sections in the lod"), Lod.RenderSections.Num(), 2);
	TestEqual(TEXT("vertices in the lod"), int32(Lod.GetNumVertices()), 12);
	if (Lod.RenderSections.Num() != 2)
	{
		return false;
	}
	TestEqual(TEXT("vertices of the joined section"), int32(Lod.RenderSections[0].NumVertices), 8);
	TestEqual(TEXT("triangles of the joined section"), int32(Lod.RenderSections[0].NumTriangles), 2);
	TestEqual(TEXT("the joined section starts at the first vertex"), int32(Lod.RenderSections[0].BaseVertexIndex), 0);
	TestEqual(TEXT("vertices of the other section"), int32(Lod.RenderSections[1].NumVertices), 4);
	TestEqual(TEXT("the other section starts after the joined one"), int32(Lod.RenderSections[1].BaseVertexIndex), 8);
	TestEqual(TEXT("the other section follows it in the index buffer"), int32(Lod.RenderSections[1].BaseIndex), 6);
	TestEqual(TEXT("one material per section"), Built->GetMaterials().Num(), 2);
	TestEqual(TEXT("the material of the joined section"), Built->GetMaterials()[0].MaterialSlotName, FName(TEXT("mw_body")));
	TestEqual(TEXT("the material of the other section"), Built->GetMaterials()[1].MaterialSlotName, FName(TEXT("mw_hair")));
	// The bone map of the joined section still reaches the bones of both shapes.
	TestEqual(TEXT("the bone map of the joined section"), Lod.RenderSections[0].BoneMap.Num(), 3);
	TestEqual(TEXT("the last bone of the joined section"), int32(Lod.RenderSections[0].BoneMap[2]), 2);

	// A join that would name more bones than a section can hold starts a new section of the same material: with a
	// map of one bone nothing joins, with a map of two the third shape still joins the first.
	FMwSkinnedMesh OneBone = MwMergeFixtureMesh();
	TestEqual(TEXT("a map of one bone still reports three sections"), FMwSkeletalMeshBuilder::MergeSectionsByMaterial(OneBone, 1), 3);
	TestEqual(TEXT("and keeps them apart"), OneBone.Sections.Num(), 3);
	TestEqual(TEXT("the first of them has its own vertices"), OneBone.Sections[0].Positions.Num(), 3);
	FMwSkinnedMesh TwoBones = MwMergeFixtureMesh();
	FMwSkeletalMeshBuilder::MergeSectionsByMaterial(TwoBones, 2);
	TestEqual(TEXT("a map of two bones joins the two shapes of the body"), TwoBones.Sections.Num(), 2);
	TestEqual(TEXT("and their vertices follow one another"), TwoBones.Sections[0].Positions.Num(), 8);
	return true;
}

// Runtime step 33 M3c: a skinned mesh carries the tangent basis of its UVs, so the normal maps of the remaster reach the
// people and creatures. A square in the XY plane with U growing along +Y and V along +X: the tangent must follow +Y
// (the old basis from the normal alone gave -Y for every vertex).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSkeletalTangentsTest, "MorrowindUE.Build.SkeletalTangents", MW_TEST_FLAGS)

bool FMwSkeletalTangentsTest::RunTest(const FString&)
{
	FMwSkinnedMesh Mesh;
	Mesh.Bones.Add({FName(TEXT("root")), INDEX_NONE, FTransform::Identity});
	FMwSkinnedSection& Section = Mesh.Sections.AddDefaulted_GetRef();
	Section.Slot = FName(TEXT("mw_body"));
	const FVector3f Corners[4] = {{0.f, 0.f, 0.f}, {0.f, 10.f, 0.f}, {10.f, 10.f, 0.f}, {10.f, 0.f, 0.f}};
	const FVector2f Uvs[4] = {{0.f, 0.f}, {1.f, 0.f}, {1.f, 1.f}, {0.f, 1.f}};
	for (int32 V = 0; V < 4; ++V)
	{
		Section.Positions.Add(Corners[V]);
		Section.Normals.Add(FVector3f(0.f, 0.f, 1.f));
		Section.UVs.Add(Uvs[V]);
		Section.Influences.Add({{0, 1.f}});
	}
	for (const uint32 Index : {0u, 1u, 2u, 0u, 2u, 3u})
	{
		Section.Indices.Add(Index);
	}
	FString Error;
	USkeletalMesh* Built = FMwSkeletalMeshBuilder::Build(GetTransientPackage(), Mesh, Error);
	if (!TestNotNull(TEXT("the built mesh: ") + Error, Built))
	{
		return false;
	}
	const FSkeletalMeshRenderData* RenderData = Built->GetResourceForRendering();
	if (!TestNotNull(TEXT("render data"), RenderData) || RenderData->LODRenderData.Num() != 1)
	{
		return false;
	}
	const FStaticMeshVertexBuffer& Vertices = RenderData->LODRenderData[0].StaticVertexBuffers.StaticMeshVertexBuffer;
	TestEqual(TEXT("four vertices"), int32(Vertices.GetNumVertices()), 4);
	for (uint32 V = 0; V < Vertices.GetNumVertices(); ++V)
	{
		const FVector3f X = Vertices.VertexTangentX(V);
		const FVector3f Y = Vertices.VertexTangentY(V);
		TestTrue(FString::Printf(TEXT("vertex %u: the tangent follows U (+Y), got %s"), V, *X.ToString()), X.Y > 0.9f);
		TestTrue(FString::Printf(TEXT("vertex %u: the binormal lies along X, got %s"), V, *Y.ToString()), FMath::Abs(Y.X) > 0.9f);
	}
	return true;
}
