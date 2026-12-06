#pragma once

#include "Components/BoxComponent.h"
#include "MwActorColliderComponent.generated.h"

/* The box a person or a creature of a cell stands in (runtime step 15: AMwCell::AddActorCollider). It blocks the
   sweeps of the pawn, and since runtime step 22 it answers a look ray too, so that the HUD can say who the player
   is looking at: the fields below say which reference the actor is (Data/MwTooltip.h builds its label the same way
   it builds the label of an item). */
UCLASS()
class UMwActorColliderComponent : public UBoxComponent
{
	GENERATED_BODY()

public:
	// The reference of the actor: the key of its cell ("x,y" outside, its name inside) and its number.
	FString CellKey;
	FString Id;
	uint32 RefNum = 0;
	// The NPC_ or CREA record it points to (lower-cased), and the list a leveled reference named.
	FString BaseId;
	FString ListId;
	bool bCreature = false;

	// "npc 128968 of -2,-9 (buck)": what mw.look logs.
	FString Describe() const;
};
