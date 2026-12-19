#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Templates/SharedPointer.h"
#include "Containers/Ticker.h"
#include "MwUiSubsystem.generated.h"

namespace MwBook { struct FBook; }

class SMwWindow;
class SMwHudLayer;
class SMwLoadingScreen;
class SMwStartScreen;
class FMwUiTheme;
class FMwUiItemWindows;
class SBox;
class SDPIScaler;
class SOverlay;
class SMwCursor;
class UGameViewportClient;
// The dialogue window of runtime step 23 takes the controller of a conversation (World/MwDialogueView.h).
class IMwDialogueController;

/* The windows the interface opens (spec 4 of runtime step 21): a stack, the top one holding the keyboard, a
   modal one keeping the windows under it from any input, Esc closing the top, the title block moving it.

   Apart from the viewport on purpose: the rules of the stack are the part of the subsystem a test can check
   without a window to draw on. */
struct FMwUiEntry
{
	TSharedPtr<SMwWindow> Window;
	bool bModal = false;
};

class FMwUiStack
{
public:
	void Push(const TSharedPtr<SMwWindow>& Window, bool bModal);
	bool Remove(const TSharedPtr<SMwWindow>& Window);
	// Closes the top window; false when the stack was empty.
	bool CloseTop();
	int32 Count() const { return Entries.Num(); }
	TSharedPtr<SMwWindow> Top() const;
	bool TopIsModal() const;
	// A window with a modal one above it takes no input of its own.
	bool BlocksInputOf(const TSharedPtr<SMwWindow>& Window) const;
	// Any window open: the pawns take no move or look input and the pointer belongs to the interface.
	bool BlocksGameInput() const { return !Entries.IsEmpty(); }
	const TArray<FMwUiEntry>& EntriesRef() const { return Entries; }
	void Clear() { Entries.Reset(); }

private:
	TArray<FMwUiEntry> Entries;
};

// True when a window of the interface holds the input: the pawns take no move or look input then.
bool MwUiBlocksGameInput(const UWorld* World);

// What OpenWindow asks for.
struct FMwUiWindowDesc
{
	FText Title;
	TSharedPtr<SWidget> Content;
	// The whole window, frame included.
	FVector2D Size = FVector2D(320.0, 240.0);
	bool bModal = true;
	bool bDraggable = true;
	/* False when the window has no chrome of its own: the journal book of step 27 portion 3 is its book image
	   (openmw_journal.layout), so the content fills the window box and no MW_Window frame is drawn around it. */
	bool bFramed = true;
	/* A key the window answers itself, before the widget inside it sees it. The journal book uses it for J, which
	   closes the book again (runtime step 27 portion 3): a modal window puts the input in UIOnly, so the pawn of
	   the player never gets that key back. Return Handled when the key was taken. */
	TFunction<FReply(const FKeyEvent&)> OnKey;
	// The top left in the units of the interface; centred on the screen when it is not set.
	TOptional<FVector2D> Position;
};

/* The owner of the interface layer of the game (spec 4): the root widget over the viewport, the stack of windows
   in it, the scale of the whole layer and the input mode that goes with an open window.

   While the stack is not empty the input goes to the interface: the pointer is shown, the walk and the fly pawns
   take no move or look input (Game/MwWalkPawn.cpp and Game/MwFlyPawn.cpp ask BlocksGameInput), Esc closes the top
   window and the keyboard is with the top window. When the stack empties the game takes the input back. */
UCLASS()
class UMwUiSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	static UMwUiSubsystem* Get(const UWorld* World);

	// The theme of the elements: the brushes and the colours of the game's skins, loaded on first use.
	FMwUiTheme& Theme();
	// The same theme as a shared pointer, for the widgets that hold one.
	TSharedPtr<FMwUiTheme> ThemeShared();
	bool bThemeLoaded() const { return bTheme; }

	// Puts the root layer on the viewport when it exists; false while the game has no viewport.
	bool EnsureRoot();

	// Opens a window and returns its widget; null when the game has no viewport to put it on.
	TSharedPtr<SMwWindow> OpenWindow(const FMwUiWindowDesc& Desc);
	void CloseWindow(const TSharedPtr<SMwWindow>& Window);
	void CloseTop();
	void CloseAll();

	int32 WindowCount() const { return Stack.Count(); }
	TSharedPtr<SMwWindow> TopWindow() const { return Stack.Top(); }
	bool BlocksGameInput() const { return Stack.BlocksGameInput(); }

	/* The HUD (spec 4): a line of the message stack at the bottom of the screen, and the label of what the
	   player looks at under the crosshair. Neither is a window: they take no input and do not hold the stack. */
	void ShowMessage(const FString& Text);
	// The label of what the player looks at; bOwned draws it in the red of a thing that belongs to somebody.
	void SetLookLabel(const FString& Text, bool bOwned = false);
	// What the HUD shows under the crosshair (the door test reads it back).
	FString LookLabel() const;

	/* The door hold ring (spec 4): the progress of holding a door, 0..1, drawn as an arc around the crosshair.
	   The fraction is clamped; DoorHoldProgress reads back what the HUD holds. */
	void SetDoorHoldProgress(float Fraction);
	float DoorHoldProgress() const;

	// The loading screen (spec 4): the splash and the progress, over everything until HideLoading.
	void ShowLoading(const FString& Text);
	void SetLoadingProgress(float Fraction);
	void HideLoading(bool bFinishDoorTiming = true);
	bool bLoadingVisible() const { return Loading.IsValid(); }

	/* A modal MessageBox: the text and 1..n buttons, the answer (the index of the button pressed) goes to
	   OnAnswer. Morrowind's MessageBox has no Esc: one of the buttons has to be pressed. */
	TSharedPtr<SMwWindow> ShowMessageBox(const FText& Text, const TArray<FString>& Buttons,
		const TFunction<void(int32)>& OnAnswer);

	/* The box has no Esc and a run without a window has no pointer: the console answers the box that is open now
	 (mw.ui_press msgbox <button>, the acceptance of S6). False when no box is open or the text is not one of its
	 buttons; MessageBoxButtonCount is what the log prints when the answer is refused. */
	bool AnswerMessageBox(const FString& ButtonText);
	int32 MessageBoxButtonCount() const { return MsgBoxAnswers.Num(); }

	// The scale of the whole interface layer: MwUiScale.h over the height of the viewport.
	float Scale() const;

	// True when the window is still in the stack: Esc takes a window away without asking the code that opened
	// it, so a window that is held by a pointer has to be checked against the stack before it is used.
	bool IsWindowOpen(const TSharedPtr<SMwWindow>& Window) const;

	/* -------------------------------------------------- the start screen of runtime step 40
	 (UI/MwStartScreen.h, spec 4 and 5 of docs/design/2026-11-20-runtime-step40-first-scene-design.md).

	 A layer of the interface, not a window: the stack of windows stays empty, so the screen does not pause the
	 world and does not answer Esc - the pawns are told to ignore it (Game/MwWalkPawn.cpp, Game/MwFlyPawn.cpp).
	 The dialogs the buttons open are ordinary windows on top of it. */
	bool OpenStartScreen();
	void CloseStartScreen();
	bool IsStartScreenOpen() const { return StartScreen.IsValid(); }
	// The pointer of the interface is shown over a window of the stack or over the start screen of runtime step 40.
	bool WantsPointer() const { return Stack.Count() > 0 || StartScreen.IsValid(); }
	TSharedPtr<SMwStartScreen> StartScreenWidget() const { return StartScreen; }

	/* -------------------------------------------------- the windows of roadmap stage 3 (UI/MwUiItemWindows.h)

	 The inventory of the player and the contents of one container reference, both built on the icon grid of
	 UI/MwUiItemGrid.h. OpenContainer rolls the contents through UMwWorldState::OpenContainer and opens the
	 inventory beside it, the way OpenMW opens the two windows together. */
	bool OpenInventory();
	bool ToggleInventory();
	void CloseInventory();
	bool IsInventoryOpen() const;
	bool OpenContainer(const FString& CellKey, uint32 RefNum, const FString& BaseId);
	bool IsContainerOpen() const;
	void CloseContainer();
	// The widgets of the two windows, for mw.ui_shot and for a test.
	TSharedPtr<SMwWindow> InventoryWindowWidget() const;
	TSharedPtr<SMwWindow> ContainerWindowWidget() const;
	// The item windows of this game instance, made on first use.
	FMwUiItemWindows& ItemWindows();
	/* Runtime step 41: the stats window (UI/MwStatsWindow.h). OpenInventory opens it with the inventory - Tab is
	   the menu mode of the game - and CloseInventory closes the two; a container opens the inventory alone. */
	bool OpenStatsWindow();
	void CloseStatsWindow();
	bool IsStatsOpen() const { return StatsWindow.IsValid(); }
	TSharedPtr<SMwWindow> StatsWindowWidget() const { return StatsWindow; }
	static constexpr float StatsWindowWidth = 440.0f;

	/* -------------------------------------------------- the dialogue window of roadmap stage 4
	 (UI/MwDialogueWindow.h, runtime step 23).

	 The window draws FMwDialogueView and calls IMwDialogueController; the talk itself is World/MwDialogueSession
	 (portion 1) or UI/MwDialogueFake (the frames and the tests, portion 2). It is modal, as the dialogue mode of
	 OpenMW is, and it closes when the controller says the talk ended, when the player presses Esc, or when
	 CloseDialogue is called. */
	bool OpenDialogue(TSharedRef<IMwDialogueController> Controller);
	void CloseDialogue();
	bool IsDialogueOpen() const;
	// The widget of the dialogue window, for mw.ui_shot and for a test.
	TSharedPtr<SMwWindow> DialogueWindowWidget() const;
	/* The window itself - its history, its list, its buttons - for mw.talk_test and the UE test of the window.
	   Null while no conversation is open. */
	TSharedPtr<class FMwUiDialogueWindow> DialogueWindow() const { return DialoguePtr; }

	/* -------------------------------------------------- the journal book of runtime step 27 portion 3
	 (UI/MwJournalWindow.h, apps/gui/journalwindow.cpp and mygui/openmw_journal.layout).

	 The book is modal, as the journal mode of OpenMW is: the J key of the pawn opens it, and the window itself
	 answers J and Esc to close it, because a modal window keeps the pawn from getting any key. */
	bool OpenJournal();
	bool ToggleJournal();
	void CloseJournal();
	bool IsJournalOpen() const;
	TSharedPtr<SMwWindow> JournalWindowWidget() const;
	TSharedPtr<class FMwUiJournalWindow> JournalWindow() const { return JournalPtr; }

	/* -------------------------------------------------- the main menu of roadmap stage 9 portion S5
	 (UI/MwMainMenu.h, spec 6.4).

	 Esc in the game opens it when no other window is open; Esc in the menu is the Return button. While the menu or
	 one of its dialogs stands in the stack the world is on pause: the clock, the weather and the scripts do not
	 move (Game/MwGameInstance.cpp, World/MwWorldSubsystem.cpp), which is what spec 9 point 7 asks for and what the
	 hour logged at open and close of the menu shows. */
	bool OpenMainMenu();
	void CloseMainMenu();
	bool IsMainMenuOpen() const;
	TSharedPtr<SMwWindow> MainMenuWindow() const { return MenuPtr; }

	/* -------------------------------------------------- the rest of runtime step 42 (UI/MwRestWindows.cpp)

	 T opens the rest window (mwgui_waitdialog.cpp): 1..24 hours, Rest (sleep) or Wait, Until healed, Cancel. Where
	 sleeping is not allowed (the NoSleep flag of the cell) only Wait is offered; in the air or under water the
	 window does not open and sNotifyMessage1 shows. ShowRestMenu of a bed script opens it with sleeping allowed.
	 The hours then pass one by one (MwGrowth::RestHours, FMwEnvironment::AdvanceHours) under a progress window,
	 and a sleep that ends with the level progress at iLevelUpTotal opens the level-up window
	 (mwgui_levelupdialog.cpp): three attributes to pick, their multipliers, OK. */
	bool OpenRestWindow(bool bFromBed);
	void CloseRestWindow();
	// Starts the hours at once, without the window (the buttons of the window and mw.rest call it).
	bool StartRest(int32 Hours, bool bSleep);
	bool IsResting() const { return RestHoursLeft > 0; }
	// GetPCSleep of the scripts: true while the player sleeps.
	bool IsSleeping() const { return RestHoursLeft > 0 && bRestSleeping; }
	bool OpenLevelUpWindow();
	// One click on an attribute of the level-up window (a second click takes it back); OK of the window.
	bool LevelUpToggle(int32 Attribute);
	bool LevelUpConfirm();
	TSharedPtr<SMwWindow> RestWindowWidget() const { return RestWindow; }
	TSharedPtr<SMwWindow> LevelUpWindowWidget() const { return LevelUpWindow; }

	/* Runtime step 42: the book and the scroll windows (UI/MwBookWindows.cpp, bookwindow.cpp, scrollwindow.cpp).
	   Opening reads the book (UMwWorldState::ReadBook). OnTake set: the Take button shows and runs it (a book of
	   the world); unset: no Take (a book of the inventory). False for an id that is not a BOOK record. */
	/* Runtime step 42: the training window (UI/MwTrainingWindow.cpp): the three skills of the trainer with their
	   prices; TrainSkill is a click on one (the lesson, the gold, two hours, then back to the game). Disposition is
	   the one the conversation shows. False for an NPC without the Training service. */
	bool OpenTrainingWindow(const FString& NpcId, int32 Disposition);
	void CloseTrainingWindow();
	bool TrainSkill(int32 Skill);
	TSharedPtr<SMwWindow> TrainingWindowWidget() const { return TrainingWindow; }
	/* Runtime step 43: the travel window (UI/MwTravelWindow.cpp, travelwindow.cpp): the destinations of the NPC
	   with their prices (MwTrade::TravelOffer); TravelTo is a click on one (the gold, the hours of sleep, the
	   transfer, the conversation ends). A row the player cannot pay for is greyed and does nothing. */
	bool OpenTravelWindow(const FString& NpcId, int32 Disposition);
	void CloseTravelWindow();
	bool TravelTo(int32 Index);
	TSharedPtr<SMwWindow> TravelWindowWidget() const { return TravelWindow; }
	/* Runtime step 43: the barter window (UI/MwBarterWindow.cpp, tradewindow.cpp) with the inventory beside it.
	   A click on a good of the merchant (BarterBuy) or on a stack of the inventory (BarterSell) moves it into
	   the offer, a second click on a chosen good takes it back; a stack of more than one asks for the count first
	   (the count window) unless Count > 0 is given. BarterAdjust is the -/+ of the total, BarterOffer the Offer
	   button: Roll 1..100 stands in for the dice, < 1 rolls them. Cancel and Esc drop the offer. */
	bool OpenBarterWindow(const FString& NpcId, int32 Disposition);
	void CloseBarterWindow();
	bool BarterBuy(const FString& Id, int32 Count = 0);
	bool BarterSell(const FString& Id, int32 Count = 0);
	void BarterAdjust(int32 Delta);
	void BarterMaxSale();
	bool BarterOffer(int32 Roll = 0);
	// The signed total of the offer: < 0 the player pays, > 0 the merchant pays (mCurrentBalance).
	int32 BarterBalance() const;
	TSharedPtr<SMwWindow> BarterWindowWidget() const { return BarterWindow; }
	TSharedPtr<SMwWindow> CountWindowWidget() const { return CountWindow; }
	// The centre of the cell of a good of the merchant, for a real click; false when it is not shown.
	bool BarterGoodCenter(const FString& Id, FVector2D& OutCenter) const;
	// The first good of the merchant window, a single one when there is one (for the checks); empty without goods.
	FString BarterFirstGood() const;
	// The OK button of the count window.
	void CountWindowOk();
	bool OpenBookWindow(const FString& BookId, TFunction<void()> OnTake);
	void CloseBookWindow();
	bool IsBookOpen() const { return BookWindow.IsValid(); }
	// The pair of pages moves by Delta (2 forward, -2 back); 0 shows the pages again. False past either end.
	bool BookTurn(int32 Delta);
	TSharedPtr<SMwWindow> BookWindowWidget() const { return BookWindow; }
	// The text of the pages shown, for the log of mw.read_book.
	FString BookText() const;
	// The Take of the open book: the Take button of the book window and mw.book_take call it. It closes the
	// window and runs the OnTake given to OpenBookWindow (the take of a book of the world); it does nothing
	// beyond closing when the open book has no take.
	void BookTakeNow();

private:
	TSharedPtr<SMwWindow> BookWindow;
	TSharedPtr<class SMwBookPage> BookLeft;
	TSharedPtr<class SMwBookPage> BookRight;
	TSharedPtr<class SMwText> BookLeftNumber;
	TSharedPtr<class SMwText> BookRightNumber;
	TSharedPtr<MwBook::FBook> BookData;
	TFunction<void()> BookTake;
	int32 BookPageIndex = 0;
	bool bBookScroll = false;
	TSharedPtr<SMwWindow> TravelWindow;
	FString TravelNpcId;
	int32 TravelDisposition = 50;
	TSharedPtr<SMwWindow> BarterWindow;
	TSharedPtr<SMwWindow> CountWindow;
	TSharedPtr<struct FMwBarterState> Barter;
	void RebuildBarter();
	void OpenCountWindow(const FString& Id, int32 Max, TFunction<void(int32)> OnOk);
	void CloseCountWindow();
	TSharedPtr<SMwWindow> TrainingWindow;
	FString TrainerId;
	int32 TrainerDisposition = 50;

	bool TickRest(float DeltaSeconds);
	void RebuildRestWindow();
	void RebuildLevelUpWindow();
	TSharedPtr<SMwWindow> RestWindow;
	TSharedPtr<SMwWindow> RestProgressWindow;
	TSharedPtr<class SMwBar> RestBar;
	TSharedPtr<class SBox> RestBody;
	TSharedPtr<SMwWindow> LevelUpWindow;
	TSharedPtr<class SBox> LevelUpBody;
	int32 RestChosenHours = 1;
	bool bRestCanSleep = false;
	int32 RestHoursLeft = 0;
	int32 RestHoursTotal = 0;
	bool bRestSleeping = false;
	float RestStepTimer = 0.f;
	FTSTicker::FDelegateHandle RestTicker;
	TArray<int32> LevelUpPicked;
	int32 LevelUpCoins = 3;

	// The input mode and the cursor that go with the stack as it is now.
	void ApplyInputMode();
	// Adds, removes and re-layers the holder of every window of the stack.
	void SyncHolders();
	void OnWorldCleanup(UWorld* World, bool bSessionEnded, bool bCleanupResources);

	FMwUiStack Stack;
	// The MessageBox of the moment: its window, the text of its buttons and the code each button runs.
	TSharedPtr<SMwWindow> MsgBoxPtr;
	TArray<FString> MsgBoxNames;
	TArray<TFunction<void()>> MsgBoxAnswers;
	TSharedPtr<FMwUiTheme> ThemePtr;
	bool bTheme = false;

	TSharedPtr<SDPIScaler> Root;
	// The HUD and the loading screen: layers of their own, the HUD under the windows, the load over all.
	TSharedPtr<SMwHudLayer> Hud;
	// The start screen of step 40: under the windows, over the HUD.
	TSharedPtr<SOverlay> StartLayer;
	TSharedPtr<SMwStartScreen> StartScreen;
	TSharedPtr<SOverlay> LoadingLayer;
	TSharedPtr<SMwLoadingScreen> Loading;
	// The windows, in the order of the stack, each in an SBox whose padding is its position.
	TSharedPtr<SOverlay> WindowLayer;
	TSharedPtr<SMwCursor> CursorWidget;
	TMap<TSharedPtr<SMwWindow>, TSharedPtr<SBox>> Holders;
	TSharedPtr<FMwUiItemWindows> ItemWindowsPtr;
	TSharedPtr<SMwWindow> StatsWindow;
	// The dialogue window of this game instance, while one is open.
	TSharedPtr<class FMwUiDialogueWindow> DialoguePtr;
	// The journal book of this game instance, while it is open.
	TSharedPtr<class FMwUiJournalWindow> JournalPtr;
	// The main menu of the game, while it is open (UI/MwMainMenu.h).
	TSharedPtr<SMwWindow> MenuPtr;
	// Whether the pause that goes with the menu was taken this stack.
	bool bMenuPause = false;
	// Starts or ends the pause of the world with the stack as it is now, and logs the hour of the world with it.
	void SyncMenuPause();
	TWeakObjectPtr<UGameViewportClient> Viewport;
	FDelegateHandle CleanupHandle;
};
