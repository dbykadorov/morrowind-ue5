#include "UI/MwUiScale.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "UnrealClient.h"

// The multiplier of the player, on top of the step the height of the screen gives (spec 3.4).
static TAutoConsoleVariable<float> CVarUiScale(TEXT("mw.UI.Scale"), 1.0f,
	TEXT("Multiplier of the interface scale on top of the step by the height of the screen (720 lines = 1.0)"),
	ECVF_Default);

float MwUiScaleForHeight(float ViewportHeight, float UserScale)
{
	// Half steps: 720 -> 1.0, 1080 -> 1.5, 1440 -> 2.0, 2160 -> 3.0. Below 720 the interface keeps its size.
	const float Steps = FMath::RoundToFloat(ViewportHeight / MwUiBaseHeight * 2.0f) / 2.0f;
	return FMath::Max(1.0f, Steps) * UserScale;
}

float MwUiScaleForWorld(const UWorld* World)
{
	const UGameViewportClient* VC = World ? World->GetGameViewport() : nullptr;
	const FIntPoint Size = VC && VC->Viewport ? VC->Viewport->GetSizeXY() : FIntPoint(1280, 720);
	return MwUiScaleForHeight(static_cast<float>(Size.Y), MwUiUserScale());
}

float MwUiUserScale()
{
	return FMath::Max(0.01f, CVarUiScale.GetValueOnAnyThread());
}

void SetMwUiUserScale(float Value)
{
	CVarUiScale->Set(Value, ECVF_SetByConsole);
}
