#include "Game/MwWalkPawn.h"
#include "Data/MwCoords.h"
#include "Data/MwEquipment.h"
#include "Data/MwSoundRules.h"
#include "World/MwSound.h"
#include "Game/MwDoorLook.h"
#include "Game/MwActivate.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Data/MwWalkRules.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Game/MwCellListWidget.h"
#include "UI/MwUiSubsystem.h"
#include "Game/MwGameMode.h"
#include "Game/MwWalkMovement.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "MwLog.h"
#include "World/MwWorldSubsystem.h"
#include "World/MwSaveGame.h"
#include "Data/MwGrowth.h"
#include "Game/MwGameInstance.h"
#include "World/MwWorldState.h"
#include "World/MwDoorComponent.h"
#include "World/MwActorColliderComponent.h"
#include "HAL/PlatformTime.h"

namespace
{
	constexpr double DoorHoldSeconds = 0.325;

	bool DoorHoldEnabled()
	{
		static const bool bEnabled = FParse::Param(FCommandLine::Get(), TEXT("MWDoorHold"));
		return bEnabled;
	}

	// -MWCombatPilot (opt-in): the narrow player strike probe. Fixed constants: the reach from the view to the
	// collider bounds, the cooldown after an attempted valid strike, and the modest damage of the prototype.
	constexpr float CombatStrikeRangeCm = 180.f;
	constexpr double CombatStrikeCooldownSeconds = 0.6;
	constexpr float CombatStrikeDamage = 12.f;

	bool CombatPilotEnabled()
	{
		static const bool bEnabled = FParse::Param(FCommandLine::Get(), TEXT("MWCombatPilot"));
		return bEnabled;
	}

	void MapWalkMove(UInputMappingContext* Mapping, UInputAction* Action, FKey Key, int32 Axis, bool bNegate)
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

AMwWalkPawn::AMwWalkPawn(const FObjectInitializer& ObjectInitializer)
	// Swimming without a water volume of the engine (Game/MwWalkMovement.h).
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UMwWalkMovement>(ACharacter::CharacterMovementComponentName))
{
	PrimaryActorTick.bCanEverTick = true;
	bUseControllerRotationYaw = true;

	const MwWalkRules::PlayerResultsCm R = MwWalkRules::DefaultPlayerCm(MwWalkRules::Gmsts{}, MwWalkRules::PlayerInputs{});
	CapsuleHalfHeightCm = R.CapsuleHalfHeight;
	WalkSpeedCm = R.WalkSpeed;
	RunSpeedCm = R.RunSpeed;
	SwimWalkSpeedCm = R.SwimWalkSpeed;
	SwimRunSpeedCm = R.SwimRunSpeed;
	JumpVelocityCm = R.JumpVelocity;
	GravityCm = R.Gravity;
	StepUpCm = R.StepUp;
	MaxSlopeDeg = R.MaxSlopeDeg;
	AirControlFactorVal = R.AirControlFactor;

	GetCapsuleComponent()->SetCapsuleSize(R.CapsuleRadius, R.CapsuleHalfHeight);
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(GetCapsuleComponent());
	const double EyeOffset = R.EyeHeight - R.CapsuleHalfHeight;
	Camera->SetRelativeLocation(FVector(0.0f, 0.0f, EyeOffset));
	Camera->bUsePawnControlRotation = true;

	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (MoveComp)
	{
		MoveComp->MaxWalkSpeed = static_cast<float>(WalkSpeedCm);
		MoveComp->MaxSwimSpeed = static_cast<float>(SwimWalkSpeedCm);
		// Without input the swimmer stops in about a second instead of drifting on.
		MoveComp->BrakingDecelerationSwimming = static_cast<float>(SwimWalkSpeedCm);
		MoveComp->JumpZVelocity = static_cast<float>(JumpVelocityCm);
		MoveComp->GravityScale = static_cast<float>(GravityCm / 980.0);
		MoveComp->MaxStepHeight = static_cast<float>(StepUpCm);
		// Generated triangle collision on original interior ramps can be slightly steeper than the reference slope.
		MoveComp->SetWalkableFloorAngle(static_cast<float>(MaxSlopeDeg + 3.0));
		MoveComp->AirControl = AirControlFactorVal;
	}
}

void AMwWalkPawn::BeginPlay()
{
	Super::BeginPlay();
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		MoveComp->SetMovementMode(MOVE_None);
	}
}

void AMwWalkPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	if (!MoveComp)
	{
		return;
	}
	// An active Restore Health dose ticks with the frame, only while the game scene is ready and input flows.
	if (!MwUiBlocksGameInput(GetWorld()) && !ScriptControlsLocked())
	{
		const AMwGameMode* TickMode = GetWorld()->GetAuthGameMode<AMwGameMode>();
		UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance());
		if (TickMode && TickMode->IsSceneReady() && Instance)
		{
			if (UMwWorldState* State = Instance->GetSubsystem<UMwWorldState>())
			{
				State->TickPlayerRestoreHealth(DeltaSeconds);
			}
		}
	}
	if (MoveComp->MovementMode == MOVE_None)
	{
		if (UMwWorldSubsystem* Sub = GetWorld()->GetSubsystem<UMwWorldSubsystem>())
		{
			if (Sub->IsSolidAt(GetActorLocation()))
			{
				MoveComp->SetMovementMode(MOVE_Falling);
			}
		}
	}
	// Levitation: fly while the player levitates, as in Morrowind.
	{
		const AMwGameMode* SceneMode = GetWorld()->GetAuthGameMode<AMwGameMode>();
		UMwWorldState* State = UMwWorldState::Get(GetWorld());
		if (State && SceneMode && SceneMode->IsSceneReady() && !MwUiBlocksGameInput(GetWorld()) && !ScriptControlsLocked())
		{
			State->TickPlayerLevitation(DeltaSeconds);
		}
		const float Levitation = State ? State->PlayerLevitationMagnitude() : 0.0f;
		if (Levitation > 0.0f && MoveComp->MovementMode != MOVE_None)
		{
			MoveComp->MaxFlySpeed = FMath::Min(240.0f + Levitation * 6.0f, 900.0f);
			MoveComp->BrakingDecelerationFlying = 2048.0f;
			if (MoveComp->MovementMode != MOVE_Flying)
			{
				MoveComp->SetMovementMode(MOVE_Flying);
			}
		}
		else if (MoveComp->MovementMode == MOVE_Flying)
		{
			MoveComp->SetMovementMode(MOVE_Falling);
		}
	}
	if (WaterLevelZ.IsSet())
	{
		// The swim level of OpenMW (MwWalkRules::SwimCentreZ): the water over 0.9 of the height swims the pawn.
		const double CenterZ = GetActorLocation().Z;
		if (MoveComp->MovementMode == MOVE_Walking || MoveComp->MovementMode == MOVE_Falling)
		{
			if (MwWalkRules::StartsSwimming(CenterZ, WaterLevelZ.GetValue(), CapsuleHalfHeightCm))
			{
				// The fall ends in the water: its speed down does not carry the pawn to the bottom.
				MoveComp->Velocity.Z *= 0.25;
				MoveComp->SetMovementMode(MOVE_Swimming);
			}
		}
		if (MoveComp->MovementMode == MOVE_Swimming)
		{
			if (MwWalkRules::LeavesWater(CenterZ, WaterLevelZ.GetValue(), CapsuleHalfHeightCm))
			{
				MoveComp->SetMovementMode(MOVE_Falling);
			}
		}
	}
	// Fall recovery
	if (MoveComp->MovementMode == MOVE_Walking)
	{
		const double CurZ = GetActorLocation().Z;
		if (!LastStableLocation.IsZero())
		{
			const double LastZ = LastStableLocation.Z;
			if (CurZ < LastZ - 20000.0)
			{
				SetActorLocation(LastStableLocation, false, nullptr, ETeleportType::TeleportPhysics);
				MoveComp->SetMovementMode(MOVE_Falling);
				UE_LOG(LogMw, Warning, TEXT("walk pawn fell through, recovered"));
				++Recoveries;
			}
		}
		LastStableLocation = GetActorLocation();
	}
	else
	{
		LastStableLocation = GetActorLocation();
	}
	{
		// Steps (runtime step 12). There is no walk animation yet to time them: one step per stride of the way made.
		constexpr double StrideCm = 64.0 * MwCoords::UnitsToCm;
		const FVector Here = GetActorLocation();
		const bool bSwimming = MoveComp->MovementMode == MOVE_Swimming;
		const bool bOnGround = MoveComp->IsMovingOnGround();
		UMwSoundSubsystem* Sounds = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMwSoundSubsystem>() : nullptr;
		// A jump of the position (a travel, a recovery) is not walked.
		if (Sounds && bStepLocationSet && (bSwimming || bOnGround) && FVector::Dist(Here, StepLastLocation) < 500.0)
		{
			const double Before = StepTravelledCm;
			StepTravelledCm += FVector::Dist(Here, StepLastLocation);
			const bool bInWater = WaterLevelZ.IsSet() && Here.Z - CapsuleHalfHeightCm < WaterLevelZ.GetValue();
			for (int32 Step = MwSoundRules::StepsDue(Before, StepTravelledCm, StrideCm); Step > 0; --Step)
			{
				Sounds->PlayStep(MwSoundRules::FootstepSound(StepCount++ % 2 == 0, false, bSwimming, bInWater, bOnGround));
			}
		}
		StepLastLocation = Here;
		bStepLocationSet = true;
	}
	TickGrowth(DeltaSeconds, MoveComp);
	MoveComp->MaxSwimSpeed = static_cast<float>(bShiftHeld ? SwimRunSpeedCm : SwimWalkSpeedCm);
	MoveComp->MaxWalkSpeed = static_cast<float>(bShiftHeld ? RunSpeedCm : WalkSpeedCm);
	MoveComp->JumpZVelocity = static_cast<float>(JumpVelocityCm);

	const AMwGameMode* Mode = GetWorld()->GetAuthGameMode<AMwGameMode>();
	APlayerController* PC = Cast<APlayerController>(Controller);
	FMwLookTarget Target;
	if (Mode && Mode->IsSceneReady())
	{
		const FVector From = Camera->GetComponentLocation();
		const FVector Dir = (Controller ? GetControlRotation() : GetActorRotation()).Vector();
		Target = MwTraceActivatable(GetWorld(), From, Dir, this);
	}
	MwUpdateLook(DoorState, Target, Mode, PC);
	if (DoorHoldEnabled())
	{
		TickDoorHold(PC, Mode);
	}
}

void AMwWalkPawn::MoveBlockedBy(const FHitResult& Hit)
{
	Super::MoveBlockedBy(Hit);
	if (!DoorHoldEnabled())
	{
		return;
	}
	// -MWDoorHold: only a door the pawn walks into counts - not a swing door, not a side or back touch.
	UMwDoorComponent* Door = Hit.GetComponent() ? Cast<UMwDoorComponent>(Hit.GetComponent()) : nullptr;
	if (!Door || Door->bSwing)
	{
		return;
	}
	FVector Into(-Hit.Normal.X, -Hit.Normal.Y, 0.0);
	if (Into.IsNearlyZero())
	{
		return;
	}
	Into.Normalize();
	const FVector Forward = FRotator(0.0, GetControlRotation().Yaw, 0.0).Vector();
	if (FVector::DotProduct(Forward, Into) < 0.65)
	{
		return;
	}
	DoorHoldDoor = Door;
	DoorHoldContactFrame = GFrameCounter;
}

void AMwWalkPawn::ClearDoorHold()
{
	DoorHoldStart = -1.0;
	if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(GetWorld()))
	{
		Ui->SetDoorHoldProgress(0.f);
	}
}

bool AMwWalkPawn::ScriptControlsLocked() const
{
	const UMwGameInstance* Instance = GetGameInstance<UMwGameInstance>();
	return Instance != nullptr && Instance->ScriptPlayerControlsLocked();
}

void AMwWalkPawn::TickDoorHold(APlayerController* PC, const AMwGameMode* Mode)
{
	UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	// The raw key state, read every frame, unlocks the latch after a real release - also after a same-map travel.
	const bool bWDown = PC && PC->IsInputKeyDown(EKeys::W);
	if (bDoorHoldLatched)
	{
		if (!bWDown)
		{
			bDoorHoldLatched = false;
		}
		return;
	}
	// A contact or a forward Move action older than the frame before this one is stale; a loss of ground, aim,
	// UI input or ignored move input resets the hold instead of accumulating it.
	const bool bEligible =
		DoorHoldDoor.IsValid() && !DoorHoldDoor->bSwing &&
		DoorState.Target.Door == DoorHoldDoor &&
		Mode && Mode->IsSceneReady() &&
		MoveComp && MoveComp->IsMovingOnGround() &&
		!MwUiBlocksGameInput(GetWorld()) &&
		!IsMoveInputIgnored() &&
		!ScriptControlsLocked() &&
		bWDown &&
		GFrameCounter - DoorHoldContactFrame <= 1 &&
		GFrameCounter - DoorHoldMoveFrame <= 1;
	if (!bEligible)
	{
		if (DoorHoldStart >= 0.0)
		{
			ClearDoorHold();
		}
		return;
	}
	const double Now = FPlatformTime::Seconds();
	if (DoorHoldStart < 0.0)
	{
		DoorHoldStart = Now;
	}
	const double Elapsed = Now - DoorHoldStart;
	if (Elapsed >= DoorHoldSeconds)
	{
		// Latched until W is released; Activate() runs the same player and script rules as Space.
		bDoorHoldLatched = true;
		ClearDoorHold();
		if (FParse::Param(FCommandLine::Get(), TEXT("MWDoorHoldProbe")))
		{
			UE_LOG(LogMw, Display, TEXT("door hold activated elapsed=%.3f"), Elapsed);
		}
		Activate();
		return;
	}
	if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(GetWorld()))
	{
		Ui->SetDoorHoldProgress(static_cast<float>(FMath::Clamp(Elapsed / DoorHoldSeconds, 0.0, 1.0)));
	}
}

void AMwWalkPawn::OnJumped_Implementation()
{
	Super::OnJumped_Implementation();
	bJumpedSinceTick = true;
}

void AMwWalkPawn::StartScriptRun(float Seconds, int32 Jumps)
{
	ScriptRunSeconds = FMath::Max(0.f, Seconds);
	ScriptRunTotal = ScriptRunSeconds;
	ScriptJumpsLeft = FMath::Max(0, Jumps);
	ScriptJumpsTotal = ScriptJumpsLeft;
	bShiftHeld = ScriptRunSeconds > 0.f;
	UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance());
	UMwWorldState* State = Instance ? Instance->GetSubsystem<UMwWorldState>() : nullptr;
	if (State && Instance->Content.IsValid())
	{
		const FMwActorStats& Stats = State->PlayerStats(Instance->Content.Get());
		ScriptFatigueStart = Stats.Fatigue.Current;
		ScriptAthleticsStart = State->PlayerProgress().SkillProgress[8];
		ScriptAcrobaticsStart = State->PlayerProgress().SkillProgress[20];
		ScriptRunFrom = GetActorLocation();
		UE_LOG(LogMw, Display, TEXT("run: start %.1f s, %d jump(s), fatigue %.1f/%.1f, run speed %.1f cm/s"),
			Seconds, Jumps, Stats.Fatigue.Current, Stats.Fatigue.Base, RunSpeedCm);
	}
}

void AMwWalkPawn::TickGrowth(float DeltaSeconds, UCharacterMovementComponent* MoveComp)
{
	UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance());
	UMwWorldState* State = Instance ? Instance->GetSubsystem<UMwWorldState>() : nullptr;
	if (!State || !Instance->Content.IsValid() || MoveComp->MovementMode == MOVE_None)
	{
		bJumpedSinceTick = false;
		return;
	}
	const FMwContent& Content = *Instance->Content;

	// mw.run: forward and Shift held, the jumps spread over the run.
	if (ScriptRunSeconds > 0.f)
	{
		AddMovementInput(FRotator(0.0, GetControlRotation().Yaw, 0.0).Vector(), 1.f);
		const float Elapsed = ScriptRunTotal - ScriptRunSeconds;
		if (ScriptJumpsLeft > 0 && MoveComp->IsMovingOnGround()
			&& Elapsed >= ScriptRunTotal * (ScriptJumpsTotal - ScriptJumpsLeft + 1) / (ScriptJumpsTotal + 1))
		{
			Jump();
			--ScriptJumpsLeft;
		}
		ScriptRunSeconds -= DeltaSeconds;
		if (ScriptRunSeconds <= 0.f)
		{
			bShiftHeld = false;
			const FMwActorStats& Stats = State->PlayerStats(&Content);
			const FMwLevelProgress& Progress = State->PlayerProgress();
			UE_LOG(LogMw, Display, TEXT("run: done, fatigue %.1f -> %.1f/%.1f, athletics %d progress %.3f (start %.3f), acrobatics %d progress %.3f (start %.3f), run speed %.1f cm/s, jumps %d, moved %.0f cm, mode %d, move input ignored %d, counters %.2f"),
				ScriptFatigueStart, Stats.Fatigue.Current, Stats.Fatigue.Base,
				Stats.Skills[8].Base, Progress.SkillProgress[8], ScriptAthleticsStart,
				Stats.Skills[20].Base, Progress.SkillProgress[20], ScriptAcrobaticsStart,
				RunSpeedCm, ScriptJumpsTotal - ScriptJumpsLeft, FVector::Dist2D(GetActorLocation(), ScriptRunFrom),
				static_cast<int32>(MoveComp->MovementMode), IsMoveInputIgnored() ? 1 : 0, State->PlayerMoveCounters().SecondsRunning);
		}
	}

	FMwActorStats& Stats = State->MutablePlayerStats(&Content);
	const FMwEsmClass* Class = Content.Classes.Find(State->Player().Class.ToLower());
	const double Weight = State->TotalWeight(Content);
	if (Class)
	{
		FMwMoveSample Sample;
		Sample.Dt = DeltaSeconds;
		Sample.bMoving = MoveComp->Velocity.Size2D() > 1.0;
		Sample.bRunning = bShiftHeld;
		Sample.bSwimming = MoveComp->MovementMode == MOVE_Swimming;
		Sample.bJumped = bJumpedSinceTick;
		const FMwGrowthEvents Events = MwGrowth::TickPlayer(Content, *Class, Sample, Weight, Stats,
			State->PlayerProgress(), State->PlayerMoveCounters());
		UMwUiSubsystem* Ui = Instance->GetSubsystem<UMwUiSubsystem>();
		for (const int32 Skill : Events.SkillsRaised)
		{
			const FString Message = MwGrowth::SkillRaisedMessage(Content, Skill, Stats.Skills[Skill].Base, false);
			UE_LOG(LogMw, Display, TEXT("growth: %s"), *Message);
			if (Ui)
			{
				Ui->ShowMessage(Message);
			}
		}
		if (Events.bLevelUpReady)
		{
			const FString Message = MwGrowth::LevelUpReadyMessage(Content);
			UE_LOG(LogMw, Display, TEXT("growth: %s"), *Message);
			if (Ui)
			{
				Ui->ShowMessage(Message);
			}
		}
	}
	bJumpedSinceTick = false;

	// The speeds of npc.cpp getSpeed and getJump from the stats of now; an overloaded player does not move.
	const MwWalkRules::PlayerResultsCm R = MwWalkRules::DefaultPlayerCm(MwGrowth::WalkGmsts(Content),
		MwGrowth::PlayerInputs(Content, Stats, Weight));
	const bool bOverloaded = MwGrowth::Overloaded(Content, Stats, Weight);
	WalkSpeedCm = bOverloaded ? 0.0 : R.WalkSpeed;
	RunSpeedCm = bOverloaded ? 0.0 : R.RunSpeed;
	SwimWalkSpeedCm = bOverloaded ? 0.0 : R.SwimWalkSpeed;
	SwimRunSpeedCm = bOverloaded ? 0.0 : R.SwimRunSpeed;
	JumpVelocityCm = bOverloaded ? 0.0 : R.JumpVelocity;
	MoveComp->AirControl = static_cast<float>(R.AirControlFactor);
}

void AMwWalkPawn::SetupPlayerInputComponent(UInputComponent* Input)
{
	Super::SetupPlayerInputComponent(Input);
	MoveAction = NewObject<UInputAction>(this);
	MoveAction->ValueType = EInputActionValueType::Axis2D;
	LookAction = NewObject<UInputAction>(this);
	LookAction->ValueType = EInputActionValueType::Axis2D;
	JumpAction = NewObject<UInputAction>(this);
	JumpAction->ValueType = EInputActionValueType::Boolean;
	SwimDownAction = NewObject<UInputAction>(this);
	SwimDownAction->ValueType = EInputActionValueType::Boolean;
	ActivateAction = NewObject<UInputAction>(this);
	ActivateAction->ValueType = EInputActionValueType::Boolean;
	StrikeAction = NewObject<UInputAction>(this);
	StrikeAction->ValueType = EInputActionValueType::Boolean;
	CellListAction = NewObject<UInputAction>(this);
	CellListAction->ValueType = EInputActionValueType::Boolean;
	InventoryAction = NewObject<UInputAction>(this);
	InventoryAction->ValueType = EInputActionValueType::Boolean;
	JournalAction = NewObject<UInputAction>(this);
	JournalAction->ValueType = EInputActionValueType::Boolean;
	RestAction = NewObject<UInputAction>(this);
	RestAction->ValueType = EInputActionValueType::Boolean;
	FlyAction = NewObject<UInputAction>(this);
	FlyAction->ValueType = EInputActionValueType::Boolean;
	SaveAction = NewObject<UInputAction>(this);
	SaveAction->ValueType = EInputActionValueType::Boolean;
	LoadAction = NewObject<UInputAction>(this);
	LoadAction->ValueType = EInputActionValueType::Boolean;
	MenuAction = NewObject<UInputAction>(this);
	MenuAction->ValueType = EInputActionValueType::Boolean;
	ShiftAction = NewObject<UInputAction>(this);
	ShiftAction->ValueType = EInputActionValueType::Boolean;

	Mapping = NewObject<UInputMappingContext>(this);
	MapWalkMove(Mapping, MoveAction, EKeys::W, 0, false);
	MapWalkMove(Mapping, MoveAction, EKeys::S, 0, true);
	MapWalkMove(Mapping, MoveAction, EKeys::D, 1, false);
	MapWalkMove(Mapping, MoveAction, EKeys::A, 1, true);
	FEnhancedActionKeyMapping& Mouse = Mapping->MapKey(LookAction, EKeys::Mouse2D);
	UInputModifierNegate* InvertY = NewObject<UInputModifierNegate>(Mapping);
	InvertY->bX = false;
	InvertY->bZ = false;
	Mouse.Modifiers.Add(InvertY);
	// Runtime step 22, decision 1 of the spec: Space activates and E jumps, as the original does. The jump keeps
	// everything the Space key used to do, swimming up included.
	Mapping->MapKey(JumpAction, EKeys::E);
	Mapping->MapKey(SwimDownAction, EKeys::C);
	Mapping->MapKey(ActivateAction, EKeys::SpaceBar);
	// -MWCombatPilot (opt-in): the left mouse button strikes; without the flag the key is not mapped at all.
	if (CombatPilotEnabled())
	{
		Mapping->MapKey(StrikeAction, EKeys::LeftMouseButton);
	}
	Mapping->MapKey(CellListAction, EKeys::F2);
	Mapping->MapKey(InventoryAction, EKeys::Tab);
	// The journal book of apps/gui/journalwindow.cpp, bound to J as in the original (runtime step 27).
	Mapping->MapKey(JournalAction, EKeys::J);
	// T: the rest and wait window of the original (runtime step 42, mwgui_waitdialog.cpp).
	Mapping->MapKey(RestAction, EKeys::T);
	Mapping->MapKey(FlyAction, EKeys::F);
	// The quick save and the quick load of spec 6.5: F5 and F9, as in Morrowind.
	Mapping->MapKey(SaveAction, EKeys::F5);
	Mapping->MapKey(LoadAction, EKeys::F9);
	// Esc opens the main menu of spec 6.4 when no window of the interface is open (UI/MwMainMenu.h).
	Mapping->MapKey(MenuAction, EKeys::Escape);
	Mapping->MapKey(ShiftAction, EKeys::LeftShift);
	Mapping->MapKey(ShiftAction, EKeys::RightShift);

	UEnhancedInputComponent* Enhanced = CastChecked<UEnhancedInputComponent>(Input);
	Enhanced->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AMwWalkPawn::Move);
	Enhanced->BindAction(LookAction, ETriggerEvent::Triggered, this, &AMwWalkPawn::Look);
	Enhanced->BindAction(JumpAction, ETriggerEvent::Started, this, &AMwWalkPawn::JumpInput);
	// Held keys swim up and down every frame; a jump is one press.
	Enhanced->BindAction(JumpAction, ETriggerEvent::Triggered, this, &AMwWalkPawn::SwimUpInput);
	Enhanced->BindAction(SwimDownAction, ETriggerEvent::Triggered, this, &AMwWalkPawn::SwimDownInput);
	Enhanced->BindAction(ActivateAction, ETriggerEvent::Started, this, &AMwWalkPawn::Activate);
	Enhanced->BindAction(StrikeAction, ETriggerEvent::Started, this, &AMwWalkPawn::StrikeInput);
	Enhanced->BindAction(CellListAction, ETriggerEvent::Started, this, &AMwWalkPawn::ToggleCellList);
	Enhanced->BindAction(InventoryAction, ETriggerEvent::Started, this, &AMwWalkPawn::ToggleInventory);
	Enhanced->BindAction(JournalAction, ETriggerEvent::Started, this, &AMwWalkPawn::ToggleJournal);
	Enhanced->BindAction(RestAction, ETriggerEvent::Started, this, &AMwWalkPawn::OpenRest);
	Enhanced->BindAction(FlyAction, ETriggerEvent::Started, this, &AMwWalkPawn::RequestFly);
	Enhanced->BindAction(SaveAction, ETriggerEvent::Started, this, &AMwWalkPawn::QuickSave);
	Enhanced->BindAction(LoadAction, ETriggerEvent::Started, this, &AMwWalkPawn::QuickLoad);
	Enhanced->BindAction(MenuAction, ETriggerEvent::Started, this, &AMwWalkPawn::OpenMenu);
	Enhanced->BindAction(ShiftAction, ETriggerEvent::Started, this, &AMwWalkPawn::ShiftStarted);
	Enhanced->BindAction(ShiftAction, ETriggerEvent::Completed, this, &AMwWalkPawn::ShiftCompleted);
}

void AMwWalkPawn::Move(const FInputActionValue& Value)
{
	// A window of the interface holds the input: the pawn stands (UI/MwUiSubsystem).
	if (MwUiBlocksGameInput(GetWorld()) || ScriptControlsLocked())
	{
		return;
	}
	const FVector2D V = Value.Get<FVector2D>();
	// -MWDoorHold: the frame of the last forward Move action, for diagonal movement and repeat safety.
	if (DoorHoldEnabled())
	{
		DoorHoldMoveFrame = V.X > 0.5 ? GFrameCounter : 0;
	}
	FRotator Rot = GetControlRotation();
	// Swimming and flying go where the camera looks, up and down too, as in the original; walking stays on the ground.
	const UCharacterMovementComponent* MoveComp = GetCharacterMovement();
	const FVector Forward = MoveComp && (MoveComp->MovementMode == MOVE_Swimming || MoveComp->MovementMode == MOVE_Flying) ? Rot.Vector() : FRotator(0.0, Rot.Yaw, 0.0).Vector();
	Rot.Pitch = 0;
	const FVector Right = FRotationMatrix(Rot).GetScaledAxis(EAxis::Y);
	AddMovementInput(Forward, V.X);
	AddMovementInput(Right, V.Y);
}

void AMwWalkPawn::Look(const FInputActionValue& Value)
{
	if (MwUiBlocksGameInput(GetWorld()) || ScriptControlsLocked())
	{
		return;
	}
	const FVector2D V = Value.Get<FVector2D>();
	AddControllerYawInput(V.X);
	AddControllerPitchInput(V.Y);
}

void AMwWalkPawn::JumpInput()
{
	if (MwUiBlocksGameInput(GetWorld()) || ScriptControlsLocked())
	{
		return;
	}
	Jump();
}

void AMwWalkPawn::PawnClientRestart()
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

void AMwWalkPawn::SwimUpInput()
{
	if (MwUiBlocksGameInput(GetWorld()) || ScriptControlsLocked())
	{
		return;
	}
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		if (MoveComp->MovementMode == MOVE_Swimming || MoveComp->MovementMode == MOVE_Flying)
		{
			AddMovementInput(FVector::UpVector);
		}
	}
}

void AMwWalkPawn::SwimDownInput()
{
	if (MwUiBlocksGameInput(GetWorld()) || ScriptControlsLocked())
	{
		return;
	}
	if (UCharacterMovementComponent* MoveComp = GetCharacterMovement())
	{
		if (MoveComp->MovementMode == MOVE_Swimming || MoveComp->MovementMode == MOVE_Flying)
		{
			AddMovementInput(FVector::DownVector);
		}
	}
}

void AMwWalkPawn::Activate()
{
	// A cinematic lock ignores Space as well: no activation, and no latch or hold reset either.
	if (ScriptControlsLocked())
	{
		return;
	}
	// Space cancels any in-flight auto hold; while W is down the latch keeps a new one from starting.
	if (DoorHoldEnabled())
	{
		bDoorHoldLatched = true;
		ClearDoorHold();
	}
	// Space activates what the pawn looks at: an item, a container, an activator, a door (Game/MwActivate.h).
	FString Message;
	MwActivate(GetWorld(), DoorState.Target, Message);
	if (!Message.IsEmpty())
	{
		if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(GetWorld()))
		{
			Ui->ShowMessage(Message);
		}
	}
}

void AMwWalkPawn::StrikeInput()
{
	// -MWCombatPilot only, and never while a window of the interface holds the input or a cinematic lock is set.
	if (!CombatPilotEnabled() || MwUiBlocksGameInput(GetWorld()) || ScriptControlsLocked())
	{
		return;
	}
	APlayerController* PC = Cast<APlayerController>(Controller);
	const AMwGameMode* Mode = GetWorld()->GetAuthGameMode<AMwGameMode>();
	if (!PC || !Mode || !Mode->IsSceneReady())
	{
		return;
	}
	const double Now = FPlatformTime::Seconds();
	if (CombatStrikeLast >= 0.0 && Now - CombatStrikeLast < CombatStrikeCooldownSeconds)
	{
		return;
	}
	UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance());
	UMwWorldState* State = Instance ? Instance->GetSubsystem<UMwWorldState>() : nullptr;
	if (!State || !Instance->Content.IsValid())
	{
		return;
	}
	const FMwContent& Content = *Instance->Content;

	/* Runtime step 45: the right-hand weapon decides the damage of the strike. The unarmed default stays the
	   modest prototype number; an owned WEAP of the melee types 0..8 (ShortBladeOneHand..AxeTwoHand) uses the
	   midpoint of its chop pair, at least 1, as the deterministic prototype. A non-melee weapon has no ranged
	   attack in the prototype: the strike says so and the cooldown still applies. */
	float StrikeDamage = CombatStrikeDamage;
	FString WeaponName = TEXT("unarmed");
	// The id kept in the per-ref record as the runtime half of OpenMW HitOnMe: the equipped weapon's id,
	// empty for an unarmed hit and for a hit whose item has no valid WEAP record.
	FString WeaponId;
	const FString EquippedId = State->EquippedPlayerItem(MwEquipment::SlotCarriedRight);
	if (!EquippedId.IsEmpty())
	{
		if (const FMwEsmItem* Item = Content.Items.Find(EquippedId.ToLower()))
		{
			if (Item->Record == TEXT("WEAP"))
			{
				if (Item->Type >= 0 && Item->Type <= 8)
				{
					StrikeDamage = FMath::Max(1.f, static_cast<float>((Item->ChopMin + Item->ChopMax) / 2));
					WeaponName = Item->Name.IsEmpty() ? EquippedId : Item->Name;
					WeaponId = EquippedId.ToLower();
				}
				else
				{
					CombatStrikeLast = Now;
					UE_LOG(LogMw, Display, TEXT("combat strike: %s is not a melee weapon, ranged attacks are unavailable"),
						*EquippedId);
					if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(GetWorld()))
					{
						Ui->ShowMessage(TEXT("Ranged attacks are unavailable."));
					}
					return;
				}
			}
		}
	}

	/* A fresh look trace from the same viewpoint and direction as the MwTraceActivatable of Tick, so occluders
	   are honored: the strike reaches only to the collider bounds within 180 cm of the view. */
	const FVector From = Camera->GetComponentLocation();
	const FVector Dir = GetControlRotation().Vector();
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(MwCombatStrike), false, this);
	if (!GetWorld()->LineTraceSingleByChannel(Hit, From, From + Dir * CombatStrikeRangeCm, ECC_Visibility, Params))
	{
		return;
	}
	UMwActorColliderComponent* Actor = Cast<UMwActorColliderComponent>(Hit.GetComponent());
	if (!Actor)
	{
		return;
	}
	float Health = 0.f;
	bool bKilled = false;
	if (!State->ApplyActorCombatDamage(Content, Actor->CellKey, Actor->RefNum, Actor->BaseId,
		StrikeDamage, Health, bKilled, WeaponId))
	{
		return;
	}
	if (bKilled)
	{
		// A corpse stops blocking the pawn: the same ECC_Pawn response AddActorCollider gives a dead reference.
		Actor->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	}
	CombatStrikeLast = Now;
	UE_LOG(LogMw, Display, TEXT("combat strike: %s weapon=%s damage=%.1f health=%.1f killed=%d"),
		*Actor->BaseId, *WeaponName, StrikeDamage, Health, bKilled ? 1 : 0);
	if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(GetWorld()))
	{
		Ui->ShowMessage(FString::Printf(TEXT("You strike %s for %d points."), *Actor->BaseId,
			static_cast<int32>(StrikeDamage)));
	}
}

void AMwWalkPawn::ToggleInventory()
{
	// While a window is open the game gets no input, so Tab only opens the inventory; Esc closes it.
	if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(GetWorld()))
	{
		Ui->ToggleInventory();
	}
}

void AMwWalkPawn::ToggleJournal()
{
	if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(GetWorld()))
	{
		Ui->ToggleJournal();
	}
}

void AMwWalkPawn::OpenRest()
{
	if (MwUiBlocksGameInput(GetWorld()))
	{
		return;
	}
	if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(GetWorld()))
	{
		Ui->OpenRestWindow(false);
	}
}

void AMwWalkPawn::ToggleCellList()
{
	const AMwGameMode* Mode = GetWorld()->GetAuthGameMode<AMwGameMode>();
	if (Mode && Mode->HasScene())
	{
		SMwCellList::Open(Cast<APlayerController>(Controller), Mode->GetScene().Index);
	}
}

bool AMwWalkPawn::MwFellThrough(double LastStableZ, double Z)
{
	return Z < LastStableZ - 20000.0;
}

void AMwWalkPawn::QuickSave()
{
	// A window of the interface holds the input, so the key only reaches the pawn when no window is open; the
	// check of spec 6.3 is made again when the frame ends (World/MwWorldSubsystem.cpp).
	if (MwUiBlocksGameInput(GetWorld()))
	{
		return;
	}
	UMwWorldSubsystem* Loader = GetWorld()->GetSubsystem<UMwWorldSubsystem>();
	if (Loader == nullptr)
	{
		return;
	}
	Loader->QueueSave(TEXT("quicksave"));
}

void AMwWalkPawn::QuickLoad()
{
	if (MwUiBlocksGameInput(GetWorld()))
	{
		return;
	}
	FString Message;
	if (!MwSaveGame::LoadSlot(GetWorld(), TEXT("quicksave"), Message))
	{
		UE_LOG(LogMw, Warning, TEXT("F9: %s"), *Message);
	}
	if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(GetWorld()))
	{
		Ui->ShowMessage(Message);
	}
}

void AMwWalkPawn::OpenMenu()
{
	// The keyboard is with a window when one is open, so this is reached only from the game itself: Esc in an open
	 // window closes it (UI/MwUiWindow.cpp), Esc in the menu is its Return button.
	if (MwUiBlocksGameInput(GetWorld()))
	{
		return;
	}
	/* Runtime step 40, spec 4 and Review Focus 5: Esc on the start screen does nothing. The screen is a layer, not
	 a window, so the stack is empty and the pawn would otherwise open the menu of step 39 over a world that has no
	 cells and no player. */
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

void AMwWalkPawn::RequestFly()
{
	if (AMwGameMode* Mode = GetWorld()->GetAuthGameMode<AMwGameMode>())
	{
		Mode->SetFlying(true);
	}
}

void AMwWalkPawn::ShiftStarted()
{
	bShiftHeld = true;
}

void AMwWalkPawn::ShiftCompleted()
{
	bShiftHeld = false;
}

void AMwWalkPawn::SetWaterLevelZ(TOptional<double> Z)
{
	WaterLevelZ = Z;
}

void AMwWalkPawn::ResetMovementAfterTravel()
{
	// A same-map teleport keeps this pawn. The old floor is no longer a valid recovery position.
	LastStableLocation = GetActorLocation();
	bStepLocationSet = false;
	DoorHoldDoor.Reset();
	DoorHoldContactFrame = 0;
	DoorHoldMoveFrame = 0;
	if (DoorHoldEnabled())
	{
		ClearDoorHold();
	}
	if (UCharacterMovementComponent* Move = GetCharacterMovement())
	{
		Move->StopMovementImmediately();
		// A levitating player keeps flying across the travel instead of falling to the new floor.
		const UMwWorldState* State = UMwWorldState::Get(GetWorld());
		if (State && State->PlayerLevitationMagnitude() > 0.0f)
		{
			Move->SetMovementMode(MOVE_Flying);
			return;
		}
		Move->SetMovementMode(MOVE_Falling);
	}
}

bool AMwWalkPawn::GroundAfterDoorArrival()
{
	UCharacterMovementComponent* Move = GetCharacterMovement();
	if (!Move)
	{
		return false;
	}
	Move->StopMovementImmediately();
	// A levitating player keeps flying across the door arrival; no grounding is applied, so false.
	const UMwWorldState* State = UMwWorldState::Get(GetWorld());
	if (State && State->PlayerLevitationMagnitude() > 0.0f)
	{
		Move->SetMovementMode(MOVE_Flying);
		return false;
	}
	Move->SetMovementMode(MOVE_Falling);
	const FVector Start = GetActorLocation();
	const float Radius = GetCapsuleComponent()->GetScaledCapsuleRadius();
	// The restored collision is queried with a world-down sweep of 200 cm at the actual capsule radius.
	FFindFloorResult Floor;
	Move->ComputeFloorDist(Start, 200.0f, 200.0f, Floor, Radius);
	if (!Floor.IsWalkableFloor() || Floor.HitResult.bStartPenetrating)
	{
		return false;
	}
	const double Gap = Floor.GetDistanceToFloor();
	if (!FMath::IsFinite(Gap) || Gap < 0.0)
	{
		return false;
	}
	// The correction must not shift the pawn into swimming water (MwWalkRules, the actual capsule height).
	const double NewZ = Start.Z - (Gap - 2.15);
	if (WaterLevelZ.IsSet() && MwWalkRules::StartsSwimming(NewZ, WaterLevelZ.GetValue(), CapsuleHalfHeightCm))
	{
		return false;
	}
	// Move the capsule vertically, preserving XY, with a sweep; the result is checked with a fresh FindFloor.
	FHitResult Hit;
	SetActorLocation(FVector(Start.X, Start.Y, NewZ), true, &Hit, ETeleportType::TeleportPhysics);
	FFindFloorResult Fresh;
	Move->FindFloor(GetActorLocation(), Fresh, false);
	if (!Fresh.IsWalkableFloor() || Fresh.HitResult.bStartPenetrating)
	{
		// Rejected: the destination position stays unchanged.
		SetActorLocation(Start, false, nullptr, ETeleportType::TeleportPhysics);
		return false;
	}
	Move->SetMovementMode(MOVE_Walking);
	LastStableLocation = GetActorLocation();
	bStepLocationSet = false;
	return true;
}

double AMwWalkPawn::EyeAboveCentreCm()
{
	const MwWalkRules::PlayerResultsCm R = MwWalkRules::DefaultPlayerCm(MwWalkRules::Gmsts{}, MwWalkRules::PlayerInputs{});
	return R.EyeHeight - R.CapsuleHalfHeight;
}

double AMwWalkPawn::CapsuleHalfHeightCmDefault()
{
	return MwWalkRules::DefaultPlayerCm(MwWalkRules::Gmsts{}, MwWalkRules::PlayerInputs{}).CapsuleHalfHeight;
}
