#include "World/MwRainOcclusion.h"

#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MwLog.h"
#include "TextureResource.h"

// A check of the material: a big value puts every drop under the surface, so the rain must disappear.
static TAutoConsoleVariable<float> GMwRainOcclusionBias(TEXT("mw.gfx.rain_occlusion_bias"), 0.f,
	TEXT("Added to the height of the surface in the rain occlusion, in cm."));

bool MwRainOcclusion::NeedsCapture(bool bHavePicture, const FVector& LastCamera, const FVector& Camera, float SecondsSince)
{
	if (!bHavePicture)
	{
		return true;
	}
	// Only the motion in the ground plane counts: a camera that climbs a hill keeps its picture.
	const FVector Delta = Camera - LastCamera;
	const double Ground = FMath::Sqrt(double(Delta.X * Delta.X + Delta.Y * Delta.Y));
	if (Ground >= MoveCm)
	{
		return true;
	}
	return SecondsSince >= IntervalSeconds;
}

float UMwRainOcclusion::SurfaceZUnderCamera() const
{
	FTextureRenderTargetResource* Resource = Target ? Target->GameThread_GetRenderTargetResource() : nullptr;
	if (!Resource || Captures == 0)
	{
		return 0.f;
	}
	TArray<FLinearColor> Pixels;
	FReadSurfaceDataFlags Flags(RCM_MinMax);
	Flags.SetLinearToGamma(false);
	const int32 Middle = MwRainOcclusion::Size / 2;
	Resource->ReadLinearColorPixels(Pixels, Flags, FIntRect(Middle, Middle, Middle + 1, Middle + 1));
	return Pixels.Num() > 0 ? LastTopZ - Pixels[0].R : 0.f;
}

float MwRainOcclusion::Visibility(float SurfaceZ, float DropZ)
{
	// The same formula as the material: the drop is whole above the surface of the picture, and gone 16 cm under it.
	return 1.f - FMath::Clamp((SurfaceZ - DropZ) / 16.f, 0.f, 1.f);
}

void UMwRainOcclusion::Update(float Dt, const FVector& CameraUe, UMaterialInstanceDynamic* Material, const TArray<AActor*>& HiddenActors)
{
	if (!Material || Dt <= 0.f)
	{
		return;
	}

	if (!Target)
	{
		Target = NewObject<UTextureRenderTarget2D>(this, TEXT("MwRainOcclusionTarget"));
		Target->InitCustomFormat(MwRainOcclusion::Size, MwRainOcclusion::Size, PF_R32_FLOAT, /*bInForceLinearGamma =*/ true);
		// Nothing was seen: a depth so big that no drop is ever under a surface.
		Target->ClearColor = FLinearColor(1e6f, 0.f, 0.f, 0.f);
		Target->Filter = TF_Nearest;
		Target->AddressX = TA_Clamp;
		Target->AddressY = TA_Clamp;
	}
	if (!Capture)
	{
		Capture = NewObject<USceneCaptureComponent2D>(this, TEXT("MwRainOcclusionCapture"));
		Capture->SetupAttachment(this);
		Capture->ProjectionType = ECameraProjectionMode::Orthographic;
		Capture->OrthoWidth = 2.f * MwRainOcclusion::ExtentCm;
		Capture->CaptureSource = ESceneCaptureSource::SCS_SceneDepth;
		Capture->bCaptureEveryFrame = false;
		Capture->bCaptureOnMovement = false;
		Capture->bAlwaysPersistRenderingState = false;
		Capture->TextureTarget = Target;
		Capture->SetWorldRotation(FRotator(-90.f, 0.f, 0.f));
		// The picture is the surface of the world only: no sky, no fog, no light, no particles.
		Capture->ShowFlags.SetAtmosphere(false);
		Capture->ShowFlags.SetFog(false);
		Capture->ShowFlags.SetVolumetricFog(false);
		Capture->ShowFlags.SetBloom(false);
		Capture->ShowFlags.SetMotionBlur(false);
		Capture->ShowFlags.SetDynamicShadows(false);
		Capture->ShowFlags.SetLumenGlobalIllumination(false);
		Capture->ShowFlags.SetLumenReflections(false);
		Capture->ShowFlags.SetLighting(false);
		Capture->ShowFlags.SetParticles(false);
		Capture->ShowFlags.SetTranslucency(false);
		Capture->RegisterComponent();
	}

	SecondsSincePicture += Dt;
	if (!MwRainOcclusion::NeedsCapture(Captures > 0, LastCamera, CameraUe, SecondsSincePicture))
	{
		return;
	}

	// The dome of the sky and the drops themselves would be the surface of the picture.
	Capture->HiddenActors.Reset();
	for (AActor* Actor : HiddenActors)
	{
		if (Actor && !Capture->HiddenActors.Contains(Actor))
		{
			Capture->HiddenActors.Add(Actor);
		}
	}

	const FVector CaptureLocation(CameraUe.X, CameraUe.Y, CameraUe.Z + MwRainOcclusion::CaptureAboveCm);
	Capture->SetWorldLocation(CaptureLocation);
	const double Start = FPlatformTime::Seconds();
	Capture->CaptureScene();
	CaptureMs = float((FPlatformTime::Seconds() - Start) * 1000.0);
	LastCamera = CameraUe;
	SecondsSincePicture = 0.f;
	++Captures;

	// The material reads the picture only while it is the one of this camera: the parameters do not change between
	// two captures, so the drops stay right while the picture is the right one.
	Material->SetScalarParameterValue(TEXT("OcclusionOn"), 1.f);
	LastTopZ = float(CaptureLocation.Z);
	Material->SetScalarParameterValue(TEXT("OcclusionTopZ"), LastTopZ + GMwRainOcclusionBias.GetValueOnGameThread());
	Material->SetScalarParameterValue(TEXT("OcclusionExtentCm"), MwRainOcclusion::ExtentCm);
	Material->SetVectorParameterValue(TEXT("OcclusionCenter"), FLinearColor(CaptureLocation.X, CaptureLocation.Y, 0.f, 1.f));
	Material->SetTextureParameterValue(TEXT("OcclusionMap"), Target);

	if (!bLogged)
	{
		bLogged = true;
		UE_LOG(LogMw, Display, TEXT("rain_occlusion size=%d extent=%.0f"), MwRainOcclusion::Size, MwRainOcclusion::ExtentCm);
	}
}

void UMwRainOcclusion::TurnOff(UMaterialInstanceDynamic* Material)
{
	if (Material)
	{
		Material->SetScalarParameterValue(TEXT("OcclusionOn"), 0.f);
	}
}
