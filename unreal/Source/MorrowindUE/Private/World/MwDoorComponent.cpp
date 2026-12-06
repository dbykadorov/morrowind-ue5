#include "World/MwDoorComponent.h"
#include "Data/MwSoundRules.h"
#include "Game/MwGameInstance.h"
#include "MwLog.h"
#include "World/MwSound.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

UMwDoorComponent::UMwDoorComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void UMwDoorComponent::UseSwing()
{
	if (!bSwing)
	{
		return;
	}
	MwDoorUse(Swing);
	SetComponentTickEnabled(true);
	// The sound starts where the door is in its turn; the sound of the other direction stops (OpenMW's door.cpp).
	UMwGameInstance* Instance = GetWorld() ? Cast<UMwGameInstance>(GetWorld()->GetGameInstance()) : nullptr;
	UMwSoundSubsystem* Sounds = Instance ? Instance->GetSubsystem<UMwSoundSubsystem>() : nullptr;
	const FMwEsmDoorSounds* Record = Sounds && Instance->Content.IsValid() ? Instance->Content->DoorSounds.Find(BaseId) : nullptr;
	if (Record)
	{
		const bool bOpening = Swing.State == EMwDoorState::Opening;
		const FString& Sound = bOpening ? Record->Open : Record->Close;
		Sounds->StopAt(GetOwner(), bOpening ? Record->Close : Record->Open);
		if (!Sound.IsEmpty())
		{
			const double Offset = MwSoundRules::DoorSoundOffset(bOpening, Swing.AngleDeg);
			UE_LOG(LogMw, Display, TEXT("sound door id=%s %s offset=%.2f"), *Sound, bOpening ? TEXT("open") : TEXT("close"), Offset);
			Sounds->PlayAt(GetOwner(), GetComponentLocation(), Sound, 1.0, false, Offset);
		}
	}
}

void UMwDoorComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!bSwing)
	{
		SetComponentTickEnabled(false);
		return;
	}
	// Morrowind opens a door by adding to its Z rotation; mirrored into Unreal axes that is a turn around the local up
	// axis by the same angle (MwCoords::ToUeRotation).
	auto RotationAt = [this](double AngleDeg)
	{
		return ClosedRotation * FQuat(FVector::UpVector, FMath::DegreesToRadians(AngleDeg));
	};
	const double Next = MwDoorNextAngle(Swing, DeltaTime);
	SetWorldRotation(RotationAt(Next));
	// A door that would move into the player turns back (as OpenMW does); the sweep of a rotation is not available,
	// so the new pose is tested against the player's capsule and undone.
	bool bBlocked = false;
	const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	const UCapsuleComponent* Capsule = Pawn ? Pawn->FindComponentByClass<UCapsuleComponent>() : nullptr;
	if (Capsule && Capsule->GetCollisionEnabled() != ECollisionEnabled::NoCollision && GetCollisionEnabled() != ECollisionEnabled::NoCollision)
	{
		bBlocked = OverlapComponent(Capsule->GetComponentLocation(), Capsule->GetComponentQuat(), Capsule->GetCollisionShape());
	}
	if (bBlocked)
	{
		SetWorldRotation(RotationAt(Swing.AngleDeg));
	}
	if (!MwDoorStep(Swing, DeltaTime, bBlocked))
	{
		SetComponentTickEnabled(false);
	}
}
