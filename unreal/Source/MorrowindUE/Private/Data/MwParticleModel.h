#pragma once

#include "CoreMinimal.h"
#include "Data/MwParticleSim.h"

// The particle systems of one model, read once and shared by every reference of it (runtime step 31 portion 4b).
// A cell of the game has up to a hundred flames: one component per reference would rebuild hundreds of render
// states a frame, so the model is parsed once per NIF and one component of one cell draws all of them.

// One particle system of a model, as the file describes it. Shared by every reference of the model.
struct FMwParticleModelSystem
{
	FMwParticleSim Proto;	// Build() result, copied per reference
	FTransform NodeToRoot;	// MwParticleNodeToRoot of the chain of the node
	FString Texture;			// file name of the base texture, may be empty
	uint16 AlphaFlags = 0;		// of the NiAlphaProperty
	FVector3f Diffuse = FVector3f::OneVector;
	FVector3f Emissive = FVector3f::ZeroVector;
	float MaterialAlpha = 1.f;
};

struct FMwParticleModel
{
	TArray<FMwParticleModelSystem> Systems;
};

// Null when the NIF has no particle system. Pure: called on a task.
TSharedPtr<const FMwParticleModel> MwBuildParticleModel(const FMwNif& Nif);

// The look of one system: properties are inherited down the scene graph, the nearest one wins: the chain from
// the root to the node, then the particle geometry children of the node.
void MwParticleSystemLook(const FMwNif& Nif, int32 Node, FMwParticleModelSystem& Out);
