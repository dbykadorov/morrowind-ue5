// Copyright (c) Morrowind Contributors. See LICENSE.

/* The distant land of runtime step 35 P3a: Data/MwDistantLand.cpp builds the low resolution mesh of the island
   from the LAND records of the real Morrowind.esm. Step 8 gives 9x9 vertices per cell, the cells are grouped in
   chunks of 8x8 cells, and the colour of a vertex is the mean colour of its land texture times the VCLR colour. */

#include "Data/MwContent.h"
#include "Data/MwCoords.h"
#include "Data/MwDistantLand.h"
#include "Data/MwEsmParse.h"
#include "Data/MwTerrain.h"
#include "Dom/JsonObject.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/MwTestUtil.h"

namespace
{
	// The same way Tests/MwScriptWorldTest.cpp finds the ESM of the data check; the name is local to this file so the
	// unity build of Private/Tests does not mix it up with the helper of MwJournalTest.cpp.
	FString DistantLandEsmPath()
	{
		const FString Repo = FPaths::Combine(FPaths::ProjectDir(), TEXT(".."));
		const FString Direct = FPaths::Combine(Repo, TEXT("runtime"), TEXT("mw"), TEXT("Morrowind.esm"));
		if (FPaths::FileExists(Direct))
		{
			return Direct;
		}
		FString Text;
		TSharedPtr<FJsonObject> Json;
		if (FFileHelper::LoadFileToString(Text, *FPaths::Combine(Repo, TEXT("config"), TEXT("paths.json")))
			&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) && Json.IsValid())
		{
			const FString Other = FPaths::Combine(Json->GetStringField(TEXT("morrowind_data_path")), TEXT("Morrowind.esm"));
			if (FPaths::FileExists(Other))
			{
				return Other;
			}
		}
		return FString();
	}

	// LandPointToUe of Data/MwDistantLand.cpp, for the corners of the full 65x65 grid of one cell.
	FVector CellCorner(FIntPoint Grid, int32 VertexX, int32 VertexY, double Height)
	{
		const double Scale = 0.01 * MwCoords::GlbToCm;
		return FVector((double(Grid.X) * 8192.0 + double(VertexX) * 128.0) * Scale,
					   -(double(Grid.Y) * 8192.0 + double(VertexY) * 128.0) * Scale,
					   Height * Scale);
	}

	int32 FindPosition(const TArray<FVector>& Positions, const FVector& Expected)
	{
		for (int32 I = 0; I < Positions.Num(); ++I)
		{
			if ((Positions[I] - Expected).Size() <= 0.01)
			{
				return I;
			}
		}
		return INDEX_NONE;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwDistantLandTest, "MorrowindUE.Data.DistantLand", MW_TEST_FLAGS)

bool FMwDistantLandTest::RunTest(const FString&)
{
	const FString EsmPath = DistantLandEsmPath();
	if (!TestTrue(TEXT("Morrowind.esm is there"), !EsmPath.IsEmpty()))
	{
		return false;
	}
	FMwContent Content;
	FString Error;
	if (!TestTrue(TEXT("Morrowind.esm reads as content"), MwLoadContent(TArray<FString>{EsmPath}, Content, Error)))
	{
		return false;
	}

	// The cells whose LAND record has heights, counted the way the streamer counts them.
	TArray<FIntPoint> AllCells;
	for (const TPair<FIntPoint, TPair<int32, FMwEsmRecord>>& Entry : Content.Lands)
	{
		AllCells.Add(Entry.Key);
	}
	const TSet<FIntPoint> LandCells = MwTerrainLandCells(Content, AllCells);

	// A fixed colour for every land texture: the mesh only has to multiply it by the VCLR colour of the vertex.
	const FLinearColor TextureColour(0.8f, 0.6f, 0.4f);
	const TArray<FMwDistantChunk> Chunks = MwBuildDistantLand(Content, 8, 8,
		[&](const FString&) { return TextureColour; });

	int32 Vertices = 0;
	int32 Triangles = 0;
	bool bCountsMatch = true;
	bool bWindingOk = true;
	bool bNormalsUp = true;
	for (const FMwDistantChunk& Chunk : Chunks)
	{
		if (Chunk.Positions.Num() != Chunk.Normals.Num() || Chunk.Positions.Num() != Chunk.Colors.Num())
		{
			bCountsMatch = false;
		}
		if (Chunk.Triangles.Num() % 3 != 0)
		{
			bWindingOk = false;
		}
		for (int32 Index : Chunk.Triangles)
		{
			if (Index < 0 || Index >= Chunk.Positions.Num())
			{
				bWindingOk = false;
			}
		}
		for (const FVector& Normal : Chunk.Normals)
		{
			if (Normal.Z <= 0.0)
			{
				bNormalsUp = false;
			}
		}
		Vertices += Chunk.Positions.Num();
		Triangles += Chunk.Triangles.Num();
	}

	AddInfo(FString::Printf(TEXT("DistantLand: chunks=%d land_cells=%d vertices=%d triangles=%d"),
							Chunks.Num(), LandCells.Num(), Vertices, Triangles));

	TestTrue(TEXT("the island has chunks"), Chunks.Num() > 0);
	TestTrue(TEXT("every chunk has one position, normal and colour per vertex"), bCountsMatch);
	TestTrue(TEXT("every triangle has three indices in range"), bWindingOk);
	TestEqual(TEXT("81 vertices per land cell with heights"), Vertices, LandCells.Num() * 81);
	TestTrue(TEXT("every normal points up"), bNormalsUp);

	// Balmora, cell -3,-2: the corners of its 9x9 grid stand where the corners of the full 65x65 grid stand.
	const FIntPoint Balmora(-3, -2);
	const TPair<int32, FMwEsmRecord>* Entry = Content.Lands.Find(Balmora);
	FMwEsmLand Land;
	if (TestTrue(TEXT("cell -3,-2 has a LAND record"), Entry != nullptr && MwEsmLandOf(Entry->Value, Land)))
	{
		const int32 Corners[4][2] = {{0, 0}, {64, 0}, {0, 64}, {64, 64}};
		for (const auto& Corner : Corners)
		{
			const double Height = double(Land.Heights[Corner[1] * 65 + Corner[0]]);
			const FVector Expected = CellCorner(Balmora, Corner[0], Corner[1], Height);
			int32 Found = INDEX_NONE;
			for (const FMwDistantChunk& Chunk : Chunks)
			{
				Found = FindPosition(Chunk.Positions, Expected);
				if (Found != INDEX_NONE)
				{
					break;
				}
			}
			TestTrue(FString::Printf(TEXT("the corner %d,%d of cell -3,-2 is at its full grid position"),
									 Corner[0], Corner[1]), Found != INDEX_NONE);
		}
	}

	// A step that does not divide 64 builds nothing.
	TestEqual(TEXT("Step 7 gives no chunks"), MwBuildDistantLand(Content, 7, 8, [&](const FString&) { return TextureColour; }).Num(), 0);

	// A texture of the cache that is not there is grey 0.3.
	const FLinearColor Missing = MwTextureMeanColor(TEXT("textures/tx_no_such_texture.tga"));
	TestTrue(TEXT("a missing texture is grey 0.3"),
			FMath::Abs(Missing.R - 0.3f) < 0.001f && FMath::Abs(Missing.G - 0.3f) < 0.001f && FMath::Abs(Missing.B - 0.3f) < 0.001f);

	return true;
}
