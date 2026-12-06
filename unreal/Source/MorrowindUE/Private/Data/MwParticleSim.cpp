#include "Data/MwParticleSim.h"

#include "Data/MwPrecipitation.h"

// The simulation of the particle systems of a NIF. Every rule below names the OpenMW 0.48 function it comes
// from: nifloader.cpp handleParticleSystem / handleParticleEmitter / handleParticlePrograms /
// handleParticleInitialState and components/nifosg_particle.cpp.

namespace
{
	// Misc::Rng::rollClosedProbability(): a uniform random number in [0, 1].
	float RollClosed(FRandomStream& Rand)
	{
		return float(Rand.RandRange(0, 1000000)) / 1000000.f;
	}

	FVector3f Unit(const FVector3f& V)
	{
		return V.SizeSquared() > 1e-12f ? V.GetSafeNormal() : FVector3f::ZeroVector;
	}

	// osgParticle::KeyMapT::interpKey: clamped to the first and the last key, linear between the keys around t.
	FVector4f InterpKey(const TArray<float>& Times, const TArray<FVector4f>& Values, float T)
	{
		if (Values.Num() == 0)
		{
			return FVector4f(1.f, 1.f, 1.f, 1.f);
		}
		if (Times.Num() == 0 || T <= Times[0])
		{
			return Values[0];
		}
		if (T >= Times[Times.Num() - 1])
		{
			return Values[Values.Num() - 1];
		}
		for (int32 I = 1; I < Times.Num(); ++I)
		{
			if (T <= Times[I])
			{
				const float Span = Times[I] - Times[I - 1];
				const float F = Span > 1e-6f ? (T - Times[I - 1]) / Span : 0.f;
				const FVector4f A = Values[I - 1];
				const FVector4f B = Values[I];
				return FVector4f(A.X + (B.X - A.X) * F, A.Y + (B.Y - A.Y) * F, A.Z + (B.Z - A.Z) * F,
								 A.W + (B.W - A.W) * F);
			}
		}
		return Values[Values.Num() - 1];
	}

	// handleParticleSystem of nifloader.cpp walks nifNode->controller and keeps only the active ones:
	// components/nif/base.hpp Flag_Active, Nif::Controller::isActive.
	bool IsActiveParticleController(const FMwNifBlock& B)
	{
		const FString& T = B.Type;
		return (T == TEXT("NiParticleSystemController") || T == TEXT("NiBSPArrayController"))
			&& ((B.TimeController.Flags & MwControllerFlagActive) != 0);
	}

	// getAllNiNodes of nifloader.cpp: every NiNode under the emitter node, the emitter node itself included.
	void CollectNiNodes(const FMwNif& Nif, int32 Block, TArray<int32>& Out, int32 Depth)
	{
		if (!Nif.Blocks.IsValidIndex(Block) || Depth > 32)
		{
			return;
		}
		const FMwNifBlock& B = Nif.Blocks[Block];
		if (B.Type == TEXT("NiNode") || B.Type == TEXT("NiBSParticleNode") || B.Type == TEXT("NiBillboardNode"))
		{
			Out.Add(Block);
		}
		for (int32 Child : B.Children)
		{
			CollectNiNodes(Nif, Child, Out, Depth + 1);
		}
	}
}

TArray<int32> MwParticleNodeChain(const FMwNif& Nif, int32 Node)
{
	TMap<int32, int32> Parents;
	for (int32 I = 0; I < Nif.Blocks.Num(); ++I)
	{
		for (const int32 Child : Nif.Blocks[I].Children)
		{
			Parents.Add(Child, I);
		}
	}
	TArray<int32> Chain;
	for (int32 At = Node; Nif.Blocks.IsValidIndex(At); )
	{
		Chain.Insert(At, 0);
		const int32* Parent = Parents.Find(At);
		if (!Parent)
		{
			break;
		}
		At = *Parent;
	}
	return Chain;
}

FTransform MwParticleNodeToRoot(const FMwNif& Nif, const TArray<int32>& Nodes)
{
	FMatrix Sum = FMatrix::Identity;
	for (const int32 Node : Nodes)
	{
		const FMwNifBlock& B = Nif.Blocks[Node];
		// The rotation is row-major as stored, for column vectors: Unreal rows are its columns.
		const float* R = B.Rotation;
		const double S = B.Scale;
		const FMatrix Local(
			FPlane(R[0] * S, R[3] * S, R[6] * S, 0.0),
			FPlane(R[1] * S, R[4] * S, R[7] * S, 0.0),
			FPlane(R[2] * S, R[5] * S, R[8] * S, 0.0),
			FPlane(B.Translation.X, B.Translation.Y, B.Translation.Z, 1.0));
		// Unreal matrices multiply left to right: the local one first, then what is above it.
		Sum = Local * Sum;
	}
	return FTransform(Sum);
}

uint16 MwParticleAnimFlags(const FMwNif& Nif, const TArray<int32>& Chain)
{
	// handleNode: animflags starts at 0 at the root; a NiBSAnimationNode or a NiBSParticleNode on the way down
	// replaces it with its own flags, and the geometry below keeps what came down to it.
	uint16 AnimFlags = 0;
	for (const int32 Node : Chain)
	{
		if (!Nif.Blocks.IsValidIndex(Node))
		{
			continue;
		}
		const FMwNifBlock& B = Nif.Blocks[Node];
		if (B.Type == TEXT("NiBSAnimationNode") || B.Type == TEXT("NiBSParticleNode"))
		{
			AnimFlags = B.Flags;
		}
	}
	return AnimFlags;
}

TArray<int32> MwFindParticleSystems(const FMwNif& Nif)
{
	TArray<int32> Out;
	for (int32 I = 0; I < Nif.Blocks.Num(); ++I)
	{
		const FMwNifBlock& B = Nif.Blocks[I];
		// handleParticleSystem is called for the geometry of a particle system, and it keeps a node only when the
		// controller chain of that node holds an active particle controller.
		for (int32 C = B.Controller; C >= 0 && Nif.Blocks.IsValidIndex(C); C = Nif.Blocks[C].TimeController.Next)
		{
			if (IsActiveParticleController(Nif.Blocks[C]))
			{
				Out.Add(I);
				break;
			}
		}
	}
	return Out;
}

bool FMwParticleSim::Build(const FMwNif& Nif, int32 ParticleNode, FString& Error)
{
	Desc_ = FMwParticleSystemDesc();
	Particles_.Reset();
	Time_ = 0.f;
	CounterAccumulator = 0.f;

	if (!Nif.Blocks.IsValidIndex(ParticleNode))
	{
		Error = FString::Printf(TEXT("particle node %d out of range"), ParticleNode);
		return false;
	}
	const FMwNifBlock& B = Nif.Blocks[ParticleNode];
	Desc_.Node = ParticleNode;
	// handleNode carries the animflags of the nearest NiBSAnimationNode / NiBSParticleNode down to the geometry;
	// handleParticleSystem reads the local space and the auto play from them, not from the flags of the block.
	const uint16 AnimFlags = MwParticleAnimFlags(Nif, MwParticleNodeChain(Nif, ParticleNode));
	Desc_.bLocalSpace = (AnimFlags & MwParticleFlagLocalSpace) != 0;
	Desc_.bAutoPlay = (AnimFlags & MwParticleFlagAutoPlay) != 0;

	// handleParticleSystem: the inactive controllers of the chain are skipped and the last active one wins.
	int32 Controller = B.Controller;
	while (Controller >= 0 && Nif.Blocks.IsValidIndex(Controller))
	{
		if (IsActiveParticleController(Nif.Blocks[Controller]))
		{
			Desc_.Controller = Controller;
		}
		Controller = Nif.Blocks[Controller].TimeController.Next;
	}
	if (Desc_.Controller < 0)
	{
		Error = FString::Printf(TEXT("no particle controller on node %d"), ParticleNode);
		return false;
	}
	const FMwNifBlock& C = Nif.Blocks[Desc_.Controller];
	const FMwNifParticleSystemController& P = C.ParticleController;

	Desc_.ParticleData = B.Data;
	if (Desc_.ParticleData < 0)
	{
		// handleParticleInitialState reads the geometry of the particle node; a NiBSParticleNode carries it as a
		// child (NiAutoNormalParticles / NiRotatingParticles) instead of a data link.
		for (int32 Child : B.Children)
		{
			if (Nif.Blocks.IsValidIndex(Child) &&
				(Nif.Blocks[Child].Type == TEXT("NiAutoNormalParticles") || Nif.Blocks[Child].Type == TEXT("NiRotatingParticles")))
			{
				Desc_.ParticleData = Nif.Blocks[Child].Data;
				break;
			}
		}
	}
	Desc_.Emitter = P.Emitter;
	Desc_.NumParticles = P.NumParticles; // the counter of handleParticleEmitter needs the controller count
	Desc_.DefaultSize = P.Size;
	Desc_.DefaultColor = P.Color;
	// ParticleSystemController (nifosg/controller.cpp:554): the emitter runs while the controller time is inside the
	// start / stop time of the particle controller; that time comes from ControllerFunction, with the frequency,
	// phase, time range and extrapolation of the NiTimeController, so a system in cycle mode never stops.
	Desc_.StartTime = P.StartTime;
	Desc_.StopTime = P.StopTime;
	Desc_.Frequency = C.TimeController.Frequency;
	Desc_.Phase = C.TimeController.Phase;
	Desc_.TimeStart = C.TimeController.StartTime;
	Desc_.TimeStop = C.TimeController.StopTime;
	Desc_.Extrapolation = (C.TimeController.Flags & 0x6) >> 1;

	// handleParticleInitialState: the quota is the particle count of the data block, or of the controller when
	// the node carries no particle data.
	if (Desc_.ParticleData >= 0 && Nif.Blocks.IsValidIndex(Desc_.ParticleData))
	{
		Desc_.Quota = Nif.Blocks[Desc_.ParticleData].ParticlesData.NumParticles;
	}
	else
	{
		Desc_.Quota = P.NumParticles;
	}

	// handleParticleEmitter: the rate of the ConstantRateCounter.
	if (P.EmitFlags & MwEmitFlagNoAutoAdjust)
	{
		Desc_.EmitRate = P.EmitRate;
	}
	else if (P.Lifetime == 0.f && P.LifetimeRandom == 0.f)
	{
		Desc_.EmitRate = 0.f;
	}
	else
	{
		Desc_.EmitRate = float(P.NumParticles) / (P.Lifetime + P.LifetimeRandom * 0.5f);
	}

	Desc_.MinSpeed = P.Velocity - P.VelocityRandom * 0.5f;
	Desc_.MaxSpeed = P.Velocity + P.VelocityRandom * 0.5f;
	Desc_.HorizontalDir = P.HorizontalDir;
	Desc_.HorizontalAngle = P.HorizontalAngle;
	Desc_.VerticalDir = P.VerticalDir;
	Desc_.VerticalAngle = P.VerticalAngle;
	Desc_.Lifetime = P.Lifetime;
	Desc_.LifetimeRandom = P.LifetimeRandom;
	Desc_.OffsetRandom = P.OffsetRandom;

	Desc_.bEmitAtVertex = (C.Type == TEXT("NiBSPArrayController")) && ((P.EmitFlags & MwEmitFlagEmitAtVertex) != 0);
	if (Desc_.Emitter >= 0 && Nif.Blocks.IsValidIndex(Desc_.Emitter))
	{
		const FMwNifBlock& E = Nif.Blocks[Desc_.Emitter];
		// handleParticleEmitter: the emitter is attached to the emitter node, so the transform a particle goes
		// through is the emitter node in the space of the particle node. EmitterToRoot * NodeToRoot.Inverse() is
		// that (Unreal applies the left transform first), and Emitter::emitParticles orthoNormalises it: the scale
		// is dropped, the rotation and the translation stay. EmitterPosition is not the translation of the emitter
		// node; it stays in the description for a system built by hand.
		const FTransform EmitterToRoot = MwParticleNodeToRoot(Nif, MwParticleNodeChain(Nif, Desc_.Emitter));
		const FTransform NodeToRoot = MwParticleNodeToRoot(Nif, MwParticleNodeChain(Nif, ParticleNode));
		FTransform ToNode = EmitterToRoot * NodeToRoot.Inverse();
		ToNode.SetScale3D(FVector::OneVector);
		Desc_.EmitterToNode = ToNode;
		if (C.Type == TEXT("NiBSPArrayController") && !Desc_.bEmitAtVertex)
		{
			CollectNiNodes(Nif, Desc_.Emitter, Desc_.EmitterTargets, 0);
		}
		if (Desc_.bEmitAtVertex)
		{
			// Emitter::emitParticles with BSPArrayController_AtVertex takes the position of a vertex of the
			// emitter geometry.
			Desc_.EmitterVertices = E.Vertices;
		}
	}

	// handleParticlePrograms: the affectors of the chain, then the colliders.
	for (int32 A = P.Modifier; A >= 0 && Nif.Blocks.IsValidIndex(A);)
	{
		const FMwNifBlock& M = Nif.Blocks[A];
		FMwParticleOperator Op;
		Op.Block = A;
		int32 Next = -1;
		bool bKnown = true;
		if (M.Type == TEXT("NiParticleGrowFade"))
		{
			Op.Kind = FMwParticleOperator::GrowFade;
			Op.Grow = M.GrowFade.Grow;
			Op.Fade = M.GrowFade.Fade;
			Next = M.GrowFade.Next;
		}
		else if (M.Type == TEXT("NiGravity"))
		{
			Op.Kind = FMwParticleOperator::Gravity;
			Op.Force = M.Gravity.Force;
			Op.Decay = M.Gravity.Decay;
			Op.GravityType = M.Gravity.Type;
			Op.Position = M.Gravity.Position;
			Op.Direction = M.Gravity.Direction;
			Next = M.Gravity.Next;
		}
		else if (M.Type == TEXT("NiParticleColorModifier"))
		{
			Op.Kind = FMwParticleOperator::Color;
			if (M.ColorModifier.Data >= 0 && Nif.Blocks.IsValidIndex(M.ColorModifier.Data))
			{
				Op.Times = Nif.Blocks[M.ColorModifier.Data].ColorKeys.Times;
				Op.Values = Nif.Blocks[M.ColorModifier.Data].ColorKeys.Values;
			}
			Next = M.ColorModifier.Next;
		}
		else if (M.Type == TEXT("NiParticleRotation"))
		{
			// handleParticlePrograms logs this modifier as unused: OpenMW 0.48 gives it no behaviour.
			Op.Kind = FMwParticleOperator::Rotation;
			Op.Axis = M.ParticleRotation.InitialAxis;
			Op.RotationSpeed = M.ParticleRotation.RotationSpeed;
			Op.RandomInitialAxis = M.ParticleRotation.RandomInitialAxis;
			Next = M.ParticleRotation.Next;
		}
		else
		{
			bKnown = false;
		}
		if (bKnown)
		{
			Desc_.Operators.Add(Op);
		}
		A = Next;
	}

	for (int32 A = P.Collider; A >= 0 && Nif.Blocks.IsValidIndex(A);)
	{
		const FMwNifBlock& M = Nif.Blocks[A];
		if (M.Type != TEXT("NiPlanarCollider"))
		{
			break;
		}
		FMwParticleOperator Op;
		Op.Block = A;
		Op.Kind = FMwParticleOperator::PlanarCollider;
		Op.BounceFactor = M.PlanarCollider.BounceFactor;
		Op.Extents = M.PlanarCollider.Extents;
		Op.Position = M.PlanarCollider.Position;
		Op.XVector = M.PlanarCollider.XVector;
		Op.YVector = M.PlanarCollider.YVector;
		Op.PlaneNormal = M.PlanarCollider.PlaneNormal;
		Op.PlaneDistance = M.PlanarCollider.PlaneDistance;
		Desc_.Operators.Add(Op);
		A = M.PlanarCollider.Next;
	}

	// handleParticleInitialState: the particles the file stores.
	if (Desc_.ParticleData >= 0 && Nif.Blocks.IsValidIndex(Desc_.ParticleData))
	{
		const FMwNifParticlesData& D = Nif.Blocks[Desc_.ParticleData].ParticlesData;
		const int32 Count = FMath::Min(P.Particles.Num(), D.ActiveCount);
		for (int32 I = 0; I < Count; ++I)
		{
			const FMwNifParticle& Src = P.Particles[I];
			if (Src.Lifespan <= 0.f || !D.Vertices.IsValidIndex(Src.Vertex))
			{
				continue;
			}
			FMwParticle Part;
			Part.Position = D.Vertices[Src.Vertex];
			Part.Velocity = Src.Velocity;
			Part.Age = FMath::Max(0.f, Src.Age);
			Part.Lifetime = Src.Lifespan;
			Part.Color = P.Color;
			Part.Alpha = 1.f;
			Part.Size = Desc_.DefaultSize;
			if (D.Sizes.IsValidIndex(Src.Vertex))
			{
				Part.Size *= D.Sizes[Src.Vertex];
			}
			Part.Alive = true;
			Desc_.Initial.Add(Part);
		}
	}

	for (const FMwParticle& Part : Desc_.Initial)
	{
		Particles_.Add(Part);
	}
	return true;
}

FVector3f FMwParticleSim::ToParticleSpace(const FVector3f& Local, const FTransform& EmitterToWorld) const
{
	// GravityAffector::beginOperate and PlanarCollider::beginOperate move the local position into particle
	// space only for an ABSOLUTE_RF (world space) system.
	return Desc_.bLocalSpace ? Local : FVector3f(EmitterToWorld.TransformPosition(FVector(Local.X, Local.Y, Local.Z)));
}

FVector3f FMwParticleSim::RotateToParticleSpace(const FVector3f& Local, const FTransform& EmitterToWorld) const
{
	return Desc_.bLocalSpace ? Local : FVector3f(EmitterToWorld.GetRotation() * FVector(Local.X, Local.Y, Local.Z));
}

void FMwParticleSim::Emit(float Dt, const FTransform& EmitterToWorld)
{
	if (!bEmitting || Desc_.EmitRate <= 0.f)
	{
		return;
	}
	// Emitter::emitParticles: emitterToPs = (emitter node to world) * (world to the particle system), then
	// emitterToPs.orthoNormalize(emitterToPs): the scale is gone, the rotation and the translation stay. For a local
	// space system the emitter node transform is the whole thing, EmitterToWorld is not used, as before.
	FTransform ToPs = Desc_.bLocalSpace ? Desc_.EmitterToNode : Desc_.EmitterToNode * EmitterToWorld;
	ToPs.SetScale3D(FVector::OneVector);
	// osgParticle::ConstantRateCounter keeps the fraction of a particle from frame to frame; the draw side scales
	// the rate for the transition of the weather.
	CounterAccumulator += Desc_.EmitRate * RateScale * Dt;
	int32 N = int32(CounterAccumulator);
	CounterAccumulator -= float(N);

	for (int32 I = 0; I < N; ++I)
	{
		if (Particles_.Num() >= Quota())
		{
			// ParticleSystem::setQuota: createParticle returns nothing once the quota is full, the scaled one of the
			// remaster included.
			break;
		}
		FMwParticle Part;

		// ParticleShooter::shoot (components/nifosg_particle.cpp:192).
		const float HDir = Desc_.HorizontalDir + Desc_.HorizontalAngle * (2.f * RollClosed(Rand) - 1.f);
		const float VDir = Desc_.VerticalDir + Desc_.VerticalAngle * (2.f * RollClosed(Rand) - 1.f);
		const FQuat QV(FVector(0.f, 1.f, 0.f), VDir);
		const FQuat QH(FVector(0.f, 0.f, 1.f), HDir);
		const FVector3f Dir = FVector3f((QV * QH) * FVector(0.f, 0.f, 1.f));
		const float Vel = Desc_.MinSpeed + (Desc_.MaxSpeed - Desc_.MinSpeed) * RollClosed(Rand);
		Part.Velocity = Dir * Vel;
		Part.Lifetime = FMath::Max(1e-6f, Desc_.Lifetime + Desc_.LifetimeRandom * (2.f * RollClosed(Rand) - 1.f));

		// The placer: BoxPlacer of handleParticleEmitter, a box of +-offsetRandom/2 around the emitter node.
		FVector3f Local = Desc_.EmitterPosition;
		if (Desc_.bEmitAtVertex && Desc_.EmitterVertices.Num() > 0)
		{
			const int32 Index = int32(RollClosed(Rand) * float(Desc_.EmitterVertices.Num() - 1));
			Local = Desc_.EmitterVertices[Index];
		}
		else
		{
			Local += FVector3f(Desc_.OffsetRandom.X * (RollClosed(Rand) - 0.5f),
							  Desc_.OffsetRandom.Y * (RollClosed(Rand) - 0.5f),
							  Desc_.OffsetRandom.Z * (RollClosed(Rand) - 0.5f));
		}
		// P->transformPositionVelocity(emitterToPs): the position and the velocity of the new particle both go
		// through the transform of the emitter node.
		Part.Position = FVector3f(ToPs.TransformPosition(FVector(Local)));
		Part.Velocity = FVector3f(ToPs.TransformVectorNoScale(FVector(Dir * Vel)));

		// The default particle template of handleParticleSystem.
		Part.Size = Desc_.DefaultSize;
		Part.Color = Desc_.DefaultColor;
		Part.Alpha = 1.f;
		Part.Age = 0.f;
		Part.Alive = true;
		Particles_.Add(Part);
		++EmittedStep;
	}
}

void FMwParticleSim::ApplyOperator(FMwParticle& P, const FMwParticleOperator& Op, float Dt, const FTransform& EmitterToWorld)
{
	switch (Op.Kind)
	{
		case FMwParticleOperator::GrowFade:
		{
			// GrowFadeAffector::operate (components/nifosg_particle.cpp:235).
			float Size = Desc_.DefaultSize;
			if (P.Age < Op.Grow && Op.Grow != 0.f)
			{
				Size *= P.Age / Op.Grow;
			}
			if (P.Lifetime - P.Age < Op.Fade && Op.Fade != 0.f)
			{
				Size *= (P.Lifetime - P.Age) / Op.Fade;
			}
			P.Size = Size;
			break;
		}
		case FMwParticleOperator::Gravity:
		{
			const FVector3f Origin = ToParticleSpace(Op.Position, EmitterToWorld);
			FVector3f Direction = FVector3f::ZeroVector;
			float DecayDistance = 0.0f;
			if (Op.GravityType == 0)
			{
				Direction = Unit(RotateToParticleSpace(Op.Direction, EmitterToWorld));
				if (Op.Decay != 0.0f)
				{
					DecayDistance = FMath::Abs(FVector3f::DotProduct(P.Position - Origin, Direction));
				}
			}
			else
			{
				const FVector3f Displacement = Origin - P.Position;
				const float Distance = Displacement.Size();
				if (!(Distance > 1e-6f))
				{
					break;
				}
				Direction = Displacement / Distance;
				DecayDistance = Distance;
			}
			const float Attenuation = Op.Decay != 0.0f ? FMath::Exp(-Op.Decay * DecayDistance) : 1.0f;
			P.Velocity += Direction * Op.Force * Dt * Attenuation * GravityMagic;
			break;
		}
		case FMwParticleOperator::Color:
		{
			// ParticleColorAffector::operate (components/nifosg_particle.cpp:261): the key at age / lifetime,
			// its alpha as the alpha of the particle, the colour without it.
			if (Op.Values.Num() == 0 || P.Lifetime <= 0.f)
			{
				break;
			}
		 const FVector4f Key = InterpKey(Op.Times, Op.Values, P.Age / P.Lifetime);
			P.Color = FVector4f(Key.X, Key.Y, Key.Z, 1.f);
			P.Alpha = Key.W;
			break;
		}
		case FMwParticleOperator::Rotation:
		{
			// handleParticlePrograms: NiParticleRotation is unused in OpenMW 0.48.
			break;
		}
		case FMwParticleOperator::PlanarCollider:
		{
			const FVector3f Normal = Unit(-RotateToParticleSpace(Op.PlaneNormal, EmitterToWorld));
			const FVector3f Offset = P.Position - ToParticleSpace(Op.Position, EmitterToWorld);
			const float IncomingProjection = FVector3f::DotProduct(P.Velocity, Normal);
			if (IncomingProjection <= 0.0f)
			{
				break;
			}
			const float SideProjection = FVector3f::DotProduct(Offset, Normal);
			if (SideProjection <= 0.0f)
			{
				break;
			}
			const float XExtent = Op.Extents.X * 0.5f;
			const float YExtent = Op.Extents.Y * 0.5f;
			const float XCoordinate = FVector3f::DotProduct(Offset, RotateToParticleSpace(Op.XVector, EmitterToWorld));
			const float YCoordinate = FVector3f::DotProduct(Offset, RotateToParticleSpace(Op.YVector, EmitterToWorld));
			const bool InXInterval = !(XCoordinate < -XExtent || XCoordinate > XExtent);
			const bool InYInterval = !(YCoordinate < -YExtent || YCoordinate > YExtent);
			if (InXInterval && InYInterval)
			{
				P.Velocity = (P.Velocity - Normal * (2.0f * IncomingProjection)) * Op.BounceFactor;
			}
			break;
		}
	}
}

float MwControllerTime(float Frequency, float Phase, float TimeStart, float TimeStop, int32 Extrapolation, float Value)
{
	const float Time = Frequency * Value + Phase;
	if (Time >= TimeStart && Time <= TimeStop)
	{
		return Time;
	}
	const float Delta = TimeStop - TimeStart;
	if (Extrapolation == 0 || Extrapolation == 1)
	{
		if (Delta <= 0.f)
		{
			return TimeStart;
		}
		const float Cycles = (Time - TimeStart) / Delta;
		const float Whole = FMath::FloorToFloat(Cycles);
		const float Remainder = (Cycles - Whole) * Delta;
		// Reverse goes back on every odd cycle.
		if (Extrapolation == 1 && (FMath::Abs(FMath::FloorToInt32(Whole)) % 2) != 0)
		{
			return TimeStop - Remainder;
		}
		return TimeStart + Remainder;
	}
	return FMath::Min(TimeStop, FMath::Max(TimeStart, Time));
}

void FMwParticleSim::Step(float Dt, const FTransform& EmitterToWorld)
{
	if (!Desc_.bAutoPlay)
	{
		// handleParticleSystem freezes the system when the auto play flag is not set.
		return;
	}
	Time_ += Dt;
	EmittedStep = 0;
	if (!bInitialPlaced)
	{
		bInitialPlaced = true;
		if (!Desc_.bLocalSpace)
		{
			for (FMwParticle& P : Particles_)
			{
				P.Position = ToParticleSpace(P.Position, EmitterToWorld);
				P.Velocity = RotateToParticleSpace(P.Velocity, EmitterToWorld);
			}
		}
	}

	// ParticleSystemController::operator(): enabled while time >= mEmitStart && time < mEmitStop.
	const float ControllerTime = MwControllerTime(Desc_.Frequency, Desc_.Phase, Desc_.TimeStart, Desc_.TimeStop, Desc_.Extrapolation, Time_);
	if (ControllerTime >= Desc_.StartTime && ControllerTime < Desc_.StopTime)
	{
		Emit(Dt, EmitterToWorld);
	}

	// ParticleSystem::update advances the age of every particle.
	for (FMwParticle& P : Particles_)
	{
		if (P.Alive)
		{
			P.Age += Dt;
		}
	}

	// ModularProgram::execute runs the operators of the program on every live particle.
	for (FMwParticle& P : Particles_)
	{
		if (!P.Alive)
		{
			continue;
		}
		for (const FMwParticleOperator& Op : Desc_.Operators)
		{
			ApplyOperator(P, Op, Dt, EmitterToWorld);
		}
	}

	// osgParticle::Particle::update: the particle moves by the velocity the operators left, and the one whose age passed
	// its lifetime is dead.
	for (FMwParticle& P : Particles_)
	{
		if (!P.Alive)
		{
			continue;
		}
		P.Position += P.Velocity * Dt;
		if (P.Age > P.Lifetime)
		{
			P.Alive = false;
		}
	}
	// osgParticle reuses the slot of a dead particle; here the array simply drops it, in order, so its size stays near
	// the quota however long the system runs.
	Particles_.RemoveAll([](const FMwParticle& P) { return !P.Alive; });
}

void FMwParticleSim::WrapAround(const FVector3f& CameraDelta, const FVector3f& Range, const FTransform& EmitterToWorld)
{
	for (FMwParticle& P : Particles_)
	{
		if (!P.Alive)
		{
			continue;
		}
		// A local space system keeps its particles in the space of the emitter node, a world space one in the world.
		// The fold happens in the world.
		const FVector3f World = Desc_.bLocalSpace
			? FVector3f(EmitterToWorld.TransformPosition(FVector(P.Position.X, P.Position.Y, P.Position.Z)))
			: P.Position;
		const FVector3f Folded = MwPrecipitation::WrapAround(World - CameraDelta, Range);
		P.Position = Desc_.bLocalSpace
			? FVector3f(EmitterToWorld.InverseTransformPosition(FVector(Folded.X, Folded.Y, Folded.Z)))
			: Folded;
	}
}
