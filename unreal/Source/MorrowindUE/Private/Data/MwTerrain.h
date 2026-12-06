#pragma once

#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwGlb.h"
#include "Data/MwMaterialDesc.h"

enum EMwTerrainSide : uint8 { MwSideNorth = 1, MwSideEast = 2, MwSideSouth = 4, MwSideWest = 8 };

// The cells among Cells whose LAND record has terrain data (a LAND without heights is no land, as in the pipeline).
TSet<FIntPoint> MwTerrainLandCells(const FMwContent& Content, const TArray<FIntPoint>& Cells);
uint8 MwTerrainOpenSides(const TSet<FIntPoint>& LandCells, FIntPoint Grid);

bool MwBuildTerrain(const FMwContent& Content, FIntPoint Grid, uint8 OpenSides, FMwGlbMesh& Out,
	TMap<FName, FMwSlotDesc>& Slots, FString& Error);
