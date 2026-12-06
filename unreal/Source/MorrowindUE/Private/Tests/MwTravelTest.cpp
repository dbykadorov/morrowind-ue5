#include "Game/MwGameInstance.h"
#include "World/MwInteriorEnvironment.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Data/MwCoords.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/PointLight.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMeshActor.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "Misc/AutomationTest.h"
#include "Tests/MwTestUtil.h"
#include "Tests/MwTestWorld.h"

namespace
{
	FMwCellIndex TestIndex()
	{
		FMwCellIndex Index;
		Index.InteriorFiles.Add(TEXT("vivec, arena"), TEXT("interior/vivec_arena.cell.json"));
		Index.InteriorDisplayNames.Add(TEXT("vivec, arena"), TEXT("Vivec, Arena"));
		Index.InteriorFiles.Add(TEXT("test room"), TEXT("interior/test_room.cell.json"));
		Index.InteriorDisplayNames.Add(TEXT("test room"), TEXT("Test Room"));
		FMwDoorDesc Entry;
		Entry.Pos = FVector(10.0, 20.0, 30.0);
		Entry.RotDeg = FVector(0.0, 0.0, 90.0);
		Index.InteriorEntries.Add(TEXT("test room"), Entry);
		Index.ExteriorNames.Add(TEXT("seyda neen"), FIntPoint(-2, -9));
		Index.ExteriorDisplayNames.Add(TEXT("seyda neen"), TEXT("Seyda Neen"));
		Index.ExteriorGrids.Add(FIntPoint(-2, -9));
		Index.ExteriorGrids.Add(FIntPoint(-3, -9));
		return Index;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwTravelTest, "MorrowindUE.Game.Travel", MW_TEST_FLAGS)

bool FMwTravelTest::RunTest(const FString& Parameters)
{
	const FMwCellIndex Index = TestIndex();

	// -MWStart: quoted names with a comma, grids with a comma, nothing.
	FString Arg;
	TestTrue(TEXT("quoted start"), MwStartArg(TEXT("-MWCache=D:/cache -MWStart=\"Vivec, Arena\" -windowed"), Arg));
	TestEqual(TEXT("quoted start value"), Arg, FString(TEXT("Vivec, Arena")));
	TestTrue(TEXT("grid start"), MwStartArg(TEXT("-MWStart=-2,-9 -windowed"), Arg));
	TestEqual(TEXT("grid start value"), Arg, FString(TEXT("-2,-9")));
	TestFalse(TEXT("no start"), MwStartArg(TEXT("-MWCache=D:/cache -windowed"), Arg));

	const FMwTravelTarget Arena = MwTravelTargetFor(Index, TEXT("Vivec, Arena"));
	TestTrue(TEXT("arena is an interior"), Arena.Kind == EMwCellKind::Interior);
	TestEqual(TEXT("arena name as in the ESM"), Arena.Name, FString(TEXT("Vivec, Arena")));
	TestEqual(TEXT("arena file"), Arena.File, FString(TEXT("interior/vivec_arena.cell.json")));
	TestFalse(TEXT("arena: no position"), Arena.PosMw.IsSet());
	TestEqual(TEXT("arena map"), MwTravelMap(Arena), FString(MwInteriorMap));
	const FMwTravelTarget Room = MwTravelTargetFor(Index, TEXT("TEST ROOM"));
	TestTrue(TEXT("room starts at its entry door"), Room.PosMw.IsSet() && Room.PosMw.GetValue() == FVector(10.0, 20.0, 30.0));
	TestTrue(TEXT("room entry rotation"), Room.RotDeg.IsSet() && Room.RotDeg.GetValue() == FVector(0.0, 0.0, 90.0));

	const FMwTravelTarget Grid = MwTravelTargetFor(Index, TEXT("-2,-9"));
	TestTrue(TEXT("grid is an island cell"), Grid.Kind == EMwCellKind::Exterior);
	TestEqual(TEXT("grid"), Grid.Grid, FIntPoint(-2, -9));
	TestEqual(TEXT("grid map"), MwTravelMap(Grid), FString(MwExteriorMap));
	TestTrue(TEXT("x y form"), MwTravelTargetFor(Index, TEXT("-3 -9")).Grid == FIntPoint(-3, -9));
	TestTrue(TEXT("island name"), MwTravelTargetFor(Index, TEXT("seyda neen")).Kind == EMwCellKind::Exterior);

	const FMwTravelTarget Nowhere = MwTravelTargetFor(Index, TEXT("Nowhere"));
	TestTrue(TEXT("unknown name"), Nowhere.Kind == EMwCellKind::None);
	TestTrue(TEXT("grid outside the scene"), MwTravelTargetFor(Index, TEXT("999,999")).Kind == EMwCellKind::None);
	TestEqual(TEXT("unknown: no map"), MwTravelMap(Nowhere), FString());

	// The pawn without a position: the centre of the interior's bounds; on the island the cell centre above its land.
	const FBox Bounds(FVector(-1000, 200, -300), FVector(3000, 1200, 700));
	TestEqual(TEXT("interior start"), MwPawnStartInterior(Bounds), FVector(1000, 700, 200));
	const FVector Centre = MwCoords::ToUePosition(FVector(-1.5 * MwCoords::CellSize, -8.5 * MwCoords::CellSize, 0));
	TestEqual(TEXT("island start above the land"), MwPawnStartExterior(FIntPoint(-2, -9), 1234.0), FVector(Centre.X, Centre.Y, 1534.0));
	TestEqual(TEXT("island start, land unknown"), MwPawnStartExterior(FIntPoint(-2, -9), TOptional<double>()), FVector(Centre.X, Centre.Y, 2000.0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwInteriorFogTest, "MorrowindUE.World.InteriorFog", MW_TEST_FLAGS)

bool FMwInteriorFogTest::RunTest(const FString& Parameters)
{
	using namespace MwInteriorEnvironment;
	const double View = ViewDistanceMw * MwCoords::UnitsToCm;

	// OpenMW: density 0 is no fog at all.
	TestFalse(TEXT("density 0: no fog"), Fog(0.0).bEnabled);
	TestFalse(TEXT("negative density: no fog"), Fog(-0.5).bEnabled);
	TestEqual(TEXT("OpenMW without fog"), OpenMwFog(0.0, View * 2), 0.0);

	// Density 0.5: OpenMW fog starts at half the view distance and is full at the view distance.
	const FMwFogSettings Half = Fog(0.5);
	TestTrue(TEXT("density 0.5: fog"), Half.bEnabled);
	TestEqual(TEXT("start"), Half.StartCm, View * 0.5, 1e-6);
	TestEqual(TEXT("end"), Half.EndCm, View, 1e-6);
	TestEqual(TEXT("OpenMW at the start"), OpenMwFog(0.5, View * 0.5), 0.0, 1e-9);
	TestEqual(TEXT("OpenMW halfway"), OpenMwFog(0.5, View * 0.75), 0.5, 1e-9);
	TestEqual(TEXT("OpenMW at the end"), OpenMwFog(0.5, View), 1.0, 1e-9);
	TestEqual(TEXT("UE: clear up to the start"), FogOpacity(Half, View * 0.4), 0.0, 1e-9);
	TestEqual(TEXT("UE: no more fog past the end"), FogOpacity(Half, View * 3), FogOpacity(Half, View), 1e-9);

	// The exponential curve follows the linear ramp of OpenMW: RMS over the ramp below 0.09.
	for (const double Density : {0.1, 0.5, 1.0})
	{
		const FMwFogSettings Settings = Fog(Density);
		double Sum = 0.0;
		const int32 Steps = 200;
		for (int32 Step = 0; Step < Steps; ++Step)
		{
			const double D = Settings.StartCm + (Settings.EndCm - Settings.StartCm) * (Step + 0.5) / Steps;
			Sum += FMath::Square(FogOpacity(Settings, D) - OpenMwFog(Density, D));
		}
		TestTrue(FString::Printf(TEXT("density %.1f: RMS %.4f"), Density, FMath::Sqrt(Sum / Steps)), FMath::Sqrt(Sum / Steps) < 0.09);
	}

	// Vassamsi Grotto has 1.09: clamped to 1, fog from the camera on.
	const FMwFogSettings Over = Fog(1.09), One = Fog(1.0);
	TestEqual(TEXT("over 1: start at the camera"), Over.StartCm, 0.0);
	TestEqual(TEXT("over 1: as density 1"), Over.Density, One.Density);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwInteriorEnvironmentTest, "MorrowindUE.World.InteriorEnvironment", MW_TEST_FLAGS)

bool FMwInteriorEnvironmentTest::RunTest(const FString& Parameters)
{
	FMwTestWorld TestWorld;
	UWorld* World = TestWorld.World;
	// The look of the assertions below: the openmw look of runtime step 4. The switch is tested at the end.
	IConsoleVariable* LookVar = IConsoleManager::Get().FindConsoleVariable(TEXT("mw.Light.Look"));
	IConsoleVariable* FillVar = IConsoleManager::Get().FindConsoleVariable(TEXT("mw.Light.Look.Fill"));
	IConsoleVariable* ScaleVar = IConsoleManager::Get().FindConsoleVariable(TEXT("mw.Light.Look.FillScale"));
	if (!TestNotNull(TEXT("mw.Light.Look"), LookVar) || !TestNotNull(TEXT("mw.Light.Look.Fill"), FillVar)
		|| !TestNotNull(TEXT("mw.Light.Look.FillScale"), ScaleVar))
	{
		return false;
	}
	const IConsoleVariable::FSetContext SetBy;
	LookVar->Set(TEXT("0"), SetBy);
	ScaleVar->Set(TEXT("1"), SetBy);
	ASkyLight* Sky = World->SpawnActor<ASkyLight>();
	ADirectionalLight* Sun = World->SpawnActor<ADirectionalLight>();
	AExponentialHeightFog* FogActor = World->SpawnActor<AExponentialHeightFog>();
	APostProcessVolume* Volume = World->SpawnActor<APostProcessVolume>();
	Volume->bEnabled = false;
	for (AActor* Actor : TArray<AActor*>{Sky, Sun, FogActor})
	{
		Actor->GetRootComponent()->SetMobility(EComponentMobility::Movable);
	}

	FMwInteriorEnv Env;
	Env.Name = TEXT("Test Grotto");
	Env.Ambient = FLinearColor(0.2f, 0.4f, 0.6f);
	Env.Sunlight = FLinearColor(0.5f, 0.25f, 0.0f);
	Env.FogColor = FLinearColor(0.1f, 0.2f, 0.3f);
	Env.FogDensity = 0.5;
	Env.WaterHeight = 48.0;
	const FBox Bounds(FVector(-1000, -2000, -500), FVector(3000, 2000, 900));
	MwInteriorEnvironment::Apply(World, Env, Bounds);

	// Ambient: the uniform cube times the intensity gives the ambient colour.
	const USkyLightComponent* SkyC = Sky->GetLightComponent();
	const FLinearColor Ambient = FLinearColor(SkyC->GetLightColor()) * SkyC->Intensity * MwInteriorEnvironment::SkyCubeValue;
	TestEqual(TEXT("ambient red"), Ambient.R, 0.2f, 0.01f);
	TestEqual(TEXT("ambient blue"), Ambient.B, 0.6f, 0.01f);

	const UDirectionalLightComponent* SunC = Cast<UDirectionalLightComponent>(Sun->GetLightComponent());
	TestEqual(TEXT("sun colour"), FLinearColor(SunC->GetLightColor()).R, 0.5f, 0.01f);
	TestEqual(TEXT("sun from above"), SunC->GetDirection().Z, -1.0, 1e-4);
	TestFalse(TEXT("sun without shadows"), SunC->CastShadows);

	const UExponentialHeightFogComponent* FogC = FogActor->GetComponent();
	const FMwFogSettings Expected = MwInteriorEnvironment::Fog(0.5);
	TestEqual(TEXT("fog density"), FogC->FogDensity, float(Expected.Density), 1e-4f);
	TestEqual(TEXT("fog start"), FogC->StartDistance, float(Expected.StartCm), 0.01f);
	TestEqual(TEXT("fog end"), FogC->EndDistance, float(Expected.EndCm), 0.01f);
	TestEqual(TEXT("fog uniform in height"), FogC->FogHeightFalloff, 0.f);
	TestEqual(TEXT("fog colour"), FogC->FogInscatteringLuminance.G, 0.2f, 1e-4f);

	// Water: a plane at the water height, the bounds plus 2000 cm, the interior water material.
	AStaticMeshActor* Water = nullptr;
	for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
	{
		Water = *It;
	}
	if (TestNotNull(TEXT("water plane"), Water))
	{
		const UStaticMeshComponent* Plane = Water->GetStaticMeshComponent();
		TestEqual(TEXT("water height"), Water->GetActorLocation().Z, 48.0 * MwCoords::UnitsToCm, 1e-3);
		TestEqual(TEXT("water centre x"), Water->GetActorLocation().X, 1000.0, 1e-3);
		TestEqual(TEXT("water centre y"), Water->GetActorLocation().Y, 0.0, 1e-3);
		const FBox PlaneBox = Plane->Bounds.GetBox();
		TestEqual(TEXT("water size x"), PlaneBox.GetSize().X, 6000.0, 1.0);
		TestEqual(TEXT("water size y"), PlaneBox.GetSize().Y, 6000.0, 1.0);
		TestTrue(TEXT("water material"), Plane->GetMaterial(0) && Plane->GetMaterial(0)->GetName() == TEXT("M_InteriorWater"));
		TestTrue(TEXT("water without collision"), Plane->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
	}

	// Idempotent Apply: second call should not create duplicates.
	MwInteriorEnvironment::Apply(World, Env, Bounds);
	int32 WaterPlanes = 0;
	for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
	{
		WaterPlanes++;
	}
	TestEqual(TEXT("water plane count after second apply"), WaterPlanes, 1);
	int32 LookVolumes = 0;
	for (TActorIterator<APostProcessVolume> It(World); It; ++It)
	{
		if (*It != Volume)
		{
			LookVolumes++;
		}
	}
	TestEqual(TEXT("look volume count after second apply"), LookVolumes, 1);

	// Under water the post process goes on, above it off.
	MwInteriorEnvironment::SetUnderwater(World, true);
	TestTrue(TEXT("under water"), Volume->bEnabled);
	MwInteriorEnvironment::SetUnderwater(World, false);
	TestFalse(TEXT("above water"), Volume->bEnabled);

	// The look of the interior: an unbound volume without Lumen GI and with exposure 1, which the water leaves alone.
	APostProcessVolume* Look = nullptr;
	for (TActorIterator<APostProcessVolume> It(World); It; ++It)
	{
		Look = *It != Volume ? *It : Look;
	}
	if (TestNotNull(TEXT("look volume"), Look))
	{
		TestTrue(TEXT("look unbound and on"), Look->bUnbound && Look->bEnabled);
		TestTrue(TEXT("no Lumen GI"), Look->Settings.bOverride_DynamicGlobalIlluminationMethod
			&& Look->Settings.DynamicGlobalIlluminationMethod == EDynamicGlobalIlluminationMethod::None);
		TestTrue(TEXT("manual exposure 1"), Look->Settings.bOverride_AutoExposureMethod && Look->Settings.AutoExposureMethod == AEM_Manual
			&& Look->Settings.bOverride_AutoExposureApplyPhysicalCameraExposure && !Look->Settings.AutoExposureApplyPhysicalCameraExposure
			&& Look->Settings.bOverride_AutoExposureBias && Look->Settings.AutoExposureBias == 0.f);
		MwInteriorEnvironment::SetUnderwater(World, true);
		TestTrue(TEXT("look stays on under water"), Look->bEnabled);
		MwInteriorEnvironment::SetUnderwater(World, false);
		TestTrue(TEXT("look stays on above water"), Look->bEnabled);
	}

	// A cell without water and fog: no plane, no fog.
	Env.WaterHeight.Reset();
	Env.FogDensity = 0.0;
	MwInteriorEnvironment::Apply(World, Env, Bounds);
	TestEqual(TEXT("no fog"), FogC->FogDensity, 0.f);
	int32 Planes = 0;
	for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
	{
		Planes += IsValid(*It) ? 1 : 0;
	}
	TestEqual(TEXT("no water"), Planes, 0);

	// The switch mw.Light.Look: 1 turns Lumen GI on in the same volume and gives the cell ambient a fill that Lumen
	// does not occlude; the ambient colour of the cell stays the same.
	LookVar->Set(TEXT("1"), SetBy);
	MwInteriorEnvironment::Apply(World, Env, Bounds);
	APostProcessVolume* Unreal = nullptr;
	for (TActorIterator<APostProcessVolume> It(World); It; ++It)
	{
		Unreal = *It != Volume ? *It : Unreal;
	}
	if (TestNotNull(TEXT("the look of the unreal interior"), Unreal))
	{
		TestTrue(TEXT("Lumen GI"), Unreal->Settings.bOverride_DynamicGlobalIlluminationMethod
			&& Unreal->Settings.DynamicGlobalIlluminationMethod == EDynamicGlobalIlluminationMethod::Lumen);
		// Fill 1 (the default): the ambient cubemap carries the ambient, its colour is the ambient of the cell.
		TestTrue(TEXT("ambient cubemap fill"), Unreal->Settings.AmbientCubemap != nullptr
			&& Unreal->Settings.bOverride_AmbientCubemapIntensity && Unreal->Settings.bOverride_AmbientCubemapTint);
		if (Unreal->Settings.AmbientCubemap)
		{
			const FLinearColor Radiance = Unreal->Settings.AmbientCubemapTint * Unreal->Settings.AmbientCubemapIntensity
				* float(MwInteriorEnvironment::SkyCubeValue);
			TestEqual(TEXT("the fill is the cell ambient"), Radiance.R, Env.Ambient.R, 0.01f);
			TestEqual(TEXT("fill blue"), Radiance.B, Env.Ambient.B, 0.01f);
		}
		TestEqual(TEXT("the sky light stays the ambient"), Sky->GetLightComponent()->Intensity, float(1.0 / MwInteriorEnvironment::SkyCubeValue), 1e-3f);
	}
	// Fill 2: a shadowless point light at the middle of the cell, pi so that a surface facing it reads as the ambient.
	FillVar->Set(TEXT("2"), SetBy);
	MwInteriorEnvironment::Apply(World, Env, Bounds);
	APointLight* Fill = nullptr;
	for (TActorIterator<APointLight> It(World); It; ++It)
	{
		Fill = *It;
	}
	if (TestNotNull(TEXT("the fill light of fill 2"), Fill))
	{
		TestFalse(TEXT("the fill casts no shadows"), Fill->PointLightComponent->CastShadows);
		TestEqual(TEXT("the fill is pi"), Fill->PointLightComponent->Intensity, float(UE_PI), 1e-3f);
		TestEqual(TEXT("the fill is at the middle of the cell"), Fill->GetActorLocation().X, 1000.0, 1.0);
		TestEqual(TEXT("the fill colour is the ambient"), FLinearColor(Fill->PointLightComponent->GetLightColor()).B, Env.Ambient.B, 0.01f);
	}
	// MegaLights in interiors (runtime step 16): the unreal look turns the engine's switch on, so the shadow policy
	// takes every light of the cell; mw.Light.InteriorMegaLights 0 keeps the nearest mw.Light.MaxShadowed, and the
	// openmw look never turns it on. Value and priority of the engine's variable come back as they were.
	IConsoleVariable* MegaVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MegaLights.EnableForProject"));
	IConsoleVariable* InteriorMegaVar = IConsoleManager::Get().FindConsoleVariable(TEXT("mw.Light.InteriorMegaLights"));
	if (TestNotNull(TEXT("r.MegaLights.EnableForProject"), MegaVar) && TestNotNull(TEXT("mw.Light.InteriorMegaLights"), InteriorMegaVar))
	{
		const int32 SavedMega = MegaVar->GetInt();
		const EConsoleVariableFlags SavedMegaFlags = MegaVar->GetFlags();
		const int32 SavedInteriorMega = InteriorMegaVar->GetInt();
		TestEqual(TEXT("mw.Light.InteriorMegaLights default"), SavedInteriorMega, 1);
		MegaVar->Set(0, ECVF_SetByCode);
		MwInteriorEnvironment::Apply(World, Env, Bounds);
		TestEqual(TEXT("the unreal interior turns MegaLights on"), MegaVar->GetInt(), 1);
		InteriorMegaVar->Set(TEXT("0"), SetBy);
		MwInteriorEnvironment::Apply(World, Env, Bounds);
		TestEqual(TEXT("mw.Light.InteriorMegaLights 0 keeps the nearest lights"), MegaVar->GetInt(), 0);
		InteriorMegaVar->Set(TEXT("1"), SetBy);
		LookVar->Set(TEXT("0"), SetBy);
		MwInteriorEnvironment::Apply(World, Env, Bounds);
		TestEqual(TEXT("the openmw look leaves MegaLights off"), MegaVar->GetInt(), 0);
		MegaVar->Set(SavedMega, ECVF_SetByCode);
		MegaVar->SetFlags(SavedMegaFlags);
		InteriorMegaVar->Set(*FString::FromInt(SavedInteriorMega), SetBy);
	}
	// Back to the openmw look: the volume of the next Apply has no Lumen GI again.
	LookVar->Set(TEXT("0"), SetBy);
	FillVar->Set(TEXT("1"), SetBy);
	MwInteriorEnvironment::Apply(World, Env, Bounds);
	APostProcessVolume* Back = nullptr;
	for (TActorIterator<APostProcessVolume> It(World); It; ++It)
	{
		Back = *It != Volume ? *It : Back;
	}
	if (TestNotNull(TEXT("the look after the switch back"), Back))
	{
		TestTrue(TEXT("no Lumen GI again"), Back->Settings.DynamicGlobalIlluminationMethod == EDynamicGlobalIlluminationMethod::None);
	}
	int32 Fills = 0;
	for (TActorIterator<APointLight> It(World); It; ++It)
	{
		++Fills;
	}
	TestEqual(TEXT("no fill light of the openmw look"), Fills, 0);
	return true;
}
