#pragma once

#include "CoreMinimal.h"
#include "MwGlb.h"
#include "MwMaterialDesc.h"

struct FMwMeshCompareTolerance
{
	double PositionCm = 0.01;
	double Normal = 0.01;
	double Uv = 1e-4;
	double Color = 1.0 / 255.0;
};

struct FMwMeshCompareResult
{
	bool bEqual = true;
	TArray<FString> Differences;
	double MaxPositionCm = 0.0;
	double MaxNormal = 0.0;
	double MaxUv = 0.0;
	double MaxColor = 0.0;
};

FMwMeshCompareResult MwCompareMeshes(const FMwGlbMesh& A, const TMap<FName, FMwSlotDesc>& SlotsA,
	const FMwGlbMesh& B, const TMap<FName, FMwSlotDesc>& SlotsB, const FMwMeshCompareTolerance& Tol);
