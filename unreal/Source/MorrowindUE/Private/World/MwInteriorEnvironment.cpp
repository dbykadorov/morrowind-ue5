#include "World/MwInteriorEnvironment.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Data/MwCoords.h"
#include "Game/MwGameMode.h"
#include "Engine/DirectionalLight.h"
#include "Engine/Engine.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PointLight.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/TextureCube.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "MwLog.h"
#include "World/MwCell.h"
#include "World/MwGfx.h"
#include "World/MwWaterLook.h"

// The look of an interior: 0 "openmw" as runtime step 4 drew it, 1 "unreal" with Lumen GI. Every mw.Light.Look.*
// below is read when an environment is applied and re-applied when it changes (MwInteriorEnvironment::Reapply), so
// one build gives both looks and every fill variant for the frames of mw.light_views.
static TAutoConsoleVariable<int32> CVarLook(TEXT("mw.Light.Look"), 1,
	TEXT("Interior look: 0 openmw (no Lumen GI, the sky light lights every surface as OpenMW's ambient does, exposure 1), "
		"1 unreal (Lumen GI, the cell ambient carried by the fill below)"), ECVF_Default);
static TAutoConsoleVariable<int32> CVarFill(TEXT("mw.Light.Look.Fill"), 1,
	TEXT("Look unreal: how the cell ambient reaches a closed room, which Lumen would otherwise occlude: "
		"0 Lumen skylight leaking, 1 post process ambient cubemap, 2 a shadowless fill light at the middle of the cell"), ECVF_Default);
static TAutoConsoleVariable<float> CVarLeak(TEXT("mw.Light.Look.Leak"), 1.0f,
	TEXT("Look unreal, fill 0: LumenSkylightLeaking, the share of the sky light that leaks through geometry (0..1)"), ECVF_Default);
static TAutoConsoleVariable<float> CVarLeakDistance(TEXT("mw.Light.Look.LeakDistance"), 1000.0f,
	TEXT("Look unreal, fill 0: the distance in cm at which the leaking is full (LumenFullSkylightLeakingDistance)"), ECVF_Default);
static TAutoConsoleVariable<float> CVarFillScale(TEXT("mw.Light.Look.FillScale"), 1.6f,
	TEXT("Look unreal: multiplier of the cell ambient carried by the fill (its radiance is the ambient times this). "
		"1.6 by the frames of the six interiors of mw.light_views: the rooms of the darkest cells (ambient 0.04) read, "
		"the lit ones do not wash out, the highlights stay warm"), ECVF_Default);
static TAutoConsoleVariable<int32> CVarSky(TEXT("mw.Light.Look.Sky"), 1,
	TEXT("Look unreal: 1 the sky light stays the cell ambient (Lumen traces it, so it only lights what sees the sky), "
		"0 the sky light is off and the fill alone carries the ambient"), ECVF_Default);
static TAutoConsoleVariable<int32> CVarExposure(TEXT("mw.Light.Look.Exposure"), 0,
	TEXT("Look unreal: 0 exposure fixed at 1 with mw.Light.Look.ExposureBias, 1 auto exposure kept inside "
		"mw.Light.Look.ExposureMin and mw.Light.Look.ExposureMax. 0 by the frames: inside the range 1..2 auto exposure "
		"changed little (Adanumuran came out darker) and costs the auto exposure pass"), ECVF_Default);
static TAutoConsoleVariable<float> CVarExposureBias(TEXT("mw.Light.Look.ExposureBias"), 0.0f,
	TEXT("Look unreal, exposure 0: the auto exposure bias of the fixed exposure (EV, 1 stops at 2^bias)"), ECVF_Default);
static TAutoConsoleVariable<float> CVarExposureMin(TEXT("mw.Light.Look.ExposureMin"), 1.0f,
	TEXT("Look unreal, exposure 1: the lowest auto exposure brightness (the metered luminance of the scene)"), ECVF_Default);
static TAutoConsoleVariable<float> CVarExposureMax(TEXT("mw.Light.Look.ExposureMax"), 2.0f,
	TEXT("Look unreal, exposure 1: the highest auto exposure brightness"), ECVF_Default);

namespace
{
	// Least squares fit of 1 - exp(-C t) to t on [0, 1].
	constexpr double FogFit = 1.628;
	// /Engine/BasicShapes/Plane is 100 x 100 cm, facing up.
	constexpr double PlaneSizeCm = 100.0;
	constexpr double WaterMarginCm = 2000.0;
	const TCHAR* PlanePath = TEXT("/Engine/BasicShapes/Plane.Plane");
	const TCHAR* WaterMaterialPath = TEXT("/Game/World/Materials/M_InteriorWater.M_InteriorWater");
	// The volume of the look of an interior, apart from the map's underwater volume.
	const FName LookTag(TEXT("MwInteriorLook"));
	const FName OneWorldUnderwaterTag(TEXT("MwOneWorldUnderwater"));
	// Tag for water plane spawned by Apply.
	const FName WaterTag(TEXT("MwInteriorWater"));
	// Tag for the shadowless fill light of the "unreal" look (fill 2).
	const FName FillTag(TEXT("MwInteriorFill"));
	// The uniform cube of the interior map's sky light; the ambient cubemap of fill 1 is the same cube.
	const TCHAR* GrayCubePath = TEXT("/Engine/EngineResources/GrayLightTextureCube.GrayLightTextureCube");

	template <typename T>
	T* First(UWorld* World)
	{
		TActorIterator<T> It(World);
		return It ? *It : nullptr;
	}

	// The cvars of the look: changing any of them re-applies the interior of the game world, so both looks and every
	// fill variant are compared on one build (the look is otherwise read when the cell is built).
	void LookChanged(IConsoleVariable*)
	{
		if (!GEngine)
		{
			return;
		}
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.WorldType == EWorldType::Game || Context.WorldType == EWorldType::PIE)
			{
				MwInteriorEnvironment::Reapply(Context.World());
				return;
			}
		}
	}

	void RegisterLookCallbacks()
	{
		static bool bRegistered = false;
		if (bRegistered)
		{
			return;
		}
		bRegistered = true;
		IConsoleVariable* Vars[] = {IConsoleManager::Get().FindConsoleVariable(TEXT("mw.Light.Look")),
			IConsoleManager::Get().FindConsoleVariable(TEXT("mw.Light.InteriorMegaLights")),
			IConsoleManager::Get().FindConsoleVariable(TEXT("mw.Light.Look.Fill")),
			IConsoleManager::Get().FindConsoleVariable(TEXT("mw.Light.Look.Leak")),
			IConsoleManager::Get().FindConsoleVariable(TEXT("mw.Light.Look.LeakDistance")),
			IConsoleManager::Get().FindConsoleVariable(TEXT("mw.Light.Look.FillScale")),
			IConsoleManager::Get().FindConsoleVariable(TEXT("mw.Light.Look.Sky")),
			IConsoleManager::Get().FindConsoleVariable(TEXT("mw.Light.Look.Exposure")),
			IConsoleManager::Get().FindConsoleVariable(TEXT("mw.Light.Look.ExposureBias")),
			IConsoleManager::Get().FindConsoleVariable(TEXT("mw.Light.Look.ExposureMin")),
			IConsoleManager::Get().FindConsoleVariable(TEXT("mw.Light.Look.ExposureMax"))};
		for (IConsoleVariable* Var : Vars)
		{
			if (Var)
			{
				Var->SetOnChangedCallback(FConsoleVariableDelegate::CreateLambda(&LookChanged));
			}
		}
	}
}

FMwFogSettings MwInteriorEnvironment::Fog(double CellFogDensity)
{
	FMwFogSettings Settings;
	if (CellFogDensity <= 0.0)
	{
		return Settings;
	}
	const double View = ViewDistanceMw * MwCoords::UnitsToCm;
	Settings.bEnabled = true;
	Settings.StartCm = View * (1.0 - FMath::Min(CellFogDensity, 1.0));
	Settings.EndCm = View;
	// The shader's transmittance with falloff 0 is exp2(-Density / 1000 * ln 2 * length) = exp(-Density / 1000 *
	// ln^2 2 * length): FogFit over the length of the ramp.
	Settings.Density = 1000.0 * FogFit / (FMath::Square(UE_LN2) * (Settings.EndCm - Settings.StartCm));
	return Settings;
}

double MwInteriorEnvironment::OpenMwFog(double CellFogDensity, double DistanceCm)
{
	if (CellFogDensity <= 0.0)
	{
		return 0.0;
	}
	const double View = ViewDistanceMw * MwCoords::UnitsToCm;
	const double Start = View * (1.0 - CellFogDensity);
	return FMath::Clamp((DistanceCm - Start) / (View - Start), 0.0, 1.0);
}

double MwInteriorEnvironment::FogOpacity(const FMwFogSettings& Settings, double DistanceCm)
{
	if (!Settings.bEnabled)
	{
		return 0.0;
	}
	const double Length = FMath::Min(DistanceCm, Settings.EndCm) - Settings.StartCm;
	if (Length <= 0.0)
	{
		return 0.0;
	}
	return 1.0 - FMath::Exp2(-Settings.Density / 1000.0 * UE_LN2 * Length);
}

void MwInteriorEnvironment::Clear(UWorld* World, bool bPreserveUnderwater)
{
	// Remove previous interior environment actors to keep Apply idempotent.
	for (TActorIterator<APostProcessVolume> It(World); It; ++It)
	{
		if (It->Tags.Contains(LookTag) || (!bPreserveUnderwater && It->Tags.Contains(OneWorldUnderwaterTag)))
		{
			It->Destroy();
		}
	}
	for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
	{
		if (It->Tags.Contains(WaterTag))
		{
			It->Destroy();
		}
	}
	for (TActorIterator<APointLight> It(World); It; ++It)
	{
		if (It->Tags.Contains(FillTag))
		{
			It->Destroy();
		}
	}
}

void MwInteriorEnvironment::Apply(UWorld* World, const FMwInteriorEnv& Env, const FBox& CellBounds, double PlacementZ)
{
	Clear(World, true);
	RegisterLookCallbacks();
	const int32 Look = CVarLook.GetValueOnGameThread();
	// MegaLights in interiors only: the "unreal" look shadows every light of the cell with it, the island keeps the
	// nearest mw.Light.MaxShadowed (AMwGameMode::FinishExterior turns it off again on leaving). The step 4 probe
	// hitched with MegaLights coming from the ini - PSO compilation in the first frames - and not with it coming from
	// the console later, so it is switched here, when the interior is already built; mw.Light.InteriorMegaLights 0
	// gives the old policy in the same build for the frames of mw.light_views.
	const bool bMegaLights = Look != 0 && MwInteriorMegaLights() != 0;
	MwSetMegaLights(bMegaLights, *FString::Printf(TEXT("interior %s, look %d"), *Env.Name, Look));
	const int32 Fill = Look != 0 ? FMath::Clamp(CVarFill.GetValueOnGameThread(), 0, 2) : 0;
	const double FillScale = FMath::Max(CVarFillScale.GetValueOnGameThread(), 0.0);
	// The sky light is the ambient of OpenMW; with Lumen it only reaches what sees the sky, so the "unreal" look can
	// turn it off and let the fill carry the ambient alone.
	const double SkyIntensity = Look == 0 || CVarSky.GetValueOnGameThread() != 0 ? 1.0 / SkyCubeValue : 0.0;
	if (ASkyLight* Sky = First<ASkyLight>(World))
	{
		// The cube is uniform: its value times the intensity is the ambient radiance. The colour stays the ambient
		// (a light colour is 8 bit, it cannot go over 1).
		Sky->GetLightComponent()->SetLightColor(Env.Ambient);
		Sky->GetLightComponent()->SetIntensity(float(SkyIntensity));
	}
	else
	{
		UE_LOG(LogMw, Warning, TEXT("interior %s: the map has no sky light, ambient not set"), *Env.Name);
	}
	if (ADirectionalLight* Sun = First<ADirectionalLight>(World))
	{
		// Lambert: a light of pi lux lights a surface facing it as the ambient of the same colour.
		ULightComponent* Light = Sun->GetLightComponent();
		Light->SetLightColor(Env.Sunlight);
		Light->SetIntensity(UE_PI);
		Light->SetCastShadows(false);
		Light->SetWorldRotation(FRotator(-90.0, 0.0, 0.0));
	}
	else
	{
		UE_LOG(LogMw, Warning, TEXT("interior %s: the map has no directional light, sunlight not set"), *Env.Name);
	}
	const FMwFogSettings FogSettings = Fog(Env.FogDensity);
	if (AExponentialHeightFog* FogActor = First<AExponentialHeightFog>(World))
	{
		UExponentialHeightFogComponent* FogC = FogActor->GetComponent();
		FogC->SetFogInscatteringColor(Env.FogColor);
		FogC->SetFogHeightFalloff(0.f);
		if (PlacementZ != 0.0)
		{
			FogC->SetVolumetricFog(false);
		}
		FogC->SetFogMaxOpacity(1.f);
		FogC->SetStartDistance(FogSettings.StartCm);
		FogC->SetEndDistance(FogSettings.EndCm);
		FogC->SetFogDensity(FogSettings.bEnabled ? FogSettings.Density : 0.f);
	}
	else
	{
		UE_LOG(LogMw, Warning, TEXT("interior %s: the map has no height fog, fog not set"), *Env.Name);
	}
	{
		// OpenMW's ambient lights every surface alike; Lumen GI occludes the sky light, and a closed room went black
		// (Task 10 frames). Look 0 keeps that: without GI the sky light is the plain ambient, as in OpenMW, which has
		// no bounce light either. Look 1 turns GI on and gives the ambient a way in that GI cannot close (Fill).
		// Exposure fixed at 1 in both: the cell's colours on screen as OpenMW draws them, not adapted to the dark.
		FActorSpawnParameters Params;
		Params.Name = MakeUniqueObjectName(World, APostProcessVolume::StaticClass(), LookTag);
		APostProcessVolume* Volume = World->SpawnActor<APostProcessVolume>(Params);
		Volume->Tags.Add(LookTag);
		Volume->bUnbound = true;
		Volume->Priority = -1.f;
		FPostProcessSettings& S = Volume->Settings;
		S.bOverride_DynamicGlobalIlluminationMethod = true;
		S.DynamicGlobalIlluminationMethod = Look == 0 ? EDynamicGlobalIlluminationMethod::None : EDynamicGlobalIlluminationMethod::Lumen;
		S.bOverride_AutoExposureMethod = true;
		S.AutoExposureMethod = AEM_Manual;
		S.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
		S.AutoExposureApplyPhysicalCameraExposure = false;
		S.bOverride_AutoExposureBias = true;
		S.AutoExposureBias = 0.f;
		if (Look != 0)
		{
			if (CVarExposure.GetValueOnGameThread() != 0)
			{
				// Auto exposure kept inside a range: a dark room lifts a little, a bright one does not blow out.
				S.AutoExposureMethod = AEM_Histogram;
				S.bOverride_AutoExposureMinBrightness = true;
				S.AutoExposureMinBrightness = CVarExposureMin.GetValueOnGameThread();
				S.bOverride_AutoExposureMaxBrightness = true;
				S.AutoExposureMaxBrightness = CVarExposureMax.GetValueOnGameThread();
			}
			else if (CVarExposureBias.GetValueOnGameThread() != 0.0f)
			{
				S.AutoExposureBias = CVarExposureBias.GetValueOnGameThread();
			}
			switch (Fill)
			{
			case 0:
			{
				// Lumen lets a share of the sky light through geometry: the sky light is already the ambient, so the
				// leaking is a plain multiplier and its tint stays white (LumenTracingUtils.cpp).
				S.bOverride_LumenSkylightLeaking = true;
				S.LumenSkylightLeaking = CVarLeak.GetValueOnGameThread();
				S.bOverride_LumenFullSkylightLeakingDistance = true;
				S.LumenFullSkylightLeakingDistance = FMath::Max(CVarLeakDistance.GetValueOnGameThread(), 100.0f);
				break;
			}
			case 1:
			{
				// The ambient cubemap pass (AmbientCubemapComposite.usf) adds cubemap * tint * intensity to the
				// indirect lighting of every pixel without tracing anything: GI cannot occlude it. The same uniform
				// cube as the sky light, so the ambient reaches the room as radiance of the cell's colour.
				if (UTextureCube* Cube = LoadObject<UTextureCube>(nullptr, GrayCubePath))
				{
					S.AmbientCubemap = Cube;
					S.bOverride_AmbientCubemapTint = true;
					S.AmbientCubemapTint = Env.Ambient;
					S.bOverride_AmbientCubemapIntensity = true;
					S.AmbientCubemapIntensity = float(FillScale / SkyCubeValue);
				}
				else
				{
					UE_LOG(LogMw, Warning, TEXT("interior %s: no ambient cubemap (%s), the fill of the ambient is missing"), *Env.Name, GrayCubePath);
				}
				break;
			}
			default:
				break;
			}
		}
	}
	if (Look != 0 && Fill == 2)
	{
		// A shadowless point light at the middle of the cell: direct lighting is never occluded, and with the radius
		// four times the cell's half diagonal the curve (1 - (d/R)^2)^1 is flat over the rooms (MwLight::FFalloffFit).
		const FVector Middle = CellBounds.GetCenter();
		const double Radius = 4.0 * CellBounds.GetExtent().Size();
		FActorSpawnParameters Params;
		Params.Name = MakeUniqueObjectName(World, APointLight::StaticClass(), FillTag);
		APointLight* FillLight = World->SpawnActor<APointLight>(Middle, FRotator::ZeroRotator, Params);
		FillLight->Tags.Add(FillTag);
		UPointLightComponent* FillC = FillLight->PointLightComponent;
		FillC->SetLightColor(Env.Ambient);
		// pi: a surface facing the light reads as an ambient of the same colour (as the interior sun, MwCell::AddLight).
		FillC->SetIntensity(float(UE_PI * FillScale));
		FillC->SetCastShadows(false);
		FillC->bUseInverseSquaredFalloff = false;
		FillC->IntensityUnits = ELightUnits::Unitless;
		FillC->LightFalloffExponent = 1.0f;
		FillC->AttenuationRadius = float(Radius);
	}
	FString WaterText = TEXT("none");
	if (Env.WaterHeight.IsSet())
	{
		if (PlacementZ != 0.0)
		{
			APostProcessVolume* Underwater = nullptr;
			for (TActorIterator<APostProcessVolume> It(World); It; ++It)
			{
				if (It->Tags.Contains(OneWorldUnderwaterTag))
				{
					Underwater = *It;
					break;
				}
			}
			if (!Underwater)
			{
				Underwater = World->SpawnActor<APostProcessVolume>();
				Underwater->Tags.Add(OneWorldUnderwaterTag);
				Underwater->bUnbound = true;
				Underwater->Priority = 2.0f;
				// Match the UnderwaterPostProcess volume authored in Interior.umap.
				Underwater->Settings.bOverride_SceneColorTint = true;
				Underwater->Settings.SceneColorTint = FLinearColor(0.6666667f, 1.0f, 0.88888896f, 1.0f);
				Underwater->bEnabled = false;
			}
		}
		UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, PlanePath);
		UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, WaterMaterialPath);
		if (Plane && Material)
		{
			const FVector Centre = CellBounds.GetCenter();
			const double Z = MwCoords::ToUePosition(FVector(0.0, 0.0, Env.WaterHeight.GetValue())).Z + PlacementZ;
			FActorSpawnParameters Params;
			Params.Name = MakeUniqueObjectName(World, AStaticMeshActor::StaticClass(), TEXT("MwInteriorWater"));
			AStaticMeshActor* Water = World->SpawnActor<AStaticMeshActor>(FVector(Centre.X, Centre.Y, Z), FRotator::ZeroRotator, Params);
			Water->Tags.Add(WaterTag);
			UStaticMeshComponent* Mesh = Water->GetStaticMeshComponent();
			Mesh->SetMobility(EComponentMobility::Movable);
			Mesh->SetStaticMesh(Plane);
			Mesh->SetMaterial(0, Material);
			Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			const FVector Size = CellBounds.GetSize();
			Water->SetActorScale3D(FVector((Size.X + WaterMarginCm) / PlaneSizeCm, (Size.Y + WaterMarginCm) / PlaneSizeCm, 1.0));
			WaterText = FString::Printf(TEXT("z=%.1f size=%.0fx%.0f"), Z, Size.X + WaterMarginCm, Size.Y + WaterMarginCm);
		}
		else
		{
			UE_LOG(LogMw, Error, TEXT("interior %s: water not created, missing %s"), *Env.Name, Plane ? WaterMaterialPath : PlanePath);
			WaterText = TEXT("failed");
		}
	}
	UE_LOG(LogMw, Display, TEXT("interior %s environment: look=%d fill=%d mega=%d sky=%.2f exposure=%d bias=%.2f ambient=%s sunlight=%s fog=%s density=%.3f start=%.0f end=%.0f water=%s"),
		*Env.Name, Look, Fill, bMegaLights ? 1 : 0, SkyIntensity, CVarExposure.GetValueOnGameThread(), CVarExposureBias.GetValueOnGameThread(),
		*Env.Ambient.ToString(), *Env.Sunlight.ToString(), *Env.FogColor.ToString(), Env.FogDensity,
		FogSettings.StartCm, FogSettings.EndCm, *WaterText);
}

int32 MwInteriorEnvironment::Look()
{
	return CVarLook.GetValueOnGameThread();
}

void MwInteriorEnvironment::Reapply(UWorld* World)
{
	if (!World)
	{
		return;
	}
	// The interior of the interior map: Apply is idempotent, so this only re-reads the cvars.
	for (TActorIterator<AMwCell> It(World); It; ++It)
	{
		// Hidden cells are cached rooms, not the active interior.
		if (!It->IsHidden() && !It->InteriorFile.IsEmpty() && It->Environment.IsSet())
		{
			Apply(World, It->Environment.GetValue(), It->GetComponentsBoundingBox(true), It->PlacementOffset.Z);
			return;
		}
	}
}

void MwInteriorEnvironment::SetUnderwater(UWorld* World, bool bUnderwater)
{
	// runtime step 37 W5b: the same distortion instance as outdoors, on the underwater volume of the interior map, so
	// mw.water.under_distort reaches an interior too.
	// SetUnderwater is called only when the camera crosses the surface (MwGameMode.cpp:328-334), so this is already
	// "on change"; the weight is 0 above the water and 1 under it.
	UMaterialInterface* Distort = MwGfx::Current().bWater ? MwUnderwaterDistortInstance() : nullptr;
	const AMwGameMode* Mode = World->GetAuthGameMode<AMwGameMode>();
	const bool bOneWorldInterior = Mode && Mode->IsOneWorldInterior();
	int32 Volumes = 0;
	for (TActorIterator<APostProcessVolume> It(World); It; ++It)
	{
		if (bOneWorldInterior ? It->Tags.Contains(OneWorldUnderwaterTag) : !It->Tags.Contains(LookTag))
		{
			It->bEnabled = bUnderwater;
			if (Distort)
			{
				MwSetDistortWeight(It->Settings, Distort, bUnderwater ? 1.0f : 0.0f);
				++Volumes;
			}
		}
	}
	if (Distort)
	{
		UE_LOG(LogMw, Display, TEXT("interior underwater: distortion weight %.2f on %d post process volumes"),
			bUnderwater ? 1.0f : 0.0f, Volumes);
	}
}
