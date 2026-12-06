#include "World/MwParticles.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Build/MwTextureBuilder.h"
#include "Data/MwCoords.h"
#include "Engine/StaticMesh.h"
#include "Game/MwGameInstance.h"
#include "MwLog.h"
#include "Data/MwDataFiles.h"
#include "Data/MwNif.h"
#include "Data/MwParticleModel.h"
#include "Data/MwTextureSource.h"
#include "World/MwSky.h"
#include "HAL/IConsoleManager.h"

static TAutoConsoleVariable<float> GMwParticleAlpha(TEXT("mw.gfx.particle_alpha"), 1.f,
	TEXT("Multiplies the alpha of every particle (1 is the file; a tuning and debugging switch)."));

bool MwParticleBlendIsAdditive(uint16 AlphaFlags)
{
	// OpenMW 0.48 nifloader.cpp:1405 getBlendMode: case 0 is osg::BlendFunc::ONE. The destination blend of the
	// NiAlphaProperty is (flags >> 5) & 0xF; ONE means the geometry is added to what is behind it. Bit 0 turns the
	// blending on (useAlphaBlending): without it, or without the property, nothing is added.
	const uint16 Destination = (AlphaFlags >> 5) & 0xF;
	return (AlphaFlags & 1) != 0 && Destination == 0;
}

FVector MwParticlePositionToUe(const FVector3f& Local)
{
	return FVector(Local.X * MwCoords::UnitsToCm, -Local.Y * MwCoords::UnitsToCm, Local.Z * MwCoords::UnitsToCm);
}

FTransform MwParticleRootToWorld(const FTransform& UeTransform)
{
	const FVector P = UeTransform.GetLocation();
	const FVector Local(float(P.X / MwCoords::UnitsToCm), float(-P.Y / MwCoords::UnitsToCm), float(P.Z / MwCoords::UnitsToCm));
	// Mirroring Y is M R M with M = diag(1,-1,1): the quaternion (x,y,z,w) becomes (-x,y,-z,w).
	const FQuat R = UeTransform.GetRotation();
	return FTransform(FQuat(-R.X, R.Y, -R.Z, R.W), Local, UeTransform.GetScale3D());
}

FQuat MwParticleFacing(const FRotator& Camera)
{
	const FRotationMatrix Axes(Camera);
	return FRotationMatrix::MakeFromZX(-Axes.GetUnitAxis(EAxis::X), Axes.GetUnitAxis(EAxis::Y)).ToQuat();
}

double MwParticleQuadSide(float Size)
{
	return 2.0 * double(Size) * MwCoords::UnitsToCm;
}

void MwBuildParticleInstances(const FMwParticleSim& Sim, const FTransform& EmitterToWorld, const FQuat& Facing,
	TArray<FMwParticleInstance>& Out, float AlphaScale, const FLinearColor& Tint, const FVector& OffsetUe)
{
	Out.Reset();
	Out.Reserve(Sim.GetParticles().Num());
	for (const FMwParticle& P : Sim.GetParticles())
	{
		if (!P.Alive)
		{
			continue;
		}
		FMwParticleInstance& Inst = Out.AddDefaulted_GetRef();
		// handleParticleSystem sets the scale reference frame of the particle size: a local space system takes the
		// local scale of the model (setParticleScaleReferenceFrame LOCAL_COORDINATES), a world space one stands under
		// the inverse world matrix and does not follow it.
		const double Scale = Sim.GetDesc().bLocalSpace ? double(EmitterToWorld.GetScale3D().X) : 1.0;
		const double Side = MwParticleQuadSide(P.Size) * Scale;
		Inst.Side = float(Side);
		const FVector3f World = Sim.GetDesc().bLocalSpace
			? FVector3f(EmitterToWorld.TransformPosition(FVector(P.Position))) : P.Position;
		Inst.Transform = FTransform(Facing, MwParticlePositionToUe(World) + OffsetUe, FVector(float(Side), float(Side), 1.f));
		Inst.CustomData[0] = P.Color.X * Tint.R;
		Inst.CustomData[1] = P.Color.Y * Tint.G;
		Inst.CustomData[2] = P.Color.Z * Tint.B;
		Inst.CustomData[3] = P.Alpha * AlphaScale * GMwParticleAlpha.GetValueOnGameThread();
	}
}

UMaterialInterface* MwParticleMaterialBase(bool bAdditive)
{
	// The base material of every particle batch: the same two materials the weather effects use.
	// Weak: a plain pointer dangles after a level travel, the garbage collector takes the material with the old level.
	static TWeakObjectPtr<UMaterialInterface> Cached[2];
	int32 Slot = bAdditive ? 1 : 0;
	if (!Cached[Slot].IsValid())
	{
		const TCHAR* Path = bAdditive ? TEXT("/Game/World/Materials/M_MW_ParticleAdd.M_MW_ParticleAdd")
			: TEXT("/Game/World/Materials/M_MW_Particle.M_MW_Particle");
		Cached[Slot] = LoadObject<UMaterialInterface>(nullptr, Path);
	}
	return Cached[Slot].Get();
}

// The texture of a particle or rain system, loaded the way AMwSky::Texture does (World/MwSky.cpp): the rain of
// portion 2b uses the same loader.
UTexture2D* MwLoadParticleTexture(const FMwDataFiles& Files, const FString& Name)
{
	FMwLoadedTexture Loaded;
	FString Error;
	if (!MwLoadTexture(Files, Name, Loaded, Error))
	{
		UE_LOG(LogMw, Warning, TEXT("particles: texture %s not loaded: %s"), *Name, *Error);
		return nullptr;
	}
	return Loaded.Format != PF_Unknown
		? FMwTextureBuilder::BuildCompressed(Loaded.Format, Loaded.Blocks, TEXT("particle/") + Name)
		: FMwTextureBuilder::Build(Loaded.Image, TEXT("particle/") + Name);
}

// The texture of a particle batch, kept between the cells that use it: one model of particles is shared by every
// reference of it, and the same flame stands in a hundred cells. A stale weak pointer is loaded again; the dynamic
// material of the batch holds the reference that keeps the texture alive.
UTexture2D* MwCachedParticleTexture(const FMwDataFiles& Files, const FString& Name)
{
	static TMap<FString, TWeakObjectPtr<UTexture2D>> Cache;
	const FString Key = Name.ToLower();
	if (const TWeakObjectPtr<UTexture2D>* Held = Cache.Find(Key))
	{
		if (UTexture2D* Texture = Held->Get())
		{
			return Texture;
		}
	}
	UTexture2D* Texture = MwLoadParticleTexture(Files, Name);
	Cache.Add(Key, Texture);
	return Texture;
}


UMwParticleComponent::UMwParticleComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

int32 UMwParticleComponent::Quota() const
{
	int32 Sum = 0;
	for (const FSystem& S : Systems)
	{
		Sum += S.Sim.Quota();
	}
	return Sum;
}

int32 UMwParticleComponent::LiveCount() const
{
	int32 Count = 0;
	for (const FSystem& S : Systems)
	{
		Count += S.Sim.LiveCount();
	}
	return Count;
}

void UMwParticleComponent::SetRateScale(float Scale)
{
	RateScale = Scale;
	for (FSystem& S : Systems)
	{
		S.Sim.SetRateScale(RateScale);
	}
}

void UMwParticleComponent::SetEmitting(bool bOn)
{
	bEmitting = bOn;
	for (FSystem& S : Systems)
	{
		S.Sim.SetEmitting(bOn);
	}
}

void UMwParticleComponent::SetDensity(float Density)
{
	// The rate and the quota of every system: the remaster has more particles in the air, not only more births.
	SetRateScale(Density);
	for (FSystem& S : Systems)
	{
		S.Sim.SetQuotaScale(Density);
	}
}

void UMwParticleComponent::SetSoftness(float SoftCm, float MipBias)
{
	if (SoftCm == LastSoftCm && MipBias == LastMipBias)
	{
		return;
	}
	LastSoftCm = SoftCm;
	LastMipBias = MipBias;
	for (FSystem& S : Systems)
	{
		if (!S.Material)
		{
			continue;
		}
		// The material fades at the depth of the scene (MaterialExpressionDepthFade) and samples its texture with a
		// mip bias, which smooths the dithered alpha of the ash.
		S.Material->SetScalarParameterValue(TEXT("SoftCm"), FMath::Max(SoftCm, 0.01f));
		S.Material->SetScalarParameterValue(TEXT("MipBias"), MipBias);
	}
}

void UMwParticleComponent::SetSkyMode(const FVector3f& InWrapRange)
{
	bSkyMode = true;
	WrapRange = InWrapRange;
	// The effect hangs under a sky root that moves with the camera, so its tick must see the camera of this frame:
	// it runs after the camera update, like the tick of AMwSky.
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
}

void UMwParticleComponent::SetAttitude(const FQuat4f& InAttitude)
{
	Attitude = InAttitude;
}

void UMwParticleComponent::SetAlphaScale(float Alpha)
{
	AlphaScale = Alpha;
}

void UMwParticleComponent::SetTint(const FLinearColor& InTint)
{
	Tint = InTint;
}

bool UMwParticleComponent::BuildFromNif(const FString& NifName, bool bPlay, FString& OutError)
{
	const UMwGameInstance* Instance = Cast<UMwGameInstance>(GetWorld()->GetGameInstance());
	if (!Instance || !Instance->DataFiles.IsValid())
	{
		OutError = TEXT("the data files are not loaded");
		return false;
	}
	TArray<uint8> Bytes;
	FMwNif Nif;
	if (!Instance->DataFiles->Read(NifName, Bytes) || !MwParseNif(Bytes, Nif, OutError))
	{
		return false;
	}
	NifName_ = NifName;

	UStaticMesh* Quad = MwBuildUnitQuadMesh(GetWorld(), TEXT("particle0"));
	if (!Quad)
	{
		OutError = TEXT("the unit quad mesh is not built");
		return false;
	}

	for (const int32 Node : MwFindParticleSystems(Nif))
	{
		FSystem& S = Systems.AddDefaulted_GetRef();
		S.Node = Node;
		if (!S.Sim.Build(Nif, Node, OutError))
		{
			Systems.Pop();
			continue;
		}

		// The look of the system: the same walk Data/MwParticleModel.cpp does for the models of the cells.
		FMwParticleModelSystem Look;
		MwParticleSystemLook(Nif, Node, Look);
		S.NodeToRoot = Look.NodeToRoot;
		const uint16 AlphaFlags = Look.AlphaFlags;
		const FString Texture = Look.Texture;
		S.bAdditive = MwParticleBlendIsAdditive(AlphaFlags);
		S.TextureName = Texture;
		if (bPlay)
		{
			S.Sim.SetPlaying(true);
		}
		FBox Stored(ForceInit);
		for (const FMwParticle& P : S.Sim.GetParticles())
		{
			Stored += FVector(P.Position);
		}
		UE_LOG(LogMw, Display, TEXT("particle system %s node=%d texture=%s additive=%d alpha_flags=0x%x size=%.1f local=%d autoplay=%d stored=%d rate=%.1f life=%.1f bounds=%s"),
			*NifName, Node, *Texture, S.bAdditive ? 1 : 0, AlphaFlags, S.Sim.GetDesc().DefaultSize, S.Sim.GetDesc().bLocalSpace ? 1 : 0,
			S.Sim.GetDesc().bAutoPlay ? 1 : 0, S.Sim.GetParticles().Num(), S.Sim.GetDesc().EmitRate, S.Sim.GetDesc().Lifetime, *Stored.ToString());

		UInstancedStaticMeshComponent* Mesh = NewObject<UInstancedStaticMeshComponent>(this);
		S.Mesh = Mesh;
		Mesh->SetMobility(EComponentMobility::Movable);
		Mesh->SetupAttachment(this);
		Mesh->SetStaticMesh(Quad);
		Mesh->SetNumCustomDataFloats(4);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetCastShadow(false);
		Mesh->bAffectDynamicIndirectLighting = false;
		Mesh->bAffectDistanceFieldLighting = false;
		// One translucent sort priority for the whole component: the back to front sort of osg is not done here.
		Mesh->SetTranslucentSortPriority(0);
		Mesh->RegisterComponent();

		UMaterialInterface* Base = MwParticleMaterialBase(S.bAdditive);
		if (Base)
		{
			Mesh->SetMaterial(0, Base);
			S.Material = Mesh->CreateDynamicMaterialInstance(0, Base);
			if (S.Material && !Texture.IsEmpty())
			{
				UTexture2D* T = MwLoadParticleTexture(*Instance->DataFiles, Texture);
				if (T)
				{
					S.Material->SetTextureParameterValue(TEXT("BaseTexture"), T);
				}
			}
		}
		else
		{
			UE_LOG(LogMw, Warning, TEXT("particles: material %s not found"), S.bAdditive ? TEXT("M_MW_ParticleAdd") : TEXT("M_MW_Particle"));
		}
	}

	if (Systems.Num() == 0)
	{
		OutError = TEXT("no particle system in ") + NifName;
		return false;
	}
	return true;
}

void UMwParticleComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (Systems.Num() == 0 || DeltaTime <= 0.f)
	{
		return;
	}

	// The quads face the camera; without a camera the quad keeps its identity rotation.
	FQuat Facing = FQuat::Identity;
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (PC && PC->PlayerCameraManager)
	{
		Facing = MwParticleFacing(PC->PlayerCameraManager->GetCameraRotation());
	}
	const FTransform MwRoot = MwParticleRootToWorld(GetComponentToWorld());

	// Sky mode: the effect stands under the camera, so the camera motion is taken out of the particles instead of
	// the transform of the component (sky.cpp WrapAroundOperator).
	FVector CameraUe = FVector::ZeroVector;
	FVector3f CameraDeltaMw = FVector3f::ZeroVector;
	if (bSkyMode)
	{
		if (PC && PC->PlayerCameraManager)
		{
			CameraUe = PC->PlayerCameraManager->GetCameraLocation();
			const FVector CameraMw = MwCoords::ToMwPosition(CameraUe);
			if (bCameraSeen)
			{
				CameraDeltaMw = FVector3f(CameraMw - LastCameraMw);
			}
			LastCameraMw = CameraMw;
			bCameraSeen = true;
		}
	}

	double SimMs = 0.0;
	double DrawMs = 0.0;
	int32 Emitted = 0;
	for (FSystem& S : Systems)
	{
		if (!S.Mesh)
		{
			continue;
		}
		// In sky mode the root of the effect is the camera, not the component: only its attitude turns it.
		const FTransform EmitterToWorld = bSkyMode ? S.NodeToRoot * FTransform(FQuat(Attitude)) : S.NodeToRoot * MwRoot;
		const double StepStart = FPlatformTime::Seconds();
		if (bSkyMode && WrapRange.SizeSquared() > 0.f)
		{
			S.Sim.WrapAround(CameraDeltaMw, WrapRange, EmitterToWorld);
		}
		S.Sim.Step(DeltaTime, EmitterToWorld);
		SimMs += (FPlatformTime::Seconds() - StepStart) * 1000.0;

		TArray<FMwParticleInstance> Instances;
		MwBuildParticleInstances(S.Sim, EmitterToWorld, Facing, Instances, AlphaScale, Tint, CameraUe);

		const double DrawStart = FPlatformTime::Seconds();
		TArray<FTransform> Transforms;
		TArray<float> Custom;
		Transforms.Reserve(Instances.Num());
		Custom.Reserve(Instances.Num() * 4);
		for (const FMwParticleInstance& Inst : Instances)
		{
			Transforms.Add(Inst.Transform);
			for (int32 I = 0; I < 4; ++I)
			{
				Custom.Add(Inst.CustomData[I]);
			}
		}
		S.Mesh->ClearInstances();
		if (Transforms.Num() > 0)
		{
			// The batch functions: one AddInstances and one SetCustomData for the whole system, not one call per
			// particle.
			S.Mesh->AddInstances(Transforms, /*bShouldReturnIndices =*/ false, /*bWorldSpace =*/ true);
			// The end of the range is the last index, not the count.
			if (!S.Mesh->SetCustomData(0, Transforms.Num() - 1, Custom, /*bMarkRenderStateDirty =*/ true))
			{
				UE_LOG(LogMw, Warning, TEXT("particles: custom data of %d instances refused"), Transforms.Num());
			}
			S.Mesh->MarkRenderStateDirty();
		}
		DrawMs += (FPlatformTime::Seconds() - DrawStart) * 1000.0;

		Emitted += S.Sim.EmittedThisStep();
	}

	SimMsWindow.Add(float(SimMs));
	DrawMsWindow.Add(float(DrawMs));
	EmittedWindow.Add(float(Emitted));
	if (SimMsWindow.Num() > 60)
	{
		SimMsWindow.RemoveAt(0, SimMsWindow.Num() - 60);
	}
	if (DrawMsWindow.Num() > 60)
	{
		DrawMsWindow.RemoveAt(0, DrawMsWindow.Num() - 60);
	}
	if (EmittedWindow.Num() > 60)
	{
		EmittedWindow.RemoveAt(0, EmittedWindow.Num() - 60);
	}
	float SimTotal = 0.f;
	float DrawTotal = 0.f;
	float EmittedTotal = 0.f;
	for (int32 I = 0; I < SimMsWindow.Num(); ++I)
	{
		SimTotal += SimMsWindow[I];
		DrawTotal += DrawMsWindow[I];
		EmittedTotal += EmittedWindow[I];
	}
	SimMsAvg = SimMsWindow.Num() > 0 ? SimTotal / float(SimMsWindow.Num()) : 0.f;
	DrawMsAvg = DrawMsWindow.Num() > 0 ? DrawTotal / float(DrawMsWindow.Num()) : 0.f;
	const float WindowSeconds = float(EmittedWindow.Num()) * DeltaTime;
	EmittedPerSecondAvg = WindowSeconds > 0.f ? EmittedTotal / WindowSeconds : 0.f;
}
