#pragma once

#include "Components/SkeletalMeshComponent.h"
#include "MwCreatureComponent.generated.h"

class UBoxComponent;

// A creature standing in a cell (runtime step 15): the skinned mesh of its CREA record's model, at the place and the
// turn of its reference and scaled by that reference. A creature NIF is its own skeleton (Data/MwNifSkinned.h), and
// one model is shared by every reference that names it (World/MwNpcBuilder.h). A reference of a leveled creature
// list names the list, not a creature: Data/MwLeveled.h picks one, and the ListId of the component says which list
// picked it. A pick that names a NPC_ record (the cattle of the vampire lairs) is built through the NPC path of
// runtime step 14 and stands here as the creature of the reference all the same.
//
// No animation and no movement yet (stage 2): the component is drawn, and its collider (Data/MwActorBox.h) is what
// the player walks into. What the model was built from is kept for mw.creatures.
UCLASS()
class UMwCreatureComponent : public USkeletalMeshComponent
{
	GENERATED_BODY()

public:
	// The reference in the cell, the record it names and, for a leveled reference, the list it drew (all lower case).
	FString Id;
	FString BaseId;
	FString ListId;
	// The model its mesh was built from, and the key of that model in the builder.
	FString Model;
	FString ModelKey;
	// Built from the body parts of a NPC_ record rather than from a creature model (the leveled cattle).
	bool bBuiltAsNpc = false;
	// The box the player walks into (AMwCell::AddActorCollider); null when the model has no box to give.
	TWeakObjectPtr<UBoxComponent> Collider;
};
