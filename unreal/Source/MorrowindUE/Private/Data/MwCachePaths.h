#pragma once

#include "CoreMinimal.h"

// Where the pipeline cache is and which scene to build: -MWCache=<dir> (default <repo>/runtime/cache),
// -MWScene=<name> (default vvardenfell). File names follow docs/formats.
struct FMwCachePaths
{
	FString Root;
	FString Scene;
	bool bCellsFromEsm = false;
	TArray<FString> ContentFiles;
	// Textures from Data Files (default) or the cache PNGs (-MWTextureSource=cache); the Data Files folder (-MWData=)
	// and its archives in order (-MWArchives=<full path>,...; later wins).
	bool bTexturesFromData = true;
	// Meshes from the NIFs of Data Files (default, runtime step 8) or the cache GLBs (-MWMeshSource=cache); terrain
	// stays in the cache.
	bool bMeshesFromData = true;
	// Runtime step 9: the scene from config/scenes (-MWSceneFile=<path>, default <repo>/config/scenes/<scene>.json)
	// and terrain built from LAND; -MWSceneSource=cache and -MWTerrainSource=cache read <cache>/scenes and the cache
	// GLBs instead.
	bool bSceneFromData = true;
	FString SceneFile;
	bool bTerrainFromData = true;
	FString DataDir;
	// Runtime step 30: several Data Files folders in load order (-MWDataDirs=<dir1>;<dir2>;...), the Morrowind
	// Data Files folder first; DataDir is DataDirs[0].
	TArray<FString> DataDirs;
	TArray<FString> Archives;
	// Runtime step 11: the default settings of Morrowind (-MWFallback=<path>, default <repo>/config/fallback.cfg);
	// a Morrowind.ini in the Data Files folder or next to it goes on top.
	FString FallbackFile;

	static FMwCachePaths FromCommandLine(const TCHAR* CommandLine);

	FString ScenePath() const;
	FString CellPath(FIntPoint Grid) const;
	FString InteriorPath(const FString& File) const; // File is an index entry, relative to cells/
	FString MeshPath(const FString& GlbKey) const;
	FString MaterialDescPath(const FString& GlbKey) const;
	FString TexturePngPath(const FString& TextureKey) const;
	FString TextureInfoPath(const FString& TextureKey) const;
};
