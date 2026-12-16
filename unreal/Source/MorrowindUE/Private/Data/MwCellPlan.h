#pragma once

#include "CoreMinimal.h"
#include "Data/MwCellDoc.h"

struct FMwContent;

struct FMwPlacedLight
{
	FTransform Transform;
	FMwLightDesc Light; // radius in Morrowind units
	FString Id; // the reference number: with the cell key, seeds the flicker phase
	FString BaseId; // the LIGH record: its sound (runtime step 12)
};

struct FMwPlacedDoor
{
	FString MeshKey;
	FTransform Transform;
	FMwDoorDesc Door;
	FString BaseId; // the DOOR record: its sounds (runtime step 12)
	// The reference number as an integer (as in FMwPlacedActivatable): the authored-key gate of
	// World/MwDoorComponent.h looks the reference up with it.
	uint32 RefNum = 0;
};

// A door without a teleport: its own colliding component that opens around its Z axis (runtime step 10).
struct FMwPlacedSwingDoor { FString MeshKey; FTransform Transform; FString Id; FString BaseId; };

// What a reference of a cell is for the player (runtime step 22, spec 4): a thing he can activate, or geometry.
enum class EMwActivatable : uint8
{
	None,
	Item,
	Container,
	Activator,
};

// "item", "container", "activator", "": the kind in the log.
const TCHAR* MwActivatableName(EMwActivatable Kind);

/* Whether a reference of a cell is one the player can activate:
   - an item: its base id names a record of FMwContent::Items, which holds every carryable item record and only
     the LIGH records with the Carry flag (Data/MwContent.h), so a lamp without the flag stays geometry;
   - a container: a CONT reference;
   - an activator: an ACTI reference whose ACTI record has a name (activator.cpp: a nameless activator has no
     tool tip, so there is nothing to say and nothing to activate).
   A DOOR is not activatable here: it already has its own component (World/MwDoorComponent.h), and a NPC_ or CREA
   reference is an actor, not geometry. `Content` may be null - a plan built without the records - and then only
   the record type decides, which makes every ACTI activatable. */
EMwActivatable MwActivatableOf(const FString& RecordType, const FString& BaseId, const FMwContent* Content);

// The FRMR number of a reference: the id of a cell document is the number of the reference in decimal.
uint32 MwRefNumOf(const FString& Id);

// A reference the player can activate: instead of an instance of a mesh group it gets a component of its own,
// keyed by the key of its cell and the number of its reference (World/MwActivatableComponent.h).
struct FMwPlacedActivatable
{
	FString MeshKey;
	FTransform Transform;
	// The reference number as the document writes it, and the same number as an integer.
	FString Id;
	uint32 RefNum = 0;
	FString BaseId;     // the record it points to, lower-cased
	FString RecordType; // "CONT", "ACTI", "WEAP", "MISC", the LIGH of a carryable light, ...
	EMwActivatable Kind = EMwActivatable::None;
	// The rule of Data/MwSceneRules.h: a CONT and an ACTI are things the player walks into - the box of the
	// component blocks him, not a collision body of the mesh, which would cost one body per reference - and an
	// item is not.
	bool bCollision = false;
	// False for the model of a carryable light: it stands around its own light source and must not shadow it
	// (the rule of the third group of the plan, Data/MwCellPlan.h).
	bool bCastShadow = true;
};

/* One instance of a mesh group: its place, and the record the reference pointed at, lower-cased (empty when the
   reference named no record). Runtime step 25 portion 4: `Disable` names a record, and the instances of that
   record are scattered through the groups of the shared models - without the id here the group is a wall of
   transforms with no name and one instance of shared geometry cannot be taken away. */
struct FMwPlacedInstance
{
	FTransform Transform;
	FString BaseId;
};

// A person who stands in the cell (runtime step 14): the NPC_ reference with its place, not its model. The model is
// known only when the records are read: the NPC is built from the body parts of its race and sex (Data/MwBodies.h),
// so the plan carries the reference scale and the loader multiplies it by the scale of the race (MwBodies::NpcScale).
struct FMwPlacedNpc
{
	FString Id;      // the reference number, as in the document
	FString BaseId;  // the NPC_ record it points to, lower-cased
	FTransform Transform; // position and rotation of the reference, scale 1.0
	double RefScale = 1.0;
};

// A creature of the cell (runtime step 15): the CREA or LEVC reference with its place, not its model. A reference
// of a leveled list names the list, so the plan cannot know what stands there: the loader asks Data/MwLeveled.h,
// which answers with a CREA record, a NPC_ record (the cattle of the vampire lairs) or nothing at all. The model
// comes from the record, and the reference scale is kept apart from it as it is for a person.
struct FMwPlacedCreature
{
	FString Id;      // the reference number, as in the document
	FString BaseId;  // the CREA or LEVC record it points to, lower-cased
	FTransform Transform; // position and rotation of the reference, scale 1.0
	double RefScale = 1.0;
};

// What a cell puts into the world: instances grouped by GLB key and by the collision rule (MwHasCollision), the
// terrain, lights, doors, swing doors, the people of the cell, what was left out and why. A model may be in both
// groups through different record types.
// Doors are not in the mesh groups: each door is its own component and collides. Placed counts the instances of
// both groups and swing doors.
struct FMwCellPlan
{
	FIntPoint Grid = FIntPoint::ZeroValue; // zero in an interior
	TMap<FString, TArray<FMwPlacedInstance>> Meshes; // collide when walking
	TMap<FString, TArray<FMwPlacedInstance>> MeshesNoCollision;
	// The models of the cell's lights (a candle, a lantern, a brazier: a LIGH reference with a model). The light of
	// the record stands inside its own model, so the model would shadow the light it belongs to (the step 4 probe:
	// under MegaLights the candles came out darker). Such a model never collides anyway - MwHasCollision gives
	// collision to STAT, DOOR, ACTI and CONT only - so it goes to a group of its own, drawn without shadows.
	TMap<FString, TArray<FMwPlacedInstance>> MeshesNoShadow;
	/* Runtime step 38 G2d: the references of a groundcover plugin (Remiros' Groundcover, config/mods.cfg
	`groundcover=`). One instanced component per mesh and per cell, no collision, no shadow, faded with the
	distance (World/MwGroundcover.cpp). A classic run loads no such plugin, so this map stays empty there. */
	TMap<FString, TArray<FMwPlacedInstance>> MeshesGroundcover;
	FString TerrainKey;
	FTransform TerrainTransform;
	TArray<FMwPlacedLight> Lights;
	TArray<FMwPlacedDoor> Doors;
	TArray<FMwPlacedSwingDoor> SwingDoors;
	// The references the player can activate (runtime step 22): items, containers and named activators. They are
	// in Placed like the instances they used to be, but each gets its own component.
	TArray<FMwPlacedActivatable> Activatables;
	// The people of the cell, from the npcs of the document: neither instances nor Placed, they get a component of
	// their own once their model is built (World/MwNpcBuilder.h).
	TArray<FMwPlacedNpc> Npcs;
	// The creatures of the cell, from its creatures array: the same, through the same queue (runtime step 15).
	TArray<FMwPlacedCreature> Creatures;
	TOptional<FMwInteriorEnv> Interior;
	TMap<FString, int32> Skipped;
	int32 Placed = 0;
};

FMwCellPlan MwPlanCell(const FMwCellDoc& Doc, const TSet<FString>& SkipKeys, const TSet<FString>& NoCollisionKeys,
					   const FMwContent* Content = nullptr, FVector WorldOffset = FVector::ZeroVector);

/* The activatable references of a plan that are still to build: the ones `IsTaken` answers true for are left out,
   because a reference the player has taken is not built at all when its cell loads again (spec 4 of step 22 and
   World/MwWorldState.h). Returns how many were left out; `Out` gets the ones to build. */
int32 MwActivatablesToBuild(const FMwCellPlan& Plan, TFunctionRef<bool(const FMwPlacedActivatable&)> IsTaken,
							TArray<FMwPlacedActivatable>& Out);
