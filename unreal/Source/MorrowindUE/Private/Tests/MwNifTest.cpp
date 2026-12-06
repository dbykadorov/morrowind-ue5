#include "Data/MwNif.h"
#include "Data/MwNifSkinned.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

// The reader against every NIF of the game is mw.verify_nif (tools/tes3tool/nif_reference.py); this test covers a
// file built here: a node with one shape and its data, and the failures.
namespace
{
	struct FMwNifWriter
	{
		TArray<uint8> Bytes;
		template <typename T> void Put(T V) { Bytes.Append(reinterpret_cast<const uint8*>(&V), sizeof(T)); }
		void Str(const char* S) { Put<uint32>(FCStringAnsi::Strlen(S)); Bytes.Append(reinterpret_cast<const uint8*>(S), FCStringAnsi::Strlen(S)); }
		void AVObject(const char* Name, uint16 Flags, FVector3f T, float Scale, TArray<int32> Properties)
		{
			Str(Name); Put<int32>(-1); Put<int32>(-1);
			Put<uint16>(Flags);
			Put(T.X); Put(T.Y); Put(T.Z);
			const float Rot[9] = {0, -1, 0, 1, 0, 0, 0, 0, 1};
			for (float R : Rot) Put(R);
			Put(Scale);
			Put(0.f); Put(0.f); Put(0.f);
			Put<uint32>(Properties.Num()); for (int32 P : Properties) Put(P);
			Put<uint32>(1); Put<int32>(0); Put(1.f); Put(2.f); Put(3.f); Put(4.f); // sphere bound
		}
	};

	TArray<uint8> MakeNif()
	{
		FMwNifWriter W;
		const char Header[] = "NetImmerse File Format, Version 4.0.0.2\n";
		W.Bytes.Append(reinterpret_cast<const uint8*>(Header), sizeof(Header) - 1);
		W.Put<uint32>(0x4000002);
		W.Put<uint32>(6);
		// 0: root node with child 1
		W.Str("NiNode"); W.AVObject("Root", 0, FVector3f(1, 2, 3), 2.f, {});
		W.Put<uint32>(1); W.Put<int32>(1); W.Put<uint32>(0);
		// 1: shape with properties 3 and 5, data 2
		W.Str("NiTriShape"); W.AVObject("Shape", 1, FVector3f(0, 0, 0), 1.f, {3, 5});
		W.Put<int32>(2); W.Put<int32>(-1);
		// 2: data, 3 vertices, normals, colours, one uv set, one triangle
		W.Str("NiTriShapeData");
		W.Put<uint16>(3);
		W.Put<uint32>(1); for (int32 I = 0; I < 9; ++I) W.Put(float(I));
		W.Put<uint32>(1); for (int32 I = 0; I < 3; ++I) { W.Put(0.f); W.Put(0.f); W.Put(1.f); }
		W.Put(0.f); W.Put(0.f); W.Put(0.f); W.Put(5.f);
		W.Put<uint32>(1); for (int32 I = 0; I < 12; ++I) W.Put(0.5f);
		W.Put<uint16>(1); W.Put<uint32>(1); for (int32 I = 0; I < 6; ++I) W.Put(float(I) / 10.f);
		W.Put<uint16>(1); W.Put<uint32>(3); W.Put<uint16>(0); W.Put<uint16>(2); W.Put<uint16>(1);
		W.Put<uint16>(0);
		// 3: texturing with base map from 4
		W.Str("NiTexturingProperty"); W.Str(""); W.Put<int32>(-1); W.Put<int32>(-1); W.Put<uint16>(0);
		W.Put<int32>(2); W.Put<uint32>(1); W.Put<uint32>(1);
		W.Put<int32>(4); W.Put<int32>(3); W.Put<int32>(2); W.Put<uint32>(0); W.Put<int16>(0); W.Put<int16>(0); W.Put<uint8>(0); W.Put<uint8>(0);
		// 4: source texture
		W.Str("NiSourceTexture"); W.Str(""); W.Put<int32>(-1); W.Put<int32>(-1);
		W.Put<uint8>(1); W.Str("Tx_A.tga"); W.Put<int32>(0); W.Put<int32>(0); W.Put<int32>(0); W.Put<uint8>(1);
		// 5: wireframe: an NiProperty, so its name, its links and its flags and nothing else
		W.Str("NiWireframeProperty"); W.Str("Wireframe"); W.Put<int32>(-1); W.Put<int32>(-1); W.Put<uint16>(0x123);
		// roots
		W.Put<uint32>(1); W.Put<int32>(0);
		return W.Bytes;
	}

	// The block types of the creature files that the reader learned from es3: a billboard node and the controllers,
	// extra data and property that hang on it. Every one of them must consume exactly its bytes: the roots read
	// after the last block are the proof.
	TArray<uint8> MakeBillboardNif()
	{
		FMwNifWriter W;
		const char Header[] = "NetImmerse File Format, Version 4.0.0.2\n";
		W.Bytes.Append(reinterpret_cast<const uint8*>(Header), sizeof(Header) - 1);
		W.Put<uint32>(0x4000002);
		W.Put<uint32>(7);
		// 0: root node with the billboard 1 as its only child
		W.Str("NiNode"); W.AVObject("Root", 0, FVector3f(1, 2, 3), 2.f, {});
		W.Put<uint32>(1); W.Put<int32>(1); W.Put<uint32>(0);
		// 1: billboard node: an NiNode for es3, with extra data 2 and controller 3
		W.Str("NiBillboardNode"); W.Str("Glow"); W.Put<int32>(2); W.Put<int32>(3);
		W.Put<uint16>(0x0040); W.Put(0.f); W.Put(0.f); W.Put(0.f);
		const float Rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
		for (float R : Rot) { W.Put(R); }
		W.Put(1.f); W.Put(0.f); W.Put(0.f); W.Put(0.f);
		W.Put<uint32>(1); W.Put<int32>(5); // the shade property 5
		W.Put<uint32>(1); W.Put<int32>(0); W.Put(1.f); W.Put(2.f); W.Put(3.f); W.Put(4.f);
		W.Put<uint32>(0); W.Put<uint32>(0); // no children, no effects
		// 2: the weights of the vertices: NiExtraData and that count of floats
		W.Str("NiVertWeightsExtraData"); W.Put<int32>(-1); W.Put<uint32>(0);
		W.Put<uint16>(3); W.Put(0.5f); W.Put(0.25f); W.Put(0.25f);
		// 3: a material colour controller: a time controller and the link of its data
		W.Str("NiMaterialColorController"); W.Put<int32>(-1); W.Put<uint16>(0x0010);
		W.Put(1.f); W.Put(0.f); W.Put(0.f); W.Put(10.f); W.Put<int32>(1); W.Put<int32>(-1);
		// 4: an array controller: for es3 a NiParticleSystemController, and no particles
		W.Str("NiBSPArrayController"); W.Put<int32>(-1); W.Put<uint16>(0);
		W.Put(1.f); W.Put(0.f); W.Put(0.f); W.Put(10.f); W.Put<int32>(1);
		for (int32 I = 0; I < 16; ++I) { W.Put(float(I)); }
		W.Put<uint8>(0); W.Put(10.f); W.Put(5.f); W.Put(1.f); W.Put<uint8>(1); W.Put<uint8>(0);
		W.Put(1.f); W.Put(1.f); W.Put(1.f); W.Put<int32>(-1);
		W.Put<uint16>(0); W.Put(1.f); W.Put<uint16>(1); W.Put(0.f); W.Put(0.f);
		W.Put<uint16>(0); W.Put<uint16>(0);
		W.Put<int32>(-1); W.Put<int32>(-1); W.Put<int32>(-1); W.Put<uint8>(0);
		// 5: a shade property: an NiProperty, so its name, its links and its flags
		W.Str("NiShadeProperty"); W.Str(""); W.Put<int32>(-1); W.Put<int32>(-1); W.Put<uint16>(0x1);
		// 6: position keys: NiFloatData with 2 linear keys of (time, x, y, z)
		W.Str("NiPosData"); W.Put<uint32>(2); W.Put<int32>(1);
		for (int32 I = 0; I < 8; ++I) { W.Put(float(I)); }
		// roots
		W.Put<uint32>(1); W.Put<int32>(0);
		return W.Bytes;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwNifTest, "MorrowindUE.Data.Nif", MW_TEST_FLAGS)

bool FMwNifTest::RunTest(const FString&)
{
	const TArray<uint8> Bytes = MakeNif();
	FMwNif Nif;
	FString Error;
	if (!TestTrue(TEXT("parses"), MwParseNif(Bytes, Nif, Error)))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("blocks"), Nif.Blocks.Num(), 6);
	TestEqual(TEXT("roots"), Nif.Roots, TArray<int32>{0});
	const FMwNifBlock& Root = Nif.Blocks[0];
	TestEqual(TEXT("root type"), Root.Type, FString(TEXT("NiNode")));
	TestEqual(TEXT("root name"), Root.Name, FString(TEXT("Root")));
	TestEqual(TEXT("root translation"), Root.Translation, FVector3f(1, 2, 3));
	TestEqual(TEXT("root rotation"), Root.Rotation[1], -1.f);
	TestEqual(TEXT("root scale"), Root.Scale, 2.f);
	TestEqual(TEXT("root children"), Root.Children, TArray<int32>{1});
	const FMwNifBlock& Shape = Nif.Blocks[1];
	TestEqual(TEXT("shape flags"), int32(Shape.Flags), 1);
	TestEqual(TEXT("shape properties"), Shape.Properties, TArray<int32>{3, 5});
	TestEqual(TEXT("shape data"), Shape.Data, 2);
	TestEqual(TEXT("shape skin"), Shape.Skin, -1);
	const FMwNifBlock& Data = Nif.Blocks[2];
	TestEqual(TEXT("vertices"), Data.Vertices.Num(), 3);
	TestEqual(TEXT("vertex 2"), Data.Vertices[2], FVector3f(6, 7, 8));
	TestEqual(TEXT("normal"), Data.Normals[1], FVector3f(0, 0, 1));
	TestEqual(TEXT("colour"), Data.Colors[0], FVector4f(0.5f, 0.5f, 0.5f, 0.5f));
	TestEqual(TEXT("uv 1"), Data.Uvs[1], FVector2f(0.2f, 0.3f));
	TestEqual(TEXT("triangles"), Data.Triangles, TArray<uint16>{0, 2, 1});
	TestEqual(TEXT("base texture"), Nif.Blocks[3].BaseTexture, 4);
	TestEqual(TEXT("file name"), Nif.Blocks[4].FileName, FString(TEXT("Tx_A.tga")));
	TestEqual(TEXT("wireframe type"), Nif.Blocks[5].Type, FString(TEXT("NiWireframeProperty")));
	TestEqual(TEXT("wireframe name"), Nif.Blocks[5].Name, FString(TEXT("Wireframe")));
	TestEqual(TEXT("wireframe flags"), int32(Nif.Blocks[5].Flags), 0x123);

	TArray<uint8> Cut = Bytes;
	Cut.SetNum(Bytes.Num() / 2);
	FMwNif Bad;
	Error.Reset();
	TestFalse(TEXT("truncated fails"), MwParseNif(Cut, Bad, Error));
	TestFalse(TEXT("truncated has error"), Error.IsEmpty());

	// The first block type "NiNode" (after the header, version and count) renamed "NiNodX".
	TArray<uint8> Unknown = Bytes;
	Unknown[40 + 4 + 4 + 4 + 5] = uint8('X');
	Error.Reset();
	TestFalse(TEXT("unknown block fails"), MwParseNif(Unknown, Bad, Error));
	TestTrue(TEXT("unknown block named"), Error.Contains(TEXT("unknown block NiNodX")));
	Error.Reset();
	TArray<uint8> Header(Bytes.GetData(), 40);
	TestFalse(TEXT("header only fails"), MwParseNif(Header, Bad, Error));
	TestFalse(TEXT("header only has error"), Error.IsEmpty());
	return true;
}

namespace
{
	// The block types the mods of the probe set use (runtime step 30 portion 3a). Every one of them must consume
	// exactly its own bytes: the roots read after the last block are the proof.
	TArray<uint8> MakeModBlocksNif()
	{
		FMwNifWriter W;
		const char Header[] = "NetImmerse File Format, Version 4.0.0.2\n";
		W.Bytes.Append(reinterpret_cast<const uint8*>(Header), sizeof(Header) - 1);
		W.Put<uint32>(0x4000002);
		W.Put<uint32>(13);
		// 0: root node with the LOD node 1 as its only child
		W.Str("NiNode"); W.AVObject("Root", 0, FVector3f(1, 2, 3), 2.f, {});
		W.Put<uint32>(1); W.Put<int32>(1); W.Put<uint32>(0);
		// 1: NiLODNode: NiNode + the initial index, the LOD centre and one range per child
		W.Str("NiLODNode"); W.AVObject("Lod", 0, FVector3f(0, 0, 0), 1.f, {});
		W.Put<uint32>(2); W.Put<int32>(2); W.Put<int32>(3); W.Put<uint32>(0);
		W.Put<uint32>(0); W.Put(5.f); W.Put(6.f); W.Put(7.f); W.Put<uint32>(2);
		W.Put(10.f); W.Put(20.f); W.Put(30.f); W.Put(40.f);
		// 2 and 3: the two LOD levels, shapes without data here (the mesh rule is tested in MwNifMeshTest)
		W.Str("NiTriShape"); W.AVObject("Near", 0, FVector3f(0, 0, 0), 1.f, {5});
		W.Put<int32>(-1); W.Put<int32>(-1);
		W.Str("NiTriShape"); W.AVObject("Far", 0, FVector3f(0, 0, 0), 1.f, {});
		W.Put<int32>(-1); W.Put<int32>(-1);
		// 4: NiCollisionSwitch: an NiNode and nothing else
		W.Str("NiCollisionSwitch"); W.AVObject("Coll", 0, FVector3f(1, 1, 1), 1.f, {});
		W.Put<uint32>(1); W.Put<int32>(2); W.Put<uint32>(0);
		// 5: NiStencilProperty: the flags of NiProperty, then the stencil data
		W.Str("NiStencilProperty"); W.Str("Stencil"); W.Put<int32>(-1); W.Put<int32>(-1); W.Put<uint16>(0x0100);
		W.Put<uint8>(1); W.Put<int32>(5); W.Put<uint32>(0); W.Put<uint32>(255); W.Put<int32>(0); W.Put<int32>(0); W.Put<int32>(0); W.Put<int32>(3);
		// 6 and 7: NiDitherProperty and NiSpecularProperty: the flags only
		W.Str("NiDitherProperty"); W.Str("Dither"); W.Put<int32>(-1); W.Put<int32>(-1); W.Put<uint16>(0x0200);
		W.Str("NiSpecularProperty"); W.Str("Specular"); W.Put<int32>(-1); W.Put<int32>(-1); W.Put<uint16>(0x0300);
		// 8: NiParticleRotation: the two links of the modifier, the axis and the speed
		W.Str("NiParticleRotation"); W.Put<int32>(-1); W.Put<int32>(-1);
		W.Put<uint8>(1); W.Put(0.f); W.Put(1.f); W.Put(0.f); W.Put(0.5f);
		// 9: NiPlanarCollider: the two links of the collider, then the plane
		W.Str("NiPlanarCollider"); W.Put<int32>(-1); W.Put<int32>(-1);
		W.Put(0.5f); W.Put(10.f); W.Put(20.f); W.Put(1.f); W.Put(2.f); W.Put(3.f);
		W.Put(1.f); W.Put(0.f); W.Put(0.f); W.Put(0.f); W.Put(1.f); W.Put(0.f);
		W.Put(0.f); W.Put(0.f); W.Put(1.f); W.Put(4.f);
		// 10: NiPathController: the time controller, the path settings and the two data links
		W.Str("NiPathController"); W.Put<int32>(-1); W.Put<uint16>(0x0010);
		W.Put(1.f); W.Put(0.f); W.Put(0.f); W.Put(10.f); W.Put<int32>(2);
		W.Put<int32>(1); W.Put(20.f); W.Put(0.5f); W.Put<uint16>(0);
		W.Put<int32>(11); W.Put<int32>(12);
		// 11 and 12: NiPosData and NiFloatData of that path controller, one linear key each
		W.Str("NiPosData"); W.Put<uint32>(1); W.Put<int32>(1); W.Put(0.f); W.Put(1.f); W.Put(2.f); W.Put(3.f);
		W.Str("NiFloatData"); W.Put<uint32>(1); W.Put<int32>(1); W.Put(0.f); W.Put(1.f);
		// roots
		W.Put<uint32>(1); W.Put<int32>(0);
		return W.Bytes;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwNifModBlocksTest, "MorrowindUE.Data.NifModBlocks", MW_TEST_FLAGS)

bool FMwNifModBlocksTest::RunTest(const FString&)
{
	FMwNif Nif;
	FString Error;
	if (!TestTrue(TEXT("parses"), MwParseNif(MakeModBlocksNif(), Nif, Error)))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("blocks"), Nif.Blocks.Num(), 13);
	// The roots after the last block are only right when every new block consumed exactly its own bytes.
	TestEqual(TEXT("roots"), Nif.Roots, TArray<int32>{0});
	const FMwNifBlock& Lod = Nif.Blocks[1];
	TestEqual(TEXT("lod type"), Lod.Type, FString(TEXT("NiLODNode")));
	TestEqual(TEXT("lod children"), Lod.Children, TArray<int32>{2, 3});
	TestEqual(TEXT("lod centre"), Lod.LodCenter, FVector3f(5, 6, 7));
	TestEqual(TEXT("lod ranges"), Lod.LodRanges.Num(), 2);
	TestEqual(TEXT("lod range 0 min"), Lod.LodRanges[0].X, 10.f);
	TestEqual(TEXT("lod range 1 min"), Lod.LodRanges[1].X, 30.f);
	const FMwNifBlock& Switch = Nif.Blocks[4];
	TestEqual(TEXT("collision switch type"), Switch.Type, FString(TEXT("NiCollisionSwitch")));
	TestEqual(TEXT("collision switch children"), Switch.Children, TArray<int32>{2});
	TestEqual(TEXT("collision switch scale"), Switch.Scale, 1.f);
	const FMwNifBlock& Stencil = Nif.Blocks[5];
	TestEqual(TEXT("stencil flags"), int32(Stencil.Flags), 0x0100);
	TestEqual(TEXT("stencil enabled"), int32(Stencil.StencilEnabled), 1);
	TestEqual(TEXT("stencil draw mode"), Stencil.DrawMode, 3);
	TestEqual(TEXT("dither flags"), int32(Nif.Blocks[6].Flags), 0x0200);
	TestEqual(TEXT("specular flags"), int32(Nif.Blocks[7].Flags), 0x0300);
	TestEqual(TEXT("particle rotation type"), Nif.Blocks[8].Type, FString(TEXT("NiParticleRotation")));
	TestEqual(TEXT("planar collider type"), Nif.Blocks[9].Type, FString(TEXT("NiPlanarCollider")));
	TestEqual(TEXT("path controller target"), int32(Nif.Blocks[10].TimeController.Target), 2);
	TestEqual(TEXT("path controller data"), Nif.Blocks[10].ControllerData, 11);
	TestEqual(TEXT("path pos data"), Nif.Blocks[11].Type, FString(TEXT("NiPosData")));
	TestEqual(TEXT("path float data"), Nif.Blocks[12].Type, FString(TEXT("NiFloatData")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwNifBillboardTest, "MorrowindUE.Data.NifBillboard", MW_TEST_FLAGS)

bool FMwNifBillboardTest::RunTest(const FString&)
{
	FMwNif Nif;
	FString Error;
	if (!TestTrue(TEXT("parses"), MwParseNif(MakeBillboardNif(), Nif, Error)))
	{
		AddError(Error);
		return false;
	}
	TestEqual(TEXT("blocks"), Nif.Blocks.Num(), 7);
	// The roots after the last block are only right when every block consumed exactly its own bytes.
	TestEqual(TEXT("roots"), Nif.Roots, TArray<int32>{0});
	const FMwNifBlock& Billboard = Nif.Blocks[1];
	TestEqual(TEXT("billboard type"), Billboard.Type, FString(TEXT("NiBillboardNode")));
	TestEqual(TEXT("billboard name"), Billboard.Name, FString(TEXT("Glow")));
	TestEqual(TEXT("billboard flags"), int32(Billboard.Flags), 0x0040);
	TestEqual(TEXT("billboard children"), Billboard.Children, TArray<int32>{});
	TestEqual(TEXT("billboard properties"), Billboard.Properties, TArray<int32>{5});
	TestEqual(TEXT("billboard extra data"), Billboard.ExtraData, 2);
	TestEqual(TEXT("billboard controller"), Billboard.Controller, 3);
	TestEqual(TEXT("extra data type"), Nif.Blocks[2].Type, FString(TEXT("NiVertWeightsExtraData")));
	TestEqual(TEXT("colour controller type"), Nif.Blocks[3].Type, FString(TEXT("NiMaterialColorController")));
	TestEqual(TEXT("array controller type"), Nif.Blocks[4].Type, FString(TEXT("NiBSPArrayController")));
	TestEqual(TEXT("shade flags"), int32(Nif.Blocks[5].Flags), 0x1);
	TestEqual(TEXT("pos data type"), Nif.Blocks[6].Type, FString(TEXT("NiPosData")));
	// The walks do not descend into a billboard node (io_scene_mw does not either), so the file has no shape.
	TArray<int32> ShapeBlocks;
	TArray<TArray<FVector>> Points;
	TestTrue(TEXT("no shape placed"), MwNifSkinnedPoints(Nif, ShapeBlocks, Points, Error));
	TestEqual(TEXT("shape blocks"), ShapeBlocks.Num(), 0);
	return true;
}
