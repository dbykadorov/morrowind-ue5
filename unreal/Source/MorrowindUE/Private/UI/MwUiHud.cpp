/* MwUiHud.cpp */
#include "UI/MwUiHud.h"
#include "HAL/PlatformTime.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Rendering/DrawElements.h"
#include "Styling/SlateBrush.h"
#include "UI/MwUiAssets.h"
#include "UI/MwUiTheme.h"
#include "UI/MwUiWidgets.h"
#include "UI/SMwText.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SLeafWidget.h"
#include "Engine/Texture2D.h"
#include "Data/MwDataFiles.h"
#include "MwLog.h"

namespace
{
	// The crosshair of the game is a 32x32 texture; it is drawn at its own size in the middle of the screen.
	constexpr float MwCrosshair = 32.0f;

	/* The label of what the player looks at hangs below the crosshair (spec 4 of runtime step 22). OpenMW draws the
	   tool tip of the focused object in the branch of ToolTips::update that is not in a GUI mode (tooltips.cpp:317):
	   `setCoord(viewSize.width/2 - tooltipSize.width/2, std::max(0, int(mFocusToolTipY*viewSize.height -
	   tooltipSize.height)), ...)` - centred on the viewport, with its bottom at mFocusToolTipY, the top of the box
	   the object projects to (setFocusObjectScreenCoords, 769). So the note is centred across the screen and sits
	   over the object, not at a fixed distance from the crosshair. The build has no projected bounds of a reference
	   to lean on, so the centring across the screen is kept and the vertical anchor is the crosshair: the first line
	   starts MwLookLabelGap below the bottom edge of the 32x32 target, and the lines grow down from there. */
	constexpr float MwLookLabelGap = 8.0f;
	/* The height the box of the label is forced to: the slot of the overlay centres the box, so a fixed height is
	   what keeps the first line in one place while the label grows a line. Four lines of the 16 px face; a longer
	   label grows past the box and down, which is what the label of a long note does anyway. */
	constexpr float MwLookLabelBoxHeight = 4.0f * 16.0f;

	/* The splash of the loading screen, cover-wise: the element is filled and the overflow of one axis is cut,
	   which is OpenMW's `stretch menu background = false` - the picture keeps its aspect. */
	class SMwCoverImage : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SMwCoverImage) {}
			SLATE_ARGUMENT(TWeakObjectPtr<UTexture2D>, Texture)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			Texture = InArgs._Texture;
			// The screen of the load: it must not take the mouse of anything under it.
			SetVisibility(EVisibility::SelfHitTestInvisible);
		}

		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }

		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& AllottedGeometry, const FSlateRect&,
			FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle&, bool) const override
		{
			UTexture2D* Tex = Texture.Get();
			if (!IsValid(Tex))
			{
				return LayerId;
			}
			FSlateBrush Brush = FMwUiBrush::MakeBrush(Tex);
			if (!FMwUiTheme::Drawable(&Brush))
			{
				return LayerId;
			}
			const float W = static_cast<float>(AllottedGeometry.Size.X);
			const float H = static_cast<float>(AllottedGeometry.Size.Y);
			const float TexW = static_cast<float>(Tex->GetSizeX());
			const float TexH = static_cast<float>(Tex->GetSizeY());
			if (W <= 0.0f || H <= 0.0f || TexW <= 0.0f || TexH <= 0.0f)
			{
				return LayerId;
			}
			const float Zoom = FMath::Max(W / TexW, H / TexH);
			const float DrawW = TexW * Zoom;
			const float DrawH = TexH * Zoom;
			FSlateDrawElement::MakeBox(OutDrawElements, LayerId,
				AllottedGeometry.ToPaintGeometry(FVector2f(DrawW, DrawH),
					FSlateLayoutTransform(FVector2f((W - DrawW) * 0.5f, (H - DrawH) * 0.5f))),
				&Brush, ESlateDrawEffect::None, FLinearColor::White);
			return LayerId + 1;
		}

	private:
		// The texture belongs to UMwUiAssets, which is rooted; the weak pointer keeps the paint safe anyway.
		TWeakObjectPtr<UTexture2D> Texture;
	};

}

/* The door hold ring: a 38x38 widget centred on the crosshair (the 32 px target leaves 3 px of margin on
	   every side). A muted dark ring shows the whole circle; a warm gold arc of about 2 px draws the progress,
	   starting at 12 o'clock and growing clockwise. The fraction is clamped to 0..1; at 0 nothing is drawn and
	   the widget is collapsed by its owner. */
	class SMwDoorHoldRing : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SMwDoorHoldRing) {}
		SLATE_END_ARGS()

		void Construct(const FArguments&)
		{
			// The ring is over the crosshair and the label; it must never take the mouse.
			SetVisibility(EVisibility::SelfHitTestInvisible);
		}

		void SetProgress(float Fraction)
		{
			const float Clamped = FMath::Clamp(Fraction, 0.0f, 1.0f);
			if (!FMath::IsNearlyEqual(Clamped, Progress))
			{
				Progress = Clamped;
				// The arc changed: repaint the ring.
				Invalidate(EInvalidateWidgetReason::Paint);
			}
		}

		float GetProgress() const { return Progress; }

		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(38.0, 38.0); }

		virtual int32 OnPaint(const FPaintArgs&, const FGeometry& AllottedGeometry, const FSlateRect&,
			FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle&, bool) const override
		{
			if (Progress <= 0.0f)
			{
				return LayerId;
			}
			const FVector2f Size = AllottedGeometry.GetLocalSize();
			const FVector2f Center(Size.X * 0.5f, Size.Y * 0.5f);
			const float Radius = FMath::Min(Size.X, Size.Y) * 0.5f - 1.0f;
			if (Radius <= 0.0f)
			{
				return LayerId;
			}

			// The muted dark ring of the whole circle, about 2 px wide.
			TArray<FVector2f> Circle;
			Circle.Reserve(49);
			for (int32 I = 0; I <= 48; ++I)
			{
				const float Angle = static_cast<float>(I) / 48.0f * 2.0f * PI;
				Circle.Add(FVector2f(Center.X + FMath::Cos(Angle) * Radius, Center.Y + FMath::Sin(Angle) * Radius));
			}
			FSlateDrawElement::MakeLines(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(),
				Circle, ESlateDrawEffect::None, FLinearColor(0.12f, 0.1f, 0.08f, 0.75f), true, 2.0f);

			// The warm gold arc of the progress: from 12 o'clock (angle -90 degrees) clockwise, the way the
			// screen's y axis grows down.
			const int32 Steps = FMath::Max(2, static_cast<int32>(FMath::RoundToInt(Progress * 48.0f)));
			TArray<FVector2f> Arc;
			Arc.Reserve(Steps + 1);
			for (int32 I = 0; I <= Steps; ++I)
			{
				const float Angle = -PI * 0.5f + static_cast<float>(I) / 48.0f * 2.0f * PI;
				Arc.Add(FVector2f(Center.X + FMath::Cos(Angle) * Radius, Center.Y + FMath::Sin(Angle) * Radius));
			}
			FSlateDrawElement::MakeLines(OutDrawElements, LayerId + 1, AllottedGeometry.ToPaintGeometry(),
				Arc, ESlateDrawEffect::None, FLinearColor(0.85f, 0.68f, 0.3f), true, 2.0f);
			return LayerId + 2;
		}

	private:
		float Progress = 0.0f;
	};

double MwMessageLifetimeSeconds() { return 4.0; }
double MwMessageFadeSeconds() { return 1.0; }

/* The red OpenMW puts on a thing that belongs to somebody: the mark of the tool tip box
   (vendor/OpenMW-src/tooltips.cpp:468 draws the note marker of an owned tool tip with MyGUI::Colour(1.0, 0.3, 0.3),
   and createToolTip changes the skin of the same box to "HUD_Box_Owned" when the "show owned" setting asks for it,
   1 or 3). The label under the crosshair has no box to change, so it takes the ink. */
FLinearColor MwOwnedInk() { return FLinearColor(1.0f, 0.3f, 0.3f); }

void FMwUiMessages::Add(const FString& Text, double Now, double Lifetime)
{
	Items.Add({ Text, Now + Lifetime });
	// The stack of the game shows a handful of lines; the older ones go out under it.
	while (Items.Num() > 8)
	{
		Items.RemoveAt(0);
	}
}

int32 FMwUiMessages::Expire(double Now)
{
	for (int32 I = Items.Num() - 1; I >= 0; --I)
	{
		if (Items[I].ExpireAt <= Now)
		{
			Items.RemoveAt(I);
		}
	}
	return Items.Num();
}

float FMwUiMessages::Opacity(const FMwUiMessage& Message, double Now, double Lifetime)
{
	const double Left = Message.ExpireAt - Now;
	if (Left <= 0.0)
	{
		return 0.0f;
	}
	const double Fade = MwMessageFadeSeconds();
	if (Fade <= 0.0 || Left >= Fade)
	{
		return 1.0f;
	}
	return static_cast<float>(Left / Fade);
}

void SMwHudLayer::Construct(const FArguments& InArgs)
{
	Theme = InArgs._Theme;
	const TSharedPtr<const FMwUiTheme> Shared = Theme;

	ChildSlot
	[
		SNew(SOverlay)
		// The crosshair: target.dds, one texel for one pixel, in the middle of the screen.
		+ SOverlay::Slot()
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
		[
			SNew(SImage).Image_Lambda([Shared]()
			{
				const FSlateBrush* Brush = Shared.IsValid() ? Shared->Image(TEXT("target")) : nullptr;
				return FMwUiTheme::Drawable(Brush) ? Brush : nullptr;
			})
		]
		/* The door hold ring, centred on the crosshair: it is over the 32 px target and under the windows, and
		   it is collapsed while the fraction is 0. */
		+ SOverlay::Slot()
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
		[
			SAssignNew(DoorRing, SMwDoorHoldRing)
			.Visibility(EVisibility::Collapsed)
		]
		// The label of what the player looks at, under the crosshair, in the font of the game.
		+ SOverlay::Slot()
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			// SOverlay aligns the child in the whole slot and then adds the padding as an offset (SOverlay.cpp:
			// ChildPositionInSlot = (SlotSize - ChildSize) * Align, then + Padding.TopLeft), so a centred box of
			// MwLookLabelBoxHeight sits at (H - height)/2 + padding. Half the box plus the wanted distance from the
			// middle of the screen is what puts the top of the label MwCrosshair*0.5 + MwLookLabelGap below it:
			// 16 + 8 + 32 = 56 at 720 lines, measured on the frame of 2026-10-21 (a padding of 112, which is what
			// shrinking the area would need, drew the label 64 px too low).
			.Padding(FMargin(0.0f, MwCrosshair * 0.5f + MwLookLabelGap + MwLookLabelBoxHeight * 0.5f, 0.0f, 0.0f))
		[
			SAssignNew(LookBox, SBox)
			.HeightOverride(MwLookLabelBoxHeight)
			.VAlign(VAlign_Top)
			[
				SAssignNew(LookLabel, SMwText)
			]
		]
		/* Runtime step 41: the three bars of openmw_hud.layout - 65 x 12 each, 13 from the left, the fatigue 12
		   above the bottom of the 200 line layout and every bar 15 above the next (Health 146, Magicka 161,
		   Stamina 176). Hidden until the source has a player. */
		+ SOverlay::Slot()
			.HAlign(HAlign_Left)
			.VAlign(VAlign_Bottom)
			.Padding(FMargin(13.0f, 0.0f, 0.0f, 12.0f))
		[
			SAssignNew(Bars, SVerticalBox)
			.Visibility(EVisibility::Collapsed)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 3.0f)
			[
				SNew(SBox).WidthOverride(65.0f).HeightOverride(12.0f)
				[
					SAssignNew(HealthBar, SMwBar).Theme(Shared).FillColor(Shared.IsValid() ? Shared->BarHealth() : FLinearColor::Red)
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 3.0f)
			[
				SNew(SBox).WidthOverride(65.0f).HeightOverride(12.0f)
				[
					SAssignNew(MagickaBar, SMwBar).Theme(Shared).FillColor(Shared.IsValid() ? Shared->BarMagic() : FLinearColor::Blue)
				]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBox).WidthOverride(65.0f).HeightOverride(12.0f)
				[
					SAssignNew(FatigueBar, SMwBar).Theme(Shared).FillColor(Shared.IsValid() ? Shared->BarFatigue() : FLinearColor::Green)
				]
			]
		]
		// The messages: a stack at the bottom, the newest at the bottom of it.
		+ SOverlay::Slot()
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Bottom)
			.Padding(FMargin(16.0f, 0.0f, 16.0f, 48.0f))
		[
			SAssignNew(MessageRows, SVerticalBox)
		]
	];

	if (Theme.IsValid())
	{
		LookLabel->SetColor(Theme->Text());
	}
	// The HUD is drawn over the game and never takes the mouse.
	SetVisibility(EVisibility::SelfHitTestInvisible);
}

void SMwHudLayer::SetLookLabel(const FString& Text, bool bOwned)
{
	if (Look == Text && bLookOwned == bOwned)
	{
		return;
	}
	Look = Text;
	bLookOwned = bOwned;
	if (!LookBox.IsValid())
	{
		return;
	}
	// The ink of the label: the text colour of the skins, or the red of an owned thing (spec 3 of step 22).
	if (Theme.IsValid())
	{
		LookLabel = Theme->MakeText(FText::FromString(Text), bOwned ? MwOwnedInk() : Theme->Text());
	}
	else
	{
		LookLabel = SNew(SMwText).Text(FText::FromString(Text));
	}
	LookLabel->SetAlignment(EMwTextAlign::Center);
	LookBox->SetContent(LookLabel.ToSharedRef());
}

void SMwHudLayer::SetDoorHoldProgress(float Fraction)
{
	const float Clamped = FMath::Clamp(Fraction, 0.0f, 1.0f);
	if (FMath::IsNearlyEqual(Clamped, DoorHold))
	{
		return;
	}
	DoorHold = Clamped;
	if (!DoorRing.IsValid())
	{
		return;
	}
	DoorRing->SetProgress(DoorHold);
	// The ring is collapsed at zero and drawn over the crosshair while the hold runs.
	DoorRing->SetVisibility(DoorHold > 0.0f ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed);
}

void SMwHudLayer::AddMessage(const FString& Text)
{
	Messages.Add(Text, FPlatformTime::Seconds(), MwMessageLifetimeSeconds());
	RebuildMessages();
}

void SMwHudLayer::ClearMessages()
{
	Messages.Clear();
	RebuildMessages();
}

void SMwHudLayer::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	// The lines that reached their time go out; the ones still fading are repainted with their ink.
	if (Messages.Expire(FPlatformTime::Seconds()) != BuiltRows)
	{
		RebuildMessages();
	}
	// Runtime step 41: the bars follow the player every frame.
	float H = 0.0f, M = 0.0f, F = 0.0f;
	const bool bShow = BarSource && BarSource(H, M, F);
	if (bShow != bBarsShown && Bars.IsValid())
	{
		Bars->SetVisibility(bShow ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed);
		bBarsShown = bShow;
	}
	if (bShow)
	{
		Fractions = FVector3f(H, M, F);
		HealthBar->SetFraction(H);
		MagickaBar->SetFraction(M);
		FatigueBar->SetFraction(F);
	}
}

void SMwHudLayer::RebuildMessages()
{
	if (!MessageRows.IsValid())
	{
		return;
	}
	MessageRows->ClearChildren();
	const double Now = FPlatformTime::Seconds();
	for (const FMwUiMessage& Message : Messages.ItemsRef())
	{
		const FLinearColor Ink = Theme.IsValid() ? Theme->Text() : FLinearColor(0.8f, 0.65f, 0.38f);
		const float Alpha = FMwUiMessages::Opacity(Message, Now, MwMessageLifetimeSeconds());
		TSharedRef<SMwText> Row = Theme.IsValid()
			? Theme->MakeText(FText::FromString(Message.Text), Ink * FLinearColor(Alpha, Alpha, Alpha, Alpha))
			: SNew(SMwText).Text(FText::FromString(Message.Text));
		Row->SetAlignment(EMwTextAlign::Center);
		MessageRows->AddSlot().AutoHeight().HAlign(HAlign_Center)[ Row ];
	}
	BuiltRows = Messages.Count();
}

void SMwLoadingScreen::Construct(const FArguments& InArgs)
{
	Theme = InArgs._Theme;
	Fraction = FMath::Clamp(InArgs._Progress, 0.0f, 1.0f);
	const TWeakObjectPtr<UTexture2D> Splash = InArgs._Splash;

	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()
		[
			SNew(SMwCoverImage).Texture(Splash)
		]
		+ SOverlay::Slot()
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Bottom)
			.Padding(FMargin(0.0f, 0.0f, 0.0f, 48.0f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				SAssignNew(Label, SMwText).Text(InArgs._Text)
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
			[
				SNew(SBox).WidthOverride(400.0f)
				[
					SAssignNew(Bar, SMwBar).Theme(Theme).FillColor(Theme.IsValid() ? Theme->BarHealth() : FLinearColor::Red)
						.Fraction(Fraction)
				]
			]
		]
	];

	if (Theme.IsValid() && Label.IsValid())
	{
		Label->SetColor(Theme->Text());
	}
	SetVisibility(EVisibility::SelfHitTestInvisible);
}

void SMwLoadingScreen::SetProgress(float InFraction)
{
	Fraction = FMath::Clamp(InFraction, 0.0f, 1.0f);
	if (Bar.IsValid())
	{
		Bar->SetFraction(Fraction);
	}
}

void SMwLoadingScreen::SetText(const FText& InText)
{
	if (Label.IsValid())
	{
		Label->SetText(InText);
	}
}

UTexture2D* MwPickSplash(const FMwDataFiles& Files, FString& OutName)
{
	// Splash/*.tga of Data Files: the loose folder of the install and any archive.
	TArray<FString> Found;
	for (const FString& Name : Files.List(TEXT("splash"), TEXT("tga")))
	{
		Found.Add(Name);
	}
	if (Found.IsEmpty())
	{
		OutName.Reset();
		return nullptr;
	}
	// Random per load, the way the game picks one.
	const int32 Pick = FMath::RandRange(0, Found.Num() - 1);
	OutName = Found[Pick];
	FString Error;
	UTexture2D* Texture = UMwUiAssets::Get().LoadTexture(Files, OutName, Error);
	if (Texture)
	{
		// A 1024x1024 picture scaled to the screen: unlike the frame pieces it is smoothed.
		Texture->Filter = TF_Bilinear;
		Texture->UpdateResource();
	}
	else
	{
		UE_LOG(LogMw, Warning, TEXT("loading screen: %s"), *Error);
	}
	return Texture;
}
