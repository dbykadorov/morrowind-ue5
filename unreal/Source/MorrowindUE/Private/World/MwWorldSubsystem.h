#pragma once

#include "CoreMinimal.h"
#include "Build/MwMaterialLibrary.h"
#include "Data/MwCachePaths.h"
#include "Data/MwCellPlan.h"
#include "Data/MwContent.h"
#include "Data/MwEsmParse.h"
#include "Data/MwDataFiles.h"
#include "Data/MwTextureSource.h"
#include "Data/MwGlb.h"
#include "Data/MwParticleModel.h"
#include "Data/MwImage.h"
#include "Data/MwMaterialDesc.h"
#include "Subsystems/WorldSubsystem.h"
#include "Tasks/Task.h"
#include "World/MwScriptWorld.h"
#include "World/MwSuspendedActor.h"
#include "MwWorldSubsystem.generated.h"

class AMwCell;
class UMwNpcBuilder;
class UStaticMesh;
class UTexture2D;
struct FMwLookTarget;

DECLARE_MULTICAST_DELEGATE_OneParam(FOnMwCellReady, AMwCell*);

struct FMwLoadStats
{
	int32 CellsReady = 0;
	int32 CellsFailed = 0;
	int32 Placed = 0;
	int32 Meshes = 0;
	int32 MeshesFailed = 0;
	int32 Textures = 0;
	int32 TexturesFailed = 0;
	// Textures from Data Files: block-compressed as stored, BGRA, and DDS turned into BGRA (incomplete mip chain).
	int32 TexturesBc = 0;
	int32 TexturesRgba = 0;
	int32 TexturesUnpacked = 0;
	// Normal maps of the remaster (runtime step 33 M3b): read from the disk cache, or built (and written to it).
	int32 NormalsCached = 0;
	int32 NormalsBuilt = 0;
	// Height maps of the parallax (runtime step 34): read from <cache>/materials/bc4 or built from the PNG of ph.
	int32 HeightsCached = 0;
	int32 HeightsBuilt = 0;
	int32 MeshesNif = 0; // meshes built from NIFs of Data Files
	int32 TerrainBuilt = 0; // terrains built from LAND records
	int32 Instances = 0;
	int32 NeutralSlots = 0;
	int32 DroppedRefs = 0;
	int32 Lights = 0;
	int32 Doors = 0;
	int32 SwingDoors = 0; // doors without a teleport: their own opening components
	// Runtime step 22: the references the player can activate, built as components of their own, and the ones that
	// were left out because the state of the world says they are taken (World/MwWorldState.h).
	int32 Activatables = 0;
	int32 ActivatablesTaken = 0;
	int32 DroppedDoors = 0; // doors whose mesh failed; not part of Placed / DroppedRefs
	int32 CellsUnloaded = 0;
	int32 CellsCancelled = 0;
	// Runtime step 14: the people of the loaded cells, how many stand in the world, how many failed, and the ms
	// their meshes took (a model shared by several NPCs is built once and counted once). The build is split into
	// phases, so its ms are the ms of the queue steps, not of one call; npc_show_ms is the component work.
	int32 Npcs = 0;
	int32 NpcsBuilt = 0;
	int32 NpcsFailed = 0;
	double NpcBuildMs = 0.0;
	double NpcShowMs = 0.0;
	// Runtime step 15: the creatures of the loaded cells (a CREA reference and a leveled one alike), how many stand
	// in the world, how many failed, and how many leveled references drew nothing. Their models go through the same
	// queue as the people, so npc_build_ms and npc_show_ms count them too.
	int32 Creatures = 0;
	int32 CreaturesBuilt = 0;
	int32 CreaturesFailed = 0;
	int32 LeveledNone = 0;
	TMap<FString, int32> Skipped;
	// Wall time while at least one collision body was cooking, ms.
	double CollisionMs = 0.0;
	int32 SolidCellsTotal = 0; // cells that became solid (AMwCell::IsSolid), unloaded ones included
	int32 SolidCellsLoaded = 0; // loaded cells that are solid, counted when the summary is written
	// The longest single step that turned collision on (SetCollisionEnabled of one component), ms.
	double CollisionStepMaxMs = 0.0;
	int32 CpuMeshes = 0; // meshes built with a CPU copy of their triangles (needed for a collision body)
	int32 CollisionFailed = 0; // meshes whose collision body did not cook; their cells are solid without them
	double GameThreadMs = 0.0;
	double WallMs = 0.0;

	FString ToString() const;
};

// Builds cells of the pipeline cache into the world: reading and parsing on worker threads,
// engine objects on the game thread within a budget per frame. Collision bodies are cooked once per mesh on worker
// threads (UBodySetup::CreatePhysicsMeshesAsync); a cell is solid once every colliding component has its body.
UCLASS()
class UMwWorldSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// InNoCollisionKeys: the scene's no_collision_models (MwHasCollision).
	void SetTerrainCells(const TSet<FIntPoint>& InCells) { TerrainCells = InCells; }
	bool Configure(const FMwCachePaths& InPaths, const TSet<FString>& InSkipKeys, const TSet<FString>& InNoCollisionKeys, FString& Error, TSharedPtr<const FMwContent> Content = nullptr);
	// With cells from the ESM: the scene index's interior names by file (FMwCellIndex::InteriorFiles is name -> file).
	void SetInteriorNames(const TMap<FString, FString>& InteriorFiles);
	/* The NAME a dialogue condition compares for a cell key (runtime step 28 portion 8): World::getCellName of
	   mwworld_worldimp.cpp:680-691. An exterior keeps its "x,y" key, an interior built from the scene is keyed by
	   its cell FILE (AMwCell::CellKey of World/MwCell.h:63), and the ANAM cell of an INFO is a name, so a
	   conversation has to be opened with the name this table gives for that file. Only the dialogue context uses it:
	   FindActor, the activatables and the script locals keep the key. */
	FString DialogueCellName(const FString& CellKey) const;
	TOptional<FString> OneWorldDialoguePlayerCell() const;
	// Textures from Data Files instead of the cache PNGs (shared, read only). The people of the cells are built from
	// the NIFs of the same files, so this is also what lets the NPC builder work.
	void SetDataFiles(TSharedPtr<const FMwDataFiles> InDataFiles);
	/* Runtime step 35 P3c: one model read synchronously for the distant statics beyond the ring
	   (World/MwDistantLandActor.cpp), in the order LaunchMesh works: the NIF of Data Files through MwParseNif and
	   MwNifToMesh when the meshes come from Data Files and the key is not a terrain one, else the GLB of the cache at
	   Paths.MeshPath with its material description at Paths.MaterialDescPath. Safe from worker threads: it reads only
	   the shared const DataFiles, Paths and Content and makes no UObject. Out and OutSlots are written only on success;
	   false means the model is missing or does not parse (the caller draws nothing for it). */
	bool LoadMeshForDistant(const FString& GlbKey, FMwGlbMesh& Out, TMap<FName, FMwSlotDesc>& OutSlots) const;
	void RequestCell(FIntPoint Grid);
	// An interior by its index file (relative to cells/). Not part of the ring: LoadedOrPending and UnloadCell
	// do not see it; destroying its actor forgets it.
	void RequestInterior(const FString& File, FVector WorldOffset = FVector::ZeroVector);
	void SetOneWorldInterior(const FString& ActiveFile);
	void DiscardInterior(const FString& File);
	AMwCell* FindInterior(const FString& File) const;
	bool IsIdle() const;
	// 0..1: the share of the cells asked for whose actor is solid (the bar of the loading screen).
	float LoadProgress() const;
	void SetStartupMode(bool bStartup) { bStartupMode = bStartup; }
	// One frame's worth of game-thread work; at least one item even over budget.
	void Pump(double BudgetMs);
	AMwCell* FindCell(FIntPoint Grid) const;
	/* Runtime step 24 portion 4: `Enable` and `Disable` of a result script over the cells that are built. Hides
	   or shows every component of a reference of that base id in every loaded cell and returns how many it
	   touched; a cell built later honours the flag of the world state itself (AMwCell::RegisterReferenceComponent). */
	int32 ApplyDisabled(const FString& BaseId, bool bDisabled);
	/* Runtime step 25 portion 4: the same over the instances of the shared models. A reference built as an
	   instance of a mesh group has no component to hide, so the flag takes the instance out of its group and puts
	   it back (AMwCell::ApplyDisabled). These three read what that left behind: how many instances the flag hides
	   in the loaded cells, the place of one of them, and how many references of that record the loaded cells hold
	   that run a script (mw.script_test counts the 22 barriers of the character creation with them). */
	int32 NumHiddenInstances(const FString& BaseId) const;
	bool HiddenInstancePlace(const FString& BaseId, FVector& OutLocation) const;
	// The place of the first built instance of that record: the same question before the flag is set.
	bool InstancePlace(const FString& BaseId, FVector& OutLocation) const;
	// The group that holds the first built instance of that record: the component a sweep is asked about.
	bool InstanceComponent(const FString& BaseId, UPrimitiveComponent*& OutComp) const;
	int32 CountScriptRefs(const FString& BaseId) const;
	/* The place the cell record wrote for the first reference of that record that runs a script, in world units
	   (mw.script_test walks the pawn through the place of a `chargencollision - extra` barrier: the flag says the
	   reference is out of the world, and what the pawn has to prove is that nothing stands there). */
	bool ScriptRefPlace(const FString& BaseId, FVector& OutLocation) const;
	/* Runtime step 25 portion 4c: the angle of a scripted reference over the built thing that shows it - the
	   component it owns, or the instance of shared geometry that stands at the place its record wrote. The degrees
	   are Morrowind's (MwCoords::ToMwRotation), the same three a script's GetAngle and SetAngle speak. */
	bool ScriptRefAngle(const FString& BaseId, int32 Axis, double& OutAngleDeg) const;
	// The angle the cell record wrote for that reference: what a script's GetStartingAngle answers.
	bool ScriptRefStartAngle(const FString& BaseId, int32 Axis, double& OutAngleDeg) const;
	/* The last 10 s line of the script time (decision 6): whether one was printed since the start and what it
	   said. mw.script_test reads it instead of its own log. */
	bool LastScriptSummary(double& OutMeanMs, double& OutMaxMs, int32& OutErrors) const;
	/* Whether the base record of that id names a script (the SCRI of the record, FMwContent::Scripts). A reference
	   of such a record can be turned by its script (`Rotate`, `SetAngle`), and Unreal ignores a transform change on
	   a Static component - so the thing that shows the reference has to be built Movable (step 26 portion 2, found
	   with the sign of the inn of Seyda Neen: the write went through and the component stayed where it was). */
	bool RecordNamesScript(const FString& BaseId) const;
	// Whether the cell under Location is solid (AMwCell::IsSolid): the loaded interior if there is one (an interior
	// is loaded alone), else the island cell of the grid under Location. False when no such cell is loaded.
	bool IsSolidAt(const FVector& Location) const;
	const FMwLoadStats& GetStats() const { return Stats; }
	// A cell that is building is cancelled (its actor destroyed); a ready cell is destroyed.
	void UnloadCell(FIntPoint Grid);
	/* Roadmap stage 9 portion S3 (spec 9 point 5): mw.save, F5 and the menu of S5 do not write the file where the
	   command was typed. They put the slot in this queue, and UMwWorldSubsystem::Tick writes it at the end of the
	   frame, after the script frame, so no global script is caught in the middle of its run. */
	void QueueSave(const FString& Slot);
	int32 QueuedSaves() const { return SaveQueue.Num(); }
	// How many cells UnloadCell destroyed in the current frame and the ms their Destroy took: the hitch line
	// (Private/World/MwCellStreamer.cpp, runtime step 20 portion 1).
	void FrameUnloadStats(int32& OutCells, double& OutMs) const;
	// Island cells ready or being built.
	TArray<FIntPoint> LoadedOrPending() const;
	// Jobs nearest to Center get the game thread first.
	void Prioritize(FIntPoint Center);
	// Frees meshes no cell uses, then textures and material instances no mesh uses. Only when idle.
	void SweepIfIdle();

	// A person or a creature of a loaded cell the queue could not build, with the reason: mw.npcs and mw.creatures
	// name them.
	struct FNpcFailure
	{
		FString CellKey;
		FString Id;
		FString BaseId;
		FString Reason;
		// The reference named a CREA or a LEVC record (runtime step 15) rather than a NPC_ one.
		bool bCreature = false;
	};
	// The people of the loaded cells that have no model: for mw.npcs (the built ones are the components of the cells).
	const TArray<FNpcFailure>& NpcFailures() const { return NpcFailuresList; }
	// What the builder of the people holds: for mw.npcs (models shared by cells, NIFs parsed once).
	int32 NpcModelCount() const;
	int32 NpcNifCount() const;
	// "npc_meshes=1 npc_textures=2 npc_materials=28 npc_shown=1 npc_gt_ms=6.4": the last frame of the NPC queue.
	FString NpcFrameString() const;
	// How many actors got their component in the last frame of the NPC queue: the per-frame limit of that queue is
	// what the tests of the actor queue look at (Private/Tests/MwCreatureWorldTest.cpp).
	int32 NpcShownLastFrame() const { return NpcFrame.Shown; }

	// Called by AMwCell::Destroyed: forget a cell destroyed by someone else.
	void ForgetCell(const AMwCell* Cell);

	/* Runtime step 25 portion 3: the references with a script of the cells the loader holds, in Morrowind units
	   and degrees. OpenMW runs the script of every reference of an active cell (mwworld_worldimp.cpp:709 walks the
	   reference list of the cell), whether or not the scene gave that reference a component of its own: a nameless
	   activator such as the 22 "CharGenCollision - extra" barriers of the start is instanced geometry for the
	   renderer (Data/MwCellPlan.cpp MwActivatableOf) and still a reference for the scripts. So the list comes from
	   the references the load order wrote for the cell, and the place of a reference that has a component - an
	   activatable, a person, a creature, a door - is taken from that component, which has been grounded or turned.
	   `ScriptRefs` keeps the answer per cell: a cell writes a couple of thousand references and only a few dozen
	   of them name a script. */
	/* Portion 4: the same list, kept between the frames. The references of a cell and the component each of them
	   may move by are found when the cell comes in or builds another component, not every frame; a frame only
	   reads the place of a reference whose component is still there. `CollectScriptRefs` answers with that array.
	   It is not the timed part of the frame, and it was bigger than the interpreter. */
	const TArray<FMwScriptRefDesc>& CollectScriptRefs() const;
	// The ms the last frame spent on the scripts: the hitch line (World/MwCellStreamer.cpp).
	double LastScriptMs() const { return ScriptFrameMs; }
	/* The built component of a reference a script named by its record id: the target of the `Activate` of a script
	   (decision 3 of the step 25 design). The first component of that id in the loaded cells, the way mw.talk takes
	   the first actor of an NPC_ id. A reference the renderer draws as instanced geometry - a nameless activator -
	   has no component of its own, and the answer is false. */
	bool LookTargetOfBase(const FString& BaseId, FMwLookTarget& Out) const;
	bool PlayScriptActorGroup(const FString& BaseId, const FString& Group) const;
	int32 NumLiveMeshes() const;
	int32 NumLiveTextures() const;
	int32 NumLiveInstances() const;
	// cells=... meshes=... textures=... tex_mb=... instances=... npc_... loaded=... unloaded=... cancelled=...
	FString LiveString() const;
	// The normal maps of every texture of Data Files through the disk cache (runtime step 33 M3b, mw.materials_bake): a
	// texture whose cache file is current is only read, the others are built and written. Blocks the calling thread.
	struct FBakeResult
	{
		int32 Textures = 0;
		int32 Cached = 0;
		int32 Built = 0;
		int32 Failed = 0;
		double Seconds = 0.0;
	};
	FBakeResult BakeNormals() const;
	// What the process holds at the moment: its memory, the video memory of the adapter the RHI draws with, the maps
	// of the loader and of the NPC builder, and how many skeletal meshes, skeletons, material instances, skinned
	// components, static meshes and textures the object hash keeps (kept + not freed garbage). The line of the memory
	// leak hunt (runtime step 19, portion 6; the vram numbers of portion 7).
	FString MemLineString() const;
	// Whether the interior cache is near the video memory budget: the used local video memory of the adapter the RHI
	// draws with against the effective cap (the smaller of the positive RHI budget and the positive
	// -MWVramLimitMb= launch limit, or the available positive one). True only when usage and cap are known
	// positive and used >= 0.9 * cap.
	bool IsInteriorCacheNearVramBudget() const;

	FOnMwCellReady OnCellReady;

	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

private:
	static FString GridKey(FIntPoint Grid) { return FString::Printf(TEXT("%d,%d"), Grid.X, Grid.Y); }

	struct FCellJob
	{
		FIntPoint Grid;
		FString Interior; // the index file of an interior; empty for an island cell
		FVector WorldOffset = FVector::ZeroVector;
		UE::Tasks::TTask<TSharedPtr<FMwCellPlan>> PlanTask;
		TSharedPtr<FMwCellPlan> Plan;
		// One component to add: instances [Start, Start + Count) of the plan group Key, built from the mesh
		// MeshKey (Key, or its collision variant: see CollisionMeshKey).
		struct FGroupPart
		{
			FString Key;
			FString MeshKey;
			bool bCollision = false;
			// False for the model of a light: drawn, but it casts no shadow and stays out of ray tracing, so that it
			// does not shadow the light standing inside it (AMwCell::AddMeshGroup).
			bool bCastShadow = true;
			// Runtime step 38 G2d: the group is grass of a groundcover plugin: sway, distance fade, no collision.
			bool bGroundcover = false;
			int32 Start = 0;
			int32 Count = 0;
		};
		TArray<FGroupPart> PendingGroups;
		// Every mesh key the cell uses, collision variants included.
		TArray<FString> MeshKeys;
		bool bTerrainDone = false;
		int32 NextLight = 0;
		int32 NextDoor = 0;
		int32 NextSwingDoor = 0;		bool bSpawned = false;
		// Runtime step 22: the activatable references of the plan that are still to build - the taken ones are gone
		// before the meshes are launched - and how many of them the state of the world had already taken.
		TArray<FMwPlacedActivatable> Activatables;
		int32 NextActivatable = 0;
		int32 ActivatablesTaken = 0;
		int32 ActivatablesBuilt = 0;
		// The key the state of the world knows the cell by: "x,y" outside, its name inside (MwLeveled::CellKey).
		FString StateKey;
		int32 Dropped = 0;
		// The world owns the actor; if it goes away before the cell is complete, the job fails.
		TWeakObjectPtr<AMwCell> Cell;

		// "x,y" for an island cell, the file for an interior: the key of CellMeshKeys and of the log.
		FString Key() const { return Interior.IsEmpty() ? GridKey(Grid) : Interior; }
	};

	// The group of the plan a part indexes: the colliding one, the non-colliding one, or the model of a light.
	static const TMap<FString, TArray<FMwPlacedInstance>>& PlanGroups(const FMwCellPlan& Plan, const FCellJob::FGroupPart& Part);

	struct FNpcJob
	{
		FString CellKey;
		FMwPlacedNpc Placed;
		// The key of the model the job waits for, filled when the build was asked for ("" before that).
		FString ModelKey;
		// The world owns the cell actor: when it goes away before the person was built, the job is dropped.
		TWeakObjectPtr<AMwCell> Cell;
		// Runtime step 15: a creature reference of the cell goes through the same queue. Placed carries its reference
		// either way; BaseId is the record the model is built from (for a leveled reference, the record the list
		// drew), ListId the list the reference named, and SeedKey the cell of that reference's seed.
		bool bCreature = false;
		FString BaseId;
		FString ListId;
		FString SeedKey;
		// A leveled pick that names a NPC_ record (the cattle of the vampire lairs) is built through the person path.
		bool bBuiltAsNpc = false;
		// The cell is an interior: the loading screen waits for every actor of it, so the queue lifts its per-frame
		// limits for these jobs (Pump); the jobs of island cells keep them.
		bool bInterior = false;
		/* Runtime step 45 portion 4: the job carries the saved vertical pose of an exterior follower that stands
		   below the water level (CurrentPosMw.Z < 0) across a grid ownership transfer. The NPC path of StepNpc
		   skips QueueGrounding for it, so the preserved surface pose does not snap to the deep seabed while the
		   body is rebuilt in the new cell. No boating or swimming behavior: a separate helper will set that
		   initial pose. */
		bool bKeepSavedVerticalPose = false;
	};

	// What the last frame spent on the people, on either thread. The streamer names it in the line of a hitch: the
	// render thread of a frame that hitched is the render thread of the frame before, and this says what was put on it.
	struct FNpcFrame
	{
		int32 Meshes = 0;	// skeletal meshes built (each: render resources on the render thread)
		int32 Textures = 0;	// engine textures built
		int32 Materials = 0;	// material instances given to the sections of a model
		int32 Shown = 0;	// people that got their component
		double GtMs = 0.0;	// game-thread ms of the build steps
	};

	struct FMeshData
	{
		FMwGlbMesh Glb;
		TMap<FName, FMwSlotDesc> Slots;
		FString Error;
		bool bFromNif = false;
		bool bTerrainBuilt = false;
		// The particle systems of the NIF (runtime step 31 portion 4b): read once per model, shared by every
		// reference of it.
		TSharedPtr<const FMwParticleModel> Particles;
		// A model of particles and an editor marker: nothing to draw but the particles.
		bool bParticlesOnly = false;
	};

	struct FTextureData
	{
		FMwImage Image;
		FMwTextureInfo Info;
		FString Error;
		// From Data Files: the loaded texture (Image and Info above stay empty).
		TOptional<FMwLoadedTexture> Loaded;
		// The normal map of the remaster (runtime step 33), empty when the materials are off or it failed.
		FMwImage Normal;
		// The same as BC5 blocks per mip (runtime step 33 M3), encoded on the task; then Normal is emptied.
		TArray<FMwCompressedMip> NormalBc5;
		// NormalBc5 came from <cache>/materials/bc5 (no normal map was built for it).
		bool bNormalCached = false;
		// The height map of the parallax (runtime step 34) as BC4 blocks per mip, empty when the texture has no
		// parallax or there is no PNG in <cache>/materials/ph.
		TArray<FMwCompressedMip> HeightBc4;
		// HeightBc4 came from <cache>/materials/bc4 (no height map was built for it).
		bool bHeightCached = false;
	};

	// Materials are the library's instances or its neutral material: the library keeps them alive.
	struct FBuiltMesh
	{
		// Null for a model of particles only: it has no mesh to draw.
		TObjectPtr<UStaticMesh> Mesh = nullptr;
		TArray<UMaterialInterface*> Materials;
		TArray<FString> TextureKeys;
		TArray<FString> InstanceKeys;
		TSharedPtr<const FMwParticleModel> Particles;
		// True when the mesh blocks the camera only (Data/MwGlb.h FMwGlbMesh::bCameraOnlyCollision): the group gets
		// collision responses that ignore everything except the camera (AMwCell::AddMeshGroup).
		bool bCameraOnlyCollision = false;
	};

	void AddJob(FIntPoint Grid, const FString& Interior, const FString& File,
		FVector WorldOffset = FVector::ZeroVector);
	void LaunchMesh(const FString& Key);
	// The mesh key a colliding use of Key needs: Key itself, or Key + CollisionSuffix when Key is already built
	// without the CPU copy of its triangles (a body cannot be cooked from it).
	FString CollisionMeshKey(const FString& Key) const;
	// Whether a mesh about to be built keeps the CPU copy: some job uses it with collision.
	bool WantsCollision(const FString& Key) const;
	void LaunchTexture(const FString& Key, const FString& Name);
	bool StepTexture();
	bool StepMesh();
	bool StepCell();
	// One component of a cell whose body is resolved gets its collision (or is dropped), or a cell becomes solid.
	bool StepCollision();
	// Stands the queued actors of every ready cell on the ground (AMwCell::GroundActors).
	void GroundActors();
	// One actor of a cell whose model is not built yet: built and shown, or dropped with a logged reason. A person
	// and a creature go through the same queue (runtime step 15).
	bool StepNpc();
	// What a creature reference stands for: its CREA record, or the record the leveled list of the reference drew
	// (Data/MwLeveled.h). None: the list drew nothing, which is not a failure. Failed: nothing stands there and Why
	// says why. On Built the job carries the record to build from (BaseId) and whether it is a NPC_ record.
	enum class ECreature : uint8 { Built, None, Failed };
	ECreature ResolveCreature(FNpcJob& Job, FString& Why) const;
	// An actor the queue could not build: counted, logged and kept for mw.npcs and mw.creatures.
	void NpcFailed(const FNpcJob& Job, const FString& Why);
	// Starts the asynchronous cook of the mesh's body once; FinishBody records the result.
	void CookBody(const FString& Key, UStaticMesh* Mesh);
	void FinishBody(TWeakObjectPtr<UStaticMesh> Mesh, bool bCooked);
	// The people of a cell that is gone: their jobs dropped, and the models no other cell uses with them.
	void ForgetNpcs(const FString& CellKey);
	bool MeshResolved(const FString& Key) const;
	bool TexturesResolved(const FMeshData& Data) const;

	FMwCachePaths Paths;
	TSet<FString> SkipKeys;
	TSet<FString> NoCollisionKeys;
	FMwMaterialLibrary Library;
	TSharedPtr<const FMwContent> Content;
	// The BODY records of the content, in one array: the rule of Data/MwBodies.h dresses every person from them,
	// and it goes through the array for each of them.
	TArray<FMwEsmBodyPart> BodyRecords;
	// The cells of the scene that have land: a terrain gets a skirt along the sides without one of them.
	TSet<FIntPoint> TerrainCells;
	// Interior file (index entry, as RequestInterior gets it) -> interior name: cells from the ESM are found by name.
	TMap<FString, FString> InteriorNames;
	TSharedPtr<const FMwDataFiles> DataFiles;
	bool bConfigured = false;
	bool bStartupMode = false;
	bool bExteriorSuspended = false;
	bool bOneWorldCellsManaged = false;
	FString ActiveOneWorldInterior;
	TMap<const AMwCell*, FMwSuspendedActor> SuspendedCells;
	double FirstRequestTime = 0.0;
	double FirstRequestGameThreadMs = 0.0;

	TArray<TUniquePtr<FCellJob>> CellJobs;
	TMap<FString, UE::Tasks::TTask<TSharedPtr<FMeshData>>> MeshTasks;
	TMap<FString, TSharedPtr<FMeshData>> MeshesWaiting;
	TMap<FString, UE::Tasks::TTask<TSharedPtr<FTextureData>>> TextureTasks;

	UPROPERTY()
	TMap<FIntPoint, TObjectPtr<AMwCell>> Cells;
	UPROPERTY()
	TMap<FString, TObjectPtr<AMwCell>> Interiors;
	UPROPERTY()
	TMap<FString, TObjectPtr<UTexture2D>> Textures;
	// The normal maps of the textures above with the same keys (runtime step 33).
	UPROPERTY()
	TMap<FString, TObjectPtr<UTexture2D>> NormalTextures;
	// The height maps of the textures above with the same keys (runtime step 34, the parallax of the remaster).
	UPROPERTY()
	TMap<FString, TObjectPtr<UTexture2D>> HeightTextures;
	UPROPERTY()
	TArray<TObjectPtr<UStaticMesh>> MeshObjects;

	TMap<FString, FBuiltMesh> Meshes;
	TSet<FString> FailedMeshes;
	TSet<FString> FailedTextures;
	TMap<FString, FMwTextureInfo> TextureInfos;
	FMwLoadStats Stats;
	// The most video memory the GPU reported in this run (DXGI local usage), -1 while nothing was read: the peak of
	// the memory line (runtime step 19, portion 7). MemLineString is const, so the peak it updates is mutable.
	mutable double VramPeakMb = -1.0;
	// The meshes each ready cell uses, by FCellJob::Key: what a sweep keeps.
	TMap<FString, TArray<FString>> CellMeshKeys;
	// Runtime step 14: the actors waiting for their model, the models each ready cell uses by cell key, and the
	// cells that use each model (what keeps a shared model alive). Runtime step 15: the creatures are in the same
	// queue and share the same model cache.
	TArray<FNpcJob> NpcJobs;
	FNpcFrame NpcFrame;
	TArray<FNpcFailure> NpcFailuresList;
	TMap<FString, TArray<FString>> CellNpcKeys;
	TMap<FString, TSet<FString>> NpcModelCells;
	UPROPERTY()
	TObjectPtr<UMwNpcBuilder> NpcBuilder = nullptr;
	bool bSweepPending = false;
	// Runtime step 39 S4b: the first load summary of a world that came from a travel runs one collector pass.
	bool bTravelCollectPending = false;

	enum class EBody : uint8 { Cooking, Ready, Failed };
	struct FBody
	{
		EBody State = EBody::Cooking;
		FString Key;
	};
	// Collision bodies by mesh; MeshObjects keeps the meshes alive, the sweep forgets them with their meshes.
	TMap<const UStaticMesh*, FBody> Bodies;
	int32 CooksInFlight = 0;
	double CookingSince = 0.0;
	// Complete cells that are not solid yet.
	TArray<TWeakObjectPtr<AMwCell>> UnsolidCells;

	// The saves of the frame, in the order they were asked for (spec 9 point 5).
	TArray<FString> SaveQueue;
	// The shadow policy of the cell lights (MwApplyShadowPolicy) around the pawn, chosen again by UpdateShadows.
	void UpdateShadows();
	static constexpr double ShadowRefreshCm = 1000.0;
	bool bShadowsDirty = true;
	FIntPoint ShadowGrid = FIntPoint::ZeroValue;
	FVector ShadowFrom = FVector::ZeroVector;
	int32 ShadowMax = 0;

	// The shadow distance rule of the meshes (mw.Shadow.Cells): the cells of the island outside that ring around From
	// cast no shadows at all (runtime step 20 portion 1, the VSM marking job queue; DefaultEngine.ini).
	void ApplyShadowDistance(FIntPoint From);
	// The pawn's cell, or ZeroValue without a pawn: what the rule of the meshes measures from.
	FIntPoint ShadowCenter() const;
	// Whether Grid is inside mw.Shadow.Cells of From (every cell when the rule is off).
	bool InsideShadowRing(FIntPoint Grid, FIntPoint From) const;
	// One cell destroyed by UnloadCell: the counters of the current frame, which restart when the frame does.
	void CountCellDestroyed(double Ms);
	uint64 UnloadFrame = 0;
	int32 UnloadCellsThisFrame = 0;
	double UnloadMsThisFrame = 0.0;

	/* Runtime step 25 portion 3: the frame of the scripts (World/MwScriptFrame.h over the game world).
	   RunScripts is called once per frame after the loader and the actor grounding. */
	void RunScripts(float DeltaTime);
	/* -MWCombatPilot (opt-in): the first generic hostile pursuit. Once per frame after RunScripts, inside the
	   scene-running guard: a scan at 10 Hz steps every visible built actor of the loaded cells whose content
	   record has AIDT Fight >= 90, is alive, stands within 600 cm of the player (at most 130 cm in Z) and sees
	   the player's capsule centre, toward the player at 110 cm/s through UMwActorColliderComponent::TryStepOnGround.
	   The same validated gates also allow a modest melee retaliation: within 145 cm XY and 90 cm in Z, at most
	   one hit per game second across actors, 5 health off the player's cached stats. At zero health a modal
	   offers "Load last save" (when a matching-content slot checks Ok) and "Quit". No animation, no cross-cell
	   transfer, no paths and no quest ids in this slice; nothing changes when the flag is off. */
	void TickCombatPursuit(float DeltaSeconds);
	// The accumulator of the 10 Hz scan of TickCombatPursuit, seconds; reset to 0 at each scan.
	float CombatPursuitElapsed = 0.0f;
	// The melee retaliation cooldown: one hit per game second across actors, seconds left; decremented each tick
	// after the base gates, clamped at 0.
	float CombatAttackCooldown = 0.0f;
	// True while the defeat modal of TickCombatPursuit is open, so a tick does not open it again; a failed load
	// leaves it false and the next tick with zero health asks again.
	bool bDefeatModalOpen = false;
	// The defeat modal: "Load last save" when the most recent matching-content slot checks Ok, always "Quit".
	void ShowDefeatModal();
	/* Runtime step 45 portion 2: the physical same-cell following of the saved FMwActorFollow entries. Once per
	   frame after TickCombatPursuit, inside the scene-running guard: a 10 Hz tick walks every bFollowing record
	   whose actor stands in a loaded, visible cell the player shares (the same interior, or the same or an
	   adjacent exterior) toward the player at 165 cm/s through UMwActorColliderComponent::TryStepOnGround, with a
	   small left/right detour around an obstruction before waiting. The record's position and yaw follow the
	   actual visual pose after each successful step; bFollowing ends when the actor itself stands within 256
	   Morrowind units XY and 96 Z of the destination in the destination's display cell name. Portion 3 wires the
	   physical destination bodies: a record whose CurrentCell differs from its OriginCell and has no body there
	   gets a normal FNpcJob for the destination cell from the saved pose (the cell job loop suppresses the
	   original body of a relocated record and overrides the pose of a same-cell one). Portion 4: an exterior
	   follower that WALKS across a grid boundary keeps its ownership with the cell it stands in - once the
	   record's saved pose leaves its grid, the record moves to the new cell key (OriginCell and bFollowing
	   kept), the exact old collider and visual are destroyed, and the same queue path rebuilds the body there;
	   a boundary whose next cell is not solid yet keeps the logical old owner and is checked again on later
	   ticks, stationary ones included. No journal, no travel and no save writes in this slice. */
	void TickActorFollows(float DeltaTime);
	// The accumulator of the 10 Hz tick of TickActorFollows, seconds; reset to 0 at each tick.
	float ActorFollowElapsed = 0.0f;
	/* Runtime step 45: the bounded transient player trail of the exterior escort fallback. Recent ACTUAL
	   grounded player foot positions in UE world space, kept chronologically in a ring of at most
	   FollowTrailCapacity points spanning at most FollowTrailSpanSeconds; PlayerTrailNext is the monotonic
	   count of points ever written, so the valid absolute indices are [PlayerTrailNext - PlayerTrail.Num(),
	   PlayerTrailNext). The trail is cleared on a player cell change, a teleport-sized discontinuity and
	   while the player swims, and it never steers a step by itself: the fallback only re-aims the direction
	   of the ordinary TryStepForFollower step. */
	struct FMwPlayerTrailPoint
	{
		FVector Pos = FVector::ZeroVector;
		double Time = 0.0;
	};
	TArray<FMwPlayerTrailPoint> PlayerTrail;
	uint32 PlayerTrailNext = 0;
	FVector PlayerTrailLastPos = FVector::ZeroVector;
	double PlayerTrailLastTime = -1e9;
	bool bPlayerTrailLastValid = false;
	// The player cell key the trail was last sampled in ("" before the first sample): a change clears it.
	FString PlayerTrailCellKey;
	/* The yield to a stuck player: a small general gameplay improvement, not gated by -MWCombatPilot. Once per
	   frame after TickActorFollows, inside the scene-running guard: while the player's actual movement input
	   holds horizontal and the actual horizontal velocity stays nearly stopped, a window counts up; past half a
	   second a 10 Hz sweep casts a short copy of the player's own capsule YieldSweepReachCm ahead of the player
	   (ECC_Visibility, the pawn ignored) and asks the FIRST living, stationary, non-hostile, not actively
	   following NPC_ collider it hits to step aside with UMwActorColliderComponent::TryStepOnGround - a 20 cm
	   perpendicular step on each side first, then a 20 cm step along the player's input direction so the NPC
	   backs up a narrow hall until space opens; at most one step lands per sweep, about 200 cm/s, no large jump.
	   The player must be alive (the cached health TickCombatPursuit reads). Walls and floors (a first hit that is
	   not an actor collider), creatures, anything
	   with effective Fight >= 90 or a ScriptCombat override, active followers and dead references are left
	   alone. No collision is ever disabled and no position or health is written directly; the offset is transient
	   like a pursuit step. Nothing happens while a UI window holds the input or while the player moves freely. */
	void TickYieldToPlayer(float DeltaSeconds);
	// Seconds the player has held horizontal movement with the actual horizontal velocity nearly stopped.
	float YieldStuckSeconds = 0.0f;
	// The accumulator of the 10 Hz sweep of TickYieldToPlayer, seconds; reset to 0 at each sweep.
	float YieldSweepElapsed = 0.0f;
	// The clock of the scripts and the summary of their time.
	int32 ScriptFrameNumber = 0;
	double ScriptFrameMs = 0.0;
	double ScriptMsTotal = 0.0;
	double ScriptMsMax = 0.0;
	int32 ScriptRunsWindow = 0;
	int32 ScriptStepsWindow = 0;
	TArray<TPair<FString, TArray<FString>>> PendingScriptBoxes;
	int32 ScriptFramesWindow = 0;
	int32 ScriptErrorsWindow = 0;
	double ScriptSummaryAt = 0.0;
	// The cell the scripts last saw the player in: CellChanged is the frame it moves.
	FString ScriptCellKey;
	FString ScriptNoWorldError;
	// The references that name a script, per cell key (CollectScriptRefs); dropped with the cell (ForgetCell).
	struct FCellScriptRefs
	{
		// AMwCell::ComponentStamp when the list was made: another component of the cell asks for it again.
		uint32 Stamp = 0;
		/* AMwCell::InstanceStamp when the list was made (step 26 portion 2): a `Disable` / `Enable` took instances
		   out of the mesh groups of the cell or put them back, so the references of those records need the new
		   instance - the handles are read again, the references themselves and their numbers stay. */
		uint32 InstanceStamp = 0;
		TArray<FMwScriptRefDesc> Refs;
	};
	mutable TMap<FString, FCellScriptRefs> ScriptRefs;
	// The references of every loaded cell in one array, and the number of the cell set it was made from.
	mutable TArray<FMwScriptRefDesc> ScriptRefsFlat;
	mutable uint64 ScriptRefsStamp = 0;
	// The number given to the next reference of a cell (StableId of FMwScriptRefDesc).
	mutable uint32 ScriptRefIdNext = 0;
	/* -MWCombatPilot (runtime step 45): the relocated follow identities. Key: OriginCell "|" RefNum; value: the
	   stable id the destination cell's script reference for that record was given. MovedFollowStableIds holds
	   those ids so the hot refresh of CollectScriptRefs takes the owner cell's PlacementOffset off a moved
	   reference without walking the follow records again for an ordinary reference. */
	mutable TMap<FString, uint32> MovedFollowRefIds;
	mutable TSet<uint32> MovedFollowStableIds;
	// What the loaded cells are and how many components each has built: the key of the cached flat array.
	uint64 ScriptRefsCellStamp() const;
	// What the last script summary line said (RunScripts).
	bool bScriptSummarySeen = false;
	double ScriptSummaryMeanMs = 0.0;
	double ScriptSummaryMaxMs = 0.0;
	int32 ScriptSummaryErrors = 0;
};
