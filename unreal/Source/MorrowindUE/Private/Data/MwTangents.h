#pragma once
#include "CoreMinimal.h"
// The tangent basis of a triangle mesh for normal maps (runtime step 33, M0). OutTangents[i] is a unit vector at right angles to
// Normals[i] pointing along increasing U at vertex i; OutSigns[i] is +1 or -1 such that Cross(Normals[i], OutTangents[i]) * OutSigns[i]
// points along increasing V (the binormal sign Unreal stores with a static mesh vertex).
// Positions, Normals and UVs have one entry per vertex; Indices has three per triangle. A vertex index out of range in Indices is skipped
// with its triangle. A vertex no usable triangle touches, or with a zero or missing normal, gets a tangent at right angles to its normal
// (or (1,0,0) with normal missing) and sign +1. The outputs always have Positions.Num() entries.
void MwComputeTangents(TConstArrayView<FVector3f> Positions, TConstArrayView<FVector3f> Normals, TConstArrayView<FVector2f> UVs,
	TConstArrayView<uint32> Indices, TArray<FVector3f>& OutTangents, TArray<float>& OutSigns);
