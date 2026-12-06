#pragma once

#include "Components/SkeletalMeshComponent.h"
#include "MwNpcComponent.generated.h"

class UBoxComponent;

// A person standing in a cell (runtime step 14): the skinned model of its body parts, at the place and the turn of
// its NPC_ reference, scaled by the height and the weight of its race (MwBodies::NpcScale). The model is shared by
// every NPC of the same parts (World/MwNpcBuilder.h); the component is destroyed with its cell.
//
// No animation and no movement yet (stage 2), so the component is drawn and its collider (runtime step 15) is what
// the player walks into. What the model was built from is kept for mw.npcs.
UCLASS()
class UMwNpcComponent : public USkeletalMeshComponent
{
	GENERATED_BODY()

public:
	// The reference in the cell, and the NPC_ record it points to (lower-cased).
	FString Id;
	FString BaseId;
	// The race of the record and the skeleton its parts were placed on, for mw.npcs.
	FString Race;
	FString Skeleton;
	bool bFemale = false;
	// How many parts the model was built from, and the key of that model in the builder.
	int32 Parts = 0;
	FString ModelKey;
	// What the person wears and what it is drawn with (runtime step 19): "slot=id" of every worn item and
	// "type=body" of every part, for mw.npcs and mw.npc_shot.
	FString Worn;
	FString PartList;
	// The box the player walks into (AMwCell::AddActorCollider); null when the skeleton has no box to give.
	TWeakObjectPtr<UBoxComponent> Collider;
};
