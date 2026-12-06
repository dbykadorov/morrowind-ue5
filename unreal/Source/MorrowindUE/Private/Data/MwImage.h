#pragma once

#include "CoreMinimal.h"

struct FMwImageMip
{
	int32 Width = 0;
	int32 Height = 0;
	TArray<uint8> Bgra;
};

// A decoded texture with its whole mip chain down to 1x1 (box filter 2x2, edge clamping).
struct FMwImage
{
	TArray<FMwImageMip> Mips;
};

// Returns false with an error text when the bytes are not a usable PNG (including zero-size or oversized
// images). Out is written only on success.
bool MwDecodePng(TConstArrayView<uint8> Bytes, FMwImage& Out, FString& Error);

// Build the full mip chain from the top mip using the same box filter 2x2 as MwDecodePng.
void MwBuildMips(FMwImage& Image);
// One BGRA mip as PNG bytes; false when the mip is empty or does not encode.
bool MwEncodePng(const FMwImageMip& Mip, TArray64<uint8>& Out);
