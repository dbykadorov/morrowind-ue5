// Copyright (c) Morrowind Contributors. See LICENSE.

#include "Data/MwDistantLand.h"

#include "Data/MwCachePaths.h"
#include "Data/MwCoords.h"
#include "Data/MwEsmParse.h"
#include "Data/MwMaterialDesc.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Modules/ModuleManager.h"

// A port of the LAND part of Data/MwTerrain.cpp at the low resolution of runtime step 35 P3a.
namespace
{
	constexpr int32 LandGridSize = 65;
	constexpr int32 LandTextureQuads = 4;
	constexpr int32 LandTextureGrid = 16;
	constexpr double LandCellSize = 8192.0;
	constexpr double LandStep = LandCellSize / (LandGridSize - 1);
	const TCHAR* DefaultLandTexture = TEXT("_land_default.tga");
	// The mean colour of a texture does not need its full resolution; ImageWrapper still averages every texel
	// when it is asked for a smaller size.
	constexpr int32 MeanSampleSize = 32;

	// The same small function as in Data/MwTerrain.cpp: a point of a cell in UE units (x right, y backwards, z up).
	FVector LandPointToUe(double X, double Y, double Z)
	{
		const double Scale = 0.01 * MwCoords::GlbToCm;
		return FVector(X * Scale, -Y * Scale, Z * Scale);
	}

	// The texture quad a grid vertex of the 65x65 grid belongs to, as MwTerrain.cpp takes it.
	int32 TextureQuad(int32 Vertex)
	{
		return FMath::Min(Vertex / LandTextureQuads, LandTextureGrid - 1);
	}

	// The texture of a 4x4 quad block: 0 is the default texture, n is LTEX n - 1 of the file of the LAND record.
	FString TextureOfQuad(const FMwEsmLand& Land, int32 File, const FMwContent& Content, int32 QuadX, int32 QuadY)
	{
		const int32 Number = Land.TextureIndices[QuadY * LandTextureGrid + QuadX];
		const FString* Name = Number ? Content.LandTexture(File, Number - 1) : nullptr;
		return Name ? *Name : FString(DefaultLandTexture);
	}

	// The order of the cells inside a chunk.
	bool CellLess(const FIntPoint& A, const FIntPoint& B)
	{
		return A.X != B.X ? A.X < B.X : A.Y < B.Y;
	}

	// The normal of the low resolution grid at one of its vertices: the cross product of the two neighbour
	// directions, normalised and turned to point up. Central differences inside the cell, one sided on its edge.
	FVector GridNormal(const TArray<FVector>& Points, int32 Side, int32 X, int32 Y)
	{
		auto At = [&](int32 GX, int32 GY) { return Points[GY * Side + GX]; };
		FVector DX;
		if (X > 0 && X < Side - 1)
		{
			DX = At(X + 1, Y) - At(X - 1, Y);
		}
		else if (X == 0)
		{
			DX = At(1, Y) - At(0, Y);
		}
		else
		{
			DX = At(Side - 1, Y) - At(Side - 2, Y);
		}
		FVector DY;
		if (Y > 0 && Y < Side - 1)
		{
			DY = At(X, Y + 1) - At(X, Y - 1);
		}
		else if (Y == 0)
		{
			DY = At(X, 1) - At(X, 0);
		}
		else
		{
			DY = At(X, Side - 1) - At(X, Side - 2);
		}
		// UE y runs backwards against the grid y, so dy x dx is the upward normal of the face.
		FVector Normal = DY.Cross(DX);
		const double Length = Normal.Size();
		if (Length <= 0.0)
		{
			return FVector(0.0, 0.0, 1.0);
		}
		Normal /= Length;
		return Normal.Z < 0.0 ? -Normal : Normal;
	}
}

TArray<FMwDistantChunk> MwBuildDistantLand(const FMwContent& Content, int32 Step, int32 ChunkCells,
	TFunctionRef<FLinearColor(const FString&)> TextureColor)
{
	TArray<FMwDistantChunk> Chunks;
	if (Step <= 0 || Step > LandGridSize - 1 || (LandGridSize - 1) % Step != 0 || ChunkCells <= 0)
	{
		return Chunks;
	}
	const int32 Points = (LandGridSize - 1) / Step + 1;

	struct FLandCell
	{
		FIntPoint Grid;
		int32 File;
		FMwEsmLand Land;
	};

	// The cells with LAND heights, grouped by their chunk of ChunkCells x ChunkCells cells.
	TMap<FIntPoint, TArray<FLandCell>> Groups;
	for (const TPair<FIntPoint, TPair<int32, FMwEsmRecord>>& Entry : Content.Lands)
	{
		FMwEsmLand Land;
		if (!MwEsmLandOf(Entry.Value.Value, Land) || Land.Heights.Num() != LandGridSize * LandGridSize ||
			Land.Colors.Num() != LandGridSize * LandGridSize ||
			Land.TextureIndices.Num() != LandTextureGrid * LandTextureGrid)
		{
			continue;
		}
		const FIntPoint Chunk(FMath::FloorToInt(double(Entry.Key.X) / double(ChunkCells)),
							 FMath::FloorToInt(double(Entry.Key.Y) / double(ChunkCells)));
		Groups.FindOrAdd(Chunk).Add(FLandCell{Entry.Key, Entry.Value.Key, MoveTemp(Land)});
	}

	TArray<FIntPoint> ChunkKeys;
	Groups.GetKeys(ChunkKeys);
	ChunkKeys.Sort(CellLess);

	for (const FIntPoint& Key : ChunkKeys)
	{
		TArray<FLandCell>& Cells = Groups[Key];
		Cells.Sort([](const FLandCell& A, const FLandCell& B) { return CellLess(A.Grid, B.Grid); });

		Chunks.AddDefaulted();
		FMwDistantChunk& Chunk = Chunks.Last();
		int32 MinX = TNumericLimits<int32>::Max();
		int32 MinY = TNumericLimits<int32>::Max();
		for (const FLandCell& Cell : Cells)
		{
			MinX = FMath::Min(MinX, Cell.Grid.X);
			MinY = FMath::Min(MinY, Cell.Grid.Y);
		}
		Chunk.FirstCell = FIntPoint(MinX, MinY);

		for (const FLandCell& Cell : Cells)
		{
			const int32 Base = Chunk.Positions.Num();
			TArray<FVector> Grid;
			Grid.SetNum(Points * Points);
			for (int32 GY = 0; GY < Points; ++GY)
			{
				for (int32 GX = 0; GX < Points; ++GX)
				{
					const int32 VX = GX * Step;
					const int32 VY = GY * Step;
					const double Height = double(Cell.Land.Heights[VY * LandGridSize + VX]);
					Grid[GY * Points + GX] = LandPointToUe(double(Cell.Grid.X) * LandCellSize + double(VX) * LandStep,
														  double(Cell.Grid.Y) * LandCellSize + double(VY) * LandStep,
														  Height);
				}
			}
			for (int32 GY = 0; GY < Points; ++GY)
			{
				for (int32 GX = 0; GX < Points; ++GX)
				{
					Chunk.Positions.Add(Grid[GY * Points + GX]);
					Chunk.Normals.Add(GridNormal(Grid, Points, GX, GY));
					const FString Texture = TextureOfQuad(Cell.Land, Cell.File, Content, TextureQuad(GX * Step), TextureQuad(GY * Step));
					const FVector3f& Vclr = Cell.Land.Colors[GY * Step * LandGridSize + GX * Step];
					Chunk.Colors.Add(TextureColor(Texture) * FLinearColor(Vclr.X, Vclr.Y, Vclr.Z));
				}
			}
			// The winding of MwTerrain.cpp: counter-clockwise from above, the diagonal of the quad alternating.
			for (int32 QY = 0; QY < Points - 1; ++QY)
			{
				for (int32 QX = 0; QX < Points - 1; ++QX)
				{
					const int32 A = Base + QY * Points + QX;
					const int32 B = Base + QY * Points + QX + 1;
					const int32 C = Base + (QY + 1) * Points + QX + 1;
					const int32 D = Base + (QY + 1) * Points + QX;
					const bool bOdd = (QY + QX % 2) % 2 == 1;
					const int32 Corners[6] = {bOdd ? B : A, C, D, A, B, bOdd ? D : C};
					for (int32 K = 0; K < 6; ++K)
					{
						Chunk.Triangles.Add(Corners[K]);
					}
				}
			}
		}
	}
	return Chunks;
}

FLinearColor MwTextureMeanColor(const FString& LandTextureName)
{
	const FLinearColor Grey(0.3f, 0.3f, 0.3f);
	const FString Key = MwTextureKey(LandTextureName);
	if (Key.IsEmpty())
	{
		return Grey;
	}
	const FMwCachePaths Paths = FMwCachePaths::FromCommandLine(FCommandLine::Get());
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *Paths.TexturePngPath(Key)) || Bytes.Num() == 0)
	{
		return Grey;
	}
	IImageWrapperModule& Module = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	TSharedPtr<IImageWrapper> Wrapper = Module.CreateImageWrapper(EImageFormat::PNG);
	if (!Wrapper.IsValid() || !Wrapper->SetCompressed(Bytes.GetData(), Bytes.Num()))
	{
		return Grey;
	}
	const int32 Width = Wrapper->GetWidth();
	const int32 Height = Wrapper->GetHeight();
	if (Width <= 0 || Height <= 0)
	{
		return Grey;
	}
	TArray<uint8> Raw;
	if (!Wrapper->GetRaw(ERGBFormat::BGRA, 8, Raw) || Raw.Num() < Width * Height * 4)
	{
		return Grey;
	}
	// The mean of a texture does not need every texel: the average is taken over a grid of at most
	// MeanSampleSize x MeanSampleSize of them, the smallest size that still sees the whole texture.
	const int32 Stride = FMath::Max(1, FMath::Max(Width, Height) / MeanSampleSize);
	int32 Texels = 0;
	FLinearColor Sum(0.f, 0.f, 0.f);
	for (int32 Y = 0; Y < Height; Y += Stride)
	{
		for (int32 X = 0; X < Width; X += Stride)
		{
			const int32 I = (Y * Width + X) * 4;
			const FColor Pixel(Raw[I + 2], Raw[I + 1], Raw[I], Raw[I + 3]);
			Sum += FLinearColor::FromSRGBColor(Pixel);
			++Texels;
		}
	}
	if (Texels <= 0)
	{
		return Grey;
	}
	return Sum / float(Texels);
}
