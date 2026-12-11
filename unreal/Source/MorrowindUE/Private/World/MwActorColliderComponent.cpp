// The class of the collider of an actor: the cell fills it in (AMwCell::AddActorCollider), and TryStepOnGround below
// is the low-level step of movement the later following and pursuit will drive.
#include "World/MwActorColliderComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"

/* The constants of TryStepOnGround, all in centimetres: the ground probe runs from 30 cm above the bottom of the box
   to 45 cm below it, the surface must be walkable (normal Z >= 0.65) and within 25 cm of the bottom, and the wall
   sweep uses the box shrunk by 4 cm on every axis so that the resting contact of the box on the floor does not read
   as a wall. */
namespace
{
	constexpr float GroundProbeUpCm = 30.0f;
	constexpr float GroundProbeDownCm = 45.0f;
	constexpr float MinWalkableNormalZ = 0.65f;
	constexpr float MaxGroundDeltaCm = 25.0f;
	constexpr float WallShrinkCm = 4.0f;
	// The swim-exit constants of TryStepOnGround: the box bottom must be this far below the water surface for the
	// exit to apply, the ground at the destination must be at or above this far below the surface, and the ascent
	// is then allowed up to this many centimetres instead of MaxGroundDeltaCm.
	constexpr double SwimExitBelowWaterCm = 20.0;
	constexpr double SwimExitGroundBelowWaterCm = 10.0;
	constexpr double SwimExitMaxRiseCm = 120.0;
	// The constants of TryStepForFollower: the bottom of the box must be within this range around the water surface
	// for the surface motion, the feet are aimed this far below the surface, and the vertical part of one step is
	// capped at this many centimetres.
	constexpr double SwimBodyBelowWaterCm = 155.0;
	constexpr double SwimBodyAboveWaterCm = 45.0;
	constexpr double SwimFootBelowWaterCm = 65.0;
	constexpr double SwimMaxStepZCm = 16.0;
}

FString UMwActorColliderComponent::Describe() const
{
	return FString::Printf(TEXT("%s %s of %s (%s)"), bCreature ? TEXT("creature") : TEXT("npc"), *Id, *CellKey, *BaseId);
}

bool UMwActorColliderComponent::TryStepOnGround(const FVector& HorizontalDelta, TOptional<double> WaterSurfaceZ)
{
	// No world, no visual, or a box that is not movable: nothing to step with.
	UWorld* World = GetWorld();
	USkeletalMeshComponent* VisualComp = Visual.Get();
	if (World == nullptr || VisualComp == nullptr || Mobility != EComponentMobility::Movable)
	{
		return false;
	}
	// Not answering queries (a disabled reference carries NoCollision) or zero movement: nothing to do.
	if (!IsQueryCollisionEnabled() || HorizontalDelta.IsNearlyZero())
	{
		return false;
	}

	const FVector Start = GetComponentLocation();
	const FVector Half = GetScaledBoxExtent();
	const FVector Bottom = Start - FVector(0.0, 0.0, Half.Z);
	const FVector Destination = Bottom + FVector(HorizontalDelta.X, HorizontalDelta.Y, 0.0);

	// The swim exit: only when the water surface is supplied and the bottom of the box is below it minus 20 cm. The
	// ground probe then starts 30 cm above the water surface so that the shore the follower swims out onto (at or
	// above the surface minus 10 cm) is found, and the 25 cm limit is replaced by the 120 cm ascent limit below.
	const bool bSwimExit = WaterSurfaceZ.IsSet() && Bottom.Z < *WaterSurfaceZ - SwimExitBelowWaterCm;

	// The ground at the destination: a line trace from 30 cm above the bottom of the box to 45 cm below it (higher
	// for the swim exit), ignoring this collider (the box of the actor itself must not read as the floor). The
	// surface must be walkable and close enough to the bottom of the box to be stepped on.
	FHitResult GroundHit;
	const double TraceTopZ = bSwimExit
		? *WaterSurfaceZ + GroundProbeUpCm
		: static_cast<double>(Bottom.Z) + GroundProbeUpCm;
	FVector TraceStart(Destination.X, Destination.Y, TraceTopZ);
	FVector TraceEnd(Destination.X, Destination.Y, Bottom.Z - GroundProbeDownCm);
	FCollisionQueryParams GroundParams(SCENE_QUERY_STAT(MwActorStep), false);
	GroundParams.AddIgnoredComponent(this);
	if (!World->LineTraceSingleByChannel(GroundHit, TraceStart, TraceEnd, ECC_Visibility, GroundParams)
		|| GroundHit.ImpactNormal.Z < MinWalkableNormalZ)
	{
		return false;
	}
	const double GroundRise = GroundHit.ImpactPoint.Z - Bottom.Z;
	if (bSwimExit)
	{
		// The exit is allowed only onto ground at or above the water surface minus 10 cm, and the ascent is capped.
		if (GroundHit.ImpactPoint.Z < *WaterSurfaceZ - SwimExitGroundBelowWaterCm || GroundRise > SwimExitMaxRiseCm)
		{
			return false;
		}
	}
	else if (FMath::Abs(GroundRise) > MaxGroundDeltaCm)
	{
		return false;
	}

	// The wall sweep: the box shrunk by 4 cm on every axis, so the resting contact on the floor is not a wall. The
	// actor's own component is ignored; the owning AMwCell is not, because it carries the terrain and the walls.
	const FVector SweepExtent(FMath::Max(1.0, Half.X - WallShrinkCm),
		FMath::Max(1.0, Half.Y - WallShrinkCm), FMath::Max(1.0, Half.Z - WallShrinkCm));
	const FVector FinalCentre(Destination.X, Destination.Y, GroundHit.ImpactPoint.Z + Half.Z);
	if (World->SweepTestByChannel(Start, FinalCentre, GetComponentQuat(), ECC_Visibility,
		FCollisionShape::MakeBox(SweepExtent), GroundParams))
	{
		return false;
	}

	// The step: the box and its visual translated by the identical FVector, no rotation.
	const FVector Step(HorizontalDelta.X, HorizontalDelta.Y, GroundHit.ImpactPoint.Z - Bottom.Z);
	AddWorldOffset(Step, false, nullptr);
	VisualComp->AddWorldOffset(Step, false, nullptr);
	return true;
}

bool UMwActorColliderComponent::TryStepForFollower(const FVector& HorizontalDelta, TOptional<double> WaterSurfaceZ)
{
	// The ordinary step first, with the water surface passed through for the swim exit.
	if (TryStepOnGround(HorizontalDelta, WaterSurfaceZ))
	{
		return true;
	}
	// The surface motion below is only for water: without a water surface there is nothing to swim out of.
	if (!WaterSurfaceZ.IsSet())
	{
		return false;
	}
	const double WaterZ = *WaterSurfaceZ;

	// A real movable, query-answering body with a visual: flying (non-movable) bodies never move.
	UWorld* World = GetWorld();
	USkeletalMeshComponent* VisualComp = Visual.Get();
	if (World == nullptr || VisualComp == nullptr || Mobility != EComponentMobility::Movable
		|| !IsQueryCollisionEnabled())
	{
		return false;
	}
	// The horizontal movement must be finite and nonzero.
	const FVector Horizontal(HorizontalDelta.X, HorizontalDelta.Y, 0.0);
	if (!FMath::IsFinite(Horizontal.X) || !FMath::IsFinite(Horizontal.Y) || Horizontal.IsNearlyZero())
	{
		return false;
	}

	// The bottom of the box must be in the water band: between the surface minus 155 cm and plus 45 cm.
	const FVector Start = GetComponentLocation();
	const FVector Half = GetScaledBoxExtent();
	const double BottomZ = Start.Z - Half.Z;
	if (BottomZ < WaterZ - SwimBodyBelowWaterCm || BottomZ > WaterZ + SwimBodyAboveWaterCm)
	{
		return false;
	}

	// The surface motion: the unchanged box is swept to the same horizontal destination with the feet at the water
	// surface minus 65 cm. Only this component is ignored — walls and ground block, and the owning cell is not
	// ignored. The vertical part of the step is capped at 16 cm.
	const double Vertical = FMath::Clamp(WaterZ - SwimFootBelowWaterCm - BottomZ, -SwimMaxStepZCm, SwimMaxStepZCm);
	const FVector Step(Horizontal.X, Horizontal.Y, Vertical);
	const FVector FinalCentre = Start + Step;
	FCollisionQueryParams SweepParams(SCENE_QUERY_STAT(MwActorStep), false);
	SweepParams.AddIgnoredComponent(this);
	if (World->SweepTestByChannel(Start, FinalCentre, GetComponentQuat(), ECC_Visibility,
		FCollisionShape::MakeBox(FVector(FMath::Max(1.0, Half.X - 2.0), FMath::Max(1.0, Half.Y - 2.0),
			FMath::Max(1.0, Half.Z - 2.0))), SweepParams))
	{
		return false;
	}

	// The step: the box and its visual translated by the identical FVector, no rotation.
	AddWorldOffset(Step, false, nullptr);
	VisualComp->AddWorldOffset(Step, false, nullptr);
	return true;
}
