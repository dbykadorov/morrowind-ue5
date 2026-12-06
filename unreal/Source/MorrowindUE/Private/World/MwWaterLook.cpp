#include "World/MwWaterLook.h"

#include "EngineUtils.h"
#include "GerstnerWaterWaves.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MwLog.h"
#include "WaterBodyComponent.h"
#include "WaterBodyOceanActor.h"
#include "World/MwGfx.h"

// The knobs of the water look (runtime step 37 W2). The scale of absorption is the one that matters for the picture:
// the plugin material of the ocean absorbs light per channel per cm, so a smaller number lets the light reach the
// bottom and the water looks clearer.
static TAutoConsoleVariable<float> GMwWaterAbsorption(TEXT("mw.water.absorption_scale"), 0.5f,
	TEXT("Multiplies the Absorption of the ocean water (1 is the material as baked; below 1 the water is clearer and the bottom shows deeper)."));
static TAutoConsoleVariable<float> GMwWaterScatter(TEXT("mw.water.scatter_scale"), 1.0f,
	TEXT("Multiplies the Scattering of the ocean water (1 is the material as baked)."));
static TAutoConsoleVariable<float> GMwWaterWaveCalm(TEXT("mw.water.wave_calm"), 0.6f,
	TEXT("The wave amplitude factor of a still day (1 is the waves as baked in the map)."));
static TAutoConsoleVariable<float> GMwWaterWaveStorm(TEXT("mw.water.wave_storm"), 1.8f,
	TEXT("The wave amplitude factor when the wind of the weather is at its strongest."));

// Runtime step 37 W5, the underwater view. The ocean body of the map carries its own underwater post process
// (UWaterBodyComponent::GetUnderwaterPostProcessMaterialInstance, the material
// /Water/Materials/PostProcessing/M_UnderWater_PostProcess_Volume). Its scalar "Fog" is the distance fog under
// water and its vector "Absorption" the colour the light loses with depth; both are read back before they are
// touched, so turning mw.gfx.water off gives the map its values again.
// runtime step 37 W5c: 0.0008 is the owner's choice of 15.11 from the frames 0.0002 / 0.0005 / 0.0008 taken after
// the distortion material was fixed (W5c, w5c.jpg); the darkness of the W5 and W5b frames came from that material
// writing black, not from the fog.
static TAutoConsoleVariable<float> GMwWaterUnderFog(TEXT("mw.water.under_fog"), 0.0008f,
	TEXT("The Fog of the underwater post process of the ocean, per cm of depth (the map bakes 0.0002). -1 leaves the "
		"baked value. Larger numbers make the water murkier with distance."));
static TAutoConsoleVariable<float> GMwWaterUnderTint(TEXT("mw.water.under_tint_scale"), 1.0f,
	TEXT("Multiplies the rgb of the Absorption of the underwater post process (1 is the material as baked). -1 leaves "
		"the baked colour."));

// The blend radius of the body's underwater post process settings, in cm, when the water look is on.
static TAutoConsoleVariable<float> GMwWaterUnderBlend(TEXT("mw.water.under_blend"), 50.0f,
	TEXT("BlendRadius of the underwater post process of the ocean body in cm (the engine default is 100). -1 leaves "
		"what the map baked."));

// runtime step 37 W5b: the strength of the underwater distortion in screen UV. The material of
// tools/ue/underwater_distort_material.py bakes 0.003, which moved a still frame by at most 1.4 px (the W5 review
// of w5_surface), so the look raises it by cvar; -1 keeps the value of the material.
static TAutoConsoleVariable<float> GMwWaterUnderDistort(TEXT("mw.water.under_distort"), 0.006f,
	TEXT("Strength of the underwater distortion material in screen UV (the material bakes 0.003). -1 leaves the value "
		"of the material. 0 turns the shimmer off."));

// The distortion material of runtime step 37 W5, made by tools/ue/underwater_distort_material.py.
static const TCHAR* DistortMaterialPath = TEXT("/Game/World/Materials/M_MW_UnderwaterDistort.M_MW_UnderwaterDistort");

UMaterialInterface* MwUnderwaterDistortMaterial()
{
	static UMaterialInterface* Cached = nullptr;
	static bool bSearched = false;
	if (!bSearched)
	{
		bSearched = true;
		Cached = LoadObject<UMaterialInterface>(nullptr, DistortMaterialPath);
		if (Cached)
		{
			// Kept in a static across map loads: rooted, or the GC of a travel frees it and the next map makes its
			// instance from a dangling parent (the crash of a remaster travel, runtime step 39 S4b).
			Cached->AddToRoot();
		}
		else
		{
			UE_LOG(LogMw, Warning, TEXT("water look: the underwater distortion material %s is not there"), DistortMaterialPath);
		}
	}
	return Cached;
}

// runtime step 37 W5b: one dynamic instance of the distortion material, shared by the unbound post process component
// of the weather effects and the volumes of an interior, so the Strength written by FMwWaterLook::Update is the
// number every underwater frame uses. Made only when the water look is on: classic and mw.gfx.water 0 never make it.
UMaterialInstanceDynamic* MwUnderwaterDistortInstance()
{
	static TWeakObjectPtr<UMaterialInstanceDynamic> Mid;
	if (!Mid.IsValid())
	{
		UMaterialInterface* Base = MwUnderwaterDistortMaterial();
		if (!Base)
		{
			return nullptr;
		}
		Mid = UMaterialInstanceDynamic::Create(Base, GetTransientPackage(),
			MakeUniqueObjectName(GetTransientPackage(), UMaterialInstanceDynamic::StaticClass(), FName(TEXT("MI_MW_UnderwaterDistort"))));
		if (!Mid.IsValid())
		{
			UE_LOG(LogMw, Warning, TEXT("water look: the underwater distortion instance could not be made"));
		}
	}
	return Mid.Get();
}

// The weight of the distortion blendable: 1 under the surface of the water, 0 anywhere else. Pure, so a test can
// check it.
float MwDistortWeight(bool bWaterLook, bool bCameraUnderWater)
{
	return (bWaterLook && bCameraUnderWater) ? 1.0f : 0.0f;
}

// Puts the material on the post process settings with this weight. A blendable that is already there is only
// retouched when the number moved, so the tick of every frame costs a compare over a handful of entries.
void MwSetDistortWeight(FPostProcessSettings& Settings, UMaterialInterface* Material, float Weight)
{
	if (!Material)
	{
		return;
	}
	for (FWeightedBlendable& Blendable : Settings.WeightedBlendables.Array)
	{
		if (Blendable.Object == Material)
		{
			if (FMath::Abs(Blendable.Weight - Weight) > 0.001f)
			{
				Blendable.Weight = Weight;
			}
			return;
		}
	}
	Settings.WeightedBlendables.Array.Add(FWeightedBlendable(Weight, Material));
}

float FMwWaterLook::WaveFactor(float Wind01, float Calm, float Storm)
{
	return FMath::Clamp(Calm + Wind01 * (Storm - Calm), 0.f, 3.f);
}

float FMwWaterLook::UnderwaterFog(float CvarValue, float Baked)
{
	return CvarValue < 0.f ? Baked : CvarValue;
}

// runtime step 37 W5b: the strength of the distortion material. -1 keeps the value baked in the material, any other
// number is the shift in screen UV. Pure, so a test can check it.
float FMwWaterLook::UnderwaterDistortStrength(float CvarValue, float MaterialValue)
{
	return CvarValue < 0.f ? MaterialValue : CvarValue;
}

// runtime step 37 W5b: read the strength the material has once, then write the wanted one only when it moved - every
// SetScalarParameterValue marks the instance dirty on the render thread. A cvar of -1 means "the value of the
// material", which is also what the restore after turning mw.gfx.water off asks for.
void FMwWaterLook::ApplyDistortStrength(UMaterialInstanceDynamic* Mid, float CvarValue)
{
	if (!Mid)
	{
		return;
	}
	if (!bDistortStrengthRead)
	{
		Mid->GetScalarParameterValue(TEXT("Strength"), BakedDistortStrength);
		LastDistortStrength = BakedDistortStrength;
		bDistortStrengthRead = true;
	}
	const float Want = UnderwaterDistortStrength(CvarValue, BakedDistortStrength);
	if (FMath::Abs(Want - LastDistortStrength) > 1e-6f)
	{
		Mid->SetScalarParameterValue(TEXT("Strength"), Want);
		LastDistortStrength = Want;
		UE_LOG(LogMw, Display, TEXT("underwater look: distortion strength %.4f (material %.4f)"), Want, BakedDistortStrength);
	}
}

FLinearColor FMwWaterLook::UnderwaterAbsorption(const FLinearColor& Baked, float Scale)
{
	if (Scale < 0.f)
	{
		return Baked;
	}
	return FLinearColor(Baked.R * Scale, Baked.G * Scale, Baked.B * Scale, Baked.A);
}

void FMwWaterLook::Update(UWorld* World, float Wind01)
{
	if (!World)
	{
		return;
	}

	// The ocean body of the island map is looked for once: the actor walk over the map is not cheap, and the body
	// does not move during a run.
	if (!Ocean.IsValid())
	{
		if (bSearched)
		{
			return;
		}
		bSearched = true;
		for (TActorIterator<AWaterBodyOcean> It(World); It; ++It)
		{
			UWaterBodyComponent* Body = It->GetWaterBodyComponent();
			if (!Body)
			{
				continue;
			}
			Ocean = Body;
			UMaterialInstanceDynamic* Mid = Body->GetWaterMaterialInstance();
			if (Mid)
			{
				Mid->GetVectorParameterValue(TEXT("Absorption"), OriginalAbsorption);
				Mid->GetVectorParameterValue(TEXT("Scattering"), OriginalScattering);
			}
			// runtime step 37 W5c: W5 glued this comment to the call; it goes back on its own line, as it was.
			// GetWaterWaves jumps through the UWaterWavesAssetReference of the body to the wave data itself.
			UWaterWavesBase* Base = Body->GetWaterWaves();
			Waves = Cast<UGerstnerWaterWaves>(Base ? Base->GetWaterWaves() : nullptr);
			if (Waves.IsValid())
			{
				WaveGenerator = Cast<UGerstnerWaterWaveGeneratorSimple>(Waves->GerstnerWaveGenerator);
				if (WaveGenerator.IsValid())
				{
					OriginalMinAmplitude = WaveGenerator->MinAmplitude;
					OriginalMaxAmplitude = WaveGenerator->MaxAmplitude;
				}
				else
				{
					// The only generator this project bakes is the simple one; a spectrum generator has no
					// MinAmplitude / MaxAmplitude, so its waves stay as the map has them.
					UE_LOG(LogMw, Warning, TEXT("water look: the ocean waves use %s, not UGerstnerWaterWaveGeneratorSimple: its amplitude is left alone"),
						Waves->GerstnerWaveGenerator ? *Waves->GerstnerWaveGenerator->GetClass()->GetName() : TEXT("no generator"));
				}
			}
			LastAbsorption = OriginalAbsorption;
			LastScattering = OriginalScattering;
			LastWaveFactor = 1.f;
			// The underwater post process of the same body (runtime step 37 W5): what the map baked into it, so the
			// look can be put on it and taken off again.
			UMaterialInstanceDynamic* UnderMid = Body->GetUnderwaterPostProcessMaterialInstance();
			if (UnderMid)
			{
				UnderwaterMid = UnderMid;
				UnderMid->GetScalarParameterValue(TEXT("Fog"), BakedUnderwaterFog);
				UnderMid->GetVectorParameterValue(TEXT("Absorption"), BakedUnderwaterAbsorption);
				LastUnderwaterFog = BakedUnderwaterFog;
				LastUnderwaterAbsorption = BakedUnderwaterAbsorption;
			}
			UE_LOG(LogMw, Display, TEXT("water look: ocean found, absorption=(%.2f, %.2f, %.2f, %.2f) scattering=(%.2f, %.2f, %.2f, %.2f) amplitude=%.2f..%.2f"),
				OriginalAbsorption.R, OriginalAbsorption.G, OriginalAbsorption.B, OriginalAbsorption.A,
				OriginalScattering.R, OriginalScattering.G, OriginalScattering.B, OriginalScattering.A,
				OriginalMinAmplitude, OriginalMaxAmplitude);
			break;
		}
		if (!Ocean.IsValid())
		{
			return;
		}
	}

	const bool bOn = MwGfx::Current().bWater;
	if (!bOn)
	{
		if (bApplied)
		{
			// Once, when the switch changes from on to off: the body gets back what the map baked into it.
			UMaterialInstanceDynamic* Mid = Ocean->GetWaterMaterialInstance();
			if (Mid)
			{
				Mid->SetVectorParameterValue(TEXT("Absorption"), OriginalAbsorption);
				Mid->SetVectorParameterValue(TEXT("Scattering"), OriginalScattering);
				LastAbsorption = OriginalAbsorption;
				LastScattering = OriginalScattering;
			}
			if (WaveGenerator.IsValid() && Waves.IsValid())
			{
				WaveGenerator->MinAmplitude = OriginalMinAmplitude;
				WaveGenerator->MaxAmplitude = OriginalMaxAmplitude;
				Waves->RecomputeWaves(/*bAllowBPScript=*/false);
				LastWaveFactor = 1.f;
			}
			if (UnderwaterMid.IsValid())
			{
				UnderwaterMid->SetScalarParameterValue(TEXT("Fog"), BakedUnderwaterFog);
				UnderwaterMid->SetVectorParameterValue(TEXT("Absorption"), BakedUnderwaterAbsorption);
				LastUnderwaterFog = BakedUnderwaterFog;
				LastUnderwaterAbsorption = BakedUnderwaterAbsorption;
			}
			// runtime step 37 W5b: the distortion material gets back the strength baked in it, but only if this run ever
			// made the instance (classic and mw.gfx.water 0 create nothing).
			if (DistortMid.IsValid())
			{
				ApplyDistortStrength(DistortMid.Get(), -1.f);
			}
			bApplied = false;
		}
		return;
	}

	// The material: only the two vectors of the look are touched, and only when a number really moved, because every
	// SetVectorParameterValue marks the instance dirty on the render thread.
	UMaterialInstanceDynamic* Mid = Ocean->GetWaterMaterialInstance();
	if (Mid)
	{
		if (!bApplied || Mid != LastMid.Get())
		{
			// The engine can rebuild the instance (UpdateMaterialInstances); then the remembered values are stale.
			bApplied = true;
			LastMid = Mid;
			LastAbsorption = OriginalAbsorption;
			LastScattering = OriginalScattering;
		}
		const float AbsorptionScale = GMwWaterAbsorption.GetValueOnGameThread();
		const float ScatterScale = GMwWaterScatter.GetValueOnGameThread();
		FLinearColor Absorption = OriginalAbsorption;
		FLinearColor Scattering = OriginalScattering;
		Absorption.R *= AbsorptionScale;
		Absorption.G *= AbsorptionScale;
		Absorption.B *= AbsorptionScale; // the alpha of Absorption is not a colour, it stays
		Scattering.R *= ScatterScale;
		Scattering.G *= ScatterScale;
		Scattering.B *= ScatterScale;
		if (Absorption != LastAbsorption)
		{
			Mid->SetVectorParameterValue(TEXT("Absorption"), Absorption);
			LastAbsorption = Absorption;
		}
		if (Scattering != LastScattering)
		{
			Mid->SetVectorParameterValue(TEXT("Scattering"), Scattering);
			LastScattering = Scattering;
		}
	}

	// The waves: the amplitude of the generator of the body, scaled by the wind of the weather. RecomputeWaves
	// regenerates the wave list, recomputes MaxWaveHeight and flags the GPU data of the Gerstner subsystem dirty, so
	// the view extension uploads the new waves on the next frame. It does not rebuild the water mesh or the water
	// info texture, and UWaterBodyComponent::RequestGPUWaveDataUpdate, which would do the same for one body, is
	// protected in the engine, so the tick calls it only when the factor moved by more than 0.05.
	if (WaveGenerator.IsValid() && Waves.IsValid())
	{
		const float Factor = WaveFactor(Wind01, GMwWaterWaveCalm.GetValueOnGameThread(), GMwWaterWaveStorm.GetValueOnGameThread());
		if (FMath::Abs(Factor - LastWaveFactor) > 0.05f)
		{
			WaveGenerator->MinAmplitude = OriginalMinAmplitude * Factor;
			WaveGenerator->MaxAmplitude = OriginalMaxAmplitude * Factor;
			Waves->RecomputeWaves(/*bAllowBPScript=*/false);
			LastWaveFactor = Factor;
		}
	}

	// The underwater view of the ocean (runtime step 37 W5): the fog that thickens with depth and the colour the
	// light loses on the way down, both on the body's own underwater post process material. Written only when a
	// number moved, the same way as Absorption above.
	if (UnderwaterMid.IsValid())
	{
		const float WantFog = FMwWaterLook::UnderwaterFog(GMwWaterUnderFog.GetValueOnGameThread(), BakedUnderwaterFog);
		const FLinearColor WantAbsorption = FMwWaterLook::UnderwaterAbsorption(BakedUnderwaterAbsorption,
			GMwWaterUnderTint.GetValueOnGameThread());
		if (FMath::Abs(WantFog - LastUnderwaterFog) > 1e-6f)
		{
			UnderwaterMid->SetScalarParameterValue(TEXT("Fog"), WantFog);
			LastUnderwaterFog = WantFog;
		}
		if (WantAbsorption != LastUnderwaterAbsorption)
		{
			UnderwaterMid->SetVectorParameterValue(TEXT("Absorption"), WantAbsorption);
			LastUnderwaterAbsorption = WantAbsorption;
		}
	}
	// runtime step 37 W5b: the strength of the distortion, on the shared instance of the material, so the unbound
	// component of the weather effects and the volumes of an interior both use it. Written only when the number moved.
	DistortMid = MwUnderwaterDistortInstance();
	ApplyDistortStrength(DistortMid.Get(), GMwWaterUnderDistort.GetValueOnGameThread());

	// The blend radius of the underwater post process of the body: the engine reads it every frame through
	// UWaterBodyComponent::GetPostProcessProperties (WaterBodyComponent.cpp:504), so writing it here is enough.
	const float Blend = GMwWaterUnderBlend.GetValueOnGameThread();
	if (Blend >= 0.f && !bBlendRadiusSet && Ocean.IsValid())
	{
		Ocean->UnderwaterPostProcessSettings.BlendRadius = Blend;
		bBlendRadiusSet = true;
	}
}
