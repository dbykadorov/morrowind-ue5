#pragma once

#include "CoreMinimal.h"
#include "Data/MwCellDoc.h"

// Parameters of the UE height fog for an interior: Density is the component's FogDensity (the engine divides it
// by 1000 and integrates it along the ray); distances in cm. Not enabled: no fog.
struct FMwFogSettings
{
	bool bEnabled = false;
	double StartCm = 0.0;
	double EndCm = 0.0;
	double Density = 0.0;
};

// The environment of an interior on the interior map: the map's sky light, directional light, height fog and
// post process volume take the cell's values; water is a plane spawned here.
namespace MwInteriorEnvironment
{
	// OpenMW's default viewing distance (settings [Camera] viewing distance), Morrowind units: the "viewDistance"
	// of its interior fog.
	constexpr double ViewDistanceMw = 7168.0;
	// Every texel of the sky light's cube on the interior map (/Engine/EngineResources/GrayLightTextureCube),
	// linear, measured by exporting the cube to HDR.
	constexpr double SkyCubeValue = 0.7734375;

	// OpenMW (fogmanager.cpp): density 0 is no fog; otherwise linear fog from viewDistance * (1 - density) to
	// viewDistance. The UE fog is exponential: uniform in height (falloff 0), it starts where OpenMW's starts, stops
	// thickening at viewDistance, and its density fits the linear ramp by least squares (1 - exp(-1.628 t) against
	// t over the ramp, opacity 0.80 at its end). Density over 1 is clamped to 1 (fog from the camera on).
	FMwFogSettings Fog(double CellFogDensity);
	// Fog amount of OpenMW at a distance (0 clear, 1 fog colour).
	double OpenMwFog(double CellFogDensity, double DistanceCm);
	// Opacity of the UE height fog with these settings at a distance straight ahead (HeightFogCommon.ush, falloff 0).
	double FogOpacity(const FMwFogSettings& Settings, double DistanceCm);

	// The look of interiors, mw.Light.Look: 0 "openmw" (runtime step 4: no Lumen GI, the sky light is the ambient of
	// every surface, exposure fixed at 1), 1 "unreal" (Lumen GI with a fill for the cell ambient that GI cannot
	// occlude). Read when an environment is applied; mw.light_views and the console change it between frames.
	int32 Look();

	// Sky light = ambient, directional light = sunlight from straight above without shadows, height fog = fog colour
	// and density; with a water height, a water plane over the cell's bounds plus 2000 cm; an unbound post process
	// volume of the look (see Look()) and its fill of the cell ambient. With the "unreal" look and
	// mw.Light.InteriorMegaLights 1 it also turns MegaLights on for the cell (MwSetMegaLights); the island turns it off.
	// Destroys the interior environment actors of the world (the look volume, the underwater volume, the water plane
	// and the fill light). Called at the start of Apply.
	void Clear(UWorld* World, bool bPreserveUnderwater = false);
	void Apply(UWorld* World, const FMwInteriorEnv& Env, const FBox& CellBounds, double PlacementZ = 0.0);
	// Applies the look of the interior of the world again (a mw.Light.Look cvar changed while the cell stands).
	void Reapply(UWorld* World);
	// The post process volume of the interior map is the underwater look (the look volume of Apply stays on).
	void SetUnderwater(UWorld* World, bool bUnderwater);
}
