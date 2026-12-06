#include "Data/MwNif.h"
#include "Data/MwParticleSim.h"
#include "Data/MwDataFiles.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

// The particle data of a NIF and the simulation of it. The rules come from OpenMW 0.48: nifloader.cpp
// handleParticleSystem / handleParticleEmitter / handleParticlePrograms / handleParticleInitialState and
// components/nifosg_particle.cpp. The NIF here is built by hand, the way MwNifTest.cpp builds its files.

namespace
{
	struct FParticleWriter
	{
		TArray<uint8> Bytes;
		template <typename T> void Put(T V) { Bytes.Append(reinterpret_cast<const uint8*>(&V), sizeof(T)); }
		void Str(const char* S) { Put<uint32>(FCStringAnsi::Strlen(S)); Bytes.Append(reinterpret_cast<const uint8*>(S), FCStringAnsi::Strlen(S)); }
		void Vec(float X, float Y, float Z) { Put(X); Put(Y); Put(Z); }
		// NiObjectNET + NiAVObject: name, the two links, the flags, the translation, the rotation, the scale,
		// the velocity, the properties and a sphere bound.
		void AVObject(const char* Name, uint16 Flags, FVector3f T, TArray<int32> Properties, int32 Controller = -1)
		{
			Str(Name); Put<int32>(-1); Put<int32>(Controller);
			Put(Flags);
			Vec(T.X, T.Y, T.Z);
			const float Rot[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
			for (float R : Rot) { Put(R); }
			Put(1.f);
			Put(0.f); Put(0.f); Put(0.f); // velocity
			Put<uint32>(Properties.Num()); for (int32 P : Properties) Put(P);
			Put<uint32>(1); Put<int32>(0); Vec(1.f, 2.f, 3.f); Put(4.f); // sphere bound
		}
		void TimeController(uint16 Flags, float Start, float Stop)
		{
			Put<int32>(-1); Put(Flags); Put(1.f); Put(0.f); Put(Start); Put(Stop); Put<int32>(-1);
		}
	};

	// 0 root node, 1 the particle node, 2 its NiAutoNormalParticles, 3 its data, 4 the particle controller,
	// 5 NiParticleGrowFade, 6 NiPlanarCollider, 7 NiGravity, 8 NiParticleColorModifier, 9 NiColorData,
	// 10 NiParticleRotation.
	TArray<uint8> MakeParticleNif()
	{
		FParticleWriter W;
		const char Header[] = "NetImmerse File Format, Version 4.0.0.2\n";
		W.Bytes.Append(reinterpret_cast<const uint8*>(Header), sizeof(Header) - 1);
		W.Put<uint32>(0x4000002);
		W.Put<uint32>(11);
		// 0: the root node with the particle node 1 as its child
		W.Str("NiNode"); W.AVObject("Root", 0, FVector3f(0, 0, 0), {});
		W.Put<uint32>(1); W.Put<int32>(1); W.Put<uint32>(0);
		// 1: NiBSParticleNode: local space and auto play, its controller is 4
		W.Str("NiBSParticleNode"); W.AVObject("ParticleNode", 0x00A0, FVector3f(5, 6, 7), {}, 4);
		W.Put<uint32>(1); W.Put<int32>(2); W.Put<uint32>(0);
		// 2: the particle geometry: an NiAVObject with its data 3
		W.Str("NiAutoNormalParticles"); W.AVObject("Particles", 0, FVector3f(0, 0, 0), {});
		W.Put<int32>(3); W.Put<int32>(-1);
		// 3: NiAutoNormalParticlesData: 2 vertices, no normals, no colours, no uv sets, 5 particles, 2 active
		W.Str("NiAutoNormalParticlesData");
		W.Put<uint16>(2); W.Put<uint32>(1); W.Vec(1.f, 0.f, 0.f); W.Vec(0.f, 2.f, 0.f);
		W.Put<uint32>(0); W.Vec(0.f, 0.f, 0.f); W.Put(1.f);
		W.Put<uint32>(0); W.Put<uint16>(0); W.Put<uint32>(0);
		W.Put<uint16>(5); W.Put(1.5f); W.Put<uint16>(2);
		W.Put<uint32>(1); W.Put(1.25f); W.Put(0.75f);
		// 4: NiParticleSystemController
		W.Str("NiParticleSystemController");
		W.TimeController(0x0018, 0.f, 100.f); // cycle mode and the active bit of components/nif/base.hpp
		W.Put(4.f); W.Put(2.f); // velocity, velocityRandom
		W.Put(0.3f); W.Put(0.5f); // vertical dir, vertical angle
		W.Put(0.1f); W.Put(0.4f); // horizontal dir, horizontal angle
		W.Vec(0.f, 1.f, 0.f); // the initial normal
		W.Put(0.2f); W.Put(0.3f); W.Put(0.4f); W.Put(0.5f); // colour
		W.Put(2.5f); // size
		W.Put(0.f); W.Put(100.f); // start, stop
		W.Put<uint8>(1); // reset
		W.Put(10.f); W.Put(3.f); W.Put(1.f); // emit rate, lifetime, lifetime random
		W.Put<uint8>(0); W.Put<uint8>(0); // emit flags: use birth rate, spawn on death
		W.Vec(2.f, 4.f, 6.f); // offset random
		W.Put<int32>(0); // the emitter node
		W.Put<uint16>(0); W.Put(1.f); W.Put<uint16>(1); W.Put(0.f); W.Put(0.f); // the unknown 16 bytes
		W.Put<uint16>(5); W.Put<uint16>(2); // numParticles, activeCount
		for (int32 I = 0; I < 5; ++I)
		{
			W.Vec(float(1 + I), float(2 + I), float(3 + I)); // velocity
			W.Vec(0.f, 0.f, 0.f); // unknown
			W.Put(0.5f + float(I) * 0.1f); // age
			W.Put(4.f); // lifespan
			W.Put(0.25f); // timestamp
			W.Put<uint16>(0); // unknown
			W.Put<uint16>(uint16(I % 2)); // vertex
		}
		W.Put<int32>(-1); // the emitter modifier link (controller.cpp:80, the unknown -1)
		W.Put<int32>(5); // the affector chain
		W.Put<int32>(6); // the collider chain
		W.Put<uint8>(0); // dynamic bounding volume
		// 5: NiParticleGrowFade, then the gravity 7
		W.Str("NiParticleGrowFade"); W.Put<int32>(7); W.Put<int32>(-1); W.Put(0.5f); W.Put(0.25f);
		// 6: NiPlanarCollider
		W.Str("NiPlanarCollider"); W.Put<int32>(-1); W.Put<int32>(-1);
		W.Put(0.7f); W.Put(10.f); W.Put(20.f); W.Vec(1.f, 2.f, 3.f);
		W.Vec(1.f, 0.f, 0.f); W.Vec(0.f, 1.f, 0.f); W.Vec(0.f, 0.f, 1.f); W.Put(5.f);
		// 7: NiGravity, then the colour modifier 8
		W.Str("NiGravity"); W.Put<int32>(8); W.Put<int32>(-1);
		W.Put(3.f); W.Put(0.1f); W.Put<int32>(1); W.Vec(10.f, 20.f, 30.f); W.Vec(0.f, 0.f, 1.f);
		// 8: NiParticleColorModifier with the NiColorData 9, then the rotation 10
		W.Str("NiParticleColorModifier"); W.Put<int32>(10); W.Put<int32>(-1); W.Put<int32>(9);
		// 9: NiColorData: two linear keys
		W.Str("NiColorData"); W.Put<uint32>(2); W.Put<int32>(1);
		W.Put(0.f); W.Put(1.f); W.Put(0.f); W.Put(0.f); W.Put(0.2f);
		W.Put(1.f); W.Put(0.f); W.Put(0.f); W.Put(1.f); W.Put(0.8f);
		// 10: NiParticleRotation
		W.Str("NiParticleRotation"); W.Put<int32>(-1); W.Put<int32>(-1);
		W.Put<uint8>(1); W.Vec(0.f, 1.f, 0.f); W.Put(2.5f);
		// roots
		W.Put<uint32>(1); W.Put<int32>(0);
		return W.Bytes;
	}

	// A system whose emitter is a node of its own: 0 the root at (10,0,0), 1 the particle node, 2 the emitter node,
	// 3 the particle controller of the node, whose emitter link is 2. The translations of the node and the emitter
	// are the arguments, so the test can put a shared translation on both.
	TArray<uint8> MakeEmitterNif(FVector3f ParticleNodeTranslation, FVector3f EmitterTranslation)
	{
		FParticleWriter W;
		const char Header[] = "NetImmerse File Format, Version 4.0.0.2\n";
		W.Bytes.Append(reinterpret_cast<const uint8*>(Header), sizeof(Header) - 1);
		W.Put<uint32>(0x4000002);
		W.Put<uint32>(4);
		// 0: the root, with the particle node 1 and the emitter node 2 under it
		W.Str("NiNode"); W.AVObject("Root", 0, FVector3f(10.f, 0.f, 0.f), {});
		W.Put<uint32>(2); W.Put<int32>(1); W.Put<int32>(2); W.Put<uint32>(0);
		// 1: NiBSParticleNode: local space and auto play, its controller is 3, no geometry under it
		W.Str("NiBSParticleNode"); W.AVObject("ParticleNode", 0x00A0, ParticleNodeTranslation, {}, 3);
		W.Put<uint32>(0); W.Put<uint32>(0);
		// 2: the emitter node, a plain NiNode with no children
		W.Str("NiNode"); W.AVObject("Emitter", 0, EmitterTranslation, {});
		W.Put<uint32>(0); W.Put<uint32>(0);
		// 3: NiParticleSystemController: one particle per second at speed 10 along the axis, emitter link 2
		W.Str("NiParticleSystemController");
		W.TimeController(0x0018, 0.f, 100.f); // cycle mode and the active bit of components/nif/base.hpp
		W.Put(10.f); W.Put(0.f); // velocity, velocityRandom
		W.Put(0.f); W.Put(0.f); // vertical dir, vertical angle
		W.Put(0.f); W.Put(0.f); // horizontal dir, horizontal angle
		W.Vec(0.f, 0.f, 1.f); // the initial normal
		W.Put(1.f); W.Put(1.f); W.Put(1.f); W.Put(1.f); // colour
		W.Put(1.f); // size
		W.Put(0.f); W.Put(100.f); // start, stop
		W.Put<uint8>(1); // reset
		W.Put(1.f); W.Put(10.f); W.Put(0.f); // emit rate, lifetime, lifetime random
		W.Put<uint8>(1); W.Put<uint8>(0); // emit flags: use the birth rate of the file
		W.Vec(0.f, 0.f, 0.f); // offset random
		W.Put<int32>(2); // the emitter node
		W.Put<uint16>(0); W.Put(1.f); W.Put<uint16>(1); W.Put(0.f); W.Put(0.f); // the unknown 16 bytes
		W.Put<uint16>(1); W.Put<uint16>(0); // numParticles, activeCount
		W.Vec(0.f, 0.f, 0.f); W.Vec(0.f, 0.f, 0.f); W.Put(0.f); W.Put(10.f); W.Put(0.f); W.Put<uint16>(0); W.Put<uint16>(0); // one stored particle
		W.Put<int32>(-1); W.Put<int32>(-1); W.Put<int32>(-1); // emitter modifier, affectors, colliders
		W.Put<uint8>(0); // dynamic bounding volume
		// roots
		W.Put<uint32>(1); W.Put<int32>(0);
		return W.Bytes;
	}

	// One node of the chain of a hand built scene graph: its type and the flags the file gives it.
	struct FChainNode
	{
		const TCHAR* Type;
		uint16 Flags;
	};

	// A scene graph built by hand, without the byte writer: the nodes of Chain from the root down, the particle
	// geometry under them, and one NiParticleSystemController per entry of ControllerFlags, chained through the
	// Next link of its time controller. Blocks: 0 .. Chain.Num()-1 the nodes, Chain.Num() the geometry, then the
	// controllers.
	FMwNif MakeChainNif(const TArray<FChainNode>& Chain, const TArray<uint16>& ControllerFlags)
	{
		FMwNif Nif;
		for (int32 I = 0; I < Chain.Num(); ++I)
		{
			FMwNifBlock& B = Nif.Blocks.AddDefaulted_GetRef();
			B.Type = Chain[I].Type;
			B.Flags = Chain[I].Flags;
			B.Children = {I + 1};
		}
		const int32 Geometry = Nif.Blocks.Num();
		FMwNifBlock& G = Nif.Blocks.AddDefaulted_GetRef();
		G.Type = TEXT("NiRotatingParticles");
		G.Flags = 0x0002;
		G.Controller = Geometry + 1;
		for (int32 I = 0; I < ControllerFlags.Num(); ++I)
		{
			FMwNifBlock& C = Nif.Blocks.AddDefaulted_GetRef();
			C.Type = TEXT("NiParticleSystemController");
			C.TimeController.Flags = ControllerFlags[I];
			C.TimeController.Next = I + 1 < ControllerFlags.Num() ? Geometry + 2 + I : -1;
			C.TimeController.StartTime = 0.f;
			C.TimeController.StopTime = 100.f;
			C.ParticleController.NumParticles = 5 + I;
			C.ParticleController.Lifetime = 3.f;
			C.ParticleController.LifetimeRandom = 1.f;
			C.ParticleController.Size = 1.f;
			C.ParticleController.StartTime = 0.f;
			C.ParticleController.StopTime = 10.f;
		}
		return Nif;
	}

	// A system built by hand: the tests of the rules do not need a NIF behind them.
	FMwParticleSystemDesc BaseDesc()
	{
		FMwParticleSystemDesc D;
		D.bLocalSpace = true;
		D.bAutoPlay = true;
		D.Quota = 1000;
		D.DefaultSize = 1.f;
		D.StartTime = 0.f;
		D.StopTime = 1000.f;
		return D;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwParticleReaderTest, "MorrowindUE.Data.ParticleSim.Reader", MW_TEST_FLAGS)

bool FMwParticleReaderTest::RunTest(const FString&)
{
	FMwNif Nif;
	FString Error;
	TestTrue(TEXT("particle nif parses"), MwParseNif(MakeParticleNif(), Nif, Error));
	if (!Error.IsEmpty())
	{
		AddWarning(FString::Printf(TEXT("parse error: %s"), *Error));
	}
	if (!Nif.Blocks.IsValidIndex(4))
	{
		return false;
	}
	const FMwNifBlock& Node = Nif.Blocks[1];
	TestEqual(TEXT("particle node type"), Node.Type, FString(TEXT("NiBSParticleNode")));
	TestEqual(TEXT("particle node data"), Node.Data, -1); // a NiBSParticleNode has no data link, the geometry is a child
	TestEqual(TEXT("particle node controller"), Node.Controller, 4);

	const FMwNifParticleSystemController& C = Nif.Blocks[4].ParticleController;
	TestEqual(TEXT("velocity"), C.Velocity, 4.f);
	TestEqual(TEXT("velocityRandom"), C.VelocityRandom, 2.f);
	TestEqual(TEXT("verticalDir"), C.VerticalDir, 0.3f);
	TestEqual(TEXT("verticalAngle"), C.VerticalAngle, 0.5f);
	TestEqual(TEXT("horizontalDir"), C.HorizontalDir, 0.1f);
	TestEqual(TEXT("horizontalAngle"), C.HorizontalAngle, 0.4f);
	TestEqual(TEXT("normal X"), C.Normal.X, 0.f);
	TestEqual(TEXT("normal Y"), C.Normal.Y, 1.f);
	TestEqual(TEXT("normal Z"), C.Normal.Z, 0.f);
	TestEqual(TEXT("colour R"), C.Color.X, 0.2f);
	TestEqual(TEXT("colour A"), C.Color.W, 0.5f);
	TestEqual(TEXT("size"), C.Size, 2.5f);
	TestEqual(TEXT("controller start"), C.StartTime, 0.f);
	TestEqual(TEXT("controller stop"), C.StopTime, 100.f);
	TestEqual(TEXT("reset"), int32(C.Reset), 1);
	TestEqual(TEXT("emitRate"), C.EmitRate, 10.f);
	TestEqual(TEXT("lifetime"), C.Lifetime, 3.f);
	TestEqual(TEXT("lifetimeRandom"), C.LifetimeRandom, 1.f);
	TestEqual(TEXT("emitFlags"), int32(C.EmitFlags), 0);
	TestEqual(TEXT("offsetRandom X"), C.OffsetRandom.X, 2.f);
	TestEqual(TEXT("offsetRandom Y"), C.OffsetRandom.Y, 4.f);
	TestEqual(TEXT("offsetRandom Z"), C.OffsetRandom.Z, 6.f);
	TestEqual(TEXT("emitter link"), C.Emitter, 0);
	TestEqual(TEXT("numParticles"), C.NumParticles, 5);
	TestEqual(TEXT("activeCount"), C.ActiveCount, 2);
	TestEqual(TEXT("particle count"), C.Particles.Num(), 5);
	TestEqual(TEXT("particle 0 velocity X"), C.Particles[0].Velocity.X, 1.f);
	TestEqual(TEXT("particle 0 age"), C.Particles[0].Age, 0.5f);
	TestEqual(TEXT("particle 0 lifespan"), C.Particles[0].Lifespan, 4.f);
	TestEqual(TEXT("particle 0 timestamp"), C.Particles[0].Timestamp, 0.25f);
	TestEqual(TEXT("particle 4 vertex"), C.Particles[4].Vertex, 0);
	TestEqual(TEXT("modifier link"), C.Modifier, 5);
	TestEqual(TEXT("collider link"), C.Collider, 6);
	TestEqual(TEXT("dynamic bounding volume"), int32(C.DynamicBoundingVolume), 0);

	const FMwNifParticlesData& D = Nif.Blocks[3].ParticlesData;
	TestEqual(TEXT("data numParticles"), D.NumParticles, 5);
	TestEqual(TEXT("data radius"), D.Radius, 1.5f);
	TestEqual(TEXT("data activeCount"), D.ActiveCount, 2);
	TestEqual(TEXT("data sizes"), D.Sizes.Num(), 2);
	TestEqual(TEXT("data size 0"), D.Sizes[0], 1.25f);
	TestEqual(TEXT("data vertices"), D.Vertices.Num(), 2);
	TestEqual(TEXT("data vertex 0 X"), D.Vertices[0].X, 1.f);
	TestEqual(TEXT("data vertex 1 Y"), D.Vertices[1].Y, 2.f);
	// The mesh builder must not see the particle vertices.
	TestEqual(TEXT("particle data draws no mesh vertices"), Nif.Blocks[3].Vertices.Num(), 0);

	const FMwNifGrowFade& G = Nif.Blocks[5].GrowFade;
	TestEqual(TEXT("grow"), G.Grow, 0.5f);
	TestEqual(TEXT("fade"), G.Fade, 0.25f);
	TestEqual(TEXT("grow fade next"), G.Next, 7);

	const FMwNifGravity& Gr = Nif.Blocks[7].Gravity;
	TestEqual(TEXT("gravity force"), Gr.Force, 3.f);
	TestEqual(TEXT("gravity decay"), Gr.Decay, 0.1f);
	TestEqual(TEXT("gravity type"), Gr.Type, 1);
	TestEqual(TEXT("gravity position X"), Gr.Position.X, 10.f);
	TestEqual(TEXT("gravity direction Z"), Gr.Direction.Z, 1.f);

	TestEqual(TEXT("colour modifier data"), Nif.Blocks[8].ColorModifier.Data, 9);
	TestEqual(TEXT("colour modifier next"), Nif.Blocks[8].ColorModifier.Next, 10);
	TestEqual(TEXT("colour key count"), Nif.Blocks[9].ColorKeys.Values.Num(), 2);
	TestEqual(TEXT("colour key 0 R"), Nif.Blocks[9].ColorKeys.Values[0].X, 1.f);
	TestEqual(TEXT("colour key 0 A"), Nif.Blocks[9].ColorKeys.Values[0].W, 0.2f);
	TestEqual(TEXT("colour key 1 time"), Nif.Blocks[9].ColorKeys.Times[1], 1.f);
	TestEqual(TEXT("colour key 1 B"), Nif.Blocks[9].ColorKeys.Values[1].Z, 1.f);

	const FMwNifParticleRotation& Pr = Nif.Blocks[10].ParticleRotation;
	TestEqual(TEXT("rotation random axis"), int32(Pr.RandomInitialAxis), 1);
	TestEqual(TEXT("rotation axis Y"), Pr.InitialAxis.Y, 1.f);
	TestEqual(TEXT("rotation speed"), Pr.RotationSpeed, 2.5f);

	const FMwNifPlanarCollider& Pc = Nif.Blocks[6].PlanarCollider;
	TestEqual(TEXT("bounce factor"), Pc.BounceFactor, 0.7f);
	TestEqual(TEXT("extents X"), Pc.Extents.X, 10.f);
	TestEqual(TEXT("extents Y"), Pc.Extents.Y, 20.f);
	TestEqual(TEXT("collider position Z"), Pc.Position.Z, 3.f);
	TestEqual(TEXT("collider x X"), Pc.XVector.X, 1.f);
	TestEqual(TEXT("collider y Y"), Pc.YVector.Y, 1.f);
	TestEqual(TEXT("collider normal Z"), Pc.PlaneNormal.Z, 1.f);
	TestEqual(TEXT("collider plane distance"), Pc.PlaneDistance, 5.f);

	// The system the reader gives the simulation.
	FMwParticleSim Sim;
	FString BuildError;
	TestTrue(TEXT("system builds"), Sim.Build(Nif, 1, BuildError));
	TestEqual(TEXT("quota"), Sim.Quota(), 5);
	TestEqual(TEXT("emit rate (numParticles / (lifetime + lifetimeRandom/2))"), Sim.GetDesc().EmitRate, 5.f / 3.5f);
	TestEqual(TEXT("min speed"), Sim.GetDesc().MinSpeed, 3.f);
	TestEqual(TEXT("max speed"), Sim.GetDesc().MaxSpeed, 5.f);
	TestEqual(TEXT("operator count"), Sim.GetDesc().Operators.Num(), 5);
	TestEqual(TEXT("initial particles"), Sim.GetDesc().Initial.Num(), 2);
	if (Sim.GetDesc().Initial.Num() > 0)
	{
		TestEqual(TEXT("initial particle position"), Sim.GetDesc().Initial[0].Position.X, 1.f);
		TestEqual(TEXT("initial particle size"), Sim.GetDesc().Initial[0].Size, 2.5f * 1.25f);
	}
	AddInfo(FString::Printf(TEXT("fixture: controller %d numParticles %d quota %d data %d emit rate %g ops %d"),
																 Sim.GetDesc().Controller, Sim.GetDesc().NumParticles, Sim.GetDesc().Quota,
																 Sim.GetDesc().ParticleData, Sim.GetDesc().EmitRate, Sim.GetDesc().Operators.Num()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwParticleRulesTest, "MorrowindUE.Data.ParticleSim.Rules", MW_TEST_FLAGS)

bool FMwParticleRulesTest::RunTest(const FString&)
{
	// ControllerFunction::calculate: cycle wraps, reverse comes back, constant holds the end.
	{
		TestEqual(TEXT("inside the range"), MwControllerTime(1.f, 0.f, 0.f, 2.f, 0, 1.5f), 1.5f);
		TestEqual(TEXT("cycle wraps"), MwControllerTime(1.f, 0.f, 0.f, 2.f, 0, 7.5f), 1.5f);
		TestEqual(TEXT("reverse on an odd cycle"), MwControllerTime(1.f, 0.f, 0.f, 2.f, 1, 2.5f), 1.5f);
		TestEqual(TEXT("reverse on an even cycle"), MwControllerTime(1.f, 0.f, 0.f, 2.f, 1, 4.5f), 0.5f);
		TestEqual(TEXT("constant holds the stop"), MwControllerTime(1.f, 0.f, 0.f, 2.f, 2, 9.f), 2.f);
		TestEqual(TEXT("frequency and phase"), MwControllerTime(2.f, 1.f, 0.f, 10.f, 0, 3.f), 7.f);
		TestEqual(TEXT("an empty range answers its start"), MwControllerTime(1.f, 0.f, 1.f, 1.f, 0, 5.f), 1.f);
	}
	// handleParticleEmitter: the three rules of the ConstantRateCounter.
	{
		FMwParticleSim Sim;
		Sim.SetSeed(1234u);
		FMwParticleSystemDesc D = BaseDesc();
		D.EmitFlags = MwEmitFlagNoAutoAdjust;
		D.EmitRate = 7.f;
		D.Lifetime = 10.f;
		D.LifetimeRandom = 0.f;
		Sim.SetDesc(D);
		Sim.Step(1.f, FTransform::Identity);
		TestEqual(TEXT("noAutoAdjust emits emitRate per second"), Sim.LiveCount(), 7);
	}
	{
		FMwParticleSim Sim;
		Sim.SetSeed(1234u);
		FMwParticleSystemDesc D = BaseDesc();
		D.EmitRate = 50.f;
		D.Lifetime = 0.f;
		D.LifetimeRandom = 0.f;
		Sim.SetDesc(D);
		for (int32 I = 0; I < 10; ++I)
		{
			Sim.Step(0.1f, FTransform::Identity);
		}
		TestEqual(TEXT("lifetime 0 and lifetimeRandom 0 emit nothing"), Sim.LiveCount(), 0);
	}
	{
		FMwParticleSim Sim;
		Sim.SetSeed(1234u);
		FMwParticleSystemDesc D = BaseDesc();
		D.NumParticles = 100;
		D.Lifetime = 2.f;
		D.LifetimeRandom = 1.f;
		Sim.SetDesc(D);
		for (int32 I = 0; I < 10; ++I)
		{
			Sim.Step(0.1f, FTransform::Identity);
		}
		// 100 / (2 + 1/2) = 40 particles per second, one second of stepping.
		TestEqual(TEXT("auto adjusted rate"), Sim.GetDesc().EmitRate, 40.f);
		TestEqual(TEXT("auto adjusted count after 1 s"), Sim.LiveCount(), 40);
	}

	// ParticleShooter::shoot: the speed, the lifetime and the direction.
	{
		FMwParticleSim Sim;
		Sim.SetSeed(7u);
		FMwParticleSystemDesc D = BaseDesc();
		D.EmitFlags = MwEmitFlagNoAutoAdjust;
		D.EmitRate = 200.f;
		D.MinSpeed = 3.f;
		D.MaxSpeed = 5.f;
		D.Lifetime = 2.f;
		D.LifetimeRandom = 1.f;
		D.HorizontalDir = 0.f;
		D.HorizontalAngle = 0.f;
		D.VerticalDir = 0.f;
		D.VerticalAngle = 0.f;
		Sim.SetDesc(D);
		Sim.Step(1.f, FTransform::Identity);
		float MinSeen = 1e9f;
		float MaxSeen = -1e9f;
		float LifeMin = 1e9f;
		float LifeMax = -1e9f;
		int32 Straight = 0;
		for (const FMwParticle& P : Sim.GetParticles())
		{
			const float Speed = P.Velocity.Size();
			MinSeen = FMath::Min(MinSeen, Speed);
			MaxSeen = FMath::Max(MaxSeen, Speed);
			LifeMin = FMath::Min(LifeMin, P.Lifetime);
			LifeMax = FMath::Max(LifeMax, P.Lifetime);
			if (FMath::Abs(P.Velocity.X) < 1e-6f && FMath::Abs(P.Velocity.Y) < 1e-6f && P.Velocity.Z > 0.f)
			{
				++Straight;
			}
		}
		TestEqual(TEXT("shot particles"), Sim.LiveCount(), 200);
		TestTrue(TEXT("speeds inside [min, max]"), MinSeen >= 3.f - 1e-5f && MaxSeen <= 5.f + 1e-5f);
		TestTrue(TEXT("speed range is used"), MaxSeen - MinSeen > 1.5f);
		TestTrue(TEXT("lifetimes inside [lifetime - random, lifetime + random]"),
				LifeMin >= 1.f - 1e-5f && LifeMax <= 3.f + 1e-5f);
		// shoot(): with both angles 0 the direction is (0,0,1), the axis of the emitter.
		TestEqual(TEXT("every particle shoots along the axis"), Straight, 200);
	}

	// GrowFadeAffector::operate at age 0, grow/2, mid life and lifetime - fade/2.
	{
		FMwParticleSim Sim;
		Sim.SetSeed(1u);
		FMwParticleSystemDesc D = BaseDesc();
		D.DefaultSize = 2.f;
		FMwParticleOperator Op;
		Op.Kind = FMwParticleOperator::GrowFade;
		Op.Grow = 1.f;
		Op.Fade = 1.f;
		D.Operators.Add(Op);
		Sim.SetDesc(D);
		const float Ages[4] = {0.f, 0.5f, 2.f, 3.5f};
		const float Want[4] = {0.f, 1.f, 2.f, 1.f};
		for (int32 I = 0; I < 4; ++I)
		{
			FMwParticle P;
			P.Age = Ages[I];
			P.Lifetime = 4.f;
			Sim.AddParticle(P);
		}
		Sim.Step(0.f, FTransform::Identity);
		for (int32 I = 0; I < 4; ++I)
		{
			TestTrue(FString::Printf(TEXT("grow fade size at age %g"), Ages[I]),
					FMath::Abs(Sim.GetParticles()[I].Size - Want[I]) < 1e-6f);
		}
	}

	// ParticleColorAffector::operate: the key at age / lifetime, the alpha of the key.
	{
		FMwParticleSim Sim;
		Sim.SetSeed(1u);
		FMwParticleSystemDesc D = BaseDesc();
		FMwParticleOperator Op;
		Op.Kind = FMwParticleOperator::Color;
		Op.Times = {0.f, 1.f};
		Op.Values = {FVector4f(1.f, 0.f, 0.f, 0.2f), FVector4f(0.f, 0.f, 1.f, 0.8f)};
		D.Operators.Add(Op);
		Sim.SetDesc(D);
		const float Ratios[3] = {0.f, 0.5f, 1.f};
		for (float Ratio : Ratios)
		{
			FMwParticle P;
			P.Age = Ratio;
			P.Lifetime = 1.f;
			Sim.AddParticle(P);
		}
		Sim.Step(0.f, FTransform::Identity);
		TestTrue(TEXT("colour at 0"), FMath::Abs(Sim.GetParticles()[0].Color.X - 1.f) < 1e-6f &&
				FMath::Abs(Sim.GetParticles()[0].Alpha - 0.2f) < 1e-6f);
		TestTrue(TEXT("colour at 0.5"), FMath::Abs(Sim.GetParticles()[1].Color.X - 0.5f) < 1e-6f &&
				FMath::Abs(Sim.GetParticles()[1].Color.Z - 0.5f) < 1e-6f &&
				FMath::Abs(Sim.GetParticles()[1].Alpha - 0.5f) < 1e-6f);
		TestTrue(TEXT("colour at 1"), FMath::Abs(Sim.GetParticles()[2].Color.Z - 1.f) < 1e-6f &&
				FMath::Abs(Sim.GetParticles()[2].Alpha - 0.8f) < 1e-6f);
	}

	// GravityAffector::operate, wind: velocity += direction * force * dt * decay * 1.6.
	{
		FMwParticleSim Sim;
		Sim.SetSeed(1u);
		FMwParticleSystemDesc D = BaseDesc();
		FMwParticleOperator Op;
		Op.Kind = FMwParticleOperator::Gravity;
		Op.GravityType = 0;
		Op.Force = 1.f;
		Op.Decay = 0.f;
		Op.Direction = FVector3f(0.f, 0.f, 1.f);
		D.Operators.Add(Op);
		Sim.SetDesc(D);
		FMwParticle P;
		P.Lifetime = 10.f;
		Sim.AddParticle(P);
		Sim.Step(0.5f, FTransform::Identity);
		TestTrue(TEXT("wind gravity adds force * dt * 1.6"), FMath::Abs(Sim.GetParticles()[0].Velocity.Z - 0.8f) < 1e-6f);
	}
	// Wind with decay: the distance to the plane of the gravity, exp(-decay * distance).
	{
		FMwParticleSim Sim;
		Sim.SetSeed(1u);
		FMwParticleSystemDesc D = BaseDesc();
		FMwParticleOperator Op;
		Op.Kind = FMwParticleOperator::Gravity;
		Op.GravityType = 0;
		Op.Force = 1.f;
		Op.Decay = 0.1f;
		Op.Position = FVector3f(0.f, 0.f, 0.f);
		Op.Direction = FVector3f(0.f, 0.f, 1.f);
		D.Operators.Add(Op);
		Sim.SetDesc(D);
		FMwParticle P;
		P.Position = FVector3f(0.f, 0.f, 10.f);
		P.Lifetime = 10.f;
		Sim.AddParticle(P);
		Sim.Step(1.f, FTransform::Identity);
		const float Want = 1.6f * FMath::Exp(-0.1f * 10.f);
		TestTrue(TEXT("wind decay by the distance to the gravity plane"),
				FMath::Abs(Sim.GetParticles()[0].Velocity.Z - Want) < 1e-6f);
	}
	// Point gravity: pulled towards the position.
	{
		FMwParticleSim Sim;
		Sim.SetSeed(1u);
		FMwParticleSystemDesc D = BaseDesc();
		FMwParticleOperator Op;
		Op.Kind = FMwParticleOperator::Gravity;
		Op.GravityType = 1;
		Op.Force = 2.f;
		Op.Decay = 0.f;
		Op.Position = FVector3f(10.f, 0.f, 0.f);
		D.Operators.Add(Op);
		Sim.SetDesc(D);
		FMwParticle P;
		P.Lifetime = 10.f;
		Sim.AddParticle(P);
		Sim.Step(1.f, FTransform::Identity);
		TestTrue(TEXT("point gravity pulls towards the position"),
				FMath::Abs(Sim.GetParticles()[0].Velocity.X - 3.2f) < 1e-6f &&
				FMath::Abs(Sim.GetParticles()[0].Velocity.Y) < 1e-6f);
	}

	// PlanarCollider::operate: a particle crossing the plane bounces with the bounce factor.
	{
		FMwParticleSim Sim;
		Sim.SetSeed(1u);
		FMwParticleSystemDesc D = BaseDesc();
		FMwParticleOperator Op;
		Op.Kind = FMwParticleOperator::PlanarCollider;
		Op.BounceFactor = 0.5f;
		Op.Extents = FVector2f(10.f, 10.f);
		Op.Position = FVector3f::ZeroVector;
		Op.XVector = FVector3f(1.f, 0.f, 0.f);
		Op.YVector = FVector3f(0.f, 1.f, 0.f);
		Op.PlaneNormal = FVector3f(0.f, 0.f, 1.f);
		Op.PlaneDistance = 0.f;
		D.Operators.Add(Op);
		Sim.SetDesc(D);
		FMwParticle P;
		P.Position = FVector3f(1.f, 1.f, -1.f);
		P.Velocity = FVector3f(0.f, 0.f, -2.f);
		P.Lifetime = 10.f;
		Sim.AddParticle(P);
		Sim.Step(0.f, FTransform::Identity);
		TestTrue(TEXT("the particle bounces off the plane"),
				FMath::Abs(Sim.GetParticles()[0].Velocity.Z - 1.f) < 1e-6f &&
				FMath::Abs(Sim.GetParticles()[0].Velocity.X) < 1e-6f);
		// A particle outside the extents does not bounce.
		FMwParticle Q;
		Q.Position = FVector3f(100.f, 0.f, -1.f);
		Q.Velocity = FVector3f(0.f, 0.f, -2.f);
		Q.Lifetime = 10.f;
		Sim.AddParticle(Q);
		Sim.Step(0.f, FTransform::Identity);
		TestTrue(TEXT("outside the extents no bounce"),
				FMath::Abs(Sim.GetParticles()[1].Velocity.Z + 2.f) < 1e-6f);
	}

	// Death: a particle older than its lifetime is gone.
	{
		FMwParticleSim Sim;
		Sim.SetSeed(1u);
		FMwParticleSystemDesc D = BaseDesc();
		Sim.SetDesc(D);
		FMwParticle P;
		P.Age = 0.f;
		P.Lifetime = 1.f;
		Sim.AddParticle(P);
		for (int32 I = 0; I < 10; ++I)
		{
			Sim.Step(0.2f, FTransform::Identity);
		}
		TestEqual(TEXT("particles die after their lifetime"), Sim.LiveCount(), 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwParticleEmitterNodeTest, "MorrowindUE.Data.ParticleEmitterNode", MW_TEST_FLAGS)

bool FMwParticleEmitterNodeTest::RunTest(const FString&)
{
	// One particle per Step of 1 s: the rate of the file (noAutoAdjust), a lifetime long enough that the particle is
	// still alive when it is looked at. Both angles of the shooter are 0, so ParticleShooter::shoot gives the axis
	// direction (0,0,1) times the speed.
	auto OneParticleDesc = [](float Speed)
	{
		FMwParticleSystemDesc D = BaseDesc();
		D.EmitFlags = MwEmitFlagNoAutoAdjust;
		D.EmitRate = 1.f;
		D.Lifetime = 10.f;
		D.LifetimeRandom = 0.f;
		D.MinSpeed = Speed;
		D.MaxSpeed = Speed;
		D.HorizontalDir = 0.f;
		D.HorizontalAngle = 0.f;
		D.VerticalDir = 0.f;
		D.VerticalAngle = 0.f;
		return D;
	};

	// The velocity of the new particle goes through the transform of the emitter node too: a world space system with
	// an identity EmitterToNode and a node turned 90 degrees around X shoots (0,0,1) to (0,-10,0).
	{
		FMwParticleSim Sim;
		Sim.SetSeed(1u);
		FMwParticleSystemDesc D = OneParticleDesc(10.f);
		D.bLocalSpace = false;
		D.EmitterToNode = FTransform::Identity;
		Sim.SetDesc(D);
		const FTransform EmitterToWorld(FQuat(FVector(1.0, 0.0, 0.0), FMath::DegreesToRadians(90.0)));
		Sim.Step(1.f, EmitterToWorld);
		TestEqual(TEXT("one particle emitted in one second"), Sim.LiveCount(), 1);
		if (Sim.GetParticles().Num() > 0)
		{
			const FVector3f V = Sim.GetParticles()[0].Velocity;
			TestTrue(TEXT("the velocity is turned by the attitude of the emitter node"),
				FMath::Abs(V.X) < 1e-5f && FMath::Abs(V.Y + 10.f) < 1e-5f && FMath::Abs(V.Z) < 1e-5f);
			AddInfo(FString::Printf(TEXT("emitter node: world space velocity (%g, %g, %g)"), V.X, V.Y, V.Z));
		}
	}

	// The position as well: the emitter node 100 units above the particle node, the particle node at (1000,0,0) in
	// the world. With no speed the particle stays where it was born.
	{
		FMwParticleSim Sim;
		Sim.SetSeed(1u);
		FMwParticleSystemDesc D = OneParticleDesc(0.f);
		D.bLocalSpace = false;
		D.EmitterToNode = FTransform(FVector(0.0, 100.0, 0.0));
		Sim.SetDesc(D);
		Sim.Step(1.f, FTransform(FVector(1000.0, 0.0, 0.0)));
		TestEqual(TEXT("one particle emitted"), Sim.LiveCount(), 1);
		if (Sim.GetParticles().Num() > 0)
		{
			const FVector3f P = Sim.GetParticles()[0].Position;
			TestTrue(TEXT("a world space particle is born at the emitter node in the world"),
				FMath::Abs(P.X - 1000.f) < 1e-4f && FMath::Abs(P.Y - 100.f) < 1e-4f && FMath::Abs(P.Z) < 1e-4f);
			TestTrue(TEXT("the velocity of a system with no speed is zero"), Sim.GetParticles()[0].Velocity.Size() < 1e-6f);
			AddInfo(FString::Printf(TEXT("emitter node: world space position (%g, %g, %g)"), P.X, P.Y, P.Z));
		}
	}

	// A local space system never uses EmitterToWorld: the particle is born in the space of its own node.
	{
		FMwParticleSim Sim;
		Sim.SetSeed(1u);
		FMwParticleSystemDesc D = OneParticleDesc(0.f);
		D.bLocalSpace = true;
		D.EmitterToNode = FTransform(FVector(0.0, 100.0, 0.0));
		Sim.SetDesc(D);
		Sim.Step(1.f, FTransform(FVector(1000.0, 0.0, 0.0)));
		TestEqual(TEXT("one particle emitted"), Sim.LiveCount(), 1);
		if (Sim.GetParticles().Num() > 0)
		{
			const FVector3f P = Sim.GetParticles()[0].Position;
			TestTrue(TEXT("a local space particle is born at the emitter node, not at the root"),
				FMath::Abs(P.X) < 1e-4f && FMath::Abs(P.Y - 100.f) < 1e-4f && FMath::Abs(P.Z) < 1e-4f);
		}
	}

	// The emitter node of a NIF: its transform in the space of the particle node, scale removed.
	{
		FMwNif Nif;
		FString ParseError;
		TestTrue(TEXT("the emitter fixture parses"), MwParseNif(MakeEmitterNif(FVector3f(0.f, 0.f, 0.f), FVector3f(0.f, 5.f, 0.f)), Nif, ParseError));
		if (!ParseError.IsEmpty())
		{
			AddWarning(FString::Printf(TEXT("parse error: %s"), *ParseError));
		}
		FMwParticleSim Sim;
		FString BuildError;
		TestTrue(TEXT("the system builds"), Sim.Build(Nif, 1, BuildError));
		if (!BuildError.IsEmpty())
		{
			AddWarning(FString::Printf(TEXT("build error: %s"), *BuildError));
		}
		const FTransform ToNode = Sim.GetDesc().EmitterToNode;
		const FVector T = ToNode.GetLocation();
		TestTrue(TEXT("the emitter node sits 5 units above the particle node"),
			FMath::Abs(T.X) < 1e-4 && FMath::Abs(T.Y - 5.0) < 1e-4 && FMath::Abs(T.Z) < 1e-4);
		TestTrue(TEXT("the scale of the emitter node transform is removed"),
			FMath::Abs(ToNode.GetScale3D().X - 1.0) < 1e-6 && FMath::Abs(ToNode.GetScale3D().Y - 1.0) < 1e-6 &&
			FMath::Abs(ToNode.GetScale3D().Z - 1.0) < 1e-6);
		// The translation of the emitter node is no longer the emitter position of the description: it is only the
		// one a hand built system puts there.
		TestTrue(TEXT("the emitter position of a built system is not the translation of its emitter node"),
			FMath::Abs(Sim.GetDesc().EmitterPosition.Y) < 1e-6f);
		AddInfo(FString::Printf(TEXT("emitter node of the fixture: translation (%g, %g, %g) scale (%g, %g, %g)"),
			T.X, T.Y, T.Z, ToNode.GetScale3D().X, ToNode.GetScale3D().Y, ToNode.GetScale3D().Z));

		// A translation both the particle node and the emitter node carry cancels out.
		FMwNif Shared;
		TestTrue(TEXT("the shared translation fixture parses"),
			MwParseNif(MakeEmitterNif(FVector3f(0.f, 3.f, 0.f), FVector3f(0.f, 3.f, 0.f)), Shared, ParseError));
		FMwParticleSim SharedSim;
		TestTrue(TEXT("the shared translation system builds"), SharedSim.Build(Shared, 1, BuildError));
		const FVector S = SharedSim.GetDesc().EmitterToNode.GetLocation();
		TestTrue(TEXT("a translation shared by the node and the emitter cancels out"),
			FMath::Abs(S.X) < 1e-4 && FMath::Abs(S.Y) < 1e-4 && FMath::Abs(S.Z) < 1e-4);
		AddInfo(FString::Printf(TEXT("emitter node with a shared translation: (%g, %g, %g)"), S.X, S.Y, S.Z));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwParticleFlagsTest, "MorrowindUE.Data.ParticleFlags", MW_TEST_FLAGS)

bool FMwParticleFlagsTest::RunTest(const FString&)
{
	// handleNode: animflags starts at 0 at the root and a NiBSAnimationNode or a NiBSParticleNode on the way down
	// replaces it with its own flags. The geometry of the system takes what came down to it, not its own flags.
	{
		const FMwNif Nif = MakeChainNif({{TEXT("NiNode"), 0xffff}, {TEXT("NiBSParticleNode"), 0x00aa}}, {MwControllerFlagActive});
		const int32 Geometry = 2;
		const TArray<int32> Chain = MwParticleNodeChain(Nif, Geometry);
		TestEqual(TEXT("the chain runs from the root to the geometry"), Chain.Num(), 3);
		TestEqual(TEXT("the particle node of the chain gives its flags"), int32(MwParticleAnimFlags(Nif, Chain)), 0x00aa);
		FMwParticleSim Sim;
		FString Error;
		TestTrue(TEXT("the system of the geometry builds"), Sim.Build(Nif, Geometry, Error));
		TestTrue(TEXT("0x0080 is the local space bit"), Sim.GetDesc().bLocalSpace);
		TestTrue(TEXT("0x0020 is the auto play bit"), Sim.GetDesc().bAutoPlay);
		TestEqual(TEXT("a node with an active particle controller is a system"), MwFindParticleSystems(Nif), TArray<int32>{Geometry});
		AddInfo(FString::Printf(TEXT("flags 0x00aa: local %d auto play %d"), Sim.GetDesc().bLocalSpace ? 1 : 0, Sim.GetDesc().bAutoPlay ? 1 : 0));
	}
	// One of the two bits only.
	{
		FMwParticleSim Sim;
		FString Error;
		const FMwNif AutoOnly = MakeChainNif({{TEXT("NiNode"), 0xffff}, {TEXT("NiBSParticleNode"), 0x002a}}, {MwControllerFlagActive});
		TestTrue(TEXT("the system with 0x002a builds"), Sim.Build(AutoOnly, 2, Error));
		TestFalse(TEXT("0x002a has no local space bit"), Sim.GetDesc().bLocalSpace);
		TestTrue(TEXT("0x002a has the auto play bit"), Sim.GetDesc().bAutoPlay);
		const FMwNif LocalOnly = MakeChainNif({{TEXT("NiNode"), 0xffff}, {TEXT("NiBSParticleNode"), 0x008a}}, {MwControllerFlagActive});
		TestTrue(TEXT("the system with 0x008a builds"), Sim.Build(LocalOnly, 2, Error));
		TestTrue(TEXT("0x008a has the local space bit"), Sim.GetDesc().bLocalSpace);
		TestFalse(TEXT("0x008a has no auto play bit"), Sim.GetDesc().bAutoPlay);
	}
	// No such node on the way: the flags are 0, so the system is world space and frozen.
	{
		const FMwNif Nif = MakeChainNif({{TEXT("NiNode"), 0x000c}}, {MwControllerFlagActive});
		TestEqual(TEXT("no particle node gives no flags"), int32(MwParticleAnimFlags(Nif, MwParticleNodeChain(Nif, 1))), 0);
		FMwParticleSim Sim;
		FString Error;
		TestTrue(TEXT("the system builds"), Sim.Build(Nif, 1, Error));
		TestFalse(TEXT("without the local space bit the system is world space"), Sim.GetDesc().bLocalSpace);
		TestFalse(TEXT("without the auto play bit the system is frozen"), Sim.GetDesc().bAutoPlay);
	}
	// The nearest of the two node types wins: the last one of the chain.
	{
		const FMwNif Nif = MakeChainNif({{TEXT("NiBSAnimationNode"), 0x0020}, {TEXT("NiBSParticleNode"), 0x0080}}, {MwControllerFlagActive});
		TestEqual(TEXT("the nearest particle node of the chain wins"), int32(MwParticleAnimFlags(Nif, MwParticleNodeChain(Nif, 2))), 0x0080);
		FMwParticleSim Sim;
		FString Error;
		TestTrue(TEXT("the system builds"), Sim.Build(Nif, 2, Error));
		TestTrue(TEXT("0x0080 is local space"), Sim.GetDesc().bLocalSpace);
		TestFalse(TEXT("0x0080 is not auto play"), Sim.GetDesc().bAutoPlay);
	}
	// handleParticleSystem skips the controllers that are not active (components/nif/base.hpp Flag_Active).
	{
		const FMwNif Nif = MakeChainNif({{TEXT("NiNode"), 0xffff}, {TEXT("NiBSParticleNode"), 0x00aa}}, {0x0001});
		TestEqual(TEXT("an inactive controller gives no system"), MwFindParticleSystems(Nif), TArray<int32>{});
		FMwParticleSim Sim;
		FString Error;
		TestFalse(TEXT("Build fails on an inactive controller"), Sim.Build(Nif, 2, Error));
		TestTrue(TEXT("the error names the missing controller"), Error.Contains(TEXT("no particle controller")));
	}
	// Two active controllers next to each other: the last one of the chain is the system's controller.
	{
		const FMwNif Nif = MakeChainNif({{TEXT("NiNode"), 0xffff}, {TEXT("NiBSParticleNode"), 0x00aa}}, {MwControllerFlagActive, MwControllerFlagActive});
		FMwParticleSim Sim;
		FString Error;
		TestTrue(TEXT("the system builds"), Sim.Build(Nif, 2, Error));
		TestEqual(TEXT("the last active controller wins"), Sim.GetDesc().Controller, 4);
		TestEqual(TEXT("its particle count is the one of that controller"), Sim.GetDesc().NumParticles, 6);
		TestEqual(TEXT("the quota comes from it too"), Sim.GetDesc().Quota, 6);
		AddInfo(FString::Printf(TEXT("two active controllers: controller %d numParticles %d"), Sim.GetDesc().Controller, Sim.GetDesc().NumParticles));
	}
	// The second controller is inactive: the first active one stays.
	{
		const FMwNif Nif = MakeChainNif({{TEXT("NiNode"), 0xffff}, {TEXT("NiBSParticleNode"), 0x00aa}}, {MwControllerFlagActive, 0x0001});
		FMwParticleSim Sim;
		FString Error;
		TestTrue(TEXT("the system builds"), Sim.Build(Nif, 2, Error));
		TestEqual(TEXT("the first active controller wins"), Sim.GetDesc().Controller, 3);
		TestEqual(TEXT("its particle count is the one of that controller"), Sim.GetDesc().NumParticles, 5);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwParticleAshcloudTest, "MorrowindUE.Data.ParticleSim.Ashcloud", MW_TEST_FLAGS)

bool FMwParticleAshcloudTest::RunTest(const FString&)
{
	FString DataDir;
	const FString PathsPath = FPaths::Combine(FPaths::ProjectDir(), TEXT(".."), TEXT("config"), TEXT("paths.json"));
	FString PathsText;
	if (FFileHelper::LoadFileToString(PathsText, *PathsPath))
	{
		TSharedPtr<FJsonObject> Json;
		if (FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(PathsText), Json) && Json.IsValid())
		{
			DataDir = Json->GetStringField(TEXT("morrowind_data_path"));
		}
	}
	if (DataDir.IsEmpty())
	{
		AddWarning(TEXT("config/paths.json names no data folder: the ashcloud check is skipped"));
		return true;
	}

	FMwDataFiles Files;
	FString Error;
	if (!Files.Open(DataDir, TArray<FString>{ FPaths::Combine(DataDir, TEXT("Morrowind.bsa")) }, Error))
	{
		AddWarning(FString::Printf(TEXT("Morrowind.bsa did not open (%s): the ashcloud check is skipped"), *Error));
		return true;
	}
	TArray<uint8> Bytes;
	if (!Files.Read(TEXT("meshes/ashcloud.nif"), Bytes))
	{
		AddWarning(TEXT("meshes/ashcloud.nif is not in the archive: the ashcloud check is skipped"));
		return true;
	}
	FMwNif Nif;
	if (!MwParseNif(Bytes, Nif, Error))
	{
		AddWarning(FString::Printf(TEXT("ashcloud.nif did not parse (%s): the ashcloud check is skipped"), *Error));
		return true;
	}

	const TArray<int32> Systems = MwFindParticleSystems(Nif);
	TestEqual(TEXT("ashcloud particle systems"), Systems.Num(), 7);
	int32 TotalLive = 0;
	int32 TotalQuota = 0;
	FString Detail;
	for (int32 Node : Systems)
	{
		FMwParticleSim Sim;
		FString BuildError;
		if (!Sim.Build(Nif, Node, BuildError))
		{
			AddWarning(FString::Printf(TEXT("system on node %d did not build (%s)"), Node, *BuildError));
			continue;
		}
		// The flags of the NiBSParticleNode above the geometry: ashcloud is a local space system that auto plays.
		TestTrue(FString::Printf(TEXT("system %d of ashcloud is a local space system"), Node), Sim.GetDesc().bLocalSpace);
		TestTrue(FString::Printf(TEXT("system %d of ashcloud auto plays"), Node), Sim.GetDesc().bAutoPlay);
		// The flags of the node decide the auto play; the check wants the emitter to run.
		FMwParticleSystemDesc D = Sim.GetDesc();
		D.bAutoPlay = true;
		Sim.SetDesc(D);
		Sim.SetSeed(31u);
		// A storm does not end: ControllerFunction cycles the time of the controller, so after 10 s every system
		// still has live particles (the ashcloud controllers have emit start -2, stop 2).
		int32 MaxLive = 0;
		for (int32 I = 0; I < 300; ++I)
		{
			Sim.Step(1.f / 30.f, FTransform::Identity);
			MaxLive = FMath::Max(MaxLive, Sim.LiveCount());
		}
		const int32 Live = Sim.LiveCount();
		const int32 Quota = Sim.Quota();
		TotalLive += MaxLive;
		TotalQuota += Quota;
		Detail += FString::Printf(TEXT(" node %d: live %d quota %d rate %g life %g liferand %g flags %d start %g stop %g time %g..%g mode %d init %d ops %d;"),
																 Node, Live, Quota, Sim.GetDesc().EmitRate, Sim.GetDesc().Lifetime, Sim.GetDesc().LifetimeRandom,
																 int32(Sim.GetDesc().EmitFlags), Sim.GetDesc().StartTime, Sim.GetDesc().StopTime,
																 Sim.GetDesc().TimeStart, Sim.GetDesc().TimeStop, Sim.GetDesc().Extrapolation, Sim.GetDesc().Initial.Num(), Sim.GetDesc().Operators.Num());
		if (MaxLive == 0)
		{
			AddWarning(FString::Printf(TEXT("system %d emitted nothing in 10 s"), Node));
		}
		TestTrue(FString::Printf(TEXT("system %d still has live particles after 10 s"), Node), Live > 0);
		TestTrue(FString::Printf(TEXT("system %d stays below its quota"), Node), MaxLive <= Quota);
	}
	TestTrue(TEXT("ashcloud emits particles overall"), TotalLive > 0);
	AddInfo(FString::Printf(TEXT("ashcloud: %d systems, %d peak live particles in 10 s, quota total %d, %s"),
							Systems.Num(), TotalLive, TotalQuota, *Detail));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwParticleDeadTest, "MorrowindUE.Data.ParticleSim.DeadRemoved", MW_TEST_FLAGS)

bool FMwParticleDeadTest::RunTest(const FString&)
{
	// A system that runs for a long time must not keep its dead particles: the cost of a frame follows the array.
	FMwParticleSim Sim;
	FMwParticleSystemDesc D;
	D.bLocalSpace = true;
	D.bAutoPlay = true;
	D.Quota = 1000;
	D.NumParticles = 1000;
	D.EmitFlags = MwEmitFlagNoAutoAdjust;
	D.EmitRate = 100.f;
	D.Lifetime = 0.5f;
	D.StartTime = 0.f;
	D.StopTime = 1000000.f;
	D.TimeStart = 0.f;
	D.TimeStop = 1000000.f;
	Sim.SetDesc(D);
	for (int32 Frame = 0; Frame < 3000; ++Frame)
	{
		Sim.Step(1.f / 60.f, FTransform::Identity);
	}
	TestTrue(TEXT("the system still emits"), Sim.LiveCount() > 40);
	TestTrue(TEXT("the array holds about the live particles, not every particle ever born"),
		Sim.GetParticles().Num() <= Sim.LiveCount() + 10);
	AddInfo(FString::Printf(TEXT("live %d, array %d"), Sim.LiveCount(), Sim.GetParticles().Num()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwParticleMotionTest, "MorrowindUE.Data.ParticleSim.Motion", MW_TEST_FLAGS)

bool FMwParticleMotionTest::RunTest(const FString&)
{
	// osgParticle::Particle::update: a particle moves by its velocity, after the operators of the frame changed it.
	FMwParticleSim Sim;
	FMwParticleSystemDesc D;
	D.bLocalSpace = true;
	D.bAutoPlay = true;
	Sim.SetDesc(D);
	FMwParticle P;
	P.Position = FVector3f(1.f, 2.f, 3.f);
	P.Velocity = FVector3f(0.f, 0.f, 10.f);
	P.Lifetime = 10.f;
	Sim.AddParticle(P);
	Sim.Step(0.5f, FTransform::Identity);
	TestEqual(TEXT("z moved by the velocity"), Sim.GetParticles()[0].Position.Z, 8.f);
	TestEqual(TEXT("x stays"), Sim.GetParticles()[0].Position.X, 1.f);
	Sim.Step(0.5f, FTransform::Identity);
	TestEqual(TEXT("and again"), Sim.GetParticles()[0].Position.Z, 13.f);
	return true;
}
