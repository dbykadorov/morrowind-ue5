#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "Data/MwRainSim.h"
#include "MwRain.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UTexture2D;

// One raindrop as an instance of the rain mesh (OpenMW 0.48 sky.cpp createRain / updateRain). Pure: the tests of
// portion 2b call it without a world.
struct FMwRainInstance
{
	FTransform Transform;
	float CustomData[4] = {1.f, 1.f, 1.f, 1.f}; // colour r, g, b and alpha
};

// The instances of the drops for this frame, in world space: the quad of a drop is the unit square scaled to the
// two half sides of the drop, turned by those axes, placed at the camera plus the camera relative position of the
// drop. No camera is needed, so the tests can call it.
void MwBuildRainInstances(TConstArrayView<FMwRainDrop> Drops, const FVector& CameraUe, float Alpha,
	const FLinearColor& Tint, TArray<FMwRainInstance>& Out);

// The rain of a weather around the camera (runtime step 31 portion 2b): Data/MwRainSim drawn as instances of a unit
// quad. The actor of the weather effects drives it every frame; the component has no tick of its own.
UCLASS()
class UMwRainComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UMwRainComponent();

	// The mesh and the material of the drops, built the way UMwParticleComponent::BuildFromNif builds its quads.
	bool Build(FString& OutError);

	// sky.cpp createRain: drops born per second, the box they fall in, their velocity and its tilt.
	void SetParams(float Rate, const FVector3f& Range, const FVector3f& Velocity, float Angle);

	// One frame: the simulation steps with the motion of the camera, the instances are rebuilt.
	void Update(float Dt, const FVector& CameraUe, float Alpha, const FLinearColor& Tint);

	// A weather without a rain effect: the drops are gone and the last camera position is forgotten.
	void Clear();

	// The softness of the remaster (portion 3a): the depth fade of the drops and the mip bias of their texture. The
	// density of the rain comes from the rate the caller sets. Nothing is set when both values are the ones of the
	// last call.
	void SetSoftness(float SoftCm, float MipBias);

	int32 LiveCount() const { return Sim.GetDrops().Num(); }
	// The material of the drops, so that the occlusion of the remaster can set its parameters (portion 3c).
	UMaterialInstanceDynamic* GetMaterial() const { return Material; }
	// The cost of the last 60 frames, in ms per frame.
	float SimMs() const { return SimMsAvg; }
	float DrawMs() const { return DrawMsAvg; }
	float EmittedPerSecond() const { return EmittedPerSecondAvg; }

private:
	FMwRainSim Sim;
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> Mesh;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> Material;
	float LastSoftCm = 0.f;
	float LastMipBias = 0.f;
	FVector LastCameraMw = FVector::ZeroVector;
	bool bCameraSeen = false;

	TArray<float> SimMsWindow;
	TArray<float> DrawMsWindow;
	TArray<float> EmittedWindow;
	TArray<float> FrameWindow;
	float SimMsAvg = 0.f;
	float DrawMsAvg = 0.f;
	float EmittedPerSecondAvg = 0.f;
};
