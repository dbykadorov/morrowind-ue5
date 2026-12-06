#include "World/MwGfx.h"

#include "HAL/IConsoleManager.h"
#include "MwLog.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

// The preset of the graphics and one switch per effect of it (runtime step 31 portion 3a). A value of -1 means
// "as the preset"; 0 or more overrides that one value of the preset, so a single effect can be measured alone.
static TAutoConsoleVariable<FString> GMwGfxPreset(TEXT("mw.gfx.preset"), TEXT(""),
	TEXT("The graphics preset of the weather effects: classic or remaster. Empty is the -MWPreset= of the command line."));
static TAutoConsoleVariable<float> GMwGfxDensity(TEXT("mw.gfx.particle_density"), -1.f,
	TEXT("Multiplies the emit rates and the quotas of the weather effects (-1 is the preset)."));
static TAutoConsoleVariable<float> GMwGfxSoft(TEXT("mw.gfx.soft_particles"), -1.f,
	TEXT("The fade distance of the soft particles in cm (-1 is the preset, 0 is hard)."));
static TAutoConsoleVariable<float> GMwGfxMipBias(TEXT("mw.gfx.particle_mip_bias"), -1.f,
	TEXT("The mip bias added to the texture of a particle (-1 is the preset)."));
static TAutoConsoleVariable<int32> GMwGfxRainOcclusion(TEXT("mw.gfx.rain_occlusion"), -1,
	TEXT("Rain under a roof in the remaster (-1 is the preset, 0 off, 1 on)."));
static TAutoConsoleVariable<int32> GMwGfxStormFog(TEXT("mw.gfx.storm_fog"), -1,
	TEXT("The volumetric fog of a storm in the remaster (-1 is the preset, 0 off, 1 on)."));
static TAutoConsoleVariable<int32> GMwGfxWorldParticles(TEXT("mw.gfx.world_particles"), 1,
	TEXT("The particles of the models the cells place (-1 is the preset, 0 turns them off in every preset)."));
static TAutoConsoleVariable<float> GMwGfxWorldSoft(TEXT("mw.gfx.world_soft"), -1.f,
	TEXT("The fade distance of the particles of the cells in cm (-1 is the preset, 0 is hard)."));
static TAutoConsoleVariable<float> GMwGfxStormFogEmissive(TEXT("mw.gfx.storm_fog_emissive"), -1.f,
	TEXT("The light of the volumetric storm fog itself (-1 is the preset, 0 or more overrides it)."));
static TAutoConsoleVariable<float> GMwGfxStormFogScale(TEXT("mw.gfx.storm_fog_scale"), -1.f,
	TEXT("The extinction scale of the volumetric storm fog (-1 is the preset, 0 or more overrides it)."));
static TAutoConsoleVariable<int32> GMwGfxClouds(TEXT("mw.gfx.clouds"), -1,
	TEXT("The volumetric clouds of the sky (-1 is the preset, 0 off, 1 on)."));
static TAutoConsoleVariable<int32> GMwGfxShafts(TEXT("mw.gfx.shafts"), -1,
	TEXT("The light shafts of the sun in the fog of the air (-1 is the preset, 0 off, 1 on)."));
static TAutoConsoleVariable<int32> GMwGfxWorldFog(TEXT("mw.gfx.world_fog"), -1,
	TEXT("The volumetric fog of the air outside a storm (-1 is the preset, 0 off, 1 on)."));
static TAutoConsoleVariable<int32> GMwGfxGrade(TEXT("mw.gfx.grade"), -1,
	TEXT("The colour grade of the sky (-1 is the preset, 0 off, 1 on)."));
static TAutoConsoleVariable<float> GMwGfxHeightGain(TEXT("mw.gfx.height_gain"), -1.f,
	TEXT("Multiplies the depth of the parallax (-1 keeps 1); materials made after the change take it."));
static TAutoConsoleVariable<float> GMwGfxHeightVSign(TEXT("mw.gfx.height_vsign"), 0.f,
	TEXT("Sign of the V axis of the parallax: 1 or -1; 0 keeps the preset (1); materials made after the change take it."));
static TAutoConsoleVariable<float> GMwGfxNormalGain(TEXT("mw.gfx.normal_gain"), -1.f,
	TEXT("Multiplies the normal strength of the surfaces (-1 is the preset); materials made after the change take it."));
static TAutoConsoleVariable<int32> GMwGfxMaterialShading(TEXT("mw.gfx.material_shading"), -1,
	TEXT("Roughness and specular of the material rules (1) or of the classic parents (0); -1 is the preset."));
static TAutoConsoleVariable<int32> GMwGfxRoughSign(TEXT("mw.gfx.rough_sign"), 0,
	TEXT("Sign of the roughness range of the material rules: 1 darker is rougher, -1 brighter is rougher; 0 keeps the preset."));
static TAutoConsoleVariable<int32> GMwGfxNormalTest(TEXT("mw.gfx.normal_test"), -1,
	TEXT("A test normal map of stripes on every surface (1) instead of the built one; -1 is off."));
static TAutoConsoleVariable<int32> GMwGfxNormalBc5(TEXT("mw.gfx.normal_bc5"), -1,
	TEXT("Normal maps as BC5 (1) or uncompressed BGRA (0) for textures loaded after the change; -1 keeps the preset (BC5)"));
static TAutoConsoleVariable<int32> GMwGfxNormalSource(TEXT("mw.gfx.normal_source"), -1,
	TEXT("Source of the learned normal maps for textures loaded after the change: 0 luminance, 1 DeepBump (materials/db), 2 PBRify (materials/pb); -1 keeps the preset (2)"));
static TAutoConsoleVariable<int32> GMwGfxOutdoorGi(TEXT("mw.gfx.outdoor_gi"), -1,
	TEXT("Lumen global illumination outdoors (1) or the plain ambient of OpenMW (0); -1 is the preset."));
static TAutoConsoleVariable<int32> GMwGfxMaterials(TEXT("mw.gfx.materials"), -1,
	TEXT("The normal maps and roughness of the surfaces (-1 is the preset, 0 off, 1 on); cells loaded after the change take it."));
static TAutoConsoleVariable<int32> GMwGfxDistantLand(TEXT("mw.gfx.distant"), -1,
	TEXT("1 shows the distant land beyond the ring, 0 hides it, -1 takes the preset"));
static TAutoConsoleVariable<int32> GMwGfxWater(TEXT("mw.gfx.water"), -1,
	TEXT("The water look of runtime step 37: 1 the clearer water and the waves by the wind, 0 the water of step 35, -1 the preset"));
static TAutoConsoleVariable<int32> GMwGfxWind(TEXT("mw.gfx.wind"), -1,
	TEXT("The wind of runtime step 38: 1 the flora of the remaster sways, 0 nothing moves, -1 the preset"));
static TAutoConsoleVariable<int32> GMwGfxGrass(TEXT("mw.gfx.grass"), -1,
	TEXT("The groundcover of runtime step 38 G2d: 1 the grass of a groundcover= plugin is drawn, 0 it is not, -1 the preset"));
static TAutoConsoleVariable<float> GMwGfxMotionBlur(TEXT("mw.gfx.motion_blur"), -1.f,
	TEXT("The motion blur of the camera of runtime step 38 G2c: 0.25 the remaster, 0 none; -1 takes the preset"));
static TAutoConsoleVariable<int32> GMwGfxShadowOverflow(TEXT("mw.gfx.shadow_overflow_messages"), 0,
	TEXT("Runtime step 38 G2i: 1 lets the engine print the yellow VSM warning about the non-Nanite marking job "
		"queue overflow on screen, 0 keeps it out of the packaged game (r.Shadow.Virtual.AllowScreenOverflowMessages)."));
static TAutoConsoleVariable<int32> GMwGfxHeight(TEXT("mw.gfx.height"), -1,
	TEXT("The parallax of stone, masonry and pavement (-1 is the preset, 0 off, 1 on); cells loaded after the change take it."));

namespace MwGfx
{
	/* Runtime step 38 G2i: the yellow engine warning about the non-Nanite marking queue of the virtual shadow map is a
	   diagnostic, not a setting of the game. In the packaged build it is off by default; the counter of what still
	   fills the queue is written to the log by UMwWorldSubsystem::UpdateShadows. */
	void ApplyShadowOverflowMessages()
	{
		const int32 Allowed = GMwGfxShadowOverflow.GetValueOnGameThread();
		IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Shadow.Virtual.AllowScreenOverflowMessages"));
		if (CVar && CVar->GetInt() != Allowed)
		{
			CVar->Set(Allowed);
			UE_LOG(LogMw, Display, TEXT("gfx: r.Shadow.Virtual.AllowScreenOverflowMessages = %d (mw.gfx.shadow_overflow_messages)"), Allowed);
			}
		}

	FSettings ForPreset(const FString& Preset)
	{
		FSettings Settings;
		if (Preset.ToLower() == TEXT("remaster"))
		{
			// The owner's choice of 05.11.2026 on frames of moving particles: storms 1.0 and fog 2, the rain keeps 1.5.
			Settings.ParticleDensity = 1.f;
			Settings.RainDensity = 1.5f;
			Settings.SoftCm = 150.f;
			Settings.MipBias = 4.f;
			Settings.bRainOcclusion = true;
			Settings.bStormFog = true;
			Settings.StormFogScale = 2.f;
			Settings.StormFogEmissive = 3.f;
			Settings.WorldSoftCm = 30.f;
			Settings.bVolumetricClouds = true;
			Settings.bLightShafts = true;
			Settings.bWorldFog = true;
			Settings.bGrade = true;
			Settings.bMaterials = true;
			Settings.bHeight = true;
			// Runtime step 33, M2: Lumen outdoors and a sun that outshines the sky.
			Settings.bOutdoorGi = true;
			Settings.SunScale = 4.f;
			Settings.SkyScale = 0.6f;
			Settings.AirFogScale = 0.5f;
			Settings.SkyLeak = 0.25f;
			// Runtime step 35: the view three cells far.
			Settings.RingRadius = 3;
			// Runtime step 35, P3a: the island beyond that ring as one low resolution mesh.
			Settings.bDistantLand = true;
			// Runtime step 37: the water of the remaster (World/MwWaterLook).
			Settings.bWater = true;
			// Runtime step 38 G2a: the wind of the weather rocks the trees and the bushes (World/MwWind).
			Settings.bWind = true;
			// Runtime step 38 G2d: the grass of the mod Remiros' Groundcover, connected by config/mods.cfg (groundcover=).
			Settings.bGrass = true;
			// Runtime step 38 G2c: the blur of a moving camera, weaker than UE's default of 0.5 (owner 16.11.2026).
			Settings.MotionBlur = 0.25f;
			// Runtime step 33, M1c (owner 10.11.2026 on frames with the PBRify normals): the roughness and specular of the
			// rules, with the sign of PBRify's roughness: a texel brighter than its neighbourhood is rougher.
			Settings.bMaterialShading = true;
			Settings.RoughSign = -1.f;
		}
		return Settings;
	}

	FString CurrentPreset()
	{
		const FString FromCvar = GMwGfxPreset.GetValueOnGameThread();
		if (!FromCvar.IsEmpty())
		{
			return FromCvar;
		}
		FString FromCommand;
		if (FParse::Value(FCommandLine::Get(), TEXT("-MWPreset="), FromCommand) && !FromCommand.IsEmpty())
		{
			return FromCommand;
		}
		return TEXT("classic");
	}

	FSettings Current()
	{
		FSettings Settings = ForPreset(CurrentPreset());
		const float Density = GMwGfxDensity.GetValueOnGameThread();
		if (Density >= 0.f)
		{
			Settings.ParticleDensity = Density;
			Settings.RainDensity = Density;
		}
		const float Soft = GMwGfxSoft.GetValueOnGameThread();
		if (Soft >= 0.f)
		{
			Settings.SoftCm = Soft;
		}
		const float MipBias = GMwGfxMipBias.GetValueOnGameThread();
		if (MipBias >= 0.f)
		{
			Settings.MipBias = MipBias;
		}
		const int32 RainOcclusion = GMwGfxRainOcclusion.GetValueOnGameThread();
		if (RainOcclusion >= 0)
		{
			Settings.bRainOcclusion = RainOcclusion != 0;
		}
		const int32 StormFog = GMwGfxStormFog.GetValueOnGameThread();
		if (StormFog >= 0)
		{
			Settings.bStormFog = StormFog != 0;
		}
		const int32 WorldParticles = GMwGfxWorldParticles.GetValueOnGameThread();
		if (WorldParticles >= 0)
		{
			Settings.bWorldParticles = WorldParticles != 0;
		}
		const float WorldSoft = GMwGfxWorldSoft.GetValueOnGameThread();
		if (WorldSoft >= 0.f)
		{
			Settings.WorldSoftCm = WorldSoft;
		}
		const float StormFogEmissive = GMwGfxStormFogEmissive.GetValueOnGameThread();
		if (StormFogEmissive >= 0.f)
		{
			Settings.StormFogEmissive = StormFogEmissive;
		}
		const float StormFogScale = GMwGfxStormFogScale.GetValueOnGameThread();
		if (StormFogScale >= 0.f)
		{
			Settings.StormFogScale = StormFogScale;
		}
		const int32 Clouds = GMwGfxClouds.GetValueOnGameThread();
		if (Clouds >= 0)
		{
			Settings.bVolumetricClouds = Clouds != 0;
		}
		const int32 Shafts = GMwGfxShafts.GetValueOnGameThread();
		if (Shafts >= 0)
		{
			Settings.bLightShafts = Shafts != 0;
		}
		const int32 WorldFog = GMwGfxWorldFog.GetValueOnGameThread();
		if (WorldFog >= 0)
		{
			Settings.bWorldFog = WorldFog != 0;
		}
		const int32 Grade = GMwGfxGrade.GetValueOnGameThread();
		if (Grade >= 0)
		{
			Settings.bGrade = Grade != 0;
		}
		int32 Materials = GMwGfxMaterials.GetValueOnGameThread();
		// -MWMaterials= on the command line: the first cells of a run load before -ExecCmds sets the cvar.
		if (Materials < 0 && !FParse::Value(FCommandLine::Get(), TEXT("-MWMaterials="), Materials))
		{
			Materials = -1;
		}
		if (Materials >= 0)
		{
			Settings.bMaterials = Materials != 0;
		}
		const int32 DistantLand = GMwGfxDistantLand.GetValueOnGameThread();
		if (DistantLand >= 0)
		{
			Settings.bDistantLand = DistantLand != 0;
		}
		const int32 Water = GMwGfxWater.GetValueOnGameThread();
		if (Water >= 0)
		{
			Settings.bWater = Water != 0;
		}
		const int32 Wind = GMwGfxWind.GetValueOnGameThread();
		if (Wind >= 0)
		{
			Settings.bWind = Wind != 0;
		}
		const int32 Grass = GMwGfxGrass.GetValueOnGameThread();
		if (Grass >= 0)
		{
			Settings.bGrass = Grass != 0;
		}
		const float MotionBlur = GMwGfxMotionBlur.GetValueOnGameThread();
		if (MotionBlur >= 0.f)
		{
			Settings.MotionBlur = MotionBlur;
		}
		int32 Height = GMwGfxHeight.GetValueOnGameThread();
		// -MWHeight= on the command line: the first cells of a run load before -ExecCmds sets the cvar.
		if (Height < 0 && !FParse::Value(FCommandLine::Get(), TEXT("-MWHeight="), Height))
		{
			Height = -1;
		}
		if (Height >= 0)
		{
			Settings.bHeight = Height != 0;
		}
		float HeightGain = GMwGfxHeightGain.GetValueOnGameThread();
		if (HeightGain < 0.f && !FParse::Value(FCommandLine::Get(), TEXT("-MWHeightGain="), HeightGain))
		{
			HeightGain = -1.f;
		}
		if (HeightGain >= 0.f)
		{
			Settings.HeightGain = HeightGain;
		}
		float HeightVSign = GMwGfxHeightVSign.GetValueOnGameThread();
		if (HeightVSign == 0.f && !FParse::Value(FCommandLine::Get(), TEXT("-MWHeightVSign="), HeightVSign))
		{
			HeightVSign = 0.f;
		}
		if (HeightVSign != 0.f)
		{
			Settings.HeightVSign = HeightVSign > 0.f ? 1.f : -1.f;
		}
		float NormalGain = GMwGfxNormalGain.GetValueOnGameThread();
		if (NormalGain < 0.f && !FParse::Value(FCommandLine::Get(), TEXT("-MWNormalGain="), NormalGain))
		{
			NormalGain = -1.f;
		}
		if (NormalGain >= 0.f)
		{
			Settings.NormalGain = NormalGain;
		}
		int32 Shading = GMwGfxMaterialShading.GetValueOnGameThread();
		if (Shading < 0 && !FParse::Value(FCommandLine::Get(), TEXT("-MWMaterialShading="), Shading))
		{
			Shading = -1;
		}
		if (Shading >= 0)
		{
			Settings.bMaterialShading = Shading != 0;
		}
		int32 RoughSign = GMwGfxRoughSign.GetValueOnGameThread();
		if (RoughSign == 0)
		{
			FParse::Value(FCommandLine::Get(), TEXT("-MWRoughSign="), RoughSign);
		}
		if (RoughSign == 1 || RoughSign == -1)
		{
			Settings.RoughSign = static_cast<float>(RoughSign);
		}
		int32 NormalTest = GMwGfxNormalTest.GetValueOnGameThread();
		if (NormalTest < 0 && !FParse::Value(FCommandLine::Get(), TEXT("-MWNormalTest="), NormalTest))
		{
			NormalTest = -1;
		}
		if (NormalTest >= 0)
		{
			Settings.bNormalTest = NormalTest != 0;
		}
		int32 NormalBc5 = GMwGfxNormalBc5.GetValueOnGameThread();
		if (NormalBc5 < 0 && !FParse::Value(FCommandLine::Get(), TEXT("-MWNormalBc5="), NormalBc5))
		{
			NormalBc5 = -1;
		}
		if (NormalBc5 >= 0)
		{
			Settings.bNormalBc5 = NormalBc5 != 0;
		}
		int32 NormalSource = GMwGfxNormalSource.GetValueOnGameThread();
		if (NormalSource < 0 && !FParse::Value(FCommandLine::Get(), TEXT("-MWNormalSource="), NormalSource))
		{
			NormalSource = -1;
		}
		if (NormalSource == 0 || NormalSource == 1 || NormalSource == 2)
		{
			Settings.NormalSource = NormalSource;
		}
		int32 OutdoorGi = GMwGfxOutdoorGi.GetValueOnGameThread();
		if (OutdoorGi < 0 && !FParse::Value(FCommandLine::Get(), TEXT("-MWOutdoorGi="), OutdoorGi))
		{
			OutdoorGi = -1;
		}
		if (OutdoorGi >= 0)
		{
			Settings.bOutdoorGi = OutdoorGi != 0;
		}
		return Settings;
	}

	float StormFogExtinction(const FSettings& Settings, bool bIsStorm, float Alpha, bool bUnderwater)
	{
		if (!Settings.bStormFog || !bIsStorm || bUnderwater || Alpha <= 0.f)
		{
			return 0.f;
		}
		return Settings.StormFogScale * FMath::Min(Alpha, 1.f);
	}

	float WorldFogExtinction(const FSettings& Settings, float Value, bool bUnderwater)
	{
		if (!Settings.bWorldFog || bUnderwater)
		{
			return 0.f;
		}
		return Value;
	}
}
