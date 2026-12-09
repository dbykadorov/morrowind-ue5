/* MwUiSubsystem.cpp */
#include "UI/MwUiSubsystem.h"
#include "MwLog.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "UnrealClient.h"
#include "Framework/Application/SlateApplication.h"
#include "Game/MwGameInstance.h"
#include "Data/MwTooltip.h"
#include "UI/MwStatsWindow.h"
#include "World/MwWorldState.h"
#include "GameFramework/PlayerController.h"
#include "UI/MwUiHud.h"
#include "UI/MwUiItemWindows.h"
#include "UI/MwUiScale.h"
#include "UI/MwUiTheme.h"
#include "UI/MwUiWindow.h"
#include "UI/MwMainMenu.h"
#include "UI/MwStartScreen.h"
#include "UI/MwUiWidgets.h"
#include "UI/SMwText.h"
#include "Engine/Texture2D.h"
#include "RenderingThread.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"

// True when a window of the interface holds the input: the pawns take no move or look input then.
bool MwUiBlocksGameInput(const UWorld* World);

/* Shows or hides the software cursor of the interface (UI/MwUiWidgets.h, SMwCursor).

   SelfHitTestInvisible and never Visible: the widget sits in a slot of the layer that fills the whole screen, so a
   Visible cursor is a hit testable box over every window of the stack and takes the clicks of the player before
   they reach a button. Slate then sets the keyboard focus to the leaf-most focusable widget of the path it did hit
   - the game viewport - and the window loses the keyboard too, which is why Esc stopped answering as well (runtime
   step 23 portion 5, the dialogue window of the owner's play run). SMwCursor::Construct already asks for that
   visibility; this only keeps the callers of SetVisibility from writing over it. */
void MwUiShowCursor(const TSharedPtr<SMwCursor>& Cursor, bool bShown)
{
	if (Cursor.IsValid())
	{
		Cursor->SetVisibility(bShown ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed);
	}
}

void FMwUiStack::Push(const TSharedPtr<SMwWindow>& Window, bool bModal)
{
	Entries.Add(FMwUiEntry{Window, bModal});
}

bool FMwUiStack::Remove(const TSharedPtr<SMwWindow>& Window)
{
	const int32 At = Entries.IndexOfByPredicate([&Window](const FMwUiEntry& E) { return E.Window == Window; });
	if (At == INDEX_NONE)
	{
		return false;
	}
	Entries.RemoveAt(At);
	return true;
}

bool FMwUiStack::CloseTop()
{
	if (Entries.IsEmpty())
	{
		return false;
	}
	Entries.RemoveAt(Entries.Num() - 1);
	return true;
}

TSharedPtr<SMwWindow> FMwUiStack::Top() const
{
	return Entries.IsEmpty() ? nullptr : Entries.Last().Window;
}

bool FMwUiStack::TopIsModal() const
{
	return !Entries.IsEmpty() && Entries.Last().bModal;
}

bool FMwUiStack::BlocksInputOf(const TSharedPtr<SMwWindow>& Window) const
{
	int32 At = INDEX_NONE;
	for (int32 I = 0; I < Entries.Num(); ++I)
	{
		if (Entries[I].Window == Window)
		{
			At = I;
			break;
		}
	}
	if (At == INDEX_NONE)
	{
		return true;
	}
	// Every window above this one keeps it from the input when it is modal.
	for (int32 I = At + 1; I < Entries.Num(); ++I)
	{
		if (Entries[I].bModal)
		{
			return true;
		}
	}
	return false;
}

UMwUiSubsystem* UMwUiSubsystem::Get(const UWorld* World)
{
	const UGameInstance* Instance = World ? World->GetGameInstance() : nullptr;
	return Instance ? Instance->GetSubsystem<UMwUiSubsystem>() : nullptr;
}



bool MwUiBlocksGameInput(const UWorld* World)
{
	const UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
	return Ui && Ui->BlocksGameInput();
}

void UMwUiSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	CleanupHandle = FWorldDelegates::OnWorldCleanup.AddUObject(this, &UMwUiSubsystem::OnWorldCleanup);
}

void UMwUiSubsystem::Deinitialize()
{
	FWorldDelegates::OnWorldCleanup.Remove(CleanupHandle);
	CleanupHandle.Reset();
	Stack.Clear();
	Holders.Reset();
	CursorWidget.Reset();
	WindowLayer.Reset();
	if (Root.IsValid() && Viewport.IsValid())
	{
		Viewport->RemoveViewportWidgetContent(Root.ToSharedRef());
	}
	Root.Reset();
	Viewport.Reset();
	ThemePtr.Reset();
	Super::Deinitialize();
}

void UMwUiSubsystem::OnWorldCleanup(UWorld* World, bool, bool)
{
	if (World && World == GetWorld())
	{
		// A travel takes its windows with it, as the F2 list used to.
		CloseAll();
	}
}

FMwUiTheme& UMwUiSubsystem::Theme()
{
	if (!ThemePtr.IsValid())
	{
		ThemePtr = MakeShared<FMwUiTheme>();
		UMwGameInstance* Instance = GetGameInstance() ? Cast<UMwGameInstance>(GetGameInstance()) : nullptr;
		FString Error;
		if (Instance && ThemePtr->Load(Instance->DataFiles, Instance->EnvironmentSettings, Error))
		{
			bTheme = true;
		}
		else
		{
			UE_LOG(LogMw, Warning, TEXT("ui: %s"), *Error);
		}
	}
	return *ThemePtr;
}

TSharedPtr<FMwUiTheme> UMwUiSubsystem::ThemeShared()
{
	Theme();
	return ThemePtr;
}

bool UMwUiSubsystem::EnsureRoot()
{
	if (Root.IsValid())
	{
		return true;
	}
	UWorld* World = GetWorld();
	UGameViewportClient* VC = World ? World->GetGameViewport() : nullptr;
	if (!VC)
	{
		return false;
	}
	Theme();
	const TSharedRef<SMwCursor> Cursor = SNew(SMwCursor).Theme(ThemePtr);
	CursorWidget = Cursor;
	const TSharedRef<SMwHudLayer> HudLayer = SNew(SMwHudLayer).Theme(ThemePtr);
	Hud = HudLayer;
	// Runtime step 41: the bars read the stats of the player from the world state (current over maximum).
	HudLayer->SetBarSource([this](float& Health, float& Magicka, float& Fatigue)
	{
		UMwGameInstance* Instance = GetGameInstance() ? Cast<UMwGameInstance>(GetGameInstance()) : nullptr;
		UMwWorldState* State = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMwWorldState>() : nullptr;
		if (Instance == nullptr || State == nullptr || !Instance->Content.IsValid())
		{
			return false;
		}
		const FMwActorStats& Stats = State->PlayerStats(Instance->Content.Get());
		auto Fraction = [](const FMwDynamicStat& Stat)
		{
			return Stat.Base > 0.0f ? FMath::Clamp(Stat.Current / Stat.Base, 0.0f, 1.0f) : 0.0f;
		};
		Health = Fraction(Stats.Health);
		Magicka = Fraction(Stats.Magicka);
		Fatigue = Fraction(Stats.Fatigue);
		return true;
	});
	const TSharedRef<SDPIScaler> Scaler = SNew(SDPIScaler)
		.DPIScale(TAttribute<float>::CreateLambda([this]() { return Scale(); }))
		[
			SNew(SOverlay)
			// The HUD is under the windows: an open window covers the crosshair, as in the game.
			+ SOverlay::Slot()
			[
				HudLayer
			]
			// The start screen of step 40 sits over the HUD and under the windows: it hides the crosshair, and the
			// dialog a button opens is drawn on top of it.
			+ SOverlay::Slot()
			[
				SAssignNew(StartLayer, SOverlay)
			]
			+ SOverlay::Slot()
			[
				SAssignNew(WindowLayer, SOverlay)
			]
			+ SOverlay::Slot()
			[
				Cursor
			]
			// The loading screen is over everything, the cursor included.
			+ SOverlay::Slot()
			[
				SAssignNew(LoadingLayer, SOverlay)
			]
		];
	Root = Scaler;
	Viewport = VC;
	// The same layer the F2 window used (Game/MwCellListWidget.cpp): over the game, under nothing of ours.
	VC->AddViewportWidgetContent(Scaler, 100);
	UE_LOG(LogMw, Display, TEXT("ui layer on the viewport, scale %.3f"), Scale());
	return true;
}

float UMwUiSubsystem::Scale() const
{
	return MwUiScaleForWorld(GetWorld());
}

/* -------------------------------------------------- the start screen of runtime step 40 */

bool UMwUiSubsystem::OpenStartScreen()
{
	if (IsStartScreenOpen())
	{
		return true;
	}
	if (!EnsureRoot() || !ThemePtr.IsValid() || !StartLayer.IsValid())
	{
		UE_LOG(LogMw, Warning, TEXT("start screen: no viewport or no theme to open the screen on"));
		return false;
	}
	UMwGameInstance* Instance = GetGameInstance() ? Cast<UMwGameInstance>(GetGameInstance()) : nullptr;
	/* The same prewarm as the main menu of step 39: a button is either a texture of the game or a text button from
	 the first frame, and never a button that changes its look half a second later. */
	for (const MwStart::FStartButtonDef& Def : MwStart::Buttons())
	{
		if (!Def.Texture.IsEmpty())
		{
			ThemePtr->Image(Def.Texture);
		}
	}
	FlushRenderingCommands();
	FString SplashName;
	UTexture2D* Splash = (Instance && Instance->DataFiles.IsValid())
		? MwPickSplash(*Instance->DataFiles, SplashName) : nullptr;
	const TSharedRef<SMwStartScreen> Screen = SNew(SMwStartScreen)
		.Theme(ThemePtr).Splash(Splash).SplashName(SplashName).World(GetWorld());
	StartScreen = Screen;
	StartLayer->AddSlot()[ Screen ];
	if (Instance != nullptr)
	{
		Instance->BeginStartScreen();
	}
	ApplyInputMode();
	UE_LOG(LogMw, Display, TEXT("ui: start screen, splash %s, %d button(s)"),
		SplashName.IsEmpty() ? TEXT("none") : *SplashName, Screen->ButtonCount());
	return true;
}

void UMwUiSubsystem::CloseStartScreen()
{
	if (!StartScreen.IsValid())
	{
		return;
	}
	if (StartLayer.IsValid())
	{
		StartLayer->RemoveSlot(StartScreen.ToSharedRef());
	}
	StartScreen.Reset();
	ApplyInputMode();
	UE_LOG(LogMw, Display, TEXT("ui: start screen off"));
}

void UMwUiSubsystem::ShowMessage(const FString& Text)
{
	if (!EnsureRoot() || !Hud.IsValid())
	{
		return;
	}
	if (StartScreen.IsValid())
	{
		/* Runtime step 40: the messages of the HUD are drawn under the start screen, so a message given while the
		 screen is up (a save that does not read, a load that did not start) is a box with OK over the screen. */
		ShowMessageBox(FText::FromString(Text), { TEXT("OK") }, [](int32) {});
		UE_LOG(LogMw, Display, TEXT("mw msg box over the start screen '%s'"), *Text);
		return;
	}
	Hud->AddMessage(Text);
	UE_LOG(LogMw, Display, TEXT("mw msg '%s'"), *Text);
}

void UMwUiSubsystem::SetLookLabel(const FString& Text, bool bOwned)
{
	if (!EnsureRoot() || !Hud.IsValid())
	{
		return;
	}
	Hud->SetLookLabel(Text, bOwned);
}

FString UMwUiSubsystem::LookLabel() const
{
	return Hud.IsValid() ? Hud->LookText() : FString();
}

void UMwUiSubsystem::SetDoorHoldProgress(float Fraction)
{
	if (!Hud.IsValid())
	{
		return;
	}
	Hud->SetDoorHoldProgress(Fraction);
}

float UMwUiSubsystem::DoorHoldProgress() const
{
	return Hud.IsValid() ? Hud->DoorHoldProgress() : 0.0f;
}

void UMwUiSubsystem::ShowLoading(const FString& Text)
{
	if (!EnsureRoot() || Loading.IsValid())
	{
		return;
	}
	UMwGameInstance* Instance = GetGameInstance() ? Cast<UMwGameInstance>(GetGameInstance()) : nullptr;
	FString SplashName;
	UTexture2D* Splash = (Instance && Instance->DataFiles.IsValid())
		? MwPickSplash(*Instance->DataFiles, SplashName) : nullptr;
	const TSharedRef<SMwLoadingScreen> Screen = SNew(SMwLoadingScreen)
		.Theme(ThemePtr).Splash(Splash).Text(FText::FromString(Text)).Progress(0.0f);
	Loading = Screen;
	if (LoadingLayer.IsValid())
	{
		LoadingLayer->AddSlot()[ Screen ];
	}
	UE_LOG(LogMw, Display, TEXT("ui: loading screen, splash %s"), SplashName.IsEmpty() ? TEXT("none") : *SplashName);
}

void UMwUiSubsystem::SetLoadingProgress(float Fraction)
{
	if (Loading.IsValid())
	{
		Loading->SetProgress(Fraction);
	}
}

void UMwUiSubsystem::HideLoading(bool bFinishDoorTiming)
{
	if (!Loading.IsValid())
	{
		return;
	}
	if (LoadingLayer.IsValid())
	{
		LoadingLayer->RemoveSlot(Loading.ToSharedRef());
	}
	Loading.Reset();
	UE_LOG(LogMw, Display, TEXT("ui: loading screen off"));
	// Runtime step 44: the end of a door transition.
	if (UMwGameInstance* DoorGame = Cast<UMwGameInstance>(GetGameInstance()); bFinishDoorTiming && DoorGame)
	{
		DoorGame->DoorTimingShown();
	}
}

TSharedPtr<SMwWindow> UMwUiSubsystem::ShowMessageBox(const FText& Text, const TArray<FString>& Buttons,
	const TFunction<void(int32)>& OnAnswer)
{
	if (!EnsureRoot() || !ThemePtr.IsValid() || Buttons.IsEmpty())
	{
		return nullptr;
	}
	// The box of the game: the text over the buttons, all inside MW_Window. The width is the one OpenMW's
	// MessageBox layouts use; the height follows the wrapped text.
	constexpr float BoxWidth = 420.0f;
	constexpr float TextWrap = BoxWidth - 2.0f * 8.0f;
	const TSharedRef<SMwText> Body = ThemePtr->MakeText(Text, ThemePtr->Text());
	Body->SetWrapWidth(TextWrap);
	// GetDesiredSize is the size the last layout pass cached, and no pass has run yet at this point: ask the
	// widget for its own layout, which is what the wrapped text needs.
	const float TextHeight = FMath::Max(16.0f, Body->GetTextDesiredSize().Y);

	const TSharedRef<TSharedPtr<SMwWindow>> Self = MakeShared<TSharedPtr<SMwWindow>>();
	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	MsgBoxNames = Buttons;
	MsgBoxAnswers.Empty();
	for (int32 I = 0; I < Buttons.Num(); ++I)
	{
		// The code of one button: the box closes and the caller of ShowMessageBox gets its answer. The console
		// presses the same code (AnswerMessageBox), which is how a run without a pointer confirms.
		TFunction<void()> Press = [this, Self, I, Buttons, OnAnswer]()
		{
			CloseWindow(*Self);
			UE_LOG(LogMw, Display, TEXT("mw.msgbox answer %d '%s'"), I, *Buttons[I]);
			if (OnAnswer)
			{
				OnAnswer(I);
			}
		};
		MsgBoxAnswers.Add(Press);
		Row->AddSlot().AutoWidth().Padding(0.0f, 0.0f, 6.0f, 0.0f)
		[
			SNew(SMwButton).Theme(ThemePtr).Text(FText::FromString(Buttons[I]))
			.OnClicked(FSimpleDelegate::CreateLambda(Press))
		];
	}

	const TSharedRef<SVerticalBox> Content = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[ Body ]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 12.0f, 0.0f, 0.0f)[ Row ];

	FMwUiWindowDesc Desc;
	Desc.Title = FText::FromString(TEXT(""));
	Desc.Content = Content;
	Desc.Size = FVector2D(BoxWidth, 28.0f + 8.0f + TextHeight + 12.0f + 24.0f + 8.0f);
	Desc.bModal = true;
	const TSharedPtr<SMwWindow> Window = OpenWindow(Desc);
	*Self = Window;
	MsgBoxPtr = Window;
	return Window;
}

/* The answer of the MessageBox that is open now, by the text of one of its buttons: the confirmations of spec
   6.4 - a new game, an exit, a deleted slot - have no Esc and a run of the acceptance has no pointer. */
bool UMwUiSubsystem::AnswerMessageBox(const FString& ButtonText)
{
	if (!MsgBoxPtr.IsValid() || MsgBoxAnswers.IsEmpty())
	{
		return false;
	}
	/* The console splits its arguments at spaces, so a button named New Game is asked as NewGame. */
	const FString Want = ButtonText.Replace(TEXT(" "), TEXT(""));
	int32 Index = -1;
	for (int32 I = 0; I < MsgBoxNames.Num(); ++I)
	{
		if (MsgBoxNames[I].Replace(TEXT(" "), TEXT("")).Equals(Want, ESearchCase::IgnoreCase))
		{
			Index = I;
			break;
		}
	}
	if (Index < 0 || Index >= MsgBoxAnswers.Num())
	{
		return false;
	}
	/* The answer closes the box, and closing it empties this very array: the code is copied out first, so
	 the call does not run through a TFunction that its own CloseWindow has destroyed. */
	const TFunction<void()> Press = MsgBoxAnswers[Index];
	MsgBoxPtr.Reset();
	MsgBoxNames.Empty();
	MsgBoxAnswers.Empty();
	Press();
	return true;
}

TSharedPtr<SMwWindow> UMwUiSubsystem::OpenWindow(const FMwUiWindowDesc& Desc)
{
	if (!EnsureRoot())
	{
		UE_LOG(LogMw, Warning, TEXT("ui: no viewport to open a window on"));
		return nullptr;
	}
	const TSharedPtr<TWeakPtr<SMwWindow>> Self = MakeShared<TWeakPtr<SMwWindow>>();
	const TSharedRef<SMwWindow> Window = SNew(SMwWindow)
		.Title(Desc.Title)
		.Content(Desc.Content.IsValid() ? Desc.Content.ToSharedRef() : StaticCastSharedRef<SWidget>(SNew(SBox)))
		.Theme(ThemePtr)
		.Size(Desc.Size)
		.bDraggable(Desc.bDraggable)
		.bFramed(Desc.bFramed)
		.OnEscape(FSimpleDelegate::CreateLambda([this, Self]()
		{
			CloseWindow(Self->Pin());
		}))
		.OnKey(Desc.OnKey);
	*Self = Window;

	Stack.Push(Window, Desc.bModal);
	SyncHolders();

	// The centre of the screen in the units of the interface, the window in the middle of it.
	FVector2D Centered = FVector2D::ZeroVector;
	if (Viewport.IsValid() && Viewport->Viewport)
	{
		const FIntPoint Size = Viewport->Viewport->GetSizeXY();
		const float S = FMath::Max(0.01f, Scale());
		Centered = FVector2D((Size.X / S - Desc.Size.X) * 0.5, (Size.Y / S - Desc.Size.Y) * 0.5);
	}
	Window->SetPosition(Desc.Position.Get(Centered));

	ApplyInputMode();
	SyncMenuPause();
	UE_LOG(LogMw, Display, TEXT("ui: window '%s' open, %d in the stack, scale %.3f"), *Desc.Title.ToString(),
		Stack.Count(), Scale());
	return Window;
}

void UMwUiSubsystem::CloseWindow(const TSharedPtr<SMwWindow>& Window)
{
	if (!Stack.Remove(Window))
	{
		return;
	}
	if (MsgBoxPtr == Window)
	{
		// Esc took the box away without an answer: it is no longer the one to answer.
		MsgBoxPtr.Reset();
		MsgBoxNames.Empty();
		MsgBoxAnswers.Empty();
	}
	if (const TSharedPtr<SBox>* Holder = Holders.Find(Window))
	{
		if (WindowLayer.IsValid())
		{
			WindowLayer->RemoveSlot(Holder->ToSharedRef());
		}
		Holders.Remove(Window);
	}
	// Runtime step 42: the window under a closed modal one takes input again (the dialogue under the training
	// window stayed hit-test invisible after Cancel, so Goodbye could not be clicked).
	SyncHolders();
	ApplyInputMode();
	SyncMenuPause();
	UE_LOG(LogMw, Display, TEXT("ui: window closed, %d left in the stack"), Stack.Count());
}

void UMwUiSubsystem::CloseTop()
{
	if (Stack.CloseTop())
	{
		// The top window is gone: its holder goes with it.
		SyncHolders();
		ApplyInputMode();
		SyncMenuPause();
	}
}

void UMwUiSubsystem::CloseAll()
{
	while (Stack.Count() > 0)
	{
		CloseWindow(Stack.Top());
	}
}

void UMwUiSubsystem::SyncHolders()
{
	if (!WindowLayer.IsValid())
	{
		return;
	}
	// Drop the holders of windows that are no longer in the stack (Esc closed them).
	for (auto It = Holders.CreateIterator(); It; ++It)
	{
		bool bStillOpen = false;
		for (const FMwUiEntry& Entry : Stack.EntriesRef())
		{
			if (Entry.Window == It->Key)
			{
				bStillOpen = true;
				break;
			}
		}
		if (!bStillOpen)
		{
			WindowLayer->RemoveSlot(It->Value.ToSharedRef());
			It.RemoveCurrent();
		}
	}
	// Add the missing ones, in the order of the stack: the last slot of an overlay is the top of the screen.
	for (const FMwUiEntry& Entry : Stack.EntriesRef())
	{
		if (!Entry.Window.IsValid() || Holders.Contains(Entry.Window))
		{
			continue;
		}
		const TSharedRef<SBox> Holder = SNew(SBox).HAlign(HAlign_Left).VAlign(VAlign_Top);
		Entry.Window->SetHolder(Holder);
		Holder->SetContent(Entry.Window.ToSharedRef());
		WindowLayer->AddSlot()[ Holder ];
		Holders.Add(Entry.Window, Holder);
	}
	// A window under a modal one is seen but takes no input.
	for (const FMwUiEntry& Entry : Stack.EntriesRef())
	{
		if (Entry.Window.IsValid())
		{
			Entry.Window->SetVisibility(Stack.BlocksInputOf(Entry.Window) ? EVisibility::HitTestInvisible
				: EVisibility::Visible);
		}
	}
	if (CursorWidget.IsValid())
	{
		MwUiShowCursor(CursorWidget, WantsPointer());
	}
}

void UMwUiSubsystem::ApplyInputMode()
{
	UWorld* World = GetWorld();
	APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	if (CursorWidget.IsValid())
	{
		MwUiShowCursor(CursorWidget, WantsPointer());
	}
	if (!PC || PC->IsActorBeingDestroyed() || (World && World->bIsTearingDown))
	{
		return;
	}
	if (Stack.Count() == 0 && StartScreen.IsValid())
	{
		/* Runtime step 40: the start screen is a layer, not a window of the stack, and its buttons are pressed with
		 the mouse - the pointer of the interface and the input of the interface, as for a window. */
		FInputModeUIOnly Mode;
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		Mode.SetWidgetToFocus(StartScreen->AsShared());
		PC->SetInputMode(Mode);
		PC->bShowMouseCursor = ThemePtr.IsValid() && !ThemePtr->Image(TEXT("tx_cursor"));
		PC->FlushPressedKeys();
		return;
	}
	if (Stack.Count() > 0)
	{
		const TSharedPtr<SMwWindow> Top = Stack.Top();
		FInputModeUIOnly Mode;
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		if (Top.IsValid())
		{
			Mode.SetWidgetToFocus(Top->AsShared());
		}
		PC->SetInputMode(Mode);
		// The pointer of the interface is tx_cursor, drawn by the layer; the hardware one is off.
		PC->bShowMouseCursor = ThemePtr.IsValid() && !ThemePtr->Image(TEXT("tx_cursor"));
		// Keys held when the window opened never get their release: the pawn must not go on walking.
		PC->FlushPressedKeys();
		if (FSlateApplication::IsInitialized() && Top.IsValid())
		{
			// The keyboard goes to the top window; a widget inside it takes it from there.
			FSlateApplication::Get().SetKeyboardFocus(Top->GetContent().IsValid()
				? Top->GetContent().ToSharedRef() : Top.ToSharedRef(), EFocusCause::SetDirectly);
		}
	}
	else
	{
		PC->SetInputMode(FInputModeGameOnly());
		PC->bShowMouseCursor = false;
		if (FSlateApplication::IsInitialized())
		{
			FSlateApplication::Get().SetAllUserFocusToGameViewport();
		}
	}
}

// ------------------------------------------------------------------ the windows of roadmap stage 3

bool UMwUiSubsystem::IsWindowOpen(const TSharedPtr<SMwWindow>& Window) const
{
	if (!Window.IsValid())
	{
		return false;
	}
	for (const FMwUiEntry& Entry : Stack.EntriesRef())
	{
		if (Entry.Window == Window)
		{
			return true;
		}
	}
	return false;
}

FMwUiItemWindows& UMwUiSubsystem::ItemWindows()
{
	if (!ItemWindowsPtr.IsValid())
	{
		ItemWindowsPtr = MakeShared<FMwUiItemWindows>(this);
	}
	return *ItemWindowsPtr;
}

bool UMwUiSubsystem::OpenInventory()
{
	// Runtime step 41: the stats window first, so the inventory takes its place beside it.
	if (!IsContainerOpen())
	{
		OpenStatsWindow();
	}
	return ItemWindows().OpenInventory();
}

bool UMwUiSubsystem::ToggleInventory()
{
	if (IsInventoryOpen())
	{
		CloseInventory();
		return false;
	}
	return OpenInventory();
}

void UMwUiSubsystem::CloseInventory()
{
	ItemWindows().CloseInventory();
	CloseStatsWindow();
}

bool UMwUiSubsystem::OpenStatsWindow()
{
	if (StatsWindow.IsValid())
	{
		return true;
	}
	UMwGameInstance* Instance = GetGameInstance() ? Cast<UMwGameInstance>(GetGameInstance()) : nullptr;
	UMwWorldState* State = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMwWorldState>() : nullptr;
	if (Instance == nullptr || State == nullptr || !Instance->Content.IsValid() || !EnsureRoot())
	{
		return false;
	}
	Theme();
	const FMwContent& Content = *Instance->Content;
	FMwUiWindowDesc Desc;
	Desc.Title = FText::FromString(MwTooltip::Resolve(TEXT("#{sStats}"), Content));
	Desc.Content = MwStatsWindow::Build(ThemePtr, Content, State->Player(), State->PlayerStats(&Content), State->PlayerProgress());
	Desc.Size = FVector2D(StatsWindowWidth, FMwUiItemWindows::WindowHeight);
	Desc.bModal = false;
	// The pair of the menu mode: the stats on the left, the inventory on the right (FMwUiItemWindows::InventoryPosition).
	UWorld* World = GetWorld();
	UGameViewportClient* GameViewport = World ? World->GetGameViewport() : nullptr;
	const FIntPoint Pixels = (GameViewport && GameViewport->Viewport) ? GameViewport->Viewport->GetSizeXY() : FIntPoint(1280, 720);
	const float UiScale = FMath::Max(0.01f, Scale());
	const FVector2D View(Pixels.X / UiScale, Pixels.Y / UiScale);
	Desc.Position = FVector2D(FMath::Max(8.0f, (View.X - (StatsWindowWidth + 12.0f + FMwUiItemWindows::WindowWidth)) * 0.5f),
		FMath::Max(8.0f, (View.Y - FMwUiItemWindows::WindowHeight) * 0.5f));
	StatsWindow = OpenWindow(Desc);
	return StatsWindow.IsValid();
}

void UMwUiSubsystem::CloseStatsWindow()
{
	if (StatsWindow.IsValid())
	{
		CloseWindow(StatsWindow);
	}
	StatsWindow.Reset();
}

bool UMwUiSubsystem::IsInventoryOpen() const
{
	return ItemWindowsPtr.IsValid() && ItemWindowsPtr->IsInventoryOpen();
}

bool UMwUiSubsystem::OpenContainer(const FString& CellKey, uint32 RefNum, const FString& BaseId)
{
	return ItemWindows().OpenContainer(CellKey, RefNum, BaseId);
}

bool UMwUiSubsystem::IsContainerOpen() const
{
	return ItemWindowsPtr.IsValid() && ItemWindowsPtr->IsContainerOpen();
}

void UMwUiSubsystem::CloseContainer()
{
	if (ItemWindowsPtr.IsValid())
	{
		ItemWindowsPtr->CloseContainer();
	}
}

TSharedPtr<SMwWindow> UMwUiSubsystem::InventoryWindowWidget() const
{
	return ItemWindowsPtr.IsValid() ? ItemWindowsPtr->InventoryWidget() : nullptr;
}

TSharedPtr<SMwWindow> UMwUiSubsystem::ContainerWindowWidget() const
{
	return ItemWindowsPtr.IsValid() ? ItemWindowsPtr->ContainerWidget() : nullptr;
}

// ------------------------------------------------------------------ the dialogue window of roadmap stage 4
// (UI/MwDialogueWindow.h, runtime step 23). The include sits here rather than at the top of the file so the
// window of step 23 is only an addition at the end of this one.
#include "UI/MwDialogueWindow.h"

bool UMwUiSubsystem::OpenDialogue(TSharedRef<IMwDialogueController> Controller)
{
	if (!EnsureRoot())
	{
		UE_LOG(LogMw, Warning, TEXT("mw dialogue: no viewport to open the window on"));
		return false;
	}
	if (IsDialogueOpen())
	{
		// One talk at a time: the window of the one that is open keeps its history.
		UE_LOG(LogMw, Warning, TEXT("mw dialogue: a conversation is already open"));
		return true;
	}
	DialoguePtr = MakeShared<FMwUiDialogueWindow>(this, MoveTemp(Controller));
	const bool bOpen = DialoguePtr->Open();
	if (!bOpen)
	{
		DialoguePtr.Reset();
	}
	return bOpen;
}

void UMwUiSubsystem::CloseDialogue()
{
	if (!DialoguePtr.IsValid())
	{
		return;
	}
	DialoguePtr->Close();
	DialoguePtr.Reset();
}

bool UMwUiSubsystem::IsDialogueOpen() const
{
	return DialoguePtr.IsValid() && DialoguePtr->IsOpen();
}

TSharedPtr<SMwWindow> UMwUiSubsystem::DialogueWindowWidget() const
{
	return DialoguePtr.IsValid() ? DialoguePtr->Widget() : nullptr;
}

// -------------------------------------------------- the journal book of runtime step 27 portion 3
#include "UI/MwJournalWindow.h"

bool UMwUiSubsystem::OpenJournal()
{
	if (IsJournalOpen())
	{
		return true;
	}
	JournalPtr = MakeShared<FMwUiJournalWindow>(this);
	if (!JournalPtr->Open())
	{
		JournalPtr.Reset();
		return false;
	}
	return true;
}

bool UMwUiSubsystem::ToggleJournal()
{
	if (IsJournalOpen())
	{
		CloseJournal();
		return false;
	}
	return OpenJournal();
}

void UMwUiSubsystem::CloseJournal()
{
	if (!JournalPtr.IsValid())
	{
		return;
	}
	JournalPtr->Close();
	JournalPtr.Reset();
}

bool UMwUiSubsystem::IsJournalOpen() const
{
	return JournalPtr.IsValid() && JournalPtr->IsOpen();
}

TSharedPtr<SMwWindow> UMwUiSubsystem::JournalWindowWidget() const
{
	return JournalPtr.IsValid() ? JournalPtr->Widget() : nullptr;
}

/* -------------------------------------------------- the main menu of roadmap stage 9 portion S5 */

bool UMwUiSubsystem::IsMainMenuOpen() const
{
	return IsWindowOpen(MenuPtr);
}

bool UMwUiSubsystem::OpenMainMenu()
{
	if (IsMainMenuOpen())
	{
		return true;
	}
	if (!EnsureRoot() || !ThemePtr.IsValid())
	{
		UE_LOG(LogMw, Warning, TEXT("menu: no viewport or no theme to open the main menu on"));
		return false;
	}
	/* The five textures of the menu are not in the list the theme prewarms (that list is the pieces of the skins
	 of step 21). Asking for them here, and waiting for the render thread the way Prewarm does, means a button is
	 either a texture of the game or a text button from the first frame, and never a button that changes its look
	 half a second later. */
	for (const MwMenu::FButtonDef& Def : MwMenu::Buttons())
	{
		ThemePtr->Image(Def.Texture);
	}
	FlushRenderingCommands();

	FMwUiWindowDesc Desc;
	Desc.Title = FText::FromString(TEXT("Main Menu"));
	Desc.Content = MwMenu::BuildContent(this, GetWorld());
	Desc.Size = FVector2D(300.0f, 360.0f);
	Desc.bModal = true;
	Desc.bDraggable = true;
	MenuPtr = OpenWindow(Desc);
	SyncMenuPause();
	return MenuPtr.IsValid();
}

void UMwUiSubsystem::CloseMainMenu()
{
	// The dialogs of the menu are above it in the stack: they close with it.
	while (IsMainMenuOpen())
	{
		CloseTop();
	}
	MenuPtr.Reset();
}

/* The pause of the menu (spec 6.4 and 9 point 7): the world stands while the menu or one of its dialogs is in the
   stack. The flag lives in the game instance next to the pause of a load; this function is called after every
   change of the stack, so a window closed by Esc pauses and unpauses the same way one closed by a button does. */
void UMwUiSubsystem::SyncMenuPause()
{
	UMwGameInstance* Game = Cast<UMwGameInstance>(GetGameInstance());
	if (Game == nullptr)
	{
		return;
	}
	const bool bOpen = IsMainMenuOpen();
	if (bOpen == bMenuPause)
	{
		return;
	}
	const double Hour = Game->Environment.Time.Hour;
	if (bOpen)
	{
		bMenuPause = true;
		Game->BeginMenuPause();
		UE_LOG(LogMw, Display, TEXT("menu: open hour=%.2f"), Hour);
	}
	else
	{
		bMenuPause = false;
		Game->EndMenuPause();
		UE_LOG(LogMw, Display, TEXT("menu: close hour=%.2f"), Hour);
	}
}

