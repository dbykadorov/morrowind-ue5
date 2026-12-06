#include "World/MwWeatherEffects.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/ExponentialHeightFog.h"
#include "EngineUtils.h"
#include "Data/MwCoords.h"
#include "Data/MwPrecipitation.h"
#include "Data/MwSkyLook.h"
#include "Data/MwWeather.h"
#include "Game/MwGameInstance.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "MwLog.h"
#include "World/MwGfx.h"
#include "World/MwParticles.h"
#include "World/MwRain.h"
#include "World/MwRainOcclusion.h"
#include "World/MwWind.h"
#include "World/MwSky.h"
#include "World/MwClouds.h"
#include "World/MwShoreFoam.h"

static TAutoConsoleVariable<int32> GMwGfxRain(TEXT("mw.gfx.rain"), 1,
	TEXT("The rain of a weather (1 is the game; 0 draws no rain, for the cost of one effect)."));
static TAutoConsoleVariable<int32> GMwGfxStorm(TEXT("mw.gfx.storm"), 1,
	TEXT("The particle effect of a storm or of snow (1 is the game; 0 draws no effect)."));


AMwWeatherEffects::AMwWeatherEffects()
{
	// The effects hang under the camera, so they must see the camera of this frame: the tick runs after the camera
	// update, like the sky.
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
}

void AMwWeatherEffects::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	UMwGameInstance* Instance = Cast<UMwGameInstance>(GetWorld()->GetGameInstance());
	if (!Instance || !Instance->Environment.bReady || DeltaSeconds <= 0.f)
	{
		return;
	}
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!PC || !PC->PlayerCameraManager)
	{
		return;
	}
	const FVector CameraUe = PC->PlayerCameraManager->GetCameraLocation();
	// The preset of the graphics and its switches, read once for the frame (portion 3a).
	const MwGfx::FSettings Gfx = MwGfx::Current();

	// The wind of the weather: the class owns the environment of the game instance, so it may step it.
	FMwEnvironment& Env = Instance->Environment;
	WindSpeed = Env.StepWind(true);
	// The wind of the weather as 0..1 for the waves of the water (runtime step 37 W2). StepWind returns OpenMW's
	// wind: WindTarget = min(8 * the wind speed of the weather table, 70) moved by the random step, so a clear day is
	// about 0.8 and a blizzard 7.2. Eight times the storm wind of the table (fStromWindSpeed, 0.7) is 5.6, the wind a
	// storm already reaches, so the clamp gives 1 only to the strongest weather of the table.
	const float Wind01 = float(FMath::Clamp(WindSpeed / (8.0 * FMath::Max(Env.StormWindSpeed, 0.1)), 0.0, 1.0));
	const MwPrecipitation::FResult P = Env.Precipitation();
	const MwWeather::FResult R = Env.Result();
	Alpha = P.Alpha;

	// The colour of the drops and of the effect. OpenMW's "simpleLighting" shader is not in the reference, so the
	// ambient plus the sun of the weather result stands for it: an assumption of portion 2b.
	const FLinearColor Tint(
		float(FMath::Clamp(R.Ambient.X + R.Sun.X, 0.0, 1.0)),
		float(FMath::Clamp(R.Ambient.Y + R.Sun.Y, 0.0, 1.0)),
		float(FMath::Clamp(R.Ambient.Z + R.Sun.Z, 0.0, 1.0)),
		1.f);

	// Nothing of the weather shows under water; sky.cpp freezes the rain there, while the effect keeps its own tick.
	const bool bUnderwater = CameraUe.Z < 0.0;

	// The water of the ocean of this map (runtime step 37 W2): clearer water and waves by the wind, only when the
	// preset or mw.gfx.water asks for them. The weather effects actor only exists in the exterior scene.
	WaterLook.Update(GetWorld(), Wind01);

	/* Runtime step 38 G2a: the same wind rocks the trees and the bushes of the remaster. MwSetWind writes the three
	   numbers only when the strength or the direction moved, and since G2c it writes them once, into MPC_MW_Wind.
	   A classic run has no sway material registered at all, so nothing is written there. */
	if (Gfx.bWind)
	{
		MwSetWind(GetWorld(), Wind01, DeltaSeconds);	// G2b: the wind of the world reaches the wind of the weather in mw.wind.smooth seconds
	}

	// Runtime step 37 W5: the light distortion of the underwater view. The actor owns one unbound post process
	// component that carries the blendable of tools/ue/underwater_distort_material.py; its weight is 1 while the
	// camera is below the water and 0 above it, so a normal frame runs no post process at all. The weight is written
	// only when it changes (MwSetDistortWeight compares the blendable it already has).
	const float WantDistort = MwDistortWeight(Gfx.bWater, bUnderwater);
	// runtime step 37 W5b: classic and mw.gfx.water 0 create nothing at all - no component, no material instance,
	// no log line. The volume is made only while the water look is on.
	if (Gfx.bWater && WantDistort != LastDistortWeight)
	{
		// runtime step 37 W5b: the dynamic instance of the material, the one FMwWaterLook::Update writes Strength on.
		UMaterialInterface* Distort = MwUnderwaterDistortInstance();
		if (Distort)
		{
			if (!UnderwaterLook)
			{
				UnderwaterLook = NewObject<UPostProcessComponent>(this, TEXT("MwUnderwaterLook"));
				UnderwaterLook->SetupAttachment(RootComponent);
				UnderwaterLook->RegisterComponent();
				UnderwaterLook->bUnbound = 1;
				UnderwaterLook->bEnabled = 1;
				UnderwaterLook->Priority = 0.f;
				UE_LOG(LogMw, Display, TEXT("underwater look: the distortion volume is attached to the weather effects"));
			}
			MwSetDistortWeight(UnderwaterLook->Settings, Distort, WantDistort);
			DistortMaterial = Distort;
			LastDistortWeight = WantDistort;
			UE_LOG(LogMw, Display, TEXT("underwater look: distortion weight %.2f camera_z=%.0f"), WantDistort, CameraUe.Z);
		}
	}
	else if (!Gfx.bWater && UnderwaterLook && LastDistortWeight != 0.f)
	{
		// runtime step 37 W5c: the water look was switched off while the camera stayed under water. The component
		// made earlier still carries the blendable at weight 1, and a post process blendable whose output is empty
		// paints the frame black. Only the weight of the blendable that is already there is written: nothing is
		// created here, so classic and a run that never had water still make no component and no material instance.
		MwSetDistortWeight(UnderwaterLook->Settings, DistortMaterial, 0.f);
		LastDistortWeight = 0.f;
		UE_LOG(LogMw, Display, TEXT("underwater look: distortion weight %.2f camera_z=%.0f (mw.gfx.water off)"), 0.f, CameraUe.Z);
	}

	// Runtime step 37 W4 / W4b: the foam of the shore (World/MwShoreFoam.cpp) reads mw.water.shore_foam,
	// mw.water.foam_breakup and mw.water.foam_sharp. The call writes nothing while no number moves, so the tick of
	// every frame costs three float compares.
	if (Gfx.bWater)
	{
		MwApplyShoreFoamParams();
	}

	// The volumetric fog of the map (portion 3b, step 32 portions 0 and 2): the fog of the air of the remaster by the
	// weather table, and the storm of the weather over it. The larger of the two wins, so a storm grows out of the air
	// without a jump. Only the volumetric settings of the height fog of the map are touched here, its density and
	// colour stay with sky.cpp, so classic is unchanged.
	const float StormExtinction = MwGfx::StormFogExtinction(Gfx, P.bIsStorm, float(P.Alpha), bUnderwater);
	const float AirExtinction = MwGfx::WorldFogExtinction(Gfx,
		MwSkyValues::AirFog(MwSkyLook::StateOf(Env.Times, Env.Weather, Env.Time.Hour), Gfx.AirFogScale), bUnderwater);
	const float Extinction = FMath::Max(StormExtinction, AirExtinction);
	if (!bFogSearched)
	{
		bFogSearched = true;
		for (TActorIterator<AExponentialHeightFog> It(GetWorld()); It; ++It)
		{
			FogActor = *It;
			break;
		}
	}
	UExponentialHeightFogComponent* FogC = FogActor.IsValid() ? FogActor->GetComponent() : nullptr;
	if (Extinction > 0.f && FogC)
	{
		FogC->SetVolumetricFog(true);
		FogC->SetVolumetricFogExtinctionScale(Extinction);
		FogC->SetVolumetricFogAlbedo(FColor(
			FMath::Clamp(FMath::RoundToInt(R.Fog.X * 255.0), 0, 255),
			FMath::Clamp(FMath::RoundToInt(R.Fog.Y * 255.0), 0, 255),
			FMath::Clamp(FMath::RoundToInt(R.Fog.Z * 255.0), 0, 255),
			255));
		// Without a light of its own the volumetric fog only absorbs: a storm has little sun, and the world sinks
		// into the dark. The factor keeps the fog near the colour of the weather whatever its density; it follows the
		// storm alone, so it fades in with it. The fog of the air has no light of its own: the sun and the clouds light it.
		FogC->SetVolumetricFogEmissive(FLinearColor(float(R.Fog.X), float(R.Fog.Y), float(R.Fog.Z))
			* (FogC->FogDensity * StormExtinction * Gfx.StormFogEmissive));
		if (StormExtinction > 0.f && !bStormFogOn)
		{
			UE_LOG(LogMw, Display, TEXT("storm_fog on=%d extinction=%.2f"), 1, StormExtinction);
			bStormFogOn = true;
		}
		if (StormExtinction <= 0.f && !bWorldFogOn)
		{
			UE_LOG(LogMw, Display, TEXT("world_fog on=%d extinction=%.2f"), 1, AirExtinction);
			bWorldFogOn = true;
		}
	}
	else if (FogC && (bStormFogOn || bWorldFogOn))
	{
		// Neither the storm nor the air wants the fog: the volumetric fog of the map goes out.
		FogC->SetVolumetricFog(false);
		if (bStormFogOn)
		{
			UE_LOG(LogMw, Display, TEXT("storm_fog on=%d extinction=%.2f"), 0, 0.f);
			bStormFogOn = false;
		}
		if (bWorldFogOn)
		{
			UE_LOG(LogMw, Display, TEXT("world_fog on=%d extinction=%.2f"), 0, 0.f);
			bWorldFogOn = false;
		}
	}
	LastStormFog = StormExtinction;
	if (Rain)
	{
		Rain->SetHiddenInGame(bUnderwater, true);
	}
	if (Effect)
	{
		Effect->SetHiddenInGame(bUnderwater, true);
	}

	const bool bWantRain = P.bRainEffect && GMwGfxRain.GetValueOnGameThread() != 0;
	if (bWantRain)
	{
		if (!Rain)
		{
			FString Error;
			Rain = NewObject<UMwRainComponent>(this, TEXT("MwRain"));
			Rain->SetupAttachment(RootComponent);
			Rain->RegisterComponent();
			if (!Rain->Build(Error))
			{
				UE_LOG(LogMw, Warning, TEXT("weather_effect: the rain is not built: %s"), *Error);
				Rain->DestroyComponent();
				Rain = nullptr;
			}
		}
		if (Rain && !bUnderwater)
		{
			FVector3f Velocity;
			float Angle = 0.f;
			MwPrecipitation::RainVelocity(WindSpeed, P.RainSpeed, Velocity, Angle);
			Rain->SetParams(float(MwPrecipitation::RainRate(P.RainMaxRaindrops, P.RainEntranceSpeed)) * Gfx.RainDensity,
				MwPrecipitation::RainRange(P.RainDiameter, P.RainMinHeight, P.RainMaxHeight), Velocity, Angle);
			Rain->Update(DeltaSeconds, CameraUe, float(MwPrecipitation::ParticleAlpha(P.Alpha, true)), Tint);
		}
	}
	else if (Rain)
	{
		// sky.cpp destroys the rain of a weather without a rain effect at once.
		Rain->Clear();
	}

	// The rain under a roof of the remaster (portion 3c): a top down depth picture around the camera that the material
	// of the drops reads. Classic never builds the component, so its material keeps OcclusionOn 0.
	if (Rain && bWantRain && Gfx.bRainOcclusion && !bUnderwater)
	{
		if (!Occlusion)
		{
			Occlusion = NewObject<UMwRainOcclusion>(this, TEXT("MwRainOcclusion"));
			Occlusion->SetupAttachment(RootComponent);
			Occlusion->RegisterComponent();
			bOcclusionOff = false;
		}
		if (!bSkySearched)
		{
			bSkySearched = true;
			for (TActorIterator<AMwSky> It(GetWorld()); It; ++It)
			{
				SkyActor = *It;
				break;
			}
		}
		// The dome of the sky and the actor of the effects themselves are not a surface the drops could hide under.
		TArray<AActor*> Hidden;
		Hidden.Add(this);
		if (SkyActor.IsValid())
		{
			Hidden.Add(SkyActor.Get());
		}
		Occlusion->Update(DeltaSeconds, CameraUe, Rain->GetMaterial(), Hidden);
	}
	else if (Occlusion && !bOcclusionOff)
	{
		// Once, not every frame: the drops stop looking at the picture.
		Occlusion->TurnOff(Rain ? Rain->GetMaterial() : nullptr);
		bOcclusionOff = true;
	}

	FString Want = P.ParticleEffect;
	if (GMwGfxStorm.GetValueOnGameThread() == 0)
	{
		Want = FString();
	}
	if (Want != EffectName)
	{
		if (Effect)
		{
			Effect->DestroyComponent();
			Effect = nullptr;
		}
		EffectName = Want;
		EffectBuildMs = 0.0;
		if (!Want.IsEmpty() && Want != FailedEffect)
		{
			const FString Path = Want.Replace(TEXT("\\"), TEXT("/"));
			FString Error;
			Effect = NewObject<UMwParticleComponent>(this, TEXT("MwWeatherEffect"));
			Effect->SetupAttachment(RootComponent);
			// A storm has an attitude of its own; snow and the like fold around the camera with the range sky.cpp
			// gives the WrapAroundOperator of the effect. Before the registration: it sets the tick group.
			Effect->SetSkyMode(P.bIsStorm ? FVector3f::ZeroVector : FVector3f(1024.f, 1024.f, 800.f));
			Effect->RegisterComponent();
			const double BuildStart = FPlatformTime::Seconds();
			if (!Effect->BuildFromNif(Path, /*bPlay =*/ true, Error))
			{
				UE_LOG(LogMw, Warning, TEXT("weather_effect: %s not built: %s"), *Path, *Error);
				FailedEffect = Want;
			}
			EffectBuildMs = (FPlatformTime::Seconds() - BuildStart) * 1000.0;
		}
		UE_LOG(LogMw, Display, TEXT("weather_effect effect=%s storm=%d systems=%d build_ms=%.3f"),
			*EffectName, P.bIsStorm ? 1 : 0, Effect ? Effect->SystemCount() : 0, EffectBuildMs);
	}

	if (Effect)
	{
		Effect->SetDensity(Gfx.ParticleDensity);
		Effect->SetSoftness(Gfx.SoftCm, Gfx.MipBias);
		Effect->SetAlphaScale(float(MwPrecipitation::ParticleAlpha(P.Alpha, false)));
		Effect->SetTint(Tint);
		if (P.bIsStorm)
		{
			const FVector CamMw = MwCoords::ToMwPosition(CameraUe);
			const FVector3f Dir = MwPrecipitation::StormDirection(P.ParticleEffect, CamMw.X, CamMw.Y);
			const bool bBlizzard = P.ParticleEffect.ToLower() == TEXT("meshes\\blizzard.nif");
			Effect->SetAttitude(MwPrecipitation::StormAttitude(bBlizzard, Dir));
		}
	}
	if (Rain)
	{
		Rain->SetSoftness(Gfx.SoftCm, Gfx.MipBias);
	}
}
