#pragma once

#include "CoreMinimal.h"
struct FMwNif;
#include "Components/SceneComponent.h"
#include "Engine/InstancedStaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Data/MwParticleSim.h"
#include "MwParticles.generated.h"

class FMwDataFiles;
class UTexture2D;

// The blend of a particle geometry from the flags of its NiAlphaProperty. OpenMW 0.48 nifloader.cpp:1405
// getBlendMode: 0 is osg::BlendFunc::ONE. The source blend is (flags >> 1) & 0xF and the destination
// (flags >> 5) & 0xF, so a destination of 0 (ONE) is the additive blend.
bool MwParticleBlendIsAdditive(uint16 AlphaFlags);

// A position of the simulation (NIF units, Y up) in Unreal cm: 1 unit = MwCoords::UnitsToCm cm and Y mirrored,
// the same rule as the quad of AMwSky::AddQuad (World/MwSky.cpp). The one place the rule lives.
FVector MwParticlePositionToUe(const FVector3f& Local);

// The transform of the component in the units of the simulation: the inverse of MwParticlePositionToUe.
FTransform MwParticleRootToWorld(const FTransform& UeTransform);

// The side of the quad of a particle in cm: osgParticle::Particle::render draws from -size to +size, so the
// side is twice the size, converted with MwCoords::UnitsToCm.
double MwParticleQuadSide(float Size);

// The rotation of a particle quad (normal +Z) for the camera: the normal looks back at the camera, the quad's X
// along the camera's right.
FQuat MwParticleFacing(const FRotator& Camera);

// One instance of the quad mesh of a system.
struct FMwParticleInstance
{
	FTransform Transform;
	float Side = 1.f; // the side of the quad in cm
	float CustomData[4] = {1.f, 1.f, 1.f, 1.f}; // colour r, g, b and alpha
};

// The texture of a particle or rain mesh, loaded the way AMwSky::Texture does (World/MwSky.cpp). The particle
// systems and the rain of a weather share it (runtime step 31 portion 2b).
UTexture2D* MwLoadParticleTexture(const FMwDataFiles& Files, const FString& Name);

// The instances of one system for this frame, in world space: one per live particle (a local space system goes
// through EmitterToWorld, in Morrowind units, a world space one is already there), the quad scaled to its size and
// turned by Facing (the rotation of the camera, identity when there is no camera). No camera is needed, so the tests
// can call it. AlphaScale and Tint fade and colour the effect of a weather (portion 2b); OffsetUe moves the whole
// system, which is how a sky mode effect hangs under the camera.
void MwBuildParticleInstances(const FMwParticleSim& Sim, const FTransform& EmitterToWorld, const FQuat& Facing,
	TArray<FMwParticleInstance>& Out, float AlphaScale = 1.f, const FLinearColor& Tint = FLinearColor::White,
	const FVector& OffsetUe = FVector::ZeroVector);

// The base material of a particle batch: the library material of the blend, shared by the weather effects and the
// particles of the cells (runtime step 31 portion 4b).
UMaterialInterface* MwParticleMaterialBase(bool bAdditive);

// The texture of a particle batch, kept between the cells that use it. Null when the file does not load.
UTexture2D* MwCachedParticleTexture(const FMwDataFiles& Files, const FString& Name);

// The particle systems of one NIF, drawn as instanced quads (runtime step 31 portion 1b). The simulation is in
// Data/MwParticleSim (OpenMW 0.48 nifloader.cpp / nifosg_particle.cpp); this component only draws it.
UCLASS()
class UMwParticleComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UMwParticleComponent();

	// One FMwParticleSim and one instanced quad mesh per particle system of the NIF (MwFindParticleSystems).
	// The material comes from the NiAlphaProperty of the geometry: additive when the destination blend is ONE.
	// bPlay runs a system without the auto play flag of its node, as sky.cpp does for the effect of a weather.
	bool BuildFromNif(const FString& NifName, bool bPlay, FString& OutError);

	// Portion 2 uses these for the transition of the weather: the emit rate is scaled and the emission stops;
	// the live particles die on their own.
	void SetRateScale(float Scale);
	void SetEmitting(bool bOn);

	// The density of the remaster (portion 3a): the emit rate and the quota of every system are multiplied by it.
	void SetDensity(float Density);
	// The softness of the remaster: the depth fade of the quads and the mip bias of their texture, set on the dynamic
	// material of every system. SoftCm is clamped to 0.01, the material has no hard case: a fade distance of 0 would
	// make the particles invisible. Nothing is set when both values are the ones of the last call.
	void SetSoftness(float SoftCm, float MipBias);

	// The effect of a weather hangs under a sky root that moves with the camera (sky.cpp): its particles are
	// camera relative, so the whole effect translates with the camera. WrapRange is the range of the
	// WrapAroundOperator of the effect; a zero range means no wrap. The tick then runs after the camera update.
	void SetSkyMode(const FVector3f& WrapRange);
	// The attitude of the effect in the axes of Morrowind (the storm direction of weather.cpp).
	void SetAttitude(const FQuat4f& Attitude);
	// The strength of the effect, from the transition of the weather.
	void SetAlphaScale(float Alpha);
	void SetTint(const FLinearColor& Tint);

	int32 SystemCount() const { return Systems.Num(); }
	int32 LiveCount() const;
	int32 Quota() const;
	const FString& GetNifName() const { return NifName_; }
	// The cost of the last 60 frames, in ms per frame.
	float SimMs() const { return SimMsAvg; }
	float DrawMs() const { return DrawMsAvg; }
	float EmittedPerSecond() const { return EmittedPerSecondAvg; }

protected:
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	struct FSystem
	{
		FMwParticleSim Sim;
		UInstancedStaticMeshComponent* Mesh = nullptr;
		UMaterialInstanceDynamic* Material = nullptr;
		int32 Node = -1;
		FTransform NodeToRoot;
			FString TextureName;
		bool bAdditive = false;
	};

	// The last softness SetSoftness applied, so a frame that changes nothing does not touch the materials.
	float LastSoftCm = 0.f;
	float LastMipBias = 0.f;

	bool bSkyMode = false;
	FVector3f WrapRange = FVector3f::ZeroVector;
	FQuat4f Attitude = FQuat4f::Identity;
	float AlphaScale = 1.f;
	FLinearColor Tint = FLinearColor::White;
	FVector LastCameraMw = FVector::ZeroVector;
	bool bCameraSeen = false;

	TArray<FSystem> Systems;
	FString NifName_;
	float RateScale = 1.f;
	bool bEmitting = true;

	TArray<float> SimMsWindow;
	TArray<float> DrawMsWindow;
	TArray<float> EmittedWindow;
	float SimMsAvg = 0.f;
	float DrawMsAvg = 0.f;
	float EmittedPerSecondAvg = 0.f;
};
