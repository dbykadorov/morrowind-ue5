#pragma once

#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "MwWalkMovement.generated.h"

// The movement of the walk pawn. The engine swims only inside a water volume (APhysicsVolume::bWaterVolume) and drops a
// swimming character to falling every frame outside one; the world has no such volumes, only the water level of the
// cell (AMwWalkPawn::GetWaterLevelZ). So the pawn swam one frame and fell the next, sank and lost its control (fix of
// 10.11.2026). Here swimming needs no volume: no gravity, the input moves the pawn in all three directions, and it does
// not rise above the swim level of MwWalkRules::SwimCentreZ.
UCLASS()
class UMwWalkMovement : public UCharacterMovementComponent
{
	GENERATED_BODY()

public:
	// Friction of the water: how fast the way follows the input and stops without it, 1/s.
	float SwimFriction = 4.f;

protected:
	virtual void PhysSwimming(float DeltaTime, int32 Iterations) override;
};
