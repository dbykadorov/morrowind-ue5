#pragma once

#include "CoreMinimal.h"
#include "Data/MwNif.h"

// The particle simulation of Morrowind, following OpenMW 0.48: nifloader.cpp handleParticleSystem /
// handleParticleEmitter / handleParticlePrograms build the system, components/nifosg_particle.cpp runs it.
// No UObject and no rendering here: portion 1b draws what this module computes.

// The particle flags of a particle node (OpenMW 0.48 components/nif/node.hpp: ParticleFlag_LocalSpace and
// ParticleFlag_AutoPlay). handleNode carries the animflags down the tree and a NiBSAnimationNode or a
// NiBSParticleNode replaces them with its own flags, so these bits come from animflags, not from the geometry
// block. handleParticleSystem picks RELATIVE_RF when the local space bit is set and freezes the system when the
// auto play bit is not.
constexpr uint16 MwParticleFlagLocalSpace = 0x0080;
constexpr uint16 MwParticleFlagAutoPlay = 0x0020;

// components/nif/base.hpp Flag_Active: Nif::Controller::isActive is this bit of the time controller, and
// handleParticleSystem skips the controllers that do not have it.
constexpr uint16 MwControllerFlagActive = 0x8;

// The emit flags of NiParticleSystemController, the two bytes es3 reads. Bit 0 is "use birth rate", what
// OpenMW calls noAutoAdjust; bit 1 is the NiBSPArrayController "emit at vertex" flag.
constexpr uint16 MwEmitFlagNoAutoAdjust = 0x01;
constexpr uint16 MwEmitFlagEmitAtVertex = 0x02;

// One particle of the system (osgParticle::Particle).
struct FMwParticle
{
	FVector3f Position = FVector3f::ZeroVector;
	FVector3f Velocity = FVector3f::ZeroVector;
	float Age = 0.f;
	float Lifetime = 0.f;
	float Size = 1.f;
	FVector4f Color = FVector4f(1.f, 1.f, 1.f, 1.f);
	float Alpha = 1.f;
	bool Alive = false;
};

// One operator of the ModularProgram (handleParticlePrograms adds the affectors of the controller chain, then
// the colliders, in the order the file chains them).
struct FMwParticleOperator
{
	enum EKind
	{
		GrowFade,
		Gravity,
		Color,
		Rotation,
		PlanarCollider,
	};
	EKind Kind = GrowFade;
	int32 Block = -1;

	// NiParticleGrowFade
	float Grow = 0.f;
	float Fade = 0.f;

	// NiGravity: type 0 wind, 1 point (NifOsg::GravityAffector::ForceType)
	float Force = 0.f;
	float Decay = 0.f;
	int32 GravityType = 0;
	FVector3f Position = FVector3f::ZeroVector;
	FVector3f Direction = FVector3f::ZeroVector;

	// NiParticleColorModifier: the keys of its NiColorData
	TArray<float> Times;
	TArray<FVector4f> Values;

	// NiParticleRotation (unused by OpenMW 0.48, kept as read)
	FVector3f Axis = FVector3f::ZeroVector;
	float RotationSpeed = 0.f;
	uint8 RandomInitialAxis = 0;

	// NiPlanarCollider
	float BounceFactor = 0.f;
	FVector2f Extents = FVector2f::ZeroVector;
	FVector3f Position2 = FVector3f::ZeroVector;
	FVector3f XVector = FVector3f::ZeroVector;
	FVector3f YVector = FVector3f::ZeroVector;
	FVector3f PlaneNormal = FVector3f::ZeroVector;
	float PlaneDistance = 0.f;
};

// A particle system of a NIF node, as handleParticleSystem builds it.
struct FMwParticleSystemDesc
{
	int32 Node = -1;
	int32 Controller = -1;
	int32 ParticleData = -1;
	int32 Emitter = -1;

	bool bLocalSpace = true;
	bool bAutoPlay = true;

	int32 Quota = 0;
	float DefaultSize = 1.f;
	FVector4f DefaultColor = FVector4f(1.f, 1.f, 1.f, 1.f);

	// The counter of handleParticleEmitter and the start / stop time of the controller.
	uint16 EmitFlags = 0;
	int32 NumParticles = 0;
	float EmitRate = 0.f;
	float StartTime = 0.f;
	float StopTime = 0.f;
	// The NiTimeController of the particle controller: ControllerFunction (nifosg/controller.cpp) turns the time of
	// the node into the controller time with them, and the emitter runs while that time is inside start .. stop.
	float Frequency = 1.f;
	float Phase = 0.f;
	float TimeStart = 0.f;
	float TimeStop = 0.f;
	// Nif::Controller::extrapolationMode: 0 cycle, 1 reverse, 2 constant.
	int32 Extrapolation = 0;

	// The shooter of handleParticleEmitter.
	float MinSpeed = 0.f;
	float MaxSpeed = 0.f;
	float HorizontalDir = 0.f;
	float HorizontalAngle = 0.f;
	float VerticalDir = 0.f;
	float VerticalAngle = 0.f;
	float Lifetime = 0.f;
	float LifetimeRandom = 0.f;

	// The box placer of handleParticleEmitter.
	FVector3f OffsetRandom = FVector3f::ZeroVector;
	FVector3f EmitterPosition = FVector3f::ZeroVector;
	// The emitter node in the space of the particle node, without scale (handleParticleEmitter attaches the emitter
	// to partctrl->emitter, and Emitter::emitParticles sends every particle through that transform).
	FTransform EmitterToNode = FTransform::Identity;
	// The geometry vertices of the emitter node, used when the controller emits at a vertex.
	TArray<FVector3f> EmitterVertices;

	bool bEmitAtVertex = false;
	// The NiNodes under the emitter node: the emitter picks one of them at random (Emitter::emitParticles).
	TArray<int32> EmitterTargets;

	// The operators, affectors first then colliders.
	TArray<FMwParticleOperator> Operators;

	// The particles the file stores (handleParticleInitialState).
	TArray<FMwParticle> Initial;
};

// The simulation of one particle system. Step advances it by Dt; the randomness comes from an injectable
// seeded stream so the tests are deterministic.
class FMwParticleSim
{
public:
	// Build the system from a particle node of the NIF (a NiBSParticleNode with a particle controller).
	bool Build(const FMwNif& Nif, int32 ParticleNode, FString& Error);

	// OpenMW's order: emit, age, affectors, colliders, death. EmitterToWorld places the emitter node in the
	// world; it is only used when the system works in world space.
	void Step(float Dt, const FTransform& EmitterToWorld);

	// sky.cpp WrapAroundOperator: fold every live particle back into the box that follows the camera. CameraDelta is
	// how far the camera moved since the last frame. The particle positions stay in the space of the system.
	void WrapAround(const FVector3f& CameraDelta, const FVector3f& Range, const FTransform& EmitterToWorld);

	int32 LiveCount() const
	{
		int32 Count = 0;
		for (const FMwParticle& P : Particles_)
		{
			if (P.Alive)
			{
				++Count;
			}
		}
		return Count;
	}

	// The quota of the system, scaled by SetQuotaScale: the remaster of portion 3a raises it with the density, so a
	// denser effect really holds more particles, not only births them faster.
	int32 Quota() const { return FMath::RoundToInt(Desc_.Quota * QuotaScale); }
	// The particles the last Step created.
	int32 EmittedThisStep() const { return EmittedStep; }
	float Time() const { return Time_; }
	const FMwParticleSystemDesc& GetDesc() const { return Desc_; }
	const TArray<FMwParticle>& GetParticles() const { return Particles_; }

	void SetSeed(uint32 Seed) { Rand = FRandomStream(Seed); }

	// The draw side (World/MwParticles.cpp) scales the emit rate of the system and can stop it: portion 2 uses
	// this for the transition of the weather. Live particles keep their own lifetime and die on their own.
	void SetRateScale(float Scale) { RateScale = Scale; }
	// The quota of the system multiplied by Scale (portion 3a, the density of the remaster).
	void SetQuotaScale(float Scale) { QuotaScale = Scale; }
	// sky.cpp:686 hands the effect of a weather a frame time source (AssignControllerSourcesVisitor): it runs without
	// the auto play flag of its node.
	void SetPlaying(bool bOn) { Desc_.bAutoPlay = bOn; }
	void SetEmitting(bool bOn) { bEmitting = bOn; }
	float RateScaleValue() const { return RateScale; }

	// A description built by hand: the tests of the rules need a system without a NIF behind it.
	void SetDesc(const FMwParticleSystemDesc& InDesc)
	{
		Desc_ = InDesc;
		// handleParticleEmitter: the rate of the ConstantRateCounter, also for a hand built description.
		if (!(Desc_.EmitFlags & MwEmitFlagNoAutoAdjust))
		{
			if (Desc_.Lifetime == 0.f && Desc_.LifetimeRandom == 0.f)
			{
				Desc_.EmitRate = 0.f;
			}
			else
			{
				Desc_.EmitRate = float(Desc_.NumParticles) / (Desc_.Lifetime + Desc_.LifetimeRandom * 0.5f);
			}
		}
		Particles_.Reset();
		Time_ = 0.f;
		CounterAccumulator = 0.f;
	}

	// A particle of the initial state, for the tests of the affectors and the colliders.
	void AddParticle(FMwParticle P)
	{
		P.Alive = true;
		Particles_.Add(P);
	}

	// The gravity of OpenMW is scaled by 1.6 (NifOsg::GravityAffector::operate, the "magic" factor).
	static constexpr float GravityMagic = 1.6f;

private:
	void Emit(float Dt, const FTransform& EmitterToWorld);
	void ApplyOperator(FMwParticle& P, const FMwParticleOperator& Op, float Dt, const FTransform& EmitterToWorld);
	FVector3f ToParticleSpace(const FVector3f& Local, const FTransform& EmitterToWorld) const;
	FVector3f RotateToParticleSpace(const FVector3f& Local, const FTransform& EmitterToWorld) const;

	FMwParticleSystemDesc Desc_;
	TArray<FMwParticle> Particles_;
	FRandomStream Rand = FRandomStream(12345u);
	float Time_ = 0.f;
	// osgParticle::Counter keeps the fraction of a particle between the frames.
	float CounterAccumulator = 0.f;
	// The emit switch of the draw side (World/MwParticles.cpp): the rate multiplied by RateScale, no emission at
	// all when bEmitting is false (the transition of the weather, portion 2).
	float RateScale = 1.f;
	float QuotaScale = 1.f;
	bool bEmitting = true;
	int32 EmittedStep = 0;
	// SceneManager moves the stored particles of a world space system to the world once, when it is placed
	// (handleParticleInitialState says so); the first Step does it here.
	bool bInitialPlaced = false;
};

// ControllerFunction::calculate (nifosg/controller.cpp): the controller time of a node time.
float MwControllerTime(float Frequency, float Phase, float TimeStart, float TimeStop, int32 Extrapolation, float Value);

// Every particle node of the NIF: the blocks that carry an active particle controller.
TArray<int32> MwFindParticleSystems(const FMwNif& Nif);

// handleNode: the flags of the last NiBSAnimationNode or NiBSParticleNode of the chain, 0 when there is none.
uint16 MwParticleAnimFlags(const FMwNif& Nif, const TArray<int32>& Chain);

// The chain of blocks from the root of the NIF down to Node, and the transform of a block up to the root of the
// NIF, in Morrowind units: its own and those of its parents, as the scene graph of OpenMW has them. Nodes is the
// chain from the root to the block. Pure helpers: Build needs them for the emitter node, the draw side for the
// node of the system (World/MwParticles.cpp).
TArray<int32> MwParticleNodeChain(const FMwNif& Nif, int32 Node);
FTransform MwParticleNodeToRoot(const FMwNif& Nif, const TArray<int32>& Nodes);
