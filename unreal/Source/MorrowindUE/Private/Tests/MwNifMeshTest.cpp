#include "Data/MwNifMesh.h"
#include "Data/MwNif.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

namespace
{
	// A file with a NiLODNode over two shapes and a NiStencilProperty: the rules of the mesh builder.
	struct FW
	{
		TArray<uint8> Bytes;
		template <typename T> void Put(T V) { Bytes.Append(reinterpret_cast<const uint8*>(&V), sizeof(T)); }
		void Str(const char* S) { Put<uint32>(FCStringAnsi::Strlen(S)); Bytes.Append(reinterpret_cast<const uint8*>(S), FCStringAnsi::Strlen(S)); }
		void AVObject(const char* Name, uint16 Flags, TArray<int32> Properties)
		{
			Str(Name); Put<int32>(-1); Put<int32>(-1);
			Put<uint16>(Flags);
			Put(0.f); Put(0.f); Put(0.f);
			const float Rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
			for (float R : Rot) { Put(R); }
			Put(1.f); Put(0.f); Put(0.f); Put(0.f);
			Put<uint32>(Properties.Num()); for (int32 P : Properties) { Put(P); }
			Put<uint32>(1); Put<int32>(0); Put(0.f); Put(0.f); Put(0.f); Put(1.f); // sphere bound
		}
		void ShapeData(int32 NumVertices)
		{
			Put<uint16>(NumVertices);
			Put<uint32>(1); for (int32 I = 0; I < NumVertices * 3; ++I) { Put(float(I)); }
			Put<uint32>(1); for (int32 I = 0; I < NumVertices * 3; ++I) { Put(0.f); }
			Put(0.f); Put(0.f); Put(0.f); Put(1.f);
			Put<uint32>(0); // no colours
			Put<uint16>(0); Put<uint32>(0); // no uv sets, no uv data
			Put<uint16>(1); Put<uint32>(3); Put<uint16>(0); Put<uint16>(1); Put<uint16>(2);
			Put<uint16>(0);
		}
	};

	TArray<uint8> MakeLodNif(int32 StencilDrawMode)
	{
		FW W;
		const char Header[] = "NetImmerse File Format, Version 4.0.0.2\n";
		W.Bytes.Append(reinterpret_cast<const uint8*>(Header), sizeof(Header) - 1);
		W.Put<uint32>(0x4000002);
		W.Put<uint32>(7);
		// 0: root node with the LOD node 1
		W.Str("NiNode"); W.AVObject("Root", 0, {});
		W.Put<uint32>(1); W.Put<int32>(1); W.Put<uint32>(0);
		// 1: NiLODNode: level 0 (child 2) is the far one, level 1 (child 3) the near one
		W.Str("NiLODNode"); W.AVObject("Lod", 0, {});
		W.Put<uint32>(2); W.Put<int32>(2); W.Put<int32>(3); W.Put<uint32>(0);
		W.Put<uint32>(0); W.Put(0.f); W.Put(0.f); W.Put(0.f); W.Put<uint32>(2);
		W.Put(50.f); W.Put(100.f); W.Put(5.f); W.Put(50.f);
		// 2: the far shape, 4 vertices, no stencil
		W.Str("NiTriShape"); W.AVObject("Far", 0, {});
		W.Put<int32>(4); W.Put<int32>(-1);
		// 3: the near shape, 3 vertices, the stencil 5 on it
		W.Str("NiTriShape"); W.AVObject("Near", 0, {5});
		W.Put<int32>(6); W.Put<int32>(-1);
		// 4: data of the far shape
		W.Str("NiTriShapeData"); W.ShapeData(4);
		// 5: NiStencilProperty with the draw mode under test
		W.Str("NiStencilProperty"); W.Str("Stencil"); W.Put<int32>(-1); W.Put<int32>(-1); W.Put<uint16>(0);
		W.Put<uint8>(1); W.Put<int32>(5); W.Put<uint32>(0); W.Put<uint32>(255);
		W.Put<int32>(0); W.Put<int32>(0); W.Put<int32>(0); W.Put<int32>(StencilDrawMode);
		// 6: data of the near shape
		W.Str("NiTriShapeData"); W.ShapeData(3);
		// roots
		W.Put<uint32>(1); W.Put<int32>(0);
		return W.Bytes;
	}
}

// The mesh itself is checked against every GLB of the cache by mw.verify_meshes; this test covers the slot names,
// which must equal the hashes of blender_nif_to_glb.py (expected values computed by Python's json.dumps + sha1).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwNifMeshTest, "MorrowindUE.Data.NifMesh", MW_TEST_FLAGS)

bool FMwNifMeshTest::RunTest(const FString&)
{
	TestEqual(TEXT("untextured slot"), MwSlotName(MwSlotRecordJson(TEXT(""), TEXT("opaque"), {}, false, false)), FName(TEXT("mw_f31488339c1c")));
	TestEqual(TEXT("blend slot"), MwSlotName(MwSlotRecordJson(TEXT("textures/tx_sand_02.tga"), TEXT("blend"), {}, true, false)), FName(TEXT("mw_143a3ba47534")));
	TestEqual(TEXT("test slot"), MwSlotName(MwSlotRecordJson(TEXT("textures/a/b.dds"), TEXT("test"), 128.0 / 255.0, false, false)), FName(TEXT("mw_ac012c868a0e")));
	TestEqual(TEXT("texture path"), MwNifTexturePath(TEXT("Data Files\\Textures\\A\\Tx_B.TGA")), FString(TEXT("textures/a/tx_b.tga")));
	TestEqual(TEXT("texture path plain"), MwNifTexturePath(TEXT("Tx_C.dds")), FString(TEXT("textures/tx_c.dds")));

	// NiLODNode: the mesh keeps the child of the level with the smallest minRange; NiStencilProperty drawMode 3
	// makes the shape under it two-sided.
	FMwNif Nif;
	FString Error;
	if (!TestTrue(TEXT("lod file parses"), MwParseNif(MakeLodNif(3), Nif, Error)))
	{
		AddError(Error);
		return false;
	}
	FMwGlbMesh Mesh;
	TMap<FName, FMwSlotDesc> Slots;
	if (!TestTrue(TEXT("lod mesh builds"), MwNifToMesh(Nif, Mesh, Slots, Error)))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("one section"), Mesh.Sections.Num(), 1);
	TestEqual(TEXT("near level only"), Mesh.Sections[0].Positions.Num(), 3);
	TestEqual(TEXT("near level triangles"), Mesh.NumTriangles(), 1);
	bool bTwoSided = false;
	for (const TPair<FName, FMwSlotDesc>& Pair : Slots)
	{
		bTwoSided |= Pair.Value.bTwoSided;
	}
	TestTrue(TEXT("draw mode 3 is two sided"), bTwoSided);

	FMwNif Other;
	FMwGlbMesh OtherMesh;
	TMap<FName, FMwSlotDesc> OtherSlots;
	if (TestTrue(TEXT("draw mode 1 file parses"), MwParseNif(MakeLodNif(1), Other, Error)))
	{
		if (MwNifToMesh(Other, OtherMesh, OtherSlots, Error))
		{
			bool bOtherTwoSided = false;
			for (const TPair<FName, FMwSlotDesc>& Pair : OtherSlots)
			{
				bOtherTwoSided |= Pair.Value.bTwoSided;
			}
			TestFalse(TEXT("draw mode 1 is not two sided"), bOtherTwoSided);
		}
		else
		{
			AddError(Error);
		}
	}
	else
	{
		AddError(Error);
	}
	return true;
}
