#pragma once

#include "CoreMinimal.h"

class UTexture2D;
struct FMwImage;

// One mip of a block-compressed texture: the blocks as stored in the file.
struct FMwCompressedMip
{
	int32 Width = 0;
	int32 Height = 0;
	TArray<uint8> Blocks;
};

namespace FMwTextureBuilder
{
	// Uncompressed BGRA8 sRGB texture with the given mip chain, not streamed.
	UTexture2D* Build(const FMwImage& Image, const FString& Key);
	// The same in linear colour (not sRGB): a normal map of runtime step 33.
	UTexture2D* BuildLinear(const FMwImage& Image, const FString& Key);
	// Block-compressed texture from the file's blocks, not re-encoded, not streamed: PF_DXT1, PF_DXT3 or PF_DXT5 stay
	// sRGB, PF_BC5 (the linear normal map of runtime step 33) is kept linear. Null when a mip's block data does not
	// have the size the format needs.
	UTexture2D* BuildCompressed(EPixelFormat Format, const TArray<FMwCompressedMip>& Mips, const FString& Key);
	// Bytes of a mip of that format: 4x4 blocks of 8 (DXT1) or 16 bytes (DXT3, DXT5 and BC5), at least one block.
	int64 CompressedMipSize(EPixelFormat Format, int32 Width, int32 Height);
	// Bytes of the platform data of a built texture (every mip of it): what the process keeps next to the RHI
	// texture made of it, for the memory line of the loader.
	int64 PlatformBytes(const UTexture2D* Texture);
}
