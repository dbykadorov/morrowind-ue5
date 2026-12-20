#include "World/MwCell.h"
#include "Game/MwGameInstance.h"
#include "World/MwSound.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "World/MwGroundcover.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Data/MwActorBox.h"
#include "Data/MwCellPlan.h"
#include "Data/MwCoords.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "MwLog.h"
#include "World/MwAnimInstance.h"
#include "World/MwActivatableComponent.h"
#include "World/MwActorColliderComponent.h"
#include "World/MwCreatureComponent.h"
#include "World/MwDoorComponent.h"
#include "World/MwCellParticles.h"
#include "World/MwGfx.h"
#include "World/MwWind.h"
#include "World/MwNpcBuilder.h"
#include "World/MwNpcComponent.h"
#include "World/MwTerrainGroundComponent.h"
#include "World/MwWorldState.h"
#include "World/MwWorldSubsystem.h"
#include "Build/MwMeshBuilder.h"
#include "Data/MwGlb.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "World/MwShoreFoam.h"

// pi: a UE light without inverse squares lights a surface with albedo / pi * Intensity, OpenMW with albedo * brightness
// (the same convention as the interior sun of pi lux and the ambient sky light). Checked on frames in Task 10.
static TAutoConsoleVariable<float> CVarLightScale(TEXT("mw.Light.Scale"), UE_PI, TEXT("Multiplier of the Intensity of new cell lights (pi: OpenMW brightness 1 lights a surface as OpenMW does)"));
static TAutoConsoleVariable<int32> CVarMaxShadowed(TEXT("mw.Light.MaxShadowed"), 8, TEXT("Without MegaLights: the cell lights nearest to the pawn that cast shadows (-1 all). With MegaLights (r.MegaLights.EnableForProject) every light does"));
static TAutoConsoleVariable<int32> CVarInteriorMegaLights(TEXT("mw.Light.InteriorMegaLights"), 1, TEXT("1: an interior of the \"unreal\" look (mw.Light.Look 1) turns MegaLights on, so every light of the cell casts shadows; 0: the interior keeps the nearest mw.Light.MaxShadowed too (the island always does). One build gives both for the frames of mw.light_views"));
static TAutoConsoleVariable<int32> CVarLightExterior(TEXT("mw.Light.Exterior"), 1, TEXT("1: island cells get their lights (lanterns), 0: they do not (new cells)"));
// Runtime step 22, the cost of the components of the activatable references (the memory guard of a run found it):
// 0 turns the collision of the mesh off, 0 turns the look box off. Both are on by default.
static TAutoConsoleVariable<int32> CVarActivatableCollision(TEXT("mw.Activatable.Collision"), 1, TEXT("1: the box of an activatable reference a CONT or an ACTI also blocks the pawn, 0: it only answers the look ray"));

namespace
{
	// Blocks like world geometry once the loader turns collision on; nothing before the body of the mesh is cooked:
	// registering with collision on would cook it on the game thread.
	void WaitForBody(AMwCell* Cell, UPrimitiveComponent* Component)
	{
		Component->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Cell->PendingCollision.Add(Component);
	}
}

AMwCell::AMwCell()
{
	// Ticks only while it has flickering or pulsing lights.
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent->SetMobility(EComponentMobility::Static);
}

void AMwCell::Destroyed()
{
	if (UWorld* World = GetWorld())
	{
		if (UMwWorldSubsystem* Loader = World->GetSubsystem<UMwWorldSubsystem>())
		{
			Loader->ForgetCell(this);
		}
	}
	Super::Destroyed();
}

UInstancedStaticMeshComponent* AMwCell::AddMeshGroup(UStaticMesh* Mesh, const TArray<UMaterialInterface*>& Materials, const TArray<FMwPlacedInstance>& Instances, bool bCollision, bool bCastShadow, bool bGroundcover, bool bCameraOnlyCollision)
{
	UInstancedStaticMeshComponent* Group = NewObject<UInstancedStaticMeshComponent>(this);
	Group->SetMobility(EComponentMobility::Static);
	Group->SetupAttachment(RootComponent);
	Group->SetStaticMesh(Mesh);
	for (int32 Slot = 0; Slot < Materials.Num(); ++Slot)
	{
		/* Runtime step 38 G2h: a slot of a mesh built at runtime can hold no material at all (the NIF of a groundcover
		   tuft has no material record). Setting a null material is what later made MwMakeSwayMaterialFrom read
		   Original->GetName() of a nullptr on mw.coc (G2g, MwWind.cpp:285). Such a slot keeps the default material of
		   the mesh and is never registered for the sway. */
		if (!Materials[Slot])
		{
			continue;
		}
		Group->SetMaterial(Slot, Materials[Slot]);
		}
	// The model of a light (a candle, a lantern, a brazier) stands around the light source of its own record, so it
	// must not shadow that light: no shadow map (CastShadow), and out of the ray tracing scene, which is what
	// MegaLights traces its shadows against and which does not look at CastShadow (RendererScene.cpp: a static mesh
	// proxy is always ray tracing relevant, only bVisibleInRayTracing takes it out). The cost is small: such a model
	// is a hand-sized prop, and it also stops showing in Lumen reflections and bounce light.
	Group->SetCastShadow(bCastShadow && bShadowsEnabled);
	if (!bCastShadow)
	{
		/* Runtime step 38 G2i: a group that must not shadow is taken out of the shadow map by all four flags, not only
		   by CastShadow. The groundcover of a mod is the largest crowd of non-Nanite meshes in the scene, and the
		   virtual shadow map warns when its non-Nanite marking job queue overflows (LogRenderer "[VSM] Non-Nanite
		   Marking Job Queue overflow", gated by r.Shadow.Virtual.AllowScreenOverflowMessages). */
		Group->bCastDynamicShadow = false;
		Group->bAffectDynamicIndirectLighting = false;
		Group->bAffectDistanceFieldLighting = false;
		Group->SetVisibleInRayTracing(false);
		if (bGroundcover)
		{
			UE_LOG(LogMw, Display, TEXT("groundcover: %s casts no shadow - CastShadow 0, bCastDynamicShadow 0, "
				"bAffectDynamicIndirectLighting 0, bAffectDistanceFieldLighting 0, %d instances"),
				*Mesh->GetName(), Instances.Num());
			}
	}
	else
	{
		ShadowCasters.Add(Group);
	}
	if (bCollision)
	{
		WaitForBody(this, Group);
	}
	else
	{
		Group->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	// Keep deferred body activation and let only the camera hit this group.
	if (bCollision && bCameraOnlyCollision)
	{
		Group->SetCollisionResponseToAllChannels(ECR_Ignore);
		Group->SetCollisionResponseToChannel(ECC_Camera, ECR_Block);
	}
	Group->RegisterComponent();
	AddInstanceComponent(Group);
	/* The instances of a record a script disabled do not go in (step 25 portion 4): the flag of the world state
	   says the reference is out of the world, and a cell loaded after that must not draw it or let the pawn walk
	   into it. Its place is kept in HiddenInstances, so `Enable` puts it back without a rebuild. */
	TArray<FTransform> Places;
	Places.Reserve(Instances.Num());
	FInstanceGroup& Entry = InstanceGroupOf(Group);
	Entry.Owners.Reserve(Instances.Num());
	for (const FMwPlacedInstance& Instance : Instances)
	{
		const FString Key = Instance.BaseId.ToLower();
		const int32 OwnerIndex = BaseIdIndex(Key);
		if (!Key.IsEmpty() && IsReferenceDisabled(Key))
		{
			HiddenInstances.Add({Key, Group, Instance.Transform});
			++HiddenAtBuild.FindOrAdd(Key);
			continue;
		}
		Places.Add(Instance.Transform);
		Entry.Owners.Add(OwnerIndex);
	}
	Group->AddInstances(Places, false, true);
	/* Runtime step 38 G2a: the wind of the weather rocks the plants. Only a group whose references come from a record
	   named flora_* is registered, so a shared material of a rock or a wall is never touched; classic and
	   mw.gfx.wind 0 register nothing and write nothing. */
	if (MwGfx::Current().bWind)
	{
		for (const FMwPlacedInstance& Instance : Instances)
		{
			if (MwIsFloraModel(Instance.BaseId))
			{
				const int32 Replaced = MwRegisterFloraGroup(Group, Materials);
				if (Replaced > 0)
				{
					UE_LOG(LogMw, Display, TEXT("wind: flora %s sways, %d material slot(s) of %d"), *Instance.BaseId, Replaced, Materials.Num());
				}
				break;
			}
		}
	}
	/* Runtime step 38 G2d: the grass of a groundcover plugin sways with the wind of the world and fades with the
	   distance of mw.grass.distance. mw.gfx.grass 0 leaves the group as it is, and a classic run never builds a
	   groundcover group at all, because it never loads such a plugin.
	*/
	if (bGroundcover && MwGfx::Current().bGrass)
	{
		/* Runtime step 38 G2h: the draw distance of the component and the cull distance of its instances.
		   A tuft fades in the material at mw.grass.distance (GrassFar, 4000 cm) measured from the vertex, but the
		   component of a cell is culled as a whole by its own CachedMaxDrawDistance, and the engine takes the distance
		   from the component's position - the corner of a cell is 11691 cm away, the diagonal 16534 cm. With the
		   default (no limit) the component is fine, but InstanceEndCullDistance of 0 means no per-instance culling at
		   all, so every tuft of the cell is drawn and only the material hides it. We set the component limit to
		   GrassFar + the diagonal of a cell, so a cell whose corner is farther than GrassFar still draws the tufts at
		   the player's feet, and the instance cull to GrassFar, the same distance where the fade reaches 0 - no hard
		   edge. bUseAsOccluder stays off: a hand-high tuft occludes nothing and would hide the ground behind it. */
		const float GrassFar = MwGrassDistanceCm();
		const double CellDiagonalCm = 8192.0 * MwCoords::UnitsToCm * 1.41421356;
		const float DrawDistance = float(GrassFar + CellDiagonalCm);
		UE_LOG(LogMw, Display, TEXT("groundcover: %s before the fix - CachedMaxDrawDistance %0.0f, LDMaxDrawDistance %0.0f, "
			"InstanceStartCullDistance %0.0f, InstanceEndCullDistance %0.0f, occluder %d"),
			*Mesh->GetName(), double(Group->CachedMaxDrawDistance), double(Group->LDMaxDrawDistance),
			double(Group->InstanceStartCullDistance), double(Group->InstanceEndCullDistance),
			Group->bUseAsOccluder ? 1 : 0);
		Group->CachedMaxDrawDistance = DrawDistance;   // UE 5.8 has no SetMaxDrawDistance on an ISM
		Group->LDMaxDrawDistance = DrawDistance;
		Group->InstanceStartCullDistance = 0.f;
		Group->InstanceEndCullDistance = GrassFar;
		Group->bUseAsOccluder = false;
		UE_LOG(LogMw, Display, TEXT("groundcover: %s after - CachedMaxDrawDistance %0.0f (GrassFar %0.0f + cell diagonal %0.0f), "
			"LDMaxDrawDistance %0.0f, InstanceStartCullDistance 0, InstanceEndCullDistance %0.0f, occluder 0"),
			*Mesh->GetName(), double(Group->CachedMaxDrawDistance), double(GrassFar), CellDiagonalCm,
			double(Group->LDMaxDrawDistance), double(Group->InstanceEndCullDistance));
		const int32 Replaced = MwRegisterGrassGroup(Group, Materials);
		if (Replaced == 0)
		{
			UE_LOG(LogMw, Warning, TEXT("groundcover: %d instances of %s have no sway material, they are drawn as they are"),
				Instances.Num(), *Mesh->GetName());
		}
	}
	return Group;
}

int32 AMwCell::BaseIdIndex(const FString& BaseId)
{
	for (int32 I = 0; I < InstanceBaseIds.Num(); ++I)
	{
		if (InstanceBaseIds[I] == BaseId)
		{
			return I;
		}
	}
	return InstanceBaseIds.Add(BaseId);
}

AMwCell::FInstanceGroup& AMwCell::InstanceGroupOf(UInstancedStaticMeshComponent* Group)
{
	for (FInstanceGroup& Entry : InstanceGroups)
	{
		if (Entry.Group.Get() == Group)
		{
			return Entry;
		}
	}
	FInstanceGroup& Entry = InstanceGroups.AddDefaulted_GetRef();
	Entry.Group = Group;
	return Entry;
}

bool AMwCell::FirstInstancePlace(const FString& BaseId, FVector& OutLocation) const
{
	const FString Key = BaseId.ToLower();
	for (const FInstanceGroup& Entry : InstanceGroups)
	{
		const UInstancedStaticMeshComponent* Group = Entry.Group.Get();
		if (Group == nullptr)
		{
			continue;
		}
		for (int32 I = 0; I < Entry.Owners.Num(); ++I)
		{
			if (!InstanceBaseIds.IsValidIndex(Entry.Owners[I]) || InstanceBaseIds[Entry.Owners[I]] != Key)
			{
				continue;
			}
			FTransform Place;
			if (Group->GetInstanceTransform(I, Place, false))
			{
				OutLocation = Group->GetComponentTransform().TransformPosition(Place.GetTranslation());
				return true;
			}
		}
	}
	return false;
}

bool AMwCell::FirstInstanceComponent(const FString& BaseId, UPrimitiveComponent*& OutComp) const
{
	const FString Key = BaseId.ToLower();
	for (const FInstanceGroup& Entry : InstanceGroups)
	{
		const UInstancedStaticMeshComponent* Group = Entry.Group.Get();
		if (Group == nullptr)
		{
			continue;
		}
		for (int32 I = 0; I < Entry.Owners.Num(); ++I)
		{
			if (InstanceBaseIds.IsValidIndex(Entry.Owners[I]) && InstanceBaseIds[Entry.Owners[I]] == Key)
			{
				OutComp = const_cast<UInstancedStaticMeshComponent*>(Group);
				return true;
			}
		}
	}
	return false;
}

bool AMwCell::FindInstanceAt(const FString& BaseId, const FVector& Location, UInstancedStaticMeshComponent*& OutGroup,
							int32& OutIndex) const
{
	/* The instance of that record whose place is the place the cell record wrote for the reference. Two references
	   of one record in one cell stand apart - the plan places every reference of the cell - so the place picks one
	   out; a centimetre of tolerance covers the float of the document and of the transform. */
	const FString Key = BaseId.ToLower();
	OutGroup = nullptr;
	OutIndex = INDEX_NONE;
	for (const FInstanceGroup& Entry : InstanceGroups)
	{
		UInstancedStaticMeshComponent* Group = Entry.Group.Get();
		if (Group == nullptr)
		{
			continue;
		}
		for (int32 I = 0; I < Entry.Owners.Num(); ++I)
		{
			if (!InstanceBaseIds.IsValidIndex(Entry.Owners[I]) || InstanceBaseIds[Entry.Owners[I]] != Key)
			{
				continue;
			}
			FTransform Place;
			if (!Group->GetInstanceTransform(I, Place, false))
			{
				continue;
			}
			if (FVector::DistSquared(Group->GetComponentTransform().TransformPosition(Place.GetTranslation()),
				Location) <= 100.0)
			{
				OutGroup = Group;
				OutIndex = I;
				return true;
			}
		}
	}
	return false;
}

void AMwCell::LogHiddenAtBuild() const
{
	for (const TPair<FString, int32>& Pair : HiddenAtBuild)
	{
		UE_LOG(LogMw, Display, TEXT("script: %s - %s: %d instances of a disabled reference not built"),
			*Pair.Key, *CellKey(), Pair.Value);
	}
}

int32 AMwCell::NumHiddenInstances(const FString& BaseId) const
{
	const FString Key = BaseId.ToLower();
	int32 N = 0;
	for (const FHiddenInstance& Hidden : HiddenInstances)
	{
		if (Hidden.BaseId == Key)
		{
			++N;
		}
	}
	return N;
}

bool AMwCell::FirstHiddenInstance(const FString& BaseId, FVector& OutLocation) const
{
	const FString Key = BaseId.ToLower();
	for (const FHiddenInstance& Hidden : HiddenInstances)
	{
		if (Hidden.BaseId != Key)
		{
			continue;
		}
		if (const UInstancedStaticMeshComponent* Group = Hidden.Group.Get())
		{
			OutLocation = Group->GetComponentTransform().TransformPosition(Hidden.Transform.GetTranslation());
			return true;
		}
	}
	return false;
}

UStaticMeshComponent* AMwCell::AddTerrain(UStaticMesh* Mesh, const TArray<UMaterialInterface*>& Materials, const FTransform& Transform)
{
	UStaticMeshComponent* Terrain = NewObject<UStaticMeshComponent>(this);
	Terrain->SetMobility(EComponentMobility::Static);
	Terrain->SetupAttachment(RootComponent);
	Terrain->SetWorldTransform(Transform);
	Terrain->SetStaticMesh(Mesh);
	for (int32 Slot = 0; Slot < Materials.Num(); ++Slot)
	{
		Terrain->SetMaterial(Slot, Materials[Slot]);
	}
	WaitForBody(this, Terrain);
	// A cell that stands outside the shadow distance rule (AMwCell::SetShadowsEnabled) starts without shadows: its
	// components are never built with them, so nothing is rebuilt when the rule is applied.
	Terrain->SetCastShadow(bShadowsEnabled);
	Terrain->RegisterComponent();
	AddInstanceComponent(Terrain);
	ShadowCasters.Add(Terrain);
	// Only the terrain is ground for the water, not the mesh groups of the cell.
	UMwTerrainGroundComponent* Ground = NewObject<UMwTerrainGroundComponent>(this);
	Ground->Terrain = Terrain;
	Ground->RegisterComponent();
	AddInstanceComponent(Ground);
	return Terrain;
}

/* Runtime step 37 W4: the shore foam. The Water plugin makes its foam from the ground of the water info texture or
   from mesh distance fields (W3, W3b); a mesh built at runtime has neither, so the foam of the shore is made here
   from the iso-line of the LAND grid of the cell. One static mesh per cell with a coast, no collision, no shadow,
   no navigation, and it is not registered as ground for the water.
   The material is M_MW_ShoreFoam (tools/ue/shore_foam_material.py); its FoamOpacity carries mw.water.shore_foam. */
UStaticMeshComponent* AMwCell::AddShoreFoam(const TArray<FMwFoamSegment>& Segments, double WaterZCm, const FVector& Origin)
{
	if (Segments.IsEmpty())
	{
		return nullptr;
	}
	FMwGlbMesh Foam;
	const int32 Quads = MwBuildShoreFoamMesh(Segments, WaterZCm, Origin.X, Origin.Y, Foam);
	FString Error;
	UStaticMesh* Mesh = FMwMeshBuilder::Build(this, Foam, EMwMeshCollision::None, Error);
	if (!Mesh)
	{
		UE_LOG(LogMw, Warning, TEXT("shore foam: cell %d,%d mesh failed: %s"), Grid.X, Grid.Y, *Error);
		return nullptr;
	}
	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/World/Materials/M_MW_ShoreFoam.M_MW_ShoreFoam"));
	if (!Base)
	{
		UE_LOG(LogMw, Warning, TEXT("shore foam: cell %d,%d has no M_MW_ShoreFoam in /Game/World/Materials"), Grid.X, Grid.Y);
		return nullptr;
	}
	UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Base, this);
	MwRegisterShoreFoamMaterial(Mid);
	UStaticMeshComponent* Strip = NewObject<UStaticMeshComponent>(this);
	Strip->SetMobility(EComponentMobility::Static);
	Strip->SetupAttachment(RootComponent);
	Strip->SetWorldTransform(FTransform(Origin));
	Strip->SetStaticMesh(Mesh);
	Strip->SetMaterial(0, Mid);
	Strip->SetCastShadow(false);
	Strip->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	// No navigation: the mesh is built without collision, so UStaticMesh::IsNavigationRelevant is false and the
	// strip never enters the navigation octree.
	Strip->RegisterComponent();
	AddInstanceComponent(Strip);
	UE_LOG(LogMw, Display, TEXT("shore foam: cell %d,%d segments=%d quads=%d"), Grid.X, Grid.Y, Segments.Num(), Quads);
	return Strip;
}

void AMwCell::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	LightTime += DeltaSeconds;
	for (FFlickeringLight& Entry : Flickering)
	{
		if (Entry.Light.IsValid())
		{
			Entry.Light->SetIntensity(Entry.BaseIntensity * Entry.Flicker.Advance(LightTime - Entry.Start));
		}
	}
}

UPointLightComponent* AMwCell::AddLight(const FMwPlacedLight& Placed)
{
	if (UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance()); Instance && Instance->Content.IsValid())
	{
		const FString* Sound = Instance->Content->LightSounds.Find(Placed.BaseId.ToLower());
		UMwSoundSubsystem* Sounds = Instance->GetSubsystem<UMwSoundSubsystem>();
		if (Sound && !Sound->IsEmpty() && Sounds)
		{
			Sounds->PlayAt(this, Placed.Transform.GetLocation(), *Sound, 1.0, true);
		}
	}
	if ((Placed.Light.Flags & MwLight::Negative) || (InteriorFile.IsEmpty() && CVarLightExterior.GetValueOnGameThread() == 0))
	{
		return nullptr;
	}
	// The OpenMW curve depends on distance / radius only: one fit serves every radius.
	static const MwLight::FFalloffFit Fit = MwLight::FitFalloff(1.0);
	const double Radius = Placed.Light.Radius;
	UPointLightComponent* Light = NewObject<UPointLightComponent>(this);
	// Movable: flicker changes the intensity, and nothing is baked.
	Light->SetMobility(EComponentMobility::Movable);
	Light->SetupAttachment(RootComponent);
	Light->SetWorldLocation(Placed.Transform.GetLocation());
	// The shader of OpenMW drops a light beyond the cutoff: the engine radius covers the whole curve.
	Light->AttenuationRadius = MwLight::CutoffRadiusFactor * FMath::Max(Radius, 0.0) * MwCoords::UnitsToCm;
	Light->bUseInverseSquaredFalloff = false;
	Light->IntensityUnits = ELightUnits::Unitless;
	Light->LightFalloffExponent = Fit.Exponent;
	// OpenMW turns the record colour, the cell ambient and the sunlight alike into byte / 255 multipliers
	// (colourFromRGB). Here all of them are linear colours of byte / 255, as SetLightColor stores the ambient and the
	// sun (MwInteriorEnvironment), so sources and ambient keep OpenMW's ratio. ToFColor(true) is what SetLightColor does.
	Light->LightColor = Placed.Light.Color.ToFColor(true);
	// No shadow until the shadow policy picks it (MwApplyShadowPolicy).
	Light->CastShadows = false;
	const float Base = Radius > 0.0 ? Fit.Intensity * CVarLightScale.GetValueOnGameThread() : 0.f;
	MwLight::FFlicker Flicker(Placed.Light.Flags, MwLight::PhaseOf(CellKey(), Placed.Id));
	Light->Intensity = Base * Flicker.Advance(0.0);
	Light->RegisterComponent();
	AddInstanceComponent(Light);
	if (Flicker.Kind != 0)
	{
		Flickering.Add({Light, Base, LightTime, Flicker});
		SetActorTickEnabled(true);
	}
	return Light;
}

int32 MwMaxShadowedLights()
{
	// MegaLights (off by default, Task 10 probe) shadows every light; without it the nearest mw.Light.MaxShadowed.
	static const IConsoleVariable* MegaLights = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MegaLights.EnableForProject"));
	return MegaLights && MegaLights->GetInt() != 0 ? -1 : CVarMaxShadowed.GetValueOnGameThread();
}

int32 MwInteriorMegaLights()
{
	return CVarInteriorMegaLights.GetValueOnGameThread();
}

void MwSetMegaLights(bool bOn, const TCHAR* Reason)
{
	static IConsoleVariable* MegaLights = IConsoleManager::Get().FindConsoleVariable(TEXT("r.MegaLights.EnableForProject"));
	if (!MegaLights)
	{
		return;
	}
	const int32 Want = bOn ? 1 : 0;
	const int32 Was = MegaLights->GetInt();
	if (Was == Want)
	{
		return;
	}
	// The engine reads the variable every frame (SceneView.cpp), so this takes effect at once; the shadow policy
	// follows on the next tick, since MwMaxShadowedLights() answers differently (UpdateShadows).
	MegaLights->Set(Want, ECVF_SetByCode);
	UE_LOG(LogMw, Display, TEXT("MegaLights %s (%s): r.MegaLights.EnableForProject %d -> %d"),
		Want ? TEXT("on") : TEXT("off"), Reason, Was, Want);
}

int32 MwApplyShadowPolicy(UWorld* World, const FVector& From, int32 Max)
{
	TArray<UPointLightComponent*> Lights;
	TArray<FVector> Positions;
	for (TActorIterator<AMwCell> It(World); It; ++It)
	{
		TInlineComponentArray<UPointLightComponent*> CellLights(*It);
		for (UPointLightComponent* Light : CellLights)
		{
			Lights.Add(Light);
			if (Max >= 0)
			{
				Positions.Add(Light->GetComponentLocation());
			}
		}
	}
	// All of them (MegaLights): no sorting.
	TBitArray<> Shadowed(Max < 0, Lights.Num());
	if (Max >= 0)
	{
		for (const int32 Index : MwLight::NearestLights(Positions, From, Max))
		{
			Shadowed[Index] = true;
		}
	}
	for (int32 Index = 0; Index < Lights.Num(); ++Index)
	{
		// Only a change rebuilds the light's render state.
		if (Lights[Index]->CastShadows != Shadowed[Index])
		{
			Lights[Index]->SetCastShadows(Shadowed[Index]);
		}
	}
	return Shadowed.CountSetBits();
}

UMwDoorComponent* AMwCell::AddDoor(UStaticMesh* Mesh, const TArray<UMaterialInterface*>& Materials, const FMwPlacedDoor& Placed,
	const FString& InCellKey)
{
	UMwDoorComponent* Door = AddDoorComponent(Mesh, Materials, Placed.Transform, EComponentMobility::Static);
	Door->Door = Placed.Door;
	Door->BaseId = Placed.BaseId.ToLower();
	Door->CellKey = InCellKey;
	Door->RefNum = Placed.RefNum;
	RegisterDoorReference(Door);
	return Door;
}

UMwDoorComponent* AMwCell::AddSwingDoor(UStaticMesh* Mesh, const TArray<UMaterialInterface*>& Materials, const FMwPlacedSwingDoor& Placed,
	const FString& InCellKey)
{
	UMwDoorComponent* Door = AddDoorComponent(Mesh, Materials, Placed.Transform, EComponentMobility::Movable);
	Door->bSwing = true;
	Door->BaseId = Placed.BaseId.ToLower();
	// The reference identity a look ray and mw.face name a door by: the cell it stands in and its refnum.
	Door->CellKey = InCellKey;
	Door->RefNum = MwRefNumOf(Placed.Id);
	Door->ClosedRotation = Placed.Transform.GetRotation();
	RegisterDoorReference(Door);
	return Door;
}

void AMwCell::RegisterDoorReference(UMwDoorComponent* Door)
{
	/* A door is a reference a script can disable as well: the chain of the character creation disables the trap door
	   and the cabin door of the ship together with the ship (CharGenClassNPC), and a door left out of the reference
	   components stood alone over the water of Seyda Neen (fix of 10.11.2026). The mesh and its look box both go. */
	RegisterReferenceComponent(Door->BaseId, Door);
	RegisterReferenceComponent(Door->BaseId, Door->Box);
}

UMwDoorComponent* AMwCell::AddDoorComponent(UStaticMesh* Mesh, const TArray<UMaterialInterface*>& Materials, const FTransform& Transform,
	EComponentMobility::Type Mobility)
{
	UMwDoorComponent* Door = NewObject<UMwDoorComponent>(this);
	++ComponentStamp;
	Door->SetMobility(Mobility);
	Door->SetupAttachment(RootComponent);
	Door->SetWorldTransform(Transform);
	Door->SetStaticMesh(Mesh);
	for (int32 Slot = 0; Slot < Materials.Num(); ++Slot)
	{
		Door->SetMaterial(Slot, Materials[Slot]);
	}
	// A closed door is a wall; the box below is the door for look rays.
	WaitForBody(this, Door);
	Door->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
	Door->SetCastShadow(bShadowsEnabled);
	Door->RegisterComponent();
	AddInstanceComponent(Door);
	ShadowCasters.Add(Door);

	const FBoxSphereBounds MeshBounds = Mesh->GetBounds();
	UBoxComponent* Box = NewObject<UBoxComponent>(this);
	Box->SetMobility(Mobility);
	Box->SetupAttachment(Door);
	Box->SetRelativeLocation(MeshBounds.Origin);
	Box->InitBoxExtent(MeshBounds.BoxExtent);
	Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Box->SetCollisionResponseToAllChannels(ECR_Ignore);
	Box->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	Box->SetGenerateOverlapEvents(false);
	Box->RegisterComponent();
	AddInstanceComponent(Box);
	Door->Box = Box;
	return Door;
}

/* The root cause of the final chamber: the stock Rope Bridge and Akulakhan are named ACTI, and the box of
   AddActivatable - the full mesh AABB - walls off walkable architecture. A large collision-enabled ACTI is
   geometry: its collision is the triangles of its cooked mesh, and the loader cooks that body
   (MwWorldSubsystem::CookBody). The half extent is the mesh bound in world units, so a scaled reference is
   measured where it stands. */
bool AMwCell::UsesActivatableMeshCollision(const UStaticMesh* Mesh, const FMwPlacedActivatable& Placed)
{
	if (Mesh == nullptr)
	{
		return false;
	}
	const FBoxSphereBounds MeshBounds = Mesh->GetBounds();
	const FVector HalfExtent = MeshBounds.BoxExtent * Placed.Transform.GetScale3D().GetAbs();
	return Placed.Kind == EMwActivatable::Activator && Placed.bCollision
		&& CVarActivatableCollision.GetValueOnGameThread() != 0
		&& FMath::Max3(HalfExtent.X, HalfExtent.Y, HalfExtent.Z) >= 450.0;
}

UMwActivatableComponent* AMwCell::AddActivatable(UStaticMesh* Mesh, const TArray<UMaterialInterface*>& Materials,
	const FMwPlacedActivatable& Placed, const FString& InCellKey)
{
	UMwActivatableComponent* Item = NewObject<UMwActivatableComponent>(this);
	/* A reference whose record names a script can be turned by it (`Rotate`, `SetAngle` of SignRotate), and Unreal
	   ignores a transform change on a Static component: the write of the script went through and the sign of the inn
	   of Seyda Neen stayed at its angle (step 26 portion 2). Only such a reference is built Movable - a cell holds a
	   couple of thousand references and a few dozen of them name a script, so the memory the loader saved by making
	   the meshes of references Static (the comment below) stays saved. */
	const UMwWorldSubsystem* Loader = GetWorld() ? GetWorld()->GetSubsystem<UMwWorldSubsystem>() : nullptr;
	const bool bScripted = Loader != nullptr && Loader->RecordNamesScript(Placed.BaseId);
	Item->SetMobility(bScripted ? EComponentMobility::Movable : EComponentMobility::Static);
	Item->SetupAttachment(RootComponent);
	Item->SetWorldTransform(Placed.Transform);
	Item->SetStaticMesh(Mesh);
	for (int32 Slot = 0; Slot < Materials.Num(); ++Slot)
	{
		Item->SetMaterial(Slot, Materials[Slot]);
	}
	Item->CellKey = InCellKey;
	Item->Id = Placed.Id;
	Item->RefNum = Placed.RefNum;
	Item->BaseId = Placed.BaseId;
	Item->RecordType = Placed.RecordType;
	Item->Kind = Placed.Kind;
	const FBoxSphereBounds MeshBounds = Mesh->GetBounds();
	Item->bUsesMeshCollision = UsesActivatableMeshCollision(Mesh, Placed);
	// The mesh of the reference has no collision body of its own. A body cooked for every reference is what the
	// memory guard of a run found: a group of instanced meshes cooks one body for all its instances, and a
	// component per reference cooked one each - 1.7 GB more in the ring of cells around the start (mw.stats of
	// 2026-10-20). What the player walks into and what a look ray stops at is the box below, as it is for an actor
	// of the cell (AddActorCollider).
	Item->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	// The model of a carryable light stands around its own light source: no shadow, as for the group of a light.
	Item->SetCastShadow(Placed.bCastShadow && bShadowsEnabled);
	if (!Placed.bCastShadow)
	{
		Item->SetVisibleInRayTracing(false);
	}
	else
	{
		ShadowCasters.Add(Item);
	}
	Item->RegisterComponent();
	AddInstanceComponent(Item);
	if (Item->bUsesMeshCollision)
	{
		/* The collision is the body of the mesh: it waits in PendingCollision until the loader cooks it, and the
		   component still answers the look ray (MwTraceActivatable asks the component itself). No box: the box of
		   the full mesh AABB is what walls off the walkable architecture of the final chamber. */
		WaitForBody(this, Item);
		RegisterReferenceComponent(Placed.BaseId, Item);
		return Item;
	}

	// The box: what a look ray stops at, as for a door, and - for a CONT and an ACTI, the types Data/MwSceneRules.h
	// lets collide - what the pawn walks into. A box shape of the physics scene: no BodySetup, no cooked triangles,
	// no simulated body.
	UMwActivatableBoxComponent* Box = NewObject<UMwActivatableBoxComponent>(this);
	/* Movable only for a reference whose record names a script - the same check that made the mesh Movable above -
	   because a script turns the reference (Rotate, SetAngle) and the box hangs on the cell root: a Static body
	   never moves in the physics scene, so the collider of a turned activator (the bar door of the Suran
	   apothecary) would stay at the angle the cell record placed it while the mesh turned with it. A reference
	   without a script stays Static, as before (FMwScriptWorld::ApplyBuiltScriptRotation turns the box of the
	   scripted ones together with the mesh). */
	Box->SetMobility(bScripted ? EComponentMobility::Movable : EComponentMobility::Static);
	// The box hangs on the cell, not on the component of the reference: a primitive attached to another primitive
	// shares that one's body in the physics scene, and the mesh has no body at all, so a box under the mesh never
	// reaches the scene and the look ray walks through it (found with mw.goto and mw.look, 2026-10-20).
	Box->SetupAttachment(RootComponent);
	Box->InitBoxExtent(MeshBounds.BoxExtent);
	// The same place as the mesh, with the middle of its bounds where the middle of the box is - and set before the
	// component is registered: a static component does not move its body in the physics scene afterwards, which is
	// what let the look ray walk through the box (mw.goto and mw.look, 2026-10-20).
	FTransform BoxTransform = Placed.Transform;
	BoxTransform.SetTranslation(Placed.Transform.TransformPosition(MeshBounds.Origin));
	Box->SetWorldTransform(BoxTransform);
	Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Box->SetCollisionObjectType(ECC_WorldStatic);
	Box->SetCollisionResponseToAllChannels(ECR_Ignore);
	Box->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	if (Placed.bCollision && CVarActivatableCollision.GetValueOnGameThread() != 0)
	{
		Box->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	}
	Box->SetGenerateOverlapEvents(false);
	Box->SetCanEverAffectNavigation(false);
	Box->SetCastShadow(false);
	Box->RegisterComponent();
	AddInstanceComponent(Box);
	// The box hangs on the cell, so its attach parent does not say what it is: the box names the reference, and
	// the look ray asks it (Game/MwDoorLook.cpp).
	Box->Activatable = Item;
	Item->Box = Box;
	// Runtime step 24 portion 4: both parts of the reference answer to Enable and Disable, and a reference a
	// script disabled before this cell was built is not shown at all.
	RegisterReferenceComponent(Placed.BaseId, Item);
	RegisterReferenceComponent(Placed.BaseId, Box);
	return Item;
}

void AMwCell::AddParticles(const TSharedPtr<const FMwParticleModel>& Model, const TArray<FMwPlacedInstance>& Instances,
	const TOptional<FMwInteriorEnv>& Interior)
{
	if (!Model.IsValid() || Instances.IsEmpty())
	{
		return;
	}
	if (!Particles)
	{
		Particles = NewObject<UMwCellParticles>(this);
		// Movable, as the point lights of the cell (AddLight): the root of the cell is Static, and a child of a
		// Static root that is itself Static cannot be placed by the loader.
		Particles->SetMobility(EComponentMobility::Movable);
		Particles->SetupAttachment(RootComponent);
		Particles->RegisterComponent();
		AddInstanceComponent(Particles);
	}
	for (const FMwPlacedInstance& Instance : Instances)
	{
		Particles->Add(Model, Instance.Transform, Instance.BaseId, IsReferenceDisabled(Instance.BaseId.ToLower()));
	}
	Particles->SetInterior(Interior.IsSet(), Interior.IsSet() ? Interior->Ambient : FLinearColor::White);
}

UMwNpcComponent* AMwCell::AddNpc(const FMwPlacedNpc& Placed, const FMwNpcModel& Model, const FVector& Scale,
	const FString& Race, bool bFemale)
{
	UMwNpcComponent* Npc = NewObject<UMwNpcComponent>(this);
	// Movable, as the probe of step 13 makes its copies: a skinned component of Static mobility builds its mesh in
	// local space, and the mesh built here is then not drawn at all (mw.npc_shot: rendered=0 for every person).
	Npc->SetMobility(EComponentMobility::Movable);
	Npc->SetupAttachment(RootComponent);
	// The transform of the plan carries no scale: the scale of the component is the race over the reference.
	Npc->SetWorldTransform(FTransform(Placed.Transform.GetRotation(), Placed.Transform.GetLocation(), Scale));
	Npc->SetSkeletalMesh(Model.Mesh.Get(), false);
	for (int32 Slot = 0; Slot < Model.Materials.Num(); ++Slot)
	{
		Npc->SetMaterial(Slot, Model.Materials[Slot]);
	}
	// In ray tracing, like every other primitive of the world (the flag of UPrimitiveComponent, the per-primitive half
	// of r.RayTracing.Geometry.SkeletalMeshes): the owner wants the actors to take part in the lighting again, and the
	// hitches of the fly-over do not depend on the flag - three runs hitched 3, 3 and 1 times with the actors out,
	// 1, 2 and 1 with them in (runtime step 16, decision 3, over the step 15 acceptance of 2026-10-17). With the flag
	// on, the render thread builds and updates a ray tracing geometry for every skinned component, and Lumen sees the
	// actors: their reflections and the light bounced off them.
	Npc->SetVisibleInRayTracing(true);
	// An actor of the world: drawn, and walked against by the box below (runtime step 15).
	Npc->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	// The idle is affordable only if the engine updates it by distance and skips it when the person is not drawn.
	MwAnimConfigureComponent(Npc);
	Npc->RegisterComponent();
	AddInstanceComponent(Npc);
	Npc->Id = Placed.Id;
	Npc->BaseId = Placed.BaseId;
	Npc->Race = Race;
	Npc->bFemale = bFemale;
	Npc->Skeleton = Model.Skeleton;
	Npc->Parts = Model.Parts;
	Npc->ModelKey = Model.Key;
	Npc->Worn = Model.Worn;
	Npc->PartList = Model.PartList;
	// The box of the skeleton the person was built on, scaled by the race over the reference (actor.cpp updateScale).
	Npc->Collider = AddActorCollider(MwActorBoxScaled(Model.ActorBox, Scale), Npc->GetComponentTransform(),
		{Placed.Id, Placed.BaseId, FString(), false}, Npc);
	// The idle of runtime step 18: every person of every cell plays it (mw.Anim.Idle 0 turns it off) - the KF of the
	// skeleton the person is skinned to, played between the loop keys of its idle group with the phase the reference
	// seeds. What it costs is kept down by the update rate of MwAnimConfigureComponent.
	if (MwAnimIdleEnabled() && Model.Anim.IsValid())
	{
		MwAnimPlay(Npc, Model.Anim, Model.AnimBinding, MwAnimIdleGroup(),
			MwAnimSource::PhaseOf(Placed.Id, Placed.Transform.GetTranslation()));
	}
	RegisterReferenceComponent(Placed.BaseId, Npc);
	return Npc;
}

UMwCreatureComponent* AMwCell::AddCreature(const FMwPlacedCreature& Placed, const FMwNpcModel& Model, const FVector& Scale,
	const FString& ListId, bool bBuiltAsNpc)
{
	UMwCreatureComponent* Creature = NewObject<UMwCreatureComponent>(this);
	// Movable for the same reason as a person: the mesh is built in the world of the loader, and a skinned component
	// of Static mobility is then not drawn at all.
	Creature->SetMobility(EComponentMobility::Movable);
	Creature->SetupAttachment(RootComponent);
	// A creature has no scale of its own in Morrowind.esm: the reference brings it, and it is the same on all three
	// axes (loadcrea.hpp XSCL, creature_survey.py). A pick of a leveled list that names a NPC_ record is dressed by
	// its race, so it carries the race scale as a person does.
	Creature->SetWorldTransform(FTransform(Placed.Transform.GetRotation(), Placed.Transform.GetLocation(), Scale));
	Creature->SetSkeletalMesh(Model.Mesh.Get(), false);
	for (int32 Slot = 0; Slot < Model.Materials.Num(); ++Slot)
	{
		Creature->SetMaterial(Slot, Model.Materials[Slot]);
	}
	// In ray tracing, for the reason of the people above (AMwCell::AddNpc, runtime step 16 decision 3).
	Creature->SetVisibleInRayTracing(true);
	Creature->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	// The update rate of the people, the same for a creature (runtime step 18).
	MwAnimConfigureComponent(Creature);
	Creature->RegisterComponent();
	AddInstanceComponent(Creature);
	Creature->Id = Placed.Id;
	Creature->BaseId = Placed.BaseId;
	// A leveled reference names the list it drew from; mw.creatures says which one.
	Creature->ListId = ListId;
	Creature->Model = Model.Skeleton;
	Creature->ModelKey = Model.Key;
	Creature->bBuiltAsNpc = bBuiltAsNpc;
	Creature->Collider = AddActorCollider(MwActorBoxScaled(Model.ActorBox, Scale), Creature->GetComponentTransform(),
		{Placed.Id, Placed.BaseId, ListId, true}, Creature);
	// The idle of the creature: its layers (Data/MwAnimSource.h: its own KF, and the base KF under it for a Bipedal
	// record), with the phase the reference seeds. Every creature of every cell, as for a person (runtime step 18).
	if (MwAnimIdleEnabled() && Model.Anim.IsValid())
	{
		MwAnimPlay(Creature, Model.Anim, Model.AnimBinding, MwAnimIdleGroup(),
			MwAnimSource::PhaseOf(Placed.Id, Placed.Transform.GetTranslation()));
	}
	RegisterReferenceComponent(Placed.BaseId, Creature);
	return Creature;
}

void AMwCell::QueueGrounding(USceneComponent* Actor, UBoxComponent* Collider)
{
	if (Actor != nullptr)
	{
		Ungrounded.Add({Actor, Collider});
	}
}

int32 AMwCell::GroundActors()
{
	UWorld* World = GetWorld();
	if (World == nullptr)
	{
		return 0;
	}
	// World::adjustPosition: pos.z + 20, then PhysicsSystem::traceDown over Constants::CellSizeInUnits.
	const double UpCm = 20.0 * MwCoords::UnitsToCm;
	const double DownCm = 8192.0 * MwCoords::UnitsToCm;
	const FCollisionObjectQueryParams Objects(ECC_WorldStatic);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(MwGroundActor), false);
	int32 Moved = 0;
	double MaxGapCm = 0.0;
	FString MaxGapId;
	for (const FUngrounded& Entry : Ungrounded)
	{
		USceneComponent* Actor = Entry.Actor.Get();
		if (Actor == nullptr)
		{
			continue;
		}
		const FVector Feet = Actor->GetComponentLocation();
		const FVector From = Feet + FVector(0.0, 0.0, UpCm);
		TArray<FHitResult> Hits;
		World->LineTraceMultiByObjectType(Hits, From, From - FVector(0.0, 0.0, DownCm), Objects, Params);
		Hits.Sort([](const FHitResult& A, const FHitResult& B) { return A.Distance < B.Distance; });
		const FHitResult* Ground = nullptr;
		for (const FHitResult& Hit : Hits)
		{
			// The box of an activatable reference answers the look ray; it is a bound, not a shape to stand on.
			if (Hit.GetComponent() != nullptr && !Hit.GetComponent()->IsA<UMwActivatableBoxComponent>())
			{
				Ground = &Hit;
				break;
			}
		}
		if (Ground == nullptr)
		{
			// Nothing under the actor within a cell's height: it stays where the reference put it.
			continue;
		}
		const double Dz = Ground->ImpactPoint.Z - Feet.Z;
		if (FMath::Abs(Dz) < 0.5)
		{
			continue;
		}
		Actor->SetWorldLocation(Feet + FVector(0.0, 0.0, Dz));
		if (UBoxComponent* Box = Entry.Collider.Get())
		{
			// The box is of Static mobility: its body in the physics scene moves only when it is registered again.
			Box->UnregisterComponent();
			Box->SetWorldLocation(Box->GetComponentLocation() + FVector(0.0, 0.0, Dz));
			Box->RegisterComponent();
		}
		++Moved;
		if (FMath::Abs(Dz) > FMath::Abs(MaxGapCm))
		{
			MaxGapCm = Dz;
			MaxGapId = Actor->GetName();
			if (const UMwNpcComponent* Npc = Cast<UMwNpcComponent>(Actor))
			{
				MaxGapId = Npc->BaseId;
			}
			else if (const UMwCreatureComponent* Creature = Cast<UMwCreatureComponent>(Actor))
			{
				MaxGapId = Creature->BaseId;
			}
		}
	}
	// The actors of a cell come one per frame, so this is a line per actor: verbose, unless the move is large
	// enough to mean the floor under the reference is missing (a mesh without a collision body).
	if (FMath::Abs(MaxGapCm) > 500.0)
	{
		UE_LOG(LogMw, Warning, TEXT("ground: %s - %d of %d actors moved, the largest by %.1f cm (%s)"), *CellKey(),
			Moved, Ungrounded.Num(), MaxGapCm, *MaxGapId);
	}
	else
	{
		UE_LOG(LogMw, Verbose, TEXT("ground: %s - %d of %d actors moved, the largest by %.1f cm (%s)"), *CellKey(),
			Moved, Ungrounded.Num(), MaxGapCm, *MaxGapId);
	}
	Ungrounded.Reset();
	return Moved;
}

UBoxComponent* AMwCell::AddActorCollider(const FMwActorBox& Box, const FTransform& ActorTransform, const FMwActorRef& Ref,
	USkeletalMeshComponent* Visual)
{
	if (Box.HalfUe.IsNearlyZero())
	{
		// OpenMW logs "Failed to calculate bounding box for actor" and keeps a zero box: nothing to walk into.
		return nullptr;
	}
	UMwActorColliderComponent* Collider = NewObject<UMwActorColliderComponent>(this);
	// -MWCombatPilot (opt-in): movable, so that UMwActorColliderComponent::TryStepOnGround can step the actor on the
	// ground; without the flag the box stays Static, as before.
	static const bool bCombatPilot = FParse::Param(FCommandLine::Get(), TEXT("MWCombatPilot"));
	Collider->SetMobility(bCombatPilot ? EComponentMobility::Movable : EComponentMobility::Static);
	Collider->SetupAttachment(RootComponent);
	// actor.cpp: a shape that is not rotationally invariant turns with the actor, and its centre offset turns with it
	// (getScaledMeshTranslation); an invariant one stays aligned to the world and is not turned at all.
	const bool bRotates = Box.Shape == EMwActorCollisionShape::RotatingBox;
	const FQuat Rotation = bRotates ? ActorTransform.GetRotation() : FQuat::Identity;
	Collider->InitBoxExtent(Box.HalfUe);
	Collider->SetWorldTransform(FTransform(Rotation, ActorTransform.GetLocation() + Rotation.RotateVector(Box.CenterUe)));
	// What the pawn walks into: its capsule carries the "Pawn" profile, so the channel to block is ECC_Pawn. The box
	// is a static shape of the physics scene - no BodySetup of a mesh, no cooked triangles, no simulated body - and
	// the character movement sweeps of the pawn are physics sweeps, which is why collision is QueryAndPhysics.
	Collider->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Collider->SetCollisionObjectType(ECC_WorldDynamic);
	Collider->SetCollisionResponseToAllChannels(ECR_Ignore);
	// Runtime step 22: the look ray of the pawn is an ECC_Visibility trace, so the box of an actor answers it too -
	// that is how the HUD knows who the player is looking at (Game/MwDoorLook.cpp).
	Collider->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	Collider->CellKey = CellKey();
	Collider->Id = Ref.Id;
	Collider->RefNum = MwRefNumOf(Ref.Id);
	Collider->BaseId = Ref.BaseId;
	Collider->ListId = Ref.ListId;
	Collider->bCreature = Ref.bCreature;
	// A corpse (per-ref combat stats at zero health) stops blocking the pawn: dead actors are walked over.
	Collider->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	if (UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance());
		Instance && Instance->Content.IsValid())
	{
		if (UMwWorldState* State = UMwWorldState::Get(GetWorld()))
		{
			FMwActorStats Stats;
			if (State->ActorCombatStats(*Instance->Content, Collider->CellKey, Collider->RefNum,
				Collider->BaseId, Stats) && Stats.Health.Current <= 0.f)
			{
				Collider->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
			}
		}
	}
	// The skinned component the box stands for, set once: the low-level step translates box and visual together.
	Collider->Visual = Visual;
	Collider->SetGenerateOverlapEvents(false);
	Collider->SetCanEverAffectNavigation(false);
	Collider->SetCastShadow(false);
	Collider->RegisterComponent();
	AddInstanceComponent(Collider);
	RegisterReferenceComponent(Ref.BaseId, Collider);
	return Collider;
}

// ------------------------------------------------------------------ Enable and Disable (step 24 portion 4)

void AMwCell::RegisterReferenceComponent(const FString& BaseId, UPrimitiveComponent* Comp)
{
	if (BaseId.IsEmpty() || Comp == nullptr)
	{
		return;
	}
	FRefComponent Entry;
	Entry.BaseId = BaseId.ToLower();
	Entry.Comp = Comp;
	Entry.Collision = Comp->GetCollisionEnabled();
	/* A reference that collides with its cooked mesh (bUsesMeshCollision) stands here with collision off until the
	   body is cooked: what `Enable` gives back is QueryAndPhysics, not the NoCollision it has while it waits. */
	if (const UMwActivatableComponent* Activatable = Cast<UMwActivatableComponent>(Comp);
		Activatable != nullptr && Activatable->bUsesMeshCollision)
	{
		Entry.Collision = ECollisionEnabled::QueryAndPhysics;
	}
	RefComponents.Add(MoveTemp(Entry));
	++ComponentStamp;
	// A cell built after a script disabled the reference honours the flag (World::enable leaves mEnabled set).
	if (IsReferenceDisabled(BaseId))
	{
		Comp->SetVisibility(false);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
}

bool AMwCell::IsReferenceDisabled(const FString& BaseId) const
{
	const UMwWorldState* State = UMwWorldState::Get(GetWorld());
	return State != nullptr && State->IsDisabled(BaseId);
}

int32 AMwCell::ApplyDisabled(const FString& BaseId, bool bDisabled)
{
	const FString Key = BaseId.ToLower();
	// The flames of the cell that stand under that record stop emitting and drawing (portion 4b).
	if (Particles)
	{
		Particles->SetDisabled(Key, bDisabled);
	}
	int32 Touched = 0;
	for (const FRefComponent& Entry : RefComponents)
	{
		if (Entry.BaseId != Key)
		{
			continue;
		}
		UPrimitiveComponent* Comp = Entry.Comp.Get();
		if (Comp == nullptr)
		{
			continue;
		}
		Comp->SetVisibility(!bDisabled);
		// The mesh of an activatable collides only when it is built with its cooked body (bUsesMeshCollision);
		// giving back what the component was built with is what makes `Enable` put the world back the way the
		// loader left it.
		Comp->SetCollisionEnabled(bDisabled ? ECollisionEnabled::NoCollision : Entry.Collision);
		++Touched;
	}

	/* The instances of shared geometry (step 25 portion 4). An instance has no component of its own, so hiding it
	   means taking it out of its group: UInstancedStaticMeshComponent keeps a physics body per instance, so the
	   instance stops colliding with the pawn at the same moment it stops being drawn, and `AddInstance` gives both
	   back (SetupNewInstanceData -> InstancePhysicsBodies->Insert). Only the groups that hold an instance of that
	   record are marked dirty, and the walk is over the instances of the cell once per toggle - a script that runs
	   `disable` every frame does not reach here at all (FMwScriptWorld::SetDisabled answers a repeat with a noop).
	   RemoveInstance shifts the instances above it down, so the group is walked from the back. */
	int32 Instances = 0;
	if (bDisabled)
	{
		for (FInstanceGroup& Entry : InstanceGroups)
		{
			UInstancedStaticMeshComponent* Group = Entry.Group.Get();
			if (Group == nullptr)
			{
				continue;
			}
			for (int32 I = Entry.Owners.Num() - 1; I >= 0; --I)
			{
				if (!InstanceBaseIds.IsValidIndex(Entry.Owners[I]) || InstanceBaseIds[Entry.Owners[I]] != Key)
				{
					continue;
				}
				FTransform Place;
				if (!Group->GetInstanceTransform(I, Place, false))
				{
					continue;
				}
				HiddenInstances.Add({Key, Entry.Group, Place});
				Group->RemoveInstance(I);
				Entry.Owners.RemoveAt(I);
				++Instances;
			}
		}
	}
	else
	{
		for (int32 I = HiddenInstances.Num() - 1; I >= 0; --I)
		{
			if (HiddenInstances[I].BaseId != Key)
			{
				continue;
			}
			if (UInstancedStaticMeshComponent* Group = HiddenInstances[I].Group.Get())
			{
				Group->AddInstance(HiddenInstances[I].Transform, false);
				InstanceGroupOf(Group).Owners.Add(BaseIdIndex(Key));
				++Instances;
			}
			HiddenInstances.RemoveAt(I);
		}
	}
	if (Touched > 0 || Instances > 0)
	{
		if (Instances > 0)
		{
			/* The instances of the cell changed place in their groups: the references of those records that run a
			   script have to be asked for the new one (UMwWorldSubsystem::CollectScriptRefs). Only a real change
			   turns the number, so a script that runs `disable` every frame - a repeat, answered with a noop above
			   - does not reach here at all. */
			++InstanceStamp;
		}
		// Once per cell and per flag, as the task asks: what the flag took away in this cell.
		UE_LOG(LogMw, Display, TEXT("script: %s %s - %s: %d instances %s, %d components %s"),
			bDisabled ? TEXT("disable") : TEXT("enable"), *Key, *CellKey(), Instances,
			bDisabled ? TEXT("hidden") : TEXT("shown"), Touched, bDisabled ? TEXT("hidden") : TEXT("shown"));
	}
	return Touched;
}

void AMwCell::SetShadowsEnabled(bool bOn)
{
	if (bShadowsEnabled == bOn)
	{
		return;
	}
	bShadowsEnabled = bOn;
	for (UPrimitiveComponent* Component : ShadowCasters)
	{
		if (Component)
		{
			// Only a change reaches here, and SetCastShadow rebuilds the render state of that one component.
			Component->SetCastShadow(bOn);
		}
	}
}

int32 AMwCell::NumInstances() const
{
	int32 N = 0;
	TInlineComponentArray<UInstancedStaticMeshComponent*> Groups(this);
	for (const UInstancedStaticMeshComponent* Group : Groups)
	{
		N += Group->GetInstanceCount();
	}
	return N;
}

UInstancedStaticMeshComponent* AMwCell::FindGroup(const UStaticMesh* Mesh) const
{
	TInlineComponentArray<UInstancedStaticMeshComponent*> Groups(this);
	for (UInstancedStaticMeshComponent* Group : Groups)
	{
		if (Group->GetStaticMesh() == Mesh)
		{
			return Group;
		}
	}
	return nullptr;
}
