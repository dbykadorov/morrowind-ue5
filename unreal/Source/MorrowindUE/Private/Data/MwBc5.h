#pragma once

// BC5 of the remaster normal maps, runtime step 33 M3: the two tangent space angles of a normal map are stored as the
// red and green channels of a block compressed texture, so the encoder here takes a decoded BGRA mip and gives the
// bytes the texture builder hands straight to the RHI.

#include "CoreMinimal.h"

struct FMwImageMip;

// Encodes the red (X) and green (Y) bytes of a BGRA mip as BC5: per 4x4 block 16 bytes, first the BC4 block of red, then the BC4
// block of green. Blocks run left to right, top to bottom; a block that sticks out of the mip repeats the last row and column.
// Out gets max(1,(W+3)/4) * max(1,(H+3)/4) * 16 bytes. False (Out empty) when W or H < 1 or Bgra.Num() != W*H*4.
bool MwEncodeBc5(const FMwImageMip& Mip, TArray<uint8>& Out);

// Decodes BC5 blocks of a Width x Height mip into two bytes per texel (red, green), row major. False when Blocks has the
// wrong size.
bool MwDecodeBc5(TConstArrayView<uint8> Blocks, int32 Width, int32 Height, TArray<uint8>& OutRg);

// Encodes the red byte of a BGRA mip (Bgra[I*4+2]) as BC4: per 4x4 block 8 bytes (MwEncodeBc4Block). Blocks run left to right,
// top to bottom; a block that sticks out of the mip repeats the last row and column, as MwEncodeBc5. Out gets
// max(1,(W+3)/4) * max(1,(H+3)/4) * 8 bytes. False (Out empty) when W or H < 1 or Bgra.Num() != W*H*4.
bool MwEncodeBc4(const FMwImageMip& Mip, TArray<uint8>& Out);

// Decodes BC4 blocks of a Width x Height mip into one byte per texel, row major. False when Blocks has the wrong size.
bool MwDecodeBc4(TConstArrayView<uint8> Blocks, int32 Width, int32 Height, TArray<uint8>& OutR);

// One BC4 block of 16 values (row major in the 4x4 block) into 8 bytes, and back.
void MwEncodeBc4Block(const uint8 Values[16], uint8 Out[8]);
void MwDecodeBc4Block(const uint8 In[8], uint8 Values[16]);
