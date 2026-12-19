#pragma once

#include "CoreMinimal.h"

// One GLB of the cache (Blender glTF export): one mesh, one primitive per material slot.
// Positions and normals are converted to Unreal axes; positions in cm.
struct FMwGlbSection
{
	FName Slot;
	TArray<FVector3f> Positions;
	TArray<FVector3f> Normals;
	TArray<FVector2f> UVs;
	TArray<FVector4f> Colors;
	TArray<uint32> Indices;
};

struct FMwGlbMesh
{
	TArray<FMwGlbSection> Sections;

	// All visible shapes inherit the NIF camera-only collision marker.
	bool bCameraOnlyCollision = false;

	int32 NumTriangles() const
	{
		int32 N = 0;
		for (const FMwGlbSection& S : Sections)
		{
			N += S.Indices.Num() / 3;
		}
		return N;
	}
};

bool MwParseGlb(TConstArrayView<uint8> Bytes, FMwGlbMesh& Out, FString& Error);
