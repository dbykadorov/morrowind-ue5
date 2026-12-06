#include "World/MwSky.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Build/MwMeshBuilder.h"
#include "Build/MwTextureBuilder.h"
#include "Camera/PlayerCameraManager.h"
#include "Data/MwCachePaths.h"
#include "Data/MwDataFiles.h"
#include "Data/MwGlb.h"
#include "Data/MwNif.h"
#include "Data/MwTextureSource.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Components/VolumetricCloudComponent.h"
#include "Data/MwCoords.h"
#include "Data/MwRing.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "Engine/TextureCube.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Game/MwGameInstance.h"
#include "HAL/IConsoleManager.h"
#include "MwLog.h"
#include "World/MwInteriorEnvironment.h"
#include "World/MwSound.h"
#include "World/MwClouds.h"
#include "World/MwGfx.h"

namespace
{
	// The uniform cube of the interior map's sky light: its value times the intensity is the ambient radiance.
	const TCHAR* SkyCubePath = TEXT("/Engine/EngineResources/GrayLightTextureCube.GrayLightTextureCube");
	// Least squares fit of 1 - exp(-C t) to t on [0, 1] (the fog of interiors).
	constexpr double SkyFogFit = 1.628;
	// Runtime step 35 P3b: the height fog of the ring can stop before it is opaque, so the distant land of P3a shows
	// through it as haze.
	static TAutoConsoleVariable<float> GMwSkyFogMaxOpacity(TEXT("mw.sky.fog_max_opacity"), 1.f,
		TEXT("The highest opacity of the height fog: 1 hides everything beyond the ring of cells, less lets the "
			"distant land show through as haze (runtime step 35 P3b)"));

	const TCHAR* SkyMaterialPath = TEXT("/Game/World/Materials/M_MW_Sky.M_MW_Sky");
	const TCHAR* CloudFogMaterialPath = TEXT("/Game/World/Materials/M_MW_SkyCloudFog.M_MW_SkyCloudFog");
	const TCHAR* SkyDomeMaterialPath = TEXT("/Game/World/Materials/M_MW_SkyDome.M_MW_SkyDome");
	// The opaque dome of the remaster lies this many times farther than the translucent one: beyond the clouds, whose
	// tracing stops at the depth of the scene.
	constexpr double OpaqueDomeScale = 40.0;
	// The sky is drawn behind the world: far beyond the ring of loaded cells, sorted by these priorities (all below
	// the 0 of the world's translucent surfaces). Seen from its centre a dome looks the same at any size.
	constexpr double SkyDomeRadiusCm = 600000.0;
	constexpr double SkyBodyDistanceCm = 500000.0;
	constexpr int32 SkySortAtmosphere = -100;
	constexpr int32 SkySortStars = -90;
	constexpr int32 SkySortSun = -80;
	constexpr int32 SkySortMasser = -71;
	constexpr int32 SkySortSecunda = -70;
	constexpr int32 SkySortClouds = -60;
	constexpr int32 SkySortNextClouds = -59;

	// A transform of a NIF node: v' = R v * Scale + T, R row-major.
	struct FSkyNifTransform
	{
		float R[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
		FVector3f T = FVector3f::ZeroVector;
		float S = 1.f;

		FVector3f Apply(const FVector3f& V) const
		{
			return FVector3f(R[0] * V.X + R[1] * V.Y + R[2] * V.Z, R[3] * V.X + R[4] * V.Y + R[5] * V.Z, R[6] * V.X + R[7] * V.Y + R[8] * V.Z) * S + T;
		}

		FSkyNifTransform Then(const FMwNifBlock& Child) const
		{
			FSkyNifTransform Out;
			for (int32 Row = 0; Row < 3; ++Row)
			{
				for (int32 Col = 0; Col < 3; ++Col)
				{
					Out.R[Row * 3 + Col] = R[Row * 3] * Child.Rotation[Col] + R[Row * 3 + 1] * Child.Rotation[3 + Col] + R[Row * 3 + 2] * Child.Rotation[6 + Col];
				}
			}
			Out.T = Apply(Child.Translation);
			Out.S = S * Child.Scale;
			return Out;
		}
	};

	// A shape of a NIF with the transforms of its nodes, and the file of its base texture.
	struct FSkyShape
	{
		const FMwNifBlock* Data = nullptr;
		FSkyNifTransform Transform;
		FString Texture;
	};

	void SkyCollectShapes(const FMwNif& Nif, int32 Index, const FSkyNifTransform& Parent, TArray<FSkyShape>& Out)
	{
		if (!Nif.Blocks.IsValidIndex(Index))
		{
			return;
		}
		const FMwNifBlock& Block = Nif.Blocks[Index];
		const FSkyNifTransform Here = Parent.Then(Block);
		if (Nif.Blocks.IsValidIndex(Block.Data) && Nif.Blocks[Block.Data].Triangles.Num() > 0)
		{
			FSkyShape& Shape = Out.AddDefaulted_GetRef();
			Shape.Data = &Nif.Blocks[Block.Data];
			Shape.Transform = Here;
			for (const int32 Property : Block.Properties)
			{
				if (Nif.Blocks.IsValidIndex(Property) && Nif.Blocks.IsValidIndex(Nif.Blocks[Property].BaseTexture))
				{
					Shape.Texture = Nif.Blocks[Nif.Blocks[Property].BaseTexture].FileName;
				}
			}
		}
		for (const int32 Child : Block.Children)
		{
			SkyCollectShapes(Nif, Child, Here, Out);
		}
	}

	FVector SkyDirection(const FVector& Mw)
	{
		return MwCoords::ToUePosition(Mw).GetSafeNormal();
	}

	template <typename T>
	T* SkyFirst(UWorld* World)
	{
		TActorIterator<T> It(World);
		return It ? *It : nullptr;
	}

	FLinearColor SkyColor(const FVector& C)
	{
		return FLinearColor(float(C.X), float(C.Y), float(C.Z));
	}
}

AMwSky::AMwSky()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

FVector AMwSky::LightDirection(const MwWeather::FSun& Sun)
{
	return -MwCoords::ToUePosition(Sun.Position).GetSafeNormal();
}

FQuat AMwSky::QuadRotation(const FVector& AxisXMw, const FVector& AxisYMw)
{
	const FVector X = SkyDirection(AxisXMw);
	const FVector Y = -SkyDirection(AxisYMw);
	return FQuat(FMatrix(X, Y, FVector::CrossProduct(X, Y), FVector::ZeroVector));
}

int32 AMwSky::NumParts() const
{
	return DomeMeshes.Num() + Textures.Num() + (QuadMesh ? 1 : 0);
}

UTexture2D* AMwSky::Texture(const FString& Name)
{
	if (Name.IsEmpty())
	{
		return nullptr;
	}
	const FString Key = Name.ToLower();
	if (const TObjectPtr<UTexture2D>* Found = Textures.Find(Key))
	{
		return *Found;
	}
	UTexture2D* Built = nullptr;
	const UMwGameInstance* Instance = Cast<UMwGameInstance>(GetWorld()->GetGameInstance());
	FMwLoadedTexture Loaded;
	FString Error;
	if (!Instance || !Instance->DataFiles.IsValid())
	{
		Error = TEXT("no Data Files");
	}
	else if (MwLoadTexture(*Instance->DataFiles, Name, Loaded, Error))
	{
		Built = Loaded.Format != PF_Unknown ? FMwTextureBuilder::BuildCompressed(Loaded.Format, Loaded.Blocks, TEXT("sky/") + Key)
			: FMwTextureBuilder::Build(Loaded.Image, TEXT("sky/") + Key);
	}
	if (!Built)
	{
		UE_LOG(LogMw, Warning, TEXT("sky: texture %s not loaded: %s"), *Name, *Error);
	}
	Textures.Add(Key, Built);
	return Built;
}

UMaterialInstanceDynamic* AMwSky::Material(UStaticMeshComponent* Part, int32 Section) const
{
	return Part ? Cast<UMaterialInstanceDynamic>(Part->GetMaterial(Section)) : nullptr;
}

void AMwSky::SetBodiesCloudFog(bool bOn)
{
	UMaterialInterface* Parent = bOn ? CloudFogMaterial.Get() : SkyMaterial.Get();
	if (!Parent || bOn == bBodiesCloudFog)
	{
		return;
	}
	bBodiesCloudFog = bOn;
	for (UStaticMeshComponent* Part : {Stars.Get(), SunQuad.Get(), MasserQuad.Get(), SecundaQuad.Get()})
	{
		if (!Part)
		{
			continue;
		}
		for (int32 Section = 0; Section < Part->GetNumMaterials(); ++Section)
		{
			UMaterialInstanceDynamic* Old = Material(Part, Section);
			UMaterialInstanceDynamic* New = UMaterialInstanceDynamic::Create(Parent, this);
			if (Old)
			{
				New->CopyParameterOverrides(Old);
			}
			Part->SetMaterial(Section, New);
		}
	}
	UE_LOG(LogMw, Display, TEXT("sky: the sun, the moons and the stars %s the clouds"), bOn ? TEXT("go behind") : TEXT("no longer go behind"));
}

UStaticMeshComponent* AMwSky::AddPart(UStaticMesh* Mesh, int32 Sections, int32 SortPriority)
{
	UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(this);
	Part->SetMobility(EComponentMobility::Movable);
	Part->SetupAttachment(RootComponent);
	Part->SetStaticMesh(Mesh);
	Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Part->SetCastShadow(false);
	Part->bAffectDistanceFieldLighting = false;
	Part->bAffectDynamicIndirectLighting = false;
	Part->SetTranslucentSortPriority(SortPriority);
	Part->RegisterComponent();
	for (int32 Section = 0; Section < Sections; ++Section)
	{
		Part->CreateDynamicMaterialInstance(Section, SkyMaterial);
	}
	return Part;
}

UStaticMeshComponent* AMwSky::AddDome(const FMwDataFiles& Files, const TCHAR* NifName, MwSkyRules::EMesh Kind, double RadiusCm, int32 SortPriority,
	TArray<FString>& OutTextures)
{
	TArray<uint8> Bytes;
	FMwNif Nif;
	FString Error;
	if (!Files.Read(NifName, Bytes) || !MwParseNif(Bytes, Nif, Error))
	{
		UE_LOG(LogMw, Warning, TEXT("sky: %s not read: %s"), NifName, Error.IsEmpty() ? TEXT("no such file") : *Error);
		return nullptr;
	}
	TArray<FSkyShape> Shapes;
	for (const int32 Root : Nif.Roots)
	{
		SkyCollectShapes(Nif, Root, FSkyNifTransform(), Shapes);
	}
	double Radius = 0.0;
	for (const FSkyShape& Shape : Shapes)
	{
		for (const FVector3f& V : Shape.Data->Vertices)
		{
			Radius = FMath::Max(Radius, double(Shape.Transform.Apply(V).Size()));
		}
	}
	if (Shapes.Num() == 0 || Radius <= 0.0)
	{
		UE_LOG(LogMw, Warning, TEXT("sky: %s has no shapes"), NifName);
		return nullptr;
	}
	FMwGlbMesh Mesh;
	int32 Vertices = 0;
	for (int32 I = 0; I < Shapes.Num(); ++I)
	{
		const FMwNifBlock& Data = *Shapes[I].Data;
		FMwGlbSection& Section = Mesh.Sections.AddDefaulted_GetRef();
		Section.Slot = FName(*FString::Printf(TEXT("sky%d"), I));
		for (int32 V = 0; V < Data.Vertices.Num(); ++V)
		{
			// Morrowind axes to Unreal axes (Y mirrored), sized to the dome radius.
			const FVector3f P = Shapes[I].Transform.Apply(Data.Vertices[V]) * float(RadiusCm / Radius);
			Section.Positions.Add(FVector3f(P.X, -P.Y, P.Z));
			Section.Normals.Add(FVector3f::UpVector);
			Section.UVs.Add(Data.Uvs.IsValidIndex(V) ? Data.Uvs[V] : FVector2f::ZeroVector);
			const TOptional<double> Red = Data.Colors.IsValidIndex(V) ? TOptional<double>(Data.Colors[V].X) : TOptional<double>();
			Section.Colors.Add(FVector4f(1.f, 1.f, 1.f, float(MwSkyRules::VertexAlpha(Kind, V, Red))));
		}
		for (const uint16 Index : Data.Triangles)
		{
			Section.Indices.Add(Index);
		}
		Vertices += Data.Vertices.Num();
		OutTextures.Add(Shapes[I].Texture);
	}
	UStaticMesh* Built = FMwMeshBuilder::Build(GetWorld(), Mesh, EMwMeshCollision::None, Error);
	if (!Built)
	{
		UE_LOG(LogMw, Warning, TEXT("sky: %s not built: %s"), NifName, *Error);
		return nullptr;
	}
	DomeMeshes.Add(Built);
	UE_LOG(LogMw, Display, TEXT("sky mesh %s shapes=%d vertices=%d triangles=%d radius=%.1f"), NifName, Shapes.Num(), Vertices, Mesh.NumTriangles(), Radius);
	return AddPart(Built, Shapes.Num(), SortPriority);
}

UStaticMesh* MwBuildUnitQuadMesh(UWorld* World, const FString& SlotName)
{
	// OpenMW's textured quad: a unit square in the XY plane; local Y mirrored (see QuadRotation). The sky quads
	// and the particle quads (World/MwParticles.cpp) share it.
	FMwGlbMesh Mesh;
	FMwGlbSection& Section = Mesh.Sections.AddDefaulted_GetRef();
	Section.Slot = FName(SlotName);
	const FVector2f Corners[4] = {{-0.5f, -0.5f}, {-0.5f, 0.5f}, {0.5f, 0.5f}, {0.5f, -0.5f}};
	const FVector2f CornerUvs[4] = {{0.f, 1.f}, {0.f, 0.f}, {1.f, 0.f}, {1.f, 1.f}};
	for (int32 I = 0; I < 4; ++I)
	{
		Section.Positions.Add(FVector3f(Corners[I].X, -Corners[I].Y, 0.f));
		Section.Normals.Add(FVector3f::UpVector);
		Section.UVs.Add(CornerUvs[I]);
		Section.Colors.Add(FVector4f(1.f, 1.f, 1.f, 1.f));
	}
	Section.Indices = {0, 1, 2, 0, 2, 3};
	FString Error;
	UStaticMesh* Built = FMwMeshBuilder::Build(World, Mesh, EMwMeshCollision::None, Error);
	if (!Built)
	{
		UE_LOG(LogMw, Warning, TEXT("quad not built: %s"), *Error);
	}
	return Built;
}

UStaticMeshComponent* AMwSky::AddQuad(int32 SortPriority)
{
	if (!QuadMesh)
	{
		QuadMesh = MwBuildUnitQuadMesh(GetWorld(), TEXT("sky0"));
		if (!QuadMesh)
		{
			return nullptr;
		}
	}
	return AddPart(QuadMesh, 1, SortPriority);
}

void AMwSky::BuildSky()
{
	UMwGameInstance* Instance = Cast<UMwGameInstance>(GetWorld()->GetGameInstance());
	const FMwCachePaths Paths = FMwCachePaths::FromCommandLine(FCommandLine::Get());
	SkyMaterial = LoadObject<UMaterialInterface>(nullptr, SkyMaterialPath);
	CloudFogMaterial = LoadObject<UMaterialInterface>(nullptr, CloudFogMaterialPath);
	if (!Instance || !Instance->EnsureDataFiles(Paths.DataDirs, Paths.Archives) || !SkyMaterial)
	{
		UE_LOG(LogMw, Warning, TEXT("sky: not built (%s)"), SkyMaterial ? TEXT("no Data Files") : TEXT("no material M_MW_Sky"));
		return;
	}
	const FMwDataFiles& Files = *Instance->DataFiles;
	TArray<FString> Unused, StarTextures;
	Atmosphere = AddDome(Files, TEXT("meshes/sky_atmosphere.nif"), MwSkyRules::EMesh::Atmosphere, SkyDomeRadiusCm, SkySortAtmosphere, Unused);
	if (Atmosphere)
	{
		if (UMaterialInterface* DomeMaterial = LoadObject<UMaterialInterface>(nullptr, SkyDomeMaterialPath))
		{
			OpaqueDome = AddPart(Atmosphere->GetStaticMesh(), 0, 0);
			OpaqueDome->CreateDynamicMaterialInstance(0, DomeMaterial);
			OpaqueDome->SetRelativeScale3D(FVector(OpaqueDomeScale));
			OpaqueDome->SetVisibility(false);
		}
		else
		{
			UE_LOG(LogMw, Warning, TEXT("sky: no material %s"), SkyDomeMaterialPath);
		}
	}
	Stars = AddDome(Files, TEXT("meshes/sky_night_01.nif"), MwSkyRules::EMesh::Stars, SkyDomeRadiusCm * 0.98, SkySortStars, StarTextures);
	Clouds = AddDome(Files, TEXT("meshes/sky_clouds_01.nif"), MwSkyRules::EMesh::Clouds, SkyDomeRadiusCm * 0.9, SkySortClouds, Unused);
	NextClouds = AddDome(Files, TEXT("meshes/sky_clouds_01.nif"), MwSkyRules::EMesh::Clouds, SkyDomeRadiusCm * 0.9, SkySortNextClouds, Unused);
	SunQuad = AddQuad(SkySortSun);
	MasserQuad = AddQuad(SkySortMasser);
	SecundaQuad = AddQuad(SkySortSecunda);
	if (UMaterialInstanceDynamic* M = Material(Atmosphere))
	{
		M->SetScalarParameterValue(TEXT("UseVertexAlpha"), 1.f);
	}
	for (int32 Section = 0; Stars && Section < StarTextures.Num(); ++Section)
	{
		if (UMaterialInstanceDynamic* M = Material(Stars, Section))
		{
			M->SetScalarParameterValue(TEXT("UseVertexAlpha"), 1.f);
			if (UTexture2D* T = Texture(StarTextures[Section]))
			{
				M->SetTextureParameterValue(TEXT("BaseTexture"), T);
				M->SetScalarParameterValue(TEXT("UseTexture"), 1.f);
				M->SetScalarParameterValue(TEXT("UseTextureAlpha"), 1.f);
			}
		}
	}
	for (UStaticMeshComponent* Layer : {Clouds.Get(), NextClouds.Get()})
	{
		if (UMaterialInstanceDynamic* M = Material(Layer))
		{
			M->SetScalarParameterValue(TEXT("UseVertexAlpha"), 1.f);
			M->SetScalarParameterValue(TEXT("UseTexture"), 1.f);
			M->SetScalarParameterValue(TEXT("UseTextureAlpha"), 1.f);
		}
	}
	if (UMaterialInstanceDynamic* M = Material(SunQuad))
	{
		M->SetTextureParameterValue(TEXT("BaseTexture"), Texture(TEXT("tx_sun_05.dds")));
		M->SetScalarParameterValue(TEXT("UseTexture"), 1.f);
		M->SetScalarParameterValue(TEXT("UseTextureAlpha"), 1.f);
	}
	for (UStaticMeshComponent* Moon : {MasserQuad.Get(), SecundaQuad.Get()})
	{
		if (UMaterialInstanceDynamic* M = Material(Moon))
		{
			M->SetTextureParameterValue(TEXT("MaskTexture"), Texture(MwSkyRules::MoonCircleTexture(Moon == MasserQuad ? TEXT("Masser") : TEXT("Secunda"))));
			M->SetScalarParameterValue(TEXT("UseTexture"), 1.f);
			M->SetScalarParameterValue(TEXT("UseMaskAlpha"), 1.f);
		}
	}
	UE_LOG(LogMw, Display, TEXT("sky built atmosphere=%d stars=%d clouds=%d sun=%d moons=%d textures=%d"), Atmosphere ? 1 : 0, Stars ? 1 : 0,
		Clouds && NextClouds ? 1 : 0, SunQuad ? 1 : 0, MasserQuad && SecundaQuad ? 2 : 0, Textures.Num());
}

FMwFogSettings AMwSky::Fog(double FogDepth, double ViewCm)
{
	FMwFogSettings Settings;
	if (FogDepth <= 0.0 || ViewCm <= 0.0)
	{
		return Settings;
	}
	Settings.bEnabled = true;
	Settings.StartCm = ViewCm * (1.0 - FMath::Min(FogDepth, 1.0));
	Settings.EndCm = ViewCm;
	Settings.Density = 1000.0 * SkyFogFit / (FMath::Square(UE_LN2) * (Settings.EndCm - Settings.StartCm));
	return Settings;
}

void AMwSky::BeginPlay()
{
	Super::BeginPlay();
	UWorld* World = GetWorld();
	// The Unreal sky goes: the light and the colours come from the weather tables.
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (It->FindComponentByClass<USkyAtmosphereComponent>() || It->FindComponentByClass<UVolumetricCloudComponent>())
		{
			It->Destroy();
		}
	}
	if (ASkyLight* Sky = SkyFirst<ASkyLight>(World))
	{
		USkyLightComponent* Light = Sky->GetLightComponent();
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetRealTimeCapture(false);
		Light->SourceType = SLS_SpecifiedCubemap;
		Light->SetCubemap(LoadObject<UTextureCube>(nullptr, SkyCubePath));
		if (!Light->Cubemap)
		{
			UE_LOG(LogMw, Warning, TEXT("sky: no cube %s, the ambient light is not set"), SkyCubePath);
		}
	}
	else
	{
		UE_LOG(LogMw, Warning, TEXT("sky: the map has no sky light"));
	}
	if (ADirectionalLight* Sun = SkyFirst<ADirectionalLight>(World))
	{
		Sun->GetLightComponent()->SetMobility(EComponentMobility::Movable);
		if (UDirectionalLightComponent* Light = Cast<UDirectionalLightComponent>(Sun->GetLightComponent()))
		{
			Light->SetAtmosphereSunLight(false);
		}
	}
	else
	{
		UE_LOG(LogMw, Warning, TEXT("sky: the map has no directional light"));
	}
	{
		// As in interiors: no bounce light (OpenMW has none; the sky light is the plain ambient) and exposure fixed
		// at 1, so the colours of the tables reach the screen as OpenMW draws them.
		APostProcessVolume* Volume = World->SpawnActor<APostProcessVolume>();
		Volume->bUnbound = true;
		Volume->Priority = -1.f;
		FPostProcessSettings& Look = Volume->Settings;
		Look.bOverride_DynamicGlobalIlluminationMethod = true;
		Look.DynamicGlobalIlluminationMethod = EDynamicGlobalIlluminationMethod::None;
		Look.bOverride_AutoExposureMethod = true;
		Look.AutoExposureMethod = AEM_Manual;
		Look.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
		Look.AutoExposureApplyPhysicalCameraExposure = false;
		Look.bOverride_AutoExposureBias = true;
		Look.AutoExposureBias = 0.f;
		PostProcess = Volume;
		ApplyMotionBlur(MwGfx::Current());
	}
	BuildSky();
	Apply(0.f);
}

void AMwSky::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Apply(DeltaSeconds);
}

void AMwSky::Apply(float DeltaSeconds)
{
	UWorld* World = GetWorld();
	const UMwGameInstance* Instance = World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
	if (!Instance || !Instance->Environment.bReady)
	{
		return;
	}
	const FMwEnvironment& Env = Instance->Environment;
	MwWeather::FResult Result = Env.Result();
	const MwWeather::FSun Sun = Env.Sun();
	const MwGfx::FSettings Gfx = MwGfx::Current();
	if (const UMwSoundSubsystem* Sounds = Instance->GetSubsystem<UMwSoundSubsystem>())
	{
		const FVector Flash(Sounds->GetThunderFlash());
		Result.Fog += Flash;
		Result.Ambient += Flash;
		Result.Sun += Flash;
	}
	// The volumetric clouds of the remaster (runtime step 32 portion 0): the actor is made once and stays, so the
	// mw.gfx.clouds cvar can flip the effect at run time in the same process. Classic never spawns it.
	if (CloudsActor == nullptr)
	{
		if (Gfx.bVolumetricClouds)
		{
			CloudsActor = GetWorld()->SpawnActor<AMwClouds>(GetActorLocation(), FRotator::ZeroRotator);
			UE_LOG(LogMw, Display, TEXT("clouds: actor spawned at the sky"));
		}
	}
	else
	{
		CloudsActor->SetActive(Gfx.bVolumetricClouds);
		if (Gfx.bVolumetricClouds)
		{
			const FVector Towards = Sun.Position.GetSafeNormal();
			const double ElevationDeg = Sun.bNight ? -90.0 : FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(Towards.Z, -1.0, 1.0)));
			CloudsActor->Update(MwSkyLook::StateOf(Env.Times, Env.Weather, Env.Time.Hour), SkyColor(Result.Fog), SkyColor(Result.Sun),
				ElevationDeg, DeltaSeconds);
		}
	}
	const FMwSkyLook WeatherLook = MwSkyLook::StateOf(Env.Times, Env.Weather, Env.Time.Hour);
	ApplyLights(Result, Sun, Gfx, WeatherLook);
	ApplySky(Env, Result, Sun, DeltaSeconds, Gfx);
}

void AMwSky::PlaceBody(UStaticMeshComponent* Part, const FVector& DirectionMw, const FVector& AxisXMw, const FVector& AxisYMw, double Size)
{
	Part->SetWorldLocationAndRotation(GetActorLocation() + SkyDirection(DirectionMw) * SkyBodyDistanceCm, QuadRotation(AxisXMw, AxisYMw));
	Part->SetWorldScale3D(FVector(Size / MwSkyRules::BodyDistance * SkyBodyDistanceCm));
}

void AMwSky::ApplySky(const FMwEnvironment& Env, const MwWeather::FResult& Result, const MwWeather::FSun& Sun, float DeltaSeconds, const MwGfx::FSettings& Gfx)
{
	// The sky stays around the camera.
	if (const APlayerController* PC = GetWorld()->GetFirstPlayerController(); PC && PC->PlayerCameraManager)
	{
		SetActorLocation(PC->PlayerCameraManager->GetCameraLocation());
	}
	if (UMaterialInstanceDynamic* M = Material(Atmosphere))
	{
		M->SetVectorParameterValue(TEXT("Color"), SkyColor(Result.Sky));
	}
	// The clouds are composed before translucency: with them on, the sky is the opaque dome behind them.
	if (OpaqueDome)
	{
		Atmosphere->SetVisibility(!Gfx.bVolumetricClouds);
		OpaqueDome->SetVisibility(Gfx.bVolumetricClouds);
		if (Gfx.bVolumetricClouds)
		{
			if (UMaterialInstanceDynamic* M = Cast<UMaterialInstanceDynamic>(OpaqueDome->GetMaterial(0)))
			{
				M->SetVectorParameterValue(TEXT("Color"), SkyColor(Result.Sky));
				M->SetVectorParameterValue(TEXT("HorizonColor"), SkyColor(Result.Fog));
			}
		}
	}
	SetBodiesCloudFog(Gfx.bVolumetricClouds);
	if (Stars)
	{
		const double Opacity = Result.bNight ? Result.NightFade * Result.GlareView : 0.0;
		StarsRollRad = FMath::Fmod(MwSkyRules::StarsRoll(StarsRollRad, DeltaSeconds, Env.Timescale), UE_DOUBLE_TWO_PI);
		Stars->SetVisibility(Opacity > 0.0);
		Stars->SetRelativeRotation(FRotator(0.0, -FMath::RadiansToDegrees(StarsRollRad), 0.0));
		for (int32 Section = 0; Section < Stars->GetNumMaterials(); ++Section)
		{
			if (UMaterialInstanceDynamic* M = Material(Stars, Section))
			{
				M->SetScalarParameterValue(TEXT("Opacity"), float(Opacity));
			}
		}
	}
	{
		// Both layers scroll together; the next weather's clouds fade in over the current ones.
		CloudTimer = FMath::Frac(MwSkyRules::CloudScroll(CloudTimer, DeltaSeconds, Result.CloudSpeed));
		const double Blend = FMath::Clamp(Result.CloudBlendFactor, 0.0, 1.0);
		const FLinearColor Color = SkyColor(MwSkyRules::CloudColor(Result.Fog));
		UTexture2D* Now = Texture(Result.CloudTexture);
		UTexture2D* Next = Blend > 0.0 ? Texture(Result.NextCloudTexture) : nullptr;
		if (UMaterialInstanceDynamic* M = Material(Clouds))
		{
			// The flat layers keep the weather, but the volumetric clouds of the remaster cover the sky, so they are
			// not drawn.
			Clouds->SetVisibility(Now != nullptr && !Gfx.bVolumetricClouds);
			M->SetTextureParameterValue(TEXT("BaseTexture"), Now);
			M->SetVectorParameterValue(TEXT("Color"), Color);
			M->SetScalarParameterValue(TEXT("Opacity"), float(1.0 - Blend));
			M->SetScalarParameterValue(TEXT("ScrollV"), float(-CloudTimer));
		}
		if (UMaterialInstanceDynamic* M = Material(NextClouds))
		{
			NextClouds->SetVisibility(Next != nullptr && !Gfx.bVolumetricClouds);
			M->SetTextureParameterValue(TEXT("BaseTexture"), Next);
			M->SetVectorParameterValue(TEXT("Color"), Color);
			M->SetScalarParameterValue(TEXT("Opacity"), float(Blend));
			M->SetScalarParameterValue(TEXT("ScrollV"), float(-CloudTimer));
		}
	}
	if (UMaterialInstanceDynamic* M = Material(SunQuad))
	{
		const double Opacity = FMath::Clamp(Result.GlareView * Result.SunDiscAlpha, 0.0, 1.0);
		SunQuad->SetVisibility(Sun.bDiscVisible && Opacity > 0.0);
		// OpenMW turns the quad's normal to the sun by the shortest arc.
		const FVector Direction = Sun.Position.GetSafeNormal();
		const FQuat Turn = FQuat::FindBetweenNormals(FVector::UpVector, Direction);
		PlaceBody(SunQuad, Direction, Turn.RotateVector(FVector::ForwardVector), Turn.RotateVector(FVector::RightVector), MwSkyRules::BodySize);
		M->SetVectorParameterValue(TEXT("Color"), SkyColor(Result.SunDisc));
		M->SetScalarParameterValue(TEXT("Opacity"), float(Opacity));
	}
	const TTuple<UStaticMeshComponent*, MwMoon::FState, double, const TCHAR*> Moons[2] = {
		MakeTuple(MasserQuad.Get(), Env.MasserState(), Env.MasserSize, TEXT("Masser")),
		MakeTuple(SecundaQuad.Get(), Env.SecundaState(), Env.SecundaSize, TEXT("Secunda"))};
	for (const auto& Moon : Moons)
	{
		UStaticMeshComponent* Quad = Moon.Get<0>();
		const MwMoon::FState& State = Moon.Get<1>();
		UMaterialInstanceDynamic* M = Material(Quad);
		if (!M)
		{
			continue;
		}
		const double Opacity = FMath::Clamp(State.Alpha * Result.GlareView, 0.0, 1.0);
		Quad->SetVisibility(Opacity > 0.0);
		// The quad faces down at first: turned around X by the angle above the horizon less a quarter turn, then
		// around the up axis by the offset of the moon's path (Moon::setState).
		const FQuat AroundX(FVector::ForwardVector, FMath::DegreesToRadians(State.Angle - 90.0));
		const FQuat AroundZ(FVector::UpVector, FMath::DegreesToRadians(State.AxisOffset));
		const FQuat Turn = AroundZ * AroundX;
		PlaceBody(Quad, MwSkyRules::MoonDirection(State.Angle, State.AxisOffset), Turn.RotateVector(FVector::ForwardVector),
			Turn.RotateVector(FVector::RightVector), MwSkyRules::MoonSize(Moon.Get<2>()));
		M->SetTextureParameterValue(TEXT("BaseTexture"), Texture(MwSkyRules::MoonTexture(Moon.Get<3>(), State.Phase)));
		M->SetVectorParameterValue(TEXT("Color"), FLinearColor(float(State.ShadowBlend), float(State.ShadowBlend), float(State.ShadowBlend)));
		M->SetVectorParameterValue(TEXT("AddColor"), SkyColor(Result.Sky));
		M->SetScalarParameterValue(TEXT("Opacity"), float(Opacity));
	}
}

void AMwSky::ApplyLights(const MwWeather::FResult& Result, const MwWeather::FSun& Sun, const MwGfx::FSettings& Gfx,
	const FMwSkyLook& Look)
{
	UWorld* World = GetWorld();
	if (ASkyLight* Sky = SkyFirst<ASkyLight>(World))
	{
		Sky->GetLightComponent()->SetLightColor(SkyColor(Result.Ambient));
		Sky->GetLightComponent()->SetIntensity(float(MwSkyValues::SkyScale(FMath::Lerp(1.f, Gfx.SkyScale, float(Look.Boost))) / MwInteriorEnvironment::SkyCubeValue));
	}
	if (ADirectionalLight* Light = SkyFirst<ADirectionalLight>(World))
	{
		ULightComponent* SunLight = Light->GetLightComponent();
		// Lambert: a light of pi lux lights a surface facing it as an ambient of the same colour.
		SunLight->SetLightColor(SkyColor(Result.Sun));
		SunLight->SetIntensity(UE_PI * MwSkyValues::SunScale(FMath::Lerp(1.f, Gfx.SunScale, float(Look.Boost))));
		Light->SetActorRotation(LightDirection(Sun).Rotation());
		// The volumetric clouds of the remaster are lit by the atmosphere sun light and cast their shadows on the
		// ground. Set only when the value changes: the render state of a light is expensive to rebuild.
		UDirectionalLightComponent* Sun = Cast<UDirectionalLightComponent>(SunLight);
		if (Sun && Gfx.bVolumetricClouds != bAtmosphereSun)
		{
			Sun->SetAtmosphereSunLight(Gfx.bVolumetricClouds);
			Sun->bCastCloudShadows = Gfx.bVolumetricClouds ? 1 : 0;
			Sun->MarkRenderStateDirty();
			bAtmosphereSun = Gfx.bVolumetricClouds;
			UE_LOG(LogMw, Display, TEXT("clouds: atmosphere sun light=%d cloud shadows=%d"), Gfx.bVolumetricClouds ? 1 : 0,
				Gfx.bVolumetricClouds ? 1 : 0);
		}
		if (Sun && Gfx.bVolumetricClouds)
		{
			// At night the light is the moons along the sun's arc: the clouds take only a share of it.
			const float Scale = FMath::Lerp(1.f, MwSkyValues::NightCloudLight(), float(FMath::Clamp(Result.NightFade, 0.0, 1.0)));
			if (FMath::Abs(Sun->CloudScatteredLuminanceScale.R - Scale) > 0.01f)
			{
				Sun->CloudScatteredLuminanceScale = FLinearColor(Scale, Scale, Scale, 1.f);
				Sun->MarkRenderStateDirty();
			}
		}
		if (Sun && Gfx.bVolumetricClouds && Sun->CloudShadowOnSurfaceStrength != MwSkyValues::CloudShadow())
		{
			Sun->CloudShadowOnSurfaceStrength = MwSkyValues::CloudShadow();
			Sun->MarkRenderStateDirty();
		}
		// The scattering of the sun in the volumetric fog: the shafts of the remaster. Classic never comes here, so
		// its light keeps the value the map has.
		if (Gfx.bLightShafts || SunScattering >= 0.f)
		{
			const float Want = Gfx.bLightShafts ? MwSkyValues::Shaft(Look) : 1.f;
			if (FMath::Abs(Want - SunScattering) > 0.01f)
			{
				SunLight->SetVolumetricScatteringIntensity(Want);
				SunScattering = Want;
			}
		}
	}
	ApplyGrade(Gfx, Look);
	if (AExponentialHeightFog* FogActor = SkyFirst<AExponentialHeightFog>(World))
	{
		// The view ends at the edge of the ring of loaded cells: the fog hides it, whatever the weather.
		const int32 Radius = MwRing::Radius();
		const FMwFogSettings Settings = Fog(Result.FogDepth, Radius * MwCoords::CellSize * MwCoords::UnitsToCm);
		UExponentialHeightFogComponent* FogC = FogActor->GetComponent();
		FogC->SetFogInscatteringColor(SkyColor(Result.Fog));
		FogC->SetFogHeightFalloff(0.f);
		FogC->SetFogMaxOpacity(FMath::Clamp(GMwSkyFogMaxOpacity.GetValueOnGameThread(), 0.f, 1.f));
		FogC->SetStartDistance(float(Settings.StartCm));
		FogC->SetFogDensity(Settings.bEnabled ? float(Settings.Density) : 0.f);
		// The height fog ends the view at the ring of cells. With the clouds on it hugs the height of the camera, so that a
		// ray along the ground still ends in fog and a ray to the sky leaves it: the clouds and the dome stay seen.
		const float FogHeightM = Gfx.bVolumetricClouds ? MwSkyValues::FogHeightM() : 0.f;
		if (FogHeightM > 0.f)
		{
			if (FogC->Mobility != EComponentMobility::Movable)
			{
				FogC->SetMobility(EComponentMobility::Movable);
			}
			FogC->SetFogHeightFalloff(10.f / FogHeightM);
			FVector At = FogC->GetComponentLocation();
			At.Z = GetActorLocation().Z;
			FogC->SetWorldLocation(At);
		}
	}
}

/* Runtime step 38 G2c: UE blurs a moving camera by 0.5 out of the box, and nobody in this project turned that on; the
   sway of G2b writes vertex velocities, so the crowns came out smeared. The owner's choice of 16.11.2026: weaker -
   0.25 in the remaster, 0 in the classic. It is written once, on the unbound post process volume of BeginPlay, and only
   when the number changes. mw.npc_shot still sets 0 on the camera of a control shot. */
void AMwSky::ApplyMotionBlur(const MwGfx::FSettings& Gfx)
{
	if (!PostProcess)
	{
		return;
	}
	static float Applied = -1.f;
	if (Applied == Gfx.MotionBlur)
	{
		return;
	}
	Applied = Gfx.MotionBlur;
	PostProcess->Settings.bOverride_MotionBlurAmount = true;
	PostProcess->Settings.MotionBlurAmount = Gfx.MotionBlur;
	const IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("mw.gfx.motion_blur"));
	UE_LOG(LogMw, Display, TEXT("motion blur: %0.2f on the unbound volume of the sky (preset %s, mw.gfx.motion_blur %0.2f)"),
		Gfx.MotionBlur, *MwGfx::CurrentPreset(), CVar ? CVar->GetFloat() : -1.f);
}

void AMwSky::ApplyGrade(const MwGfx::FSettings& Gfx, const FMwSkyLook& WeatherLook)
{
	if (!PostProcess)
	{
		return;
	}
	FPostProcessSettings& Look = PostProcess->Settings;
	if (Gfx.bGrade)
	{
		const float Saturation = MwSkyValues::Saturation(WeatherLook);
		const float Contrast = MwSkyValues::Contrast(WeatherLook);
		const float Gamma = MwSkyValues::Gamma(WeatherLook);
		const float Gain = MwSkyValues::Gain();
		Look.bOverride_ColorSaturation = true;
		Look.ColorSaturation = FVector4(Saturation, Saturation, Saturation, 1.f);
		Look.bOverride_ColorContrast = true;
		Look.ColorContrast = FVector4(Contrast, Contrast, Contrast, 1.f);
		Look.bOverride_ColorGamma = true;
		Look.ColorGamma = FVector4(Gamma, Gamma, Gamma, 1.f);
		Look.bOverride_ColorGain = true;
		Look.ColorGain = FVector4(Gain, Gain, Gain, 1.f);
		Look.bOverride_WhiteTemp = true;
		Look.WhiteTemp = MwSkyValues::WhiteTemp(WeatherLook);
		Look.bOverride_BloomIntensity = true;
		Look.BloomIntensity = MwSkyValues::Bloom(WeatherLook);
		bGradeApplied = true;
	}
	else if (bGradeApplied)
	{
		// Only the remaster ever sets the overrides, so classic leaves the volume as BeginPlay built it.
		Look.bOverride_ColorSaturation = false;
		Look.bOverride_ColorContrast = false;
		Look.bOverride_ColorGamma = false;
		Look.bOverride_ColorGain = false;
		Look.bOverride_WhiteTemp = false;
		Look.bOverride_BloomIntensity = false;
		bGradeApplied = false;
	}
	// Runtime step 33, M2: Lumen outdoors and the exposure bias; the defaults keep the plain ambient and exposure 0.
	Look.DynamicGlobalIlluminationMethod = Gfx.bOutdoorGi ? EDynamicGlobalIlluminationMethod::Lumen : EDynamicGlobalIlluminationMethod::None;
	Look.bOverride_LumenSkylightLeaking = Gfx.bOutdoorGi;
	Look.LumenSkylightLeaking = MwSkyValues::SkyLeak(FMath::Lerp(1.f, Gfx.SkyLeak, float(WeatherLook.Boost)));
	Look.AutoExposureBias = MwSkyValues::Exposure();
}
