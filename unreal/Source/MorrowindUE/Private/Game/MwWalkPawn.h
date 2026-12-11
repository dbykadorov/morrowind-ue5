#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "Game/MwDoorLook.h"
#include "InputActionValue.h"
#include "Components/CapsuleComponent.h"
#include "MwWalkPawn.generated.h"

class UCameraComponent;
class UInputAction;
class UInputMappingContext;
class UMwDoorComponent;
class AMwGameMode;
class APlayerController;

UCLASS()
class AMwWalkPawn : public ACharacter
{
	GENERATED_BODY()

public:
	AMwWalkPawn(const FObjectInitializer& ObjectInitializer);

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void SetupPlayerInputComponent(UInputComponent* Input) override;
	virtual void PawnClientRestart() override;

	void SetWaterLevelZ(TOptional<double> Z);
	void ResetMovementAfterTravel();
	/* A door arrival: after one tick of MOVE_None the restored collision can be queried. Stops movement and
	   attempts a bounded grounding on the floor below the capsule; true when the pawn was put on a valid
	   walkable floor and set to MOVE_Walking. */
	bool GroundAfterDoorArrival();
	TOptional<double> GetWaterLevelZ() const { return WaterLevelZ; }
	// The eye above the capsule centre, cm (MwWalkRules eye height minus capsule half height).
	static double EyeAboveCentreCm();
	static double CapsuleHalfHeightCmDefault();
	int32 GetRecoveries() const { return Recoveries; }
	static bool MwFellThrough(double LastStableZ, double Z);
	// What the look ray of the pawn stopped at (mw.look and mw.activate, runtime step 22).
	const FMwLookTarget& MwLookedAt() const { return DoorState.Target; }

	// ACharacter: a jump started - one use of Acrobatics and the fatigue of a jump (runtime step 42).
	virtual void OnJumped_Implementation() override;
	/* -MWDoorHold (opt-in): the walking capsule was blocked by a door. Records that door and the engine frame of
	   the contact when the pawn walks into it (not a swing door, not from the side); TickDoorHold counts the hold. */
	virtual void MoveBlockedBy(const FHitResult& Hit) override;
	/* mw.run (runtime step 42): the pawn runs forward for Seconds as if W and Shift were held, and jumps Jumps times
	   spread over the run; then it logs the fatigue and the progress of Athletics and Acrobatics. */
	void StartScriptRun(float Seconds, int32 Jumps);
	// The speeds the growth gave the pawn last frame (cm/s), for the log and the tests.
	double CurrentRunSpeedCm() const { return RunSpeedCm; }
	double CurrentWalkSpeedCm() const { return WalkSpeedCm; }

protected:
	void Move(const FInputActionValue& Value);
	void Look(const FInputActionValue& Value);
	void JumpInput();
	void SwimUpInput();
	void SwimDownInput();
	void Activate();
	/* -MWCombatPilot (opt-in): LeftMouseButton strikes what the look ray stops at, within 180 cm, through
	   UMwWorldState::ApplyActorCombatDamage with a fixed 12 points of damage and a 0.6 s cooldown. */
	void StrikeInput();
	void ToggleCellList();
	// Tab: the inventory window, as the menu mode of the original (runtime step 22).
	void ToggleInventory();
	// J: the journal book (runtime step 27 portion 3, apps/gui/journalwindow.cpp). While the book is open the
	// window itself answers J and Esc, since a modal window keeps the pawn from getting any key.
	void ToggleJournal();
	// T: the rest and wait window (runtime step 42).
	void OpenRest();
	void RequestFly();
	/* F5 and F9 of spec 6.5: the quick save into the slot "quicksave" and the quick load from it. The save is not
	   written here: it goes to the queue of the world subsystem and runs at the end of the frame (spec 9 point 5). */
	void QuickSave();
	void QuickLoad();
	/* Esc of spec 6.4 (roadmap stage 9 portion S5): the main menu of the game. A window of the interface holds the
	 input, so the key only reaches the pawn when no window is open; Esc in an open window still closes it. */
	void OpenMenu();
	void ShiftStarted();
	void ShiftCompleted();

private:
	UPROPERTY()
	TObjectPtr<UCameraComponent> Camera;
	UPROPERTY()
	TObjectPtr<UInputMappingContext> Mapping;
	UPROPERTY()
	TObjectPtr<UInputAction> MoveAction;
	UPROPERTY()
	TObjectPtr<UInputAction> LookAction;
	UPROPERTY()
	TObjectPtr<UInputAction> JumpAction;
	UPROPERTY()
	TObjectPtr<UInputAction> SwimDownAction;
	UPROPERTY()
	TObjectPtr<UInputAction> ActivateAction;
	UPROPERTY()
	TObjectPtr<UInputAction> StrikeAction;
	UPROPERTY()
	TObjectPtr<UInputAction> CellListAction;
	UPROPERTY()
	TObjectPtr<UInputAction> InventoryAction;
	UPROPERTY()
	TObjectPtr<UInputAction> JournalAction;
	UPROPERTY()
	TObjectPtr<UInputAction> RestAction;
	UPROPERTY()
	TObjectPtr<UInputAction> FlyAction;
	UPROPERTY()
	TObjectPtr<UInputAction> ShiftAction;
	UPROPERTY()
	TObjectPtr<UInputAction> SaveAction;
	UPROPERTY()
	TObjectPtr<UInputAction> LoadAction;
	UPROPERTY()
	TObjectPtr<UInputAction> MenuAction;

	bool bShiftHeld = false;
	// -MWCombatPilot: the FPlatformTime::Seconds of the last attempted valid strike (-1 when none yet).
	double CombatStrikeLast = -1.0;
	// Steps (runtime step 12): the way walked or swum since the start, cm, and the steps taken.
	double StepTravelledCm = 0.0;
	int32 StepCount = 0;
	FVector StepLastLocation = FVector::ZeroVector;
	bool bStepLocationSet = false;

	TOptional<double> WaterLevelZ;
	TOptional<double> WaterLevelSet;

	FMwDoorLookState DoorState;

	double CapsuleHalfHeightCm;
	double WalkSpeedCm;
	double RunSpeedCm;
	double SwimWalkSpeedCm;
	double SwimRunSpeedCm;
	double JumpVelocityCm;
	double GravityCm;
	double StepUpCm;
	double MaxSlopeDeg;
	double AirControlFactorVal;

	int32 Recoveries = 0;
	FVector LastStableLocation;

	// -MWDoorHold (opt-in): the door the walking capsule last touched, the frame of that contact and of the last
	// forward Move action, the FPlatformTime::Seconds of the first eligible frame (-1 when no hold runs), and the
	// latch that keeps a completed hold from restarting until W is released.
	void TickDoorHold(APlayerController* PC, const AMwGameMode* Mode);
	// The script-controlled cinematic lock of UMwGameInstance: while it is set the pawn's own Move, Look, Jump,
	// swim, activate and strike input is ignored, and a door hold cannot run. The world itself keeps running.
	bool ScriptControlsLocked() const;
	void ClearDoorHold();
	TWeakObjectPtr<UMwDoorComponent> DoorHoldDoor;
	uint64 DoorHoldContactFrame = 0;
	uint64 DoorHoldMoveFrame = 0;
	double DoorHoldStart = -1.0;
	bool bDoorHoldLatched = false;

	// Runtime step 42: the growth of the player every frame (Data/MwGrowth.h TickPlayer) and the speeds from it.
	void TickGrowth(float DeltaSeconds, class UCharacterMovementComponent* MoveComp);
	bool bJumpedSinceTick = false;
	float ScriptRunSeconds = 0.f;
	float ScriptRunTotal = 0.f;
	int32 ScriptJumpsLeft = 0;
	int32 ScriptJumpsTotal = 0;
	float ScriptFatigueStart = 0.f;
	float ScriptAthleticsStart = 0.f;
	float ScriptAcrobaticsStart = 0.f;
	FVector ScriptRunFrom = FVector::ZeroVector;

};
