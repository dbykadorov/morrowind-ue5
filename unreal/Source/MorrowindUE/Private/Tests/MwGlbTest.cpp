#include "Data/MwGlb.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwGlbTest, "MorrowindUE.Data.Glb", MW_TEST_FLAGS)

namespace
{
	void AppendU32(TArray<uint8>& B, uint32 V)
	{
		B.Append(reinterpret_cast<const uint8*>(&V), 4);
	}

	// A GLB container around the given JSON text and BIN payload.
	TArray<uint8> MakeGlb(const FString& Json, const TArray<uint8>& Bin)
	{
		FTCHARToUTF8 Utf8(*Json);
		TArray<uint8> JsonBytes(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
		while (JsonBytes.Num() % 4 != 0)
		{
			JsonBytes.Add(' ');
		}
		TArray<uint8> Padded = Bin;
		while (Padded.Num() % 4 != 0)
		{
			Padded.Add(0);
		}
		TArray<uint8> B;
		B.Append(reinterpret_cast<const uint8*>("glTF"), 4);
		AppendU32(B, 2);
		AppendU32(B, 12 + 8 + JsonBytes.Num() + 8 + Padded.Num());
		AppendU32(B, JsonBytes.Num());
		B.Append(reinterpret_cast<const uint8*>("JSON"), 4);
		B.Append(JsonBytes);
		AppendU32(B, Padded.Num());
		B.Append(reinterpret_cast<const uint8*>("BIN\0"), 4);
		B.Append(Padded);
		return B;
	}
}

bool FMwGlbTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Expected = MwTest::LoadJson(TEXT("glb_expected.json"));
	if (!TestTrue(TEXT("glb_expected.json loads"), Expected.IsValid()))
	{
		return false;
	}
	for (const TPair<FString, TSharedPtr<FJsonValue>>& File : Expected->Values)
	{
		TArray<uint8> Bytes;
		FFileHelper::LoadFileToArray(Bytes, *FPaths::Combine(MwTest::FixtureDir(), File.Key));
		FMwGlbMesh Mesh;
		FString Error;
		if (!TestTrue(File.Key + TEXT(" parses: ") + Error, MwParseGlb(Bytes, Mesh, Error)))
		{
			continue;
		}
		const TArray<TSharedPtr<FJsonValue>>& Sections = File.Value->AsObject()->GetArrayField(TEXT("sections"));
		TestEqual(File.Key + TEXT(" sections"), Mesh.Sections.Num(), Sections.Num());
		for (int32 S = 0; S < FMath::Min(Mesh.Sections.Num(), Sections.Num()); ++S)
		{
			const TSharedPtr<FJsonObject> E = Sections[S]->AsObject();
			const FMwGlbSection& G = Mesh.Sections[S];
			TestEqual(TEXT("slot"), G.Slot.ToString(), E->GetStringField(TEXT("slot")));
			const TArray<TSharedPtr<FJsonValue>>& P = E->GetArrayField(TEXT("positions"));
			TestEqual(TEXT("vertex count"), G.Positions.Num(), P.Num());
			TestEqual(TEXT("normal count"), G.Normals.Num(), P.Num());
			TestEqual(TEXT("colour count"), G.Colors.Num(), P.Num());
			TestEqual(TEXT("uv count"), G.UVs.Num(), P.Num());
			const int32 N = FMath::Min(FMath::Min(G.Positions.Num(), P.Num()), FMath::Min(FMath::Min(G.Normals.Num(), G.Colors.Num()), G.UVs.Num()));
			for (int32 V = 0; V < N; ++V)
			{
				TestTrue(TEXT("position"), FVector(G.Positions[V]).Equals(MwTest::Vec(P[V]->AsArray()), 1e-3));
				TestTrue(TEXT("normal"), FVector(G.Normals[V]).Equals(MwTest::Vec(E->GetArrayField(TEXT("normals"))[V]->AsArray()), 1e-5));
				const TArray<TSharedPtr<FJsonValue>>& C = E->GetArrayField(TEXT("colors"))[V]->AsArray();
				TestTrue(TEXT("color"), FVector4(G.Colors[V]).Equals(FVector4(C[0]->AsNumber(), C[1]->AsNumber(), C[2]->AsNumber(), C[3]->AsNumber()), 1e-4));
				const TArray<TSharedPtr<FJsonValue>>& UV = E->GetArrayField(TEXT("uvs"))[V]->AsArray();
				TestTrue(TEXT("uv"), FVector2D(G.UVs[V]).Equals(FVector2D(UV[0]->AsNumber(), UV[1]->AsNumber()), 1e-6));
			}
			const TArray<TSharedPtr<FJsonValue>>& I = E->GetArrayField(TEXT("indices"));
			TestEqual(TEXT("index count"), G.Indices.Num(), I.Num());
			for (int32 K = 0; K < FMath::Min(G.Indices.Num(), I.Num()); ++K)
			{
				TestEqual(TEXT("index"), G.Indices[K], uint32(I[K]->AsNumber()));
			}
		}
	}

	// Malformed input is rejected with an error, never a crash.
	{
		FMwGlbMesh Bad;
		FString Error;
		const uint8 NotGlb[] = {1, 2, 3, 4};
		TestFalse(TEXT("garbage rejected"), MwParseGlb(NotGlb, Bad, Error));
	}

	// One valid triangle: 3 float positions (36 bytes) then 3 uint16 indices (6 bytes).
	TArray<uint8> Bin;
	const float Pos[9] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
	Bin.Append(reinterpret_cast<const uint8*>(Pos), sizeof(Pos));
	const uint16 Idx[3] = {0, 1, 2};
	Bin.Append(reinterpret_cast<const uint8*>(Idx), sizeof(Idx));
	const FString Accessors = TEXT("\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},{\"bufferView\":1,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"}],")
		TEXT("\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":36},{\"buffer\":0,\"byteOffset\":36,\"byteLength\":6}]");

	const TArray<TPair<FString, FString>> Cases = {
		{TEXT("valid control"), TEXT("{") + Accessors + TEXT(",\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1}]}]}")},
		{TEXT("primitive without attributes"), TEXT("{") + Accessors + TEXT(",\"meshes\":[{\"primitives\":[{\"indices\":1}]}]}")},
		{TEXT("attributes not an object"), TEXT("{") + Accessors + TEXT(",\"meshes\":[{\"primitives\":[{\"attributes\":5,\"indices\":1}]}]}")},
		{TEXT("primitive not an object"), TEXT("{") + Accessors + TEXT(",\"meshes\":[{\"primitives\":[7]}]}")},
		{TEXT("mesh without primitives"), TEXT("{") + Accessors + TEXT(",\"meshes\":[{}]}")},
		{TEXT("mesh not an object"), TEXT("{") + Accessors + TEXT(",\"meshes\":[3]}")},
		{TEXT("accessors missing"), TEXT("{\"bufferViews\":[],\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1}]}]}")},
		{TEXT("bufferViews missing"), TEXT("{\"accessors\":[],\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1}]}]}")},
		{TEXT("accessor without bufferView"), TEXT("{\"accessors\":[{\"componentType\":5126,\"count\":3},{\"componentType\":5123,\"count\":3}],\"bufferViews\":[],\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1}]}]}")},
		{TEXT("accessor not an object"), TEXT("{\"accessors\":[1,2],\"bufferViews\":[],\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1}]}]}")},
	};
	for (const TPair<FString, FString>& Case : Cases)
	{
		FMwGlbMesh Mesh;
		FString Error;
		const bool bOk = MwParseGlb(MakeGlb(Case.Value, Bin), Mesh, Error);
		if (Case.Key == TEXT("valid control"))
		{
			TestTrue(Case.Key + TEXT(": ") + Error, bOk);
			TestEqual(TEXT("control triangles"), Mesh.NumTriangles(), 1);
		}
		else
		{
			TestFalse(Case.Key + TEXT(" rejected"), bOk);
			TestFalse(Case.Key + TEXT(" has error text"), Error.IsEmpty());
		}
	}

	// A valid document whose index points past the vertices.
	{
		TArray<uint8> BadBin = Bin;
		const uint16 BadIdx[3] = {0, 1, 9};
		FMemory::Memcpy(BadBin.GetData() + 36, BadIdx, sizeof(BadIdx));
		FMwGlbMesh Mesh;
		FString Error;
		TestFalse(TEXT("index out of range rejected"), MwParseGlb(MakeGlb(Cases[0].Value, BadBin), Mesh, Error));
		TestFalse(TEXT("index out of range has error text"), Error.IsEmpty());
	}
	return true;
}
