#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class FMwUiTheme;
class SVerticalBox;
class SMwText;
class UTexture2D;

/* A line of the message stack of the HUD (spec 4 of runtime step 21): mw.msg, the combat and the spell lines
   of the game put their text here and it fades out after a few seconds. */
struct FMwUiMessage
{
	FString Text;
	// The second of FPlatformTime::Seconds the line is gone.
	double ExpireAt = 0.0;
};

/* The rules of the stack, out of the widget so a test can check them without a viewport: a line lives for
   Lifetime seconds, the last MwMessageFadeSeconds of them fading out, and the stack shows the newest lines
   at the bottom of the screen. */
class FMwUiMessages
{
public:
	void Add(const FString& Text, double Now, double Lifetime);
	// Drops the lines that reached their time; the count left.
	int32 Expire(double Now);
	int32 Count() const { return Items.Num(); }
	const TArray<FMwUiMessage>& ItemsRef() const { return Items; }
	void Clear() { Items.Reset(); }
	// 1 at the full ink, 0 when the line is gone.
	static float Opacity(const FMwUiMessage& Message, double Now, double Lifetime);

private:
	TArray<FMwUiMessage> Items;
};

// How long a line of the message stack stays whole, and how long it then fades (seconds).
double MwMessageLifetimeSeconds();
double MwMessageFadeSeconds();

// The ink of the label of a thing that belongs to somebody (the red mark of an owned tool tip in OpenMW).
FLinearColor MwOwnedInk();

/* The HUD of the game (spec 4): the crosshair of target.dds in the middle of the screen, the label of what the
   player looks at under it in the font of the game, and the messages at the bottom. It is a layer of the
   interface, under the windows and above the game, and it takes no input of its own. */
class SMwHudLayer : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SMwHudLayer) {}
		SLATE_ARGUMENT(TSharedPtr<const FMwUiTheme>, Theme)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SetLookLabel(const FString& Text, bool bOwned = false);
	void SetDoorHoldProgress(float Fraction);
	float DoorHoldProgress() const { return DoorHold; }
	void AddMessage(const FString& Text);
	void ClearMessages();
	int32 MessageCount() const { return Messages.Count(); }
	// What the label under the crosshair says (the door test checks it reached the HUD).
	const FString& LookText() const { return Look; }
	// True while the label is drawn in the red of an owned thing.
	bool LookOwned() const { return bLookOwned; }

	/* Runtime step 41: the health, magicka and fatigue bars of the player (openmw_hud.layout HealthFrame,
	   MagickaFrame, FatigueFrame). The source answers the three fractions (current over maximum) every tick, and
	   false while there is no player to show: the bars are hidden then. */
	using FBarSource = TFunction<bool(float& Health, float& Magicka, float& Fatigue)>;
	void SetBarSource(FBarSource InSource) { BarSource = MoveTemp(InSource); }
	// The fractions the bars show now, and whether they are shown (the HUD frame test reads them).
	bool BarsShown() const { return bBarsShown; }
	FVector3f BarFractions() const { return Fractions; }

	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

private:
	void RebuildMessages();

	TSharedPtr<const FMwUiTheme> Theme;
	TSharedPtr<SMwText> LookLabel;
	// The box the label lives in: the label is made anew on every change, as the message rows are (an SMwText that
	// gets its face after it was built kept a zero width and drew nothing).
	TSharedPtr<class SBox> LookBox;
	FString Look;
	bool bLookOwned = false;
	TSharedPtr<SVerticalBox> MessageRows;
	FMwUiMessages Messages;
	// The door hold ring around the crosshair, and the fraction it shows.
	TSharedPtr<class SMwDoorHoldRing> DoorRing;
	float DoorHold = 0.0f;
	// The number of lines the rows show: when it changes the rows are rebuilt.
	int32 BuiltRows = -1;

	TSharedPtr<class SWidget> Bars;
	TSharedPtr<class SMwBar> HealthBar;
	TSharedPtr<class SMwBar> MagickaBar;
	TSharedPtr<class SMwBar> FatigueBar;
	FBarSource BarSource;
	bool bBarsShown = false;
	FVector3f Fractions = FVector3f::ZeroVector;
};

/* The loading screen (spec 4): a Splash/ picture of the game filling the screen with its aspect kept, the
   progress of the loader under it. The picture is drawn cover-wise: the screen is filled, the overflow of the
   one axis is cut (OpenMW's `stretch menu background = false`). */
class SMwLoadingScreen : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SMwLoadingScreen) {}
		SLATE_ARGUMENT(TSharedPtr<const FMwUiTheme>, Theme)
		SLATE_ARGUMENT(UTexture2D*, Splash)
		SLATE_ARGUMENT(FText, Text)
		SLATE_ARGUMENT(float, Progress)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	void SetProgress(float InFraction);
	void SetText(const FText& InText);
	float Progress() const { return Fraction; }

private:
	TSharedPtr<const FMwUiTheme> Theme;
	TSharedPtr<class SMwBar> Bar;
	TSharedPtr<SMwText> Label;
	float Fraction = 0.0f;
};

// The splash of the loading screen: a random Splash/*.tga of Data Files, null when there is none.
UTexture2D* MwPickSplash(const class FMwDataFiles& Files, FString& OutName);
