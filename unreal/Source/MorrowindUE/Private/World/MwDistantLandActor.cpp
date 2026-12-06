// Copyright (c) Morrowind Contributors. See LICENSE.

#include "World/MwDistantLand.h"

#include "Async/ParallelFor.h"
#include "Build/MwMeshBuilder.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Data/MwCoords.h"
#include "Data/MwDistantLand.h"
#include "Data/MwDistantStatics.h"
#include "Data/MwMaterialDesc.h"
#include "Data/MwRing.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/StaticMesh.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "EngineUtils.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MwLog.h"
#include "ProceduralMeshComponent.h"
#include "UObject/UObjectGlobals.h"
#include "World/MwCellStreamer.h"
#include "World/MwGfx.h"
#include "World/MwWorldSubsystem.h"

namespace
{
	// Every 8th vertex of the 65x65 LAND grid: 9x9 vertices per cell, 8x8 cells per chunk (Data/MwDistantLand.cpp).
	constexpr int32 LandVertexStep = 8;
	constexpr int32 ChunkCells = 8;
	// The material of runtime step 35 P3a, made by tools/ue/distant_land_material.py.
	const TCHAR* DistantLandMaterial = TEXT("/Game/World/Materials/M_MW_DistantLand");
	// The material of the silhouettes of runtime step 35 P3c, made by tools/ue/distant_static_material.py: the same
	// haze as the land, plus the cell of the instance (the per instance custom data 0 and 1) for its ring mask, plus
	// one flat Tint per model.
	const TCHAR* DistantStaticMaterial = TEXT("/Game/World/Materials/M_MW_DistantStatic");
	// The colour of a silhouette whose model has no texture in its material description.
	const FLinearColor DistantStaticDefaultTint(0.35f, 0.33f, 0.3f);

	// Runtime step 35 P3b: the distant land is taken out of the height fog of the ring (the material has "Apply
	// Fogging" off) and makes its own haze. These are the knobs of that haze; the tick puts them on the shared
	// material instance as the parameters HazeEndCm, HazeMax, HazeMin and HazeColor.
	static TAutoConsoleVariable<float> GMwDistantHazeEndCells(TEXT("mw.distant.haze_end_cells"), 30.f,
		TEXT("How many cells beyond the edge of the ring the haze of the distant land takes to reach its highest "
			"opacity: the haze starts at the ring edge and is full at this many cells further out "
			"(runtime step 35 P3b)."));
	static TAutoConsoleVariable<float> GMwDistantHazeMax(TEXT("mw.distant.haze_max"), 0.9f,
		TEXT("The highest opacity of the haze of the distant land (0..1): 1 makes the far island the plain colour of "
			"the fog, less leaves it a little solid so the mountains still read as land (runtime step 35 P3b)."));
	static TAutoConsoleVariable<float> GMwDistantHazeMin(TEXT("mw.distant.haze_min"), 0.6f,
		TEXT("The haze of the distant land at the edge of the ring, where the full terrain is already deep in the fog "
			"(0..1): the haze starts at this opacity and grows from there to mw.distant.haze_max, so the distant land "
			"matches the fog at the ring edge instead of standing out pale in front of it (runtime step 35 P3b3)."));
	static TAutoConsoleVariable<float> GMwDistantHazeGain(TEXT("mw.distant.haze_gain"), 1.f,
		TEXT("The factor on the inscattering colour of the height fog used as the colour of the haze of the distant "
			"land: 1 hazes to exactly the colour of the fog, more makes the haze brighter than the fog "
			"(runtime step 35 P3b)."));
	/* Runtime step 36, 4.2: the distant land comes out darker than the terrain of the ring. Its colour is the mean
	   colour of the land texture, baked into the vertices by Build, and a mean sits below the middle of a picture
	   (the gamma and the dark details of the texture), while the translucent material of the island is lit
	   differently from the opaque terrain. The factor is applied in the material (LandGain), not on the vertices, so
	   changing the cvar needs no rebuild of the mesh.
	   Default 1.25: measured 12.11.2026 straight down over Balmora with the haze off, the ratio distant/near at the
	   ring edge was 0.89 at 1.0, 1.04 at 1.3, 1.17 at 1.6; 1.0 is crossed at about 1.23. */
	static TAutoConsoleVariable<float> GMwDistantLandGain(TEXT("mw.distant.land_gain"), 1.25f,
		TEXT("The factor on the colour of the distant land, to match the full terrain at the ring edge "
			"(runtime step 36)."));
	static TAutoConsoleVariable<float> GMwDistantStaticMinM(TEXT("mw.distant.static_min_m"), 20.f,
		TEXT("The smallest radius in metres of a static drawn beyond the ring of loaded cells as a silhouette in the "
			"haze; read once when the exterior is built (runtime step 35 P3c)."));
	/* Runtime step 36, 4.3: the haze of the silhouettes is the haze of the land times this. The flat tint of a
	   silhouette is already the mean colour of its texture, so at 1.0 a big static hazes away faster than the land it
	   stands on and the mountains of the island disappear behind it; below 1 they read stronger through the fog.
	   Default 0.7: owner choice of 12.11.2026 from the frames 1.0 / 0.7 / 0.5 from the sea. */
	static TAutoConsoleVariable<float> GMwDistantStaticHazeScale(TEXT("mw.distant.static_haze_scale"), 0.7f,
		TEXT("The haze of the distant silhouettes relative to the haze of the distant land: below 1 the big statics "
			"read stronger through the haze (runtime step 36)."));

	// The height fog of the world, whose inscattering colour the haze copies. A weak pointer of the file, not a
	// member: the actor of the exterior scene is the only one, and the pointer is looked up again whenever it is
	// gone (a new scene, a destroyed fog actor), so it can never point at freed memory.
	// The name is its own (not FogActor): this file is now in the unity chunk of Private/World, where the locals
	// of World/MwSky.cpp and World/MwInteriorEnvironment.cpp are also called FogActor, and a file scope name of
	// the chunk would make every one of them "hides global declaration" (runtime step 35 P3c2).
	TWeakObjectPtr<AExponentialHeightFog> HazeFogActor;

	/* The parameters of the haze (runtime step 35 P3c): the ring mask of the cell of the player and the ramp of the
	   haze, all of them taken from FMwDistantHazeState (World/MwDistantLand.h), which the actor keeps. One helper,
	   called with the material of the land and with the material of every group of distant statics, so the
	   silhouettes sit in exactly the same haze as the island under them.
	   Runtime step 36: bStatics tells the two layers apart. The silhouettes get HazeMin and HazeMax multiplied by
	   mw.distant.static_haze_scale (4.3), and the land material alone gets LandGain, the factor on its colour from
	   mw.distant.land_gain (4.2) - the silhouette material has no such parameter.
	   The name is prefixed: this file is in the unity chunk of Private/World, where a bare file scope name could
	   collide with a local of another file of the chunk. */
	void DistantStaticsSetHaze(UMaterialInstanceDynamic* Material, const FMwDistantHazeState& State, bool bStatics)
	{
		if (!Material)
		{
			return;
		}
		// The material masks the cells within RingRadius of the center (tools/ue/distant_land_material.py and
		// tools/ue/distant_static_material.py); CellCm is the cell edge in UE units of Data/MwCoords.h,
		// 8192 * 1.42875 = 11704.32, filled in by the tick so it can never disagree with the asset.
		Material->SetVectorParameterValue(TEXT("CenterCell"),
			FLinearColor(float(State.CenterCell.X), float(State.CenterCell.Y), 0.f, 0.f));
		Material->SetScalarParameterValue(TEXT("RingRadius"), State.RingRadius);
		Material->SetScalarParameterValue(TEXT("CellCm"), State.CellCm);
		// The haze the island makes for itself. It starts where the full terrain stops, at the edge of the ring of
		// loaded cells, and is full at mw.distant.haze_end_cells cells beyond that; mw.distant.haze_max caps how
		// opaque it gets, so the distant mountains never become a flat wall of fog colour.
		// Runtime step 35 P3b3: at the ring edge the haze is mw.distant.haze_min, the opacity the fog of the ring
		// already has there, and it only grows after that, so the haze of the distant land joins the fog instead of
		// starting pale.
		Material->SetScalarParameterValue(TEXT("HazeStartCm"), State.HazeStartCm);
		Material->SetScalarParameterValue(TEXT("HazeEndCm"), State.HazeEndCm);
		/* Runtime step 36, 4.3: the two ends of the ramp of a silhouette are the haze of the land times
		   mw.distant.static_haze_scale, clamped to the 0..1 the two cvars of the land are clamped to; the land keeps
		   its own numbers. */
		const float HazeScale = bStatics ? FMath::Max(0.f, State.StaticHazeScale) : 1.f;
		Material->SetScalarParameterValue(TEXT("HazeMax"),
			bStatics ? FMath::Clamp(State.HazeMax * HazeScale, 0.f, 1.f) : State.HazeMax);
		Material->SetScalarParameterValue(TEXT("HazeMin"),
			bStatics ? FMath::Clamp(State.HazeMin * HazeScale, 0.f, 1.f) : State.HazeMin);
		// The colour of the haze is the inscattering colour of the height fog of the world, times
		// mw.distant.haze_gain; the tick reads both and puts the product in the state (MwSky.cpp sets the
		// inscattering of the fog every frame with SetFogInscatteringColor(SkyColor(Result.Fog))).
		Material->SetVectorParameterValue(TEXT("HazeColor"), State.HazeColour);
		/* Runtime step 36, 4.2: the colour of the land is baked in the vertices by Build, so the only place a gain
		   can still be applied is the material. LandGain is a parameter of M_MW_DistantLand and of that material
		   only, so it goes on the land instance and never on a silhouette instance. */
		if (!bStatics)
		{
			Material->SetScalarParameterValue(TEXT("LandGain"), State.LandGain);
		}
	}

	/* True when one of the values of Now differs from the ones of Last: the scalars on any change (they come from
	   cvars and constants, so an exact compare is the right "did it move"), the colour when any channel moves by
	   more than 0.002 - a smaller drift is invisible and would dirty a hundred and nine material instances every
	   frame (runtime step 35 P3c, review of the second half). */
	bool DistantStaticsHazeDiffers(const FMwDistantHazeState& Now, const FMwDistantHazeState& Last)
	{
		if (Now.CenterCell != Last.CenterCell || Now.RingRadius != Last.RingRadius || Now.CellCm != Last.CellCm ||
			Now.HazeStartCm != Last.HazeStartCm || Now.HazeEndCm != Last.HazeEndCm ||
			Now.HazeMax != Last.HazeMax || Now.HazeMin != Last.HazeMin ||
			// Runtime step 36: the two new knobs come from cvars like the rest, so an exact compare is right.
			Now.LandGain != Last.LandGain || Now.StaticHazeScale != Last.StaticHazeScale)
		{
			return true;
		}
		return FMath::Abs(Now.HazeColour.R - Last.HazeColour.R) > 0.002f ||
			FMath::Abs(Now.HazeColour.G - Last.HazeColour.G) > 0.002f ||
			FMath::Abs(Now.HazeColour.B - Last.HazeColour.B) > 0.002f;
	}
}

AMwDistantLand::AMwDistantLand()
{
	// CreateDefaultSubobject, not NewObject: the constructor also runs for the CDO of the class, where the
	// element registry of the engine is not there yet (the cook of the package ensures it).
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	// The vertices of the chunks are world UE units, so the actor stays at the origin of the world.
	// Without these two lines the actor never ticks, and the mw.gfx.distant switch and the ring of the material
	// would never be applied (runtime step 35 P3a, review of the second half).
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
}

AMwDistantLand* AMwDistantLand::Find(UWorld* World)
{
	if (!World)
	{
		return nullptr;
	}
	for (TActorIterator<AMwDistantLand> It(World); It; ++It)
	{
		return *It;
	}
	return nullptr;
}

void AMwDistantLand::Build(const FMwContent& Content)
{
	if (!Chunks.IsEmpty())
	{
		return;
	}
	LandMaterial = UMaterialInstanceDynamic::Create(LoadObject<UMaterialInterface>(nullptr, DistantLandMaterial), this);
	if (!LandMaterial)
	{
		UE_LOG(LogMw, Warning, TEXT("distant land: %s could not be loaded, the island beyond the ring stays invisible"),
			DistantLandMaterial);
	}

	// The mean colour of a land texture is read once per name: the island uses a few hundred of them, and each read
	// decodes a PNG of the texture cache.
	TMap<FString, FLinearColor> MeanColour;
	auto TextureColor = [&](const FString& Name) -> FLinearColor
	{
		if (const FLinearColor* Found = MeanColour.Find(Name))
		{
			return *Found;
		}
		const FLinearColor Value = MwTextureMeanColor(Name);
		MeanColour.Add(Name, Value);
		return Value;
	};

	const double Start = FPlatformTime::Seconds();
	const TArray<FMwDistantChunk> Built = MwBuildDistantLand(Content, LandVertexStep, ChunkCells, TextureColor);
	// ToMilliseconds takes cycles, not seconds: the elapsed seconds are converted by hand.
	const double BuildMs = (FPlatformTime::Seconds() - Start) * 1000.0;

	int32 Vertices = 0;
	for (int32 Index = 0; Index < Built.Num(); ++Index)
	{
		const FMwDistantChunk& Chunk = Built[Index];
		UProceduralMeshComponent* Mesh = NewObject<UProceduralMeshComponent>(this,
			FName(FString::Printf(TEXT("DistantLandChunk%d_%d"), Chunk.FirstCell.X, Chunk.FirstCell.Y)));
		// No UVs and no tangents: the material takes the colour of the vertex and needs no normal map.
		Mesh->CreateMeshSection_LinearColor(0, Chunk.Positions, Chunk.Triangles, Chunk.Normals,
			TArray<FVector2D>(), Chunk.Colors, TArray<FProcMeshTangent>(), false);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetCastShadow(false);
		Mesh->bAffectDistanceFieldLighting = false;
		if (LandMaterial)
		{
			Mesh->SetMaterial(0, LandMaterial);
		}
		Mesh->RegisterComponent();
		Chunks.Add(Mesh);
		Vertices += Chunk.Positions.Num();
	}

	UE_LOG(LogMw, Display, TEXT("distant land chunks=%d vertices=%d build_ms=%.1f"), Chunks.Num(), Vertices, BuildMs);

	// Runtime step 35 P3c, the second step: the big statics the cells beyond the ring would put on the island, drawn
	// as silhouettes in the same haze.
	BuildStatics(Content);
	// The material instances of the land and of the silhouettes were made just now and have never seen the haze: the
	// tick must write it on its first run after a build, whatever the numbers it cached before an earlier build
	// (runtime step 35 P3c, review of the second half).
	bHazeKnown = false;
}

/* Runtime step 35 P3c: the models the full cells would place beyond the ring of loaded cells, as one instanced
   static mesh per model, flat tinted and hazed by M_MW_DistantStatic. The work splits the way the loader splits its
   work: the reads of the thousand models run on workers (UMwWorldSubsystem::LoadMeshForDistant makes no UObject),
   the meshes and the components are made here, on the game thread. */
void AMwDistantLand::BuildStatics(const FMwContent& Content)
{
	// The material first: without it there is nothing to draw the silhouettes with, and reading a thousand models
	// for nothing would cost a second of the start-up.
	UMaterialInterface* BaseMaterial = LoadObject<UMaterialInterface>(nullptr, DistantStaticMaterial);
	if (!BaseMaterial)
	{
		UE_LOG(LogMw, Warning, TEXT("distant statics: %s could not be loaded, nothing beyond the ring is drawn"),
			DistantStaticMaterial);
		return;
	}
	UMwWorldSubsystem* Loader = GetWorld() ? GetWorld()->GetSubsystem<UMwWorldSubsystem>() : nullptr;
	if (!Loader)
	{
		UE_LOG(LogMw, Warning, TEXT("distant statics: the world has no loader, nothing beyond the ring is drawn"));
		return;
	}
	// Read once, when the exterior is built (the help of the cvar says so): the tick never looks at it again, so a
	// run that starts with mw.distant.static_min_m set keeps its number for its whole life.
	StaticMinM = FMath::Max(0.f, GMwDistantStaticMinM.GetValueOnGameThread());
	// The selection and the material work in cm, the units of the transforms and of the model positions.
	const float MinCm = StaticMinM * 100.f;

	// a) every instance the full cells would place, cell by cell (Data/MwDistantStatics.cpp).
	const double PlanStart = FPlatformTime::Seconds();
	const TArray<FMwDistantStaticRef> Refs = MwDistantStaticRefs(Content);
	const double PlanMs = (FPlatformTime::Seconds() - PlanStart) * 1000.0;

	/* b) one read per distinct model, on workers. The keys in the order they were first seen, so the arrays below are
	   indexed the same way every run; the refs come out in cell order, so the order is the order of the island. */
	TArray<FString> Keys;
	TMap<FString, int32> KeyIndex;
	Keys.Reserve(1024);
	KeyIndex.Reserve(1024);
	for (const FMwDistantStaticRef& Ref : Refs)
	{
		if (!KeyIndex.Contains(Ref.GlbKey))
		{
			KeyIndex.Add(Ref.GlbKey, Keys.Num());
			Keys.Add(Ref.GlbKey);
		}
	}
	/* One entry per key: the model, the material slots its description gave it and its radius in cm (-1 when it
	   could not be read). Every mesh is kept while the selection runs - the selection is what knows which of them
	   are big enough - and the ones it drops are emptied straight after step c, so only the drawn models are held. */
	struct FDistantStaticModel
	{
		FMwGlbMesh Mesh;
		TMap<FName, FMwSlotDesc> Slots;
		float RadiusCm = -1.f;
	};
	TArray<FDistantStaticModel> Models;
	Models.SetNum(Keys.Num());
	const double MeshStart = FPlatformTime::Seconds();
	ParallelFor(Keys.Num(), [&](int32 Index)
	{
		FMwGlbMesh Mesh;
		TMap<FName, FMwSlotDesc> Slots;
		if (!Loader->LoadMeshForDistant(Keys[Index], Mesh, Slots))
		{
			return; // RadiusCm stays -1: an unknown model is never drawn (Data/MwDistantStatics.cpp)
		}
		FDistantStaticModel& Entry = Models[Index];
		Entry.RadiusCm = MwGlbRadiusCm(Mesh);
		Entry.Slots = MoveTemp(Slots);
		Entry.Mesh = MoveTemp(Mesh);
	});
	const double MeshesMs = (FPlatformTime::Seconds() - MeshStart) * 1000.0;

	// c) the instances whose model, at its own scale, reaches mw.distant.static_min_m.
	const TArray<FMwDistantStaticGroup> Groups = MwSelectDistantStatics(Refs,
		[&](const FString& Key) -> float
		{
			const int32* Found = KeyIndex.Find(Key);
			return Found != nullptr ? Models[*Found].RadiusCm : -1.f;
		}, MinCm);

	// Free the models the selection dropped: only the groups that survived are drawn, and a thousand small models
	// of triangles held for nothing is a hundred megabytes at the start of the run.
	{
		TArray<bool> Kept;
		Kept.Init(false, Models.Num());
		for (const FMwDistantStaticGroup& Group : Groups)
		{
			const int32* Found = KeyIndex.Find(Group.GlbKey);
			if (Found != nullptr)
			{
				Kept[*Found] = true;
			}
		}
		for (int32 Index = 0; Index < Models.Num(); ++Index)
		{
			if (Kept[Index])
			{
				continue;
			}
			Models[Index].Mesh.Sections.Empty();
			Models[Index].Slots.Empty();
		}
	}

	// d) one instanced static mesh per model, on the game thread (World/MwCell.cpp AddMeshGroup is the pattern).
	const double BuildStart = FPlatformTime::Seconds();
	int32 FailedMeshes = 0;
	int32 KeptRefs = 0;
	int64 Triangles = 0;
	for (const FMwDistantStaticGroup& Selection : Groups)
	{
		const int32* FoundIndex = KeyIndex.Find(Selection.GlbKey);
		if (FoundIndex == nullptr)
		{
			continue;
		}
		const FDistantStaticModel& Model = Models[*FoundIndex];
		FString Error;
		UStaticMesh* Mesh = FMwMeshBuilder::Build(GetWorld(), Model.Mesh, EMwMeshCollision::None, Error);
		if (!Mesh)
		{
			++FailedMeshes;
			UE_LOG(LogMw, Warning, TEXT("distant statics: %s: %s"), *Selection.GlbKey, *Error);
			continue;
		}
		/* The flat colour of the silhouette: the mean colour of the first texture the material description of the
		   model names, read the way the land reads its ground textures (Data/MwDistantLand.cpp, MwTextureMeanColor).
		   A model with no texture in its description keeps the grey of the material default. */
		FLinearColor Tint = DistantStaticDefaultTint;
		for (const FMwGlbSection& Section : Model.Mesh.Sections)
		{
			const FMwSlotDesc* Desc = Model.Slots.Find(Section.Slot);
			if (Desc != nullptr && !Desc->Texture.IsEmpty())
			{
				Tint = MwTextureMeanColor(Desc->Texture);
				break;
			}
		}
		// One material instance per model: the Tint differs from model to model, the haze does not.
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(BaseMaterial, this);
		if (Material != nullptr)
		{
			Material->SetVectorParameterValue(TEXT("Tint"), Tint);
		}
		UInstancedStaticMeshComponent* Component = NewObject<UInstancedStaticMeshComponent>(this,
			FName(FString::Printf(TEXT("DistantStatic_%d_%d"), Statics.Num(), *FoundIndex)));
		// Movable, not Static: the root of this actor is movable (MwGameMode.cpp puts it 200 cm below the ground with
		// SetActorLocation, which a static component cannot do), and the engine refuses to attach a static component to
		// a movable parent ("AttachTo: ... is not static, cannot attach ... Aborting", seen in the first run of this
		// step). The instanced meshes of the cells in World/MwCell.cpp are static because the root of a cell actor is
		// static; the procedural chunks of the land are movable for the same reason as these.
		Component->SetMobility(EComponentMobility::Movable);
		Component->SetupAttachment(Root);
		Component->SetStaticMesh(Mesh);
		// The mesh has one slot per section of the GLB (Build/MwMeshBuilder.cpp); all of them get the same tinted
		// silhouette material, so the model reads as one flat shape in the haze.
		if (Material != nullptr)
		{
			for (int32 Slot = 0; Slot < Mesh->GetStaticMaterials().Num(); ++Slot)
			{
				Component->SetMaterial(Slot, Material);
			}
		}
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetCastShadow(false);
		Component->bAffectDistanceFieldLighting = false;
		Component->bAffectDynamicIndirectLighting = false;
		/* Two floats per instance, the cell of the place it stands in: the material of runtime step 35 P3c hides an
		   silhouette by the cell of the instance, not by the pixel, so a building whose reference stands in a loaded
		   cell is never drawn twice. Set before the instances, so each of them gets its two zeros. */
		Component->SetNumCustomDataFloats(2);
		Component->RegisterComponent();
		/* The whole group in one call: AddInstances(InstanceTransforms, bShouldReturnIndices, bWorldSpace) of
		   Components/InstancedStaticMeshComponent.h line 275 takes every transform of the group at once, instead of
		   a hundred AddInstance calls each of which rebuilds part of the instance buffer. The indices are not asked
		   for: the component is new, so its instances are numbered from zero and the Place'th transform of the group
		   is the First+Place'th instance. UE 5.8 has no NumInstances() any more - the count is
		   GetInstanceCount() of the same header, line 435.
		   World space: the actor sits 200 cm below the ground for the land, and a static must stand exactly where
		   its cell plan put it, not two metres under it. */
		const int32 First = Component->GetInstanceCount();
		Component->AddInstances(Selection.Transforms, /*bShouldReturnIndices*/ false, /*bWorldSpace*/ true);
		for (int32 Place = 0; Place < Selection.Transforms.Num(); ++Place)
		{
			Component->SetCustomDataValue(First + Place, 0, float(Selection.Cells[Place].X));
			Component->SetCustomDataValue(First + Place, 1, float(Selection.Cells[Place].Y));
		}
		Statics.Add(Component);
		StaticMaterials.Add(Material);
		StaticMeshes.Add(Mesh);
		KeptRefs += Selection.Transforms.Num();
		Triangles += int64(Model.Mesh.NumTriangles()) * Selection.Transforms.Num();
	}
	const double BuildMs = (FPlatformTime::Seconds() - BuildStart) * 1000.0;

	UE_LOG(LogMw, Display,
		TEXT("distant statics refs=%d models=%d kept_models=%d kept_refs=%d triangles=%lld failed=%d "
			"plan_ms=%.1f meshes_ms=%.1f build_ms=%.1f"),
		Refs.Num(), Keys.Num(), Groups.Num(), KeptRefs, Triangles, FailedMeshes, PlanMs, MeshesMs, BuildMs);
}

void AMwDistantLand::SetInInterior(bool bIn)
{
	bInInterior = bIn;
	// Hiding at once keeps the island out of the frame even before the next tick.
	if (bIn)
	{
		SetActorHiddenInGame(true);
	}
}

void AMwDistantLand::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	// Inside an interior there is no view of the island, and the player can come back out through a door, so the
	// actor is kept and only hidden while the flag is set.
	if (bInInterior)
	{
		SetActorHiddenInGame(true);
		return;
	}
	// The classic preset and mw.gfx.distant 0 hide the island: a hidden actor is not drawn at all.
	if (!MwGfx::Current().bDistantLand)
	{
		SetActorHiddenInGame(true);
		return;
	}
	// Hiding the actor hides every component under the root, which is what the new instanced static meshes of
	// runtime step 35 P3c are: the mw.gfx.distant switch and the interior flag cover them without a check of their own.
	SetActorHiddenInGame(false);
	const UMwCellStreamer* Streamer = GetWorld()->GetSubsystem<UMwCellStreamer>();
	const FIntPoint Center = Streamer ? Streamer->GetCenter() : FIntPoint::ZeroValue;
	// The cell edge in UE units of Data/MwCoords.h, 8192 * 1.42875 = 11704.32; the material default is the same
	// number, set here so the two can never disagree.
	const float CellCm = float(MwCoords::CellSize * MwCoords::UnitsToCm);
	if (!HazeFogActor.IsValid())
	{
		for (TActorIterator<AExponentialHeightFog> It(GetWorld()); It; ++It)
		{
			HazeFogActor = *It;
			break;
		}
	}
	const UExponentialHeightFogComponent* FogC = HazeFogActor.IsValid() ? HazeFogActor->GetComponent() : nullptr;
	// The default of the material (0.7, 0.75, 0.8) when the world has no height fog to copy.
	FLinearColor HazeColour(0.7f, 0.75f, 0.8f);
	if (FogC)
	{
		HazeColour = FogC->FogInscatteringLuminance;
	}
	// What the haze of this frame would be: the ring of the cell of the player, the ramp read from the cvars of this
	// file, the colour of the fog of the world times mw.distant.haze_gain.
	FMwDistantHazeState Wanted;
	Wanted.CenterCell = Center;
	Wanted.RingRadius = float(MwRing::Radius());
	Wanted.CellCm = CellCm;
	Wanted.HazeStartCm = float(MwRing::Radius()) * CellCm;
	Wanted.HazeEndCm = FMath::Max(0.f, GMwDistantHazeEndCells.GetValueOnGameThread()) * CellCm;
	Wanted.HazeMax = FMath::Clamp(GMwDistantHazeMax.GetValueOnGameThread(), 0.f, 1.f);
	Wanted.HazeMin = FMath::Clamp(GMwDistantHazeMin.GetValueOnGameThread(), 0.f, 1.f);
	Wanted.HazeColour = HazeColour * FMath::Max(0.f, GMwDistantHazeGain.GetValueOnGameThread());
	/* Runtime step 36, 4.2 and 4.3: the gain of the colour of the land and the haze of the silhouettes relative to
	   the haze of the land. A negative cvar is no factor at all, so it is read as 0; both join the remembered state,
	   so the materials are written only when one of the numbers moved. */
	Wanted.LandGain = FMath::Max(0.f, GMwDistantLandGain.GetValueOnGameThread());
	Wanted.StaticHazeScale = FMath::Max(0.f, GMwDistantStaticHazeScale.GetValueOnGameThread());
	/* The ring and the haze, on the material of the land and on the material of every silhouette, so the two layers
	   sit in the same fog and the mask of the cell of the player moves with the player (runtime step 35 P3c).
	   Review of the second half: every set dirties its material instance on the render thread and there are a
	   hundred and nine of them, so they are written only when one of the values really moved; the first tick after a
	   build always writes, because Build clears bHazeKnown. Runtime step 36: the third argument of the helper says
	   which layer a material belongs to, because the silhouettes take the scaled haze and the land its colour gain. */
	if (!bHazeKnown || DistantStaticsHazeDiffers(Wanted, LastHaze))
	{
		LastHaze = Wanted;
		bHazeKnown = true;
		DistantStaticsSetHaze(LandMaterial, LastHaze, false);
		for (UMaterialInstanceDynamic* StaticMaterial : StaticMaterials)
		{
			DistantStaticsSetHaze(StaticMaterial, LastHaze, true);
		}
	}
}
