#pragma once

#include "CoreMinimal.h"
#include "Data/MwCellDoc.h"

// What the scene can be asked for: interior files and island names (keys lower-case) and the island's grids.
struct FMwCellIndex
{
	TMap<FString, FString> InteriorFiles; // name -> file relative to cells/
	TMap<FString, FIntPoint> ExteriorNames;
	TSet<FIntPoint> ExteriorGrids; // every exterior cell of the scene
	// Lower-case key -> name as written in the ESM, for display and lists.
	TMap<FString, FString> InteriorDisplayNames;
	TMap<FString, FString> ExteriorDisplayNames;
	TMap<FString, FMwDoorDesc> InteriorEntries; // name -> entry door (pos/rot), empty Cell
};

// cache/scenes/<name>.json (docs/formats/pipeline-cache.md).
struct FMwSceneDesc
{
	FString Name;
	TArray<FIntPoint> Cells;
	FVector PlayerStartMw = FVector::ZeroVector;
	double PlayerRotZ = 0.0;
	TSet<FString> SkipKeys;
	// Model keys that do not collide when walking (no_collision_models); empty when the field is absent.
	TSet<FString> NoCollisionKeys;
	FMwCellIndex Index;
};

bool MwParseScene(const FString& Json, FMwSceneDesc& Out, FString& Error);

enum class EMwCellKind : uint8 { None, Interior, Exterior };

struct FMwCellLookup
{
	EMwCellKind Kind = EMwCellKind::None;
	FString Name; // the name as written in the ESM; empty for a grid
	FString File; // interior file
	FIntPoint Grid = FIntPoint::ZeroValue;
};

// "x,y" or "x y": a grid of the scene; otherwise a name, case-insensitive, interiors before island names.
FMwCellLookup MwFindCell(const FMwCellIndex& Index, const FString& NameOrGrid);
