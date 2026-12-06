#pragma once

#include "CoreMinimal.h"

class UStaticMesh;
struct FMwGlbMesh;

enum class EMwMeshCollision : uint8
{
	None,
	// Triangles kept on the CPU and a body set up for per-triangle collision (CTF_UseComplexAsSimple), not cooked:
	// the caller cooks it, e.g. with UBodySetup::CreatePhysicsMeshesAsync.
	Deferred,
	// The same, cooked now on the calling thread.
	Now,
};

namespace FMwMeshBuilder
{
	// A static mesh, optionally with per-triangle collision. WorldOuter must belong to a game world: otherwise
	// Chaos does not cook the collision at runtime (BodySetup.cpp IsRuntime).
	UStaticMesh* Build(UObject* WorldOuter, const FMwGlbMesh& Mesh, EMwMeshCollision Collision, FString& Error);
}
