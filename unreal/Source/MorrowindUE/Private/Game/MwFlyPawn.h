#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "Game/MwDoorLook.h"
#include "MwFlyPawn.generated.h"

class UCameraComponent;
class UFloatingPawnMovement;
class UInputAction;
class UInputMappingContext;
class UMwDoorComponent;
struct FInputActionValue;

// A free camera without collision: WASD, E/Q up and down, mouse to look, wheel for speed. Every frame a ray of
// LookDistanceCm from the camera finds what is ahead - a door, an item, a container, an activator, a person - and
// the HUD names it; Space activates it (runtime step 22), and E still goes through a door as it always did.
UCLASS()
class AMwFlyPawn : public APawn
{
	GENERATED_BODY()

public:
	AMwFlyPawn();

	virtual void SetupPlayerInputComponent(UInputComponent* Input) override;
	virtual void PawnClientRestart() override;
	virtual void Tick(float DeltaSeconds) override;

	static constexpr double LookDistanceCm = 300.0;

	// The door the last frame's ray hit, or null.
	UMwDoorComponent* GetLookedAtDoor() const { return State.LookedAt.Get(); }
	// What the last frame's ray found (mw.look and mw.activate, runtime step 22).
	const FMwLookTarget& MwLookedAt() const { return State.Target; }
	// Travels through the door (what E does): false if the scene is not ready or the door leads to an unknown cell.
	bool UseDoor(const UMwDoorComponent* Door);

private:
	void Move(const FInputActionValue& Value);
	void Look(const FInputActionValue& Value);
	void Speed(const FInputActionValue& Value);
	void Use();
	void Activate();
	void ToggleCellList();
	// Tab: the inventory window, as the menu mode of the original (runtime step 22).
	void ToggleInventory();
	// J: the journal book (runtime step 27 portion 3). While the book is open the window answers J itself.
	void ToggleJournal();
	// Esc: the main menu of spec 6.4 (roadmap stage 9 portion S5), the same as in the walking pawn.
	void OpenMenu();
	void Fly();

	UPROPERTY()
	TObjectPtr<UCameraComponent> Camera;
	UPROPERTY()
	TObjectPtr<UFloatingPawnMovement> Movement;
	UPROPERTY()
	TObjectPtr<UInputMappingContext> Mapping;
	UPROPERTY()
	TObjectPtr<UInputAction> MoveAction;
	UPROPERTY()
	TObjectPtr<UInputAction> LookAction;
	UPROPERTY()
	TObjectPtr<UInputAction> SpeedAction;
	UPROPERTY()
	TObjectPtr<UInputAction> UseAction;
	UPROPERTY()
	TObjectPtr<UInputAction> ActivateAction;
	UPROPERTY()
	TObjectPtr<UInputAction> CellListAction;
	UPROPERTY()
	TObjectPtr<UInputAction> InventoryAction;
	UPROPERTY()
	TObjectPtr<UInputAction> JournalAction;
	UPROPERTY()
	TObjectPtr<UInputAction> FlyAction;
	UPROPERTY()
	TObjectPtr<UInputAction> MenuAction;

	FMwDoorLookState State;
};
