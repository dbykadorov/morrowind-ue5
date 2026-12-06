#pragma once

#include "CoreMinimal.h"
#include "Build/MwTextureBuilder.h"
#include "Data/MwImage.h"
#include "Data/MwMaterialDesc.h"

class FMwDataFiles;

// A texture read from Data Files (spec 3.2 of runtime step 7): either block-compressed mips as stored in the DDS
// (Format PF_DXT1/3/5, Blocks) or BGRA mips (Format PF_Unknown, Image). Info is computed from the top mip.
struct FMwLoadedTexture
{
	EPixelFormat Format = PF_Unknown;
	TArray<FMwCompressedMip> Blocks;
	FMwImage Image;
	FMwTextureInfo Info;
	// A DDS whose mip chain ends before 1x1: turned into BGRA with the missing mips built (spec 3.3).
	bool bUnpacked = false;
	// The file that was found ("textures/x.dds"), for logs.
	FString Source;
};

// Finds a material's texture name as textures.read_texture does ("textures/" prefix, the name's extension, then
// dds, tga, bmp) and decodes it. False with Error when no file is found or it cannot be decoded.
bool MwLoadTexture(const FMwDataFiles& Files, const FString& TextureName, FMwLoadedTexture& Out, FString& Error);

// The alpha statistics of textures._alpha_statistics on a BGRA top mip.
FMwTextureInfo MwAlphaStatistics(const TArray<uint8>& Bgra);
