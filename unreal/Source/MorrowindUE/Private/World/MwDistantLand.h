// Copyright (c) Morrowind Contributors. See LICENSE.

#pragma once

#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "GameFramework/Actor.h"
#include "MwDistantLand.generated.h"

class USceneComponent;
class UProceduralMeshComponent;
class UMaterialInstanceDynamic;
class UInstancedStaticMeshComponent;
class UStaticMesh;

/* Runtime step 35 P3c, review of the second half: the haze parameters the tick puts on the material of the distant
   land and on the material of every silhouette beyond the ring. The actor keeps the last values it really applied in
   one of these, so the tick touches the material instances only when one of the numbers moved: every
   SetScalarParameterValue / SetVectorParameterValue dirties that instance on the render thread, and there are a
   hundred and more of them. The name is prefixed (FMwDistantHazeState): this header is read by the unity chunk of
   Private/World, where a bare file scope name could clash with one of another file.
   Runtime step 36 adds two more numbers to the same state, because they change the same way the haze does - from a
   cvar, once in a while: LandGain, the factor on the colour of the distant land (the land material only), and
   StaticHazeScale, the factor on the haze of the silhouettes relative to the haze of the land. */
struct FMwDistantHazeState
{
	// The cell of the player the ring mask is centered on.
	FIntPoint CenterCell = FIntPoint::ZeroValue;
	// The ring radius in cells and the cell edge in UE units, as the material reads them.
	float RingRadius = 0.f;
	float CellCm = 0.f;
	// The ramp of the haze: it starts at the ring edge, is full at HazeEndCm, between HazeMin and HazeMax.
	float HazeStartCm = 0.f;
	float HazeEndCm = 0.f;
	float HazeMax = 0.f;
	float HazeMin = 0.f;
	// The colour of the haze, after mw.distant.haze_gain, exactly as it is set on the material.
	FLinearColor HazeColour = FLinearColor::White;
	/* Runtime step 36, 4.2: the factor on the vertex colour of the distant land, mw.distant.land_gain. The colour is
	   baked into the vertices by Build, so it can only be corrected in the material; the land material has a LandGain
	   parameter for it and the silhouette material does not, so it is set on the land instance only. */
	float LandGain = 1.f;
	/* Runtime step 36, 4.3: mw.distant.static_haze_scale, the haze of the silhouettes relative to the haze of the
	   land. HazeMin and HazeMax above stay the values of the land; the tick multiplies them by this for the
	   silhouette materials only. */
	float StaticHazeScale = 1.f;
};

/* The distant land of runtime step 35 P3a (second half): the part of the island that lies beyond the ring of cells
   the streamer still builds in full, as one low resolution mesh per chunk of 8x8 cells (Data/MwDistantLand.cpp),
   with no collision, no shadows and no distance field. The material M_MW_DistantLand masks the part of the mesh that
   lies inside the ring of the loaded cells, so the two layers never overlap.
   The actor exists only in the exterior scene; mw.gfx.distant 0 or the classic preset hides it every frame. */
UCLASS()
class AMwDistantLand : public AActor
{
	GENERATED_BODY()

public:
	AMwDistantLand();

	// The mesh of the whole island, one procedural section per chunk, from the LAND records the loader already holds.
	// Called once, after the scene is loaded; does nothing when the content has no land. Its second step is
	// BuildStatics: the big statics of the cells beyond the ring, drawn as silhouettes in the same haze.
	void Build(const FMwContent& Content);

	// The player goes through a door from the exterior into an interior and back: inside, the island is hidden.
	void SetInInterior(bool bIn);

	virtual void Tick(float DeltaSeconds) override;

	// The actor of the exterior scene, if this world has one.
	static AMwDistantLand* Find(UWorld* World);

private:
	/* Runtime step 35 P3c, the second step of Build: the models the cells beyond the ring would place
	   (Data/MwDistantStatics.h), kept only where the model is big enough to read at that distance
	   (mw.distant.static_min_m), as one instanced static mesh per model, drawn in the haze of the distant land with
	   one flat tint each. Runs on the game thread; the meshes are read on workers through
	   UMwWorldSubsystem::LoadMeshForDistant. */
	void BuildStatics(const FMwContent& Content);

	TObjectPtr<USceneComponent> Root;
	// One component per chunk of the island, so the mesh is not one giant section.
	TArray<TObjectPtr<UProceduralMeshComponent>> Chunks;
	// The one dynamic instance of M_MW_DistantLand every chunk shares: the tick moves its ring on it.
	TObjectPtr<UMaterialInstanceDynamic> LandMaterial;
	/* The silhouettes of BuildStatics: one instanced component and one material instance per model, plus the meshes
	   they draw (kept here so the meshes live as long as the components that use them). The tick puts the ring and the
	   haze on every material of StaticMaterials exactly as it puts them on LandMaterial.
	   UPROPERTY on all three, so the garbage collector sees them even when a component is unregistered or a mesh is
	   swapped (runtime step 35 P3c, review of the second half). LandMaterial, Chunks and Root have no UPROPERTY of
	   their own and keep none: the engine keeps registered components and the material overrides of a component as
	   references of its own UPROPERTYs, so those were already visible to the collector; these three arrays are the
	   only places the silhouettes are held by a raw pointer of ours. */
	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Statics;
	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> StaticMaterials;
	UPROPERTY()
	TArray<TObjectPtr<UStaticMesh>> StaticMeshes;
	/* The smallest radius in metres of a static drawn beyond the ring, mw.distant.static_min_m, read once when the
	   exterior is built: the cvar is not re-read every frame, so a run that starts with it set keeps its answer. */
	float StaticMinM = 0.f;
	// Set by SetInInterior: while it is true the actor is hidden, whatever the graphics preset says.
	bool bInInterior = false;
	/* The last haze the tick put on the materials, and whether it has ever put any (FMwDistantHazeState): the tick
	   compares what it would set against these and calls DistantStaticsSetHaze only when one of them changed. Build
	   clears the flag, so the first tick after a build always applies the haze. */
	FMwDistantHazeState LastHaze;
	bool bHazeKnown = false;
};
