#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "World/MwWaterLook.h"
#include "MwWeatherEffects.generated.h"

class UMwParticleComponent;
class UMwRainComponent;
class UMwRainOcclusion;
class UPostProcessComponent;
class AMwSky;
class AExponentialHeightFog;

// The precipitation of the island map (runtime step 31 portion 2b): the rain of sky.cpp around the camera and the
// particle effect of a storm or of snow, both faded by the transition of the weather and hidden under water. Only
// the island map has a sky, so only the island map has this actor.
UCLASS()
class AMwWeatherEffects : public AActor
{
	GENERATED_BODY()

public:
	AMwWeatherEffects();

	virtual void Tick(float DeltaSeconds) override;

	// What the report of mw.particles shows.
	UMwRainComponent* GetRain() const { return Rain; }
	// The occlusion component of the remaster, null when the rain has no roof map (portion 3c).
	UMwRainOcclusion* GetOcclusion() const { return Occlusion; }
	const FString& CurrentEffect() const { return EffectName; }
	double LastWind() const { return WindSpeed; }
	double LastAlpha() const { return Alpha; }
	double LastStormFogExtinction() const { return LastStormFog; }

private:
	UPROPERTY()
	TObjectPtr<USceneComponent> Root;
	UPROPERTY()
	TObjectPtr<UMwRainComponent> Rain;
	UPROPERTY()
	TObjectPtr<UMwParticleComponent> Effect;
	UPROPERTY()
	TObjectPtr<UMwRainOcclusion> Occlusion;

	// The effect the actor holds now, and the one whose mesh could not be built: a failed name is not retried every
	// frame.
	FString EffectName;
	bool bWorldFogOn = false; // the volumetric fog of the air is on (runtime step 32)
	FString FailedEffect;
	double EffectBuildMs = 0.0;
	double WindSpeed = 0.0;
	double Alpha = 1.0;

	// The volumetric storm fog of the remaster (portion 3b): the height fog actor of the map is found once and kept
	// while it lives; the fog is turned on only while the storm fog is wanted, so classic never touches it.
	TWeakObjectPtr<AExponentialHeightFog> FogActor;
	bool bFogSearched = false;
	// The sky dome of the map, found once: it is hidden in the depth picture of the rain (portion 3c).
	TWeakObjectPtr<AMwSky> SkyActor;
	bool bSkySearched = false;
	bool bOcclusionOff = false;
	bool bStormFogOn = false;
	float LastStormFog = 0.f;

	// The water look of runtime step 37 W2: the ocean of the island map, its baked values and the last numbers written
	// to it. The actor lives only in the exterior scene, so the look is only ever applied outdoors.
	FMwWaterLook WaterLook;

	// Runtime step 37 W5: the unbound post process component that carries the underwater distortion blendable, and
	// the weight it last got. Created when the material is first wanted, so classic never has it.
	UPROPERTY()
	TObjectPtr<UPostProcessComponent> UnderwaterLook;
	// runtime step 37 W5c: the blendable that sits on that component, kept so switching the water look off can set
	// its weight to 0 without making a new material instance.
	UPROPERTY()
	TObjectPtr<UMaterialInterface> DistortMaterial;
	float LastDistortWeight = -1.f;
};
