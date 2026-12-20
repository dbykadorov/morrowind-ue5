#include "World/MwWorldSubsystem.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "World/MwAnimInstance.h"
#include "Build/MwMeshBuilder.h"
#include "Data/MwBc5.h"
#include "Data/MwNormalCache.h"
#include "World/MwNormals.h"
#include "Async/ParallelFor.h"
#include <atomic>
#include "World/MwDialogueSession.h"
#include "World/MwScriptProfile.h"
#include "Build/MwTextureBuilder.h"
#include "Data/MwBodies.h"
#include "Data/MwCellDoc.h"
#include "Data/MwCellSource.h"
#include "Data/MwCoords.h"
#include "Data/MwEquipment.h"
#include "Data/MwNif.h"
#include "Data/MwNifMesh.h"
#include "Data/MwTerrain.h"
#include "Data/MwEsmParse.h"
#include "World/MwShoreFoam.h"
#include "Data/MwDds.h"
#include "Data/MwMaterialRules.h"
#include "Data/MwNormalMap.h"
#include "World/MwGfx.h"
#include "World/MwGroundcover.h"
#include "Data/MwSceneRules.h"
#include "World/MwSaveGame.h"
#include "Data/MwLight.h"
#include "Data/MwLeveled.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Game/MwActivate.h"
#include "Game/MwDoorLook.h"
#include "Game/MwGameInstance.h"
#include "Game/MwGameMode.h"
#include "Animation/Skeleton.h"
#include "Components/StaticMeshComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkinnedMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialInstance.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "RenderingThread.h"
#include "UObject/GarbageCollection.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"
#include "HAL/FileManager.h"
#include "PhysicsEngine/BodySetup.h"
#include "RHI.h"
#include "UObject/UObjectIterator.h"
#include "MwLog.h"
#include "World/MwActivatableComponent.h"
#include "World/MwActorColliderComponent.h"
#include "World/MwCell.h"
#include "World/MwDoorComponent.h"
#include "World/MwNpcBuilder.h"
#include "World/MwCreatureComponent.h"
#include "World/MwNpcComponent.h"
#include "World/MwScriptWorld.h"
#include "World/MwWorldState.h"
#include "UI/MwUiSubsystem.h"

static TAutoConsoleVariable<float> CVarBudgetMs(TEXT("mw.Load.BudgetMs"), 6.f, TEXT("Game-thread time per frame for building cells, ms"));
// A whole body costs more than one frame's cell budget and puts work on the render thread too, so its build is split
// into phases (World/MwNpcBuilder.h) and each phase is one small step: this is the game-thread time the people get
// per frame, and the number of people that may get their component in a frame.
static TAutoConsoleVariable<float> CVarNpcBudgetMs(TEXT("mw.Load.NpcBudgetMs"), 8.f, TEXT("Game-thread time per frame for building the people of the cells, ms"));
static TAutoConsoleVariable<int32> CVarNpcPerFrame(TEXT("mw.Load.NpcPerFrame"), 1,
	TEXT("People that may get their component in one frame: each is a primitive the render thread has to add"));
// What the actor queue gets for the actors of an interior. The loading screen of a travel or a teleport into an
// interior does not lift until every actor of the cell is built, and the phases of a build are one per frame only to
// keep the frames of play even: with them an interior of 22 actors waits ~120 frames for its people, which is most of
// the 1752 ms the acceptance crawl measured for Rotheran, Arena. Island cells streaming around the pawn keep the
// small limits above. 0 is no per-frame limit.
static TAutoConsoleVariable<float> CVarNpcInteriorBudgetMs(TEXT("mw.Load.NpcInteriorBudgetMs"), 100.f,
	TEXT("Game-thread time per frame for building the actors of an interior, ms"));
static TAutoConsoleVariable<int32> CVarNpcInteriorPerFrame(TEXT("mw.Load.NpcInteriorPerFrame"), 0,
	TEXT("Actors of an interior that may get their component in one frame; 0 is no limit"));
static TAutoConsoleVariable<int32> CVarNpcInteriorSkinners(TEXT("mw.Load.NpcInteriorSkinners"), 4,
	TEXT("Interior actor models skinning on workers at once; 0 is no limit"));
static TAutoConsoleVariable<int32> CVarNpcsEnabled(TEXT("mw.Npcs.Enable"), 1,
	TEXT("Whether the people of a cell are built at all: 0 leaves them out, to compare a frame with them against one without"),
	ECVF_Default);
static TAutoConsoleVariable<int32> CVarCollisionChunk(TEXT("mw.Load.CollisionChunk"), 128, TEXT("Instances per colliding mesh group component: turning collision on creates a body per instance in one step"));
static TAutoConsoleVariable<int32> CVarCpuCopyAll(TEXT("mw.Load.CpuCopyAll"), 0, TEXT("1: every mesh keeps the CPU copy of its triangles (for comparison), 0: only meshes used with collision"));
// The key of the variant of a mesh built with the CPU copy, for a mesh first built without it.
static const TCHAR* CollisionSuffix = TEXT("#collision");

static FString BaseMeshKey(const FString& Key)
{
	return Key.EndsWith(CollisionSuffix) ? Key.LeftChop(FCString::Strlen(CollisionSuffix)) : Key;
}

static TAutoConsoleVariable<float> CVarStartupBudgetMs(TEXT("mw.Load.StartupBudgetMs"), 50.f, TEXT("The same while the loading screen is up, ms"));
// Runtime step 20, portion 1: the shadow distance rule of the meshes. The virtual shadow maps of the engine have no
// distance or screen-size rule for non-Nanite meshes (ShadowSetup.cpp skips the small-mesh cull for VSM, and the
// marking job queue of their culling shader is a compile-time 128 slots per thread group that no ini can raise - see
// unreal/Config/DefaultEngine.ini), so the rule is ours: the mesh groups of the island cells outside this ring cast
// no shadows at all, which takes them out of the queue. Measured on the short fly: with the sun's clipmap stopped at
// r.Shadow.Virtual.Clipmap.LastLevel 13 the queue still overflows with the meshes of the whole loaded ring (2), and
// stops doing so with the ring of shadows cut to 1. The outer ring is 82-164 m away, and the sun's clipmap reaches
// 164 m anyway; -1 is every loaded cell, as before this step.
static TAutoConsoleVariable<int32> CVarShadowCells(TEXT("mw.Shadow.Cells"), 1,
	TEXT("Island cells around the pawn whose meshes cast shadows (ring distance, like mw.Ring.Radius; -1 is all of them)"));

FString FMwLoadStats::ToString() const
{
	FString SkippedText;
	for (const TPair<FString, int32>& Pair : Skipped)
	{
		SkippedText += FString::Printf(TEXT(" %s=%d"), *Pair.Key, Pair.Value);
	}
	return FString::Printf(TEXT("cells=%d failed_cells=%d placed=%d dropped=%d lights=%d doors=%d swing_doors=%d dropped_doors=%d npcs=%d npcs_built=%d failed_npcs=%d creatures=%d creatures_built=%d failed_creatures=%d leveled_none=%d npc_build_ms=%.1f npc_show_ms=%.1f meshes=%d failed_meshes=%d textures=%d failed_textures=%d textures_bc=%d textures_rgba=%d textures_unpacked=%d meshes_nif=%d terrain_built=%d instances=%d neutral_slots=%d skipped:[%s ] collision_ms=%.1f collision_step_max_ms=%.2f solid_cells=%d solid_cells_total=%d failed_collision=%d cpu_meshes=%d game_thread_ms=%.1f wall_ms=%.1f"),
		CellsReady, CellsFailed, Placed, DroppedRefs, Lights, Doors, SwingDoors, DroppedDoors, Npcs, NpcsBuilt, NpcsFailed,
		Creatures, CreaturesBuilt, CreaturesFailed, LeveledNone, NpcBuildMs, NpcShowMs, Meshes, MeshesFailed, Textures, TexturesFailed, TexturesBc, TexturesRgba, TexturesUnpacked, MeshesNif, TerrainBuilt, Instances, NeutralSlots, *SkippedText.TrimStart(), CollisionMs, CollisionStepMaxMs, SolidCellsLoaded, SolidCellsTotal, CollisionFailed, CpuMeshes, GameThreadMs, WallMs);
}

bool UMwWorldSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UMwWorldSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UMwWorldSubsystem, STATGROUP_Tickables);
}

bool UMwWorldSubsystem::Configure(const FMwCachePaths& InPaths, const TSet<FString>& InSkipKeys, const TSet<FString>& InNoCollisionKeys, FString& Error, TSharedPtr<const FMwContent> InContent)
{
	Paths = InPaths;
	SkipKeys = InSkipKeys;
	NoCollisionKeys = InNoCollisionKeys;
	Content = InContent;
	// The BODY records an NPC is dressed from, once: the queue asks for them for every person.
	BodyRecords.Reset();
	if (Content.IsValid())
	{
		Content->BodyParts.GenerateValueArray(BodyRecords);
	}
	bConfigured = Library.Initialize(Error);
	// Runtime step 39 S4b: every world that is configured after a travel gets one forced collector pass at its
	// first load summary, see the comment in Pump.
	bTravelCollectPending = true;
	return bConfigured;
}

void UMwWorldSubsystem::SetInteriorNames(const TMap<FString, FString>& InteriorFiles)
{
	InteriorNames.Reset();
	for (const TPair<FString, FString>& Pair : InteriorFiles)
	{
		InteriorNames.Add(Pair.Value, Pair.Key);
	}
}

FString UMwWorldSubsystem::DialogueCellName(const FString& CellKey) const
{
	/* The one place the file of an interior is turned into the name of its cell record: the table the scene index
	   filled (SetInteriorNames) is the only source of that pair, and both callers of a conversation - the real
	   activate of the game and the quest runner - ask this one function (runtime step 28 portion 8). */
	static const FMwContent EmptyContent;
	return FMwDialogueSession::CellNameOf(Content.IsValid() ? *Content : EmptyContent, CellKey, InteriorNames);
}

TOptional<FString> UMwWorldSubsystem::OneWorldDialoguePlayerCell() const
{
	if (!bOneWorldCellsManaged)
	{
		return {};
	}
	if (!ActiveOneWorldInterior.IsEmpty())
	{
		return DialogueCellName(ActiveOneWorldInterior);
	}
	const APlayerController* Controller = GetWorld()->GetFirstPlayerController();
	const APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
	if (!Pawn)
	{
		return {};
	}
	const FIntPoint Grid = MwCoords::GridOf(MwCoords::ToMwPosition(Pawn->GetActorLocation()));
	return DialogueCellName(GridKey(Grid));
}

void UMwWorldSubsystem::RequestCell(FIntPoint Grid)
{
	if (!bConfigured || Cells.Contains(Grid))
	{
		return;
	}
	for (const TUniquePtr<FCellJob>& Job : CellJobs)
	{
		if (Job->Grid == Grid && Job->Interior.IsEmpty())
		{
			return;
		}
	}
	AddJob(Grid, FString(), Paths.CellPath(Grid));
}

void UMwWorldSubsystem::RequestInterior(const FString& Interior, FVector WorldOffset)
{
	if (!bConfigured || Interiors.Contains(Interior))
	{
		return;
	}
	for (const TUniquePtr<FCellJob>& Job : CellJobs)
	{
		if (Job->Interior == Interior)
		{
			return;
		}
	}
	AddJob(FIntPoint::ZeroValue, Interior, Paths.InteriorPath(Interior), WorldOffset);
}

void UMwWorldSubsystem::SetOneWorldInterior(const FString& ActiveFile)
{
	bOneWorldCellsManaged = true;
	ActiveOneWorldInterior = ActiveFile;
	bExteriorSuspended = !ActiveFile.IsEmpty();

	// One lambda: suspend a cell (snapshot it) or restore a previously suspended cell and forget the snapshot.
	auto SuspendOrRestore = [&](AMwCell* Cell, bool bSuspend) -> bool
	{
		if (!Cell)
		{
			return false;
		}
		if (bSuspend)
		{
			SuspendedCells.FindOrAdd(Cell).Suspend(*Cell);
			return false;
		}
		FMwSuspendedActor* Snapshot = SuspendedCells.Find(Cell);
		if (!Snapshot)
		{
			return false;
		}
		Snapshot->Restore();
		SuspendedCells.Remove(Cell);
		return true;
	};

	const bool bExteriorSuspendedNow = !ActiveFile.IsEmpty();
	int32 RestoredExterior = 0;
	for (const TPair<FIntPoint, TObjectPtr<AMwCell>>& Pair : Cells)
	{
		AMwCell* Cell = Pair.Value;
		if (!Cell)
		{
			continue;
		}
		if (bExteriorSuspendedNow)
		{
			SuspendOrRestore(Cell, true);
		}
		else if (SuspendOrRestore(Cell, false))
		{
			++RestoredExterior;
		}
	}
	for (const TPair<FString, TObjectPtr<AMwCell>>& Pair : Interiors)
	{
		AMwCell* Cell = Pair.Value;
		if (!Cell)
		{
			continue;
		}
		const bool bIsActive = !ActiveFile.IsEmpty() && Pair.Key.Equals(ActiveFile, ESearchCase::IgnoreCase);
		SuspendOrRestore(Cell, !bIsActive);
	}
	if (bExteriorSuspendedNow)
	{
		// The C2 line: the exterior cells and their NPC/creature components, as they are on entry.
		int32 SuspendedCellsCount = 0;
		int32 ActorComponents = 0;
		int32 TickingActors = 0;
		for (const TPair<FIntPoint, TObjectPtr<AMwCell>>& Pair : Cells)
		{
			AMwCell* Cell = Pair.Value;
			if (!Cell)
			{
				continue;
			}
			++SuspendedCellsCount;
			for (UActorComponent* Component : Cell->GetComponents())
			{
				if (Component->IsA<UMwNpcComponent>() || Component->IsA<UMwCreatureComponent>())
				{
					++ActorComponents;
					TickingActors += Component->IsComponentTickEnabled() ? 1 : 0;
				}
			}
		}
		UE_LOG(LogMw, Display, TEXT("one world: exterior suspended cells=%d npc_creature_components=%d still_ticking=%d"),
			SuspendedCellsCount, ActorComponents, TickingActors);
	}
	else
	{
		UE_LOG(LogMw, Display, TEXT("one world: exterior resumed cells=%d"), RestoredExterior);
	}
	bShadowsDirty = true;
}

void UMwWorldSubsystem::DiscardInterior(const FString& File)
{
	if (File.IsEmpty() || File.Equals(ActiveOneWorldInterior, ESearchCase::IgnoreCase))
	{
		return;
	}
	if (AMwCell* Cell = FindInterior(File))
	{
		// The ordinary cleanup: AMwCell::EndPlay / ForgetCell take the cell out of the maps and the caches.
		Cell->Destroy();
	}
}

AMwCell* UMwWorldSubsystem::FindInterior(const FString& Interior) const
{
	const TObjectPtr<AMwCell>* Found = Interiors.Find(Interior);
	return Found ? Found->Get() : nullptr;
}

void UMwWorldSubsystem::SetDataFiles(TSharedPtr<const FMwDataFiles> InDataFiles)
{
	DataFiles = InDataFiles;
	// The people of the cells are built from the NIFs of these files: their builder starts with them.
	if (DataFiles.IsValid() && !NpcBuilder)
	{
		NpcBuilder = NewObject<UMwNpcBuilder>(this);
		FString Error;
		if (!NpcBuilder->Initialize(DataFiles, Error, Paths.Root))
		{
			UE_LOG(LogMw, Warning, TEXT("npcs: %s: the people of the cells would be untextured"), *Error);
		}
	}
}

void UMwWorldSubsystem::AddJob(FIntPoint Grid, const FString& Interior, const FString& File, FVector WorldOffset)
{
	if (CellJobs.Num() == 0 && MeshTasks.Num() == 0 && TextureTasks.Num() == 0)
	{
		FirstRequestTime = FPlatformTime::Seconds();
		FirstRequestGameThreadMs = Stats.GameThreadMs;
	}
	TUniquePtr<FCellJob> Job = MakeUnique<FCellJob>();
	Job->Grid = Grid;
	Job->Interior = Interior;
	Job->WorldOffset = WorldOffset;
	const TSet<FString> Skip = SkipKeys;
	const TSet<FString> NoCollision = NoCollisionKeys;
	// The content is const and shared: the task only reads it.
	const TSharedPtr<const FMwContent> ContentPtr = Content;
	const FString InteriorName = Interior.IsEmpty() ? FString() : InteriorNames.FindRef(Interior);
	// Cells come from the load order unless -MWCellSource=cache says otherwise; the content may be open either way,
	// because the people of a cache document are described by its NPC_ records (runtime step 14).
	const bool bFromContent = ContentPtr.IsValid() && Paths.bCellsFromEsm;
	Job->PlanTask = UE::Tasks::Launch(UE_SOURCE_LOCATION, [File, Grid, Interior, InteriorName, Skip, NoCollision, ContentPtr, bFromContent, WorldOffset]() -> TSharedPtr<FMwCellPlan>
	{
		FMwCellDoc Doc;
		bool bOk = false;
		if (bFromContent)
		{
			if (Interior.IsEmpty())
			{
				bOk = MwCellDocFromContent(*ContentPtr, Grid, Doc);
			}
			else
			{
				bOk = !InteriorName.IsEmpty() && MwCellDocFromContent(*ContentPtr, InteriorName, Doc);
			}
			if (!bOk)
			{
				FString Key = Interior.IsEmpty() ? FString::Printf(TEXT("%d,%d"), Grid.X, Grid.Y) : Interior;
				UE_LOG(LogMw, Error, TEXT("cell %s: not found in content"), *Key);
				return nullptr;
			}
		}
		else
		{
			FString Text, Error;
			if (!FFileHelper::LoadFileToString(Text, *File) || !MwParseCellDoc(Text, Doc, Error))
			{
				UE_LOG(LogMw, Error, TEXT("cell %s: %s"), *File, Error.IsEmpty() ? TEXT("file not found") : *Error);
				return nullptr;
			}
			if (!Doc.bHasNpcsField)
			{
				// A cache of before runtime step 14: its people are not in it. The game still gets them from the ESM
				// (the default, and -MWCellSource=cache is what loses them).
				UE_LOG(LogMw, Warning, TEXT("cell %s: the cache document has no npcs: build the cache again (tools/pipeline.py extract) or start without -MWCellSource=cache"), *File);
			}
			if (!Doc.bHasCreaturesField)
			{
				// The same for the creatures of runtime step 15: a cache of before the step has no creatures array,
				// so its creatures are only reachable through the ESM, not through the cache document.
				UE_LOG(LogMw, Warning, TEXT("cell %s: the cache document has no creatures: build the cache again (tools/pipeline.py extract) or start without -MWCellSource=cache"), *File);
			}
		}
		return MakeShared<FMwCellPlan>(MwPlanCell(Doc, Skip, NoCollision, ContentPtr.Get(), WorldOffset));
	});
	CellJobs.Add(MoveTemp(Job));
}

void UMwWorldSubsystem::LaunchMesh(const FString& Key)
{
	if (Meshes.Contains(Key) || FailedMeshes.Contains(Key) || MeshTasks.Contains(Key) || MeshesWaiting.Contains(Key))
	{
		return;
	}
	const FString GlbFile = Paths.MeshPath(BaseMeshKey(Key));
	const FString SlotsFile = Paths.MaterialDescPath(BaseMeshKey(Key));
	FIntPoint TerrainGrid;
	if (Content && Paths.bTerrainFromData && MwTerrainGridOfKey(BaseMeshKey(Key), TerrainGrid))
	{
		// The terrain of the cell from its LAND record, as tools/tes3tool/terrain.py builds the GLB (MwTerrain).
		const TSharedPtr<const FMwContent> Source = Content;
		const uint8 Sides = MwTerrainOpenSides(TerrainCells, TerrainGrid);
		MeshTasks.Add(Key, UE::Tasks::Launch(UE_SOURCE_LOCATION, [Source, TerrainGrid, Sides]()
		{
			TSharedPtr<FMeshData> Data = MakeShared<FMeshData>();
			Data->bTerrainBuilt = MwBuildTerrain(*Source, TerrainGrid, Sides, Data->Glb, Data->Slots, Data->Error);
			return Data;
		}));
		return;
	}
	if (DataFiles && Paths.bMeshesFromData && !BaseMeshKey(Key).StartsWith(TEXT("terrain/")))
	{
		// The NIF of the model in Data Files, built as the Blender pipeline builds the GLB (MwNifMesh).
		const TSharedPtr<const FMwDataFiles> Files = DataFiles;
		const FString NifName = TEXT("meshes/") + FPaths::ChangeExtension(BaseMeshKey(Key), TEXT("nif"));
		MeshTasks.Add(Key, UE::Tasks::Launch(UE_SOURCE_LOCATION, [Files, NifName]()
		{
			TSharedPtr<FMeshData> Data = MakeShared<FMeshData>();
			TArray<uint8> Bytes;
			FMwNif Nif;
			if (!Files->Read(NifName, Bytes))
			{
				Data->Error = TEXT("NIF not found: ") + NifName;
			}
			else if (MwParseNif(Bytes, Nif, Data->Error))
			{
				Data->Particles = MwBuildParticleModel(Nif);
				FString MeshError;
				if (MwNifToMesh(Nif, Data->Glb, Data->Slots, MeshError))
				{
					Data->bFromNif = true;
				}
				else if (Data->Particles.IsValid())
				{
					// A model of particles and an editor marker: nothing to draw but the particles.
					Data->bParticlesOnly = true;
				}
				else
				{
					Data->Error = MeshError;
				}
			}
			return Data;
		}));
		return;
	}
	MeshTasks.Add(Key, UE::Tasks::Launch(UE_SOURCE_LOCATION, [GlbFile, SlotsFile]()
	{
		TSharedPtr<FMeshData> Data = MakeShared<FMeshData>();
		TArray<uint8> Bytes;
		FString Text;
		if (!FFileHelper::LoadFileToArray(Bytes, *GlbFile))
		{
			Data->Error = TEXT("GLB not found");
		}
		else if (MwParseGlb(Bytes, Data->Glb, Data->Error))
		{
			// Without a usable description every slot of the mesh gets the neutral material (counted as such).
			FString SlotsError;
			if (!FFileHelper::LoadFileToString(Text, *SlotsFile))
			{
				UE_LOG(LogMw, Warning, TEXT("material description %s not found"), *SlotsFile);
			}
			else if (!MwParseSlots(Text, Data->Slots, SlotsError))
			{
				UE_LOG(LogMw, Warning, TEXT("material description %s: %s"), *SlotsFile, *SlotsError);
			}
		}
		return Data;
	}));
}

/* Runtime step 35 P3c: the synchronous read of one model for the distant statics beyond the ring. The branches and
   their order are the ones of LaunchMesh above; the terrain branch is left out because no key of a cell plan is a
   terrain key (Data/MwCellPlan.cpp puts only models in Meshes and MeshesNoCollision) and a terrain key that ever
   came through falls back to its GLB in the cache, which is what the terrain of a cell looks like. Nothing here
   touches a UObject or a member that another thread writes: DataFiles, Paths and Content are shared read only, so
   the call is safe from a ParallelFor (World/MwDistantLandActor.cpp BuildStatics). */
bool UMwWorldSubsystem::LoadMeshForDistant(const FString& GlbKey, FMwGlbMesh& Out, TMap<FName, FMwSlotDesc>& OutSlots) const
{
	// The same key LaunchMesh works with: the refs of the plan are plain model keys, but a "#collision" key would
	// name the same model (BaseMeshKey above).
	const FString BaseKey = BaseMeshKey(GlbKey);
	if (DataFiles && Paths.bMeshesFromData && !BaseKey.StartsWith(TEXT("terrain/")))
	{
		// The NIF of the model in Data Files, built the way the Blender pipeline builds the GLB (MwNifMesh). The
		// particle systems of the NIF are not needed for a silhouette and are not built.
		const FString NifName = TEXT("meshes/") + FPaths::ChangeExtension(BaseKey, TEXT("nif"));
		TArray<uint8> Bytes;
		if (!DataFiles->Read(NifName, Bytes))
		{
			return false;
		}
		FMwNif Nif;
		FString Error;
		if (!MwParseNif(Bytes, Nif, Error))
		{
			return false;
		}
		return MwNifToMesh(Nif, Out, OutSlots, Error);
	}
	// The GLB of the cache. A missing or unreadable material description is not a failure: the silhouette is one flat
	// tint and takes no texture at all (LaunchMesh only logs a warning in that case).
	TArray<uint8> Bytes;
	FString Error;
	if (!FFileHelper::LoadFileToArray(Bytes, *Paths.MeshPath(BaseKey)))
	{
		return false;
	}
	if (!MwParseGlb(Bytes, Out, Error))
	{
		return false;
	}
	FString Text;
	FString SlotsError;
	if (FFileHelper::LoadFileToString(Text, *Paths.MaterialDescPath(BaseKey)))
	{
		MwParseSlots(Text, OutSlots, SlotsError);
	}
	return true;
}

namespace
{
	// The normal map of a loaded texture (runtime step 33): from its top mip, with X moved to the red byte, so the
	// material reads the normal as rgb. Leaves Normal empty when the top mip cannot be read.
	// The probe of a learned normal map (runtime step 33, DeepBump or PBRify): <cache>/materials/db/<key>.png or
	// <cache>/materials/pb/<key>.png when the tool made it, else the colour of the top mip goes to
	// <cache>/materials/src/<key>.png for the tool and the luminance normal is used for this run.
	FString MaterialFile(const FString& Root, const TCHAR* Kind, const FString& Key)
	{
		return Root / TEXT("materials") / Kind / Key.Replace(TEXT("/"), TEXT("__")) + TEXT(".png");
	}

	void SaveSource(const FMwImageMip& Top, const FString& File)
	{
		if (FPaths::FileExists(File))
		{
			return;
		}
		TArray64<uint8> Png;
		if (MwEncodePng(Top, Png))
		{
			IFileManager::Get().MakeDirectory(*FPaths::GetPath(File), true);
			FFileHelper::SaveArrayToFile(Png, *File);
		}
	}

	void BuildNormalOf(const FMwImageMip* Top, FMwImage& Normal)
	{
		if (!Top || !MwBuildNormalMap(*Top, 1.f, Normal))
		{
			Normal = FMwImage();
			return;
		}
		for (FMwImageMip& Mip : Normal.Mips)
		{
			for (int32 I = 0; I + 3 < Mip.Bgra.Num(); I += 4)
			{
				Swap(Mip.Bgra[I], Mip.Bgra[I + 2]);
			}
		}
	}

	// Vertical stripes 16 texels wide tilted left and right: on any surface the light must show them.
	void BuildTestNormal(FMwImage& Normal)
	{
		FMwImageMip Mip;
		Mip.Width = 128;
		Mip.Height = 128;
		Mip.Bgra.SetNumUninitialized(Mip.Width * Mip.Height * 4);
		for (int32 Y = 0; Y < Mip.Height; ++Y)
		{
			for (int32 X = 0; X < Mip.Width; ++X)
			{
				const int32 I = (Y * Mip.Width + X) * 4;
				const bool bLeft = (X / 16) % 2 == 0;
				// Bytes B, G, R, A with red = X as the material reads it: (+-0.7, 0, 0.71).
				Mip.Bgra[I] = 218;
				Mip.Bgra[I + 1] = 128;
				Mip.Bgra[I + 2] = bLeft ? 38 : 217;
				Mip.Bgra[I + 3] = 255;
			}
		}
		Normal = FMwImage();
		Normal.Mips.Add(MoveTemp(Mip));
		MwBuildMips(Normal);
	}

	void BuildNormalOf(const FMwLoadedTexture& Loaded, FMwImage& Normal, const FString& Root, const FString& Key, bool bTest, int32 Source)
	{
		if (bTest)
		{
			BuildTestNormal(Normal);
			return;
		}
		// Source 0 has no learned PNG at all: the luminance of the colour is the normal map.
		const TCHAR* Folder = MwLearnedNormalFolder(Source);
		TArray<uint8> Learned;
		FString Error;
		if (Folder && FFileHelper::LoadFileToArray(Learned, *MaterialFile(Root, Folder, Key)) && MwDecodePng(Learned, Normal, Error))
		{
			return;
		}
		Normal = FMwImage();
		if (Loaded.Format == PF_Unknown)
		{
			if (Loaded.Image.Mips.Num() > 0)
			{
				SaveSource(Loaded.Image.Mips[0], MaterialFile(Root, TEXT("src"), Key));
			}
			BuildNormalOf(Loaded.Image.Mips.Num() > 0 ? &Loaded.Image.Mips[0] : nullptr, Normal);
			return;
		}
		if (Loaded.Blocks.Num() == 0)
		{
			return;
		}
		FMwDds Dds;
		Dds.Format = Loaded.Format == PF_DXT1 ? EMwDdsFormat::BC1 : Loaded.Format == PF_DXT3 ? EMwDdsFormat::BC2 : EMwDdsFormat::BC3;
		FMwDdsMip& Mip = Dds.Mips.AddDefaulted_GetRef();
		Mip.Width = Loaded.Blocks[0].Width;
		Mip.Height = Loaded.Blocks[0].Height;
		Mip.Data = Loaded.Blocks[0].Blocks;
		FMwImageMip Top;
		Top.Width = Mip.Width;
		Top.Height = Mip.Height;
		if (MwDecodeDdsMip(Dds, 0, Top.Bgra, Error))
		{
			SaveSource(Top, MaterialFile(Root, TEXT("src"), Key));
			BuildNormalOf(&Top, Normal);
		}
	}
}

namespace
{
	// Every mip of a built normal map as BC5 blocks (runtime step 33 M3, a quarter of the BGRA memory); the image is freed.
	// A mip that does not encode leaves the BGRA image as it was.
	void EncodeNormalBc5(FMwImage& Normal, TArray<FMwCompressedMip>& Out)
	{
		Out.Reset();
		for (const FMwImageMip& Mip : Normal.Mips)
		{
			FMwCompressedMip& Blocks = Out.AddDefaulted_GetRef();
			Blocks.Width = Mip.Width;
			Blocks.Height = Mip.Height;
			if (!MwEncodeBc5(Mip, Blocks.Blocks))
			{
				Out.Reset();
				return;
			}
		}
		Normal = FMwImage();
	}

	// The version of the normal builder and the BC5 encoder in the stamp of the cache: a change of either rebuilds
	// every cached normal map.
	constexpr uint32 NormalCacheVersion = 1;
	// The version of the height builder and the BC4 encoder in the stamp of the height cache (runtime step 34).
	constexpr uint32 HeightCacheVersion = 1;

	// CRC32 of the top mip of the colour texture as it was read: a mod that replaces the texture changes it.
	uint32 SourceCrcOf(const FMwLoadedTexture& Loaded)
	{
		if (Loaded.Format != PF_Unknown && Loaded.Blocks.Num() > 0)
		{
			return FCrc::MemCrc32(Loaded.Blocks[0].Blocks.GetData(), Loaded.Blocks[0].Blocks.Num());
		}
		if (Loaded.Image.Mips.Num() > 0)
		{
			return FCrc::MemCrc32(Loaded.Image.Mips[0].Bgra.GetData(), Loaded.Image.Mips[0].Bgra.Num());
		}
		return 0;
	}

	// The normal map of a texture through the disk cache (runtime step 33 M3b): <cache>/materials/bc5/<key>.dds when
	// its stamp matches the colour texture and the source of the normal (the learned PNG of the folder of the NormalSource
	// wins over the luminance), else built, encoded as BC5 and written there. The test stripes and the BGRA A/B skip the cache.
	// The BGRA mips of a texture as read (blocks decoded from the top mip, the chain built again): a mod's normal map.
	bool DecodeAll(const FMwLoadedTexture& Loaded, FMwImage& Out)
	{
		Out = FMwImage();
		if (Loaded.Format == PF_Unknown)
		{
			Out = Loaded.Image;
			return Out.Mips.Num() > 0;
		}
		if (Loaded.Blocks.Num() == 0)
		{
			return false;
		}
		FMwDds Dds;
		Dds.Format = Loaded.Format == PF_DXT1 ? EMwDdsFormat::BC1 : Loaded.Format == PF_DXT3 ? EMwDdsFormat::BC2 : EMwDdsFormat::BC3;
		FMwDdsMip& Mip = Dds.Mips.AddDefaulted_GetRef();
		Mip.Width = Loaded.Blocks[0].Width;
		Mip.Height = Loaded.Blocks[0].Height;
		Mip.Data = Loaded.Blocks[0].Blocks;
		FMwImageMip Top;
		Top.Width = Mip.Width;
		Top.Height = Mip.Height;
		FString Error;
		if (!MwDecodeDdsMip(Dds, 0, Top.Bgra, Error))
		{
			return false;
		}
		Out.Mips.Add(MoveTemp(Top));
		MwBuildMips(Out);
		return true;
	}

	// Whether decoded mips look like a tangent space normal map: the mean of the smallest mip close to (128, 128, 255).
	// Morrowind's own names end with _n for other things (TX_B_N_Breton_M_N is the neck of a body), so the name alone
	// does not say it, as OpenMW's "auto use object normal maps" (off by default) knows.
	bool LooksLikeNormalMap(const FMwImage& Image)
	{
		if (Image.Mips.Num() == 0 || Image.Mips.Last().Bgra.Num() < 4)
		{
			return false;
		}
		const TArray<uint8>& Px = Image.Mips.Last().Bgra;
		double B = 0.0, G = 0.0, R = 0.0;
		const int32 Count = Px.Num() / 4;
		for (int32 I = 0; I < Count; ++I)
		{
			B += Px[I * 4];
			G += Px[I * 4 + 1];
			R += Px[I * 4 + 2];
		}
		B /= Count;
		G /= Count;
		R /= Count;
		return B >= 200.0 && FMath::Abs(R - 128.0) <= 40.0 && FMath::Abs(G - 128.0) <= 40.0;
	}

	// The <name>_n map of a mod next to the colour texture, else <name>_nh (its alpha is a height, unused): OpenMW's
	// convention, rgb = normal * 0.5 + 0.5 with +Y up, the convention the material reads. Only a file that looks like a
	// normal map counts. Out: its BGRA mips and the CRC of its top mip for the stamp of the cache.
	bool LoadModNormal(const FMwDataFiles& Files, const FString& Name, FMwImage& Out, uint32& OutCrc)
	{
		const FString Base = FPaths::GetBaseFilename(Name, false);
		for (const TCHAR* Suffix : {TEXT("_n"), TEXT("_nh")})
		{
			FMwLoadedTexture Loaded;
			FString Error;
			if (MwLoadTexture(Files, Base + Suffix + TEXT(".dds"), Loaded, Error) && DecodeAll(Loaded, Out) && LooksLikeNormalMap(Out))
			{
				OutCrc = SourceCrcOf(Loaded);
				return true;
			}
		}
		Out = FMwImage();
		return false;
	}

	void BuildNormalCached(const FMwDataFiles* Files, const FString& TextureName, const FMwLoadedTexture& Loaded, FMwImage& Normal,
		TArray<FMwCompressedMip>& NormalBc5, bool& bCached, const FString& Root, const FString& Key, bool bTest, bool bBc5, int32 Source)
	{
		FMwImage ModNormal;
		uint32 ModCrc = 0;
		const bool bMod = !bTest && Files && LoadModNormal(*Files, TextureName, ModNormal, ModCrc);
		if (bTest || !bBc5)
		{
			if (bMod)
			{
				Normal = MoveTemp(ModNormal);
			}
			else
			{
				BuildNormalOf(Loaded, Normal, Root, Key, bTest, Source);
			}
			if (bBc5)
			{
				EncodeNormalBc5(Normal, NormalBc5);
			}
			return;
		}
		const FString Name = Key.Replace(TEXT("/"), TEXT("__"));
		const FString CacheFile = Root / TEXT("materials") / TEXT("bc5") / Name + TEXT(".dds");
		FMwNormalStamp Want;
		Want.SourceCrc = bMod ? ModCrc : SourceCrcOf(Loaded);
		const TCHAR* Folder = MwLearnedNormalFolder(Source);
		Want.Kind = MwNormalKind(bMod, Source, Folder && FPaths::FileExists(MaterialFile(Root, Folder, Key)));
		Want.Version = NormalCacheVersion;
		TArray<uint8> Bytes;
		if (FFileHelper::LoadFileToArray(Bytes, *CacheFile, FILEREAD_Silent) && MwReadNormalCache(Bytes, Want, NormalBc5))
		{
			bCached = true;
			return;
		}
		if (bMod)
		{
			Normal = MoveTemp(ModNormal);
		}
		else
		{
			BuildNormalOf(Loaded, Normal, Root, Key, false, Source);
		}
		EncodeNormalBc5(Normal, NormalBc5);
		TArray<uint8> Out;
		if (NormalBc5.Num() > 0 && MwWriteNormalCache(NormalBc5, Want, Out))
		{
			// A temporary name and a move: a reader on another task never sees half a file.
			const FString Temp = CacheFile + FString::Printf(TEXT(".%u.tmp"), FPlatformTLS::GetCurrentThreadId());
			IFileManager::Get().MakeDirectory(*FPaths::GetPath(CacheFile), true);
			if (FFileHelper::SaveArrayToFile(Out, *Temp) && !IFileManager::Get().Move(*CacheFile, *Temp, true, true))
			{
				IFileManager::Get().Delete(*Temp, false, true, true);
			}
		}
	}
}

const TCHAR* MwLearnedNormalFolder(int32 Source)
{
	if (Source == 1)
	{
		return TEXT("db");
	}
	if (Source == 2)
	{
		return TEXT("pb");
	}
	return nullptr;
}

uint32 MwNormalKind(bool bMod, int32 Source, bool bLearnedFile)
{
	if (bMod)
	{
		return 3;
	}
	if (bLearnedFile && Source == 1)
	{
		return 2;
	}
	if (bLearnedFile && Source == 2)
	{
		return 4;
	}
	return 1;
}

void MwNormalForTexture(const FMwDataFiles* Files, const FString& Name, const FMwLoadedTexture& Loaded, const FString& Root,
	const FString& Key, bool bTest, bool bBc5, int32 Source, FMwImage& Normal, TArray<FMwCompressedMip>& NormalBc5, bool& bCached)
{
	bCached = false;
	BuildNormalCached(Files, Name, Loaded, Normal, NormalBc5, bCached, Root, Key, bTest, bBc5, Source);
}

void MwHeightForTexture(const FMwLoadedTexture& Loaded, const FString& Root, const FString& Key, TArray<FMwCompressedMip>& OutBc4,
	bool& bCached)
{
	bCached = false;
	OutBc4.Reset();
	const FString Png = MaterialFile(Root, TEXT("ph"), Key);
	if (!FPaths::FileExists(Png))
	{
		return;
	}
	const FString CacheFile = Root / TEXT("materials") / TEXT("bc4") / Key.Replace(TEXT("/"), TEXT("__")) + TEXT(".dds");
	FMwNormalStamp Want;
	Want.SourceCrc = SourceCrcOf(Loaded);
	Want.Kind = 5; // a height PNG of <cache>/materials/ph
	Want.Version = HeightCacheVersion;
	TArray<uint8> Bytes;
	if (FFileHelper::LoadFileToArray(Bytes, *CacheFile, FILEREAD_Silent) && MwReadNormalCache(Bytes, Want, OutBc4, PF_BC4))
	{
		bCached = true;
		return;
	}
	TArray<uint8> PngBytes;
	FMwImage Image;
	FString Error;
	if (!FFileHelper::LoadFileToArray(PngBytes, *Png, FILEREAD_Silent) || !MwDecodePng(PngBytes, Image, Error))
	{
		OutBc4.Reset();
		return;
	}
	for (const FMwImageMip& Mip : Image.Mips)
	{
		FMwCompressedMip& Blocks = OutBc4.AddDefaulted_GetRef();
		Blocks.Width = Mip.Width;
		Blocks.Height = Mip.Height;
		if (!MwEncodeBc4(Mip, Blocks.Blocks))
		{
			OutBc4.Reset();
			return;
		}
	}
	TArray<uint8> Out;
	if (OutBc4.Num() > 0 && MwWriteNormalCache(OutBc4, Want, Out, PF_BC4))
	{
		// A temporary name and a move: a reader on another task never sees half a file.
		const FString Temp = CacheFile + FString::Printf(TEXT(".%u.tmp"), FPlatformTLS::GetCurrentThreadId());
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(CacheFile), true);
		if (FFileHelper::SaveArrayToFile(Out, *Temp) && !IFileManager::Get().Move(*CacheFile, *Temp, true, true))
		{
			IFileManager::Get().Delete(*Temp, false, true, true);
		}
	}
}

UMwWorldSubsystem::FBakeResult UMwWorldSubsystem::BakeNormals() const
{
	FBakeResult Result;
	if (!DataFiles)
	{
		return Result;
	}
	// One name per texture key, as a material would ask for it: the DDS first, as MwLoadTexture prefers it.
	TMap<FString, FString> ByKey;
	for (const TCHAR* Extension : {TEXT("dds"), TEXT("tga"), TEXT("bmp")})
	{
		for (FString Name : DataFiles->List(TEXT("textures"), Extension))
		{
			const FString Key = MwTextureKey(Name);
			// A plain name as a mesh gives it; a name in a subfolder (ProjectAtlas: textures/atl/) keeps textures/, as
			// MwLoadTexture takes a name with a folder as it stands.
			const FString Plain = Name.RightChop(9);
			if (Name.StartsWith(TEXT("textures/")) && !Plain.Contains(TEXT("/")))
			{
				Name = Plain;
			}
			ByKey.FindOrAdd(Key, Name);
		}
	}
	TArray<FString> Keys;
	TArray<FString> Names;
	for (const TPair<FString, FString>& Pair : ByKey)
	{
		Keys.Add(Pair.Key);
		Names.Add(Pair.Value);
	}
	Result.Textures = Keys.Num();
	const double Start = FPlatformTime::Seconds();
	const TSharedPtr<const FMwDataFiles> Files = DataFiles;
	const FString Root = Paths.Root;
	const int32 NormalSource = MwGfx::Current().NormalSource;
	std::atomic<int32> Cached{0};
	std::atomic<int32> Built{0};
	std::atomic<int32> Failed{0};
	// Batches of 16: a large atlas takes some hundred MB while its normal map is built, so not every core at once.
	constexpr int32 Batch = 16;
	for (int32 Base = 0; Base < Keys.Num(); Base += Batch)
	{
		ParallelFor(FMath::Min(Batch, Keys.Num() - Base), [&](int32 Index)
		{
			const int32 I = Base + Index;
			FMwLoadedTexture Loaded;
			FString Error;
			if (!MwLoadTexture(*Files, Names[I], Loaded, Error))
			{
				if (++Failed <= 30)
				{
					UE_LOG(LogMw, Display, TEXT("materials_bake: %s does not load: %s"), *Names[I], *Error);
				}
				return;
			}
			FMwImage Normal;
			TArray<FMwCompressedMip> Bc5;
			bool bCached = false;
			MwNormalForTexture(Files.Get(), Names[I], Loaded, Root, Keys[I], false, true, NormalSource, Normal, Bc5, bCached);
			if (Bc5.Num() == 0)
			{
				if (++Failed <= 30)
				{
					UE_LOG(LogMw, Display, TEXT("materials_bake: %s has no normal map (format %d, %d mips)"), *Names[I],
						int32(Loaded.Format), Loaded.Format != PF_Unknown ? Loaded.Blocks.Num() : Loaded.Image.Mips.Num());
				}
				return;
			}
			++(bCached ? Cached : Built);
		});
		if ((Base / Batch) % 32 == 0)
		{
			UE_LOG(LogMw, Display, TEXT("materials_bake: %d of %d, %.0f s"), Base, Keys.Num(), FPlatformTime::Seconds() - Start);
		}
	}
	Result.Cached = Cached.load();
	Result.Built = Built.load();
	Result.Failed = Failed.load();
	Result.Seconds = FPlatformTime::Seconds() - Start;
	return Result;
}

void UMwWorldSubsystem::LaunchTexture(const FString& Key, const FString& Name)
{
	if (Textures.Contains(Key) || FailedTextures.Contains(Key) || TextureTasks.Contains(Key))
	{
		return;
	}
	if (DataFiles && Paths.bTexturesFromData)
	{
		// Data Files are shared and read only: the task reads them without locks.
		const TSharedPtr<const FMwDataFiles> Files = DataFiles;
		const bool bMaterials = MwGfx::Current().bMaterials;
		const bool bNormalTest = MwGfx::Current().bNormalTest;
		const bool bNormalBc5 = MwGfx::Current().bNormalBc5;
		const int32 NormalSource = MwGfx::Current().NormalSource;
		const bool bHeight = MwGfx::Current().bHeight;
		const FString Root = Paths.Root;
		TextureTasks.Add(Key, UE::Tasks::Launch(UE_SOURCE_LOCATION, [Files, Name, bMaterials, bNormalTest, bNormalBc5, NormalSource, bHeight, Root, Key]()
		{
			TSharedPtr<FTextureData> Data = MakeShared<FTextureData>();
			FMwLoadedTexture Loaded;
			if (MwLoadTexture(*Files, Name, Loaded, Data->Error))
			{
				if (bMaterials)
				{
					MwNormalForTexture(Files.Get(), Name, Loaded, Root, Key, bNormalTest, bNormalBc5, NormalSource, Data->Normal, Data->NormalBc5,
						Data->bNormalCached);
					// The height map of the parallax of runtime step 34, only for the textures that get parallax.
					if (bHeight && MwHeightScaleOf(Key) > 0.f)
					{
						MwHeightForTexture(Loaded, Root, Key, Data->HeightBc4, Data->bHeightCached);
					}
				}
				Data->Info = Loaded.Info;
				Data->Loaded = MoveTemp(Loaded);
			}
			return Data;
		}));
		return;
	}
	const FString Png = Paths.TexturePngPath(Key);
	const FString InfoFile = Paths.TextureInfoPath(Key);
	TextureTasks.Add(Key, UE::Tasks::Launch(UE_SOURCE_LOCATION, [Png, InfoFile]()
	{
		TSharedPtr<FTextureData> Data = MakeShared<FTextureData>();
		TArray<uint8> Bytes;
		FString Text;
		if (!FFileHelper::LoadFileToArray(Bytes, *Png) || !FFileHelper::LoadFileToString(Text, *InfoFile))
		{
			Data->Error = TEXT("PNG or its description not found");
		}
		else if (MwDecodePng(Bytes, Data->Image, Data->Error))
		{
			MwParseTextureInfo(Text, Data->Info, Data->Error);
		}
		return Data;
	}));
}

bool UMwWorldSubsystem::TexturesResolved(const FMeshData& Data) const
{
	for (const TPair<FName, FMwSlotDesc>& Slot : Data.Slots)
	{
		if (Slot.Value.Texture.IsEmpty())
		{
			continue;
		}
		const FString Key = MwTextureKey(Slot.Value.Texture);
		if (!Textures.Contains(Key) && !FailedTextures.Contains(Key))
		{
			return false;
		}
	}
	return true;
}

bool UMwWorldSubsystem::MeshResolved(const FString& Key) const
{
	return Meshes.Contains(Key) || FailedMeshes.Contains(Key);
}

bool UMwWorldSubsystem::StepTexture()
{
	for (auto It = TextureTasks.CreateIterator(); It; ++It)
	{
		if (!It.Value().IsCompleted())
		{
			continue;
		}
		const FString Key = It.Key();
		const TSharedPtr<FTextureData> Data = It.Value().GetResult();
		It.RemoveCurrent();
		UTexture2D* Texture = nullptr;
		if (Data.IsValid() && Data->Error.IsEmpty())
		{
			if (!Data->Loaded.IsSet())
			{
				Texture = FMwTextureBuilder::Build(Data->Image, Key);
			}
			else if (Data->Loaded->Format != PF_Unknown)
			{
				Texture = FMwTextureBuilder::BuildCompressed(Data->Loaded->Format, Data->Loaded->Blocks, Key);
				Stats.TexturesBc += Texture ? 1 : 0;
			}
			else
			{
				Texture = FMwTextureBuilder::Build(Data->Loaded->Image, Key);
				Stats.TexturesRgba += Texture ? 1 : 0;
				Stats.TexturesUnpacked += Texture && Data->Loaded->bUnpacked ? 1 : 0;
			}
		}
		if (!Texture)
		{
			UE_LOG(LogMw, Warning, TEXT("texture %s: %s"), *Key, Data.IsValid() && !Data->Error.IsEmpty() ? *Data->Error : TEXT("load failed"));
			FailedTextures.Add(Key);
			++Stats.TexturesFailed;
			return true;
		}
		Textures.Add(Key, Texture);
		TextureInfos.Add(Key, Data->Info);
		if (Data->NormalBc5.Num() > 0)
		{
			if (UTexture2D* Normal = FMwTextureBuilder::BuildCompressed(PF_BC5, Data->NormalBc5, TEXT("N_") + Key))
			{
				NormalTextures.Add(Key, Normal);
				++(Data->bNormalCached ? Stats.NormalsCached : Stats.NormalsBuilt);
			}
		}
		else if (Data->Normal.Mips.Num() > 0)
		{
			if (UTexture2D* Normal = FMwTextureBuilder::BuildLinear(Data->Normal, TEXT("N_") + Key))
			{
				NormalTextures.Add(Key, Normal);
			}
		}
		if (Data->HeightBc4.Num() > 0)
		{
			if (UTexture2D* Height = FMwTextureBuilder::BuildCompressed(PF_BC4, Data->HeightBc4, TEXT("H_") + Key))
			{
				HeightTextures.Add(Key, Height);
				++(Data->bHeightCached ? Stats.HeightsCached : Stats.HeightsBuilt);
			}
		}
		++Stats.Textures;
		return true;
	}
	return false;
}

bool UMwWorldSubsystem::StepMesh()
{
	for (auto It = MeshesWaiting.CreateIterator(); It; ++It)
	{
		if (!TexturesResolved(*It.Value()))
		{
			continue;
		}
		const FString Key = It.Key();
		const TSharedPtr<FMeshData> Data = It.Value();
		It.RemoveCurrent();
		if (Data->bParticlesOnly)
		{
			// A model of particles and an editor marker: no mesh is built, the particles of the model are drawn by
			// the component of the cell (runtime step 31 portion 4b).
			FBuiltMesh Built;
			Built.Particles = Data->Particles;
			Meshes.Add(Key, MoveTemp(Built));
			++Stats.Meshes;
			return true;
		}
		FString Error;
		// nullptr also for a mesh without triangles: nothing to show, its refs are dropped and counted.
		// Only a mesh some job uses with collision keeps the CPU copy of its triangles. A cell that needs collision on
		// a mesh built without it later gets a variant built with it (CollisionMeshKey). The body is cooked when a
		// colliding component first uses the mesh (CookBody).
		const bool bCpuCopy = WantsCollision(Key) || CVarCpuCopyAll.GetValueOnGameThread() != 0;
		UStaticMesh* Mesh = FMwMeshBuilder::Build(GetWorld(), Data->Glb, bCpuCopy ? EMwMeshCollision::Deferred : EMwMeshCollision::None, Error);
		Stats.CpuMeshes += bCpuCopy && Mesh;
		if (!Mesh)
		{
			UE_LOG(LogMw, Error, TEXT("mesh %s: %s"), *Key, *Error);
			FailedMeshes.Add(Key);
			++Stats.MeshesFailed;
			return true;
		}
		FBuiltMesh Built;
		Built.Mesh = Mesh;
		Built.bCameraOnlyCollision = Data->Glb.bCameraOnlyCollision;
		Built.Particles = Data->Particles;
		for (const FStaticMaterial& Slot : Mesh->GetStaticMaterials())
		{
			const FMwSlotDesc* Desc = Data->Slots.Find(Slot.MaterialSlotName);
			const FString TextureKey = Desc && !Desc->Texture.IsEmpty() ? MwTextureKey(Desc->Texture) : FString();
			UTexture2D* Texture = TextureKey.IsEmpty() ? nullptr : Textures.FindRef(TextureKey).Get();
			UMaterialInterface* Material = nullptr;
			if (!TextureKey.IsEmpty())
			{
				Built.TextureKeys.AddUnique(TextureKey);
			}
			if (Texture)
			{
				const EMwAlpha Mode = MwAlphaMode(Desc->Alpha, TextureInfos.FindRef(TextureKey));
				FString InstanceKey = MwInstanceKey(TextureKey, Mode, Desc->bVertexColors);
				// The remaster surface of runtime step 33 when the texture has a normal map; else the classic one.
				UTexture2D* Normal = NormalTextures.FindRef(TextureKey).Get();
				if (Normal && Library.HasPbr(Mode))
				{
					const FString PbrKey = InstanceKey + TEXT("_pbr");
					FMwMaterialRule Rule = MwMaterialRuleOf(TextureKey, Data->bTerrainBuilt);
					const MwGfx::FSettings Gfx = MwGfx::Current();
					Rule.NormalStrength *= Gfx.NormalGain;
					if (!Gfx.bMaterialShading)
					{
						// The A/B of the normal maps alone: the shading of the classic parents.
						Rule.RoughBase = 0.85f;
						Rule.RoughRange = 0.f;
						Rule.Specular = 0.2f;
					}
					Rule.RoughRange *= Gfx.RoughSign;
					// The parallax of runtime step 34: an opaque stone, masonry or pavement surface with a height map is
					// drawn by M_MW_Opaque_Pom, under its own instance key.
					UTexture2D* Height = Gfx.bHeight ? HeightTextures.FindRef(TextureKey).Get() : nullptr;
					const float HeightScale = Height ? MwHeightScaleOf(TextureKey) * Gfx.HeightGain : 0.f;
					const FString PomKey = Height && HeightScale > 0.f && Mode == EMwAlpha::Opaque ? PbrKey + TEXT("_pom") : PbrKey;
					Material = Library.FindOrCreatePbr(PomKey, Mode, Desc->bVertexColors, Texture, Normal, Rule, Height, HeightScale,
						Gfx.HeightVSign);
					if (Material)
					{
						InstanceKey = PomKey;
					}
				}
				if (!Material)
				{
					Material = Library.FindOrCreate(InstanceKey, Mode, Desc->bVertexColors, Texture);
				}
				if (Material)
				{
					Built.InstanceKeys.AddUnique(InstanceKey);
				}
			}
			if (!Material)
			{
				Material = Library.Neutral();
				++Stats.NeutralSlots;
			}
			Built.Materials.Add(Material);
		}
		MeshObjects.Add(Mesh);
		Meshes.Add(Key, MoveTemp(Built));
		Stats.Instances = Library.NumInstances();
		++Stats.Meshes;
		Stats.MeshesNif += Data->bFromNif ? 1 : 0;
		Stats.TerrainBuilt += Data->bTerrainBuilt ? 1 : 0;
		return true;
	}
	return false;
}

const TMap<FString, TArray<FMwPlacedInstance>>& UMwWorldSubsystem::PlanGroups(const FMwCellPlan& Plan, const FCellJob::FGroupPart& Part)
{
	if (Part.bCollision)
	{
		return Plan.Meshes;
	}
	if (Part.bGroundcover)
	{
		return Plan.MeshesGroundcover;
	}
	return Part.bCastShadow ? Plan.MeshesNoCollision : Plan.MeshesNoShadow;
}

bool UMwWorldSubsystem::StepCell()
{
	for (int32 Index = 0; Index < CellJobs.Num(); ++Index)
	{
		FCellJob& Job = *CellJobs[Index];
		if (!Job.Plan.IsValid())
		{
			continue;
		}
		bool bAllResolved = Job.Plan->TerrainKey.IsEmpty() || MeshResolved(Job.Plan->TerrainKey);
		for (const FCellJob::FGroupPart& Part : Job.PendingGroups)
		{
			bAllResolved &= MeshResolved(Part.MeshKey);
		}
		for (const FMwPlacedDoor& Door : Job.Plan->Doors)
		{
			bAllResolved &= MeshResolved(Door.MeshKey);
		}
		for (const FMwPlacedSwingDoor& Door : Job.Plan->SwingDoors)
		{
			bAllResolved &= MeshResolved(Door.MeshKey);
		}
		for (FMwPlacedActivatable& Placed : Job.Activatables)
		{
			/* A reference that collides with its cooked mesh (AMwCell::UsesActivatableMeshCollision) stands here
			   with the plain render mesh: the loader launched it without CPU access, so CookBody has no triangles
			   to cook. Upgrade the key to the collision variant now that the render mesh is built: the variant is
			   launched with CPU access and resolved below like any other key. No recursion: the plain mesh has
			   CPU off, so CollisionMeshKey returns the variant, and a missing or failed mesh stays on the failure
			   branch below. */
			if (const FBuiltMesh* Built = Meshes.Find(Placed.MeshKey))
			{
				if (AMwCell::UsesActivatableMeshCollision(Built->Mesh, Placed))
				{
					const FString CollisionKey = CollisionMeshKey(Placed.MeshKey);
					if (CollisionKey != Placed.MeshKey)
					{
						Placed.MeshKey = CollisionKey;
						Job.MeshKeys.AddUnique(Placed.MeshKey);
						LaunchMesh(Placed.MeshKey);
					}
				}
			}
			bAllResolved &= MeshResolved(Placed.MeshKey);
		}
		if (!bAllResolved)
		{
			continue;
		}
		if (!Job.bSpawned)
		{
			Job.bSpawned = true;
			FActorSpawnParameters Params;
			const FString Name = Job.Interior.IsEmpty() ? FString::Printf(TEXT("MwCell_%d_%d"), Job.Grid.X, Job.Grid.Y) : FString(TEXT("MwInterior"));
			Params.Name = MakeUniqueObjectName(GetWorld(), AMwCell::StaticClass(), FName(*Name));
			AMwCell* Spawned = GetWorld()->SpawnActor<AMwCell>(AMwCell::StaticClass(), FTransform::Identity, Params);
			if (Spawned)
			{
				Spawned->Grid = Job.Grid;
				Spawned->InteriorFile = Job.Interior;
				Spawned->PlacementOffset = Job.WorldOffset;
				Spawned->Environment = Job.Plan->Interior;
				// A cell built outside the shadow distance rule starts with its meshes not casting: they are never built
				// with CastShadow on, so the rule does not rebuild the render state of every component of it on the
				// next frame (runtime step 20, portion 1).
				if (Job.Interior.IsEmpty())
				{
					Spawned->SetShadowsEnabled(InsideShadowRing(Job.Grid, ShadowCenter()));
				}
				Job.Cell = Spawned;
				return true;
			}
		}
		AMwCell* Cell = Job.Cell.Get();
		if (!Cell)
		{
			// Not spawned, or destroyed before the cell was complete.
			UE_LOG(LogMw, Error, TEXT("cell %s: actor not spawned or destroyed while building"), *Job.Key());
			Stats.Placed -= Job.Plan->Placed - Job.Dropped;
			++Stats.CellsFailed;
			CellJobs.RemoveAt(Index);
			return true;
		}
		if (Job.PendingGroups.Num() > 0)
		{
			const FCellJob::FGroupPart Part = Job.PendingGroups.Pop();
			const TArray<FMwPlacedInstance>& All = PlanGroups(*Job.Plan, Part)[Part.Key];
			const TArray<FMwPlacedInstance> Instances(All.GetData() + Part.Start, Part.Count);
			const FBuiltMesh* Group = Meshes.Find(Part.MeshKey);
			if (Group)
			{
				if (Group->Mesh)
				{
					if (UInstancedStaticMeshComponent* GroupComponent = Cell->AddMeshGroup(Group->Mesh, Group->Materials, Instances, Part.bCollision, Part.bCastShadow, Part.bGroundcover, Group->bCameraOnlyCollision))
					{
						/* QA-only mesh identity: tag the created group with its Morrowind mesh key so a blocker hit
						   can be told apart by name, e.g. a stair jamb against an ornamental cobweb. Tags only, no
						   collision behaviour changes. */
						if (!Part.MeshKey.IsEmpty())
						{
							GroupComponent->ComponentTags.Add(FName(*Part.MeshKey));
						}
					}
					if (Part.bCollision)
					{
						CookBody(Part.MeshKey, Group->Mesh);
					}
				}
				if (Group->Particles.IsValid())
				{
					Cell->AddParticles(Group->Particles, Instances, Job.Plan->Interior);
				}
			}
			else
			{
				Stats.DroppedRefs += Instances.Num();
				Stats.Placed -= Instances.Num();
				Job.Dropped += Instances.Num();
			}
			return true;
		}
		if (!Job.bTerrainDone)
		{
			Job.bTerrainDone = true;
			if (const FBuiltMesh* Built = Meshes.Find(Job.Plan->TerrainKey))
			{
				if (Built->Mesh)
				{
					Cell->AddTerrain(Built->Mesh, Built->Materials, Job.Plan->TerrainTransform);
					CookBody(Job.Plan->TerrainKey, Built->Mesh);
					/* Runtime step 37 W4: the shore foam of the remaster. The ocean of the island is one plane at UE Z = 0
					   (W0), so the coast of an exterior cell is the line where its LAND grid crosses 0. An interior has no
					   LAND record and its own water plane, and classic has no foam at all. */
					if (MwGfx::Current().bWater && Job.Interior.IsEmpty() && Content)
					{
						const TPair<int32, FMwEsmRecord>* LandRecord = Content->Lands.Find(Job.Grid);
						FMwEsmLand Land;
						if (LandRecord && MwEsmLandOf(LandRecord->Value, Land))
						{
							// Data/MwTerrain.cpp: 65 vertices along a cell edge, 8192 Morrowind units per cell, so 128 per vertex.
							const double StepCm = 128.0 * MwCoords::UnitsToCm;
							Cell->AddShoreFoam(MwShoreIsoLines(MwLandHeightsCm(Land), StepCm, 0.0), 0.0,
								Job.Plan->TerrainTransform.GetTranslation());
							}
						}
				}
			}
			return true;
		}
		if (Job.NextLight < Job.Plan->Lights.Num())
		{
			if (Cell->AddLight(Job.Plan->Lights[Job.NextLight++]))
			{
				++Stats.Lights;
			}
			else
			{
				// The light of the plan is still the one just tried.
				++Stats.Skipped.FindOrAdd(Job.Plan->Lights[Job.NextLight - 1].Light.Flags & MwLight::Negative ? TEXT("negative_light") : TEXT("exterior_light_off"));
			}
			return true;
		}
		if (Job.NextDoor < Job.Plan->Doors.Num())
		{
			// Doors are not in Placed: a door without its mesh is counted on its own.
			const FMwPlacedDoor& Door = Job.Plan->Doors[Job.NextDoor++];
			const FBuiltMesh* Built = Meshes.Find(Door.MeshKey);
			if (Built && Built->Mesh)
			{
				Cell->AddDoor(Built->Mesh, Built->Materials, Door, Job.StateKey);
				CookBody(Door.MeshKey, Built->Mesh);
				++Stats.Doors;
			}
			else
			{
				UE_LOG(LogMw, Warning, TEXT("cell %s: door to '%s' dropped, mesh %s failed"), *Job.Key(), *Door.Door.Cell, *Door.MeshKey);
				++Stats.DroppedDoors;
			}
			return true;
		}
		if (Job.NextSwingDoor < Job.Plan->SwingDoors.Num())
		{
			// A swing door is in Placed (it was an instance before runtime step 10): without its mesh it is a dropped reference.
			const FMwPlacedSwingDoor& Door = Job.Plan->SwingDoors[Job.NextSwingDoor++];
			const FBuiltMesh* Built = Meshes.Find(Door.MeshKey);
			if (Built && Built->Mesh)
			{
				Cell->AddSwingDoor(Built->Mesh, Built->Materials, Door, Job.StateKey);
				CookBody(Door.MeshKey, Built->Mesh);
				++Stats.SwingDoors;
			}
			else
			{
				UE_LOG(LogMw, Warning, TEXT("cell %s: swing door %s dropped, mesh %s failed"), *Job.Key(), *Door.Id, *Door.MeshKey);
				++Stats.DroppedRefs;
				--Stats.Placed;
				++Job.Dropped;
			}
			return true;
		}
		if (Job.NextActivatable < Job.Activatables.Num())
		{
			// Runtime step 22: one reference the player can activate per step, as a door is (World/MwActivatableComponent.h).
			const FMwPlacedActivatable& Placed = Job.Activatables[Job.NextActivatable++];
			const FBuiltMesh* Built = Meshes.Find(Placed.MeshKey);
			if (Built && Built->Mesh)
			{
				UMwActivatableComponent* BuiltItem = Cell->AddActivatable(Built->Mesh, Built->Materials, Placed, Job.StateKey);
				if (BuiltItem != nullptr && BuiltItem->bUsesMeshCollision)
				{
					/* The collision of a large ACTI is the triangles of its mesh (World/MwActivatableComponent.h):
					   cook the body through the shared cache; the component waits in the cell's PendingCollision
					   until StepCollision gives it back. */
					CookBody(Placed.MeshKey, Built->Mesh);
				}
				++Stats.Activatables;
				++Job.ActivatablesBuilt;
			}
			else
			{
				UE_LOG(LogMw, Warning, TEXT("cell %s: %s %s dropped, mesh %s failed"), *Job.Key(),
						 MwActivatableName(Placed.Kind), *Placed.Id, *Placed.MeshKey);
				++Stats.DroppedRefs;
				--Stats.Placed;
				++Job.Dropped;
			}
			// A model of particles only still stands: its flame is drawn by the component of the cell.
			if (Built && Built->Particles.IsValid())
			{
				const TArray<FMwPlacedInstance> One = {FMwPlacedInstance{Placed.Transform, Placed.BaseId}};
				Cell->AddParticles(Built->Particles, One, Job.Plan->Interior);
			}
			return true;
		}
		// The people of the cell wait for their model: the queue builds one per step of its own budget, and each
		// person appears when its model is ready (runtime step 14). The cell is not held up by them. With
		// mw.Npcs.Enable 0 they are counted but not built, which is how a frame with people is compared to one without.
		// The creatures of the cell (runtime step 15) go through the same queue: what stands behind a CREA or a LEVC
		// reference is known when its turn comes, so the job carries the reference and the seed of the reference.
		if (CVarNpcsEnabled.GetValueOnGameThread() != 0)
		{
			const int32 FirstActorJob = NpcJobs.Num();
			// The seed of a leveled reference names the cell by its key: "x,y" outside, its name inside. A person
			// carries the same key for the leveled lines of its inventory (Data/MwEquipment.h DressNpc, runtime
			// step 19): the same reference draws the same shirt every time the cell loads.
			const FString Seed = Job.Plan->Interior.IsSet() ? MwLeveled::CellKey(Job.Plan->Interior->Name)
																	: MwLeveled::CellKey(Job.Grid);
			/* -MWCombatPilot (runtime step 45 portion 3): a saved follow record whose actor has travelled to
			   another cell suppresses the original body here - the destination cell queues it from
			   TickActorFollows - and a record that still stands in this cell builds its job from the saved
			   Morrowind pose instead of the cell document's, keeping the reference scale the document wrote. */
			static const bool bFollowBodies = FParse::Param(FCommandLine::Get(), TEXT("MWCombatPilot"));
			const UMwWorldState* FollowState = bFollowBodies ? UMwWorldState::Get(GetWorld()) : nullptr;
			enum class EFollowPose : uint8
			{
				None,
				Relocated,
				SameCell
			};
			// The saved follow record of one reference of this cell, looked up by its number and base id:
			// Relocated when the actor stands in another cell now (no body here), SameCell with the saved
			// pose in OutTransform when it still stands in this cell, None when no record names the reference.
			auto FindFollowPose = [&](const FString& Id, const FString& BaseId, FTransform& OutTransform)
			{
				const uint64 RefNum = FCString::Strtoui64(*Id, nullptr, 10);
				for (const FMwActorFollow& Follow : FollowState->ActorFollowRecords())
				{
					if (Follow.OriginCell.Equals(Job.Key(), ESearchCase::IgnoreCase)
						&& Follow.BaseId.Equals(BaseId, ESearchCase::IgnoreCase)
						&& static_cast<uint64>(Follow.RefNum) == RefNum)
					{
						if (!Follow.CurrentCell.Equals(Job.Key(), ESearchCase::IgnoreCase))
						{
							return EFollowPose::Relocated;
						}
						// Same cell: the saved pose wins over the document's; the reference scale
						// stays the one the document wrote.
						OutTransform = MwCoords::RefTransform(Follow.CurrentPosMw,
							FVector(0.0, 0.0, Follow.CurrentYawMw), 1.0);
						OutTransform.AddToTranslation(Job.WorldOffset);
						return EFollowPose::SameCell;
					}
				}
				return EFollowPose::None;
			};
			for (const FMwPlacedNpc& Npc : Job.Plan->Npcs)
			{
				FMwPlacedNpc Placed = Npc;
				if (FollowState != nullptr
					&& FindFollowPose(Npc.Id, Npc.BaseId, Placed.Transform) == EFollowPose::Relocated)
				{
					// The actor stands in another cell now: no body here, the destination cell
					// queues it from TickActorFollows.
					continue;
				}
				FNpcJob Actor;
				Actor.CellKey = Job.Key();
				Actor.Placed = MoveTemp(Placed);
				Actor.Cell = TWeakObjectPtr<AMwCell>(Cell);
				Actor.SeedKey = Seed;
				NpcJobs.Add(MoveTemp(Actor));
			}
			for (const FMwPlacedCreature& Creature : Job.Plan->Creatures)
			{
				FTransform Transform = Creature.Transform;
				if (FollowState != nullptr
					&& FindFollowPose(Creature.Id, Creature.BaseId, Transform) == EFollowPose::Relocated)
				{
					// Creatures support the same cell only: a record that names another cell is left to
					// TickActorFollows, and no body is queued here.
					continue;
				}
				FNpcJob Actor;
				Actor.CellKey = Job.Key();
				Actor.Placed = {Creature.Id, Creature.BaseId, Transform, Creature.RefScale};
				Actor.Cell = TWeakObjectPtr<AMwCell>(Cell);
				Actor.bCreature = true;
				Actor.BaseId = Creature.BaseId;
				Actor.SeedKey = Seed;
				NpcJobs.Add(MoveTemp(Actor));
			}
			// Which cell these jobs belong to decides how fast the queue may run: an interior is waited for by the
			// loading screen, an island cell streams in during play (Pump).
			for (int32 ActorIndex = FirstActorJob; ActorIndex < NpcJobs.Num(); ++ActorIndex)
			{
				NpcJobs[ActorIndex].bInterior = !Job.Interior.IsEmpty();
			}
		}
		Stats.Npcs += Job.Plan->Npcs.Num();
		Stats.Creatures += Job.Plan->Creatures.Num();
		TArray<FString> Used;
		for (const FString& Key : Job.MeshKeys)
		{
			if (Meshes.Contains(Key))
			{
				Used.AddUnique(Key);
			}
		}
		CellMeshKeys.Add(Job.Key(), MoveTemp(Used));
		// The job leaves the queue before the broadcast: a handler may request more cells.
		if (Job.Interior.IsEmpty())
		{
			Cells.Add(Job.Grid, Cell);
		}
		else
		{
			Interiors.Add(Job.Interior, Cell);
		}
		bShadowsDirty = true;
		++Stats.CellsReady;
		// How many of the references of the cell got a component of their own, and how many the state of the world
		// had already taken out of it (runtime step 22).
		UE_LOG(LogMw, Display, TEXT("cell %s: %d activatable components (%d taken, not built)"), *Job.Key(),
				 Job.ActivatablesBuilt, Job.ActivatablesTaken);
		// Visible now, solid once its bodies are cooked (StepCollision).
		Cell->bComplete = true;
		// The instances the build left out because a script had disabled their record (step 25 portion 4): one
		// line per cell and record, so the log says what a flag that came before the load hid.
		Cell->LogHiddenAtBuild();
		UnsolidCells.Add(Cell);
		CellJobs.RemoveAt(Index);
		Stats.WallMs = (FPlatformTime::Seconds() - FirstRequestTime) * 1000.0;
		OnCellReady.Broadcast(Cell);
		return true;
	}
	return false;
}

void UMwWorldSubsystem::Pump(double BudgetMs)
{
	const double Start = FPlatformTime::Seconds();
	const bool bWasBusy = !IsIdle();
	// Background results: plans start their meshes, mesh data starts its textures. Cheap, no budget.
	for (int32 Index = CellJobs.Num() - 1; Index >= 0; --Index)
	{
		FCellJob& Job = *CellJobs[Index];
		if (Job.Plan.IsValid() || !Job.PlanTask.IsCompleted())
		{
			continue;
		}
		Job.Plan = Job.PlanTask.GetResult();
		if (!Job.Plan.IsValid())
		{
			++Stats.CellsFailed;
			CellJobs.RemoveAt(Index);
			continue;
		}
		Stats.Placed += Job.Plan->Placed;
		for (const TPair<FString, int32>& Pair : Job.Plan->Skipped)
		{
			Stats.Skipped.FindOrAdd(Pair.Key) += Pair.Value;
		}
		// Colliding groups in parts of mw.Load.CollisionChunk instances: turning collision on creates a body per
		// instance in one step, which must stay small.
		const int32 Chunk = FMath::Max(1, CVarCollisionChunk.GetValueOnGameThread());
		// The three groups of the plan: colliding, without collision, and the model of a light (no collision, no
		// shadow: it stands around its own light source, Data/MwCellPlan.h).
		for (int32 Group = 0; Group < 4; ++Group)
		{
			// Runtime step 38 G2d: the fourth group is the groundcover of a mod (Data/MwCellPlan.h).
			const bool bGroundcover = Group == 3;
			if (bGroundcover && !MwGfx::Current().bGrass)
			{
				continue;
			}
			const bool bCollision = Group == 0;
			const bool bCastShadow = Group != 2 && (!bGroundcover || MwGrassShadows());
			const TMap<FString, TArray<FMwPlacedInstance>>& Groups = Group == 0 ? Job.Plan->Meshes
				: (Group == 1 ? Job.Plan->MeshesNoCollision : (Group == 2 ? Job.Plan->MeshesNoShadow : Job.Plan->MeshesGroundcover));
			for (const TPair<FString, TArray<FMwPlacedInstance>>& Pair : Groups)
			{
				const FString MeshKey = bCollision ? CollisionMeshKey(Pair.Key) : Pair.Key;
				const int32 Step = bCollision ? Chunk : FMath::Max(1, Pair.Value.Num());
				for (int32 First = 0; First < Pair.Value.Num(); First += Step)
				{
					Job.PendingGroups.Add({Pair.Key, MeshKey, bCollision, bCastShadow, bGroundcover, First, FMath::Min(Step, Pair.Value.Num() - First)});
				}
				Job.MeshKeys.AddUnique(MeshKey);
				LaunchMesh(MeshKey);
			}
		}
		// Terrain and doors collide: their keys are resolved in the plan itself.
		if (!Job.Plan->TerrainKey.IsEmpty())
		{
			Job.Plan->TerrainKey = CollisionMeshKey(Job.Plan->TerrainKey);
			Job.MeshKeys.AddUnique(Job.Plan->TerrainKey);
			LaunchMesh(Job.Plan->TerrainKey);
		}
		for (FMwPlacedDoor& Door : Job.Plan->Doors)
		{
			Door.MeshKey = CollisionMeshKey(Door.MeshKey);
			Job.MeshKeys.AddUnique(Door.MeshKey);
			LaunchMesh(Door.MeshKey);
		}
		for (FMwPlacedSwingDoor& Door : Job.Plan->SwingDoors)
		{
			Door.MeshKey = CollisionMeshKey(Door.MeshKey);
			Job.MeshKeys.AddUnique(Door.MeshKey);
			LaunchMesh(Door.MeshKey);
		}
		// Runtime step 22: the references the player can activate. The state of the world is asked here, on the game
		// thread, because a reference he has taken is not built at all - and its mesh is not even launched.
		const FString StateKey = Job.Plan->Interior.IsSet() ? MwLeveled::CellKey(Job.Plan->Interior->Name)
																 : MwLeveled::CellKey(Job.Grid);
		Job.StateKey = StateKey;
		UMwWorldState* WorldState = UMwWorldState::Get(GetWorld());
		Job.ActivatablesTaken = MwActivatablesToBuild(*Job.Plan,
			[WorldState, &StateKey](const FMwPlacedActivatable& Placed)
			{
				return WorldState && WorldState->IsTaken(StateKey, Placed.RefNum);
			}, Job.Activatables);
		for (FMwPlacedActivatable& Placed : Job.Activatables)
		{
			// The plain mesh of the group is the one to launch: a reference that collides with its cooked mesh
			// (World/MwCell.cpp: AMwCell::UsesActivatableMeshCollision) is upgraded to its collision variant later,
			// in StepCell, once the render mesh is built.
			Job.MeshKeys.AddUnique(Placed.MeshKey);
			LaunchMesh(Placed.MeshKey);
		}
		Stats.ActivatablesTaken += Job.ActivatablesTaken;
	}
	for (auto It = MeshTasks.CreateIterator(); It; ++It)
	{
		if (!It.Value().IsCompleted())
		{
			continue;
		}
		const TSharedPtr<FMeshData> Data = It.Value().GetResult();
		const FString Key = It.Key();
		It.RemoveCurrent();
		if (!Data.IsValid() || !Data->Error.IsEmpty())
		{
			UE_LOG(LogMw, Error, TEXT("mesh %s: %s"), *Key, Data.IsValid() ? *Data->Error : TEXT("load failed"));
			FailedMeshes.Add(Key);
			++Stats.MeshesFailed;
			continue;
		}
		for (const TPair<FName, FMwSlotDesc>& Slot : Data->Slots)
		{
			if (!Slot.Value.Texture.IsEmpty())
			{
				LaunchTexture(MwTextureKey(Slot.Value.Texture), Slot.Value.Texture);
			}
		}
		MeshesWaiting.Add(Key, Data);
	}
	// Game-thread items within the budget, at least one.
	bool bDidOne = false;
	while (!bDidOne || (FPlatformTime::Seconds() - Start) * 1000.0 < BudgetMs)
	{
		if (!StepTexture() && !StepMesh() && !StepCollision() && !StepCell())
		{
			break;
		}
		bDidOne = true;
	}
	// The people of the cells: a whole build costs more than a frame and puts work on the render thread as well, so
	// it goes through its phases (World/MwNpcBuilder.h) - the parts placed on a worker, one skeletal mesh and one
	// texture per frame, the instances up to the budget - and a person gets its component when its model is ready.
	// The actors of an interior are waited for by the loading screen (AMwGameMode does not lift it until the loader
	// is idle, and idle means every actor of the cell built), so their queue runs without the per-frame limits: one
	// phase per frame costs a heavy interior a whole second for nothing. The actors of island cells, which stream in
	// around the pawn during play, keep mw.Load.NpcBudgetMs and mw.Load.NpcPerFrame.
	bool bInteriorJobs = false;
	for (const FNpcJob& Job : NpcJobs)
	{
		if (Job.bInterior)
		{
			bInteriorJobs = true;
			break;
		}
	}
	const double NpcBudgetMs = bInteriorJobs ? double(CVarNpcInteriorBudgetMs.GetValueOnGameThread())
												: double(CVarNpcBudgetMs.GetValueOnGameThread());
	const int32 NpcPerFrame = bInteriorJobs ? CVarNpcInteriorPerFrame.GetValueOnGameThread()
												: CVarNpcPerFrame.GetValueOnGameThread();
	const int32 NpcPhaseLimit = bInteriorJobs ? 0 : 1;	// skeletal meshes and textures of one frame: 0 is no limit
	const int32 NpcSkinners = bInteriorJobs ? CVarNpcInteriorSkinners.GetValueOnGameThread() : 1;
	UMwNpcBuilder::FStepInfo NpcStep;
	NpcFrame = FNpcFrame();
	if (NpcBuilder)
	{
		NpcFrame.GtMs = NpcBuilder->Step(NpcBudgetMs, NpcStep, NpcPhaseLimit, NpcPhaseLimit, NpcSkinners);
		NpcFrame.Meshes = NpcStep.Meshes;
		NpcFrame.Textures = NpcStep.Textures;
		NpcFrame.Materials = NpcStep.Materials;
	}
	Stats.NpcBuildMs += NpcFrame.GtMs;
	const double NpcStart = FPlatformTime::Seconds();
	while ((NpcPerFrame <= 0 || NpcFrame.Shown < NpcPerFrame)
		&& (FPlatformTime::Seconds() - NpcStart) * 1000.0 < NpcBudgetMs)
	{
		if (!StepNpc())
		{
			break;
		}
		++NpcFrame.Shown;
	}
	Stats.GameThreadMs += (FPlatformTime::Seconds() - Start) * 1000.0;
	// Once per busy -> idle transition, whatever the last job was: a ready cell or a failed one.
	if (bWasBusy && IsIdle())
	{
		/* Runtime step 39 S4b: the map a travel left behind holds its materials, textures and meshes as unreachable
		   objects, and the engine only runs a reachability pass every GTimeBetweenPurgingPendingKillObjects seconds
		   (60.0 in UE 5.8, UnrealEngine.cpp:1777). Right after OpenLevel the render thread still has the draw lists
		   of the old scene, so a collector pass there counts those objects reachable; by the time the new scene is
		   built it has let them go. The first summary of a travelled world collects them then, which is where the
		   memory of the previous scene actually disappears (mw.load of the same cell held 534 material instances and
		   508 textures of the scene before it before this). */
		if (bTravelCollectPending)
		{
			bTravelCollectPending = false;
			FlushRenderingCommands();
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
			UE_LOG(LogMw, Display, TEXT("load: the objects of the map that went are collected"));
		}
		Stats.WallMs = (FPlatformTime::Seconds() - FirstRequestTime) * 1000.0;
		Stats.SolidCellsLoaded = 0;
		for (const TMap<FIntPoint, TObjectPtr<AMwCell>>::ElementType& Pair : Cells)
		{
			Stats.SolidCellsLoaded += Pair.Value && Pair.Value->IsSolid();
		}
		for (const TMap<FString, TObjectPtr<AMwCell>>::ElementType& Pair : Interiors)
		{
			Stats.SolidCellsLoaded += Pair.Value && Pair.Value->IsSolid();
		}
		UE_LOG(LogMw, Display, TEXT("load summary: %s"), *Stats.ToString());
		// Runtime step 44: the end of the build of a door transition.
		if (UMwGameInstance* DoorGame = GetWorld() ? Cast<UMwGameInstance>(GetWorld()->GetGameInstance()) : nullptr)
		{
			DoorGame->DoorTimingBuilt(Stats.WallMs, Stats.GameThreadMs - FirstRequestGameThreadMs);
		}
		// What the caches and the object hash hold at that moment: the counters of the memory leak of the dressed
		// people, next to the memory of the process (runtime step 19, portion 6).
		UE_LOG(LogMw, Display, TEXT("load summary mem: %s %s"), *LiveString(), *MemLineString());
	}
}

void UMwWorldSubsystem::QueueSave(const FString& Slot)
{
	// Spec 9 point 5: the request is kept until the end of the frame, after the script frame of Tick.
	SaveQueue.Add(Slot);
	UE_LOG(LogMw, Display, TEXT("save %s: queued for the end of the frame"), *Slot);
}

void UMwWorldSubsystem::Tick(float DeltaTime)
{
	if (!bConfigured)
	{
		return;
	}
	// What this frame spends on the people, counted for the line of a hitch (MwCellStreamer.cpp).
	NpcFrame = FNpcFrame();
	if (!IsIdle())
	{
		Pump(bStartupMode ? CVarStartupBudgetMs.GetValueOnGameThread() : CVarBudgetMs.GetValueOnGameThread());
	}
	// After the pump, which may have added the last actor of a cell and gone idle in the same frame.
	GroundActors();
	// Runtime step 25 portion 3: the scripts of the frame, after the loader and the actor grounding, the way
	// World::update of mwworld_worldimp.cpp runs the global scripts and the local scripts of the active cells.
	// Roadmap stage 9 portion S3, spec 6.2 point 3: a load holds them while the cells of the cell it saved are
	// built, the same wait the loading screen of a travel is.
	const UMwGameInstance* GameInstance = Cast<UMwGameInstance>(GetWorld()->GetGameInstance());
	/* Roadmap stage 9 portion S3, spec 6.2 point 3: a load holds them while the cells of the cell it saved are
	 built. Portion S5, spec 6.4: the main menu of the game holds them too, for as long as it is open. */
	const AMwGameMode* Mode = GetWorld()->GetAuthGameMode<AMwGameMode>();
	if ((!Mode || !Mode->IsEnteringOneWorldInterior()) && (GameInstance == nullptr || !GameInstance->WorldStanding()))
	{
		RunScripts(DeltaTime);
		// -MWCombatPilot (opt-in): the first generic hostile pursuit, after the scripts of the frame.
		TickCombatPursuit(DeltaTime);
		// Runtime step 45 portion 2: the saved follow records walk toward the player in their own cell.
		TickActorFollows(DeltaTime);
		// The yield to a stuck player: a stationary NPC the stuck player walks into steps aside. Not opt-in.
		TickYieldToPlayer(DeltaTime);
	}
	/* Spec 9 point 5: the saves asked for this frame are written here, after the script frame, so no global script
	   is caught in the middle of a run. A save the game will not take (spec 6.3) is refused here too, with the
	   reason on the screen and in the log. */
	for (const FString& Slot : SaveQueue)
	{
		FString Message;
		MwSaveGame::WriteSlot(GetWorld(), Slot, Message);
		if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(GetWorld()))
		{
			Ui->ShowMessage(Message);
		}
	}
	SaveQueue.Reset();
	SweepIfIdle();
	UpdateShadows();
	/* Runtime step 38 G2i: mw.grass.distance may change while the game runs. The material of a tuft takes GrassFar and
	   GrassNear from the cvar, not from the default of the material asset, so every registered grass material and every
	   grass component is written again when the number differs from the one applied. */
	MwApplyGrassDistance();
}

void UMwWorldSubsystem::UpdateShadows()
{
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!Pawn)
	{
		return;
	}
	// Chosen again when the lights change, the pawn changes cell or moves away from where they were chosen, or the
	// maximum changes. An interior is one cell: there the distance keeps the choice near the pawn.
	const FVector From = Pawn->GetActorLocation();
	const FIntPoint Grid = MwCoords::GridOf(MwCoords::ToMwPosition(From));
	const int32 Max = MwMaxShadowedLights();
	// The shadow distance rule of the meshes (runtime step 20, portion 1): every loaded cell is looked at, but only a
	// cell whose state changed touches its components, so this is cheap enough for every frame and a cell that has
	// just been built gets its rule on the next one.
	ApplyShadowDistance(Grid);
	// With every light shadowed (Max < 0) where the pawn is does not matter.
	const bool bMoved = Max >= 0 && (Grid != ShadowGrid || FVector::DistSquared(From, ShadowFrom) > FMath::Square(ShadowRefreshCm));
	if (bShadowsDirty || Max != ShadowMax || bMoved)
	{
		bShadowsDirty = false;
		ShadowGrid = Grid;
		ShadowMax = Max;
		ShadowFrom = From;
		MwApplyShadowPolicy(GetWorld(), From, Max);
	}
	/* Runtime step 38 G2i: who still fills the non-Nanite marking queue of the virtual shadow map. The engine prints its
	   warning on screen only when r.Shadow.Virtual.AllowScreenOverflowMessages is 1 (MwGfx::ApplyShadowOverflowMessages
	   turns it off in the packaged game); this line is the counter we keep in the log instead: the groups that are
	   shadow casters in the loaded cells and the tufts of the groundcover, which are not among them. */
	MwGfx::ApplyShadowOverflowMessages();
	static int32 ShadowCounterFrame = 0;
	if (++ShadowCounterFrame % 60 == 0)
	{
		int32 Casters = 0;
		int32 Loaded = 0;
		for (const TPair<FIntPoint, TObjectPtr<AMwCell>>& Pair : Cells)
		{
			if (Pair.Value)
			{
				++Loaded;
				Casters += Pair.Value->NumShadowCasters();
				}
			}
		UE_LOG(LogMw, Display, TEXT("vsm: %d shadow-casting mesh groups in %d loaded cells, %d grass tufts of the mod "
			"cast no shadow (mw.grass.shadows 0), mw.Shadow.Cells %d"), Casters, Loaded, MwGrassInstances(), CVarShadowCells.GetValueOnGameThread());
	}
}

float UMwWorldSubsystem::LoadProgress() const
{
	// The bar of the loading screen: the share of the cells asked for that stand solid in the world. A cell
	// is solid when its components are in and their collision bodies are cooked (AMwCell::IsSolid).
	if (Cells.Num() == 0)
	{
		return 0.0f;
	}
	int32 Solid = 0;
	for (const TPair<FIntPoint, TObjectPtr<AMwCell>>& Pair : Cells)
	{
		if (Pair.Value && Pair.Value->IsSolid())
		{
			++Solid;
		}
	}
	return FMath::Clamp(static_cast<float>(Solid) / static_cast<float>(Cells.Num()), 0.0f, 1.0f);
}

bool UMwWorldSubsystem::IsIdle() const
{
	return CellJobs.Num() == 0 && MeshTasks.Num() == 0 && MeshesWaiting.Num() == 0 && TextureTasks.Num() == 0
		&& CooksInFlight == 0 && UnsolidCells.Num() == 0 && NpcJobs.Num() == 0;
}

void UMwWorldSubsystem::CookBody(const FString& Key, UStaticMesh* Mesh)
{
	if (Bodies.Contains(Mesh))
	{
		return;
	}
	FBody& Body = Bodies.Add(Mesh, {EBody::Cooking, Key});
	UBodySetup* Setup = Mesh->GetBodySetup();
	if (!Setup)
	{
		Body.State = EBody::Failed;
		UE_LOG(LogMw, Warning, TEXT("mesh %s: no body setup, no collision"), *Key);
		++Stats.CollisionFailed;
		return;
	}
	if (CooksInFlight++ == 0)
	{
		CookingSince = FPlatformTime::Seconds();
	}
	// The triangles are copied here (GetCookInfo); cooking runs on a worker, the result comes back on the game
	// thread through the task graph. It may come back at once when there is nothing to cook.
	const TWeakObjectPtr<UStaticMesh> Weak = Mesh;
	Setup->CreatePhysicsMeshesAsync(FOnAsyncPhysicsCookFinished::CreateWeakLambda(this, [this, Weak](bool bCooked)
	{
		FinishBody(Weak, bCooked);
	}));
}

void UMwWorldSubsystem::FinishBody(TWeakObjectPtr<UStaticMesh> Weak, bool bCooked)
{
	if (--CooksInFlight == 0)
	{
		Stats.CollisionMs += (FPlatformTime::Seconds() - CookingSince) * 1000.0;
	}
	const UStaticMesh* Mesh = Weak.Get();
	FBody* Body = Mesh ? Bodies.Find(Mesh) : nullptr;
	if (!Body)
	{
		return;
	}
	const UBodySetup* Setup = Mesh->GetBodySetup();
	const bool bReady = bCooked && Setup && Setup->TriMeshGeometries.Num() > 0;
	Body->State = bReady ? EBody::Ready : EBody::Failed;
	if (!bReady)
	{
		// The cells using it are solid without it.
		UE_LOG(LogMw, Warning, TEXT("mesh %s: collision body not cooked, no collision"), *Body->Key);
		++Stats.CollisionFailed;
	}
}

bool UMwWorldSubsystem::StepCollision()
{
	for (int32 Index = 0; Index < UnsolidCells.Num(); ++Index)
	{
		AMwCell* Cell = UnsolidCells[Index].Get();
		if (!Cell)
		{
			// Unloaded before it became solid.
			UnsolidCells.RemoveAt(Index);
			return true;
		}
		for (int32 Pending = 0; Pending < Cell->PendingCollision.Num(); ++Pending)
		{
			UStaticMeshComponent* Component = Cast<UStaticMeshComponent>(Cell->PendingCollision[Pending].Get());
			const FBody* Body = Component ? Bodies.Find(Component->GetStaticMesh().Get()) : nullptr;
			if (Body && Body->State == EBody::Cooking)
			{
				continue;
			}
			Cell->PendingCollision.RemoveAtSwap(Pending);
			if (Body && Body->State == EBody::Ready)
			{
				/* A reference a script disabled while its body was cooking must not come back to life: the world
				   state marks its BaseId, and the component stays without collision (RegisterReferenceComponent
				   gives QueryAndPhysics back on `Enable`). */
				if (const UMwActivatableComponent* Activatable = Cast<UMwActivatableComponent>(Component);
					Activatable != nullptr && Activatable->bUsesMeshCollision)
				{
					const UMwWorldState* State = UMwWorldState::Get(GetWorld());
					if (State != nullptr && State->IsDisabled(Activatable->BaseId))
					{
						return true;
					}
				}
				// The body is cooked: creating the physics state does not cook on the game thread. It still creates a
				// body per instance of a group: groups are cut into parts of mw.Load.CollisionChunk.
				const double StepStart = FPlatformTime::Seconds();
				Component->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
				Stats.CollisionStepMaxMs = FMath::Max(Stats.CollisionStepMaxMs, (FPlatformTime::Seconds() - StepStart) * 1000.0);
			}
			return true;
		}
		if (Cell->IsSolid())
		{
			UnsolidCells.RemoveAt(Index);
			++Stats.SolidCellsTotal;
			return true;
		}
	}
	return false;
}

bool UMwWorldSubsystem::StepNpc()
{
	for (int32 Index = 0; Index < NpcJobs.Num(); ++Index)
	{
		FNpcJob& Job = NpcJobs[Index];
		AMwCell* Cell = Job.Cell.Get();
		if (!Cell)
		{
			// The cell went away before the actor's turn: the actor goes with it.
			NpcJobs.RemoveAtSwap(Index);
			return true;
		}
		if (!Content.IsValid() || !NpcBuilder)
		{
			NpcFailed(Job, Content.IsValid() ? TEXT("no Data Files to read the body parts from (-MWData)") : TEXT("no content: the record is not there"));
			NpcJobs.RemoveAtSwap(Index);
			return true;
		}
		if (Job.ModelKey.IsEmpty())
		{
			if (Job.bCreature)
			{
				FString Why;
				switch (ResolveCreature(Job, Why))
				{
				case ECreature::None:
					// The list drew nothing: its chance, or no entry of it reaches the level of the player. Not a
					// failure - OpenMW leaves the place empty just the same.
					UE_LOG(LogMw, Display, TEXT("cell %s: creature %s of %s: none (%s)"), *Job.CellKey, *Job.Placed.Id,
						*Job.BaseId, *Why);
					++Stats.LeveledNone;
					NpcJobs.RemoveAtSwap(Index);
					return true;
				case ECreature::Failed:
					NpcFailed(Job, Why);
					NpcJobs.RemoveAtSwap(Index);
					return true;
				case ECreature::Built:
					break;
				}
				if (Job.bBuiltAsNpc)
				{
					// The cattle of the vampire lairs: a creature reference whose list names a NPC_ record is dressed
					// by its race, as OpenMW dresses the NPC it made.
					const FMwEsmNpc* Record = Content->Npcs.Find(Job.BaseId);
					if (Record == nullptr)
					{
						NpcFailed(Job, TEXT("the leveled list names a NPC_ record that is not in the content"));
						NpcJobs.RemoveAtSwap(Index);
						return true;
					}
					const FMwEsmRace* Race = Content->Races.Find(Record->Race.ToLower());
					// The cattle of the vampire lairs are dressed like the people: what their record's inventory puts on.
					const MwEquipment::FDress Dress = MwEquipment::DressNpc(*Record, *Content, BodyRecords,
						MwLeveled::ReferenceSeed(Job.SeedKey, Job.Placed.Id));
					Job.ModelKey = NpcBuilder->Request(*Record, Race, BodyRecords, Dress, GetWorld());
				}
				else
				{
					const FMwEsmCreature* Record = Content->Creatures.Find(Job.BaseId);
					if (Record == nullptr || Record->Model.IsEmpty())
					{
						NpcFailed(Job, Record == nullptr ? TEXT("no CREA record in the content") : TEXT("the CREA record has no model"));
						NpcJobs.RemoveAtSwap(Index);
						return true;
					}
					// A creature NIF is its own skeleton: one model, shared by every reference that names it. The flag
					// of the record belongs to the key, because a Bipedal creature is also animated by the base KF.
					Job.ModelKey = NpcBuilder->RequestCreature(Record->Model, Record->bBipedal, GetWorld());
				}
			}
			else
			{
				const FMwEsmNpc* Record = Content->Npcs.Find(Job.Placed.BaseId);
				if (!Record)
				{
					NpcFailed(Job, TEXT("no NPC_ record in the content"));
					NpcJobs.RemoveAtSwap(Index);
					return true;
				}
				const FMwEsmRace* Race = Content->Races.Find(Record->Race.ToLower());
				// What the reference wears: its inventory with the leveled lines rolled by the seed of the reference,
				// the items autoEquip puts on and the parts those items draw over the skin of the race
				// (Data/MwEquipment.h, runtime step 19). The worn parts are part of the model key.
				const MwEquipment::FDress Dress = MwEquipment::DressNpc(*Record, *Content, BodyRecords,
					MwLeveled::ReferenceSeed(Job.SeedKey, Job.Placed.Id));
				for (const FString& Warning : Dress.Warnings)
				{
					UE_LOG(LogMw, Warning, TEXT("cell %s: npc %s: %s"), *Job.CellKey, *Job.Placed.Id, *Warning);
				}
				// The build is asked for once and shared by every person of the same parts; the key is kept in the job,
				// so the frames that wait for the model cost a lookup and nothing else.
				Job.ModelKey = NpcBuilder->Request(*Record, Race, BodyRecords, Dress, GetWorld());
			}
		}
		FString Why;
		if (NpcBuilder->Failed(Job.ModelKey, Why))
		{
			NpcFailed(Job, Why);
			NpcJobs.RemoveAtSwap(Index);
			return true;
		}
		const double Start = FPlatformTime::Seconds();
		const FMwNpcModel* Model = NpcBuilder->Find(Job.ModelKey);
		if (!Model)
		{
			// Still building: the actor appears when its model is ready.
			continue;
		}
		if (Job.bCreature)
		{
			const FMwEsmNpc* AsNpc = Job.bBuiltAsNpc ? Content->Npcs.Find(Job.BaseId) : nullptr;
			const FMwEsmRace* Race = AsNpc ? Content->Races.Find(AsNpc->Race.ToLower()) : nullptr;
			// A creature stands at the scale of its reference; a pick that names a NPC_ record carries its race scale.
			const FVector Scale = AsNpc ? MwBodies::NpcScale(Race, AsNpc->bFemale, Job.Placed.RefScale)
																: FVector(Job.Placed.RefScale);
			UMwCreatureComponent* Creature = Cell->AddCreature({Job.Placed.Id, Job.BaseId, Job.Placed.Transform,
				Job.Placed.RefScale}, *Model, Scale, Job.ListId, Job.bBuiltAsNpc);
			// World::adjustPosition leaves a flying, swimming, or immobile actor where it is: a creature with no
			// locomotion keeps its authored transform.
			const FMwEsmCreature* CreatureRecord = Job.bBuiltAsNpc ? nullptr : Content->Creatures.Find(Job.BaseId);
			const bool bWalksOnGround = CreatureRecord == nullptr
				|| ((CreatureRecord->bWalks || CreatureRecord->bBipedal) && !CreatureRecord->bFlies
					&& !CreatureRecord->bSwims);
			if (Creature && bWalksOnGround)
			{
				Cell->QueueGrounding(Creature, Creature->Collider.Get());
			}
			Stats.NpcShowMs += (FPlatformTime::Seconds() - Start) * 1000.0;
			++Stats.CreaturesBuilt;
		}
		else
		{
			const FMwEsmNpc* Record = Content->Npcs.Find(Job.Placed.BaseId);
			const FMwEsmRace* Race = Record ? Content->Races.Find(Record->Race.ToLower()) : nullptr;
			UMwNpcComponent* Npc = Cell->AddNpc(Job.Placed, *Model,
				MwBodies::NpcScale(Race, Record && Record->bFemale, Job.Placed.RefScale),
				Record ? Record->Race : FString(), Record && Record->bFemale);
			if (Npc)
			{
				// Runtime step 45 portion 4: a job that keeps the saved vertical pose of an exterior follower
				// below the water level is not grounded - the preserved surface pose must not snap to the deep
				// seabed during a grid ownership transfer.
				if (!Job.bKeepSavedVerticalPose)
				{
					Cell->QueueGrounding(Npc, Npc->Collider.Get());
				}
			}
			Stats.NpcShowMs += (FPlatformTime::Seconds() - Start) * 1000.0;
			++Stats.NpcsBuilt;
		}
		// A model is shared by the cells that use it, and goes when the last of them does.
		CellNpcKeys.FindOrAdd(Job.CellKey).AddUnique(Model->Key);
		NpcModelCells.FindOrAdd(Model->Key).Add(Job.CellKey);
		NpcJobs.RemoveAtSwap(Index);
		return true;
	}
	return false;
}

UMwWorldSubsystem::ECreature UMwWorldSubsystem::ResolveCreature(FNpcJob& Job, FString& Why) const
{
	// The reference names a CREA record: that creature, whatever the level of the player. A LEVC reference names a
	// list, and the list is drawn with a generator of its own (Data/MwLeveled.h): the seed is the cell and the
	// reference number, so the same cell gives the same creatures every time it is loaded.
	const MwLeveled::FPick Pick = MwLeveled::ResolveCellReference(Job.SeedKey, Job.Placed.Id, Job.Placed.BaseId,
		*Content, MwLeveled::PlayerLevelNewGame);
	if (Pick.Kind == MwLeveled::EKind::None)
	{
		Why = Pick.Why;
		return ECreature::None;
	}
	if (Pick.Kind == MwLeveled::EKind::Fail)
	{
		Why = FString::Printf(TEXT("the leveled list %s: %s"), *Job.Placed.BaseId, *Pick.Why);
		return ECreature::Failed;
	}
	Job.BaseId = Pick.Id.ToLower();
	// The list the reference named, when it named one: mw.creatures says which list drew which creature.
	Job.ListId = MwLeveled::KindOf(Job.Placed.BaseId, *Content) == TEXT("LEVC") ? Job.Placed.BaseId : FString();
	Job.bBuiltAsNpc = Pick.Kind == MwLeveled::EKind::Npc;
	if (Job.bBuiltAsNpc)
	{
		UE_LOG(LogMw, Display, TEXT("cell %s: creature %s of %s is the NPC_ record %s"), *Job.CellKey, *Job.Placed.Id,
			*Job.Placed.BaseId, *Job.BaseId);
	}
	return ECreature::Built;
}

void UMwWorldSubsystem::NpcFailed(const FNpcJob& Job, const FString& Why)
{
	if (Job.bCreature)
	{
		UE_LOG(LogMw, Warning, TEXT("cell %s: creature %s not built: %s"), *Job.CellKey, *Job.Placed.BaseId, *Why);
		++Stats.CreaturesFailed;
	}
	else
	{
		UE_LOG(LogMw, Warning, TEXT("cell %s: npc %s not built: %s"), *Job.CellKey, *Job.Placed.BaseId, *Why);
		++Stats.NpcsFailed;
	}
	NpcFailuresList.Add({Job.CellKey, Job.Placed.Id, Job.Placed.BaseId, Why, Job.bCreature});
}

void UMwWorldSubsystem::ForgetNpcs(const FString& CellKey)
{
	for (int32 Index = NpcJobs.Num() - 1; Index >= 0; --Index)
	{
		if (NpcJobs[Index].CellKey == CellKey)
		{
			NpcJobs.RemoveAt(Index);
		}
	}
	for (int32 Index = NpcFailuresList.Num() - 1; Index >= 0; --Index)
	{
		if (NpcFailuresList[Index].CellKey == CellKey)
		{
			NpcFailuresList.RemoveAt(Index);
		}
	}
	TArray<FString> Keys;
	if (TArray<FString>* Found = CellNpcKeys.Find(CellKey))
	{
		Keys = MoveTemp(*Found);
		CellNpcKeys.Remove(CellKey);
	}
	for (const FString& Key : Keys)
	{
		TSet<FString>* Using = NpcModelCells.Find(Key);
		if (!Using)
		{
			continue;
		}
		Using->Remove(CellKey);
		if (Using->Num() > 0)
		{
			continue;
		}
		NpcModelCells.Remove(Key);
		if (NpcBuilder)
		{
			// No cell stands on this model any more: its mesh goes, the components that drew it are destroyed.
			NpcBuilder->Release(Key);
		}
	}
}

FString UMwWorldSubsystem::CollisionMeshKey(const FString& Key) const
{
	const FBuiltMesh* Built = Meshes.Find(Key);
	return Built && Built->Mesh && !Built->Mesh->bAllowCPUAccess ? Key + CollisionSuffix : Key;
}

bool UMwWorldSubsystem::WantsCollision(const FString& Key) const
{
	if (Key.EndsWith(CollisionSuffix))
	{
		return true;
	}
	for (const TUniquePtr<FCellJob>& Job : CellJobs)
	{
		if (!Job->Plan.IsValid())
		{
			continue;
		}
		if (Job->Plan->TerrainKey == Key)
		{
			return true;
		}
		for (const FCellJob::FGroupPart& Part : Job->PendingGroups)
		{
			if (Part.bCollision && Part.MeshKey == Key)
			{
				return true;
			}
		}
		for (const FMwPlacedDoor& Door : Job->Plan->Doors)
		{
			if (Door.MeshKey == Key)
			{
				return true;
			}
		}
		for (const FMwPlacedSwingDoor& Door : Job->Plan->SwingDoors)
		{
			if (Door.MeshKey == Key)
			{
				return true;
			}
		}
	}
	return false;
}

void UMwWorldSubsystem::GroundActors()
{
	// An interior stands alone; an island cell waits for its loaded neighbours too, since a deck or a floor of the
	// next cell may reach over the border (OpenMW grounds the actors once all the active cells are in the scene).
	for (const TPair<FString, TObjectPtr<AMwCell>>& Pair : Interiors)
	{
		if (Pair.Value && Pair.Value->HasUngroundedActors() && Pair.Value->IsSolid())
		{
			Pair.Value->GroundActors();
		}
	}
	for (const TPair<FIntPoint, TObjectPtr<AMwCell>>& Pair : Cells)
	{
		AMwCell* Cell = Pair.Value.Get();
		if (!Cell || !Cell->HasUngroundedActors() || !Cell->IsSolid())
		{
			continue;
		}
		bool bNeighboursSolid = true;
		for (int32 Dy = -1; Dy <= 1 && bNeighboursSolid; ++Dy)
		{
			for (int32 Dx = -1; Dx <= 1; ++Dx)
			{
				const AMwCell* Next = FindCell(Pair.Key + FIntPoint(Dx, Dy));
				if (Next && !Next->IsSolid())
				{
					bNeighboursSolid = false;
					break;
				}
			}
		}
		if (bNeighboursSolid)
		{
			Cell->GroundActors();
		}
	}
}

bool UMwWorldSubsystem::IsSolidAt(const FVector& Location) const
{
	if (bOneWorldCellsManaged)
	{
		// One world, one interior: only the active interior is asked, never the other cached rooms.
		if (AMwCell* ActiveInterior = FindInterior(ActiveOneWorldInterior))
		{
			return ActiveInterior->IsSolid();
		}
		// No active interior: the exterior cell of the grid under Location.
		const AMwCell* Cell = FindCell(MwCoords::GridOf(MwCoords::ToMwPosition(Location)));
		return Cell && Cell->IsSolid();
	}
	for (const TPair<FString, TObjectPtr<AMwCell>>& Pair : Interiors)
	{
		if (Pair.Value)
		{
			return Pair.Value->IsSolid();
		}
	}
	const AMwCell* Cell = FindCell(MwCoords::GridOf(MwCoords::ToMwPosition(Location)));
	return Cell && Cell->IsSolid();
}

AMwCell* UMwWorldSubsystem::FindCell(FIntPoint Grid) const
{
	const TObjectPtr<AMwCell>* Found = Cells.Find(Grid);
	return Found ? Found->Get() : nullptr;
}

int32 UMwWorldSubsystem::ApplyDisabled(const FString& BaseId, bool bDisabled)
{
	// The island cells and the interior: the same flag for every reference of that base id that is built.
	const int32 HiddenBefore = NumHiddenInstances(BaseId);
	int32 Touched = 0;
	for (const TPair<FIntPoint, TObjectPtr<AMwCell>>& Pair : Cells)
	{
		if (Pair.Value != nullptr)
		{
			Touched += Pair.Value->ApplyDisabled(BaseId, bDisabled);
		}
	}
	for (const TPair<FString, TObjectPtr<AMwCell>>& Pair : Interiors)
	{
		if (Pair.Value != nullptr)
		{
			Touched += Pair.Value->ApplyDisabled(BaseId, bDisabled);
		}
	}
	const int32 HiddenAfter = NumHiddenInstances(BaseId);
	UE_LOG(LogMw, Display, TEXT("script: %s %s: %d built components, %d instances %s"),
		bDisabled ? TEXT("disable") : TEXT("enable"), *BaseId, Touched,
		bDisabled ? HiddenAfter - HiddenBefore : HiddenBefore - HiddenAfter,
		bDisabled ? TEXT("hidden") : TEXT("shown"));
	return Touched;
}

int32 UMwWorldSubsystem::NumHiddenInstances(const FString& BaseId) const
{
	int32 N = 0;
	for (const TPair<FIntPoint, TObjectPtr<AMwCell>>& Pair : Cells)
	{
		if (Pair.Value != nullptr)
		{
			N += Pair.Value->NumHiddenInstances(BaseId);
		}
	}
	for (const TPair<FString, TObjectPtr<AMwCell>>& Pair : Interiors)
	{
		if (Pair.Value != nullptr)
		{
			N += Pair.Value->NumHiddenInstances(BaseId);
		}
	}
	return N;
}

bool UMwWorldSubsystem::HiddenInstancePlace(const FString& BaseId, FVector& OutLocation) const
{
	for (const TPair<FIntPoint, TObjectPtr<AMwCell>>& Pair : Cells)
	{
		if (Pair.Value != nullptr && Pair.Value->FirstHiddenInstance(BaseId, OutLocation))
		{
			return true;
		}
	}
	for (const TPair<FString, TObjectPtr<AMwCell>>& Pair : Interiors)
	{
		if (Pair.Value != nullptr && Pair.Value->FirstHiddenInstance(BaseId, OutLocation))
		{
			return true;
		}
	}
	return false;
}

bool UMwWorldSubsystem::InstancePlace(const FString& BaseId, FVector& OutLocation) const
{
	for (const TPair<FIntPoint, TObjectPtr<AMwCell>>& Pair : Cells)
	{
		if (Pair.Value != nullptr && Pair.Value->FirstInstancePlace(BaseId, OutLocation))
		{
			return true;
		}
	}
	for (const TPair<FString, TObjectPtr<AMwCell>>& Pair : Interiors)
	{
		if (Pair.Value != nullptr && Pair.Value->FirstInstancePlace(BaseId, OutLocation))
		{
			return true;
		}
	}
	return false;
}

bool UMwWorldSubsystem::InstanceComponent(const FString& BaseId, UPrimitiveComponent*& OutComp) const
{
	for (const TPair<FIntPoint, TObjectPtr<AMwCell>>& Pair : Cells)
	{
		if (Pair.Value != nullptr && Pair.Value->FirstInstanceComponent(BaseId, OutComp))
		{
			return true;
		}
	}
	for (const TPair<FString, TObjectPtr<AMwCell>>& Pair : Interiors)
	{
		if (Pair.Value != nullptr && Pair.Value->FirstInstanceComponent(BaseId, OutComp))
		{
			return true;
		}
	}
	return false;
}

int32 UMwWorldSubsystem::CountScriptRefs(const FString& BaseId) const
{
	/* How many references of that record the loaded cells hold that run a script: the list CollectScriptRefs
	   built once per cell (World::disable is asked by a reference, so this is the number of references the flag
	   covers - mw.script_test counts the 22 barriers of the character creation this way). */
	const FString Key = BaseId.ToLower();
	int32 N = 0;
	for (const TPair<FString, FCellScriptRefs>& Pair : ScriptRefs)
	{
		for (const FMwScriptRefDesc& Desc : Pair.Value.Refs)
		{
			if (Desc.BaseId == Key)
			{
				++N;
			}
		}
	}
	return N;
}

// ------------------------------------------------------------------ the scripts of the frame (step 25)

namespace
{
	// The key the state of the world and the scripts know a cell by: "x,y" outside, its name inside.
	FString MwScriptCellKey(const AMwCell* Cell)
	{
		if (Cell->InteriorFile.IsEmpty())
		{
			return FString::Printf(TEXT("%d,%d"), Cell->Grid.X, Cell->Grid.Y);
		}
		return Cell->Environment.IsSet() ? MwLeveled::CellKey(Cell->Environment->Name) : Cell->InteriorFile;
	}
}

uint64 UMwWorldSubsystem::ScriptRefsCellStamp() const
{
	/* What cells are loaded, and how many components each of them has built. The cached list of the references
	   that name a script is made again when this changes - a cell came or went, or a cell built a door, a person
	   or a collider - and not every frame. */
	uint64 Stamp = (bExteriorSuspended ? 53ull : 0ull) + static_cast<uint64>(Cells.Num()) * 1000003ull
		+ static_cast<uint64>(Interiors.Num()) * 7919ull
		+ (bOneWorldCellsManaged ? 101ull + uint64(GetTypeHash(ActiveOneWorldInterior)) : 0ull);
	for (const TPair<FIntPoint, TObjectPtr<AMwCell>>& Pair : Cells)
	{
		const uint64 CellStamp = Pair.Value
			? static_cast<uint64>(Pair.Value->GetComponentStamp()) * 3ull
				+ static_cast<uint64>(Pair.Value->GetInstanceStamp()) + 1ull
			: 0ull;
		Stamp += CellStamp * (17ull + static_cast<uint64>(FMath::Abs(Pair.Key.X) + 3 * FMath::Abs(Pair.Key.Y)));
	}
	for (const TPair<FString, TObjectPtr<AMwCell>>& Pair : Interiors)
	{
		const uint64 CellStamp = Pair.Value
			? static_cast<uint64>(Pair.Value->GetComponentStamp()) * 3ull
				+ static_cast<uint64>(Pair.Value->GetInstanceStamp()) + 1ull
			: 0ull;
		Stamp += CellStamp * (31ull + static_cast<uint64>(GetTypeHash(Pair.Key)));
	}
	/* -MWCombatPilot (runtime step 45): a follow record that stands in a cell other than its origin changes the
	   reference lists of both cells - the origin cell drops the reference, the destination cell adds it back -
	   so the identity of every moved record and its two cell keys go into the stamp. The position and
	   bFollowing are left out on purpose: a follower walks every tick, and the list must not be made again
	   because of a step. */
	static const bool bFollowStamp = FParse::Param(FCommandLine::Get(), TEXT("MWCombatPilot"));
	if (bFollowStamp)
	{
		if (const UMwWorldState* FollowState = UMwWorldState::Get(GetWorld()))
		{
			for (const FMwActorFollow& Follow : FollowState->ActorFollowRecords())
			{
				if (Follow.CurrentCell.Equals(Follow.OriginCell, ESearchCase::IgnoreCase))
				{
					continue;
				}
				Stamp += static_cast<uint64>(GetTypeHash(Follow.OriginCell)) * 31ull
					+ static_cast<uint64>(GetTypeHash(Follow.BaseId)) * 7ull
					+ static_cast<uint64>(GetTypeHash(Follow.CurrentCell)) * 13ull
					+ static_cast<uint64>(Follow.RefNum);
			}
		}
	}
	return Stamp;
}

const TArray<FMwScriptRefDesc>& UMwWorldSubsystem::CollectScriptRefs() const
{
	if (!Content.IsValid())
	{
		ScriptRefsFlat.Reset();
		return ScriptRefsFlat;
	}
	/* -MWCombatPilot (runtime step 45): the follow records that stand in a cell other than their origin. The
	   origin cell drops the reference from the flat list and the destination cell adds it back with the base
	   script of the record, so the script of a relocated follower keeps running after an AiFollowCell door. */
	static const bool bFollowPilot = FParse::Param(FCommandLine::Get(), TEXT("MWCombatPilot"));
	TArray<const FMwActorFollow*> MovedFollows;
	if (bFollowPilot)
	{
		if (const UMwWorldState* FollowState = UMwWorldState::Get(GetWorld()))
		{
			for (const FMwActorFollow& Follow : FollowState->ActorFollowRecords())
			{
				if (!Follow.CurrentCell.Equals(Follow.OriginCell, ESearchCase::IgnoreCase))
				{
					MovedFollows.Add(&Follow);
				}
			}
		}
	}
	const uint64 Stamp = ScriptRefsCellStamp();
	if (Stamp != ScriptRefsStamp)
	{
		// A cell came or went, or one built another component: the lists are made again.
		ScriptRefsFlat.Reset();
	/* One reference of the cell record -> one frame reference, built or not. OpenMW runs the script of every
	   reference of an active cell (mwworld_worldimp.cpp:709 walks the cell's reference list), and a reference is
	   a reference whether or not the scene gave it a component of its own: the 22 "CharGenCollision - extra"
	   activators of the start have no name of their own, so the plan of step 22 builds them as instanced geometry
	   (Data/MwCellPlan.cpp MwActivatableOf), and their CharGenDisable still has to run and still has to disable
	   them - which is what the step 24 path does by base id over the built instances.

	   The script is the SCRI of the base record (FMwContent::Scripts), which is where OpenMW takes it
	   (`Class::getScript` -> `ref->mBase->mScript`); a reference that names one itself wins. The place is the
	   place the cell record wrote, in Morrowind units and degrees, unless a built component stands for that
	   reference: an actor has been grounded and a swing door has turned, and that is what GetDistance and
	   GetAngle are asked about. The place the record wrote is kept apart for GetStartingPos / GetStartingAngle. */
	auto FromCell = [&](AMwCell* Cell)
	{
		if (Cell == nullptr || (bExteriorSuspended && Cell->InteriorFile.IsEmpty()))
		{
			return;
		}
		if (bOneWorldCellsManaged && !Cell->InteriorFile.IsEmpty()
			&& !Cell->InteriorFile.Equals(ActiveOneWorldInterior, ESearchCase::IgnoreCase))
		{
			return;
		}
		const FString CellKey = MwScriptCellKey(Cell);
		const FMwContentCell* Record = Cell->InteriorFile.IsEmpty()
			? Content->Exteriors.Find(Cell->Grid)
			: Content->Interiors.Find(CellKey.ToLower());
		if (Record == nullptr)
		{
			// A cell the loader built from its cache and not from the load order: no reference list to walk.
			return;
		}
		/* The references of the cell that name a script, and the component each of them may move by, found once
		   and kept: a cell writes a couple of thousand references and only a few dozen of them name a script, and
		   the frame asks the same question every frame. The load order does not change while the game runs, and a
		   component of the cell turns the cell's stamp, so the list stays good until one comes or goes. */
		FCellScriptRefs& Cached = ScriptRefs.FindOrAdd(CellKey);
		const bool bRefs = Cached.Stamp != Cell->GetComponentStamp();
		if (bRefs)
		{
			Cached.Stamp = Cell->GetComponentStamp();
			Cached.Refs.Reset();
			for (const FMwContentRef& Entry : Record->Refs)
			{
				const FMwEsmRef& Ref = Entry.Ref;
				if (Ref.bDeleted || Ref.BaseId.IsEmpty())
				{
					continue;
				}
				const FString BaseId = Ref.BaseId.ToLower();
				FString Script = Ref.Script.ToLower();
				if (Script.IsEmpty())
				{
					if (const FString* Named = Content->Scripts.Find(BaseId))
					{
						Script = *Named;
					}
				}
				/* The main-quest gate fix, kept generic: a reference that runs no script of its own stays out
				   of the list - except when a script of the load order names it by an explicit reference
				   (FMwContent::ScriptReferencedIds, scanned from every SCPT source at the load). Dagoth_doors
				   turns Dagoth_door00 / Dagoth_door01 with `Rotate` and `SetAngle` although the static records
				   carry no SCRI; the reference must be a frame reference of its own - bound to its instance, its
				   angle readable and its rotation writable - or the instruction finds nothing to turn. Its
				   Script stays empty: the frame runner skips an empty script (MwScriptFrame.cpp RunFrame), no
				   script is faked for it, and an inert reference no script names is still left out here. */
				if (Script.IsEmpty() && !Content->ScriptReferencedIds.Contains(BaseId))
				{
					continue;
				}
				FMwScriptRefDesc Desc;
				Desc.CellKey = CellKey;
				Desc.BaseId = BaseId;
				Desc.RefNum = Entry.RefNum;
				Desc.Script = Script;
				Desc.PosMw = Ref.Pos;
				Desc.RotMw = Ref.Rot;
				Desc.StartPosMw = Ref.Pos;
				Desc.StartRotMw = Ref.Rot;
				Desc.bHasStart = true;
				// The number the frame world keeps this reference under while its cell stays loaded.
				Desc.StableId = ++ScriptRefIdNext;
				Cached.Refs.Add(Desc);
			}
		}
		/* Step 26 portion 2: the handles are read again when a component came (the branch above) and on their own
		   when the flag of a record took instances out of the mesh groups of the cell or put them back. A reference
		   hidden when the cell was built has no instance to turn at that moment, and `Enable` puts one back at the
		   end of the group; the reference itself, its number and its script instance stay, so the script that was
		   already running finds the new instance from the next frame. */
		if (bRefs || Cached.InstanceStamp != Cell->GetInstanceStamp())
		{
			Cached.InstanceStamp = Cell->GetInstanceStamp();
			// The built components that can move, by the number of the reference they were built for.
			TMap<uint32, UPrimitiveComponent*> Live;
			TArray<UMwActivatableComponent*> Items;
			Cell->GetComponents(Items);
			for (UMwActivatableComponent* Item : Items)
			{
				if (Item->RefNum != 0)
				{
					Live.Add(Item->RefNum, Item);
				}
			}
			TArray<UMwNpcComponent*> Npcs;
			Cell->GetComponents(Npcs);
			for (UMwNpcComponent* Npc : Npcs)
			{
				Live.Add(static_cast<uint32>(FCString::Atoi(*Npc->Id)), Npc);
			}
			TArray<UMwCreatureComponent*> Creatures;
			Cell->GetComponents(Creatures);
			for (UMwCreatureComponent* Creature : Creatures)
			{
				Live.Add(static_cast<uint32>(FCString::Atoi(*Creature->Id)), Creature);
			}
			// The plan of a teleported door does not keep the number of its reference, so a door is found by the
			// record it was built from. Morrowind.esm has no cell with two doors of one DOOR record.
			TMap<FString, UPrimitiveComponent*> Doors;
			TArray<UMwDoorComponent*> DoorComps;
			Cell->GetComponents(DoorComps);
			for (UMwDoorComponent* Door : DoorComps)
			{
				Doors.Add(Door->BaseId.ToLower(), Door);
			}
			for (FMwScriptRefDesc& Desc : Cached.Refs)
			{
				if (UPrimitiveComponent* const* Found = Live.Find(Desc.RefNum))
				{
					Desc.Live = *Found;
				}
				else if (UPrimitiveComponent* const* FoundDoor = Doors.Find(Desc.BaseId))
				{
					Desc.Live = *FoundDoor;
				}
				else
				{
					Desc.Live.Reset();
					/* Portion 4c: a reference with no component of its own is one instance of a mesh group - a sign,
					   a plank, a rock. `Rotate` and `SetAngle` have to write that instance's transform, and the sound
					   system ends a placed sound with its owner, so the cell actor is kept as well. */
					UInstancedStaticMeshComponent* Group = nullptr;
					int32 Index = INDEX_NONE;
					if (Cell->FindInstanceAt(Desc.BaseId, MwCoords::ToUePosition(Desc.PosMw), Group, Index))
					{
						Desc.Group = Group;
						Desc.InstanceIndex = Index;
					}
					else
					{
						Desc.Group.Reset();
						Desc.InstanceIndex = INDEX_NONE;
						// A script that turns a reference needs the thing that shows it; say when nothing was found.
						UE_LOG(LogMw, Verbose, TEXT("script: %s of %s has no built thing of its own"),
							*Desc.BaseId, *CellKey);
					}
				}
				Desc.Owner = Cell;
			}
		}

		for (FMwScriptRefDesc& Desc : Cached.Refs)
		{
			/* -MWCombatPilot: the origin reference of a follow record that has moved to another cell is not
			   emitted here - the destination cell emits it with the base script of the record. The match is the
			   exact one of the record: the origin cell by its physical key, the base id and the reference
			   number together. */
			if (bFollowPilot)
			{
				bool bRelocated = false;
				for (const FMwActorFollow* Follow : MovedFollows)
				{
					if (Follow->OriginCell.Equals(Cell->CellKey(), ESearchCase::IgnoreCase)
						&& Follow->BaseId.Equals(Desc.BaseId, ESearchCase::IgnoreCase)
						&& Follow->RefNum == Desc.RefNum)
					{
						bRelocated = true;
						break;
					}
				}
				if (bRelocated)
				{
					continue;
				}
			}
			// The place of a reference whose component is still there comes from that component.
			if (UPrimitiveComponent* Comp = Desc.Live.Get())
			{
				Desc.PosMw = MwCoords::ToMwPosition(Comp->GetComponentLocation());
				Desc.RotMw = MwCoords::ToMwRotation(Comp->GetComponentQuat());
			}
			else if (UInstancedStaticMeshComponent* Group = Desc.Group.Get())
			{
				/* Portion 4c: the angle of a reference of shared geometry is the rotation of its instance, which a
				   script's Rotate turns; the place stays the one the record wrote (no script moves these yet). */
				FTransform Place;
				if (Desc.InstanceIndex >= 0 && Desc.InstanceIndex < Group->GetInstanceCount()
					&& Group->GetInstanceTransform(Desc.InstanceIndex, Place, false))
				{
					Desc.RotMw = MwCoords::ToMwRotation(Place.GetRotation());
				}
			}
			ScriptRefsFlat.Add(Desc);
		}

		/* -MWCombatPilot (runtime step 45): the relocated followers that stand in this cell keep their base
		   script running here. The reference is built from the follow record itself - the SCRI of the base
		   record, the saved Morrowind pose and yaw, the live visual of the built component whose numeric Id and
		   base id match the record - under the display key of the destination cell. The saved pose is already
		   in the cell's local Morrowind units (the placement offset is off it). No dialogue, no journal and no
		   body is queued here: the body of the destination cell is queued by TickActorFollows. */
		if (bFollowPilot)
		{
			for (const FMwActorFollow* Follow : MovedFollows)
			{
				if (!Follow->CurrentCell.Equals(Cell->CellKey(), ESearchCase::IgnoreCase))
				{
					continue;
				}
				const FString MovedBaseId = Follow->BaseId.ToLower();
				const FString* MovedScript = Content->Scripts.Find(MovedBaseId);
				if (MovedScript == nullptr || MovedScript->IsEmpty())
				{
					continue;
				}
				UMwNpcComponent* MovedNpc = nullptr;
				TArray<UMwNpcComponent*> MovedNpcs;
				Cell->GetComponents(MovedNpcs);
				for (UMwNpcComponent* Candidate : MovedNpcs)
				{
					if (Candidate != nullptr
						&& static_cast<uint32>(FCString::Atoi(*Candidate->Id)) == Follow->RefNum
						&& Candidate->BaseId.Equals(Follow->BaseId, ESearchCase::IgnoreCase))
					{
						MovedNpc = Candidate;
						break;
					}
				}
				// No script or no live visual: nothing to run the script over, the reference is skipped.
				if (MovedNpc == nullptr)
				{
					continue;
				}
				FMwScriptRefDesc MovedDesc;
				MovedDesc.CellKey = CellKey;
				MovedDesc.BaseId = MovedBaseId;
				MovedDesc.RefNum = Follow->RefNum;
				MovedDesc.Script = *MovedScript;
				MovedDesc.PosMw = Follow->CurrentPosMw;
				MovedDesc.RotMw = FVector(0.0, 0.0, Follow->CurrentYawMw);
				MovedDesc.StartPosMw = MovedDesc.PosMw;
				MovedDesc.StartRotMw = MovedDesc.RotMw;
				MovedDesc.bHasStart = true;
				MovedDesc.Live = MovedNpc;
				MovedDesc.Owner = Cell;
				/* The stable id stays the same while the record stays moved, so the frame world keeps its frame
				   reference under it instead of building a new one every rebuild. */
				const FString MovedKey = Follow->OriginCell + TEXT("|")
					+ FString::Printf(TEXT("%u"), Follow->RefNum);
				if (const uint32* MovedStable = MovedFollowRefIds.Find(MovedKey))
				{
					MovedDesc.StableId = *MovedStable;
				}
				else
				{
					MovedDesc.StableId = ++ScriptRefIdNext;
					MovedFollowRefIds.Add(MovedKey, MovedDesc.StableId);
					MovedFollowStableIds.Add(MovedDesc.StableId);
				}
				ScriptRefsFlat.Add(MovedDesc);
			}
		}
	};

	for (const TPair<FIntPoint, TObjectPtr<AMwCell>>& Pair : Cells)
	{
		FromCell(Pair.Value);
	}
	for (const TPair<FString, TObjectPtr<AMwCell>>& Pair : Interiors)
	{
		FromCell(Pair.Value);
	}
		ScriptRefsStamp = Stamp;
		return ScriptRefsFlat;
	}
	// Nothing came or went: only the place of a reference whose component can move is read again.
	for (FMwScriptRefDesc& Desc : ScriptRefsFlat)
	{
		if (UPrimitiveComponent* Comp = Desc.Live.Get())
		{
			FVector RefreshPos = Comp->GetComponentLocation();
			/* -MWCombatPilot: a relocated reference sees the cell's local coordinates - the placement offset of
			   its owner cell is taken off, the way its saved pose was kept. The moved ids are the ones the
			   rebuild kept in MovedFollowStableIds, so an ordinary reference does not walk the follow records. */
			if (MovedFollowStableIds.Contains(Desc.StableId))
			{
				if (const AMwCell* OwnerCell = Cast<AMwCell>(Desc.Owner.Get()))
				{
					RefreshPos -= OwnerCell->PlacementOffset;
				}
			}
			Desc.PosMw = MwCoords::ToMwPosition(RefreshPos);
			Desc.RotMw = MwCoords::ToMwRotation(Comp->GetComponentQuat());
		}
		else if (UInstancedStaticMeshComponent* Group = Desc.Group.Get())
		{
			FTransform Place;
			if (Desc.InstanceIndex >= 0 && Desc.InstanceIndex < Group->GetInstanceCount()
				&& Group->GetInstanceTransform(Desc.InstanceIndex, Place, false))
			{
				Desc.RotMw = MwCoords::ToMwRotation(Place.GetRotation());
			}
		}
	}
	return ScriptRefsFlat;
}

bool UMwWorldSubsystem::LookTargetOfBase(const FString& BaseId, FMwLookTarget& Out) const
{
	/* The name a script uses for a reference is the id of the record it points at (World::searchPtr, and the
	   survey of portion 3 found no reference of the three ESMs with a script of its own). The first component of
	   that id in the loaded cells answers - the same choice mw.talk makes for an NPC_ id. */
	const FString Key = BaseId.ToLower();
	Out = FMwLookTarget();
	auto FromCell = [&](AMwCell* Cell)
	{
		if (Cell == nullptr || (bOneWorldCellsManaged && Cell->IsHidden()))
		{
			return false;
		}
		TArray<UMwActivatableComponent*> Items;
		Cell->GetComponents(Items);
		for (UMwActivatableComponent* Item : Items)
		{
			if (Item->BaseId.ToLower() == Key)
			{
				Out.Activatable = Item;
				return true;
			}
		}
		TArray<UMwDoorComponent*> Doors;
		Cell->GetComponents(Doors);
		for (UMwDoorComponent* Door : Doors)
		{
			if (Door->BaseId.ToLower() == Key)
			{
				Out.Door = Door;
				return true;
			}
		}
		TArray<UMwActorColliderComponent*> Actors;
		Cell->GetComponents(Actors);
		for (UMwActorColliderComponent* Actor : Actors)
		{
			if (Actor->BaseId.ToLower() == Key)
			{
				Out.Actor = Actor;
				return true;
			}
		}
		return false;
	};
	for (const TPair<FIntPoint, TObjectPtr<AMwCell>>& Pair : Cells)
	{
		if (FromCell(Pair.Value))
		{
			return true;
		}
	}
	for (const TPair<FString, TObjectPtr<AMwCell>>& Pair : Interiors)
	{
		if (FromCell(Pair.Value))
		{
			return true;
		}
	}
	return false;
}

bool UMwWorldSubsystem::PlayScriptActorGroup(const FString& BaseId, const FString& Group) const
{
	FMwLookTarget Target;
	if (!NpcBuilder || !LookTargetOfBase(BaseId, Target) || !Target.Actor.IsValid())
	{
		return false;
	}
	USkeletalMeshComponent* Visual = Target.Actor->Visual.Get();
	const UMwNpcComponent* Npc = Cast<UMwNpcComponent>(Visual);
	const UMwCreatureComponent* Creature = Cast<UMwCreatureComponent>(Visual);
	const FMwNpcModel* Model = Npc ? NpcBuilder->Find(Npc->ModelKey)
		: (Creature ? NpcBuilder->Find(Creature->ModelKey) : nullptr);
	const FString GroupKey = Group.ToLower();
	MwAnim::FGroup Range;
	if (!Model || !Model->Anim.IsValid() || !Model->Anim->Group(GroupKey, Range))
	{
		return false;
	}
	if (!MwAnimPlay(Visual, Model->Anim, Model->AnimBinding, GroupKey, 0.f, -1.f,
		GroupKey.StartsWith(TEXT("idle"))))
	{
		return false;
	}
	UE_LOG(LogMw, Display, TEXT("script: playgroup %s %s"), *BaseId, *GroupKey);
	return true;
}

bool UMwWorldSubsystem::ScriptRefPlace(const FString& BaseId, FVector& OutLocation) const
{
	const FString Key = BaseId.ToLower();
	for (const TPair<FString, FCellScriptRefs>& Pair : ScriptRefs)
	{
		for (const FMwScriptRefDesc& Desc : Pair.Value.Refs)
		{
			if (Desc.BaseId == Key)
			{
				OutLocation = MwCoords::ToUePosition(Desc.PosMw);
				return true;
			}
		}
	}
	return false;
}

bool UMwWorldSubsystem::ScriptRefAngle(const FString& BaseId, int32 Axis, double& OutAngleDeg) const
{
	/* What the built thing that shows the reference is turned by, in the degrees of ESM::Position::rot: the
	   component when the reference owns one, the instance of a mesh group when it is shared geometry (a sign, a
	   swaying lantern), the place the record wrote when nothing was built for it. */
	const FString Key = BaseId.ToLower();
	if (Axis < 0 || Axis > 2)
	{
		return false;
	}
	for (const TPair<FString, FCellScriptRefs>& Pair : ScriptRefs)
	{
		for (const FMwScriptRefDesc& Desc : Pair.Value.Refs)
		{
			if (Desc.BaseId != Key)
			{
				continue;
			}
			if (UPrimitiveComponent* Comp = Desc.Live.Get())
			{
				OutAngleDeg = MwCoords::ToMwRotation(Comp->GetComponentQuat())[Axis];
				return true;
			}
			UInstancedStaticMeshComponent* Group = Desc.Group.Get();
			FTransform Place;
			if (Group != nullptr && Desc.InstanceIndex >= 0 && Desc.InstanceIndex < Group->GetInstanceCount()
				&& Group->GetInstanceTransform(Desc.InstanceIndex, Place, false))
			{
				OutAngleDeg = MwCoords::ToMwRotation(Place.GetRotation())[Axis];
				return true;
			}
			OutAngleDeg = Desc.RotMw[Axis];
			return true;
		}
	}
	return false;
}

bool UMwWorldSubsystem::ScriptRefStartAngle(const FString& BaseId, int32 Axis, double& OutAngleDeg) const
{
	const FString Key = BaseId.ToLower();
	if (Axis < 0 || Axis > 2)
	{
		return false;
	}
	for (const TPair<FString, FCellScriptRefs>& Pair : ScriptRefs)
	{
		for (const FMwScriptRefDesc& Desc : Pair.Value.Refs)
		{
			if (Desc.BaseId == Key)
			{
				OutAngleDeg = Desc.StartRotMw[Axis];
				return true;
			}
		}
	}
	return false;
}

bool UMwWorldSubsystem::LastScriptSummary(double& OutMeanMs, double& OutMaxMs, int32& OutErrors) const
{
	OutMeanMs = ScriptSummaryMeanMs;
	OutMaxMs = ScriptSummaryMaxMs;
	OutErrors = ScriptSummaryErrors;
	return bScriptSummarySeen;
}

bool UMwWorldSubsystem::RecordNamesScript(const FString& BaseId) const
{
	return Content.IsValid() && Content->Scripts.Contains(BaseId.ToLower());
}

void UMwWorldSubsystem::RunScripts(float DeltaTime)
{
	if (!Content.IsValid())
	{
		return;
	}
	UMwWorldState* State = UMwWorldState::Get(GetWorld());
	if (State == nullptr)
	{
		return;
	}
	FString Error;
	FMwScriptWorld* World = State->ScriptFrameWorld(*Content, Error);
	if (World == nullptr)
	{
		if (Error != ScriptNoWorldError)
		{
			ScriptNoWorldError = Error;
			UE_LOG(LogMw, Warning, TEXT("scripts: no frame world: %s"), *Error);
		}
		return;
	}

	FMwFrameClock Clock;
	Clock.Frame = ++ScriptFrameNumber;
	Clock.DeltaSeconds = DeltaTime;
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	FString CellKey;
	if (Pawn != nullptr)
	{
		const AMwCell* ActiveInterior = bOneWorldCellsManaged ? FindInterior(ActiveOneWorldInterior) : nullptr;
		FVector PlayerPosition = Pawn->GetActorLocation();
		if (ActiveInterior != nullptr)
		{
			PlayerPosition -= ActiveInterior->PlacementOffset;
		}
		Clock.PlayerPosMw = MwCoords::ToMwPosition(PlayerPosition);
		if (ActiveInterior != nullptr)
		{
			CellKey = MwScriptCellKey(ActiveInterior);
			Clock.ActiveCells.Add(CellKey);
		}
		else if (!bOneWorldCellsManaged && !Interiors.IsEmpty())
		{
			/* An interior is active on its own: OpenMW's scene switches to the interior cell and leaves the
			   island out of the active set (the set World::isCellActive answers, mwworld_worldimp.cpp:595-598). */
			for (const TPair<FString, TObjectPtr<AMwCell>>& Pair : Interiors)
			{
				if (Pair.Value != nullptr)
				{
					CellKey = MwScriptCellKey(Pair.Value);
					Clock.ActiveCells.Add(CellKey);
				}
			}
		}
		else
		{
			// Outside: the cell the player stands in and its eight neighbours - the 3x3 of decision 2.
			const FIntPoint Grid = MwCoords::GridOf(Clock.PlayerPosMw);
			for (int32 Y = -1; Y <= 1; ++Y)
			{
				for (int32 X = -1; X <= 1; ++X)
				{
					Clock.ActiveCells.Add(GridKey(Grid + FIntPoint(X, Y)));
				}
			}
			CellKey = GridKey(Grid);
		}
	}
	Clock.PlayerCell = CellKey;
	const AMwGameMode* Mode = GetWorld()->GetAuthGameMode<AMwGameMode>();
	if (Mode && Mode->IsOneWorldEnabled())
	{
		// The pawn's startup position belongs to no playable cell until the scene is ready.
		Clock.PlayerCellName = !Mode->IsSceneReady() || CellKey.IsEmpty() ? FString() : DialogueCellName(CellKey);
	}
	// World::hasCellChanged (mwworld_worldimp.cpp:630-633): the flag of the frame the cell changed in.
	UMwGameInstance* GameInstance = Cast<UMwGameInstance>(GetWorld()->GetGameInstance());
	const bool bSuppressCellChange = GameInstance && GameInstance->SuppressScriptCellChangeAfterLoad(Mode && Mode->IsSceneReady() && !CellKey.IsEmpty());
	Clock.bCellChanged = !bSuppressCellChange && CellKey != ScriptCellKey;
	ScriptCellKey = CellKey;
	if (const UMwUiSubsystem* Ui = UMwUiSubsystem::Get(GetWorld()))
	{
		// MenuMode: WindowManager::isGuiMode - a window of the interface stack is open.
		Clock.bMenuMode = Ui->WindowCount() > 0;
	}

	const TArray<FMwScriptRefDesc>* Refs;
	{
		MwScriptProfile::FScope Scope(MwScriptProfile::Slot_CollectRefs);
		Refs = &CollectScriptRefs();
	}
	{
		MwScriptProfile::FScope Scope(MwScriptProfile::Slot_BeginFrame);
		World->BeginFrame(Clock, *Refs);
	}

	const uint64 T0 = FPlatformTime::Cycles64();
	MwScriptFrame::FFrameReport Report = World->RunFrame();
	/* -MWCombatPilot (runtime step 45): the equipment scripts of the player's owned gear run right after the
	   frame, over the store the frame left; their runs join the report of this frame. */
	static const bool bEquipScripts = FParse::Param(FCommandLine::Get(), TEXT("MWCombatPilot"));
	if (bEquipScripts)
	{
		World->RunPlayerEquipmentScripts(Report);
		const TArray<TPair<FString, TArray<FString>>> NewBoxes = World->TakeFrameBoxes();
		if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(GetWorld()))
		{
			for (const TPair<FString, TArray<FString>>& Box : NewBoxes)
			{
				if (Box.Value.IsEmpty())
				{
					Ui->ShowMessage(Box.Key);
				}
				else
				{
					PendingScriptBoxes.AddUnique(Box);
				}
			}
			if (!PendingScriptBoxes.IsEmpty() && Ui->WindowCount() == 0)
			{
				TPair<FString, TArray<FString>> Box = MoveTemp(PendingScriptBoxes[0]);
				PendingScriptBoxes.RemoveAt(0);
				Ui->ShowMessageBox(FText::FromString(Box.Key), Box.Value, [](int32) {});
			}
		}
	}
	static const bool bTraceCell = FParse::Param(FCommandLine::Get(), TEXT("MWOneWorldContextTrace"));
	if (bTraceCell && Clock.PlayerCellName.IsSet() && !Clock.PlayerCellName->IsEmpty() && Clock.bCellChanged)
	{
		TArray<MwScriptFrame::FFrameRef*> ActiveRefs;
		static_cast<MwScriptFrame::IFrameWorld&>(*World).ActiveRefs(ActiveRefs);
		int32 InactiveRefs = 0;
		for (const MwScriptFrame::FFrameRef* Ref : ActiveRefs)
		{
			InactiveRefs += !Clock.ActiveCells.Contains(Ref->Cell.ToLower());
		}
		UE_LOG(LogMw, Display, TEXT("one world script context: key=%s name=%s active_cells=%d local_runs=%d inactive_refs=%d CellChanged=1"),
			*Clock.PlayerCell, **Clock.PlayerCellName, Clock.ActiveCells.Num(), Report.Local.Num(), InactiveRefs);
	}
	// ToMilliseconds64 turns the cycles of the counter into ms; ToMilliseconds would take the number as the 32 bit
	// counter of Cycles() and a difference of seconds read as cycles is nothing.
	ScriptFrameMs = FPlatformTime::ToMilliseconds64(FPlatformTime::Cycles64() - T0);
	ScriptMsTotal += ScriptFrameMs;
	ScriptMsMax = FMath::Max(ScriptMsMax, ScriptFrameMs);
	ScriptRunsWindow += Report.Global.Num() + Report.Local.Num();
	ScriptStepsWindow += Report.Steps;
	++ScriptFramesWindow;
	ScriptErrorsWindow += Report.Errors.Num();
	for (const FString& Cause : Report.Errors)
	{
		UE_LOG(LogMw, Warning, TEXT("script error: frame %d: %s"), Report.Frame, *Cause);
	}

	/* Decision 3 of the step 25 design: the `Activate` of a script runs the default action of Game/MwActivate.cpp -
	   OpenMW runs it inside the interpreter (interpretercontext.cpp:419-429), the game runs it after the frame,
	   because taking an item destroys its component and opening a container opens a window. */
	for (const FString& Ref : World->TakePendingActivations())
	{
		FMwLookTarget Target;
		if (!LookTargetOfBase(Ref, Target))
		{
			UE_LOG(LogMw, Verbose, TEXT("script: activate %s: no built component of that id"), *Ref);
			continue;
		}
		FString Message;
		const bool bDone = MwActivate(GetWorld(), Target, Message, EMwActivateSource::Script);
		if (!Message.IsEmpty())
		{
			if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(GetWorld()))
			{
				Ui->ShowMessage(Message);
			}
		}
		UE_LOG(LogMw, Display, TEXT("script: activate %s %s"), *Ref, bDone ? TEXT("ran the action") : TEXT("did nothing"));
	}

	/* `ForceGreeting` (OpForceGreeting, mwscript_aiextensions.cpp): the greeting opens through the same dialogue
	   the player's activation opens - MwActivate with EMwActivateSource::Script skips the RefData activation
	   buffering and runs the real conversation. A defeated reference does not greet, and a busy UI - a menu or
	   another conversation - keeps the request queued for a later frame; one greeting opens per frame at most. */
	const TArray<FString> ForceGreetings = World->TakePendingForceGreetings();
	if (!ForceGreetings.IsEmpty())
	{
		TArray<FString> Requeued;
		for (int32 i = 0; i < ForceGreetings.Num(); ++i)
		{
			const FString& Ref = ForceGreetings[i];
			UMwUiSubsystem* Ui = UMwUiSubsystem::Get(GetWorld());
			if (Ui != nullptr && Ui->WindowCount() > 0)
			{
				// A menu or another conversation is open: the rest waits for a later frame.
				Requeued.Append(ForceGreetings.GetData() + i, ForceGreetings.Num() - i);
				break;
			}
			FMwLookTarget Target;
			if (!LookTargetOfBase(Ref, Target) || !Target.Actor.IsValid())
			{
				UE_LOG(LogMw, Verbose, TEXT("script: forcegreeting %s: no built actor of that id"), *Ref);
				continue;
			}
			if (State != nullptr && Content.IsValid())
			{
				const UMwActorColliderComponent* Actor = Target.Actor.Get();
				FMwActorStats TargetStats;
				if (State->ActorCombatStats(*Content, Actor->CellKey, Actor->RefNum, Actor->BaseId, TargetStats)
					&& TargetStats.Health.Current <= 0.f)
				{
					UE_LOG(LogMw, Verbose, TEXT("script: forcegreeting %s: defeated, no greeting"), *Ref);
					continue;
				}
			}
			FString Message;
			const bool bDone = MwActivate(GetWorld(), Target, Message, EMwActivateSource::Script);
			if (!Message.IsEmpty() && Ui != nullptr)
			{
				Ui->ShowMessage(Message);
			}
			UE_LOG(LogMw, Display, TEXT("script: forcegreeting %s %s"), *Ref,
				bDone ? TEXT("greeting open") : TEXT("did nothing"));
			if (bDone)
			{
				// One conversation per frame: the rest waits for a later frame.
				Requeued.Append(ForceGreetings.GetData() + i + 1, ForceGreetings.Num() - i - 1);
				break;
			}
		}
		if (!Requeued.IsEmpty())
		{
			World->RequeueForceGreetings(Requeued);
		}
	}

	// The time of the scripts, every 10 s (decision 6: the frame time of the scripts is in the log).
	const double Now = FPlatformTime::Seconds();
	if (ScriptSummaryAt == 0.0)
	{
		ScriptSummaryAt = Now;
	}
	if (Now - ScriptSummaryAt >= 10.0)
	{
		ScriptSummaryMeanMs = ScriptFramesWindow > 0
			? ScriptMsTotal / static_cast<double>(ScriptFramesWindow) : 0.0;
		ScriptSummaryMaxMs = ScriptMsMax;
		ScriptSummaryErrors = ScriptErrorsWindow;
		bScriptSummarySeen = true;
		UE_LOG(LogMw, Display, TEXT("scripts: frames=%d runs=%d steps=%d mean_ms=%.4f max_ms=%.4f refs=%d globals=%d "
			"unsupported=%d errors=%d"), ScriptFramesWindow, ScriptRunsWindow, ScriptStepsWindow,
			ScriptSummaryMeanMs, ScriptSummaryMaxMs,
			Refs->Num(), World->RunningGlobalScripts(), Report.Unsupported.Num(), ScriptErrorsWindow);
		if (MwScriptProfile::Enabled())
		{
			// Stage 1 of portion 4: where the frame's script time went.
			UE_LOG(LogMw, Display, TEXT("scripts: profile%s"), *MwScriptProfile::SummaryText(ScriptFramesWindow));
			MwScriptProfile::Reset();
		}
		ScriptFramesWindow = 0;
		ScriptRunsWindow = 0;
		ScriptStepsWindow = 0;
		ScriptErrorsWindow = 0;
		ScriptMsTotal = 0.0;
		ScriptMsMax = 0.0;
		ScriptSummaryAt = Now;
	}
}

/* -MWCombatPilot (opt-in): the first generic hostile pursuit. The constants, all in centimetres and seconds:
   the scan runs at 10 Hz, the step is 110 cm/s, an actor is pursued within 600 cm of the player and at most
   130 cm in Z, its chase stops within 125 cm (it still hits from there), and only a content record with
   AIDT Fight >= 90 is hostile, with the per-ref script overrides (mFight/mCombat) applied on top. */
namespace
{
	constexpr float PursuitScanSeconds = 0.1f;
	constexpr float PursuitSpeedCm = 110.0f;
	constexpr float PursuitRangeCm = 600.0f;
	constexpr float PursuitZRangeCm = 130.0f;
	constexpr float PursuitStopCm = 125.0f;
	constexpr uint8 PursuitMinFight = 90;
	// The melee retaliation: within 145 cm XY and 90 cm in Z of the player, one hit per game second across
	// actors, 5 health each.
	constexpr float CombatReachXYCm = 145.0f;
	constexpr float CombatReachZCm = 90.0f;
	constexpr float CombatHitDamage = 5.0f;
}

void UMwWorldSubsystem::TickCombatPursuit(float DeltaSeconds)
{
	// The flag is the whole gate: without it nothing of this slice runs and every behaviour stays as it was.
	static const bool bCombatPilot = FParse::Param(FCommandLine::Get(), TEXT("MWCombatPilot"));
	if (!bCombatPilot || !bConfigured || !IsIdle())
	{
		return;
	}
	const AMwGameMode* Mode = GetWorld()->GetAuthGameMode<AMwGameMode>();
	if (!Mode || !Mode->IsSceneReady())
	{
		return;
	}
	UMwWorldState* State = UMwWorldState::Get(GetWorld());
	/* The recoverable defeat: the player's cached health is zero and no modal is open - a failed load leaves the
	   health at zero, so the next tick asks again (load last save or quit) instead of letting the world run on. */
	if (State != nullptr && Content.IsValid() && !bDefeatModalOpen
		&& State->MutablePlayerStats(Content.Get()).Health.Current <= 0.f)
	{
		ShowDefeatModal();
		return;
	}
	// A window of the interface holds the input: the pursuit waits for a later scan.
	if (MwUiBlocksGameInput(GetWorld()))
	{
		return;
	}
	const APlayerController* PlayerController = GetWorld()->GetFirstPlayerController();
	const APawn* Pawn = PlayerController ? PlayerController->GetPawn() : nullptr;
	const UCapsuleComponent* Capsule = Pawn ? Pawn->FindComponentByClass<UCapsuleComponent>() : nullptr;
	if (Capsule == nullptr || State == nullptr || !Content.IsValid())
	{
		return;
	}
	// The melee cooldown counts down with the game, never below zero.
	CombatAttackCooldown = FMath::Max(0.0f, CombatAttackCooldown - DeltaSeconds);

	// The 10 Hz scan: the accumulator collects the frames, and once 100 ms passed one scan runs with the time
	// clamped to one scan period, then the accumulator is back to 0.
	CombatPursuitElapsed += DeltaSeconds;
	if (CombatPursuitElapsed < PursuitScanSeconds)
	{
		return;
	}
	const float PursuitStepSeconds = FMath::Min(CombatPursuitElapsed, PursuitScanSeconds);
	CombatPursuitElapsed = 0.0f;

	const FVector PlayerCentre = Capsule->GetComponentLocation();

	auto PursueInCell = [&](AMwCell* Cell)
	{
		if (Cell == nullptr || Cell->IsHidden())
		{
			return;
		}
		TArray<UMwActorColliderComponent*> Actors;
		Cell->GetComponents<UMwActorColliderComponent>(Actors);
		for (UMwActorColliderComponent* Actor : Actors)
		{
			/* Only the built actors of the cell that answer queries: a disabled reference carries NoCollision and is
			   not in the world, while render visibility says nothing about the collision query. */
			if (Actor == nullptr || !Actor->IsQueryCollisionEnabled())
			{
				continue;
			}
			const FVector ActorPos = Actor->GetComponentLocation();
			const FVector ToPlayer = PlayerCentre - ActorPos;
			const float DistXY = static_cast<float>(FVector::Dist2D(ActorPos, PlayerCentre));
			// The broad filter: within 600 cm and at most 130 cm in Z. The 125 cm stop ring is no longer a skip
			// here: an actor inside it is still checked for a hit, and its chase stops through the MoveCm below.
			if (DistXY > PursuitRangeCm || FMath::Abs(ToPlayer.Z) > PursuitZRangeCm)
			{
				continue;
			}
			// The content record: a creature asks its CREA first, a person its NPC_ (a leveled reference keeps
			// the record it drew as its base id).
			const FMwEsmCreature* CreatureRecord = Content->Creatures.Find(Actor->BaseId);
			const FMwEsmNpc* NpcRecord = Content->Npcs.Find(Actor->BaseId);
			// A creature with no locomotion is decorative: it never attacks and is never pursued.
			if (CreatureRecord && !CreatureRecord->bWalks && !CreatureRecord->bBipedal && !CreatureRecord->bFlies
				&& !CreatureRecord->bSwims)
			{
				continue;
			}
			const uint8 NaturalFight = Actor->bCreature
				? (CreatureRecord ? CreatureRecord->Fight : (NpcRecord ? NpcRecord->Fight : 0))
				: (NpcRecord ? NpcRecord->Fight : (CreatureRecord ? CreatureRecord->Fight : 0));
			// Alive: the per-ref combat stats of the state of the world.
			FMwActorStats TargetStats;
			if (!State->ActorCombatStats(*Content, Actor->CellKey, Actor->RefNum, Actor->BaseId, TargetStats)
				|| TargetStats.Health.Current <= 0.f)
			{
				continue;
			}
			/* The script combat overrides (OpenMW mFight/mCombat): ScriptCombat -1 stops the pursuit, 1 forces
			   it toward the player whatever the fight value, 0 leaves the natural behaviour. ScriptFight >= 0
			   replaces the content fight as the effective value. */
			const int8 ScriptFight = TargetStats.ScriptFight;
			const int8 ScriptCombat = TargetStats.ScriptCombat;
			if (ScriptCombat == -1)
			{
				continue;
			}
			const int32 EffectiveFight = ScriptFight >= 0 ? static_cast<int32>(ScriptFight) : static_cast<int32>(NaturalFight);
			const bool bForced = ScriptCombat == 1;
			if (!bForced && EffectiveFight < PursuitMinFight)
			{
				continue;
			}
			// The line of sight to the player's capsule centre: ECC_Visibility, ignoring only the actor's own
			// collider - the owning AMwCell is not ignored, so a wall between the two occludes. A hit that is
			// not the player itself is an occlusion.
			FHitResult LineOfSight;
			FCollisionQueryParams LineParams(SCENE_QUERY_STAT(MwCombatPursuit), false);
			LineParams.AddIgnoredComponent(Actor);
			const bool bSeen = !GetWorld()->LineTraceSingleByChannel(LineOfSight, ActorPos, PlayerCentre,
				ECC_Visibility, LineParams)
				|| LineOfSight.GetActor() == Pawn;
			// The diagnostic of the hostile retaliation, only with -MWCombatPilotTrace: every candidate within
			// 330 cm XY reports its id, distance, Z delta, content Fight, the script overrides and the effective
			// Fight, the line of sight, and what occludes.
			static const bool bCombatPilotTrace = FParse::Param(FCommandLine::Get(), TEXT("MWCombatPilotTrace"));
			if (bCombatPilotTrace && DistXY <= 330.0f)
			{
				UE_LOG(LogMw, Display, TEXT("combat trace: %s DistXY %.0f Z %.0f Fight %d ScriptFight %d ScriptCombat %d "
					"EffectiveFight %d bSeen %d obstructing %s"),
					*Actor->Describe(), DistXY, ToPlayer.Z, NaturalFight, ScriptFight, ScriptCombat, EffectiveFight, bSeen,
					bSeen ? TEXT("none") : *GetNameSafe(LineOfSight.GetComponent()));
				if (!bForced && EffectiveFight < 90)
				{
					UE_LOG(LogMw, Display, TEXT("combat trace: %s effective Fight %d below 90, no retaliation"),
						*Actor->Describe(), EffectiveFight);
				}
			}
			if (!bSeen)
			{
				continue;
			}
			/* The melee retaliation: within 145 cm XY and 90 cm in Z, at most one hit per game second across
			   actors. The damage is the deterministic 5 off the player's cached stats, floored at zero. */
			if (DistXY <= CombatReachXYCm && FMath::Abs(ToPlayer.Z) <= CombatReachZCm && CombatAttackCooldown <= 0.0f)
			{
				FMwActorStats& PlayerStats = State->MutablePlayerStats(Content.Get());
				PlayerStats.Health.Current = FMath::Max(0.0f, PlayerStats.Health.Current - CombatHitDamage);
				CombatAttackCooldown = 1.0f;
				UE_LOG(LogMw, Display, TEXT("combat pursuit: %s hits the player for %d, health %d"),
					*Actor->Describe(), static_cast<int32>(CombatHitDamage), FMath::FloorToInt(PlayerStats.Health.Current));
				if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(GetWorld()))
				{
					Ui->ShowMessage(FString::Printf(TEXT("%s hits you for %d"), *Actor->Describe(),
						static_cast<int32>(CombatHitDamage)));
				}
				if (PlayerStats.Health.Current <= 0.0f)
				{
					ShowDefeatModal();
					return;
				}
			}
			// The step: the smaller of the speed for this scan and the distance left over the stop ring, and
			// horizontal only. TryStepOnGround refuses a blocked corridor, so no chase goes through a wall.
			const float MoveCm = FMath::Min(PursuitSpeedCm * PursuitStepSeconds, DistXY - PursuitStopCm);
			if (MoveCm <= 0.0f)
			{
				continue;
			}
			const FVector HorizontalDelta = FVector(ToPlayer.X, ToPlayer.Y, 0.0).GetSafeNormal() * MoveCm;
			if (Actor->TryStepOnGround(HorizontalDelta))
			{
				UE_LOG(LogMw, Verbose, TEXT("combat pursuit: %s steps %.1f cm toward the player"),
					*Actor->Describe(), MoveCm);
			}
		}
	};

	for (const TPair<FIntPoint, TObjectPtr<AMwCell>>& Pair : Cells)
	{
		PursueInCell(Pair.Value);
	}
	for (const TPair<FString, TObjectPtr<AMwCell>>& Pair : Interiors)
	{
		PursueInCell(Pair.Value);
	}
}

/* Runtime step 45 portion 2: the physical same-cell following. The constants, all in centimetres and seconds
   unless they say Morrowind units: the tick runs at 10 Hz, the body walks toward the player at 165 cm/s, its
   chase stops within 175 cm, it does not walk across a Z difference over 145 cm or a distance over 1800 cm, and
   it has arrived within 256 Morrowind units XY and 96 Z of the destination in the destination's cell. */
namespace
{
	constexpr float FollowTickSeconds = 0.1f;
	constexpr float FollowSpeedCm = 165.0f;
	constexpr float FollowStopCm = 175.0f;
	constexpr float FollowZDiffCm = 145.0f;
	// Exterior slope support: allow a rise proportional to horizontal distance; the limit derives from
	// the walkable pitch and the already enforced maximum XY leash.
	constexpr float FollowExteriorSlopeRisePerCm = 1.1f;
	constexpr float FollowShoreReachCm = 300.f;
	constexpr float FollowShoreFollowerAboveWaterCm = 45.0f;
	constexpr float FollowMaxDistCm = 1800.0f;
	constexpr double FollowArriveXYMw = 256.0;
	constexpr double FollowArriveZMw = 96.0;
	// The persistent side-preference bypass: the total distance of one committed episode in centimetres, and
	// the number of consecutive failed ticks after which the opposite side is tried once, and after which
	// the episode ends and the ordinary route takes over.
	constexpr float FollowAvoidanceBudgetCm = 360.0f;
	constexpr int32 FollowAvoidanceFlipTicks = 3;
	// The destination-side travel placement: the room a candidate must keep around the player's actual pose,
	// cm, so the spawn never stands on the player.
	constexpr float FollowPlaceMinPlayerCm = 120.0f;
	/* The bounded transient player trail of the exterior escort fallback: the ring capacity in points, the
	   span in seconds, the minimum spacing between samples in cm (a sample is only taken after the player
	   actually moved that far, or after a second at a small crawl), the maximum spacing in cm (a larger jump
	   is a teleport-sized discontinuity and clears the trail), the stall window in seconds and the net
	   closing below which the window counts as materially insufficient in cm, the horizontal reach of a
	   trail target in cm, and the distance at which the body counts as standing next to a trail point in cm. */
	constexpr int32 FollowTrailCapacity = 48;
	constexpr double FollowTrailSpanSeconds = 35.0;
	constexpr double FollowTrailMinSpacingCm = 50.0;
	constexpr double FollowTrailMaxSpacingCm = 500.0;
	constexpr float FollowTrailStallSeconds = 2.5f;
	constexpr float FollowTrailStallMinClosingCm = 120.0f;
	constexpr float FollowTrailReachCm = 600.0f;
	constexpr float FollowTrailTargetReachedCm = 120.0f;
}

void UMwWorldSubsystem::TickActorFollows(float DeltaTime)
{
	// The same opt-in flag as the combat pursuit gates this slice; without it nothing of it runs.
	static const bool bCombatPilot = FParse::Param(FCommandLine::Get(), TEXT("MWCombatPilot"));
	if (!bCombatPilot || !bConfigured)
	{
		return;
	}
	UMwWorldState* State = UMwWorldState::Get(GetWorld());
	// Nothing to do when the state holds no follow record at all.
	if (State == nullptr || State->MutableActorFollowRecords().IsEmpty())
	{
		return;
	}
	/* Temporary gated diagnostics for the MSI follow investigation: only with -MWFollowTrace, only while
	   follow records exist (checked above), throttled to about one line per 2 seconds. No gameplay effect. */
	static const bool bFollowTrace = FParse::Param(FCommandLine::Get(), TEXT("MWFollowTrace"));
	auto TraceGate = [](const FString& What)
	{
		static double LastTraceSeconds = -1e9;
		const double NowSeconds = FPlatformTime::Seconds();
		if (NowSeconds - LastTraceSeconds < 2.0)
		{
			return;
		}
		LastTraceSeconds = NowSeconds;
		UE_LOG(LogMw, Display, TEXT("follow trace: gate %s"), *What);
	};

	const AMwGameMode* Mode = GetWorld()->GetAuthGameMode<AMwGameMode>();
	if (!Mode || !Mode->IsSceneReady() || !IsIdle())
	{
		if (bFollowTrace)
		{
			TraceGate(Mode == nullptr ? TEXT("no gamemode")
				: (!Mode->IsSceneReady() ? TEXT("Mode->IsSceneReady false") : TEXT("IsIdle false")));
		}
		return;
	}
	// A window of the interface holds the input: the following waits for a later tick.
	if (MwUiBlocksGameInput(GetWorld()))
	{
		if (bFollowTrace)
		{
			TraceGate(TEXT("MwUiBlocksGameInput true"));
		}
		return;
	}
	const APlayerController* PlayerController = GetWorld()->GetFirstPlayerController();
	const APawn* Pawn = PlayerController ? PlayerController->GetPawn() : nullptr;
	if (Pawn == nullptr || !Content.IsValid())
	{
		return;
	}

	// The 10 Hz tick: the accumulator collects the frames, and once 100 ms passed one tick runs with the time
	// clamped to one tick period, then the accumulator is back to 0.
	ActorFollowElapsed += DeltaTime;
	if (ActorFollowElapsed < FollowTickSeconds)
	{
		return;
	}
	const float StepSeconds = FMath::Min(ActorFollowElapsed, FollowTickSeconds);
	ActorFollowElapsed = 0.0f;

	/* The player's cell: the interior the game mode holds - in OneWorld the target is the actual current one -
	   else the exterior grid under the pawn. */
	const FVector PawnPos = Pawn->GetActorLocation();
	const UCharacterMovementComponent* PawnMovement = Pawn->FindComponentByClass<UCharacterMovementComponent>();
	const bool bPlayerSwimming = PawnMovement != nullptr && PawnMovement->IsSwimming();
	const UCapsuleComponent* Capsule = Pawn->FindComponentByClass<UCapsuleComponent>();
	const FVector PlayerFeet = Capsule != nullptr
		? FVector(PawnPos.X, PawnPos.Y, Capsule->GetComponentLocation().Z - Capsule->GetScaledCapsuleHalfHeight())
		: PawnPos;
	FString PlayerInterior;
	if (Mode->IsOneWorldInterior() || Mode->CellTarget().Kind == EMwCellKind::Interior)
	{
		PlayerInterior = Mode->CellTarget().File;
	}
	const FIntPoint PlayerGrid = MwCoords::GridOf(MwCoords::ToMwPosition(PawnPos));

	/* The bounded transient player trail: sample the player's ACTUAL grounded foot position once per tick.
	   Only a grounded, non-swimming pawn contributes, so no footing is ever fabricated; the ring is bounded
	   by count, span and spacing. A player cell change (door travel, interior) or a teleport-sized jump
	   clears the trail and every follower's fallback state; while the player swims the trail stops growing
	   and the fallback is disarmed (the swimming behavior itself is untouched). */
	auto AddTrailPoint = [&](const FVector& Pos, double Time)
	{
		PlayerTrail.Add({ Pos, Time });
		if (PlayerTrail.Num() > FollowTrailCapacity)
		{
			PlayerTrail.RemoveAt(0);
		}
		++PlayerTrailNext;
		PlayerTrailLastPos = Pos;
		PlayerTrailLastTime = Time;
		bPlayerTrailLastValid = true;
	};
	auto ClearPlayerTrail = [&]()
	{
		PlayerTrail.Empty();
		PlayerTrailNext = 0;
		PlayerTrailLastPos = FVector::ZeroVector;
		PlayerTrailLastTime = -1e9;
		bPlayerTrailLastValid = false;
		for (FMwActorFollow& F : State->MutableActorFollowRecords())
		{
			F.bTrailFallback = false;
			F.TrailWatchSeconds = 0.f;
			F.TrailWatchStartDistCm = -1.f;
			F.TrailCursor = 0;
		}
	};
	const FString TrailCellKey = !PlayerInterior.IsEmpty()
		? PlayerInterior
		: FString::Printf(TEXT("%d,%d"), PlayerGrid.X, PlayerGrid.Y);
	if (!PlayerTrailCellKey.IsEmpty() && !PlayerTrailCellKey.Equals(TrailCellKey, ESearchCase::IgnoreCase))
	{
		// A different world cell (door travel, interior, load): the trail of the old cell is stale.
		ClearPlayerTrail();
	}
	PlayerTrailCellKey = TrailCellKey;
	const bool bTrailGrounded = PawnMovement != nullptr && !bPlayerSwimming
		&& PawnMovement->IsMovingOnGround();
	if (bTrailGrounded)
	{
		const double TrailNow = FPlatformTime::Seconds();
		if (!bPlayerTrailLastValid)
		{
			AddTrailPoint(PlayerFeet, TrailNow);
		}
		else
		{
			const double Moved = FVector::Dist(PlayerFeet, PlayerTrailLastPos);
			if (Moved > FollowTrailMaxSpacingCm)
			{
				// A teleport-sized discontinuity: the trail is stale, clear it and start fresh.
				ClearPlayerTrail();
				AddTrailPoint(PlayerFeet, TrailNow);
			}
			else if (Moved >= FollowTrailMinSpacingCm
				|| (TrailNow - PlayerTrailLastTime >= 1.0 && Moved >= 10.0))
			{
				AddTrailPoint(PlayerFeet, TrailNow);
			}
		}
		// Drop points older than the span: the ring stays bounded in time as well as count.
		while (PlayerTrail.Num() > 0
			&& FPlatformTime::Seconds() - PlayerTrail[0].Time > FollowTrailSpanSeconds)
		{
			PlayerTrail.RemoveAt(0);
		}
	}
	else if (bPlayerSwimming)
	{
		// The player swims: the trail must not steer anyone; the fallback is disarmed until the player is
		// grounded again (the follower's own swimming and shore behavior is untouched).
		for (FMwActorFollow& F : State->MutableActorFollowRecords())
		{
			F.bTrailFallback = false;
		}
	}

	/* Runtime step 45 portion 4: the grid ownership of an exterior follower that WALKS across a grid boundary.
	   Once the record's saved pose leaves the grid its CurrentCell names, the record moves to the new cell key
	   (OriginCell and bFollowing kept), the exact old collider and its visual are destroyed, and the existing
	   queue path of this tick rebuilds the body in the new cell (the same FNpcJob pipeline, with its duplicate
	   suppression and identity). The new cell must be loaded, visible and solid; while it is not, the logical
	   owner stays the old cell and the check runs again on later ticks - stationary ones included - so a
	   follower that stops at the boundary is not lost when the old cell unloads. Logged once per boundary. */
	auto TryRelocateFollow = [&](FMwActorFollow& Follow, UMwActorColliderComponent* Actor,
		FIntPoint FollowGrid, bool bExterior) -> bool
	{
		if (!bExterior)
		{
			return false;
		}
		const FIntPoint NewGrid = MwCoords::GridOf(Follow.CurrentPosMw);
		if (NewGrid == FollowGrid)
		{
			return false;
		}
		AMwCell* NewCell = FindCell(NewGrid);
		if (NewCell == nullptr || NewCell->IsHidden() || !NewCell->IsSolid())
		{
			// Not solid yet: the logical old owner stays until the boundary is resolved.
			return false;
		}
		Follow.CurrentCell = MwLeveled::CellKey(NewGrid);
		// The exact old body goes with the old cell: the collider of this reference and its visual, nothing else.
		if (Actor != nullptr)
		{
			USkeletalMeshComponent* Visual = Actor->Visual.Get();
			Actor->DestroyComponent();
			if (Visual != nullptr)
			{
				Visual->DestroyComponent();
			}
		}
		UE_LOG(LogMw, Display, TEXT("actor follow: %s ref %u crossed the boundary to %s; the body is requeued there"),
			*Follow.BaseId, Follow.RefNum, *Follow.CurrentCell);
		return true;
	};

	for (FMwActorFollow& Follow : State->MutableActorFollowRecords())
	{
		// The cell the record stands in by its physical key: an interior by its file first, else an exterior
		// by its "x,y" grid key.
		AMwCell* Cell = FindInterior(Follow.CurrentCell);
		if (bFollowTrace)
		{
			const TCHAR* TraceWhat = nullptr;
			if (Cell == nullptr)
			{
				TraceWhat = TEXT("FindInterior null");
			}
			else if (Cell->IsHidden())
			{
				TraceWhat = TEXT("cell IsHidden");
			}
			if (TraceWhat != nullptr)
			{
				TraceGate(FString::Printf(TEXT("%s for %s key %s"), TraceWhat,
					*Follow.BaseId, *Follow.CurrentCell));
			}
		}
		FIntPoint FollowGrid = FIntPoint::ZeroValue;
		bool bExterior = false;
		if (Cell == nullptr)
		{
			FString X, Y;
			if (!Follow.CurrentCell.Split(TEXT(","), &X, &Y))
			{
				continue;
			}
			int32 GX = 0, GY = 0;
			if (!LexTryParseString(GX, *X) || !LexTryParseString(GY, *Y))
			{
				continue;
			}
			FollowGrid = FIntPoint(GX, GY);
			bExterior = true;
			Cell = FindCell(FollowGrid);
		}
		if (Cell == nullptr || Cell->IsHidden())
		{
			continue;
		}
		// The exact actor of the record: the reference number and the base id together, never the base id
		// alone - a cell holds several references of one record.
		UMwActorColliderComponent* Actor = nullptr;
		TArray<UMwActorColliderComponent*> Actors;
		Cell->GetComponents<UMwActorColliderComponent>(Actors);
		for (UMwActorColliderComponent* Candidate : Actors)
		{
			if (Candidate != nullptr && Candidate->RefNum == Follow.RefNum
				&& Candidate->BaseId.Equals(Follow.BaseId, ESearchCase::IgnoreCase))
			{
				Actor = Candidate;
				break;
			}
		}
		/* Runtime step 45 portion 3: the relocated follower without a body here. The record stands in a cell
		   other than its origin and no component of the exact reference is built in it, so the normal NPC
		   queue gets a job for the destination cell - the saved Morrowind pose as the place, the reference
		   scale as it was saved, the origin cell's dialogue name as the seed. The job is skipped when one is
		   already pending for the cell and reference, so the tick does not queue it twice; a body built by an
		   earlier job is found by the lookup above. */
		if (Actor != nullptr && bFollowTrace)
		{
			TraceGate(FString::Printf(TEXT("follow key %s cell %s visible, body ref %u found"),
				*Follow.BaseId, *Follow.CurrentCell, Follow.RefNum));
		}
		/* Runtime step 45 portion 5: the destination-side placement of a follower a door travel carried. The
		   travel commit left the record at the behind point of the player's facing there and set the pending
		   flag; this tick runs under IsIdle, so the destination cell is solid and its collision is usable.
		   While the player stands in the cell, the behind point is tried first and then lateral and forward
		   candidates around the recorded anchor; a candidate is accepted only with a walkable floor within
		   +/- 100 cm of the player's actual landing floor, a floor normal within 45 degrees, a clear body
		   capsule that ignores this follower's own collider, and room around the player. The first accepted
		   candidate wins: the record's saved pose takes it (the rebuild job below reads it) and an already
		   built body is moved to it. With no accepted candidate the record stays untouched - the pending flag
		   is never forced through an unvalidated pose. Regular follow saves and cell reloads never carry the
		   flag, so they are not repositioned here. */
		if (Follow.bPendingTravelPlacement && Actor != nullptr && Actor->Visual.IsValid())
		{
			const bool bPlayerLocal = !PlayerInterior.IsEmpty()
				? PlayerInterior.Equals(Follow.CurrentCell, ESearchCase::IgnoreCase)
				: (bExterior && FindCell(PlayerGrid) == Cell);
			if (bPlayerLocal && Cell->IsSolid())
			{
				// The nearest walkable WorldStatic floor under an XY point, bounded to the band around the
				// player's actual landing floor: the same activatable-box skip as AMwCell::GroundActors.
				auto TracePlaceFloor = [&](const FVector& UeXy, FHitResult& OutHit) -> bool
				{
					const FVector From(UeXy.X, UeXy.Y, PlayerFeet.Z + 100.0);
					const FVector To(UeXy.X, UeXy.Y, PlayerFeet.Z - 100.0);
					TArray<FHitResult> Hits;
					GetWorld()->LineTraceMultiByObjectType(Hits, From, To,
						FCollisionObjectQueryParams(ECC_WorldStatic),
						FCollisionQueryParams(SCENE_QUERY_STAT(MwFollowPlace), false));
					Hits.Sort([](const FHitResult& A, const FHitResult& B) { return A.Distance < B.Distance; });
					for (const FHitResult& Hit : Hits)
					{
						if (Hit.GetComponent() != nullptr
							&& !Hit.GetComponent()->IsA<UMwActivatableBoxComponent>()
							&& !Hit.bStartPenetrating
							&& (!bExterior
								|| Hit.GetComponent()->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block))
						{
							OutHit = Hit;
							return true;
						}
					}
					return false;
				};
				// The body volume above a floor point: the follower's own box extent, centred on the body,
				// clear of everything that blocks a pawn except this follower's own collider (the body may
				// already stand at the candidate).
				auto BodyClear = [&](const FVector& Floor) -> bool
				{
					const FVector Centre = Floor + Actor->GetComponentLocation()
						- Actor->Visual.Get()->GetComponentLocation() + FVector(0.0, 0.0, 2.0);
					const FCollisionShape Body = FCollisionShape::MakeBox(Actor->GetScaledBoxExtent());
					FCollisionQueryParams Params(SCENE_QUERY_STAT(MwFollowPlaceBody), false);
					Params.AddIgnoredComponent(Actor);
					return !GetWorld()->OverlapBlockingTestByChannel(Centre, Actor->GetComponentQuat(),
						ECC_Pawn, Body, Params);
				};
				const FVector AnchorUe = MwCoords::ToUePosition(Follow.TravelAnchorMw) + Cell->PlacementOffset;
				const FVector Forward = Pawn->GetActorRotation().Vector();
				const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
				// The behind point first (the existing preference), then the lateral and forward candidates:
				// 220 cm first, then 160 cm, the same deterministic set as the interior crossing fix.
				const TArray<FVector> Candidates = {
					MwCoords::ToUePosition(Follow.CurrentPosMw) + Cell->PlacementOffset,
					AnchorUe + Forward * 220.0, AnchorUe - Forward * 220.0,
					AnchorUe + Right * 220.0, AnchorUe - Right * 220.0,
					AnchorUe + Forward * 160.0, AnchorUe - Forward * 160.0,
					AnchorUe + Right * 160.0, AnchorUe - Right * 160.0
				};
				for (const FVector& Candidate : Candidates)
				{
					// Room around the player: the spawn must not stand on the player's actual pose.
					if (FVector::Dist2D(Candidate, PawnPos) < FollowPlaceMinPlayerCm)
					{
						continue;
					}
					FHitResult FloorHit;
					if (!TracePlaceFloor(Candidate, FloorHit))
					{
						continue;
					}
					// The wrong floor against the actual destination player landing, and the steep ground.
					if (FMath::Abs(FloorHit.ImpactPoint.Z - PlayerFeet.Z) > 100.0
						|| FloorHit.Normal.Z < 0.7071)
					{
						continue;
					}
					// Underwater exterior candidates are skipped, but the pending flag stays: the body is
					// placed once the player stands on dry ground.
					if (bExterior && PlayerFeet.Z < 0.0)
					{
						continue;
					}
					if (!BodyClear(FloorHit.ImpactPoint))
					{
						continue;
					}
					/* The accepted pose: the floor point in UE space. The record takes it back in Morrowind
					   units with the cell's placement offset taken off - the same convention as the follow step
					   - and an already built body is moved to it by the same offset the movement steps use.
					   The pending flag clears here, once the solution is applied. */
					const FVector Accepted = FloorHit.ImpactPoint;
					Follow.CurrentPosMw = MwCoords::ToMwPosition(Accepted - Cell->PlacementOffset);
					if (Actor != nullptr)
					{
						const FVector BodyPos = Actor->Visual.Get() != nullptr
							? Actor->Visual.Get()->GetComponentLocation() : Actor->GetComponentLocation();
						const FVector Offset = Accepted - BodyPos;
						if (!Offset.IsNearlyZero())
						{
							Actor->AddWorldOffset(Offset, false, nullptr);
							if (USkeletalMeshComponent* VisualNow = Actor->Visual.Get())
							{
								VisualNow->AddWorldOffset(Offset, false, nullptr);
							}
						}
					}
					Follow.bPendingTravelPlacement = false;
					UE_LOG(LogMw, Display,
						TEXT("follow travel placement: %s ref %u accepted at %s in %s (body %s)"),
						*Follow.BaseId, Follow.RefNum, *Accepted.ToCompactString(), *Cell->CellKey(),
						Actor != nullptr ? TEXT("moved") : TEXT("queued"));
					break;
				}
			}
		}
		if (Actor == nullptr && !Follow.CurrentCell.Equals(Follow.OriginCell, ESearchCase::IgnoreCase))
		{
			const FString RefId = FString::Printf(TEXT("%u"), Follow.RefNum);
			bool bPending = false;
			for (const FNpcJob& Pending : NpcJobs)
			{
				if (!Pending.bCreature && Pending.CellKey == Cell->CellKey()
					&& Pending.Placed.Id == RefId
					&& Pending.Placed.BaseId.Equals(Follow.BaseId, ESearchCase::IgnoreCase))
				{
					bPending = true;
					break;
				}
			}
			if (bFollowTrace)
			{
				TraceGate(FString::Printf(TEXT("no-body %s ref %u in %s (no matching ref actor): pending=%d Npcs.Contains=%d NpcsEnabled=%d"),
					*Follow.BaseId, Follow.RefNum, *Cell->CellKey(),
					bPending ? 1 : 0,
					Content->Npcs.Contains(Follow.BaseId) ? 1 : 0,
					CVarNpcsEnabled.GetValueOnGameThread() != 0 ? 1 : 0));
			}
			if (!bPending && Content->Npcs.Contains(Follow.BaseId)
				&& CVarNpcsEnabled.GetValueOnGameThread() != 0)
			{
				FNpcJob Job;
				Job.CellKey = Cell->CellKey();
				Job.Cell = TWeakObjectPtr<AMwCell>(Cell);
				Job.bInterior = !Cell->InteriorFile.IsEmpty();
				Job.Placed.Id = RefId;
				Job.Placed.BaseId = Follow.BaseId;
				Job.Placed.RefScale = Follow.RefScale;
				Job.Placed.Transform = MwCoords::RefTransform(Follow.CurrentPosMw,
					FVector(0.0, 0.0, Follow.CurrentYawMw), 1.0);
				Job.Placed.Transform.AddToTranslation(Cell->PlacementOffset);
				Job.SeedKey = DialogueCellName(Follow.OriginCell);
				/* Runtime step 45 portion 4: an exterior follower whose saved pose is below the water level keeps
				   that vertical pose across the transfer - the job skips grounding in StepNpc, so the surface pose
				   does not snap to the deep seabed while the body is rebuilt. */
				Job.bKeepSavedVerticalPose = bExterior && Follow.CurrentPosMw.Z < 0.0;
				/* Interior crossing fix: an active interior follow record whose saved candidate stands where the
				   crossing happens (within 650 cm XY and 150 cm Z of the walking player's feet) is checked against
				   the player's actual floor. When the saved candidate has no walkable WorldStatic floor within
				   +/- 100 cm of the player's floor - the pose the arrival left behind, over a hole or above a
				   lower floor - AMwCell::GroundActors would ground the rebuilt body one cell down and the next
				   door would reject it. Instead a supported fallback around the player is chosen: deterministic
				   forward, backward, right and left offsets at 220 cm, then 160 cm, each requiring a walkable
				   floor (normal within 45 degrees) within +/- 100 cm of the player's floor and 180 cm of
				   clearance above it. The job takes the selected floor in UE space with the cell's placement
				   offset applied exactly once; the saved yaw, the reference scale and the whole identity of the
				   record stay. Dry exterior arrivals use the same search with Pawn-blocking support and clearance. */
				const bool bLocalInterior = !bExterior && !PlayerInterior.IsEmpty()
					&& PlayerInterior.Equals(Follow.CurrentCell, ESearchCase::IgnoreCase);
				const bool bLocalDryExterior = bExterior && !Job.bKeepSavedVerticalPose
					&& PlayerInterior.IsEmpty() && FindCell(PlayerGrid) == Cell;
				if (Follow.bFollowing && (bLocalInterior || bLocalDryExterior))
				{
					const FVector SavedUe = MwCoords::ToUePosition(Follow.CurrentPosMw) + Cell->PlacementOffset;
					/* Interior continue fix: an active local interior follower whose saved pose still stands on
					   walkable geometry keeps that saved vertical pose across the rebuild. A compact probe - the
					   saved XY centre plus four cardinal offsets 20 cm out, inside the body's own footprint -
					   fires a short Pawn-channel ray under each point (skipping actor collider boxes and
					   activatable bounds, the same skips as the grounding and placement traces), so a pose whose
					   support only its footprint edge still touches - a plank, a bridge deck whose centre line
					   spans a gap - is supported where a centre-only trace missed it; the job then keeps the
					   saved pose instead of AMwCell::GroundActors dropping the rebuilt body one level below. An
					   unsupported saved pose falls through to the crossing fallback below unchanged; the dry
					   exterior and swimming paths are untouched. */
					if (bLocalInterior && !Job.bKeepSavedVerticalPose)
					{
						const TArray<FVector> SupportProbes = {
							SavedUe,
							SavedUe + FVector(20.0, 0.0, 0.0), SavedUe - FVector(20.0, 0.0, 0.0),
							SavedUe + FVector(0.0, 20.0, 0.0), SavedUe - FVector(0.0, 20.0, 0.0)
						};
						// The deepest surface the probes actually met, for the failure log; unset = no surface.
						TOptional<double> SampledZ;
						for (const FVector& ProbeUe : SupportProbes)
						{
							if (Job.bKeepSavedVerticalPose)
							{
								break;
							}
							const FVector SupportFrom(ProbeUe.X, ProbeUe.Y, SavedUe.Z + 30.0);
							const FVector SupportTo(ProbeUe.X, ProbeUe.Y, SavedUe.Z - 30.0);
							TArray<FHitResult> SupportHits;
							GetWorld()->LineTraceMultiByChannel(SupportHits, SupportFrom, SupportTo, ECC_Pawn,
								FCollisionQueryParams(SCENE_QUERY_STAT(MwFollowSavedSupport), false));
							SupportHits.Sort([](const FHitResult& A, const FHitResult& B) { return A.Distance < B.Distance; });
							for (const FHitResult& Support : SupportHits)
							{
								if (Support.GetComponent() == nullptr
									|| Support.GetComponent()->IsA<UMwActivatableBoxComponent>()
									|| Support.GetComponent()->IsA<UMwActorColliderComponent>())
								{
									// An activatable bound or another body's box is not the floor: keep looking.
									continue;
								}
								// The nearest remaining surface is the support: it must be a real blocking hit
								// that starts outside the geometry, walkable within 25 cm of the saved feet, or
								// the probe moves on to the next offset and the pose stays unsupported.
								if (Support.bBlockingHit && !Support.bStartPenetrating
									&& FMath::Abs(Support.ImpactPoint.Z - SavedUe.Z) <= 25.0
									&& Support.ImpactNormal.Z >= 0.65)
								{
									Job.bKeepSavedVerticalPose = true;
									if (bFollowTrace)
									{
										UE_LOG(LogMw, Display,
											TEXT("follow trace: %s ref %u saved pose supported at %s (probe %s); vertical pose kept"),
											*Follow.BaseId, Follow.RefNum, *Support.ImpactPoint.ToCompactString(),
											*ProbeUe.ToCompactString());
									}
									break;
								}
								// A too-low or too-steep surface still counts as what this probe sampled.
								const double SupportZ = static_cast<double>(Support.ImpactPoint.Z);
								SampledZ = SampledZ.IsSet()
									? FMath::Min(SampledZ.GetValue(), SupportZ) : SupportZ;
								break;
							}
						}
						if (!Job.bKeepSavedVerticalPose && bFollowTrace)
						{
							UE_LOG(LogMw, Display,
								TEXT("follow trace: %s ref %u saved pose unsupported (saved Z=%.1f sampled Z=%s)"),
								*Follow.BaseId, Follow.RefNum, SavedUe.Z,
								!SampledZ.IsSet() ? TEXT("none") : *FString::Printf(TEXT("%.1f"), SampledZ.GetValue()));
						}
					}
					const bool bCrossingNear = FVector::Dist2D(SavedUe, PawnPos) <= 650.0
						&& FMath::Abs(SavedUe.Z - PlayerFeet.Z) <= 150.0
						&& (!bLocalDryExterior || PlayerFeet.Z >= 0.0);
					// A saved pose kept by the support check above must not be re-grounded to a lower level.
					if (!Job.bKeepSavedVerticalPose && bCrossingNear)
					{
						// The nearest walkable WorldStatic floor under an XY point, bounded to the band around
						// the player's floor: the same activatable-box skip as AMwCell::GroundActors.
						auto TraceFloorBand = [&](const FVector& UeXy, FHitResult& OutHit) -> bool
						{
							const FVector From(UeXy.X, UeXy.Y, PlayerFeet.Z + 100.0);
							const FVector To(UeXy.X, UeXy.Y, PlayerFeet.Z - 100.0);
							TArray<FHitResult> Hits;
							GetWorld()->LineTraceMultiByObjectType(Hits, From, To,
								FCollisionObjectQueryParams(ECC_WorldStatic),
								FCollisionQueryParams(SCENE_QUERY_STAT(MwFollowGround), false));
							Hits.Sort([](const FHitResult& A, const FHitResult& B) { return A.Distance < B.Distance; });
							for (const FHitResult& Hit : Hits)
							{
								if (Hit.GetComponent() != nullptr
									&& !Hit.GetComponent()->IsA<UMwActivatableBoxComponent>()
									&& (!bLocalDryExterior || (!Hit.bStartPenetrating
										&& Hit.GetComponent()->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block)))
								{
									OutHit = Hit;
									return true;
								}
							}
							return false;
						};
						auto HasClearance = [&](const FVector& Floor) -> bool
						{
							const FVector Centre = Floor + FVector(0.0, 0.0, 97.0);
							const FCollisionShape Body = FCollisionShape::MakeCapsule(42.0f, 95.0f);
							const FCollisionQueryParams Params(SCENE_QUERY_STAT(MwFollowClearance), false);
							return bLocalDryExterior
								? !GetWorld()->OverlapBlockingTestByChannel(Centre, FQuat::Identity, ECC_Pawn, Body, Params)
								: !GetWorld()->OverlapAnyTestByObjectType(Centre, FQuat::Identity,
									FCollisionObjectQueryParams(ECC_WorldStatic), Body, Params);
						};
						FHitResult SavedHit;
						const bool bSavedFloorNear = TraceFloorBand(SavedUe, SavedHit)
							&& FMath::Abs(SavedHit.ImpactPoint.Z - PlayerFeet.Z) <= 100.0;
						if (bSavedFloorNear && SavedHit.ImpactNormal.Z >= 0.7071
							&& (!bLocalDryExterior || HasClearance(SavedHit.ImpactPoint)))
						{
							FVector Grounded = SavedUe;
							Grounded.Z = SavedHit.ImpactPoint.Z;
							Job.Placed.Transform.SetTranslation(Grounded);
							Job.bKeepSavedVerticalPose = bLocalDryExterior;
						}
						else
						{
							const FVector Forward = Pawn->GetActorRotation().Vector();
							const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward);
							// Deterministic candidate set: 220 cm first (outside the 175 cm stop ring), then 160.
							const TArray<FVector2D> Offsets = {
								FVector2D(220.0, 0.0), FVector2D(-220.0, 0.0),
								FVector2D(0.0, 220.0), FVector2D(0.0, -220.0),
								FVector2D(160.0, 0.0), FVector2D(-160.0, 0.0),
								FVector2D(0.0, 160.0), FVector2D(0.0, -160.0)
							};
							for (const FVector2D& Offset : Offsets)
							{
								const FVector Candidate = PlayerFeet + Forward * Offset.X + Right * Offset.Y;
								FHitResult FloorHit;
								if (!TraceFloorBand(Candidate, FloorHit))
								{
									continue;
								}
								if (FMath::Abs(FloorHit.ImpactPoint.Z - PlayerFeet.Z) > 100.0
									|| FloorHit.Normal.Z < 0.7071)
								{
									continue;
								}
								// Clearance: capsule around the body volume above the floor, or the body would clip.
								if (!HasClearance(FloorHit.ImpactPoint))
								{
									continue;
								}
								Job.Placed.Transform.SetTranslation(FloorHit.ImpactPoint);
								Job.bKeepSavedVerticalPose = bLocalDryExterior;
								if (bFollowTrace)
								{
									UE_LOG(LogMw, Display,
										TEXT("follow trace: %s ref %u saved pose has no floor near the player; body queued at fallback %s"),
										*Follow.BaseId, Follow.RefNum, *Candidate.ToCompactString());
								}
								break;
							}
						}
					}
				}
				NpcJobs.Add(MoveTemp(Job));
				UE_LOG(LogMw, Display, TEXT("actor follow: queued body for %s ref %u in %s"),
					*Follow.BaseId, Follow.RefNum, *Cell->CellKey());
			}
			continue;
		}
		if (!Follow.bFollowing)
		{
			continue;
		}
		if (Actor == nullptr)
		{
			continue;
		}
		// Alive: the per-ref stats under the origin identity of the record (the origin cell and the
		// reference number), the way the combat slice reads them.
		FMwActorStats FollowStats;
		if (!State->ActorCombatStats(*Content, Follow.OriginCell, Follow.RefNum, Follow.BaseId, FollowStats)
			|| FollowStats.Health.Current <= 0.f)
		{
			continue;
		}
		// The pose: the visual component when it is there, else the collider box; the Morrowind position
		// takes the cell's placement offset off.
		const USkeletalMeshComponent* Visual = Actor->Visual.Get();
		const FVector ActorPos = Visual ? Visual->GetComponentLocation() : Actor->GetComponentLocation();
		const FVector ActorMw = MwCoords::ToMwPosition(ActorPos - Cell->PlacementOffset);
		// Arrival: the actor itself within 256 Morrowind units XY and 96 Z of the destination, in the cell
		// whose display name is the destination the script asked for. An indefinite record (the general AiFollow
		// of the player) never arrives, so it is exempt from the completion.
		if (!Follow.bIndefinite
			&& DialogueCellName(Follow.CurrentCell).Equals(Follow.DestinationCell, ESearchCase::IgnoreCase)
			&& FVector::Dist2D(ActorMw, Follow.DestinationPosMw) <= FollowArriveXYMw
			&& FMath::Abs(ActorMw.Z - Follow.DestinationPosMw.Z) <= FollowArriveZMw)
		{
			Follow.bFollowing = false;
			UE_LOG(LogMw, Display, TEXT("actor follow: %s arrived at %s"), *Actor->Describe(),
				*Follow.DestinationCell);
			continue;
		}
		// The player must share the cell: the same interior, or the same or an adjacent visible exterior.
		if (!PlayerInterior.IsEmpty())
		{
			if (!PlayerInterior.Equals(Follow.CurrentCell, ESearchCase::IgnoreCase))
			{
				continue;
			}
		}
		else
		{
			if (!bExterior)
			{
				continue;
			}
			if (FMath::Abs(FollowGrid.X - PlayerGrid.X) > 1 || FMath::Abs(FollowGrid.Y - PlayerGrid.Y) > 1)
			{
				continue;
			}
			const AMwCell* PlayerCell = FindCell(PlayerGrid);
			if (PlayerCell == nullptr || PlayerCell->IsHidden())
			{
				continue;
			}
		}
		/* The boundary check also runs on a tick that will not step (the stop ring, an obstruction, a blocked
		   corridor): a record whose saved pose already left its grid is transferred as soon as the new cell is
		   solid, so a follower that stops at the boundary is not lost when the old cell unloads. */
		if (TryRelocateFollow(Follow, Actor, FollowGrid, bExterior))
		{
			continue;
		}
		/* The step toward the player, horizontal only: the smaller of the speed for this tick and the
		   distance left over the stop ring. The gates are centimetres of the world, measured on the UE poses
		   (the same cell, so the placement offset cancels): no walking across a Z difference over 145 cm or a
		   distance over 1800 cm, and no teleport - TryStepOnGround refuses a blocked corridor, so the body
		   never cuts a wall. The waterline exemption below relaxes only the Z gate near the surface. */
		// Use a common water-surface height for a follower near the waterline while the player swims or
		// ascends the shore, so the follower climbs out with them instead of stopping at the Z gate.
		const TOptional<double> WaterZ = bExterior ? TOptional<double>(0.0) : TOptional<double>();
		/* The dry-route preference: while the actual player is grounded above the water surface (the surface
		   they recently traversed is dry ground), a follower still standing on dry support must not shortcut
		   through nearby water: the step rejects entering swim and landing beneath the surface before
		   movement, while the ordinary dry stepping, detours, bypasses and the trail stay unchanged. A
		   follower already in the water, or a player who has entered the water, is unaffected. */
		const bool bDryRoutePreferred = WaterZ.IsSet() && bTrailGrounded && PlayerFeet.Z >= *WaterZ;
		FVector ToPlayerUe = (Visual != nullptr ? PlayerFeet : PawnPos) - ActorPos;
		const bool bPlayerAtShore = WaterZ.IsSet() && Visual != nullptr
			&& PlayerFeet.Z >= *WaterZ && PlayerFeet.Z <= *WaterZ + FollowShoreReachCm
			&& ActorPos.Z <= *WaterZ + FollowShoreFollowerAboveWaterCm;
		if ((bPlayerSwimming || bPlayerAtShore) && WaterZ.IsSet() && FMath::Abs(ActorPos.Z - *WaterZ) <= FollowZDiffCm)
		{
			ToPlayerUe.Z = *WaterZ - ActorPos.Z;
		}
		const float DistXY = static_cast<float>(FVector::Dist2D(ActorPos, PawnPos));
		/* The net-closing window of the trail fallback: for an active exterior follower, watch the NET
		   closing progress over a 2.5 s window - the distance at the window start minus the distance now.
		   Materially insufficient closing (under 120 cm, while the body walks at 165 cm/s) arms the
		   fallback: the step direction then re-aims at the recent actual grounded player footprints instead
		   of the player's live pose. This triggers on the progress itself, not on a failed sweep: an
		   oscillating or water-cutting step that is accepted still counts here. */
		if (bExterior && !Follow.bTrailFallback && !bPlayerSwimming)
		{
			if (Follow.TrailWatchStartDistCm < 0.f)
			{
				Follow.TrailWatchSeconds = 0.f;
				Follow.TrailWatchStartDistCm = DistXY;
			}
			else
			{
				Follow.TrailWatchSeconds += StepSeconds;
				if (Follow.TrailWatchSeconds >= FollowTrailStallSeconds)
				{
					if (Follow.TrailWatchStartDistCm - DistXY < FollowTrailStallMinClosingCm)
					{
						Follow.bTrailFallback = true;
						// The cursor starts at the oldest valid trail point and only ever moves forward.
						Follow.TrailCursor = static_cast<uint32>(PlayerTrailNext - PlayerTrail.Num());
						if (bFollowTrace)
						{
							UE_LOG(LogMw, Display,
								TEXT("follow trace: %s ref %u net closing stalled (%.0f cm in %.1f s); trail fallback armed"),
								*Follow.BaseId, Follow.RefNum,
								Follow.TrailWatchStartDistCm - DistXY, Follow.TrailWatchSeconds);
						}
					}
					Follow.TrailWatchSeconds = 0.f;
					Follow.TrailWatchStartDistCm = DistXY;
				}
			}
		}
		// Exterior: relax the Z gate along walkable slopes (rise proportional to horizontal distance);
		// interiors get a capped rise allowance (450 cm max) so indoor stairs can be attempted --
		// this only allows movement attempts; TryStepForFollower still enforces local sweep and
		// support per step. Missing visual falls back to the fixed 145 cm limit.
		const float MaxFollowZ = Visual != nullptr
			? FMath::Max(FollowZDiffCm,
				bExterior ? DistXY * FollowExteriorSlopeRisePerCm
						: FMath::Min(450.0f, static_cast<float>(DistXY * FollowExteriorSlopeRisePerCm)))
			: FollowZDiffCm;
		if (DistXY <= FollowStopCm || FMath::Abs(ToPlayerUe.Z) > MaxFollowZ || DistXY > FollowMaxDistCm)
		{
			// A gate rejection ends any committed bypass: no stale continuation on a later tick.
			Follow.AvoidanceRemainingCm = 0.f;
			Follow.AvoidanceDirection = FVector::ZeroVector;
			Follow.AvoidanceSide = 0;
			Follow.AvoidanceFailedTicks = 0;
			Follow.bAvoidanceSideFlipped = false;
			// Standing next to the player is the success case of the trail fallback: disarm it.
			if (DistXY <= FollowStopCm)
			{
				Follow.bTrailFallback = false;
				Follow.TrailWatchStartDistCm = -1.f;
			}
			continue;
		}
		const float MoveCm = FMath::Min(FollowSpeedCm * StepSeconds, DistXY - FollowStopCm);
		if (MoveCm <= 0.0f)
		{
			Follow.AvoidanceRemainingCm = 0.f;
			Follow.AvoidanceDirection = FVector::ZeroVector;
			Follow.AvoidanceSide = 0;
			Follow.AvoidanceFailedTicks = 0;
			Follow.bAvoidanceSideFlipped = false;
			continue;
		}
		FVector Direction = FVector(ToPlayerUe.X, ToPlayerUe.Y, 0.0).GetSafeNormal();
		/* The armed trail fallback re-aims the step at the recent actual grounded player footprints: the
		   nearest viable OLDER point within safe horizontal and vertical reach, chosen from the monotonic
		   cursor forward, so the body continues through chronologically adjacent points and never shortcuts
		   back over ground it has passed. The step itself is unchanged - the same TryStepForFollower sweep,
		   the same detour and bypass logic below - so no teleport and no fabricated footing: a point that is
		   out of reach is skipped, and with no viable point the fallback disarms and the ordinary route takes
		   over for the tick. */
		if (Follow.bTrailFallback)
		{
			if (PlayerTrail.IsEmpty())
			{
				// Nothing to walk yet: disarm and let the ordinary route take over.
				Follow.bTrailFallback = false;
				Follow.TrailWatchStartDistCm = -1.f;
				continue;
			}
			const uint64 TrailFirstValid = PlayerTrailNext - PlayerTrail.Num();
			if (Follow.TrailCursor < TrailFirstValid)
			{
				// The points behind the cursor expired: the cursor moves forward to the oldest valid one.
				Follow.TrailCursor = static_cast<uint32>(TrailFirstValid);
			}
			// Advance past the points the body already stands next to (chronological adjacency).
			while (Follow.TrailCursor + 1 < PlayerTrailNext
				&& FVector::Dist2D(PlayerTrail[Follow.TrailCursor - TrailFirstValid].Pos, ActorPos)
					<= FollowTrailTargetReachedCm)
			{
				++Follow.TrailCursor;
			}
			bool bTrailTargetFound = false;
			for (uint64 TrailAbs = Follow.TrailCursor; TrailAbs < PlayerTrailNext; ++TrailAbs)
			{
				const FVector TrailPos = PlayerTrail[TrailAbs - TrailFirstValid].Pos;
				if (FVector::Dist2D(TrailPos, ActorPos) > FollowTrailReachCm)
				{
					continue;
				}
				if (FMath::Abs(TrailPos.Z - ActorPos.Z) > FollowZDiffCm)
				{
					continue;
				}
				Follow.TrailCursor = static_cast<uint32>(TrailAbs);
				Direction = FVector(TrailPos.X - ActorPos.X, TrailPos.Y - ActorPos.Y, 0.0).GetSafeNormal();
				bTrailTargetFound = true;
				break;
			}
			if (!bTrailTargetFound)
			{
				/* No viable point within reach: disarm the fallback and reset the watch, then fall through
				   to the ordinary route so the body keeps moving toward the player's live pose instead of
				   freezing; the stall window can rearm the fallback on a later tick. The previous heading
				   episode is reset with it, so the ordinary route is not blocked by a stale commitment. */
				Follow.bTrailFallback = false;
				Follow.TrailWatchStartDistCm = -1.f;
				Follow.AvoidanceRemainingCm = 0.f;
				Follow.AvoidanceFailedTicks = 0;
				Follow.bAvoidanceSideFlipped = false;
			}
		}
		bool bStepped = false;
		/* A committed episode runs first and on its own: the ordinary direct path is not retried while it
		   lives. Each tick reattempts the preferred world heading at the smaller of the tick move and the
		   remaining budget, and on a failure walks the same-side yaw angles around the player direction -
		   90, 45, 135, 157.5 and 180 degrees times the side sign - one step at a time. A success updates the
		   preferred heading and spends the commanded XY distance from the budget; a tick where every attempt
		   failed counts, and after three failed ticks the opposite side is tried once with the budget kept,
		   and after three more the episode ends and the ordinary route takes over. */
		if (Follow.AvoidanceRemainingCm > 0.f)
		{
			const float AvoidMoveCm = FMath::Min(MoveCm, Follow.AvoidanceRemainingCm);
			// Probe the preferred heading only when one is set; a flip clears it, so the side walk runs.
			const bool bProbePreferred = !Follow.AvoidanceDirection.IsNearlyZero();
			const FVector PreferredStep = Follow.AvoidanceDirection * AvoidMoveCm;
			if (bProbePreferred && Actor->TryStepForFollower(PreferredStep, WaterZ, bDryRoutePreferred,
				bPlayerSwimming && WaterZ.IsSet() ? TOptional<double>(PlayerFeet.Z) : TOptional<double>()))
			{
				bStepped = true;
				Follow.AvoidanceDirection = FVector(PreferredStep.X, PreferredStep.Y, 0.0).GetSafeNormal();
				Follow.AvoidanceFailedTicks = 0;
			}
			else
			{
				const float SideSign = Follow.AvoidanceSide >= 0 ? 1.f : -1.f;
				const float SideAngles[] = { 90.0f, 45.0f, 135.0f, 157.5f, 180.0f };
				for (const float SideAngle : SideAngles)
				{
					const FVector SideStep = Direction.RotateAngleAxis(SideSign * SideAngle, FVector::UpVector)
						* AvoidMoveCm;
					if (Actor->TryStepForFollower(SideStep, WaterZ, bDryRoutePreferred,
						bPlayerSwimming && WaterZ.IsSet() ? TOptional<double>(PlayerFeet.Z) : TOptional<double>()))
					{
						bStepped = true;
						Follow.AvoidanceDirection = FVector(SideStep.X, SideStep.Y, 0.0).GetSafeNormal();
						Follow.AvoidanceFailedTicks = 0;
						break;
					}
				}
			}
			if (bStepped)
			{
				// The budget spends the actual commanded XY step, not the distance walked.
				Follow.AvoidanceRemainingCm -= AvoidMoveCm;
				if (Follow.AvoidanceRemainingCm <= 0.f)
				{
					Follow.AvoidanceRemainingCm = 0.f;
					Follow.AvoidanceDirection = FVector::ZeroVector;
					Follow.AvoidanceSide = 0;
					Follow.AvoidanceFailedTicks = 0;
					Follow.bAvoidanceSideFlipped = false;
				}
			}
			else
			{
				// Every attempt of this tick failed: count it, flip the side once after three, and end the
				// episode after three more failed ticks on the flipped side.
				++Follow.AvoidanceFailedTicks;
				if (!Follow.bAvoidanceSideFlipped && Follow.AvoidanceFailedTicks >= FollowAvoidanceFlipTicks)
				{
					Follow.AvoidanceSide = static_cast<int8>(-Follow.AvoidanceSide);
					Follow.AvoidanceFailedTicks = 0;
					Follow.bAvoidanceSideFlipped = true;
					// The old preferred heading belongs to the abandoned side: drop it.
					Follow.AvoidanceDirection = FVector::ZeroVector;
					if (bFollowTrace)
					{
						UE_LOG(LogMw, Display,
							TEXT("follow trace: %s ref %u bypass side flipped to %+d, %.0f cm left"),
							*Follow.BaseId, Follow.RefNum, Follow.AvoidanceSide, Follow.AvoidanceRemainingCm);
					}
				}
				else if (Follow.AvoidanceFailedTicks >= FollowAvoidanceFlipTicks)
				{
					Follow.AvoidanceRemainingCm = 0.f;
					Follow.AvoidanceDirection = FVector::ZeroVector;
					Follow.AvoidanceSide = 0;
					Follow.AvoidanceFailedTicks = 0;
					Follow.bAvoidanceSideFlipped = false;
				}
				continue;
			}
		}
		else
		{
			const FVector Step = Direction * MoveCm;
			if (Actor->TryStepForFollower(Step, WaterZ, bDryRoutePreferred,
				bPlayerSwimming && WaterZ.IsSet() ? TOptional<double>(PlayerFeet.Z) : TOptional<double>()))
			{
				bStepped = true;
			}
			else
			{
				// An obstruction: a small detour around it - the step turned 45 degrees left, then right, at
				// half the length - before waiting for the next tick.
				const FVector DetourLeft =
					Direction.RotateAngleAxis(45.0f, FVector::UpVector) * (MoveCm * 0.5f);
				const FVector DetourRight =
					Direction.RotateAngleAxis(-45.0f, FVector::UpVector) * (MoveCm * 0.5f);
				if (Actor->TryStepForFollower(DetourLeft, WaterZ, bDryRoutePreferred,
					bPlayerSwimming && WaterZ.IsSet() ? TOptional<double>(PlayerFeet.Z) : TOptional<double>())
					|| Actor->TryStepForFollower(DetourRight, WaterZ, bDryRoutePreferred,
						bPlayerSwimming && WaterZ.IsSet() ? TOptional<double>(PlayerFeet.Z) : TOptional<double>()))
				{
					bStepped = true;
				}
				else
				{
					/* All three common paths failed: the wide bypass at the full move length, -90, +90,
					   -135, +135, -157.5, +157.5 degrees and straight back, the first collision-safe heading
					   wins and starts an episode: its world heading, its side (the sign of the yaw offset,
					   -1 for the exact reverse) and the full 360 cm budget minus the commanded step. */
					const FVector Bypasses[] = {
						Direction.RotateAngleAxis(-90.0f, FVector::UpVector) * MoveCm,
						Direction.RotateAngleAxis(90.0f, FVector::UpVector) * MoveCm,
						Direction.RotateAngleAxis(-135.0f, FVector::UpVector) * MoveCm,
						Direction.RotateAngleAxis(135.0f, FVector::UpVector) * MoveCm,
						Direction.RotateAngleAxis(-157.5f, FVector::UpVector) * MoveCm,
						Direction.RotateAngleAxis(157.5f, FVector::UpVector) * MoveCm,
						-Direction * MoveCm
					};
					const float BypassAngles[] = { -90.0f, 90.0f, -135.0f, 135.0f, -157.5f, 157.5f, 180.0f };
					for (int32 BypassIndex = 0; BypassIndex < UE_ARRAY_COUNT(Bypasses); ++BypassIndex)
					{
						if (Actor->TryStepForFollower(Bypasses[BypassIndex], WaterZ, bDryRoutePreferred,
							bPlayerSwimming && WaterZ.IsSet() ? TOptional<double>(PlayerFeet.Z) : TOptional<double>()))
						{
							bStepped = true;
							Follow.AvoidanceDirection = FVector(Bypasses[BypassIndex].X, Bypasses[BypassIndex].Y, 0.0).GetSafeNormal();
							// The side is the sign of the yaw offset from the player direction; the exact
							// reverse (180 degrees) has no side and commits -1.
							Follow.AvoidanceSide = BypassAngles[BypassIndex] < 0.f
								? static_cast<int8>(-1) : static_cast<int8>(1);
							Follow.AvoidanceFailedTicks = 0;
							Follow.bAvoidanceSideFlipped = false;
							Follow.AvoidanceRemainingCm = FollowAvoidanceBudgetCm - MoveCm;
							if (Follow.AvoidanceRemainingCm <= 0.f)
							{
								Follow.AvoidanceRemainingCm = 0.f;
								Follow.AvoidanceDirection = FVector::ZeroVector;
								Follow.AvoidanceSide = 0;
								Follow.AvoidanceFailedTicks = 0;
								Follow.bAvoidanceSideFlipped = false;
							}
							else if (bFollowTrace)
							{
								UE_LOG(LogMw, Display,
									TEXT("follow trace: %s ref %u bypass episode started, side %+d, %.0f cm left"),
									*Follow.BaseId, Follow.RefNum, Follow.AvoidanceSide, Follow.AvoidanceRemainingCm);
							}
							break;
						}
					}
					if (!bStepped)
					{
						continue;
					}
				}
			}
		}
		// The record follows the actual visual pose after the step: the position with the cell's placement
		// offset taken off, and the yaw of the visual component in Morrowind degrees.
		const USkeletalMeshComponent* VisualAfter = Actor->Visual.Get();
		const FVector NewPos = VisualAfter ? VisualAfter->GetComponentLocation() : Actor->GetComponentLocation();
		Follow.CurrentPosMw = MwCoords::ToMwPosition(NewPos - Cell->PlacementOffset);
		const FQuat PoseQuat = VisualAfter ? VisualAfter->GetComponentQuat() : Actor->GetComponentQuat();
		Follow.CurrentYawMw = MwCoords::ToMwRotation(PoseQuat).Z;
		// The step may have carried the record across a grid boundary: hand the ownership over at once when the
		// new cell is solid, and let the next tick's queue path rebuild the body there.
		TryRelocateFollow(Follow, Actor, FollowGrid, bExterior);
	}
}

/* The yield to a stuck player: the constants, all in centimetres and seconds. A horizontal velocity below
   YieldStuckSpeedCm counts as stopped; the window must run YieldStuckWindowSeconds before the sweep starts;
   the sweep then runs at 10 Hz while the player stays stuck. The sweep reaches YieldSweepReachCm ahead of the
   player with a slightly shrunken copy of the player's own capsule, so a wall in between blocks the query the
   way it blocks the player. The NPC steps: YieldScanStepCm sideways on each side, then the same along the
   player's input direction, each through UMwActorColliderComponent::TryStepOnGround, which refuses a blocked
   corridor, so no step goes through a wall. One step of at most YieldScanStepCm runs per sweep, which at
   10 Hz is at most YieldScanStepCm * 10 = 200 cm/s - a scan of short steps, never a large jump. */
namespace
{
	constexpr float YieldStuckSpeedCm = 12.0f;
	constexpr float YieldStuckWindowSeconds = 0.5f;
	constexpr float YieldSweepSeconds = 0.1f;
	constexpr float YieldSweepReachCm = 45.0f;
	constexpr float YieldScanStepCm = 20.0f;
	// An NPC whose collider already moves faster than this horizontally is not stationary and is left alone.
	constexpr float YieldStationarySpeedCm = 5.0f;
}

void UMwWorldSubsystem::TickYieldToPlayer(float DeltaSeconds)
{
	if (!bConfigured)
	{
		return;
	}
	const AMwGameMode* Mode = GetWorld()->GetAuthGameMode<AMwGameMode>();
	UMwWorldState* State = UMwWorldState::Get(GetWorld());
	const APlayerController* PlayerController = GetWorld()->GetFirstPlayerController();
	const APawn* Pawn = PlayerController ? PlayerController->GetPawn() : nullptr;
	const UCapsuleComponent* Capsule = Pawn ? Pawn->FindComponentByClass<UCapsuleComponent>() : nullptr;
	if (Mode == nullptr || !Mode->IsSceneReady() || !IsIdle() || State == nullptr || Pawn == nullptr
		|| Capsule == nullptr || !Content.IsValid())
	{
		YieldStuckSeconds = 0.0f;
		YieldSweepElapsed = 0.0f;
		return;
	}
	/* A window of the interface holds the input: no yield and no stuck window, so a menu does not leave a
	   stale window that fires the moment it closes. */
	if (MwUiBlocksGameInput(GetWorld()))
	{
		YieldStuckSeconds = 0.0f;
		YieldSweepElapsed = 0.0f;
		return;
	}
	/* The player is alive: the same cached player health TickCombatPursuit reads for the defeat modal. A dead
	   player asks no one to yield. */
	if (State->MutablePlayerStats(Content.Get()).Health.Current <= 0.f)
	{
		YieldStuckSeconds = 0.0f;
		YieldSweepElapsed = 0.0f;
		return;
	}

	// The ACTUAL input and the ACTUAL velocity: the window counts only while the player holds horizontal
	// movement and the pawn's movement really is stopped.
	const FVector Input = Pawn->GetLastMovementInputVector();
	const FVector Direction = FVector(Input.X, Input.Y, 0.0).GetSafeNormal();
	if (Direction.IsNearlyZero() || Pawn->GetVelocity().Size2D() >= YieldStuckSpeedCm)
	{
		// Moving freely or holding no key: no behaviour at all, and the window restarts from zero.
		YieldStuckSeconds = 0.0f;
		YieldSweepElapsed = 0.0f;
		return;
	}
	YieldStuckSeconds += DeltaSeconds;
	if (YieldStuckSeconds < YieldStuckWindowSeconds)
	{
		return;
	}

	// The 10 Hz sweep, once the window has run: the accumulator collects the frames, and once 100 ms passed
	// one sweep runs and the accumulator is back to 0.
	YieldSweepElapsed += DeltaSeconds;
	if (YieldSweepElapsed < YieldSweepSeconds)
	{
		return;
	}
	YieldSweepElapsed = 0.0f;

	// The player's own cell: the interior the game mode holds - in OneWorld the target is the actual current
	// one - else the exterior grid cell under the pawn.
	const FVector PawnPos = Pawn->GetActorLocation();
	FString PlayerInterior;
	if (Mode->IsOneWorldInterior() || Mode->CellTarget().Kind == EMwCellKind::Interior)
	{
		PlayerInterior = Mode->CellTarget().File;
	}
	AMwCell* Cell = PlayerInterior.IsEmpty()
		? FindCell(MwCoords::GridOf(MwCoords::ToMwPosition(PawnPos)))
		: FindInterior(PlayerInterior);
	if (Cell == nullptr || Cell->IsHidden())
	{
		return;
	}

	/* The short forward sweep: a copy of the player's own capsule, 5 cm shorter in half-height and lifted 3 cm
	   above the capsule centre, swept YieldSweepReachCm along the player's actual input direction, with
	   ECC_Visibility and the whole pawn ignored. This is the physical reality of the narrow corridor: a first
	   hit that is not an actor collider (a wall, a door frame, the ground) ends the sweep, so an NPC beyond a
	   corner is never asked from a distance. */
	const FVector CapsuleCentre = Capsule->GetComponentLocation();
	const float YieldSweepRadius = Capsule->GetScaledCapsuleRadius();
	const FCollisionShape SweepShape = FCollisionShape::MakeCapsule(YieldSweepRadius,
		FMath::Max(YieldSweepRadius, Capsule->GetScaledCapsuleHalfHeight() - 5.0f));
	const FVector From(CapsuleCentre.X, CapsuleCentre.Y, CapsuleCentre.Z + 3.0f);
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(MwYieldToPlayer), false);
	Params.AddIgnoredActor(Pawn);
	if (!GetWorld()->SweepSingleByChannel(Hit, From, From + Direction * YieldSweepReachCm,
		Capsule->GetComponentQuat(), ECC_Visibility, SweepShape, Params))
	{
		return;
	}
	UMwActorColliderComponent* Actor = Cast<UMwActorColliderComponent>(Hit.GetComponent());
	if (Actor == nullptr || Actor->bCreature || !Actor->IsQueryCollisionEnabled())
	{
		return;
	}
	// Stationary only: a body that already moves horizontally is not the one to ask.
	if (Actor->GetComponentVelocity().Size2D() > YieldStationarySpeedCm)
	{
		return;
	}
	// The content record: only an NPC_ reference is asked; the Fight of the record is the natural hostility.
	const FMwEsmNpc* NpcRecord = Content->Npcs.Find(Actor->BaseId);
	if (NpcRecord == nullptr)
	{
		return;
	}
	// Alive: the per-ref combat stats of the state of the world.
	FMwActorStats TargetStats;
	if (!State->ActorCombatStats(*Content, Actor->CellKey, Actor->RefNum, Actor->BaseId, TargetStats)
		|| TargetStats.Health.Current <= 0.f)
	{
		return;
	}
	/* The same hostility reading as the combat pursuit: ScriptCombat -1 stops a pursuit and 1 forces one;
	   ScriptFight replaces the content Fight. Any combat override and any effective Fight >= 90 (the pursuit's
	   own threshold) leaves the NPC alone - a yield is never asked of a hostile or a fighter. */
	const int32 EffectiveFight = TargetStats.ScriptFight >= 0
		? static_cast<int32>(TargetStats.ScriptFight) : static_cast<int32>(NpcRecord->Fight);
	if (TargetStats.ScriptCombat != 0 || EffectiveFight >= static_cast<int32>(PursuitMinFight))
	{
		return;
	}
	// An active follower walks with the player: never asked to yield.
	for (const FMwActorFollow& Follow : State->ActorFollowRecords())
	{
		if (Follow.bFollowing && Follow.RefNum == Actor->RefNum
			&& Follow.CurrentCell.Equals(Actor->CellKey, ESearchCase::IgnoreCase))
		{
			return;
		}
	}

	/* The yield itself: a short perpendicular step on each side first, then a short step along the player's
	   input direction - the NPC backs up the narrow hall until space opens. At most one 20 cm step lands per
	   10 Hz sweep, so the NPC drifts aside at most 200 cm/s, never jumps. Every step is the existing swept
	   TryStepOnGround, which refuses a blocked corridor, moves only this NPC's box and its visual, and
	   changes nothing else: no collision is disabled and no position or health is written directly. Only an
	   accepted step is logged (the NPC id and the step it took). */
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Direction).GetSafeNormal();
	const TArray<FVector> Steps = {
		Right * YieldScanStepCm,
		-Right * YieldScanStepCm,
		Direction * YieldScanStepCm
	};
	for (const FVector& Step : Steps)
	{
		if (Actor->TryStepOnGround(Step))
		{
			UE_LOG(LogMw, Display, TEXT("yield: %s steps %s to let the stuck player past"),
				*Actor->Describe(), *Step.ToCompactString());
			return;
		}
	}
}

/* The defeat modal of the melee retaliation: "Load last save" when the most recent slot of the folder checks Ok
   against this game's content, always "Quit". The callback holds a weak world and the slot name only - no actor
   pointer - and a failed load is shown on the HUD: the health stays at zero and the next tick opens the box
   again, so the player can try again or quit. */
void UMwWorldSubsystem::ShowDefeatModal()
{
	bDefeatModalOpen = true;
	UE_LOG(LogMw, Display, TEXT("combat pursuit: the player is down"));
	UMwUiSubsystem* Ui = UMwUiSubsystem::Get(GetWorld());
	if (Ui == nullptr)
	{
		bDefeatModalOpen = false;
		return;
	}
	// The most recent slot whose check is Ok (ListSlots is newest first); none means "Quit" only.
	FString LastSave;
	for (const MwSaveGame::FSlotInfo& Info : MwSaveGame::ListSlots())
	{
		const MwSaveGame::FSlotCheck Check = MwSaveGame::CheckSlot(GetWorld(), Info.Slot);
		if (Check.Result == MwSaveGame::ESlotCheck::Ok)
		{
			LastSave = Info.Slot;
			break;
		}
	}
	const TArray<FString> Buttons = LastSave.IsEmpty()
		? TArray<FString>{ TEXT("Quit") }
		: TArray<FString>{ TEXT("Load last save"), TEXT("Quit") };
	TWeakObjectPtr<UWorld> WeakWorld(GetWorld());
	TWeakObjectPtr<UMwWorldSubsystem> WeakSelf(this);
	const TSharedPtr<SMwWindow> Box = Ui->ShowMessageBox(
		FText::FromString(TEXT("You have fallen in combat. Load your last save, or quit?")), Buttons,
		[WeakWorld, WeakSelf, LastSave](int32 Answer)
		{
			// The box is closed by the time the answer runs: the flag goes back to false, so a failed load
			// (health still zero) opens it again on the next tick.
			if (UMwWorldSubsystem* Self = WeakSelf.Get())
			{
				Self->bDefeatModalOpen = false;
			}
			UWorld* World = WeakWorld.Get();
			if (World == nullptr)
			{
				return;
			}
			if (Answer == 0 && !LastSave.IsEmpty())
			{
				FString Message;
				if (MwSaveGame::LoadSlot(World, LastSave, Message))
				{
					UE_LOG(LogMw, Display, TEXT("combat pursuit: loaded %s after the defeat"), *LastSave);
				}
				else
				{
					// Visible failure: the health stays at zero and the next tick opens the box again.
					UE_LOG(LogMw, Warning, TEXT("combat pursuit: load %s failed: %s"), *LastSave, *Message);
					if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World))
					{
						Ui->ShowMessage(Message);
					}
				}
				return;
			}
			UE_LOG(LogMw, Display, TEXT("combat pursuit: quit asked, the game closes"));
			FPlatformMisc::RequestExit(false, TEXT("mw.combat defeat quit"));
		});
	if (!Box.IsValid())
	{
		bDefeatModalOpen = false;
	}
}

void UMwWorldSubsystem::CountCellDestroyed(double Ms)
{
	if (UnloadFrame != GFrameCounter)
	{
		UnloadFrame = GFrameCounter;
		UnloadCellsThisFrame = 0;
		UnloadMsThisFrame = 0.0;
	}
	++UnloadCellsThisFrame;
	UnloadMsThisFrame += Ms;
}

void UMwWorldSubsystem::FrameUnloadStats(int32& OutCells, double& OutMs) const
{
	if (UnloadFrame != GFrameCounter)
	{
		OutCells = 0;
		OutMs = 0.0;
		return;
	}
	OutCells = UnloadCellsThisFrame;
	OutMs = UnloadMsThisFrame;
}

FIntPoint UMwWorldSubsystem::ShadowCenter() const
{
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	return Pawn ? MwCoords::GridOf(MwCoords::ToMwPosition(Pawn->GetActorLocation())) : FIntPoint::ZeroValue;
}

bool UMwWorldSubsystem::InsideShadowRing(FIntPoint Grid, FIntPoint From) const
{
	const int32 Radius = CVarShadowCells.GetValueOnGameThread();
	// The same square ring mw.Ring uses.
	return Radius < 0 || (FMath::Abs(Grid.X - From.X) <= Radius && FMath::Abs(Grid.Y - From.Y) <= Radius);
}

void UMwWorldSubsystem::ApplyShadowDistance(FIntPoint From)
{
	for (const TPair<FIntPoint, TObjectPtr<AMwCell>>& Pair : Cells)
	{
		if (!Pair.Value)
		{
			continue;
		}
		// An interior is one cell and is not in Cells: it always shadows.
		Pair.Value->SetShadowsEnabled(InsideShadowRing(Pair.Key, From));
	}
}

void UMwWorldSubsystem::UnloadCell(FIntPoint Grid)
{
	for (int32 Index = 0; Index < CellJobs.Num(); ++Index)
	{
		FCellJob& Job = *CellJobs[Index];
		if (Job.Grid != Grid || !Job.Interior.IsEmpty())
		{
			continue;
		}
		if (Job.Plan.IsValid())
		{
			// The plan's refs were counted as placed when it arrived.
			Stats.Placed -= Job.Plan->Placed - Job.Dropped;
		}
		AMwCell* Cell = Job.Cell.Get();
		CellJobs.RemoveAt(Index);
		ForgetNpcs(Job.Key());
		if (Cell)
		{
			const double T0 = FPlatformTime::Seconds();
			Cell->Destroy();
			CountCellDestroyed(FPlatformTime::ToMilliseconds(FPlatformTime::Seconds() - T0));
		}
		bShadowsDirty = true;
		++Stats.CellsCancelled;
		bSweepPending = true;
		return;
	}
	TObjectPtr<AMwCell> Cell;
	if (Cells.RemoveAndCopyValue(Grid, Cell))
	{
		CellMeshKeys.Remove(GridKey(Grid));
		ForgetNpcs(GridKey(Grid));
		if (Cell)
		{
			const double T0 = FPlatformTime::Seconds();
			Cell->Destroy();
			CountCellDestroyed(FPlatformTime::ToMilliseconds(FPlatformTime::Seconds() - T0));
		}
		bShadowsDirty = true;
		++Stats.CellsUnloaded;
		bSweepPending = true;
	}
}

void UMwWorldSubsystem::ForgetCell(const AMwCell* Cell)
{
	SuspendedCells.Remove(Cell);
	for (auto It = Cells.CreateIterator(); It; ++It)
	{
		if (It.Value() == Cell)
		{
			CellMeshKeys.Remove(GridKey(It.Key()));
			ForgetNpcs(GridKey(It.Key()));
			ScriptRefs.Remove(MwLeveled::CellKey(It.Key()));
			It.RemoveCurrent();
			bShadowsDirty = true;
			++Stats.CellsUnloaded;
			bSweepPending = true;
			return;
		}
	}
	for (auto It = Interiors.CreateIterator(); It; ++It)
	{
		if (It.Value() == Cell)
		{
			CellMeshKeys.Remove(It.Key());
			ForgetNpcs(It.Key());
			ScriptRefs.Remove(MwScriptCellKey(Cell));
			It.RemoveCurrent();
			bShadowsDirty = true;
			++Stats.CellsUnloaded;
			bSweepPending = true;
			return;
		}
	}
}

TArray<FIntPoint> UMwWorldSubsystem::LoadedOrPending() const
{
	TArray<FIntPoint> Out;
	Cells.GetKeys(Out);
	for (const TUniquePtr<FCellJob>& Job : CellJobs)
	{
		if (Job->Interior.IsEmpty())
		{
			Out.Add(Job->Grid);
		}
	}
	return Out;
}

void UMwWorldSubsystem::Prioritize(FIntPoint Center)
{
	CellJobs.StableSort([Center](const TUniquePtr<FCellJob>& A, const TUniquePtr<FCellJob>& B)
	{
		const bool bAInterior = !A->Interior.IsEmpty();
		const bool bBInterior = !B->Interior.IsEmpty();
		if (bAInterior != bBInterior)
		{
			return bAInterior;
		}
		if (!bAInterior)
		{
			return (A->Grid - Center).SizeSquared() < (B->Grid - Center).SizeSquared();
		}
		return false;
	});
}

void UMwWorldSubsystem::SweepIfIdle()
{
	if (!bSweepPending || !IsIdle())
	{
		return;
	}
	bSweepPending = false;
	// Idle: no job, no task, nothing waiting. Live is what the loaded cells use.
	TSet<FString> LiveMeshes;
	for (const TPair<FString, TArray<FString>>& Pair : CellMeshKeys)
	{
		LiveMeshes.Append(Pair.Value);
	}
	for (auto It = Meshes.CreateIterator(); It; ++It)
	{
		if (!LiveMeshes.Contains(It.Key()))
		{
			// The collision body goes with its mesh.
			Bodies.Remove(It.Value().Mesh.Get());
			MeshObjects.Remove(It.Value().Mesh);
			It.RemoveCurrent();
		}
	}
	TSet<FString> LiveTextures, LiveInstances;
	for (const TPair<FString, FBuiltMesh>& Pair : Meshes)
	{
		LiveTextures.Append(Pair.Value.TextureKeys);
		LiveInstances.Append(Pair.Value.InstanceKeys);
	}
	// The models of the people are released as their cells go (ForgetNpcs); this is the net for what is left.
	TSet<FString> LiveNpcModels;
	for (const TPair<FString, TArray<FString>>& Pair : CellNpcKeys)
	{
		LiveNpcModels.Append(Pair.Value);
	}
	if (NpcBuilder)
	{
		NpcBuilder->Sweep(LiveNpcModels);
		// A person whose cell is gone has no build waiting for it: the queue of the builder drops it.
		TSet<FString> Wanted = LiveNpcModels;
		for (const FNpcJob& Job : NpcJobs)
		{
			Wanted.Add(Job.ModelKey);
		}
		NpcBuilder->SweepBuilds(Wanted);
	}
	for (auto It = Textures.CreateIterator(); It; ++It)
	{
		if (!LiveTextures.Contains(It.Key()))
		{
			TextureInfos.Remove(It.Key());
			NormalTextures.Remove(It.Key());
			HeightTextures.Remove(It.Key());
			It.RemoveCurrent();
		}
	}
	Library.Retain(LiveInstances);
	Stats.Instances = Library.NumInstances();
}

int32 UMwWorldSubsystem::NumLiveMeshes() const { return Meshes.Num(); }
int32 UMwWorldSubsystem::NumLiveTextures() const { return Textures.Num(); }
int32 UMwWorldSubsystem::NumLiveInstances() const { return Library.NumInstances(); }
int32 UMwWorldSubsystem::NpcModelCount() const { return NpcBuilder ? NpcBuilder->NumModels() : 0; }
int32 UMwWorldSubsystem::NpcNifCount() const { return NpcBuilder ? NpcBuilder->NumNifs() : 0; }

FString UMwWorldSubsystem::NpcFrameString() const
{
	return FString::Printf(TEXT("npc_meshes=%d npc_textures=%d npc_materials=%d npc_shown=%d npc_gt_ms=%.1f"),
		NpcFrame.Meshes, NpcFrame.Textures, NpcFrame.Materials, NpcFrame.Shown, NpcFrame.GtMs);
}

FString UMwWorldSubsystem::LiveString() const
{
	// What the two texture caches and the material library hold, and what the RHI says about all textures: the
	// memory line of mw.fly and mw.stats (runtime step 19, portion 5).
	int64 TexBytes = 0;
	for (const TPair<FString, TObjectPtr<UTexture2D>>& Pair : Textures)
	{
		TexBytes += FMwTextureBuilder::PlatformBytes(Pair.Value);
	}
	// The normal maps of runtime step 33 go at the end, so the readers of the fields before them are not moved.
	int64 NormalBytes = 0;
	for (const TPair<FString, TObjectPtr<UTexture2D>>& Pair : NormalTextures)
	{
		NormalBytes += FMwTextureBuilder::PlatformBytes(Pair.Value);
	}
	// The height maps of the parallax of runtime step 34 come last, like the normal maps above.
	int64 HeightBytes = 0;
	for (const TPair<FString, TObjectPtr<UTexture2D>>& Pair : HeightTextures)
	{
		HeightBytes += FMwTextureBuilder::PlatformBytes(Pair.Value);
	}
	return FString::Printf(TEXT("cells=%d meshes=%d textures=%d tex_mb=%.0f instances=%d %s loaded=%d unloaded=%d cancelled=%d normals=%d normal_mb=%.0f pbr=%d normals_cached=%d normals_built=%d heights=%d height_mb=%.0f pom=%d heights_cached=%d heights_built=%d"),
		Cells.Num(), Meshes.Num(), Textures.Num(), TexBytes / (1024.0 * 1024.0), Library.NumInstances(),
		NpcBuilder ? *NpcBuilder->LiveString() : TEXT("npc_models=0"),
		Stats.CellsReady, Stats.CellsUnloaded, Stats.CellsCancelled, NormalTextures.Num(), NormalBytes / (1024.0 * 1024.0),
		Library.NumPbr(), Stats.NormalsCached, Stats.NormalsBuilt,
		HeightTextures.Num(), HeightBytes / (1024.0 * 1024.0), Library.NumPom(), Stats.HeightsCached, Stats.HeightsBuilt);
}

namespace
{
	// How many objects of a class the process holds (runtime step 19, portion 6: the memory of the dressed people).
	// The object hash is the only place that knows them: the meshes, instances and components of the people are built
	// in the game and belong to no asset. "Kept" are the objects the collector has not marked: what is really alive;
	// "garbage" are the ones it has marked and not freed yet.
	template <typename T>
	void CountObjects(int32& OutKept, int32& OutGarbage)
	{
		int32 All = 0, Alive = 0;
		for (TObjectIterator<T> It(RF_ClassDefaultObject, true, EInternalObjectFlags::None); It; ++It)
		{
			++All;
		}
		for (TObjectIterator<T> It(RF_ClassDefaultObject, true, EInternalObjectFlags::Garbage); It; ++It)
		{
			++Alive;
		}
		OutKept = Alive;
		OutGarbage = All - Alive;
	}
	// What the GPU holds (runtime step 19, portion 7): the video memory of the adapter the RHI draws with. The two
	// numbers are DXGI IDXGIAdapter3::QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL) - CurrentUsage and
	// Budget - of that adapter: the D3D12 RHI asks for them once per frame for its own texture budget (the game
	// module cannot ask itself, because D3D12RHI is a dynamically loaded module and its device accessor is not
	// linkable from a game module), and RHIGetMemoryStats gives what it got. -1 when there is nothing to ask: no
	// RHI, a null RHI (-nullrhi), or a backend that reports no video memory.
	void MwVideoMemoryStats(double& OutUsedMb, double& OutBudgetMb, double& OutRhiTexMb)
	{
		OutUsedMb = OutBudgetMb = OutRhiTexMb = -1.0;
		if (!GDynamicRHI)
		{
			return;
		}
		// The texture stats are what refreshes the video memory info of the adapter (the RHI collects it for its own
		// pool size); asking again in the same frame is cheap, the RHI keeps the answer of the frame.
		FTextureMemoryStats Tex;
		RHIGetTextureMemoryStats(Tex);
		OutRhiTexMb = (double)(Tex.StreamingMemorySize + Tex.NonStreamingMemorySize) / (1024.0 * 1024.0);
		FRHIMemoryStats Mem;
		RHIGetMemoryStats(Mem);
		if (Mem.IsValid())
		{
			OutUsedMb = (double)Mem.UsedLocal / (1024.0 * 1024.0);
			OutBudgetMb = (double)Mem.BudgetLocal / (1024.0 * 1024.0);
		}
	}
}

bool UMwWorldSubsystem::IsInteriorCacheNearVramBudget() const
{
	double VramUsedMb = -1.0, VramBudgetMb = -1.0, RhiTexMb = -1.0;
	MwVideoMemoryStats(VramUsedMb, VramBudgetMb, RhiTexMb);
	float LaunchLimitMb = 0.0f;
	FParse::Value(FCommandLine::Get(), TEXT("MWVramLimitMb="), LaunchLimitMb);
	double CapMb = -1.0;
	if (VramBudgetMb > 0.0 && LaunchLimitMb > 0.0f)
	{
		CapMb = FMath::Min(VramBudgetMb, (double)LaunchLimitMb);
	}
	else if (VramBudgetMb > 0.0)
	{
		CapMb = VramBudgetMb;
	}
	else if (LaunchLimitMb > 0.0f)
	{
		CapMb = (double)LaunchLimitMb;
	}
	return VramUsedMb > 0.0 && CapMb > 0.0 && VramUsedMb >= 0.9 * CapMb;
}

FString UMwWorldSubsystem::MemLineString() const
{
	int32 SkelKept = 0, SkelGarbage = 0, SkeletonKept = 0, SkeletonGarbage = 0;
	int32 MatKept = 0, MatGarbage = 0, CompKept = 0, CompGarbage = 0;
	int32 StaticKept = 0, StaticGarbage = 0, TexKept = 0, TexGarbage = 0;
	CountObjects<USkeletalMesh>(SkelKept, SkelGarbage);
	CountObjects<USkeleton>(SkeletonKept, SkeletonGarbage);
	CountObjects<UMaterialInstance>(MatKept, MatGarbage);
	CountObjects<USkinnedMeshComponent>(CompKept, CompGarbage);
	CountObjects<UStaticMesh>(StaticKept, StaticGarbage);
	CountObjects<UTexture2D>(TexKept, TexGarbage);
	// Runtime step 39 S4b: the same line split by class, to see which objects of a map survive the travel.
	int32 DynKept = 0, DynGarbage = 0, WorldKept = 0, WorldGarbage = 0, LoaderKept = 0, LoaderGarbage = 0;
	int32 CellKept = 0, CellGarbage = 0, PrimKept = 0, PrimGarbage = 0;
	CountObjects<UMaterialInstanceDynamic>(DynKept, DynGarbage);
	CountObjects<UWorld>(WorldKept, WorldGarbage);
	CountObjects<UMwWorldSubsystem>(LoaderKept, LoaderGarbage);
	CountObjects<AMwCell>(CellKept, CellGarbage);
	CountObjects<UPrimitiveComponent>(PrimKept, PrimGarbage);
	// Runtime step 39 S4b: the dynamic materials the collector keeps that neither this world's library nor its npc
	// builder names - the ones a travel leaves behind. Their names and outers say who holds them.
	TSet<UObject*> Held;
	Library.CollectHeld(Held);
	if (NpcBuilder)
	{
		NpcBuilder->CollectHeld(Held);
	}
	int32 Orphans = 0;
	FString OrphanNames;
	for (TObjectIterator<UMaterialInstanceDynamic> It(RF_ClassDefaultObject, true, EInternalObjectFlags::Garbage); It; ++It)
	{
		UMaterialInstanceDynamic* Mid = *It;
		if (Mid == nullptr || Held.Contains(Mid))
		{
			continue;
		}
		++Orphans;
		if (OrphanNames.Len() < 200)
		{
			OrphanNames += FString::Printf(TEXT("%s<%s> "), *Mid->GetName(), Mid->GetOuter() ? *Mid->GetOuter()->GetName() : TEXT("null"));
		}
	}
	// The people of the loaded cells and the models their components stand on.
	int32 NpcKeys = 0;
	for (const TPair<FString, TArray<FString>>& Pair : CellNpcKeys)
	{
		NpcKeys += Pair.Value.Num();
	}
	const FPlatformMemoryStats Memory = FPlatformMemory::GetStats();
	double VramUsedMb = -1.0, VramBudgetMb = -1.0, RhiTexMb = -1.0;
	MwVideoMemoryStats(VramUsedMb, VramBudgetMb, RhiTexMb);
	if (VramUsedMb > VramPeakMb)
	{
		VramPeakMb = VramUsedMb;
	}
	// kept+garbage: the objects the collector has not marked, and the ones it has marked and not freed yet.
	// mem_used_mb is the working set of the process, mem_commit_mb what it has reserved for itself (page file): a
	// working set much above the commit is file cache, not the game holding memory. vram_used_mb and vram_budget_mb
	// are the local video memory the driver lets this process use (16 GB card, so the tight one), rhi_tex_mb what
	// the RHI counts for its textures.
	return FString::Printf(TEXT("mem_used_mb=%.0f mem_peak_mb=%.0f mem_commit_mb=%.0f vram_used_mb=%.0f vram_peak_mb=%.0f "
		"vram_budget_mb=%.0f rhi_tex_mb=%.0f cells=%d interiors=%d npc_keys=%d npc_model_keys=%d npc_jobs=%d "
		"skel_meshes=%d+%d skeletons=%d+%d skinned_comps=%d+%d mat_instances=%d+%d static_meshes=%d+%d tex2d=%d+%d "
		"mat_dyn=%d+%d worlds=%d+%d loaders=%d+%d cells=%d+%d prim_comps=%d+%d orphan_mats=%d %s"),
		Memory.UsedPhysical / (1024.0 * 1024.0), Memory.PeakUsedPhysical / (1024.0 * 1024.0),
		Memory.UsedVirtual / (1024.0 * 1024.0),
		VramUsedMb, VramPeakMb, VramBudgetMb, RhiTexMb,
		Cells.Num(), Interiors.Num(), NpcKeys, NpcModelCells.Num(), NpcJobs.Num(),
		SkelKept, SkelGarbage, SkeletonKept, SkeletonGarbage, CompKept, CompGarbage,
		MatKept, MatGarbage, StaticKept, StaticGarbage, TexKept, TexGarbage,
		DynKept, DynGarbage, WorldKept, WorldGarbage, LoaderKept, LoaderGarbage,
		CellKept, CellGarbage, PrimKept, PrimGarbage, Orphans, *OrphanNames);
}
