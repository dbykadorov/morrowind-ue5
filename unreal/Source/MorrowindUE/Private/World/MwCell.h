#pragma once

#include "CoreMinimal.h"
#include "Data/MwCellDoc.h"
#include "Data/MwCellPlan.h"
#include "Data/MwLight.h"
#include "Data/MwParticleModel.h"
#include "GameFramework/Actor.h"
#include "MwCell.generated.h"

class UInstancedStaticMeshComponent;
class UBoxComponent;
class UMwActivatableComponent;
class UMwActorColliderComponent;
class UMwDoorComponent;
class UMwNpcComponent;
class UMwCreatureComponent;
class UMwCellParticles;
class UPointLightComponent;
class UPrimitiveComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
struct FMwActorBox;
struct FMwPlacedDoor;
struct FMwPlacedSwingDoor;
struct FMwPlacedLight;
struct FMwPlacedNpc;
struct FMwPlacedCreature;
struct FMwNpcModel;
struct FMwPlacedActivatable;
struct FMwFoamSegment;

// Which reference the collider of an actor belongs to (runtime step 22): the look ray says who it hit by these.
struct FMwActorRef
{
	FString Id;
	FString BaseId;
	FString ListId;	// the leveled creature list a creature reference named
	bool bCreature = false;
};

// One cell in the world: an instanced component per mesh, the terrain as a plain component, a point light per
// light, a component per door, a skeletal mesh component per person and per creature, and a box component per
// actor to walk against. Ticks only while it has flickering or pulsing lights.
UCLASS()
class AMwCell : public AActor
{
	GENERATED_BODY()

public:
	// Portion 4 of step 25: how many components the cell has built (see ComponentStamp below).
	uint32 GetComponentStamp() const { return ComponentStamp; }
	// Step 26 portion 2: how often the instances of the cell were hidden or shown (see InstanceStamp below).
	uint32 GetInstanceStamp() const { return InstanceStamp; }
	AMwCell();

	virtual void Destroyed() override;
	virtual void Tick(float DeltaSeconds) override;

	FIntPoint Grid = FIntPoint::ZeroValue;
	// The index file of an interior; empty for an island cell.
	FString InteriorFile;
	FVector PlacementOffset = FVector::ZeroVector;
	// The environment of an interior from its document; unset for an island cell.
	TOptional<FMwInteriorEnv> Environment;
	// "x,y" for an island cell, the file for an interior.
	FString CellKey() const { return InteriorFile.IsEmpty() ? FString::Printf(TEXT("%d,%d"), Grid.X, Grid.Y) : InteriorFile; }

	// A group with bCollision waits in PendingCollision for the body of its mesh; a group with bCastShadow off is
	// drawn but shadows nothing (the model of a light, which stands around its own light source).
	/* The instances of a record that a script disabled are not put in the group at all: the flag of the world
	   state is the truth (World::disable leaves RefData::mEnabled off, and a cell loaded after that does not draw
	   the reference), and `Enable` adds them back from the place the plan wrote (ApplyDisabled). */
	/* One instanced component of the cell: the mesh, its materials, the places of its references. bCollision is
	   off for the plants of a groundcover plugin (runtime step 38 G2d), bCastShadow is off for the model of a light
	   and for the grass when mw.grass.shadows is 0; bGroundcover gives the group the sway and the distance fade of
	   World/MwGroundcover.cpp. */
	UInstancedStaticMeshComponent* AddMeshGroup(UStaticMesh* Mesh, const TArray<UMaterialInterface*>& Materials, const TArray<FMwPlacedInstance>& Instances, bool bCollision, bool bCastShadow = true, bool bGroundcover = false, bool bCameraOnlyCollision = false);
	// The terrain is also the ground of the engine water: depth, shore, where the waves die down. It collides
	// (PendingCollision until its body is cooked).
	UStaticMeshComponent* AddTerrain(UStaticMesh* Mesh, const TArray<UMaterialInterface*>& Materials, const FTransform& Transform);
	/* Runtime step 37 W4: the shore foam of an exterior cell whose land crosses the water level - a thin band of quads
	   along the iso-line of the LAND grid, drawn by M_MW_ShoreFoam. No collision, no shadow, no navigation, and it is
	   not ground for the water. nullptr when the cell has no coast. */
	UStaticMeshComponent* AddShoreFoam(const TArray<FMwFoamSegment>& Segments, double WaterZCm, const FVector& Origin);
	// nullptr for a negative light: the engine cannot subtract light (FColor colour, Intensity <= 0 is off).
	UPointLightComponent* AddLight(const FMwPlacedLight& Placed);
	// The door mesh collides (a closed door is a wall; PendingCollision until its body is cooked) but ignores
	// ECC_Visibility: the box around it is what a look ray hits.
	UMwDoorComponent* AddDoor(UStaticMesh* Mesh, const TArray<UMaterialInterface*>& Materials, const FMwPlacedDoor& Placed,
		const FString& InCellKey);
	UMwDoorComponent* AddDoorComponent(UStaticMesh* Mesh, const TArray<UMaterialInterface*>& Materials, const FTransform& Transform,
		EComponentMobility::Type Mobility);
	// The door and its look box as components of its reference: Disable / Enable and the flag at build reach them.
	void RegisterDoorReference(UMwDoorComponent* Door);
	// A door without a teleport: the same component, movable, which opens when used (UMwDoorComponent::UseSwing).
	UMwDoorComponent* AddSwingDoor(UStaticMesh* Mesh, const TArray<UMaterialInterface*>& Materials, const FMwPlacedSwingDoor& Placed,
		const FString& InCellKey);
	// A person of the cell: the model built for it, at the place of its reference and scaled by its race. It is only
	// drawn (no collision until runtime step 15) and goes when the cell does. The model itself stays in the builder,
	// which keeps it while a cell uses it (UMwNpcBuilder::Release).
	UMwNpcComponent* AddNpc(const FMwPlacedNpc& Placed, const FMwNpcModel& Model, const FVector& Scale, const FString& Race, bool bFemale);
	// A creature of the cell (runtime step 15): the model of its CREA record, at the place and the turn of its
	// reference and scaled by that reference. A leveled reference brings the record it drew, and a pick that names a
	// NPC_ record comes through the person path above (bBuiltAsNpc). Like a person it is drawn and collides, and goes
	// when the cell does.
	UMwCreatureComponent* AddCreature(const FMwPlacedCreature& Placed, const FMwNpcModel& Model, const FVector& Scale,
		const FString& ListId, bool bBuiltAsNpc);
	// The collider of one actor (runtime step 15): the box Data/MwActorBox.h gives it, already scaled by the actor's
	// own scale, at the transform of the actor. It blocks the pawn's channel and nothing else, has no simulated body
	// and no physics asset, and turns with the actor only when its shape is a rotating box. Null for a zero box:
	// OpenMW keeps one for an actor whose mesh gives no box, and there is nothing to walk into.
	UBoxComponent* AddActorCollider(const FMwActorBox& Box, const FTransform& ActorTransform, const FMwActorRef& Ref,
		USkeletalMeshComponent* Visual);
	// A reference the player can activate (runtime step 22): its own mesh component with the key of its cell and the
	// number of its reference, and a child box that answers a look ray. The mesh collides when the record type does.
	UMwActivatableComponent* AddActivatable(UStaticMesh* Mesh, const TArray<UMaterialInterface*>& Materials,
		const FMwPlacedActivatable& Placed, const FString& InCellKey);
	/* The rule AddActivatable applies to decide whether the reference collides with the triangles of its cooked
	   mesh (bUsesMeshCollision): an ACTI that names a collision, with the collision cvar on, whose scaled mesh
	   bound is large enough to be architecture. The loader asks it before a cell is built (StepCell) to upgrade
	   the mesh key of such a reference to its collision variant. */
	static bool UsesActivatableMeshCollision(const UStaticMesh* Mesh, const FMwPlacedActivatable& Placed);

	/* Runtime step 31 portion 4b: the particle systems of the models this cell places (a candle, a torch, a fire,
		the smoke of a chimney, the steam of a volcano, the mist of a waterfall). One component of the cell holds them
		all: one instanced mesh per (texture, blend) of the cell, not one per reference, so a hundred flames of one
		interior rebuild one render state each frame. */
	void AddParticles(const TSharedPtr<const FMwParticleModel>& Model, const TArray<FMwPlacedInstance>& Instances,
		const TOptional<FMwInteriorEnv>& Interior);
	UMwCellParticles* GetParticles() const { return Particles; }

	/* Runtime step 24 portion 4: `Enable` and `Disable` of a script (mwscript_miscextensions.cpp:170-190 over
	   World::enable and World::disable of mwworld_worldimp.cpp:830-895, which set RefData::mEnabled). The cell
	   keeps the components of the references a script can name - the mesh of an activatable and its box, the
	   person, the creature, the box an actor walks against - under the base id of the reference, which is the
	   id a script writes. A disabled reference is hidden and stops colliding; enabling it puts back the
	   collision the component was built with. A cell built later honours the flag of the world state: the
	   builders below ask it and apply it as they register. */
	int32 ApplyDisabled(const FString& BaseId, bool bDisabled);
	bool IsReferenceDisabled(const FString& BaseId) const;
	// How many instances of shared geometry the flag of that record hides in this cell (step 25 portion 4).
	int32 NumHiddenInstances(const FString& BaseId) const;
	// The place of the first instance the flag hides here, in world units: the test walks the pawn through it.
	bool FirstHiddenInstance(const FString& BaseId, FVector& OutLocation) const;
	// The place of the first built instance of that record, in world units (the same question before the flag).
	bool FirstInstancePlace(const FString& BaseId, FVector& OutLocation) const;
	// The group that holds that instance: the component a sweep must be asked about.
	bool FirstInstanceComponent(const FString& BaseId, UPrimitiveComponent*& OutComp) const;
	/* Runtime step 25 portion 4c: the instance of that record standing at that place - the group and the index in
	   it. A script turns a reference of shared geometry (Rotate, SetAngle), and the only thing that stands for it
	   is one instance of a mesh group; the place is the one the cell record wrote for the reference. */
	bool FindInstanceAt(const FString& BaseId, const FVector& Location, UInstancedStaticMeshComponent*& OutGroup,
						int32& OutIndex) const;
	// One line per record whose instances the build left out (the loader calls it when the cell comes ready).
	void LogHiddenAtBuild() const;
	// Runtime step 38 G2i: how many groups of this cell are still shadow casters - the counter the loader writes to
	// the log instead of the yellow VSM overflow warning of the engine.
	int32 NumShadowCasters() const { return ShadowCasters.Num(); }
	int32 NumInstances() const;
	// The first group of the mesh (a mesh may have a colliding and a non-colliding group).
	UInstancedStaticMeshComponent* FindGroup(const UStaticMesh* Mesh) const;

	// Runtime step 20, portion 1: the shadow distance rule of the loader (mw.Shadow.Cells). A cell outside the ring
	// turns CastShadow off on every mesh of it that shadows, which takes those meshes out of the virtual shadow maps
	// altogether: the non-Nanite marking job queue of VSM is a compile-time 128 slots per thread group, it cannot be
	// raised from an ini, and a fly-over fills it with the cell-wide meshes of the ring (unreal/Config/DefaultEngine
	// .ini says what is shipped instead). Only a change touches a component, so the loader may call this every frame.
	void SetShadowsEnabled(bool bOn);
	bool ShadowsEnabled() const { return bShadowsEnabled; }

	// An actor stands on the ground the way World::adjustPosition of OpenMW puts it there when its cell becomes
	// active: from 20 units over its feet a trace goes down through a cell's height against the world (not the
	// actors, not the boxes of activatable references), and the actor stands on the first surface it meets. A
	// reference of Morrowind.esm often hangs a little over the floor; OpenMW's actors then also fall by gravity, which
	// ours do not. The loader grounds the queue when the cell and its loaded neighbours are solid (GroundActors).
	void QueueGrounding(USceneComponent* Actor, UBoxComponent* Collider);
	bool HasUngroundedActors() const { return Ungrounded.Num() > 0; }
	// Grounds every queued actor and empties the queue; the number of actors moved.
	int32 GroundActors();

	// Walkable: every component is in place (the loader set bComplete) and none waits for its collision body.
	bool IsSolid() const { return bComplete && PendingCollision.Num() == 0; }
	// Components that collide once the body of their mesh is cooked; until then NoCollision. The loader turns their
	// collision on (or drops them when the body failed) and empties the list.
	TArray<TWeakObjectPtr<UPrimitiveComponent>> PendingCollision;
	bool bComplete = false;

private:
	struct FUngrounded
	{
		TWeakObjectPtr<USceneComponent> Actor;
		TWeakObjectPtr<UBoxComponent> Collider;
	};
	TArray<FUngrounded> Ungrounded;

	struct FFlickeringLight
	{
		TWeakObjectPtr<UPointLightComponent> Light;
		float BaseIntensity = 0.f;
		double Start = 0.0; // LightTime when the light appeared
		MwLight::FFlicker Flicker;
	};

	TArray<FFlickeringLight> Flickering;
	// Seconds the cell has ticked: the flicker clock of its lights.
	double LightTime = 0.0;
	// The components the cell shadows with (a mesh group built with bCastShadow, the terrain, a door): the rule above
	// turns these off and on. The model of a light is built with bCastShadow off and is not in the list.
	TArray<TObjectPtr<UPrimitiveComponent>> ShadowCasters;
	bool bShadowsEnabled = true;

	// One component of a reference the dialogue scripts can name (see ApplyDisabled).
	struct FRefComponent
	{
		FString BaseId;
		TWeakObjectPtr<UPrimitiveComponent> Comp;
		// What the component collided with when the cell built it: what `Enable` gives back.
		ECollisionEnabled::Type Collision = ECollisionEnabled::QueryAndPhysics;
	};
	TArray<FRefComponent> RefComponents;
	void RegisterReferenceComponent(const FString& BaseId, UPrimitiveComponent* Comp);

	// The particle component of the cell, built the first time a model of particles is placed (portion 4b).
	TObjectPtr<UMwCellParticles> Particles;

	/* Portion 4 of step 25: how many components the cell has built. The loader keeps the references that name a
	   script - and the component each of them may move by - in a list it does not want to rebuild every frame;
	   a component built later (a door, a person, a collider) turns this number, and the list is made again. */
	uint32 ComponentStamp = 0;

	/* Runtime step 26 portion 2: the same number for the instances the flag of a record takes out of a mesh group
	   and gives back (ApplyDisabled). A hidden instance has no place in its group, so the reference that runs a
	   script has no instance to turn; `Enable` adds it back at the end of the group, and this number is what makes
	   the cached list of the script references read that new place again - without rebuilding the list of the
	   references themselves, which keeps their numbers (FMwScriptRefDesc::StableId) and so the locals and the
	   running script of every other reference of the cell. */
	uint32 InstanceStamp = 0;

	/* Runtime step 25 portion 4: the same for the instances of the shared models. A mesh group is one component
	   holding hundreds of instances, so a reference of it has no component to hide - what a `Disable` takes away
	   is one instance of that group, and what gives it back is `AddInstance`. The cell keeps, per group, the
	   record each of its instances was built from (an index into InstanceBaseIds, so a cell of a few thousand
	   instances pays four bytes an instance and not a string); the toggle walks the groups once and removes or
	   adds only the instances of that record, which is the cheap part of the choice: no group of another record
	   is touched, and nothing of the cell is rebuilt. */
	struct FInstanceGroup
	{
		TWeakObjectPtr<UInstancedStaticMeshComponent> Group;
		// One entry per instance of the group, in the order of the group.
		TArray<int32> Owners;
	};
	TArray<FInstanceGroup> InstanceGroups;
	// The lower-cased record ids of the instances, shared by the groups; "" for an instance with no record.
	TArray<FString> InstanceBaseIds;
	/* An instance the flag hides: the group it came from and its place in it, which is what `Enable` adds back.
	   An instance the build left out is kept here too, so `Enable` in a cell built after the Disable works. */
	struct FHiddenInstance
	{
		FString BaseId;
		TWeakObjectPtr<UInstancedStaticMeshComponent> Group;
		FTransform Transform;
	};
	TArray<FHiddenInstance> HiddenInstances;
	// How many instances the build of this cell left out, by record: one line each (LogHiddenAtBuild).
	TMap<FString, int32> HiddenAtBuild;
	// The id of that record in InstanceBaseIds, added when it is new.
	int32 BaseIdIndex(const FString& BaseId);
	// The group entry of that component, added when it is new.
	FInstanceGroup& InstanceGroupOf(UInstancedStaticMeshComponent* Group);
};

// The shadow policy (mw.Light.MaxShadowed): of the lights of all cells of the world, the Max nearest to From cast
// shadows (all for Max < 0), the rest do not. Returns how many cast shadows.
int32 MwApplyShadowPolicy(UWorld* World, const FVector& From, int32 Max);
// The policy's maximum: all lights with MegaLights on, else mw.Light.MaxShadowed.
int32 MwMaxShadowedLights();
// mw.Light.InteriorMegaLights: 1 (the default) lets the "unreal" look of an interior turn MegaLights on, 0 keeps
// the nearest mw.Light.MaxShadowed there too. Read when an interior environment is applied (MwInteriorEnvironment).
int32 MwInteriorMegaLights();
// Turns MegaLights (r.MegaLights.EnableForProject) on or off, and logs the change: an interior of the "unreal" look
// turns it on, the island and the openmw look turn it off. The engine reads the variable every frame (SceneView.cpp)
// and MegaLights shadows its lights by ray tracing, so this is the switch of the whole feature; a value typed in the
// console stays until the next cell changes the policy.
void MwSetMegaLights(bool bOn, const TCHAR* Reason);
