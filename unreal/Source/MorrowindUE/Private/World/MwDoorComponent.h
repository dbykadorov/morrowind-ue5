#pragma once

#include "CoreMinimal.h"
#include "Components/StaticMeshComponent.h"
#include "Data/MwCellDoc.h"
#include "Data/MwDoorSwing.h"
#include "MwDoorComponent.generated.h"

class UBoxComponent;

// A door of a cell: its own mesh component, which collides like a wall but ignores ECC_Visibility, and a child box
// that blocks only ECC_Visibility rays (what a look ray hits). A door with a teleport says where it leads (Door); a
// swing door (bSwing, runtime step 10) opens around its Z axis when used and ticks only while it moves.
UCLASS()
class UMwDoorComponent : public UStaticMeshComponent
{
	GENERATED_BODY()

public:
	UMwDoorComponent();

	FMwDoorDesc Door;

	UPROPERTY()
	TObjectPtr<UBoxComponent> Box = nullptr;

	// The lower-cased id of the DOOR record: its open and close sounds (runtime step 12).
	FString BaseId;
	// The key of the cell the door stands in, and the reference number of its record: the authored-key
	// gate looks the door up with them.
	FString CellKey;
	uint32 RefNum = 0;
	bool bSwing = false;
	FMwDoorSwing Swing;
	// The rotation of the closed door.
	FQuat ClosedRotation = FQuat::Identity;

	// The player used the swing door: it starts to open or close, or turns back.
	void UseSwing();
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
};
