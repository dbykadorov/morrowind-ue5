#pragma once

#include "CoreMinimal.h"

// The graphics preset of the run (runtime step 31 portion 3a, decision 4 of the design of 2026-11-03): classic is
// OpenMW 0.48 as it is, remaster runs the weather effects with more particles, soft edges at the depth of the scene
// and a mip bias that smooths the dithered alpha of the ash texture.

namespace MwGfx
{
	struct FSettings
	{
		float ParticleDensity = 1.f; // multiplies the emit rates and the quotas of ash, blight, snow and blizzard
		float RainDensity = 1.f;     // multiplies the rate and the quota of the rain
		float SoftCm = 0.f;          // the fade distance of the soft particles at the scene depth, 0 is hard
		float MipBias = 0.f;         // added to the mip level of a particle texture
		bool bRainOcclusion = false; // no rain under a roof (the height map of the remaster)
		// The particles of the models the cells place (runtime step 31 portion 4b): flames, smoke, steam, mist.
		bool bWorldParticles = true;
		// The softness of those particles at the depth of the scene; 0 is hard.
		float WorldSoftCm = 0.f;
		bool bStormFog = false;      // the volumetric fog of a storm, in the colour of the weather
		float StormFogEmissive = 0.f; // light of the storm fog itself, a factor of its colour, density and extinction
		float StormFogScale = 0.f;   // extinction scale of the volumetric fog of a storm
		// The sky of the probe of runtime step 32 portion 0: UE's volumetric clouds, the scattering of the sun in the
		// fog of the air, the fog of the air outside a storm and the colour grade of the sky. Classic has none of them.
		bool bVolumetricClouds = false;
		bool bLightShafts = false;
		bool bWorldFog = false;
		bool bGrade = false;
		// The materials of runtime step 33: a normal map built from the colour texture and the roughness by the rules of
		// Data/MwMaterialRules. Classic keeps its flat materials.
		bool bMaterials = false;
		// The parallax of runtime step 34: height maps of <cache>/materials/ph on the surfaces of MwHeightScaleOf
		// (mw.gfx.height, -MWHeight=).
		bool bHeight = false;
		// Multiplies the depth of the parallax of every surface (mw.gfx.height_gain, -MWHeightGain=), for tuning by frames.
		float HeightGain = 1.f;
		// The sign of the V axis of the view ray of the parallax in tangent space (mw.gfx.height_vsign, -MWHeightVSign=):
		// +1 when UE's tangent Y runs along +V, as the DirectX normal maps say; -1 flips it, for the A/B that proves it.
		float HeightVSign = 1.f;
		// Multiplies the normal strength of every rule (mw.gfx.normal_gain), for tuning by frames.
		float NormalGain = 1.f;
		// The roughness and specular of the rules (true) or the values of the classic parents, 0.85 and 0.2 (false), so an A/B
		// of the normal maps changes nothing else (mw.gfx.material_shading, -MWMaterialShading=).
		bool bMaterialShading = true;
		// The sign of the roughness range of the rules (runtime step 33 M1c; mw.gfx.rough_sign, -MWRoughSign=): 1 a texel
		// darker than its neighbourhood is rougher, -1 a brighter one is rougher, as the roughness of PBRify says.
		float RoughSign = 1.f;
		// A test normal map of vertical stripes on every surface instead of the built one (mw.gfx.normal_test,
		// -MWNormalTest=): proves that a normal map reaches the frame.
		bool bNormalTest = false;
		// The normal maps as BC5, 1 byte per texel, encoded on the texture task (runtime step 33 M3; mw.gfx.normal_bc5,
		// -MWNormalBc5=): 0 keeps the uncompressed BGRA of the probe for an A/B.
		bool bNormalBc5 = true;
		// Where the learned normal maps come from (runtime step 33 M1; mw.gfx.normal_source, -MWNormalSource=): 0 the luminance
		// of the colour only, 1 DeepBump PNGs of <cache>/materials/db, 2 PBRify PNGs of <cache>/materials/pb; a texture with no
		// PNG there takes the luminance. The preset is PBRify (owner 10.11.2026).
		int32 NormalSource = 2;
		// Lumen global illumination outdoors (runtime step 33, M2): the sky light is occluded and light bounces. Classic
		// and, until the owner's gate, the remaster keep OpenMW's plain ambient (mw.gfx.outdoor_gi, -MWOutdoorGi=).
		bool bOutdoorGi = false;
		// The light of the remaster outdoors (runtime step 33, M2, owner 08.11.2026 "the new light really brings the
		// picture to life"): the sun as a factor of classic's pi lux, the sky light as a factor of classic's ambient, the fog of
		// the air as a factor of the weather table. Classic keeps 1, 1, 1.
		float SunScale = 1.f;
		float SkyScale = 1.f;
		float AirFogScale = 1.f;
		// The share of the sky light Lumen lets through geometry by a clear day; night and storms let it all through
		// (the Boost of Data/MwSkyLook), so their dark sides keep the ambient of classic.
		float SkyLeak = 1.f;
		// The ring of loaded cells around the player, and the fog that ends the view at its edge (runtime step 35, owner
		// 11.11.2026: 3 cells in the remaster). mw.Ring.Radius 0 or more overrides it.
		int32 RingRadius = 2;
		// The distant land of runtime step 35 P3a: the island beyond the ring of loaded cells, low resolution, no collision.
		bool bDistantLand = false;
		// The water of runtime step 37: the ocean of the island gets clearer water with a colour by depth and waves that
		// follow the wind of the weather (World/MwWaterLook). Classic keeps the water of step 35 as it is.
		bool bWater = false;
		// The wind of runtime step 38 G2a: the trees and the bushes of the remaster sway with the wind of the weather
		// (World/MwWind, the _Sway copies of the plant parents). Classic keeps the plants exactly as they are.
		bool bWind = false;
		// The groundcover of runtime step 38 G2d: the grass of a `groundcover=` plugin (Remiros' Groundcover) is
		// drawn as instances of its own meshes, without collision, without shadow and faded with the distance.
		// A classic run has no groundcover plugin at all, so it has no grass (mw.gfx.grass).
		bool bGrass = false;
		// The motion blur of runtime step 38 G2c (owner 16.11.2026, "overall not bad, but there is noticeable blur in
		// motion"):
		// UE's own default is 0.5 and nobody in this project turned it on, so the sway of G2b smears the crowns. The
		// remaster keeps a weaker blur (0.25), the classic has none (0). mw.gfx.motion_blur overrides it, -1 is the preset.
		float MotionBlur = 0.f;
	};

	// The settings of one preset name: "remaster" in any case is the remaster, anything else is the classic.
	FSettings ForPreset(const FString& Preset);

	// The preset of this run: the mw.gfx.preset cvar when it is not empty, else -MWPreset= on the command line,
	// else "classic".
	FString CurrentPreset();

	// The settings of the current preset, with every mw.gfx.* cvar that is 0 or more overriding its own value.
	FSettings Current();
	// Runtime step 38 G2i: r.Shadow.Virtual.AllowScreenOverflowMessages of the run (mw.gfx.shadow_overflow_messages, 0).
	void ApplyShadowOverflowMessages();

	// The extinction scale of the volumetric fog of a storm: 0 when the preset has no storm fog, when the weather is
	// not a storm, when the camera is under water or when the transition of the weather has not started; else the
	// scale of the preset, faded by the transition alpha.
	float StormFogExtinction(const FSettings& Settings, bool bIsStorm, float Alpha, bool bUnderwater);

	// The extinction scale of the fog of the air outside a storm: the value when the preset has this fog and the
	// camera is above water, else 0.
	float WorldFogExtinction(const FSettings& Settings, float Value, bool bUnderwater);
}
