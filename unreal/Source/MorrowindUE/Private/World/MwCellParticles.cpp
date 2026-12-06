#include "World/MwCellParticles.h"

#include "Algo/Sort.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Data/MwCoords.h"
#include "Data/MwWeather.h"
#include "Game/MwGameInstance.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/SecureHash.h"
#include "MwLog.h"
#include "World/MwGfx.h"
#include "World/MwSky.h"

static TAutoConsoleVariable<float> CVarWorldParticleRange(TEXT("mw.gfx.world_particle_range"), 25000.f,
	TEXT("How far from the camera the particles of a cell are stepped and drawn, in cm (0 stops them outside the cell)."));

void MwSortParticlesBackToFront(TArray<FMwParticleInstance>& Instances, const FVector& CameraUe)
{
	// osgParticle SORT_BACK_TO_FRONT: the farthest particle first, so the near one is drawn over it.
	Algo::Sort(Instances, [&CameraUe](const FMwParticleInstance& A, const FMwParticleInstance& B)
	{
		return (A.Transform.GetLocation() - CameraUe).SizeSquared() > (B.Transform.GetLocation() - CameraUe).SizeSquared();
	});
}

FLinearColor MwWorldParticleTint(const FVector3f& Emissive, const FVector3f& Diffuse, const FLinearColor& Light)
{
	return FLinearColor(
		FMath::Clamp(Emissive.X + Diffuse.X * Light.R, 0.f, 1.f),
		FMath::Clamp(Emissive.Y + Diffuse.Y * Light.G, 0.f, 1.f),
		FMath::Clamp(Emissive.Z + Diffuse.Z * Light.B, 0.f, 1.f),
		1.f);
}

UMwCellParticles::UMwCellParticles()
{
	PrimaryComponentTick.bCanEverTick = true;
	// The camera of the frame is what the quads face: the tick runs after the camera update, as SetSkyMode does.
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
}

static uint32 ReferenceSeed(const FString& BaseId, int32 RefIndex, int32 SystemIndex)
{
	// The flames of one cell must differ: the record, the reference and the system of the model each change the seed.
	FSHA1 Hash;
	const FTCHARToUTF8 Utf8(BaseId);
	Hash.Update(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
	Hash.Update(reinterpret_cast<const uint8*>(&RefIndex), sizeof(RefIndex));
	Hash.Update(reinterpret_cast<const uint8*>(&SystemIndex), sizeof(SystemIndex));
	Hash.Final();
	uint8 Digest[20];
	Hash.GetHash(Digest);
	return (uint32(Digest[0]) << 24) | (uint32(Digest[1]) << 16) | (uint32(Digest[2]) << 8) | uint32(Digest[3]);
}

int32 UMwCellParticles::BatchOf(const FString& Texture, bool bAdditive)
{
	const FString Key = Texture.ToLower();
	for (int32 I = 0; I < Batches.Num(); ++I)
	{
		if (Batches[I].Texture == Key && Batches[I].bAdditive == bAdditive)
		{
			return I;
		}
	}
	const UMwGameInstance* Instance = Cast<UMwGameInstance>(GetWorld()->GetGameInstance());
	if (!Instance || !Instance->DataFiles.IsValid())
	{
		return -1;
	}
	FBatch& Batch = Batches.AddDefaulted_GetRef();
	Batch.Texture = Key;
	Batch.bAdditive = bAdditive;

	// One quad for all the batches of all the cells: a mesh per batch costs render data for every cell the player passes.
	static TWeakObjectPtr<UStaticMesh> SharedQuad;
	if (!SharedQuad.IsValid())
	{
		SharedQuad = MwBuildUnitQuadMesh(GetWorld(), TEXT("particle0"));
	}
	UStaticMesh* Quad = SharedQuad.Get();
	if (!Quad)
	{
		return -1;
	}
	UInstancedStaticMeshComponent* Mesh = NewObject<UInstancedStaticMeshComponent>(this);
	Batch.Mesh = Mesh;
	Mesh->SetMobility(EComponentMobility::Movable);
	Mesh->SetupAttachment(this);
	Mesh->SetStaticMesh(Quad);
	Mesh->SetNumCustomDataFloats(4);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCastShadow(false);
	Mesh->bAffectDynamicIndirectLighting = false;
	Mesh->bAffectDistanceFieldLighting = false;
	Mesh->SetTranslucentSortPriority(0);
	Mesh->RegisterComponent();

	UMaterialInterface* Base = MwParticleMaterialBase(bAdditive);
	if (Base)
	{
		Mesh->SetMaterial(0, Base);
		Batch.Material = Mesh->CreateDynamicMaterialInstance(0, Base);
		if (Batch.Material && !Key.IsEmpty())
		{
			UTexture2D* Texture2D = MwCachedParticleTexture(*Instance->DataFiles, Texture);
			if (Texture2D)
			{
				// The material holds the reference that keeps the texture alive.
				Batch.Material->SetTextureParameterValue(TEXT("BaseTexture"), Texture2D);
			}
		}
	}
	else
	{
		UE_LOG(LogMw, Warning, TEXT("cell particles: material %s not found"),
			bAdditive ? TEXT("M_MW_ParticleAdd") : TEXT("M_MW_Particle"));
	}
	if (LastSoftCm >= 0.f)
	{
		if (Batch.Material)
		{
			Batch.Material->SetScalarParameterValue(TEXT("SoftCm"), FMath::Max(LastSoftCm, 0.01f));
			Batch.Material->SetScalarParameterValue(TEXT("MipBias"), LastMipBias);
		}
	}
	return Batches.Num() - 1;
}

void UMwCellParticles::ClearBatch(FBatch& Batch)
{
	if (!Batch.bDrawn)
	{
		Batch.Instances.Reset();
		return;
	}
	Batch.bDrawn = false;
	Batch.Instances.Reset();
	if (Batch.Mesh)
	{
		Batch.Mesh->ClearInstances();
		Batch.Mesh->MarkRenderStateDirty();
	}
}

void UMwCellParticles::Add(const TSharedPtr<const FMwParticleModel>& Model, const FTransform& PlaceUe,
	const FString& BaseId, bool bDisabled)
{
	if (!Model.IsValid() || Model->Systems.Num() == 0)
	{
		return;
	}
	FRef& Ref = Refs.AddDefaulted_GetRef();
	Ref.Model = Model;
	Ref.MwRoot = MwParticleRootToWorld(PlaceUe);
	Ref.LocationUe = PlaceUe.GetLocation();
	Ref.BaseId = BaseId.ToLower();
	Ref.bDisabled = bDisabled;
	Ref.Sims.Reserve(Model->Systems.Num());
	for (int32 I = 0; I < Model->Systems.Num(); ++I)
	{
		FMwParticleSim& Sim = Ref.Sims.AddDefaulted_GetRef();
		Sim = Model->Systems[I].Proto;
		Sim.SetSeed(ReferenceSeed(Ref.BaseId, Refs.Num() - 1, I));
	}
}

void UMwCellParticles::SetDisabled(const FString& BaseId, bool bDisabled)
{
	const FString Key = BaseId.ToLower();
	for (FRef& Ref : Refs)
	{
		if (Ref.BaseId == Key)
		{
			Ref.bDisabled = bDisabled;
		}
	}
}

int32 UMwCellParticles::DrawnInstances() const
{
	int32 Count = 0;
	for (const FBatch& Batch : Batches)
	{
		Count += Batch.Mesh ? Batch.Mesh->GetInstanceCount() : 0;
	}
	return Count;
}

void UMwCellParticles::SetInterior(bool bOn, const FLinearColor& AmbientColor)
{
	bInterior = bOn;
	Ambient = AmbientColor;
}

void UMwCellParticles::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (Refs.Num() == 0 || DeltaTime <= 0.f)
	{
		return;
	}

	// The quads face the camera; without a camera the quad keeps its identity rotation.
	FQuat Facing = FQuat::Identity;
	FVector CameraUe = FVector::ZeroVector;
	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (PC && PC->PlayerCameraManager)
	{
		CameraUe = PC->PlayerCameraManager->GetCameraLocation();
		Facing = MwParticleFacing(PC->PlayerCameraManager->GetCameraRotation());
	}

	const MwGfx::FSettings Gfx = MwGfx::Current();
	if (!Gfx.bWorldParticles)
	{
		for (FBatch& Batch : Batches)
		{
			ClearBatch(Batch);
		}
		ActiveRefCount = 0;
		LiveParticleCount = 0;
		return;
	}

	// The light of the particles: the ambient of an interior, the ambient plus the sun of the weather outside.
	FLinearColor Light = FLinearColor::White;
	if (bInterior)
	{
		Light = Ambient;
	}
	else
	{
		const UMwGameInstance* Instance = Cast<UMwGameInstance>(GetWorld()->GetGameInstance());
		if (Instance && Instance->Environment.bReady)
		{
			const MwWeather::FResult R = Instance->Environment.Result();
			Light = FLinearColor(
				float(FMath::Clamp(R.Ambient.X + R.Sun.X, 0.0, 1.0)),
				float(FMath::Clamp(R.Ambient.Y + R.Sun.Y, 0.0, 1.0)),
				float(FMath::Clamp(R.Ambient.Z + R.Sun.Z, 0.0, 1.0)),
				1.f);
		}
	}

	const float Range = CVarWorldParticleRange.GetValueOnGameThread();
	const double RangeSquared = Range * Range;

	double SimMs = 0.0;
	int32 Active = 0;
	int32 Live = 0;
	TArray<FMwParticleInstance> Scratch;
	for (FRef& Ref : Refs)
	{
		// A reference out of range is not stepped: its live particles wait until it comes back.
		if (Ref.bDisabled || (!bInterior && FVector::DistSquared(Ref.LocationUe, CameraUe) > RangeSquared))
		{
			continue;
		}
		++Active;
		for (int32 I = 0; I < Ref.Model->Systems.Num(); ++I)
		{
			const FMwParticleModelSystem& System = Ref.Model->Systems[I];
			const FTransform EmitterToWorld = System.NodeToRoot * Ref.MwRoot;
			const double StepStart = FPlatformTime::Seconds();
			Ref.Sims[I].Step(DeltaTime, EmitterToWorld);
			SimMs += (FPlatformTime::Seconds() - StepStart) * 1000.0;

			MwBuildParticleInstances(Ref.Sims[I], EmitterToWorld, Facing, Scratch, System.MaterialAlpha,
				MwWorldParticleTint(System.Emissive, System.Diffuse, Light));
			const int32 Batch = BatchOf(System.Texture, MwParticleBlendIsAdditive(System.AlphaFlags));
			if (Batch < 0)
			{
				continue;
			}
			Batches[Batch].Instances += Scratch;
			Live += Scratch.Num();
		}
	}
	ActiveRefCount = Active;
	LiveParticleCount = Live;

	double DrawMs = 0.0;
	for (FBatch& Batch : Batches)
	{
		if (Batch.Instances.IsEmpty() && !Batch.bDrawn)
		{
			continue;
		}
		const double DrawStart = FPlatformTime::Seconds();
		MwSortParticlesBackToFront(Batch.Instances, CameraUe);
		TArray<FTransform> Transforms;
		TArray<float> Custom;
		Transforms.Reserve(Batch.Instances.Num());
		Custom.Reserve(Batch.Instances.Num() * 4);
		for (const FMwParticleInstance& Inst : Batch.Instances)
		{
			Transforms.Add(Inst.Transform);
			for (int32 K = 0; K < 4; ++K)
			{
				Custom.Add(Inst.CustomData[K]);
			}
		}
		if (Batch.Mesh)
		{
			Batch.Mesh->ClearInstances();
			if (Transforms.Num() > 0)
			{
				Batch.Mesh->AddInstances(Transforms, /*bShouldReturnIndices =*/ false, /*bWorldSpace =*/ true);
				// The end of the range is the last index, not the count.
				if (!Batch.Mesh->SetCustomData(0, Transforms.Num() - 1, Custom, /*bMarkRenderStateDirty =*/ true))
				{
					UE_LOG(LogMw, Warning, TEXT("cell particles: custom data of %d instances refused"), Transforms.Num());
				}
				Batch.Mesh->MarkRenderStateDirty();
			}
		}
		Batch.bDrawn = Transforms.Num() > 0;
		// The list is rebuilt every frame: what stays here would be drawn again on top of the next frame.
		Batch.Instances.Reset();
		DrawMs += (FPlatformTime::Seconds() - DrawStart) * 1000.0;
	}

	if (Gfx.WorldSoftCm != LastSoftCm || Gfx.MipBias != LastMipBias)
	{
		LastSoftCm = Gfx.WorldSoftCm;
		LastMipBias = Gfx.MipBias;
		for (FBatch& Batch : Batches)
		{
			if (Batch.Material)
			{
				Batch.Material->SetScalarParameterValue(TEXT("SoftCm"), FMath::Max(Gfx.WorldSoftCm, 0.01f));
				Batch.Material->SetScalarParameterValue(TEXT("MipBias"), LastMipBias);
			}
		}
	}

	SimMsWindow.Add(float(SimMs));
	DrawMsWindow.Add(float(DrawMs));
	if (SimMsWindow.Num() > 60)
	{
		SimMsWindow.RemoveAt(0, SimMsWindow.Num() - 60);
	}
	if (DrawMsWindow.Num() > 60)
	{
		DrawMsWindow.RemoveAt(0, DrawMsWindow.Num() - 60);
	}
	float SimTotal = 0.f;
	float DrawTotal = 0.f;
	for (int32 I = 0; I < SimMsWindow.Num(); ++I)
	{
		SimTotal += SimMsWindow[I];
		DrawTotal += DrawMsWindow[I];
	}
	SimMsAvg = SimMsWindow.Num() > 0 ? SimTotal / float(SimMsWindow.Num()) : 0.f;
	DrawMsAvg = DrawMsWindow.Num() > 0 ? DrawTotal / float(DrawMsWindow.Num()) : 0.f;
}
