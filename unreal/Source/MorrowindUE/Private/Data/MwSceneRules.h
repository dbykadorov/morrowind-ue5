#pragma once

#include "CoreMinimal.h"

// What becomes part of a scene (tools/tes3tool/scene.py).
enum class EMwSkip : uint8
{
	None,
	UnknownObject,
	Actor,
	NoModel,
	Marker,
	SkipList,
};

// "x\Ex_De_Ship.NIF " -> "x/ex_de_ship.nif"
FString MwModelKey(const FString& ModelPath);
// "x/ex_de_ship.nif" -> "x/ex_de_ship.glb" (Path.with_suffix)
FString MwGlbKey(const FString& ModelKey);
FString MwTerrainKey(FIntPoint Grid);
// The grid of a terrain key ("terrain/terrain_<x>_<y>.glb"); false for any other key.
bool MwTerrainGridOfKey(const FString& Key, FIntPoint& OutGrid);
EMwSkip MwSkipReason(const FString& RecordType, const FString& ModelPath, const TSet<FString>& SkipKeys);
// The names of scene.py: "unknown_object", "actor", "no_model", "marker", "skip_list"; "" for None.
const TCHAR* MwSkipName(EMwSkip Reason);
bool MwHasCollision(const FString& RecordType, const FString& ModelPath, const TSet<FString>& NoCollisionKeys);
