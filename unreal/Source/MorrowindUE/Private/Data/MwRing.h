#pragma once

#include "CoreMinimal.h"

namespace MwRing
{
	// Cells of the square of the given radius around Center that exist in the scene, nearest first.
	TArray<FIntPoint> Wanted(FIntPoint Center, int32 Radius, const TSet<FIntPoint>& SceneCells);
	// Cells of Loaded that lie outside the square of KeepRadius around Center.
	TArray<FIntPoint> Outside(FIntPoint Center, int32 KeepRadius, const TArray<FIntPoint>& Loaded);
	// The radius of the ring: mw.Ring.Radius when it is 0 or more, else the RingRadius of the graphics preset.
	int32 Radius();
	// The radius beyond which cells are unloaded: mw.Ring.KeepRadius when it is 0 or more, else Radius() + 1.
	int32 KeepRadius();
}
