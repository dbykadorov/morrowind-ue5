#pragma once

/* The disk cache of the remaster normal maps and height maps, runtime step 33 M3b: one DDS holding every mip of a
map as BC5 'ATI2' normals or BC4 'ATI1' heights, plus the stamp of where that map came from, so a file built from
another colour texture, another kind of source or another encoder version is read as stale instead of used. This
unit only turns the mips into bytes and back; opening the file is the caller's job. */

#include "CoreMinimal.h"
#include "Build/MwTextureBuilder.h"

// Where a cached normal map came from; a file whose stamp differs from the wanted one is stale.
struct FMwNormalStamp
{
	// CRC32 of the colour texture's top mip
	uint32 SourceCrc = 0;
	// 1 luminance, 2 learned PNG of <cache>/materials/db, 3 a mod's _n map
	uint32 Kind = 0;
	// version of the encoder and normal builder
	uint32 Version = 0;

	bool operator==(const FMwNormalStamp& O) const { return SourceCrc == O.SourceCrc && Kind == O.Kind && Version == O.Version; }
};

// A DDS of the mips (top first, each half the size of the one before, Width and Height >= 1) as BC5 'ATI2' (PF_BC5)
// or BC4 'ATI1' (PF_BC4) with the stamp. False when Mips is empty, Format is neither of the two, or a mip's Blocks
// has not CompressedMipSize(Format, W, H) bytes.
bool MwWriteNormalCache(const TArray<FMwCompressedMip>& Mips, const FMwNormalStamp& Stamp, TArray<uint8>& Out, EPixelFormat Format = PF_BC5);

// Reads such a file written with Format (BC5 by default). False (OutMips empty) when the bytes are not that format,
// are truncated, or the stamp is not Want.
bool MwReadNormalCache(TConstArrayView<uint8> Bytes, const FMwNormalStamp& Want, TArray<FMwCompressedMip>& OutMips, EPixelFormat Format = PF_BC5);
