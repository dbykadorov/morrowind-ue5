#include "Game/MwFlyPawn.h"
#include "Game/MwDoorLook.h"
#include "Game/MwActivate.h"
#include "Camera/CameraComponent.h"
#include "Engine/World.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Game/MwCellListWidget.h"
#include "UI/MwUiSubsystem.h"
#include "Game/MwGameInstance.h"
#include "Game/MwGameMode.h"
#include "Game/MwHUD.h"
#include "GameFramework/FloatingPawnMovement.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "MwLog.h"
#include "World/MwDoorComponent.h"

namespace
{
	// Maps a key onto one axis of a 3D move: Swizzle puts the 1D key value on Y or Z, Negate flips it.
	void MapMove(UInputMappingContext* Mapping, UInputAction* Action, FKey Key, int32 Axis, bool bNegate)
	{
		FEnhancedActionKeyMapping& M = Mapping->MapKey(Action, Key);
		if (Axis != 0)
		{
			UInputModifierSwizzleAxis* Swizzle = NewObject<UInputModifierSwizzleAxis>(Mapping);
			Swizzle->Order = Axis == 1 ? EInputAxisSwizzle::YXZ : EInputAxisSwizzle::ZYX;
			M.Modifiers.Add(Swizzle);
		}
		if (bNegate)
		{
			M.Modifiers.Add(NewObject<UInputModifierNegate>(Mapping));
		}
	}
}

AMwFlyPawn::AMwFlyPawn()
{
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(RootComponent);
	Camera->bUsePawnControlRotation = true;
	Movement = CreateDefaultSubobject<UFloatingPawnMovement>(TEXT("Movement"));
	Movement->MaxSpeed = 1500.f;
	Movement->Acceleration = 8000.f;
	Movement->Deceleration = 12000.f;
	bUseControllerRotationYaw = true;
	bUseControllerRotationPitch = true;
	PrimaryActorTick.bCanEverTick = true;
}

void AMwFlyPawn::SetupPlayerInputComponent(UInputComponent* Input)
{
	Super::SetupPlayerInputComponent(Input);
	MoveAction = NewObject<UInputAction>(this);
	MoveAction->ValueType = EInputActionValueType::Axis3D;
	LookAction = NewObject<UInputAction>(this);
	LookAction->ValueType = EInputActionValueType::Axis2D;
	SpeedAction = NewObject<UInputAction>(this);
	SpeedAction->ValueType = EInputActionValueType::Axis1D;
	Mapping = NewObject<UInputMappingContext>(this);
	MapMove(Mapping, MoveAction, EKeys::W, 0, false);
	MapMove(Mapping, MoveAction, EKeys::S, 0, true);
	MapMove(Mapping, MoveAction, EKeys::D, 1, false);
	MapMove(Mapping, MoveAction, EKeys::A, 1, true);
	MapMove(Mapping, MoveAction, EKeys::E, 2, false);
	MapMove(Mapping, MoveAction, EKeys::Q, 2, true);
	FEnhancedActionKeyMapping& Mouse = Mapping->MapKey(LookAction, EKeys::Mouse2D);
	UInputModifierNegate* InvertY = NewObject<UInputModifierNegate>(Mapping);
	InvertY->bX = false;
	InvertY->bZ = false;
	Mouse.Modifiers.Add(InvertY);
	Mapping->MapKey(SpeedAction, EKeys::MouseWheelAxis);
	// E also lifts the camera: at a door the travel starts on the same press.
	UseAction = NewObject<UInputAction>(this);
	UseAction->ValueType = EInputActionValueType::Boolean;
	Mapping->MapKey(UseAction, EKeys::E);
	// Runtime step 22: Space activates. It was free here - the move keys of the fly pawn stay where they are, E
	// still lifts the camera and uses a door, and nothing else in this pawn answers Space.
	ActivateAction = NewObject<UInputAction>(this);
	ActivateAction->ValueType = EInputActionValueType::Boolean;
	Mapping->MapKey(ActivateAction, EKeys::SpaceBar);
	CellListAction = NewObject<UInputAction>(this);
	CellListAction->ValueType = EInputActionValueType::Boolean;
	InventoryAction = NewObject<UInputAction>(this);
	InventoryAction->ValueType = EInputActionValueType::Boolean;
	JournalAction = NewObject<UInputAction>(this);
	JournalAction->ValueType = EInputActionValueType::Boolean;
	Mapping->MapKey(CellListAction, EKeys::F2);
	Mapping->MapKey(InventoryAction, EKeys::Tab);
	// The journal book of apps/gui/journalwindow.cpp, bound to J as in the original (runtime step 27).
	Mapping->MapKey(JournalAction, EKeys::J);
	FlyAction = NewObject<UInputAction>(this);
	FlyAction->ValueType = EInputActionValueType::Boolean;
	Mapping->MapKey(FlyAction, EKeys::F);
	// Esc opens the main menu of spec 6.4 in the flight camera too (roadmap stage 9 portion S5).
	MenuAction = NewObject<UInputAction>(this);
	MenuAction->ValueType = EInputActionValueType::Boolean;
	Mapping->MapKey(MenuAction, EKeys::Escape);

	UEnhancedInputComponent* Enhanced = CastChecked<UEnhancedInputComponent>(Input);
	Enhanced->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AMwFlyPawn::Move);
	Enhanced->BindAction(LookAction, ETriggerEvent::Triggered, this, &AMwFlyPawn::Look);
	Enhanced->BindAction(SpeedAction, ETriggerEvent::Triggered, this, &AMwFlyPawn::Speed);
	Enhanced->BindAction(UseAction, ETriggerEvent::Started, this, &AMwFlyPawn::Use);
	Enhanced->BindAction(ActivateAction, ETriggerEvent::Started, this, &AMwFlyPawn::Activate);
	Enhanced->BindAction(CellListAction, ETriggerEvent::Started, this, &AMwFlyPawn::ToggleCellList);
	Enhanced->BindAction(InventoryAction, ETriggerEvent::Started, this, &AMwFlyPawn::ToggleInventory);
	Enhanced->BindAction(JournalAction, ETriggerEvent::Started, this, &AMwFlyPawn::ToggleJournal);
	Enhanced->BindAction(FlyAction, ETriggerEvent::Started, this, &AMwFlyPawn::Fly);
	Enhanced->BindAction(MenuAction, ETriggerEvent::Started, this, &AMwFlyPawn::OpenMenu);
}

void AMwFlyPawn::PawnClientRestart()
{
	Super::PawnClientRestart();
	if (const APlayerController* PC = Cast<APlayerController>(GetController()))
	{
		if (UEnhancedInputLocalPlayerSubsystem* Input = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
		{
			Input->AddMappingContext(Mapping, 0);
		}
	}
}

void AMwFlyPawn::Move(const FInputActionValue& Value)
{
	// A window of the interface holds the input: the camera stands (UI/MwUiSubsystem).
	if (MwUiBlocksGameInput(GetWorld()))
	{
		return;
	}
	const FVector V = Value.Get<FVector>();
	const FRotator View = GetControlRotation();
	AddMovementInput(View.Vector(), V.X);
	AddMovementInput(FRotationMatrix(View).GetScaledAxis(EAxis::Y), V.Y);
	AddMovementInput(FVector::UpVector, V.Z);
}

void AMwFlyPawn::Look(const FInputActionValue& Value)
{
	if (MwUiBlocksGameInput(GetWorld()))
	{
		return;
	}
	const FVector2D V = Value.Get<FVector2D>();
	AddControllerYawInput(V.X);
	AddControllerPitchInput(V.Y);
}

void AMwFlyPawn::Speed(const FInputActionValue& Value)
{
	Movement->MaxSpeed = FMath::Clamp(Movement->MaxSpeed * (Value.Get<float>() > 0 ? 1.25f : 0.8f), 100.f, 50000.f);
}



void AMwFlyPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const AMwGameMode* Mode = GetWorld()->GetAuthGameMode<AMwGameMode>();
	FMwLookTarget Target;
	if (Mode && Mode->IsSceneReady())
	{
		const FVector From = Camera->GetComponentLocation();
		const FVector Dir = (Controller ? GetControlRotation() : GetActorRotation()).Vector();
		Target = MwTraceActivatable(GetWorld(), From, Dir, this);
	}
	APlayerController* PC = Cast<APlayerController>(Controller);
	MwUpdateLook(State, Target, Mode, PC);
}

bool AMwFlyPawn::UseDoor(const UMwDoorComponent* Door)
{
	return MwUseDoor(GetWorld(), Door);
}

void AMwFlyPawn::Use()
{
	UseDoor(State.LookedAt.Get());
}

void AMwFlyPawn::Activate()
{
	// Space activates what the camera looks at (Game/MwActivate.h).
	FString Message;
	MwActivate(GetWorld(), State.Target, Message);
	if (!Message.IsEmpty())
	{
		if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(GetWorld()))
		{
			Ui->ShowMessage(Message);
		}
	}
}

void AMwFlyPawn::ToggleInventory()
{
	// While a window is open the game gets no input, so Tab only opens the inventory; Esc closes it.
	if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(GetWorld()))
	{
		Ui->ToggleInventory();
	}
}

void AMwFlyPawn::ToggleCellList()
{
	// While the window is open the game gets no input, so F2 only opens it; the window closes itself on Esc.
	const AMwGameMode* Mode = GetWorld()->GetAuthGameMode<AMwGameMode>();
	if (Mode && Mode->HasScene())
	{
		SMwCellList::Open(Cast<APlayerController>(Controller), Mode->GetScene().Index);
	}
}

void AMwFlyPawn::ToggleJournal()
{
	if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(GetWorld()))
	{
		Ui->ToggleJournal();
	}
}

void AMwFlyPawn::OpenMenu()
{
	// The same rule as in the walking pawn: a window of the interface holds the keyboard, so Esc reaches the pawn
	 // only when the stack is empty (UI/MwUiWindow.cpp closes the top window otherwise).
	if (MwUiBlocksGameInput(GetWorld()))
	{
		return;
	}
	// Runtime step 40: the start screen is a layer, not a window, so Esc has to be stopped here as well.
	if (const UMwGameInstance* Instance = GetGameInstance<UMwGameInstance>(); Instance != nullptr && Instance->StartScreenOpen())
	{
		UE_LOG(LogMw, Display, TEXT("esc on the start screen: nothing to return to"));
		return;
	}
	if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(GetWorld()))
	{
		Ui->OpenMainMenu();
	}
}

void AMwFlyPawn::Fly()
{
	if (AMwGameMode* Mode = GetWorld()->GetAuthGameMode<AMwGameMode>())
	{
		Mode->SetFlying(false);
	}
}
