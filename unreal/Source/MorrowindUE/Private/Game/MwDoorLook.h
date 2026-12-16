#pragma once

#include "CoreMinimal.h"

class UMwDoorComponent;
class UMwActivatableComponent;
class UMwActorColliderComponent;
class UPrimitiveComponent;
class APlayerController;
class AMwGameMode;
class UWorld;
struct FMwContent;

/* What the look ray of the pawn stopped at (runtime step 22, spec 4): one of the things the player can activate -
   an item, a container or an activator with a name (World/MwActivatableComponent.h), a door
   (World/MwDoorComponent.h) or a person or a creature (World/MwActorColliderComponent.h). */
struct FMwLookTarget
{
	TWeakObjectPtr<UMwActivatableComponent> Activatable;
	TWeakObjectPtr<UMwDoorComponent> Door;
	TWeakObjectPtr<UMwActorColliderComponent> Actor;

	bool IsEmpty() const;
	// The component the ray hit; null when nothing was hit or the target is gone.
	UPrimitiveComponent* Component() const;
	// "container 172851 of -2,-9 (chargen barrel fatigue)": what mw.look logs.
	FString Describe() const;
};

struct FMwDoorLookState
{
	// What the ray found the frame the label was written (the label is only rewritten when that changes).
	FMwLookTarget Target;
	// The door of that target, kept for the door test and for what E and Space do.
	TWeakObjectPtr<UMwDoorComponent> LookedAt;
	TSet<FObjectKey> Warned;
};

UMwDoorComponent* MwTraceDoor(const UWorld* World, const FVector& From, const FVector& Dir, const AActor* Ignore);
// The same ray, for everything that can be activated (spec 4 of runtime step 22).
FMwLookTarget MwTraceActivatable(const UWorld* World, const FVector& From, const FVector& Dir, const AActor* Ignore);

// cm the ray of the look reaches (mw.Look.Range, 300 by default).
float MwLookRangeCm();
/* Uses the door: the swing branch, then the authored-key gate, then the travel. When the door's FRMR record
   holds a positive lock level and a key the player does not carry, nothing happens and `OutMessage` (when given)
   gets the localized sLockLevel line; the key stays in the inventory. */
bool MwUseDoor(UWorld* World, const UMwDoorComponent* Door, FString* OutMessage = nullptr);
// Writes the label under the crosshair: the label of a door, or the lines of the tooltip of a reference
// (Data/MwTooltip.h), red when the thing belongs to somebody.
void MwUpdateLook(FMwDoorLookState& State, const FMwLookTarget& Target, const AMwGameMode* Mode, APlayerController* PC);

/* The label of one reference of a cell: the lines of its tooltip and whether it is owned. `BaseId` is the record the
   reference points to (lower-cased) and `CellKey`/`RefNum` say which reference it is, which is what finds the owner,
   the lock and the count in the content. False when the content knows no record for that id or the class of OpenMW
   says the reference has no tool tip at all (static.cpp, light.cpp without the Carry flag, activator.cpp without a
   name). Out of the pawn code so that mw.look can say the same thing the HUD says. */
bool MwRefLabel(const FMwContent& Content, const FString& BaseId, const FString& CellKey, uint32 RefNum,
				FString& OutLabel, bool& OutOwned);
