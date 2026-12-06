#include "Data/MwCoords.h"
#include "Data/MwParticleSim.h"
#include "Data/MwRainSim.h"
#include "Tests/MwTestUtil.h"
#include "World/MwParticles.h"
#include "World/MwRain.h"
#include "Misc/AutomationTest.h"

namespace
{
	bool Near(double A, double B)
	{
		return FMath::Abs(A - B) < 1e-4;
	}

	bool Near(const FVector& A, const FVector& B)
	{
		return Near(A.X, B.X) && Near(A.Y, B.Y) && Near(A.Z, B.Z);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwRainInstancesTest, "MorrowindUE.World.RainInstances", MW_TEST_FLAGS)

bool FMwRainInstancesTest::RunTest(const FString&)
{
	// One drop by hand, every number worked out here. UnitsToCm = 1.42875.
	// Age 0.5 gives Size = 5 + 10 * 0.5 = 10 (MwRainDropSize). With Tilt 0 and Spin 0 the half sides of the quad are
	// HalfX = (0.1 * 10, 0, 0) = (1, 0, 0) and HalfY = (0, 0, 10) (MwRainDropAxes). In Unreal axes they are
	// AxisX = (1 * 1.42875, 0, 0) = (1.42875, 0, 0) and AxisY = (0, 0, 10 * 1.42875) = (0, 0, 14.2875).
	// The position of the drop (10, 20, 30) is camera relative, so the instance stands at the camera plus
	// (10 * 1.42875, -20 * 1.42875, 30 * 1.42875) = (14.2875, -28.575, 42.8625).
	const FVector Camera(1000.0, 2000.0, 3000.0);
	FMwRainDrop Drop;
	Drop.Position = FVector3f(10.f, 20.f, 30.f);
	Drop.Age = 0.5f;
	Drop.Tilt = 0.f;
	Drop.Spin = 0.f;

	TArray<FMwRainInstance> Instances;
	MwBuildRainInstances(TConstArrayView<FMwRainDrop>(&Drop, 1), Camera, 0.3f, FLinearColor(0.5f, 0.25f, 1.f), Instances);
	TestEqual(TEXT("one instance for one drop"), Instances.Num(), 1);
	if (Instances.Num() == 1)
	{
		const FMwRainInstance& Inst = Instances[0];
		TestTrue(TEXT("the drop stands at the camera plus its camera relative position"),
			Near(Inst.Transform.GetLocation(), FVector(1014.2875, 1971.425, 3042.8625)));
		// The mesh is a unit square, so the scale is twice the half side of the drop.
		TestTrue(TEXT("the quad is scaled to the sides of the drop"),
			Near(Inst.Transform.GetScale3D().X, 2.8575) && Near(Inst.Transform.GetScale3D().Y, 28.575)
			&& Near(Inst.Transform.GetScale3D().Z, 1.0));
		// The corner (0.5, 0.5, 0) of the unit quad goes to AxisX + AxisY = (1.42875, 0, 14.2875) from the location.
		const FVector Corner = Inst.Transform.TransformVector(FVector(0.5, 0.5, 0.0));
		TestTrue(TEXT("the corner of the quad is the sum of the two half sides"),
			Near(Corner, FVector(1.42875, 0.0, 14.2875)));
		TestTrue(TEXT("the custom data is the tint and the alpha"),
			Near(Inst.CustomData[0], 0.5) && Near(Inst.CustomData[1], 0.25) && Near(Inst.CustomData[2], 1.0)
			&& Near(Inst.CustomData[3], 0.3));
	}

	// A drop spun by pi/2: HalfX = (1, 0, 0) turned around Z by pi/2 is (0, 1, 0), whose Unreal vector is
	// (0, -1 * 1.42875, 0). The X axis of the instance is that direction scaled to 2 * 1.42875, so the corner
	// (0.5, 0, 0) of the quad lands half a side away along it.
	FMwRainDrop Spun = Drop;
	Spun.Spin = float(UE_PI / 2.0);
	TArray<FMwRainInstance> SpunInstances;
	MwBuildRainInstances(TConstArrayView<FMwRainDrop>(&Spun, 1), Camera, 1.f, FLinearColor::White, SpunInstances);
	TestEqual(TEXT("one instance for one spun drop"), SpunInstances.Num(), 1);
	if (SpunInstances.Num() == 1)
	{
		const FVector Side = SpunInstances[0].Transform.TransformVector(FVector(0.5, 0.0, 0.0));
		TestTrue(TEXT("the spin turns the drop around its own axis"), Near(Side, FVector(0.0, -1.42875, 0.0)));
	}

	TArray<FMwRainInstance> None;
	MwBuildRainInstances(TConstArrayView<FMwRainDrop>(), Camera, 1.f, FLinearColor::White, None);
	TestEqual(TEXT("no drops give no instances"), None.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwParticleInstancesSkyTest, "MorrowindUE.World.ParticleInstancesSky", MW_TEST_FLAGS)

bool FMwParticleInstancesSkyTest::RunTest(const FString&)
{
	// A world space system of one particle at (10, 0, 0), white, alpha 0.8. The identity EmitterToWorld puts the
	// instance at (10 * 1.42875, 0, 0) = (14.2875, 0, 0). Sky mode adds the camera offset (100, 200, 300) and fades
	// the colour by the tint (0.5, 0.5, 0.5) and the alpha by the transition scale 0.5, so the custom data is
	// (0.5, 0.5, 0.5, 0.8 * 0.5 = 0.4) while mw.gfx.particle_alpha is 1.
	FMwParticleSystemDesc D;
	D.Quota = 10;
	D.DefaultSize = 1.f;
	D.EmitFlags = MwEmitFlagNoAutoAdjust;
	D.EmitRate = 0.f;
	D.Lifetime = 10.f;
	D.bLocalSpace = false;
	D.bAutoPlay = true;

	FMwParticleSim Sim;
	Sim.SetDesc(D);
	FMwParticle P;
	P.Position = FVector3f(10.f, 0.f, 0.f);
	P.Lifetime = 10.f;
	P.Size = 1.f;
	P.Color = FVector4f(1.f, 1.f, 1.f, 1.f);
	P.Alpha = 0.8f;
	Sim.AddParticle(P);

	TArray<FMwParticleInstance> Sky;
	MwBuildParticleInstances(Sim, FTransform::Identity, FQuat::Identity, Sky, 0.5f, FLinearColor(0.5f, 0.5f, 0.5f),
		FVector(100.0, 200.0, 300.0));
	TestEqual(TEXT("one instance for one live particle"), Sky.Num(), 1);
	if (Sky.Num() == 1)
	{
		TestTrue(TEXT("the sky mode offset moves the whole system with the camera"),
			Near(Sky[0].Transform.GetLocation(), FVector(114.2875, 200.0, 300.0)));
		TestTrue(TEXT("the tint and the alpha scale reach the custom data"),
			Near(Sky[0].CustomData[0], 0.5) && Near(Sky[0].CustomData[1], 0.5) && Near(Sky[0].CustomData[2], 0.5)
			&& Near(Sky[0].CustomData[3], 0.4));
	}

	// The defaults change nothing: the same system stands at its own position with its own colour and alpha.
	TArray<FMwParticleInstance> Plain;
	MwBuildParticleInstances(Sim, FTransform::Identity, FQuat::Identity, Plain);
	TestEqual(TEXT("the default call gives the same instance count"), Plain.Num(), 1);
	if (Plain.Num() == 1)
	{
		TestTrue(TEXT("without an offset the particle stays where the system put it"),
			Near(Plain[0].Transform.GetLocation(), FVector(14.2875, 0.0, 0.0)));
		TestTrue(TEXT("the alpha of the particle is its own"), Near(Plain[0].CustomData[3], 0.8));
	}
	return true;
}
