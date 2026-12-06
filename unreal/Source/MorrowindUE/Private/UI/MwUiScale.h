#pragma once

#include "CoreMinimal.h"

/* The scale of the interface (spec 3.4 of runtime step 21): whole and half steps by the height of the screen,
   720 lines = 1.0, times the multiplier the player sets.

   The engine's own scale of the game UI layer is made 1.0 at every resolution in unreal/Config/DefaultEngine.ini
   ([/Script/Engine.UserInterfaceSettings], a flat UIScaleCurve), so the scale of this file is the only one that
   reaches our widgets: one SDPIScaler at the root of UI/MwUiSubsystem.cpp multiplies everything under it. */

// The height of the screen that draws the interface at its bitmap size.
inline constexpr float MwUiBaseHeight = 720.0f;

// max(1, round(height / 720) in half steps) * UserScale. A screen shorter than 720 lines still draws at 1.0:
// half a bitmap font is not readable, and the game's own interface never shrank below its own size.
float MwUiScaleForHeight(float ViewportHeight, float UserScale);

// The same rule for the viewport of a world (its size in pixels, 720 when there is no viewport yet).
float MwUiScaleForWorld(const class UWorld* World);

// mw.UI.Scale: the multiplier of the player (spec 4: "plus a multiplier setting").
float MwUiUserScale();
void SetMwUiUserScale(float Value);
