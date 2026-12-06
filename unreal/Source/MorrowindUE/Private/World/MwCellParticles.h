#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "Data/MwParticleModel.h"
#include "World/MwParticles.h"
#include "MwCellParticles.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;

// Back to front: the farthest instance first (osgParticle SORT_BACK_TO_FRONT), by the location of the transform.
void MwSortParticlesBackToFront(TArray<FMwParticleInstance>& Instances, const FVector& CameraUe);

// emissive + diffuse * light per channel, clamped to 0..1, alpha 1.
FLinearColor MwWorldParticleTint(const FVector3f& Emissive, const FVector3f& Diffuse, const FLinearColor& Light);

// The particles of the models one cell places: the flame of a candle, the smoke of a chimney, the steam of a
// volcano, the mist of a waterfall (runtime step 31 portion 4b). One component per cell, one instanced mesh per
// (texture, blend) of that cell: an interior of the game holds up to a hundred flames, and one component per
// reference would rebuild a render state for each of them every frame.
UCLASS()
class UMwCellParticles : public USceneComponent
{
	GENERATED_BODY()

public:
	UMwCellParticles();

	// One reference of one model: the place Unreal gives it, the record that placed it and the flag of the world
	// state that may hide it.
	void Add(const TSharedPtr<const FMwParticleModel>& Model, const FTransform& PlaceUe, const FString& BaseId, bool bDisabled);
	// The flag of a record: a disabled reference is not stepped and draws nothing.
	void SetDisabled(const FString& BaseId, bool bDisabled);
	// The light of the cell: the ambient of an interior, the weather of the island.
	void SetInterior(bool bOn, const FLinearColor& Ambient);

	int32 RefCount() const { return Refs.Num(); }
	// References simulated in the last tick.
	int32 ActiveRefs() const { return ActiveRefCount; }
	// Particles drawn in the last tick.
	// What the instanced meshes hold now: mw.particles shows it next to live, the two must be equal.
	int32 DrawnInstances() const;
	int32 LiveCount() const { return LiveParticleCount; }
	// The cost of the last 60 frames, in ms per frame.
	float SimMs() const { return SimMsAvg; }
	float DrawMs() const { return DrawMsAvg; }

protected:
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	struct FRef
	{
		TSharedPtr<const FMwParticleModel> Model;
		TArray<FMwParticleSim> Sims;	// one per system of the model
		FTransform MwRoot;				// the place of the reference in the units of the simulation
		FVector LocationUe = FVector::ZeroVector;
		FString BaseId;
		bool bDisabled = false;
	};

	struct FBatch
	{
		FString Texture;
		bool bAdditive = false;
		UInstancedStaticMeshComponent* Mesh = nullptr;
		UMaterialInstanceDynamic* Material = nullptr;
		TArray<FMwParticleInstance> Instances;
		bool bDrawn = false;	// the batch had instances last frame: clearing them once is enough
	};

	int32 BatchOf(const FString& Texture, bool bAdditive);
	void ClearBatch(FBatch& Batch);

	TArray<FRef> Refs;
	TArray<FBatch> Batches;
	int32 ActiveRefCount = 0;
	int32 LiveParticleCount = 0;
	bool bInterior = false;
	FLinearColor Ambient = FLinearColor::White;
	float LastSoftCm = -1.f;
	float LastMipBias = 0.f;

	TArray<float> SimMsWindow;
	TArray<float> DrawMsWindow;
	float SimMsAvg = 0.f;
	float DrawMsAvg = 0.f;
};
