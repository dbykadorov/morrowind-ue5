#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "MwRainOcclusion.generated.h"

class UMaterialInstanceDynamic;
class USceneCaptureComponent2D;
class UTextureRenderTarget2D;

// The rain occlusion of the remaster (runtime step 31 portion 3c): a top down depth picture of the scene around the
// camera, taken now and then, that the material of the drops reads to hide a drop under a roof or a tree. Classic
// never builds the component, so its material keeps OcclusionOn 0.
namespace MwRainOcclusion
{
	constexpr float ExtentCm = 3000.f;     // half side of the picture
	constexpr float MoveCm = 750.f;        // the camera moved this far from the last picture: a new one
	constexpr float IntervalSeconds = 2.f; // a new picture anyway: cells stream in around the camera
	constexpr float CaptureAboveCm = 6000.f;
	constexpr int32 Size = 512;

	// A new picture is due: none yet, or the camera moved MoveCm in the ground plane, or IntervalSeconds passed.
	bool NeedsCapture(bool bHavePicture, const FVector& LastCamera, const FVector& Camera, float SecondsSince);

	// The opacity factor of the material: 1 above the surface, 0 from 16 cm below it. For the test of the formula.
	float Visibility(float SurfaceZ, float DropZ);
}

UCLASS()
class UMwRainOcclusion : public USceneComponent
{
	GENERATED_BODY()

public:
	// One frame: a new picture when it is due, and with it the parameters of the material of the drops. The material
	// parameters change only with a new picture, so the drops stay right between the pictures.
	void Update(float Dt, const FVector& CameraUe, UMaterialInstanceDynamic* Material, const TArray<AActor*>& HiddenActors);

	// A weather that wants no occlusion: the material stops reading the picture.
	void TurnOff(UMaterialInstanceDynamic* Material);

	// The game thread time of the last CaptureScene call, in ms, and how many pictures were taken.
	float LastCaptureMs() const { return CaptureMs; }
	int32 CaptureCount() const { return Captures; }
	// The surface the picture sees right under the camera of the last picture: world Z in cm, for mw.particles only,
	// it reads the render target back and waits for the render thread.
	float SurfaceZUnderCamera() const;

private:
	UPROPERTY()
	TObjectPtr<UTextureRenderTarget2D> Target;
	UPROPERTY()
	TObjectPtr<USceneCaptureComponent2D> Capture;

	FVector LastCamera = FVector::ZeroVector;
	float LastTopZ = 0.f;
	float SecondsSincePicture = 0.f;
	float CaptureMs = 0.f;
	int32 Captures = 0;
	bool bLogged = false;
};
