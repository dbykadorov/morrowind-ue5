#pragma once

#include "CoreMinimal.h"
#include "Engine/Scene.h"

class UWaterBodyComponent;
class UMaterialInstanceDynamic;
class UGerstnerWaterWaves;
class UGerstnerWaterWaveGeneratorSimple;
class UMaterialInterface;

/* The water look of runtime step 37 W2 (design 2026-11-12, section 5): the ocean body of the island map gets a
   clearer water whose colour deepens with depth (the Absorption and Scattering vectors of its material instance) and
   Gerstner waves whose amplitude follows the wind of the weather. Everything is behind mw.gfx.water, so classic
   keeps the water of step 35 exactly as it is.
   No UObject: the actor of the weather effects owns one FMwWaterLook, so it lives as long as the exterior scene, and
   the ocean body it points at is an actor of that scene - a weak pointer keeps it safe when the map changes.
   Runtime step 37 W5 adds the underwater view behind the same switch: the fog and the tint of the body's own
   underwater post process (the two static functions below), and the distortion material of
   tools/ue/underwater_distort_material.py put as a weighted blendable on an unbound post process component outdoors
   (AMwWeatherEffects) and on the underwater volume of an interior (MwInteriorEnvironment::SetUnderwater). */
class FMwWaterLook
{
public:
	// The amplitude factor of the waves for a wind of 0..1: calm at no wind, storm at a full wind, clamped to 3 so a
	// factor can never blow the wave heights out of the range the water mesh and the collision bounds are built for.
	// A pure function, so a test can check it without a world.
	static float WaveFactor(float Wind01, float Calm, float Storm);

	// Runtime step 37 W5, the underwater view: the fog of the underwater post process of the ocean body. A cvar of
	// -1 leaves the value the map baked; any other number is the fog itself. Pure, so a test can check it.
	static float UnderwaterFog(float CvarValue, float Baked);
	// runtime step 37 W5b: the strength of the distortion material. -1 keeps the value baked in the material.
	// Pure, so a test can check it.
	static float UnderwaterDistortStrength(float CvarValue, float MaterialValue);
	// The same for the colour of the absorption under water: -1 leaves the baked colour, a scale multiplies its rgb.
	static FLinearColor UnderwaterAbsorption(const FLinearColor& Baked, float Scale);

	// Once per frame from the tick of the weather effects of the exterior: find the ocean once, remember the values
	// the map baked into it, and put the look of the preset on it. Does nothing when mw.gfx.water is off, and puts
	// the baked values back once when the switch changes from on to off.
	void Update(UWorld* World, float Wind01);

private:
	// The ocean body of the island map, found once; bSearched says the actor walk was already done, so the tick does
	// not walk the actors of the map every frame.
	TWeakObjectPtr<UWaterBodyComponent> Ocean;
	bool bSearched = false;

	// runtime step 37 W5b: the strength of the distortion material (tools/ue/underwater_distort_material.py bakes
	// 0.003), remembered on the first write so turning mw.gfx.water off gives it back.
	float BakedDistortStrength = 0.f;
	float LastDistortStrength = 0.f;
	bool bDistortStrengthRead = false;
	// runtime step 37 W5b: the shared dynamic instance of the distortion material this run has written on.
	TWeakObjectPtr<UMaterialInstanceDynamic> DistortMid;

	// runtime step 37 W5b: writes the strength of the shared distortion instance when the number moved.
	void ApplyDistortStrength(UMaterialInstanceDynamic* Mid, float CvarValue);

	// The blend radius of the underwater post process of the same body (runtime step 37 W5): the fog and the absorption the map baked
	// into M_UnderWater_PostProcess_Volume, and the blend radius of the body's underwater settings.
	TWeakObjectPtr<UMaterialInstanceDynamic> UnderwaterMid;
	float BakedUnderwaterFog = 0.f;
	FLinearColor BakedUnderwaterAbsorption = FLinearColor::White;
	float LastUnderwaterFog = 0.f;
	FLinearColor LastUnderwaterAbsorption = FLinearColor::White;
	bool bBlendRadiusSet = false;

	// What the map baked into the body, remembered on the first find, so turning the look off gives it back.
	FLinearColor OriginalAbsorption = FLinearColor::White;
	FLinearColor OriginalScattering = FLinearColor::White;
	float OriginalMinAmplitude = 0.f;
	float OriginalMaxAmplitude = 0.f;
	// The generator of the body is the one with MinAmplitude / MaxAmplitude; when it is another class the waves are
	// left alone and only the material is touched.
	TWeakObjectPtr<UGerstnerWaterWaves> Waves;
	TWeakObjectPtr<UGerstnerWaterWaveGeneratorSimple> WaveGenerator;

	// The values last really written: a SetVectorParameterValue or RecomputeWaves is not free, so the tick writes
	// only when a number moved.
	TWeakObjectPtr<UMaterialInstanceDynamic> LastMid;
	FLinearColor LastAbsorption = FLinearColor::White;
	FLinearColor LastScattering = FLinearColor::White;
	float LastWaveFactor = 0.f;
	bool bApplied = false; // the look is on the body now; the restore after turning it off happens once
};

// Runtime step 37 W5: the distortion material of tools/ue/underwater_distort_material.py, loaded once (null when the
// asset is not in the build).
UMaterialInterface* MwUnderwaterDistortMaterial();
// runtime step 37 W5b: the shared dynamic instance of that material, made only when the water look is on, so the
// Strength written by FMwWaterLook::Update reaches the exterior component and the interior volumes alike.
UMaterialInstanceDynamic* MwUnderwaterDistortInstance();
// The weight of the distortion blendable: 1 when the preset has the water look and the camera is under the surface,
// 0 otherwise. Pure, so a test can check it.
float MwDistortWeight(bool bWaterLook, bool bCameraUnderWater);
// Puts the material on the post process settings with this weight, writing only when the weight moved.
void MwSetDistortWeight(FPostProcessSettings& Settings, UMaterialInterface* Material, float Weight);
