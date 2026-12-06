#pragma once

#include "CoreMinimal.h"
#include "Build/MwTextureBuilder.h"
#include "Data/MwImage.h"

class FMwDataFiles;
struct FMwLoadedTexture;

/* The normal map of a loaded colour texture for the remaster (runtime step 33): the <name>_n (or _nh) map a mod ships
   next to the texture when it looks like a normal map (M3c), else the learned PNG of the folder MwLearnedNormalFolder(Source)
   (<cache>/materials/db or /pb), else the luminance of the colour; through the
   disk cache <cache>/materials/bc5 (M3b) when bBc5. Out: NormalBc5 (BC5 mips) when bBc5, else Normal (BGRA mips, red =
   X); bCached tells the BC5 came from the cache. Runs on a task: reads Data Files and the cache folder only. */
void MwNormalForTexture(const FMwDataFiles* Files, const FString& Name, const FMwLoadedTexture& Loaded, const FString& Root,
	const FString& Key, bool bTest, bool bBc5, int32 Source, FMwImage& Normal, TArray<FMwCompressedMip>& NormalBc5, bool& bCached);

/* The height map of a texture for the parallax of the remaster (runtime step 34): <cache>/materials/ph/<key>.png
   (tools/height_bake.py, grey, 255 high) through the BC4 disk cache <cache>/materials/bc4/<key>.dds. Out: the BC4 mips,
   empty when there is no PNG or it does not decode; bCached tells they came from the cache. Runs on a task: reads the
   cache folder only. */
void MwHeightForTexture(const FMwLoadedTexture& Loaded, const FString& Root, const FString& Key, TArray<FMwCompressedMip>& OutBc4,
	bool& bCached);

// The folder under <cache>/materials of the learned PNGs of a NormalSource: "db" for 1, "pb" for 2, nullptr otherwise.
const TCHAR* MwLearnedNormalFolder(int32 Source);

// The Kind of the cache stamp (FMwNormalStamp): 3 a mod's map, else 2 a DeepBump PNG, 4 a PBRify PNG, 1 the luminance.
// bLearnedFile: the PNG of MwLearnedNormalFolder(Source) exists for the key.
uint32 MwNormalKind(bool bMod, int32 Source, bool bLearnedFile);

