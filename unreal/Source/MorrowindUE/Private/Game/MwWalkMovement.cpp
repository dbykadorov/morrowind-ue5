#include "Game/MwWalkMovement.h"
#include "Data/MwWalkRules.h"
#include "Game/MwWalkPawn.h"
#include "GameFramework/Character.h"

void UMwWalkMovement::PhysSwimming(float DeltaTime, int32 Iterations)
{
	if (DeltaTime < MIN_TICK_TIME)
	{
		return;
	}
	const AMwWalkPawn* Pawn = Cast<AMwWalkPawn>(CharacterOwner);
	const TOptional<double> Water = Pawn ? Pawn->GetWaterLevelZ() : TOptional<double>();
	if (!Water.IsSet() || !UpdatedComponent)
	{
		// No water here (a travel took it away): fall as the engine would.
		SetMovementMode(MOVE_Falling);
		StartNewPhysics(DeltaTime, Iterations);
		return;
	}
	const double Level = MwWalkRules::SwimCentreZ(Water.GetValue(), CharacterOwner->GetSimpleCollisionHalfHeight());

	if (!HasAnimRootMotion() && !CurrentRootMotion.HasOverrideVelocity())
	{
		CalcVelocity(DeltaTime, SwimFriction, true, GetMaxBrakingDeceleration());
	}
	const FVector OldLocation = UpdatedComponent->GetComponentLocation();
	// Not above the swim level by swimming: at the level the way up is cut, the way along stays.
	if (OldLocation.Z >= Level && Velocity.Z > 0.0)
	{
		Velocity.Z = 0.0;
	}
	FVector Delta = Velocity * DeltaTime;
	if (Delta.Z > 0.0 && OldLocation.Z + Delta.Z > Level)
	{
		Delta.Z = FMath::Max(0.0, Level - OldLocation.Z);
	}

	FHitResult Hit(1.f);
	SafeMoveUpdatedComponent(Delta, UpdatedComponent->GetComponentQuat(), true, Hit);
	if (Hit.Time < 1.f)
	{
		// A shore or a step: up it as the engine's swimming does, or slide along it (a slope lifts the pawn out).
		bool bSteppedUp = false;
		if (FMath::Abs(Hit.ImpactNormal.Z) < 0.2f && CanStepUp(Hit))
		{
			bSteppedUp = StepUp(GetGravityDirection(), Delta * (1.f - Hit.Time), Hit);
		}
		if (!bSteppedUp)
		{
			HandleImpact(Hit, DeltaTime, Delta);
			SlideAlongSurface(Delta, 1.f - Hit.Time, Hit.Normal, Hit, true);
		}
	}
	if (!bJustTeleported && !HasAnimRootMotion() && !CurrentRootMotion.HasOverrideVelocity())
	{
		Velocity = (UpdatedComponent->GetComponentLocation() - OldLocation) / DeltaTime;
	}
}
