#pragma once

#include "CoreMinimal.h"
#include "Build/MwMaterialLibrary.h"
#include "Build/MwSkeletalMeshBuilder.h"
#include "Data/MwActorBox.h"
#include "Data/MwAnimSource.h"
#include "Data/MwBodies.h"
#include "Data/MwEquipment.h"
#include "Data/MwMaterialDesc.h"
#include "Data/MwNifSkinned.h"
#include "Data/MwTextureSource.h"
#include "HAL/CriticalSection.h"
#include "Tasks/Task.h"
#include "UObject/WeakObjectPtr.h"
#include "MwNpcBuilder.generated.h"

class FMwDataFiles;
class UMaterialInterface;
class USkeletalMesh;
class UTexture2D;
struct FMwEsmBodyPart;
struct FMwEsmNpc;
struct FMwEsmRace;
struct FMwNif;

// One built actor model: the skinned mesh of one set of body parts on one skeleton (a person), or the skinned mesh
// of the one NIF of a creature, and the material of every section. Every actor whose model is the same shares it,
// so it is drawn once per actor (design 2026-10-16 1a, and runtime step 15 for creatures, where one model stands
// for many references).
struct FMwNpcModel
{
	// "skeleton + the parts of it": the key of the cache, lower case. For a creature the key of its model (Data/MwNpcBuilder.h).
	FString Key;
	// The NIF the parts are skinned to (Data/MwBodies.h), and what was placed on it. For a creature its own model.
	FString Skeleton;
	int32 Parts = 0;
	int32 Bones = 0;
	int32 Sections = 0;
	// The sections the skinned data had before the shapes of one material were joined into them (runtime step 18).
	int32 SectionsFrom = 0;
	int32 Vertices = 0;
	// A creature model is its own skeleton and has no parts (MwNifToSkinned).
	bool bCreature = false;
	// The ms of the build, phase by phase (all zero for a model the cache gave). The skinned data is timed on the
	// worker that placed the parts, the rest on the game thread.
	double SkinMs = 0.0;
	double MeshMs = 0.0;
	double MaterialMs = 0.0;
	TObjectPtr<USkeletalMesh> Mesh = nullptr;
	TArray<TObjectPtr<UMaterialInterface>> Materials;
	// What the person was dressed with (runtime step 19): "slot=id" of every worn item and "type=body" of every
	// part the model draws, for mw.npcs and mw.npc_shot. Empty for a creature.
	FString Worn;
	FString PartList;
	// The KF of the model and the bones of the mesh it drives (runtime step 17): one per model, shared by every
	// actor of it, and null when Data Files has no KF of the model or the world does not ask for the idle.
	TSharedPtr<FMwAnimSource> Anim;
	FMwAnimBinding AnimBinding;
	// The collision box of the actor this model draws (Data/MwActorBox.h): the NiBoxBV of the NIF the mesh was built
	// from - the skeleton of a person, the model of a creature - in the units and axes of the model, unscaled.
	FMwActorBox ActorBox;
	// What the model draws with and what it was built from, by key: the textures of its slots, the material
	// instances of its sections and the NIF paths of its skeleton and parts. The builder drops what no model names
	// any more, so a cell that goes takes its clothes with it (runtime step 19, portion 6).
	TArray<FString> TextureKeys;
	TArray<FString> InstanceKeys;
	TArray<FString> NifPaths;
};

// The NIFs the people are built from, read and parsed once by path. Shared with the worker that places the parts:
// the lock is what lets that worker read the files while the game thread only counts them.
struct FMwNpcNifs
{
	// The NIF of a Data Files path, parsed when it is new. Bad files are remembered, so they are not read again.
	const FMwNif* Get(const FString& Path, const TSharedPtr<const FMwDataFiles>& Files, FString& Error);
	int32 NumParsed() const;
	// The bytes of the files those NIFs were read from: what the parsed ones cost the process, to the order of
	// magnitude (the parsed arrays are of the same size as the file), for the memory line of the loader.
	int64 ParsedBytes() const;
	// How many NIFs failed to read, for the log.
	int32 NumBad() const;
	// The NIFs no model of the builder names are dropped: a person whose cell is gone stops holding the clothes it
	// was built from. Only called when no worker skins, because a worker holds raw pointers into this cache.
	void Sweep(const TSet<FString>& Live);

	mutable FCriticalSection Lock;
	TMap<FString, TSharedPtr<FMwNif>> Parsed;
	TMap<FString, FString> Bad;
	// What every parsed NIF has cost, and the sum of it: only written under Lock.
	TMap<FString, int64> ParsedSizes;
	int64 ParsedFileBytes = 0;
};

// A model that is not ready yet: one build going through its phases, one phase per frame at most, so that no frame
// carries more than a few ms of NPC work on either thread (the hitches of the first step 14 runs). Behind a loading
// screen the phases are not limited per frame: there the wait for them is what makes a load slow.
struct FMwNpcBuild
{
	// What the build has and what it still waits for.
	enum class EPhase : uint8
	{
		Queued,    // waiting for the worker that reads the NIFs and places the parts
		Skinning,  // on that worker: the task runs, the game thread does nothing for it
		Mesh,      // the skinned data is here; the skeletal mesh and its render resources are not
		Materials, // the mesh is built; the textures of the slots are read or the instances are not
		Done,      // the model is in the cache of the builder
		Failed,    // no model will come: the builder remembers the reason by key
	};
	EPhase Phase = EPhase::Queued;
	// The NPC this was asked for (for the log) and everything the build reads, named by the key.
	FString NpcId;
	FString Key;
	FString Skeleton;
	TArray<MwBodies::FPart> Parts;
	// What the person wears and what it draws, and the part types an item hides: the three lists the model keeps
	// for the log (FMwNpcModel, runtime step 19).
	FString Worn;
	TArray<FString> PartList;
	TArray<FString> Hidden;
	// The KF files that animate the model, in the order npcanimation.cpp adds its sources (Data/MwAnimSource.h).
	TArray<FString> AnimFiles;
	// A creature build: one NIF, its own skeleton, no parts (MwNifToSkinned).
	bool bCreature = false;
	// What the mesh is built in (the world of the loader).
	TWeakObjectPtr<UObject> Outer;
	// The skinned data of phase Skinning, the slots its sections name, and the textures those slots need.
	FMwSkinnedMesh Skinned;
	TMap<FName, FMwSlotDesc> Slots;
	TSet<FString> TextureKeys;
	// The KF of the model, read by the same worker as the NIFs (runtime step 17).
	TSharedPtr<FMwAnimSource> Anim;
	FMwAnimBinding AnimBinding;
	int32 PartsPlaced = 0;
	// The collision box of the NIF the mesh is built from, read by the same worker (Data/MwActorBox.h).
	FMwActorBox ActorBox;
	// The model once its mesh is built, waiting for its materials.
	TSharedPtr<FMwNpcModel> Model;
	// The ms the worker spent on the parts.
	double SkinMs = 0.0;
};

// The actors of the cells, built in the game (runtime step 14, the way mw.actor_probe chose in step 13; runtime
// step 15 adds the creatures): the parts the NPC wears (runtime step 19: Data/MwEquipment.h DressNpc over the
// inventory of the NPC_ record, the clothes and armour replacing the parts of the race by slot and the parts an item
// hides not drawn; MwBodies::NpcParts alone for a person with nothing to wear) placed on its skeleton
// (MwPartsToSkinned), or the one NIF of a CREA record skinned as its own skeleton (MwNifToSkinned), each turned
// into a USkeletalMesh (FMwSkeletalMeshBuilder) with the materials of the probe. The NIFs it reads are read and
// parsed once and kept by path, the models while a cell uses one - and a creature model is shared by every
// reference that names it, which is most of them.
//
// A whole build costs 5-18 ms and puts work on the render thread as well (the render resources of the mesh, the
// instances, the textures), which is what hitches a frame when it all happens at once. So a build is asked for by
// key and finished by Step, one phase per frame: the skinned data on a worker (it only reads parsed NIFs), one
// skeletal mesh per frame, one texture per frame, and the material instances up to the budget. The loader shows a
// person when its model is ready. Those limits are for play, when cells stream in around the pawn: behind a loading
// screen (a travel to an interior, the start of a map) the same Step is called without them, because one frame per
// phase of every actor costs a heavy interior a whole second. Nothing here crashes: a missing record, a missing NIF
// or a part that will not place is a logged failure.
UCLASS()
class UMwNpcBuilder : public UObject
{
	GENERATED_BODY()

public:
	// One part of a build with the name to log when it cannot be placed.
	struct FPartEntry
	{
		FMwSkinnedPart Part;
		FString Name;
	};

	// What the worker that skins returns: the parts placed and what they need, or why they were not.
	struct FSkinnedResult
	{
		FMwSkinnedMesh Skinned;
		TMap<FName, FMwSlotDesc> Slots;
		TSet<FString> TextureKeys;
		// The KF of the model and its bones on the mesh, read and matched by the worker (runtime step 17).
		TSharedPtr<FMwAnimSource> Anim;
		FMwAnimBinding AnimBinding;
		int32 PartsPlaced = 0;
		double Ms = 0.0;
		FString Error;
		// The box of the NIF the mesh was built from, read on the worker while that NIF is at hand.
		FMwActorBox ActorBox;
	};

	// The Data Files the parts come from; the material library is the builder's own, as the probe's is.
	// CacheRoot: the cache folder whose materials/ holds the normal maps of the remaster (runtime step 33 M3b).
	bool Initialize(TSharedPtr<const FMwDataFiles> InFiles, FString& Error, const FString& InCacheRoot = FString());

	// The key of the model an NPC_ record is built from: its skeleton and the parts it wears. No file is read, so
	// the loader can ask about a person every frame for the price of the record lookup. `Dress` is what that
	// reference wears (Data/MwEquipment.h DressNpc): the worn parts are part of the key, so two people of one race
	// do not share a mesh when one of them has a shirt and the other has none.
	FString KeyOf(const FMwEsmNpc& Npc, const FMwEsmRace* Race, TConstArrayView<FMwEsmBodyPart> Bodies,
				const MwEquipment::FDress& Dress) const;

	// The NIF of a creature record, as Data Files names it: the model of the record under meshes/, with its suffix
	// changed to .nif (the same path the static meshes of the cells are read from).
	static FString CreatureModelOf(const FString& RecordModel);
	// The key of the model of a creature: its model and the KF layers that animate it, for a creature NIF is its
	// own skeleton and carries its shapes, while a Bipedal record is animated by the base KF as well
	// (Data/MwAnimSource.h). Prefixed, so a creature whose model is also the MODL of a NPC_ record does not share
	// that person's key.
	static FString CreatureKeyOf(const FString& RecordModel, bool bBipedal);

	// Start (or join) the build of that model; the key it is known by. The model comes when Step has finished it.
	// `Dress` names the parts to place: what the reference wears, the skin of its race wherever nothing is worn.
	FString Request(const FMwEsmNpc& Npc, const FMwEsmRace* Race, TConstArrayView<FMwEsmBodyPart> Bodies,
		const MwEquipment::FDress& Dress, UObject* Outer);
	// The same for a creature: its model is its own skeleton, so the build reads one NIF and places nothing on it.
	// bBipedal is the flag of the CREA record, which decides whether the base KF is a layer of it too.
	FString RequestCreature(const FString& RecordModel, bool bBipedal, UObject* Outer);

	// The model of a key, null while it is not ready. A key whose build failed stays null: Failed says so, with why.
	const FMwNpcModel* Find(const FString& Key) const;
	bool Failed(const FString& Key, FString& Why) const;
	// Whether this key is queued, skinning, or waiting for its mesh or its materials.
	bool IsBuilding(const FString& Key) const;

	// What one Step put on the two threads: counted for the hitch line, where the render thread of a frame that
	// hitched is named next to the work that caused it.
	struct FStepInfo
	{
		int32 Meshes = 0;	// skeletal meshes built: each is a set of render resources
		int32 Textures = 0;	// engine textures built
		int32 Materials = 0;	// material instances the sections of a model were given
	};

	// One frame of build work, never past BudgetMs of game-thread time: at most MaxSkinning skinned-data tasks put on
	// workers, the results of those that finished taken, at most MaxMeshes skeletal meshes built, at most MaxTextures
	// textures built, and the instances up to the budget. A limit of 0 or less means no limit: the loop then runs
	// while the budget lasts, which is what a blocking load behind a loading screen uses (UMwWorldSubsystem::Pump).
	// During play the limits are 1 and 1 and one worker, so no frame carries more than a few ms of NPC work.
	// The ms the game thread spent.
	double Step(double BudgetMs, FStepInfo& Out, int32 MaxMeshes = 1, int32 MaxTextures = 1, int32 MaxSkinning = 1);

	// A model no cell uses any more: gone, its mesh with it (the components that used it are destroyed), and so are
	// the textures, the material instances and the NIFs no other model names.
	void Release(const FString& Key);
	// The models none of these keys is used by are gone (the sweep of the loader).
	void Sweep(const TSet<FString>& Live);
	// A build none of the loaded cells waits for any more is dropped: its person went with its cell.
	void SweepBuilds(const TSet<FString>& Live);

	int32 NumModels() const { return Models.Num(); }
	// The NIFs read and parsed so far, for the log.
	int32 NumNifs() const;
	// What the builder holds at the moment: for the live line of the loader (mw.stats, mw.fly), which is where a
	// step that costs memory is told from one that does not (runtime step 19, portion 5).
	int32 NumTexturesHeld() const { return Textures.Num(); }
	int32 NumMaterialsHeld() const { return Materials.Num(); }
	int32 NumMeshesHeld() const { return Meshes.Num(); }
	int32 NumBuildsHeld() const { return Builds.Num(); }
	int32 NumSkinTasksHeld() const { return SkinTasks.Num(); }
	int32 NumTextureTasksHeld() const { return TextureTasks.Num(); }
	int32 NumFailedKeys() const { return FailedByKey.Num(); }
	// Runtime step 39 S4b: every material the builder keeps, for the orphan report of the loader.
	void CollectHeld(TSet<UObject*>& Out) const
	{
		Library.CollectHeld(Out);
		for (const TObjectPtr<UMaterialInterface>& Material : Materials)
		{
			Out.Add(Material);
		}
	}
	// The bytes of the platform data of the textures it keeps (mips included): what they cost the process besides
	// the RHI texture made of them.
	int64 TextureBytes() const;
	// The vertices of the models it keeps: what their meshes hold besides the UObject themselves.
	int32 ModelVertices() const;
	// "npc_models=3 npc_tex=12 npc_tex_mb=4 npc_mats=9 npc_meshes=3 npc_verts=12000 npc_nifs=20 npc_nif_mb=30 npc_builds=1"
	FString LiveString() const;

	// The parts of an NPC placed on its skeleton: the whole set at once, and when that fails every part on its own,
	// the ones that fail named and left out, the rest placed again. 0 when none of them can be placed.
	static int32 PlaceParts(const FMwNif& Skeleton, TConstArrayView<FPartEntry> Entries, FMwSkinnedMesh& Out,
		TMap<FName, FMwSlotDesc>& Slots, FString& Error);

private:
	// The material of one slot: the texture already built for it and an instance of this library, else the neutral
	// material. Textures are built by BuildOneTexture, never here. OutKey names the instance the slot was given
	// (empty for the neutral material), so a model can say what it draws with.
	UMaterialInterface* MaterialFor(const FMwSlotDesc& Desc, FString& OutKey);
	// What a model holds by key: counted when it is added, dropped when it is released and no other model names it
	// (runtime step 19, portion 6: the textures, instances and NIFs of a cell used to stay forever).
	void UseKeys(const TSharedPtr<FMwNpcModel>& Model);
	void ReleaseKeys(const TSharedPtr<FMwNpcModel>& Model);
	// The materials of the models that are still there: the array is what keeps them out of the collector, so it is
	// rebuilt when a model goes.
	void RebuildMaterials();
	// The NIFs no model is built from any more, dropped when no worker skins (a worker holds raw pointers into the
	// parsed cache).
	void SweepNifs();
	// The phases of Step: each does at most one thing, and says whether it did it.
	bool StartSkinning(int32 MaxInFlight);
	// The skinned data of the tasks that finished: moved to their builds, which go to phase Mesh.
	void FinishSkinning();
	bool BuildOneTexture(FStepInfo& Info);
	bool BuildOneMesh(FStepInfo& Info);
	// The build of a task that is on a worker: out of the list of them (its worker keeps its own copies and finishes
	// harmlessly).
	void DropSkinTask(const FMwNpcBuild* Build);
	// The instances of one build, when its textures are all resolved. False while one is still read.
	bool FinishMaterials(const TSharedPtr<FMwNpcBuild>& Build, FStepInfo& Info);
	// The worker that reads and decodes one texture of a build, when nothing else will bring it: no task starts for a
	// key already in Textures, FailedTextures or TextureTasks. Called when the skinned data arrives and again by
	// FinishMaterials for a key that went with a released model while the build waited (runtime step 19, portion 7).
	void StartTextureTask(const TSharedPtr<FMwNpcBuild>& Build, const FString& Key);
	// The builds whose materials can be set, up to BudgetMs.
	void FinishMaterialsPass(double BudgetMs, FStepInfo& Info);
	// A build that failed: logged, remembered by key, and out of the queue.
	void Fail(const TSharedPtr<FMwNpcBuild>& Build, const FString& Why);

	TSharedPtr<const FMwDataFiles> Files;
	FString CacheRoot;
	FMwMaterialLibrary Library;
	// The parsed NIFs, shared with the worker that skins.
	TSharedPtr<FMwNpcNifs> Nifs;
	TMap<FString, TSharedPtr<FMwNpcModel>> Models;
	// The builds that are not ready, in the order they were asked for, and the same by key: a person whose parts
	// another person already asked for joins that build instead of starting a second one.
	TArray<TSharedPtr<FMwNpcBuild>> Builds;
	TMap<FString, TSharedPtr<FMwNpcBuild>> BuildsByKey;
	// What the key of a failed build gets: no build is started for it again while the model is not asked for.
	TMap<FString, FString> FailedByKey;
	// The builds whose skinned data is on workers: one at a time during play (it is the only reader of the NIF cache
	// besides the game thread, and one per frame keeps the frames even), several while a blocking load runs behind a
	// loading screen. The cache is read under its own lock, so the workers do not race.
	struct FSkinTask
	{
		TSharedPtr<FMwNpcBuild> Build;
		UE::Tasks::TTask<TSharedPtr<FSkinnedResult>> Task;
	};
	TArray<FSkinTask> SkinTasks;
	// Textures by key: read and decoded on a worker, made into an engine texture one per frame, and the ones that
	// were not found.
	// With the materials of the remaster the task builds the normal map of the texture too (runtime step 33 M3c).
	struct FNpcTexture
	{
		FMwLoadedTexture Loaded;
		FMwImage Normal;
		TArray<FMwCompressedMip> NormalBc5;
	};
	TMap<FString, UE::Tasks::TTask<TSharedPtr<FNpcTexture>>> TextureTasks;
	TSet<FString> FailedTextures;
	// What a skeletal mesh has cost on the game thread lately, and how many frames no mesh was built: a build must
	// not start when the rest of the budget cannot cover it, but it must not be starved either.
	double LastMeshMs = 0.0;
	int32 MeshStarved = 0;
	// How many models name every texture, instance and NIF: the maps above hold them while the count is not 0.
	TMap<FString, int32> TextureUsers;
	TMap<FString, int32> InstanceUsers;
	TMap<FString, int32> NifUsers;
	// What the collector sees: the model structs only point at the same objects.
	UPROPERTY()
	TArray<TObjectPtr<USkeletalMesh>> Meshes;
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInterface>> Materials;
	UPROPERTY()
	TMap<FString, TObjectPtr<UTexture2D>> Textures;
	// The normal maps of those textures (runtime step 33 M3c), by the same key.
	UPROPERTY()
	TMap<FString, TObjectPtr<UTexture2D>> NormalTextures;
	// The alpha statistics of those textures, so a texture built again keeps the instance it was given.
	TMap<FString, FMwTextureInfo> TextureInfos;
};
