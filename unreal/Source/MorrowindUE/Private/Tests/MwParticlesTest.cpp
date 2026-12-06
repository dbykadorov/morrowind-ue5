#include "Data/MwCoords.h"
#include "Data/MwParticleSim.h"
#include "Tests/MwTestUtil.h"
#include "World/MwParticles.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwParticlesTest, "MorrowindUE.World.Particles", MW_TEST_FLAGS)

bool FMwParticlesTest::RunTest(const FString&)
{
	// The blend of the particle geometry: OpenMW 0.48 nifloader.cpp:1405 getBlendMode, case 0 is
	// osg::BlendFunc::ONE. The source blend is (flags >> 1) & 0xF, the destination (flags >> 5) & 0xF.
	TestFalse(TEXT("no alpha property: nothing is added"), MwParticleBlendIsAdditive(0x0000));
	TestFalse(TEXT("blending off: nothing is added"), MwParticleBlendIsAdditive(uint16((6 << 1) | (0 << 5))));
	TestFalse(TEXT("destination ZERO is translucent"), MwParticleBlendIsAdditive(uint16(0x01 | (7 << 1) | (1 << 5))));
	TestFalse(TEXT("destination ONE_MINUS_SRC_ALPHA is translucent"), MwParticleBlendIsAdditive(uint16(0x01 | (6 << 1) | (7 << 5))));
	TestTrue(TEXT("source SRC_ALPHA with destination ONE is additive"), MwParticleBlendIsAdditive(uint16(0x01 | (6 << 1) | (0 << 5))));

	// The quad looks back at the camera, whatever the camera looks at (a yaw only rotation would leave it edge on).
	for (const FRotator& Camera : {FRotator(0, 0, 0), FRotator(-30, 75, 0), FRotator(60, -120, 0)})
	{
		const FVector Forward = Camera.Vector();
		const FVector Normal = MwParticleFacing(Camera).RotateVector(FVector::UpVector);
		TestTrue(TEXT("the normal of the quad points at the camera"), (Normal + Forward).Size() < 1e-5);
	}

	// The units of the simulation: 1 NIF unit = MwCoords::UnitsToCm cm, Y mirrored like the mesh builder.
	const FVector P = MwParticlePositionToUe(FVector3f(1.f, 2.f, 3.f));
	TestTrue(TEXT("X is scaled by UnitsToCm"), FMath::Abs(P.X - float(MwCoords::UnitsToCm)) < 1e-6f);
	TestTrue(TEXT("Y is mirrored and scaled"), FMath::Abs(P.Y + float(2.0 * MwCoords::UnitsToCm)) < 1e-6f);
	TestTrue(TEXT("Z is scaled by UnitsToCm"), FMath::Abs(P.Z - float(3.0 * MwCoords::UnitsToCm)) < 1e-6f);

	// The transform of the component in the units of the simulation is the inverse of the position rule.
	const FTransform Back = MwParticleRootToWorld(FTransform(FQuat::Identity, FVector(142.875, -285.75, 142.875)));
	const FVector Local = Back.GetLocation();
	TestTrue(TEXT("the root transform comes back to NIF units"),
		FMath::Abs(Local.X - 100.f) < 1e-3f && FMath::Abs(Local.Y - 200.f) < 1e-3f && FMath::Abs(Local.Z - 100.f) < 1e-3f);

	// The quad of a particle: osgParticle::Particle::render draws from -size to +size, so the side is 2 * size.
	TestTrue(TEXT("the side of a quad of size 10 is 20 units in cm"),
		FMath::Abs(MwParticleQuadSide(10.f) - 20.0 * MwCoords::UnitsToCm) < 1e-6);

	// A synthetic system: the instance count of the frame equals the live count after 120 steps.
	FMwParticleSystemDesc D;
	D.Quota = 200;
	D.DefaultSize = 1.f;
	D.EmitFlags = MwEmitFlagNoAutoAdjust; // the rate of the file, not the one the counter computes
	D.EmitRate = 20.f;
	D.Lifetime = 2.f;
	D.LifetimeRandom = 0.f;
	D.StartTime = -2.f;
	D.StopTime = 2.f;
	D.Frequency = 1.f;
	D.Phase = 0.f;
	D.TimeStart = 0.f;
	D.TimeStop = 1.f;
	D.Extrapolation = 0;
	D.MinSpeed = 10.f;
	D.MaxSpeed = 20.f;
	D.bLocalSpace = true;
	D.bAutoPlay = true;

	FMwParticleSim Sim;
	Sim.SetDesc(D);
	Sim.SetSeed(31u);
	for (int32 I = 0; I < 120; ++I)
	{
		Sim.Step(1.f / 60.f, FTransform::Identity);
	}

	TArray<FMwParticleInstance> Instances;
	MwBuildParticleInstances(Sim, FTransform::Identity, FQuat::Identity, Instances);
	TestTrue(TEXT("the system emitted particles"), Sim.LiveCount() > 0);
	TestTrue(TEXT("one instance per live particle"), Instances.Num() == Sim.LiveCount());
	TestTrue(TEXT("the instances stay below the quota"), Instances.Num() <= Sim.Quota());
	if (Instances.Num() > 0)
	{
		TestTrue(TEXT("the quad is scaled to the size of the particle in cm"),
			FMath::Abs(Instances[0].Side - float(MwParticleQuadSide(1.f))) < 1e-4);
		TestTrue(TEXT("the instance is scaled by the side of the quad"),
			FMath::Abs(Instances[0].Transform.GetScale3D().X - Instances[0].Side) < 1e-4 &&
			FMath::Abs(Instances[0].Transform.GetScale3D().Y - Instances[0].Side) < 1e-4);
	}

	// The emit switch of portion 2: nothing is emitted, the live particles die on their own.
	Sim.SetEmitting(false);
	for (int32 I = 0; I < 300; ++I)
	{
		Sim.Step(1.f / 60.f, FTransform::Identity);
	}
	TestTrue(TEXT("no emission after SetEmitting(false)"), Sim.LiveCount() == 0);

	// The rate scale: half the rate emits about half as many particles in the same time.
	FMwParticleSim Half;
	Half.SetDesc(D);
	Half.SetSeed(31u);
	Half.SetRateScale(0.5f);
	for (int32 I = 0; I < 120; ++I)
	{
		Half.Step(1.f / 60.f, FTransform::Identity);
	}
	FMwParticleSim Full;
	Full.SetDesc(D);
	Full.SetSeed(31u);
	for (int32 I = 0; I < 120; ++I)
	{
		Full.Step(1.f / 60.f, FTransform::Identity);
	}
	TestTrue(TEXT("the rate scale lowers the emitted count"), Half.LiveCount() < Full.LiveCount());
	AddInfo(FString::Printf(TEXT("particles: 120 steps at 20/s live %d quota %d, half rate live %d"),
		Full.LiveCount(), Full.Quota(), Half.LiveCount()));

	// The chain of a NIF: the transforms of the parents reach the particle node.
	{
		FMwNif Nif;
		FMwNifBlock& Root = Nif.Blocks.AddDefaulted_GetRef();
		Root.Translation = FVector3f(10.f, 0.f, 0.f);
		Root.Children = {1};
		Root.Scale = 2.f;
		FMwNifBlock& Node = Nif.Blocks.AddDefaulted_GetRef();
		Node.Translation = FVector3f(0.f, 5.f, 0.f);
		const TArray<int32> Chain = MwParticleNodeChain(Nif, 1);
		TestEqual(TEXT("the chain goes from the root to the node"), Chain.Num(), 2);
		TestEqual(TEXT("the root is first"), Chain[0], 0);
		const FVector Where = MwParticleNodeToRoot(Nif, Chain).TransformPosition(FVector(1, 0, 0));
		TestTrue(TEXT("the parent scale and translation apply to the node"), Where.Equals(FVector(12.0, 10.0, 0.0), 1e-4));
	}

	// A world space system stands where its root stands, once: its particles are in world units already, so the
	// instance does not go through the root again. The stored particles move to the world on the first step.
	{
		FMwParticleSystemDesc W = D;
		W.bLocalSpace = false;
		W.MinSpeed = 0.f;
		W.MaxSpeed = 0.f;
		W.Lifetime = 100.f;
		FMwParticle Stored;
		Stored.Position = FVector3f(0.f, 0.f, 0.f);
		Stored.Lifetime = 100.f;
		Stored.Size = 1.f;
		Stored.Alive = true;
		W.Initial.Add(Stored);
		FMwParticleSim World;
		World.SetDesc(W);
		const FTransform RootUe(FVector(1000.0 * MwCoords::UnitsToCm, 0.0, 0.0));
		const FTransform RootMw = MwParticleRootToWorld(RootUe);
		int32 Emitted = 0;
		for (int32 I = 0; I < 30; ++I)
		{
			World.Step(1.f / 60.f, RootMw);
			Emitted += World.EmittedThisStep();
		}
		TestTrue(TEXT("the step counts what it emits"), Emitted > 0);
		TArray<FMwParticleInstance> Placed;
		MwBuildParticleInstances(World, RootMw, FQuat::Identity, Placed);
		TestTrue(TEXT("a world space system has instances"), Placed.Num() > 0);
		for (const FMwParticleInstance& Inst : Placed)
		{
			TestTrue(TEXT("a world space particle stands at the root, not at twice the root"),
				FMath::Abs(Inst.Transform.GetLocation().X - RootUe.GetLocation().X) < 1.0);
		}
	}
	// The side of the quad follows the local scale of the model for a local space system (handleParticleSystem
	// sets the scale reference frame of the particle size to LOCAL_COORDINATES); a world space system stands under
	// the inverse world matrix and does not follow it.
	{
		FMwParticleSystemDesc S = D;
		S.MinSpeed = 0.f;
		S.MaxSpeed = 0.f;
		S.EmitFlags = MwEmitFlagNoAutoAdjust;
		S.EmitRate = 0.f;
		S.Lifetime = 10.f;
		S.LifetimeRandom = 0.f;
		const FTransform Scaled(FQuat::Identity, FVector::ZeroVector, FVector(2.0, 2.0, 2.0));
		FMwParticle Drop;
		Drop.Position = FVector3f::ZeroVector;
		Drop.Lifetime = 10.f;
		Drop.Size = 1.f;

		FMwParticleSim LocalSim;
		LocalSim.SetDesc(S);
		LocalSim.AddParticle(Drop);
		TArray<FMwParticleInstance> LocalOne, LocalTwice;
		MwBuildParticleInstances(LocalSim, FTransform::Identity, FQuat::Identity, LocalOne);
		MwBuildParticleInstances(LocalSim, Scaled, FQuat::Identity, LocalTwice);
		TestEqual(TEXT("a local space system has one instance"), LocalTwice.Num(), 1);
		TestTrue(TEXT("the side of a local space quad doubles with the scale of the emitter node"),
			FMath::Abs(LocalTwice[0].Side - 2.0f * LocalOne[0].Side) < 1e-4f);
		TestTrue(TEXT("the instance is scaled by that side"),
			FMath::Abs(LocalTwice[0].Transform.GetScale3D().X - LocalTwice[0].Side) < 1e-4f &&
			FMath::Abs(LocalTwice[0].Transform.GetScale3D().Y - LocalTwice[0].Side) < 1e-4f);

		FMwParticleSystemDesc WorldDesc = S;
		WorldDesc.bLocalSpace = false;
		FMwParticleSim World;
		World.SetDesc(WorldDesc);
		World.AddParticle(Drop);
		TArray<FMwParticleInstance> WorldOne, WorldTwice;
		MwBuildParticleInstances(World, FTransform::Identity, FQuat::Identity, WorldOne);
		MwBuildParticleInstances(World, Scaled, FQuat::Identity, WorldTwice);
		TestEqual(TEXT("a world space system has one instance"), WorldTwice.Num(), 1);
		TestTrue(TEXT("the side of a world space quad does not follow the scale of the root"),
			FMath::Abs(WorldTwice[0].Side - WorldOne[0].Side) < 1e-4f);
		AddInfo(FString::Printf(TEXT("quad side: local scale 1 %g, local scale 2 %g, world %g"),
			LocalOne[0].Side, LocalTwice[0].Side, WorldTwice[0].Side));
	}
	return true;
}
