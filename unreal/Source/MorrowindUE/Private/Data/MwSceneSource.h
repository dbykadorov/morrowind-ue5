#pragma once

#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwScene.h"

// The scene description the game needs, without the cache (runtime step 9): the scene file of the repository
// (config/scenes/<name>.json) plus what tools/pipeline.py stage_extract derives from the ESM - "all_exterior" and
// "all", the index of interiors and island names, and the entry door of each interior.
bool MwSceneFromConfig(const FString& ConfigJson, const FMwContent& Content, FMwSceneDesc& Out, FString& Error);

// "interior/<readable>_<sha1 of the name, 8 hex>.cell.json", as scene.interior_file_name.
FString MwInteriorFileName(const FString& Name);

// What differs between two scene descriptions, one line each; empty when equal.
TArray<FString> MwSceneDiff(const FMwSceneDesc& A, const FMwSceneDesc& B);
