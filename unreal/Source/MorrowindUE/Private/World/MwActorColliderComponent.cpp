// The class of the collider of an actor: everything is in the header, the cell fills it in
// (AMwCell::AddActorCollider).
#include "World/MwActorColliderComponent.h"

FString UMwActorColliderComponent::Describe() const
{
	return FString::Printf(TEXT("%s %s of %s (%s)"), bCreature ? TEXT("creature") : TEXT("npc"), *Id, *CellKey, *BaseId);
}
