#include "Data/MwCachePaths.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

FMwCachePaths FMwCachePaths::FromCommandLine(const TCHAR* CommandLine)
{
	FMwCachePaths Paths;
	if (!FParse::Value(CommandLine, TEXT("-MWCache="), Paths.Root))
	{
		Paths.Root = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT(".."), TEXT("runtime"), TEXT("cache")));
	}
	FPaths::NormalizeDirectoryName(Paths.Root);
	if (!FParse::Value(CommandLine, TEXT("-MWScene="), Paths.Scene))
	{
		Paths.Scene = TEXT("vvardenfell");
	}
	FString Value;
	// Cells come from the ESM (owner decision 2026-10-09); -MWCellSource=cache reads the cache JSON instead.
	Paths.bCellsFromEsm = true;
	if (FParse::Value(CommandLine, TEXT("-MWCellSource="), Value))
	{
		Paths.bCellsFromEsm = Value != TEXT("cache");
	}
	// Not stopping on separators: the value is a comma-separated list of files.
	if (FParse::Value(CommandLine, TEXT("-MWContent="), Value, false))
	{
		Paths.ContentFiles.Empty();
		Value.ParseIntoArray(Paths.ContentFiles, TEXT(","));
	}
	// Runtime step 38 G2d: the groundcover plugins of config/mods.cfg (game.py writes them as -MWGroundcover=).
	// They join the load order after the content, and World/MwGroundcover.cpp recognises their records.
	if (FParse::Value(CommandLine, TEXT("-MWGroundcover="), Value, false))
	{
		TArray<FString> Parts;
		Value.ParseIntoArray(Parts, TEXT(";"));
		for (const FString& Part : Parts)
		{
			if (!Part.IsEmpty())
			{
				Paths.ContentFiles.Add(Part);
			}
		}
	}
	// Textures come from Data Files (owner decision 2026-10-09); -MWTextureSource=cache reads the cache PNGs instead.
	Paths.bTexturesFromData = true;
	if (FParse::Value(CommandLine, TEXT("-MWTextureSource="), Value))
	{
		Paths.bTexturesFromData = Value != TEXT("cache");
	}
	// Meshes come from the NIFs of Data Files (owner decision 2026-10-10); -MWMeshSource=cache reads the cache GLBs.
	Paths.bMeshesFromData = true;
	if (FParse::Value(CommandLine, TEXT("-MWMeshSource="), Value))
	{
		Paths.bMeshesFromData = Value != TEXT("cache");
	}
	// The scene and the terrain come from the repository and Data Files (owner decision 2026-10-10): the game needs
	// no cache folder; =cache reads the cache instead.
	Paths.bSceneFromData = true;
	if (FParse::Value(CommandLine, TEXT("-MWSceneSource="), Value))
	{
		Paths.bSceneFromData = Value != TEXT("cache");
	}
	if (!FParse::Value(CommandLine, TEXT("-MWSceneFile="), Paths.SceneFile, false))
	{
		Paths.SceneFile = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT(".."), TEXT("config"), TEXT("scenes"), Paths.Scene + TEXT(".json")));
	}
	Paths.bTerrainFromData = true;
	if (FParse::Value(CommandLine, TEXT("-MWTerrainSource="), Value))
	{
		Paths.bTerrainFromData = Value != TEXT("cache");
	}
	FParse::Value(CommandLine, TEXT("-MWData="), Paths.DataDir, false);
	// Runtime step 30: -MWDataDirs=<dir1>;<dir2>;... is the list of Data Files folders in load order, the Morrowind
	// Data Files folder first. Without it the list is just -MWData, so every existing run keeps working.
	if (FParse::Value(CommandLine, TEXT("-MWDataDirs="), Value, false))
	{
		Paths.DataDirs.Empty();
		Value.ParseIntoArray(Paths.DataDirs, TEXT(";"));
	}
	if (Paths.DataDirs.IsEmpty() && !Paths.DataDir.IsEmpty())
	{
		Paths.DataDirs.Add(Paths.DataDir);
	}
	if (!Paths.DataDirs.IsEmpty())
	{
		Paths.DataDir = Paths.DataDirs[0];
	}
	if (!FParse::Value(CommandLine, TEXT("-MWFallback="), Paths.FallbackFile, false))
	{
		Paths.FallbackFile = FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT(".."), TEXT("config"), TEXT("fallback.cfg")));
	}
	if (FParse::Value(CommandLine, TEXT("-MWArchives="), Value, false))
	{
		Paths.Archives.Empty();
		Value.ParseIntoArray(Paths.Archives, TEXT(","));
	}
	return Paths;
}

FString FMwCachePaths::ScenePath() const
{
	return Root / TEXT("scenes") / Scene + TEXT(".json");
}

FString FMwCachePaths::CellPath(FIntPoint Grid) const
{
	return Root / TEXT("cells") / FString::Printf(TEXT("%d_%d.cell.json"), Grid.X, Grid.Y);
}

FString FMwCachePaths::InteriorPath(const FString& File) const
{
	return Root / TEXT("cells") / File;
}

FString FMwCachePaths::MeshPath(const FString& GlbKey) const
{
	return Root / TEXT("meshes") / GlbKey;
}

FString FMwCachePaths::MaterialDescPath(const FString& GlbKey) const
{
	return Root / TEXT("meshes") / FPaths::ChangeExtension(GlbKey, TEXT("")) + TEXT(".materials.json");
}

FString FMwCachePaths::TexturePngPath(const FString& TextureKey) const
{
	return Root / TEXT("textures") / TextureKey + TEXT(".png");
}

FString FMwCachePaths::TextureInfoPath(const FString& TextureKey) const
{
	return Root / TEXT("textures") / TextureKey + TEXT(".json");
}
