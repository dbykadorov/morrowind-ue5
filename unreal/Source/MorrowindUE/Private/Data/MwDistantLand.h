// Copyright (c) Morrowind Contributors. See LICENSE.

#pragma once

#include "CoreMinimal.h"
#include "Data/MwContent.h"

// One chunk of the distant land (runtime step 35 P3a): ChunkCells x ChunkCells cells of the island at a low
// resolution, in UE units, ready for a procedural mesh section.
struct FMwDistantChunk
{
	// The cell of the chunk with the lowest x and y.
	FIntPoint FirstCell;
	// The vertices of the low resolution grid, in world UE units, cell by cell, row by row (y * Points + x).
	TArray<FVector> Positions;
	// Triangles of the grid quads, indices into Positions.
	TArray<int32> Triangles;
	// One normal per vertex, normalised, pointing up.
	TArray<FVector> Normals;
	// Linear colour of the ground: mean colour of the land texture times the VCLR colour.
	TArray<FLinearColor> Colors;
};

// Chunks of the whole island: every cell with LAND heights, every Step-th vertex of its 65x65 grid (Step 8 gives
// 9x9 per cell), cells grouped by ChunkCells x ChunkCells. TextureColor gives the mean linear colour of a land
// texture by its file name as LAND names it (the caller reads the texture cache); an unknown name gives grey 0.3.
// Step must divide 64, else the result is empty.
TArray<FMwDistantChunk> MwBuildDistantLand(const FMwContent& Content, int32 Step, int32 ChunkCells,
	TFunctionRef<FLinearColor(const FString&)> TextureColor);

// The mean linear colour of a PNG of the texture cache (<cache>/textures/<lower case name without extension>.png),
// read with ImageWrapper from its smallest useful size; grey 0.3 when the file is missing or broken.
FLinearColor MwTextureMeanColor(const FString& LandTextureName);
