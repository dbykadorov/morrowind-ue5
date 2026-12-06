#include "Data/MwParticleSim.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "Misc/AutomationTest.h"
#include "Tests/MwTestUtil.h"
#include "UObject/UObjectGlobals.h"
#include "World/MwClouds.h"
#include "World/MwGfx.h"

// The graphics preset of the run and the switches on top of it (runtime step 31 portions 3a and 3b, decision 4 of
// the design of 2026-11-03). The numbers are the ones of the spec: remaster is 1.5 times the particles, 150 cm of
// soft edges, a mip bias of 4 and a volumetric storm fog; classic is OpenMW 0.48, nothing more.

namespace
{
	// A console variable of the graphics, set by the test and put back to the value it had when the guard was built,
	// whatever the test returns.
	class FGfxCvarGuard
	{
	public:
		explicit FGfxCvarGuard(const TCHAR* Name)
		{
			Variable = IConsoleManager::Get().FindConsoleVariable(Name);
			if (Variable)
			{
				Old = Variable->GetString();
			}
		}

		~FGfxCvarGuard()
		{
			if (Variable)
			{
				Variable->Set(*Old);
			}
		}

		bool Set(const TCHAR* Value) const
		{
			if (!Variable)
			{
				return false;
			}
			Variable->Set(Value);
			return true;
		}

		bool Found() const { return Variable != nullptr; }

	private:
		IConsoleVariable* Variable = nullptr;
		FString Old;
	};

	void CheckClassic(FAutomationTestBase& Test, const FString& Name, const MwGfx::FSettings& S)
	{
		Test.TestEqual(FString::Printf(TEXT("%s density"), *Name), S.ParticleDensity, 1.f);
		Test.TestEqual(FString::Printf(TEXT("%s rain density"), *Name), S.RainDensity, 1.f);
		Test.TestEqual(FString::Printf(TEXT("%s soft"), *Name), S.SoftCm, 0.f);
		Test.TestEqual(FString::Printf(TEXT("%s storm fog emissive"), *Name), S.StormFogEmissive, 0.f);
		Test.TestEqual(FString::Printf(TEXT("%s mip bias"), *Name), S.MipBias, 0.f);
		Test.TestEqual(FString::Printf(TEXT("%s rain occlusion"), *Name), S.bRainOcclusion, false);
		Test.TestEqual(FString::Printf(TEXT("%s storm fog"), *Name), S.bStormFog, false);
		Test.TestEqual(FString::Printf(TEXT("%s storm fog scale"), *Name), S.StormFogScale, 0.f);
		Test.TestEqual(FString::Printf(TEXT("%s world particles"), *Name), S.bWorldParticles, true);
		Test.TestEqual(FString::Printf(TEXT("%s world soft"), *Name), S.WorldSoftCm, 0.f);
		Test.TestEqual(FString::Printf(TEXT("%s volumetric clouds"), *Name), S.bVolumetricClouds, false);
		Test.TestEqual(FString::Printf(TEXT("%s light shafts"), *Name), S.bLightShafts, false);
		Test.TestEqual(FString::Printf(TEXT("%s world fog"), *Name), S.bWorldFog, false);
		Test.TestEqual(FString::Printf(TEXT("%s grade"), *Name), S.bGrade, false);
		Test.TestEqual(FString::Printf(TEXT("%s materials"), *Name), S.bMaterials, false);
		Test.TestEqual(FString::Printf(TEXT("%s height parallax"), *Name), S.bHeight, false);
		Test.TestEqual(FString::Printf(TEXT("%s roughness sign"), *Name), S.RoughSign, 1.f);
		Test.TestEqual(FString::Printf(TEXT("%s outdoor gi"), *Name), S.bOutdoorGi, false);
		Test.TestEqual(FString::Printf(TEXT("%s sun scale"), *Name), S.SunScale, 1.f);
		Test.TestEqual(FString::Printf(TEXT("%s sky scale"), *Name), S.SkyScale, 1.f);
		Test.TestEqual(FString::Printf(TEXT("%s air fog scale"), *Name), S.AirFogScale, 1.f);
		Test.TestEqual(FString::Printf(TEXT("%s ring radius"), *Name), S.RingRadius, 2);
		Test.TestEqual(FString::Printf(TEXT("%s distant land"), *Name), S.bDistantLand, false);
		Test.TestEqual(FString::Printf(TEXT("%s water"), *Name), S.bWater, false);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwGfxPresetTest, "MorrowindUE.World.Gfx", MW_TEST_FLAGS)

bool FMwGfxPresetTest::RunTest(const FString& Parameters)
{
	CheckClassic(*this, TEXT("classic"), MwGfx::ForPreset(TEXT("classic")));
	CheckClassic(*this, TEXT("empty preset"), MwGfx::ForPreset(TEXT("")));

	const MwGfx::FSettings Remaster = MwGfx::ForPreset(TEXT("Remaster"));
	TestEqual(TEXT("remaster density"), Remaster.ParticleDensity, 1.f);
	TestEqual(TEXT("remaster rain density"), Remaster.RainDensity, 1.5f);
	TestEqual(TEXT("remaster soft"), Remaster.SoftCm, 150.f);
	TestEqual(TEXT("remaster mip bias"), Remaster.MipBias, 4.f);
	TestEqual(TEXT("remaster rain occlusion"), Remaster.bRainOcclusion, true);
	TestEqual(TEXT("remaster storm fog"), Remaster.bStormFog, true);
	TestEqual(TEXT("remaster storm fog emissive"), Remaster.StormFogEmissive, 3.f);
	TestEqual(TEXT("remaster storm fog scale"), Remaster.StormFogScale, 2.f);
	TestEqual(TEXT("remaster softens the particles of the cells"), Remaster.WorldSoftCm, 30.f);
	TestEqual(TEXT("remaster has volumetric clouds"), Remaster.bVolumetricClouds, true);
	TestEqual(TEXT("remaster has light shafts"), Remaster.bLightShafts, true);
	TestEqual(TEXT("remaster has fog of the air"), Remaster.bWorldFog, true);
	TestEqual(TEXT("remaster grades the colour"), Remaster.bGrade, true);
	TestEqual(TEXT("remaster has the materials of step 33"), Remaster.bMaterials, true);
	TestEqual(TEXT("remaster has the parallax of step 34"), Remaster.bHeight, true);
	TestEqual(TEXT("remaster has Lumen outdoors"), Remaster.bOutdoorGi, true);
	TestEqual(TEXT("remaster keeps its normal maps as BC5"), Remaster.bNormalBc5, true);
	TestEqual(TEXT("remaster takes the PBRify normal maps"), Remaster.NormalSource, 2);
	TestEqual(TEXT("remaster sun scale"), Remaster.SunScale, 4.f);
	TestEqual(TEXT("remaster sky scale"), Remaster.SkyScale, 0.6f);
	TestEqual(TEXT("remaster air fog scale"), Remaster.AirFogScale, 0.5f);
	TestEqual(TEXT("remaster sky leak"), Remaster.SkyLeak, 0.25f);
	TestEqual(TEXT("remaster takes the shading of the rules"), Remaster.bMaterialShading, true);
	TestEqual(TEXT("remaster takes the roughness sign of PBRify"), Remaster.RoughSign, -1.f);
	TestEqual(TEXT("remaster loads the ring three cells far"), Remaster.RingRadius, 3);
	TestEqual(TEXT("remaster shows the distant land of step 35 P3a"), Remaster.bDistantLand, true);
	TestEqual(TEXT("remaster has the water look of step 37"), Remaster.bWater, true);

	// One value of the preset overridden by its own cvar; the guards put both back, also when the test fails.
	FGfxCvarGuard Preset(TEXT("mw.gfx.preset"));
	FGfxCvarGuard Density(TEXT("mw.gfx.particle_density"));
	if (!Preset.Found() || !Density.Found())
	{
		AddError(TEXT("the mw.gfx preset or density cvar is not registered"));
		return false;
	}
	if (!Preset.Set(TEXT("remaster")) || !Density.Set(TEXT("3")))
	{
		AddError(TEXT("the mw.gfx cvars could not be set"));
		return false;
	}
	const MwGfx::FSettings Current = MwGfx::Current();
	TestEqual(TEXT("the density cvar overrides the preset"), Current.ParticleDensity, 3.f);
	TestEqual(TEXT("the density cvar overrides the rain too"), Current.RainDensity, 3.f);
	TestEqual(TEXT("the softness still comes from the preset"), Current.SoftCm, 150.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwGfxStormFogTest, "MorrowindUE.World.GfxStormFog", MW_TEST_FLAGS)

bool FMwGfxStormFogTest::RunTest(const FString& Parameters)
{
	// The extinction of the volumetric fog of a storm: the scale of the preset faded by the transition of the
	// weather, and 0 for classic, for a weather that is not a storm, under water or before the transition starts.
	const MwGfx::FSettings Remaster = MwGfx::ForPreset(TEXT("remaster"));
	TestEqual(TEXT("a full storm"), MwGfx::StormFogExtinction(Remaster, true, 1.f, false), 2.f);
	TestEqual(TEXT("a storm half in"), MwGfx::StormFogExtinction(Remaster, true, 0.5f, false), 1.f);
	TestEqual(TEXT("an alpha over 1 is clamped"), MwGfx::StormFogExtinction(Remaster, true, 2.f, false), 2.f);
	TestEqual(TEXT("no transition yet"), MwGfx::StormFogExtinction(Remaster, true, 0.f, false), 0.f);
	TestEqual(TEXT("not a storm"), MwGfx::StormFogExtinction(Remaster, false, 1.f, false), 0.f);
	TestEqual(TEXT("under water"), MwGfx::StormFogExtinction(Remaster, true, 1.f, true), 0.f);
	TestEqual(TEXT("classic has no storm fog"), MwGfx::StormFogExtinction(MwGfx::ForPreset(TEXT("classic")), true, 1.f, false), 0.f);

	// The scale of the storm fog is a switch of its own, and the storm fog switch can still close the effect.
	FGfxCvarGuard Preset(TEXT("mw.gfx.preset"));
	FGfxCvarGuard Scale(TEXT("mw.gfx.storm_fog_scale"));
	FGfxCvarGuard StormFog(TEXT("mw.gfx.storm_fog"));
	if (!Preset.Found() || !Scale.Found() || !StormFog.Found())
	{
		AddError(TEXT("the mw.gfx storm fog cvars are not registered"));
		return false;
	}
	if (!Preset.Set(TEXT("remaster")) || !Scale.Set(TEXT("2")))
	{
		AddError(TEXT("the mw.gfx cvars could not be set"));
		return false;
	}
	TestEqual(TEXT("the storm fog scale cvar overrides the preset"), MwGfx::Current().StormFogScale, 2.f);
	if (!StormFog.Set(TEXT("0")))
	{
		AddError(TEXT("the mw.gfx storm fog cvar could not be set"));
		return false;
	}
	TestEqual(TEXT("the storm fog switch off kills the extinction"),
		MwGfx::StormFogExtinction(MwGfx::Current(), true, 1.f, false), 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwGfxSkyFlagsTest, "MorrowindUE.World.GfxSkyFlags", MW_TEST_FLAGS)

bool FMwGfxSkyFlagsTest::RunTest(const FString& Parameters)
{
	// The four switches of the sky probe (runtime step 32 portion 0): each cvar overrides only its own flag of the
	// preset, so mw.gfx_ab can price one effect alone.
	FGfxCvarGuard Preset(TEXT("mw.gfx.preset"));
	FGfxCvarGuard Clouds(TEXT("mw.gfx.clouds"));
	FGfxCvarGuard Shafts(TEXT("mw.gfx.shafts"));
	FGfxCvarGuard WorldFog(TEXT("mw.gfx.world_fog"));
	FGfxCvarGuard Grade(TEXT("mw.gfx.grade"));
	if (!Preset.Found() || !Clouds.Found() || !Shafts.Found() || !WorldFog.Found() || !Grade.Found())
	{
		AddError(TEXT("the mw.gfx sky cvars are not registered"));
		return false;
	}
	if (!Preset.Set(TEXT("remaster")) || !Clouds.Set(TEXT("0")))
	{
		AddError(TEXT("the mw.gfx sky cvars could not be set"));
		return false;
	}
	const MwGfx::FSettings Current = MwGfx::Current();
	TestEqual(TEXT("the clouds switch off"), Current.bVolumetricClouds, false);
	TestEqual(TEXT("the shafts stay on"), Current.bLightShafts, true);
	TestEqual(TEXT("the world fog stays on"), Current.bWorldFog, true);
	TestEqual(TEXT("the grade stays on"), Current.bGrade, true);
	// Classic is closed by default, but a cvar can still open one flag of it.
	if (!Preset.Set(TEXT("classic")) || !Clouds.Set(TEXT("1")))
	{
		AddError(TEXT("the mw.gfx sky cvars could not be set"));
		return false;
	}
	TestEqual(TEXT("classic with the clouds cvar on has clouds"), MwGfx::Current().bVolumetricClouds, true);

	// The materials of runtime step 33 switch alone the same way.
	FGfxCvarGuard Materials(TEXT("mw.gfx.materials"));
	if (!Materials.Found() || !Preset.Set(TEXT("remaster")) || !Clouds.Set(TEXT("-1")) || !Materials.Set(TEXT("0")))
	{
		AddError(TEXT("mw.gfx.materials could not be set"));
		return false;
	}
	TestEqual(TEXT("the materials switch off"), MwGfx::Current().bMaterials, false);
	TestEqual(TEXT("the clouds stay on with the materials off"), MwGfx::Current().bVolumetricClouds, true);

	// The fog of the air outside a storm: the preset value above water, 0 under water and 0 for classic.
	TestEqual(TEXT("the air fog of the remaster above water"), MwGfx::WorldFogExtinction(MwGfx::ForPreset(TEXT("remaster")), 0.5f, false), 0.5f);
	TestEqual(TEXT("no air fog under water"), MwGfx::WorldFogExtinction(MwGfx::ForPreset(TEXT("remaster")), 0.5f, true), 0.f);
	TestEqual(TEXT("classic has no air fog"), MwGfx::WorldFogExtinction(MwGfx::ForPreset(TEXT("classic")), 0.5f, false), 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwGfxWorldParticlesTest, "MorrowindUE.World.GfxWorldParticles", MW_TEST_FLAGS)

bool FMwGfxWorldParticlesTest::RunTest(const FString& Parameters)
{
	// The particles of the models the cells place (runtime step 31 portion 4b): the switch that turns them off in
	// every preset and the softness of their edges.
	FGfxCvarGuard Preset(TEXT("mw.gfx.preset"));
	FGfxCvarGuard WorldParticles(TEXT("mw.gfx.world_particles"));
	FGfxCvarGuard WorldSoft(TEXT("mw.gfx.world_soft"));
	if (!Preset.Found() || !WorldParticles.Found() || !WorldSoft.Found())
	{
		AddError(TEXT("the mw.gfx world particle cvars are not registered"));
		return false;
	}
	if (!Preset.Set(TEXT("remaster")))
	{
		AddError(TEXT("the mw.gfx preset could not be set"));
		return false;
	}
	TestEqual(TEXT("the remaster softens the particles of the cells"), MwGfx::Current().WorldSoftCm, 30.f);
	if (!WorldParticles.Set(TEXT("0")))
	{
		AddError(TEXT("the world particle switch could not be set"));
		return false;
	}
	TestEqual(TEXT("the switch off takes the particles of the cells out"), MwGfx::Current().bWorldParticles, false);
	if (!WorldSoft.Set(TEXT("5")))
	{
		AddError(TEXT("the world soft cvar could not be set"));
		return false;
	}
	TestEqual(TEXT("the softness cvar overrides the preset"), MwGfx::Current().WorldSoftCm, 5.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwGfxMaterialTest, "MorrowindUE.World.GfxMaterials", MW_TEST_FLAGS)

bool FMwGfxMaterialTest::RunTest(const FString& Parameters)
{
	for (const TCHAR* Path : {TEXT("/Game/World/Materials/M_MW_Particle.M_MW_Particle"),
		TEXT("/Game/World/Materials/M_MW_ParticleAdd.M_MW_ParticleAdd")})
	{
		UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, Path);
		TestNotNull(TEXT("the particle material is loaded"), Material);
		if (!Material)
		{
			continue;
		}
		float Value = 0.f;
		TestTrue(FString::Printf(TEXT("%s has the MipBias parameter"), Path),
			Material->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("MipBias")), Value));
		TestTrue(FString::Printf(TEXT("%s has the SoftCm parameter"), Path),
			Material->GetScalarParameterValue(FHashedMaterialParameterInfo(TEXT("SoftCm")), Value));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwParticleQuotaScaleTest, "MorrowindUE.Data.ParticleQuotaScale", MW_TEST_FLAGS)

bool FMwParticleQuotaScaleTest::RunTest(const FString& Parameters)
{
	// A system built by hand, like BaseDesc of MwParticleSimTest.cpp: 10 particles of the file, a birth rate of 10
	// per second, a lifetime long enough that nothing dies during the run.
	auto MakeDesc = []
	{
		FMwParticleSystemDesc D;
		D.bLocalSpace = true;
		D.bAutoPlay = true;
		D.Quota = 10;
		D.DefaultSize = 1.f;
		D.StartTime = 0.f;
		D.StopTime = 1000.f;
		D.NumParticles = 1000;
		D.Lifetime = 100.f;
		D.LifetimeRandom = 0.f;
		D.MaxSpeed = 1.f;
		return D;
	};

	FMwParticleSim Hard;
	Hard.SetDesc(MakeDesc());
	TestEqual(TEXT("the quota of the description"), Hard.Quota(), 10);
	for (int32 Step = 0; Step < 50; ++Step)
	{
		Hard.Step(0.1f, FTransform::Identity);
	}
	TestEqual(TEXT("a system without a scale stops at its quota"), Hard.LiveCount(), 10);

	FMwParticleSim Dense;
	Dense.SetDesc(MakeDesc());
	Dense.SetQuotaScale(2.f);
	TestEqual(TEXT("the quota doubled"), Dense.Quota(), 20);
	for (int32 Step = 0; Step < 50; ++Step)
	{
		Dense.Step(0.1f, FTransform::Identity);
	}
	TestEqual(TEXT("a scaled system fills the doubled quota, not the old one"), Dense.LiveCount(), 20);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwSunsetGlowTest, "MorrowindUE.World.SunsetGlow", MW_TEST_FLAGS)
bool FMwSunsetGlowTest::RunTest(const FString&)
{
	TestEqual(TEXT("a high sun gives no glow"), AMwClouds::SunsetGlow(45.0, 20.f), 0.f);
	TestEqual(TEXT("the glow starts at the limit"), AMwClouds::SunsetGlow(20.0, 20.f), 0.f);
	TestEqual(TEXT("half way down, half the glow"), AMwClouds::SunsetGlow(10.0, 20.f), 0.5f);
	TestEqual(TEXT("full at the horizon"), AMwClouds::SunsetGlow(0.0, 20.f), 1.f);
	TestEqual(TEXT("half 3 degrees under the horizon"), AMwClouds::SunsetGlow(-3.0, 20.f), 0.5f);
	TestEqual(TEXT("gone 6 degrees under it"), AMwClouds::SunsetGlow(-6.0, 20.f), 0.f);
	TestEqual(TEXT("a night sun gives none"), AMwClouds::SunsetGlow(-90.0, 20.f), 0.f);
	TestEqual(TEXT("a zero limit turns the glow off"), AMwClouds::SunsetGlow(0.0, 0.f), 0.f);
	return true;
}
