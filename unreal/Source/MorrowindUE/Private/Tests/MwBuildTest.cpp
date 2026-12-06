#include "Build/MwMaterialLibrary.h"
#include "Build/MwMeshBuilder.h"
#include "Build/MwTextureBuilder.h"
#include "Data/MwGlb.h"
#include "Data/MwImage.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PhysicsEngine/BodySetup.h"
#include "Tests/MwTestUtil.h"
#include "Tests/MwTestWorld.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwBuildTest, "MorrowindUE.Build.MeshTextureMaterial", MW_TEST_FLAGS)

bool FMwBuildTest::RunTest(const FString&)
{
	FMwTestWorld TestWorld;
	FString Error;

	TArray<uint8> Bytes;
	FFileHelper::LoadFileToArray(Bytes, *FPaths::Combine(MwTest::FixtureDir(), TEXT("glb_ushort.glb")));
	FMwGlbMesh Glb;
	MwParseGlb(Bytes, Glb, Error);
	UStaticMesh* Mesh = FMwMeshBuilder::Build(TestWorld.World, Glb, EMwMeshCollision::Now, Error);
	if (!TestNotNull(TEXT("mesh: ") + Error, Mesh))
	{
		return false;
	}
	TestEqual(TEXT("slots"), Mesh->GetStaticMaterials().Num(), 2);
	TestEqual(TEXT("slot name"), Mesh->GetStaticMaterials()[1].MaterialSlotName, FName(TEXT("mw_bbbbbbbbbbbb")));
	TestTrue(TEXT("collision trimesh"), Mesh->GetBodySetup() && Mesh->GetBodySetup()->TriMeshGeometries.Num() > 0);
	// Runtime step 33, M0: the fast build keeps the tangents the builder gives; zero tangents would cancel every normal map.
	if (const FStaticMeshRenderData* Render = Mesh->GetRenderData(); Render && Render->LODResources.Num() > 0)
	{
		const FStaticMeshVertexBuffer& Vertices = Render->LODResources[0].VertexBuffers.StaticMeshVertexBuffer;
		int32 Zero = 0;
		for (uint32 V = 0; V < Vertices.GetNumVertices(); ++V)
		{
			Zero += Vertices.VertexTangentX(V).Size() < 0.5f || Vertices.VertexTangentY(V).Size() < 0.5f ? 1 : 0;
		}
		TestTrue(TEXT("the mesh has vertices"), Vertices.GetNumVertices() > 0);
		TestEqual(TEXT("vertices without a tangent basis"), Zero, 0);
	}
	else
	{
		AddError(TEXT("the mesh has no render data"));
	}
	UStaticMesh* NoCollision = FMwMeshBuilder::Build(TestWorld.World, Glb, EMwMeshCollision::None, Error);
	TestTrue(TEXT("no collision when not asked"), NoCollision && (!NoCollision->GetBodySetup() || NoCollision->GetBodySetup()->TriMeshGeometries.Num() == 0));

	FFileHelper::LoadFileToArray(Bytes, *FPaths::Combine(MwTest::FixtureDir(), TEXT("image.png")));
	FMwImage Image;
	MwDecodePng(Bytes, Image, Error);
	UTexture2D* Texture = FMwTextureBuilder::Build(Image, TEXT("tx_fixture"));
	if (!TestNotNull(TEXT("texture"), Texture))
	{
		return false;
	}
	TestEqual(TEXT("mips"), Texture->GetNumMips(), Image.Mips.Num());
	TestTrue(TEXT("srgb"), Texture->SRGB);

	FMwMaterialLibrary Library;
	TestTrue(TEXT("parents load: ") + Error, Library.Initialize(Error));
	TestNotNull(TEXT("neutral"), Library.Neutral());
	UMaterialInstanceDynamic* A = Library.FindOrCreate(TEXT("MI_tx_fixture_mask_vc"), EMwAlpha::Mask, true, Texture);
	UMaterialInstanceDynamic* B = Library.FindOrCreate(TEXT("MI_tx_fixture_mask_vc"), EMwAlpha::Mask, true, Texture);
	TestTrue(TEXT("one instance per key"), A != nullptr && A == B);
	TestEqual(TEXT("instances"), Library.NumInstances(), 1);
	UTexture* Param = nullptr;
	TestTrue(TEXT("texture parameter"), A->GetTextureParameterValue(FName(TEXT("BaseTexture")), Param) && Param == Texture);
	float UseVc = 0.f;
	TestTrue(TEXT("vertex colour parameter"), A->GetScalarParameterValue(FName(TEXT("UseVertexColor")), UseVc) && UseVc == 1.f);
	TestEqual(TEXT("mask parent"), A->Parent->GetName(), FString(TEXT("M_MW_Masked")));

	// A cooked game cannot add usage flags: instanced meshes need them on every parent, and a skeletal mesh component
	// draws a material whose parent lacks the skeletal usage with the engine's default one (World/MwActorProbe.cpp,
	// tools/ue/material_usage.py turns it on).
	const EMwAlpha Modes[] = {EMwAlpha::Opaque, EMwAlpha::Mask, EMwAlpha::Blend};
	for (EMwAlpha Mode : Modes)
	{
		UMaterialInstanceDynamic* Instance = Library.FindOrCreate(FString::Printf(TEXT("MI_usage_%d"), int32(Mode)), Mode, false, Texture);
		UMaterial* Parent = Instance && Instance->Parent ? Instance->Parent->GetMaterial() : nullptr;
		if (TestNotNull(TEXT("parent material"), Parent))
		{
			TestTrue(Parent->GetName() + TEXT(" usable with instanced static meshes"), Parent->bUsedWithInstancedStaticMeshes != 0);
			TestTrue(Parent->GetName() + TEXT(" usable with skeletal meshes"), Parent->GetUsageByFlag(EMaterialUsage::MATUSAGE_SkeletalMesh));
		}
	}
	UMaterial* Neutral = Library.Neutral() ? Library.Neutral()->GetMaterial() : nullptr;
	if (TestNotNull(TEXT("neutral material"), Neutral))
	{
		TestTrue(TEXT("M_Neutral usable with instanced static meshes"), Neutral->bUsedWithInstancedStaticMeshes != 0);
		TestTrue(TEXT("M_Neutral usable with skeletal meshes"), Neutral->GetUsageByFlag(EMaterialUsage::MATUSAGE_SkeletalMesh));
	}
	return true;
}
