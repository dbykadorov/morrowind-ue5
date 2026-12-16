#include "Game/MwDoorLook.h"
#include "MwLog.h"
#include "World/MwSound.h"
#include "Components/PrimitiveComponent.h"
#include "Data/MwContent.h"
#include "Data/MwTooltip.h"
#include "Game/MwGameInstance.h"
#include "Game/MwGameMode.h"
#include "Game/MwHUD.h"
#include "World/MwActivatableComponent.h"
#include "World/MwActorColliderComponent.h"
#include "World/MwDoorComponent.h"
#include "World/MwWorldState.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "UI/MwUiSubsystem.h"

// Runtime step 22: how far the ray of the look reaches. OpenMW uses one distance for the name over the crosshair
// and for the activation; 300 cm is what a pawn can reach in a step. The value is a cvar so a frame of the HUD can
// be taken over a reference the pawn does not stand next to (mw.face of the dev commands).
static TAutoConsoleVariable<float> CVarLookRange(TEXT("mw.Look.Range"), 300.0f,
	TEXT("cm the ray of the look reaches from the eye of the pawn"));

float MwLookRangeCm()
{
	return CVarLookRange.GetValueOnAnyThread();
}

bool FMwLookTarget::IsEmpty() const
{
	return Activatable.Get() == nullptr && Door.Get() == nullptr && Actor.Get() == nullptr;
}

UPrimitiveComponent* FMwLookTarget::Component() const
{
	if (UMwActivatableComponent* A = Activatable.Get())
	{
		return A;
	}
	if (UMwDoorComponent* D = Door.Get())
	{
		return D;
	}
	if (UMwActorColliderComponent* C = Actor.Get())
	{
		return C;
	}
	return nullptr;
}

FString FMwLookTarget::Describe() const
{
	if (UMwActivatableComponent* A = Activatable.Get())
	{
		return A->Describe();
	}
	if (const UMwDoorComponent* D = Door.Get())
	{
		return FString::Printf(TEXT("door of %s (%s)"), D->Door.Cell.IsEmpty() ? TEXT("this cell") : *D->Door.Cell, *D->BaseId);
	}
	if (const UMwActorColliderComponent* C = Actor.Get())
	{
		return C->Describe();
	}
	return FString(TEXT("nothing"));
}

UMwDoorComponent* MwTraceDoor(const UWorld* World, const FVector& From, const FVector& Dir, const AActor* Ignore)
{
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(MwLookAtDoor), false, Ignore);
	if (!World->LineTraceSingleByChannel(Hit, From, From + Dir * CVarLookRange.GetValueOnGameThread(), ECC_Visibility, Params) || !Hit.GetComponent())
	{
		return nullptr;
	}
	UPrimitiveComponent* HitComponent = Hit.GetComponent();
	if (UMwDoorComponent* Door = Cast<UMwDoorComponent>(HitComponent))
	{
		return Door;
	}
	return Cast<UMwDoorComponent>(HitComponent->GetAttachParent());
}

FMwLookTarget MwTraceActivatable(const UWorld* World, const FVector& From, const FVector& Dir, const AActor* Ignore)
{
	FMwLookTarget Target;
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(MwLookAtActivatable), false, Ignore);
	if (!World->LineTraceSingleByChannel(Hit, From, From + Dir * CVarLookRange.GetValueOnGameThread(), ECC_Visibility, Params) || !Hit.GetComponent())
	{
		return Target;
	}
	UPrimitiveComponent* HitComponent = Hit.GetComponent();
	// The box of a door hangs under its component, so a ray that stopped at the box is asked about the parent too.
	// The box of an activatable hangs on the cell (its body has to reach the physics scene on its own), so it names
	// its reference itself; an actor collider is the box itself.
	if (UMwActivatableComponent* Item = Cast<UMwActivatableComponent>(HitComponent))
	{
		Target.Activatable = Item;
	}
	else if (const UMwActivatableBoxComponent* ActBox = Cast<UMwActivatableBoxComponent>(HitComponent))
	{
		Target.Activatable = ActBox->Activatable.Get();
	}
	else if (UMwDoorComponent* Door = Cast<UMwDoorComponent>(HitComponent))
	{
		Target.Door = Door;
	}
	else if (UMwActorColliderComponent* Actor = Cast<UMwActorColliderComponent>(HitComponent))
	{
		Target.Actor = Actor;
	}
	else if (UMwActivatableComponent* ParentItem = Cast<UMwActivatableComponent>(HitComponent->GetAttachParent()))
	{
		Target.Activatable = ParentItem;
	}
	else if (UMwDoorComponent* ParentDoor = Cast<UMwDoorComponent>(HitComponent->GetAttachParent()))
	{
		Target.Door = ParentDoor;
	}
	return Target;
}

bool MwUseDoor(UWorld* World, const UMwDoorComponent* Door, FString* OutMessage)
{
	const AMwGameMode* Mode = World->GetAuthGameMode<AMwGameMode>();
	UMwGameInstance* Instance = Cast<UMwGameInstance>(World->GetGameInstance());
	if (!Door || !Mode || !Mode->IsSceneReady() || !Instance)
	{
		return false;
	}
	if (Door->bSwing)
	{
		const_cast<UMwDoorComponent*>(Door)->UseSwing();
		return true;
	}
	/* The authored-key gate: a door whose FRMR record holds a positive lock level and a key opens only for a
	   player carrying that key (the key stays in the inventory). A door the content knows nothing about - a cell
	   that came from the cache - and a door with no lock or a negative (unlocked) level pass through untouched. */
	if (Instance->Content.IsValid() && Door->RefNum != 0)
	{
		if (const FMwEsmRef* Ref = MwContentRefOf(*Instance->Content.Get(), Door->CellKey, Door->RefNum))
		{
			if (Ref->LockLevel > 0 && !Ref->Key.IsEmpty())
			{
				UMwWorldState* State = UMwWorldState::Get(World);
				if (State == nullptr || !State->Has(Ref->Key))
				{
					if (OutMessage != nullptr)
					{
						*OutMessage = FString::Printf(TEXT("%s: %d"),
							*Instance->Content->GmstText(TEXT("sLockLevel"), TEXT("Lock Level")), Ref->LockLevel);
					}
					UE_LOG(LogMw, Display, TEXT("door %s of %s ref %u is locked (%d), key '%s' not carried"),
						*Door->BaseId, *Door->CellKey, Door->RefNum, Ref->LockLevel, *Ref->Key);
					return false;
				}
			}
		}
	}
	const FMwTravelTarget Target = MwTravelFromDoor(Door->Door, Mode->GetScene().Index);
	if (Target.Kind == EMwCellKind::None)
	{
		return false;
	}
	if (UMwSoundSubsystem* Sounds = Instance->GetSubsystem<UMwSoundSubsystem>(); Sounds && Instance->Content.IsValid())
	{
		if (const FMwEsmDoorSounds* Record = Instance->Content->DoorSounds.Find(Door->BaseId); Record && !Record->Open.IsEmpty())
		{
			UE_LOG(LogMw, Display, TEXT("sound door id=%s travel"), *Record->Open);
			Sounds->Play(Record->Open);
		}
	}
	Instance->Travel(World, Target, true);
	return true;
}

bool MwRefLabel(const FMwContent& Content, const FString& BaseId, const FString& CellKey, uint32 RefNum,
				FString& OutLabel, bool& OutOwned)
{
	OutLabel.Reset();
	OutOwned = false;
	// What the reference itself adds: the owner, the lock, the key, the trap. A cell that came from the cache and
	// not from the load order has none of it, and the label is the tooltip of the record alone.
	const FMwEsmRef* Ref = MwContentRefOf(Content, CellKey, RefNum);
	MwTooltip::FInfo Info;
	if (!MwTooltip::ForReference(BaseId, Ref, 1, Content, Info, MwTooltip::DefaultSettings()))
	{
		return false;
	}
	if (!Info.bHasToolTip || Info.Lines.IsEmpty())
	{
		// static.cpp says nothing, light.cpp says nothing for a lamp without the Carry flag and activator.cpp says
		// nothing for an activator without a name.
		return false;
	}
	OutLabel = FString::Join(Info.Lines, TEXT("\n"));
	OutOwned = Info.bOwned;
	return true;
}

void MwUpdateLook(FMwDoorLookState& State, const FMwLookTarget& Target, const AMwGameMode* Mode, APlayerController* PC)
{
	UMwUiSubsystem* Ui = UMwUiSubsystem::Get(PC ? PC->GetWorld() : nullptr);
	UMwDoorComponent* Door = Target.Door.Get();
	if (Door && Door->bSwing)
	{
		// What Space does changes while the door moves: the label follows it.
		State.Target = Target;
		State.LookedAt = Door;
		if (Ui)
		{
			Ui->SetLookLabel(MwDoorUseLabel(Door->Swing));
		}
		return;
	}
	const UPrimitiveComponent* Hit = Target.Component();
	if (Hit != nullptr && Hit == State.Target.Component())
	{
		// The same thing as the frame before: the label under the crosshair already says it.
		return;
	}
	State.Target = Target;
	State.LookedAt = Door;
	FString Label;
	bool bOwned = false;
	if (Door)
	{
		Label = MwDoorLabel(Door->Door, Mode->GetScene().Index);
		if (MwTravelFromDoor(Door->Door, Mode->GetScene().Index).Kind == EMwCellKind::None && !State.Warned.Contains(FObjectKey(Door)))
		{
			State.Warned.Add(FObjectKey(Door));
			UE_LOG(LogMw, Warning, TEXT("door at %s leads to '%s', which is not in the cell index of scene %s"),
				*Door->GetComponentLocation().ToString(), *Door->Door.Cell, *Mode->GetScene().Name);
		}
	}
	else if (Hit != nullptr)
	{
		const UMwGameInstance* Instance = PC && PC->GetWorld() ? Cast<UMwGameInstance>(PC->GetWorld()->GetGameInstance()) : nullptr;
		const FMwContent* Content = Instance ? Instance->Content.Get() : nullptr;
		if (Content != nullptr)
		{
			if (const UMwActivatableComponent* Item = Target.Activatable.Get())
			{
				MwRefLabel(*Content, Item->BaseId, Item->CellKey, Item->RefNum, Label, bOwned);
			}
			else if (const UMwActorColliderComponent* Actor = Target.Actor.Get())
			{
				MwRefLabel(*Content, Actor->BaseId, Actor->CellKey, Actor->RefNum, Label, bOwned);
			}
		}
	}
	if (Ui)
	{
		// The label under the crosshair, in the font of the game (UI/MwUiHud.cpp); red ink when the thing belongs
		// to somebody, which is the mark OpenMW puts on an owned tool tip.
		Ui->SetLookLabel(Label, bOwned);
	}
}
