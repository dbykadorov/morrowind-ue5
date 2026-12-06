#include "World/MwRain.h"

#include "Build/MwTextureBuilder.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Data/MwCoords.h"
#include "Data/MwDataFiles.h"
#include "Data/MwPrecipitation.h"
#include "Data/MwTextureSource.h"
#include "Engine/StaticMesh.h"
#include "Game/MwGameInstance.h"
#include "MwLog.h"
#include "World/MwParticles.h"
#include "World/MwSky.h"

void MwBuildRainInstances(TConstArrayView<FMwRainDrop> Drops, const FVector& CameraUe, float Alpha,
	const FLinearColor& Tint, TArray<FMwRainInstance>& Out)
{
	Out.Reset();
	Out.Reserve(Drops.Num());
	for (const FMwRainDrop& Drop : Drops)
	{
		const float Size = MwRainDropSize(Drop.Age);
		FVector3f HalfX, HalfY;
		MwRainDropAxes(Size, Drop.Tilt, Drop.Spin, HalfX, HalfY);
		// The axes of the drop are in the units of the simulation; the rule that scales and mirrors Y is the one of
		// the particle quads.
		const FVector AxisX = MwParticlePositionToUe(HalfX);
		const FVector AxisY = MwParticlePositionToUe(HalfY);

		FMwRainInstance& Inst = Out.AddDefaulted_GetRef();
		Inst.Transform = FTransform(FRotationMatrix::MakeFromXY(AxisX, AxisY).ToQuat(),
			CameraUe + MwParticlePositionToUe(Drop.Position),
			FVector(float(2.0 * AxisX.Size()), float(2.0 * AxisY.Size()), 1.0));
		Inst.CustomData[0] = Tint.R;
		Inst.CustomData[1] = Tint.G;
		Inst.CustomData[2] = Tint.B;
		Inst.CustomData[3] = Alpha;
	}
}

UMwRainComponent::UMwRainComponent()
{
	// The actor of the weather effects steps the rain; the component only holds the mesh.
	PrimaryComponentTick.bCanEverTick = false;
}

bool UMwRainComponent::Build(FString& OutError)
{
	const UMwGameInstance* Instance = Cast<UMwGameInstance>(GetWorld()->GetGameInstance());
	if (!Instance || !Instance->DataFiles.IsValid())
	{
		OutError = TEXT("the data files are not loaded");
		return false;
	}

	UStaticMesh* Quad = MwBuildUnitQuadMesh(GetWorld(), TEXT("rain0"));
	if (!Quad)
	{
		OutError = TEXT("the quad mesh of the rain is not built");
		return false;
	}

	Mesh = NewObject<UInstancedStaticMeshComponent>(this);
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

	UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/World/Materials/M_MW_Rain.M_MW_Rain"));
	if (!Base)
	{
		OutError = TEXT("the material M_MW_Rain is not found");
		return false;
	}
	Mesh->SetMaterial(0, Base);
	Material = Mesh->CreateDynamicMaterialInstance(0, Base);
	if (Material)
	{
		UTexture2D* Drop = MwLoadParticleTexture(*Instance->DataFiles, TEXT("textures/tx_raindrop_01.dds"));
		if (Drop)
		{
			Material->SetTextureParameterValue(TEXT("BaseTexture"), Drop);
		}
	}
	return true;
}

void UMwRainComponent::SetParams(float Rate, const FVector3f& Range, const FVector3f& Velocity, float Angle)
{
	Sim.SetParams(Rate, Range, Velocity, Angle);
}

void UMwRainComponent::SetSoftness(float SoftCm, float MipBias)
{
	if (SoftCm == LastSoftCm && MipBias == LastMipBias)
	{
		return;
	}
	LastSoftCm = SoftCm;
	LastMipBias = MipBias;
	if (Material)
	{
		// Same two parameters as the particle material: the drops fade at the depth of the scene and their texture is
		// sampled with a mip bias.
		Material->SetScalarParameterValue(TEXT("SoftCm"), FMath::Max(SoftCm, 0.01f));
		Material->SetScalarParameterValue(TEXT("MipBias"), MipBias);
	}
}

void UMwRainComponent::Update(float Dt, const FVector& CameraUe, float Alpha, const FLinearColor& Tint)
{
	if (!Mesh || Dt <= 0.f)
	{
		return;
	}

	// The box of the rain follows the camera: the drops that the camera left behind fold back on the other side.
	const FVector CameraMw = MwCoords::ToMwPosition(CameraUe);
	const FVector3f CameraDeltaMw = bCameraSeen ? FVector3f(CameraMw - LastCameraMw) : FVector3f::ZeroVector;
	LastCameraMw = CameraMw;
	bCameraSeen = true;

	const double StepStart = FPlatformTime::Seconds();
	Sim.Step(Dt, CameraDeltaMw);
	const double SimMs = (FPlatformTime::Seconds() - StepStart) * 1000.0;

	TArray<FMwRainInstance> Instances;
	MwBuildRainInstances(Sim.GetDrops(), CameraUe, Alpha, Tint, Instances);

	const double DrawStart = FPlatformTime::Seconds();
	TArray<FTransform> Transforms;
	TArray<float> Custom;
	Transforms.Reserve(Instances.Num());
	Custom.Reserve(Instances.Num() * 4);
	for (const FMwRainInstance& Inst : Instances)
	{
		Transforms.Add(Inst.Transform);
		for (int32 I = 0; I < 4; ++I)
		{
			Custom.Add(Inst.CustomData[I]);
		}
	}
	Mesh->ClearInstances();
	if (Transforms.Num() > 0)
	{
		Mesh->AddInstances(Transforms, /*bShouldReturnIndices =*/ false, /*bWorldSpace =*/ true);
		// The end of the range is the last index, not the count.
		if (!Mesh->SetCustomData(0, Transforms.Num() - 1, Custom, /*bMarkRenderStateDirty =*/ true))
		{
			UE_LOG(LogMw, Warning, TEXT("rain: custom data of %d instances refused"), Transforms.Num());
		}
		Mesh->MarkRenderStateDirty();
	}
	const double DrawMs = (FPlatformTime::Seconds() - DrawStart) * 1000.0;

	SimMsWindow.Add(float(SimMs));
	DrawMsWindow.Add(float(DrawMs));
	EmittedWindow.Add(float(Sim.EmittedThisStep()));
	FrameWindow.Add(Dt);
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
	if (FrameWindow.Num() > 60)
	{
		FrameWindow.RemoveAt(0, FrameWindow.Num() - 60);
	}

	float SimTotal = 0.f;
	float DrawTotal = 0.f;
	float EmittedTotal = 0.f;
	float FrameTotal = 0.f;
	for (int32 I = 0; I < EmittedWindow.Num(); ++I)
	{
		SimTotal += SimMsWindow[I];
		DrawTotal += DrawMsWindow[I];
		EmittedTotal += EmittedWindow[I];
		// The window is the sum of the real frame times, not the count times the last Dt.
		FrameTotal += FrameWindow[I];
	}
	SimMsAvg = SimMsWindow.Num() > 0 ? SimTotal / float(SimMsWindow.Num()) : 0.f;
	DrawMsAvg = DrawMsWindow.Num() > 0 ? DrawTotal / float(DrawMsWindow.Num()) : 0.f;
	EmittedPerSecondAvg = FrameTotal > 0.f ? EmittedTotal / FrameTotal : 0.f;
}

void UMwRainComponent::Clear()
{
	Sim.Reset();
	if (Mesh)
	{
		Mesh->ClearInstances();
		Mesh->MarkRenderStateDirty();
	}
	LastCameraMw = FVector::ZeroVector;
	bCameraSeen = false;
	SimMsWindow.Reset();
	DrawMsWindow.Reset();
	EmittedWindow.Reset();
	FrameWindow.Reset();
	SimMsAvg = 0.f;
	DrawMsAvg = 0.f;
	EmittedPerSecondAvg = 0.f;
}
