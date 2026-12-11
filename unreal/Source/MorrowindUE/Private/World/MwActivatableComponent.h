#pragma once

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Data/MwCellPlan.h"
#include "MwActivatableComponent.generated.h"

class UMwActivatableBoxComponent;

/* A reference of a cell the player can activate (runtime step 22, spec 4): an item, a container or an activator
   with a name. Such a reference is not an instance of a mesh group: it gets a component of its own, which knows
   the key of its cell and the number of its reference, so the look ray can say what it hit and the activation can
   ask the records and the state of the world about it (World/MwWorldState.h, Data/MwTooltip.h).

   The mesh has no collision body of its own - a body cooked for every reference costs about three megabytes each -
   and the box of the component is what the pawn walks into when the record type collides (Data/MwSceneRules.h: a
   CONT and an ACTI do, an item does not) and what a look ray hits, as it is for a door
   (World/MwDoorComponent.h). A reference the player has taken is not built at all, and taking it retires the
   component. */
UCLASS()
class UMwActivatableComponent : public UStaticMeshComponent
{
	GENERATED_BODY()

public:
	// The reference: the key of its cell ("x,y" outside, its name inside, MwLeveled::CellKey) and its number.
	FString CellKey;
	FString Id;		// the reference number as the document writes it
	uint32 RefNum = 0;
	// The record it points to (lower-cased) and the type of that record.
	FString BaseId;
	FString RecordType;
	EMwActivatable Kind = EMwActivatable::None;
	/* True for a large collision-enabled ACTI (the Rope Bridge and Akulakhan of the final chamber): the reference is
	   geometry, and its collision is the triangles of its cooked mesh, not the box below - the full mesh AABB of such
	   a reference walls off walkable architecture. The component waits in the cell's PendingCollision until the
	   loader cooks the body (MwWorldSubsystem::CookBody, StepCollision), and no box is built for it. */
	bool bUsesMeshCollision = false;

	UPROPERTY()
	TObjectPtr<UMwActivatableBoxComponent> Box = nullptr;

	// "<kind> <id> of <cell> (<base id>)": what mw.look logs.
	FString Describe() const;

	// The reference is gone from the world: the box of the look goes with the component. The box hangs on the cell
	// actor, so it does not go by itself.
	void Retire();
};

/* The box of an activatable reference (AMwCell::AddActivatable). It hangs on the cell actor and not on the
   component of the reference - a primitive attached to another primitive shares that one's body in the physics
   scene, and the mesh of a reference has no body at all, so a box under the mesh never reaches the scene - and
   its attach parent therefore does not say what it is. The box names its reference instead, which is what the
   look ray asks (Game/MwDoorLook.cpp); found with mw.goto and mw.look, 2026-10-21. */
UCLASS()
class UMwActivatableBoxComponent : public UBoxComponent
{
	GENERATED_BODY()

public:
	TWeakObjectPtr<UMwActivatableComponent> Activatable;
};
