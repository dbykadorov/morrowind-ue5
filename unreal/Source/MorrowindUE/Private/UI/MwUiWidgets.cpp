/* MwUiWidgets.cpp */
#include "UI/MwUiWidgets.h"
#include "Framework/Application/SlateApplication.h"
#include "Layout/Children.h"
#include "MwLog.h"
#include "Rendering/DrawElements.h"
#include "UI/MwUiTheme.h"
#include "UI/SMwText.h"
#include "Widgets/Colors/SColorBlock.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SWindow.h"

namespace
{
	// The arrow of menu_scroll_up/down is a 20x20 glyph in the top left of a 32x32 texture (the rest is empty),
	// so the arrows are 20 px and the scrollbar column is as wide as they are.
	constexpr float MwScrollArrow = 20.0f;
	// The groove and the thumb are 16 px wide: menu_scroll_vertbar_top/bottom and menu_scroll_scroller_* are.
	// menu_scroll_vertbar_vert is a 2x512 strip, tiled across the groove the way the TileRect of the skin tiles it.
	constexpr float MwScrollGroove = 16.0f;
	constexpr float MwScrollStrip = 2.0f;
	// The inset of the client area inside the thin box of MW_List (openmw_list.skin.xml: offset 3 4).
	constexpr float MwListInset = 3.0f;

	FPaintGeometry Piece(const FGeometry& G, double X, double Y, double W, double H)
	{
		return G.ToPaintGeometry(FVector2f(static_cast<float>(W), static_cast<float>(H)),
			FSlateLayoutTransform(FVector2f(static_cast<float>(X), static_cast<float>(Y))));
	}

	// MW_Box: the thin box of the game, the menu_thin_border_* corners at their 2 px and the edges stretched
	// between them. A nine-slice over the whole element is not the same thing: menu_thin_border_left is a 2 px
	// wide strip, so stretching it paints a gradient where the border should be.
	int32 DrawThinBox(const FGeometry& G, FSlateWindowElementList& Out, int32 Layer, const FMwUiTheme& Theme,
		float W, float H, const FLinearColor& Tint)
	{
		const FSlateBrush* Corner[4] = { Theme.Image(TEXT("menu_thin_border_top_left_corner")),
			Theme.Image(TEXT("menu_thin_border_top_right_corner")),
			Theme.Image(TEXT("menu_thin_border_bottom_left_corner")),
			Theme.Image(TEXT("menu_thin_border_bottom_right_corner")) };
		const FSlateBrush* Edges[4] = { Theme.Image(TEXT("menu_thin_border_top")),
			Theme.Image(TEXT("menu_thin_border_bottom")), Theme.Image(TEXT("menu_thin_border_left")),
			Theme.Image(TEXT("menu_thin_border_right")) };
		const float T = 2.0f;
		for (int32 I = 0; I < 4; ++I)
		{
			if (!FMwUiTheme::Drawable(Edges[I]))
			{
				continue;
			}
			const bool bHorizontal = I < 2;
			if (bHorizontal ? W <= 2.0f * T : H <= 2.0f * T)
			{
				continue;
			}
			const float X = bHorizontal ? T : (I == 2 ? 0.0f : W - T);
			const float Y = bHorizontal ? (I == 0 ? 0.0f : H - T) : T;
			const float Width = bHorizontal ? W - 2.0f * T : T;
			const float Height = bHorizontal ? T : H - 2.0f * T;
			FSlateDrawElement::MakeBox(Out, Layer++, Piece(G, X, Y, Width, Height), Edges[I], ESlateDrawEffect::None, Tint);
		}
		for (int32 I = 0; I < 4; ++I)
		{
			if (!FMwUiTheme::Drawable(Corner[I]))
			{
				continue;
			}
			const float X = (I == 0 || I == 2) ? 0.0f : W - T;
			const float Y = (I <= 1) ? 0.0f : H - T;
			FSlateDrawElement::MakeBox(Out, Layer++, Piece(G, X, Y, T, T), Corner[I], ESlateDrawEffect::None, Tint);
		}
		return Layer;
	}
}

int32 MwVisibleRows(float ClientHeight, float RowHeight)
{
	if (ClientHeight <= 0.0f || RowHeight <= 0.0f)
	{
		return 0;
	}
	return FMath::Max(1, FMath::FloorToInt(ClientHeight / RowHeight));
}

// The thumb of the scrollbar: as long as the part of the list that is visible, sliding on the track between
// the arrows. Total <= Visible leaves the whole track to it, which is what an empty list must not do.
FMwThumbRect MwThumbRect(float TrackHeight, int32 Visible, int32 Total, int32 FirstVisible)
{
	FMwThumbRect Out;
	if (TrackHeight <= 0.0f || Total <= 0)
	{
		return Out;
	}
	const float Shown = (Total <= Visible) ? TrackHeight
		: FMath::Max(2.0f * MwScrollStrip, TrackHeight * static_cast<float>(Visible) / static_cast<float>(Total));
	const float Scrollable = FMath::Max(1.0f, static_cast<float>(Total - Visible));
	Out.Height = Shown;
	Out.Y = (TrackHeight - Shown) * FMath::Clamp(static_cast<float>(FirstVisible) / Scrollable, 0.0f, 1.0f);
	return Out;
}

float MwBarFillWidth(float WidgetWidth, float Inset, float Fraction)
{
	const float Track = FMath::Max(0.0f, WidgetWidth - 2.0f * Inset);
	return Track * FMath::Clamp(Fraction, 0.0f, 1.0f);
}

void SMwPieceFrame::Construct(const FArguments& InArgs)
{
	Theme = InArgs._Theme;
	Pieces_[0] = InArgs._TopLeft;
	Pieces_[1] = InArgs._TopRight;
	Pieces_[2] = InArgs._BottomLeft;
	Pieces_[3] = InArgs._BottomRight;
	Pieces_[4] = InArgs._Left;
	Pieces_[5] = InArgs._Top;
	Pieces_[6] = InArgs._Right;
	Pieces_[7] = InArgs._Bottom;
	Pieces_[8] = InArgs._Fill;
	Tint = InArgs._Tint;
}

const FSlateBrush* SMwPieceFrame::PieceBrush(int32 Index) const
{
	if (!Theme.IsValid() || Pieces_[Index].IsEmpty())
	{
		return nullptr;
	}
	const FSlateBrush* Brush = Theme->Image(Pieces_[Index]);
	// The guard of the theme: a brush whose texture has no render resource is skipped here, MakeBox
	// would read the null resource of the texture and take the process with it.
	return FMwUiTheme::Drawable(Brush) ? Brush : nullptr;
}

void SMwPieceFrame::SetTint(const FLinearColor& InTint)
{
	if (!Tint.Equals(InTint))
	{
		Tint = InTint;
		Invalidate(EInvalidateWidgetReason::Paint);
	}
}

FVector2D SMwPieceFrame::MinimumSize() const
{
	float W = 0.0f;
	float H = 0.0f;
	auto AddSize = [this, &W, &H](int32 Index)
	{
		if (const FSlateBrush* B = PieceBrush(Index))
		{
			const FVector2D S = B->GetImageSize();
			W += static_cast<float>(S.X);
			H += static_cast<float>(S.Y);
		}
	};
	AddSize(0);   // top left
	AddSize(3);   // bottom right
	return FVector2D(W, H);
}

int32 SMwPieceFrame::OnPaint(const FPaintArgs&, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool) const
{
	const FVector2D Size = AllottedGeometry.Size;
	if (Size.X <= 0.0f || Size.Y <= 0.0f)
	{
		return LayerId;
	}
	const FSlateBrush* B[9];
	bool bMissing = false;
	for (int32 I = 0; I < 9; ++I)
	{
		B[I] = PieceBrush(I);
		bMissing |= !Pieces_[I].IsEmpty() && !B[I];
	}
	if (bMissing != bWaitingForTexture)
	{
		// A piece still waiting for its texture: paint again next frame, the render thread makes the
		// resource a tick later. A piece that just arrived changes the size the frame asks for, so the
		// layout goes with it.
		bWaitingForTexture = bMissing;
		const_cast<SMwPieceFrame*>(this)->Invalidate(bMissing
			? EInvalidateWidgetReason::Paint | EInvalidateWidgetReason::Layout
			: EInvalidateWidgetReason::Layout);
	}
	// The corners keep their size; the edges stretch between them (the TileRect pieces of the MyGUI skins).
	const FVector2D TL = B[0] ? B[0]->GetImageSize() : FVector2D::ZeroVector;
	const FVector2D TR = B[1] ? B[1]->GetImageSize() : FVector2D::ZeroVector;
	const FVector2D BL = B[2] ? B[2]->GetImageSize() : FVector2D::ZeroVector;
	const FVector2D BR = B[3] ? B[3]->GetImageSize() : FVector2D::ZeroVector;
	const float Left = static_cast<float>(TL.X);
	const float Top = static_cast<float>(TL.Y);
	const float Right = static_cast<float>(TR.X);
	const float Bottom = static_cast<float>(BL.Y);
	const FLinearColor Color = Tint * InWidgetStyle.GetColorAndOpacityTint();
	int32 Layer = LayerId;
	if (B[8] && Size.X > Left + Right && Size.Y > Top + Bottom)
	{
		FSlateDrawElement::MakeBox(OutDrawElements, Layer++,
			Piece(AllottedGeometry, Left, Top, Size.X - Left - Right, Size.Y - Top - Bottom), B[8],
			ESlateDrawEffect::None, Color);
	}
	if (B[5] && Size.X > Left + Right)
	{
		FSlateDrawElement::MakeBox(OutDrawElements, Layer++, Piece(AllottedGeometry, Left, 0.0f, Size.X - Left - Right, Top),
			B[5], ESlateDrawEffect::None, Color);
	}
	if (B[7] && Size.X > Left + Right)
	{
		FSlateDrawElement::MakeBox(OutDrawElements, Layer++,
			Piece(AllottedGeometry, Left, Size.Y - Bottom, Size.X - Left - Right, Bottom), B[7],
			ESlateDrawEffect::None, Color);
	}
	if (B[4] && Size.Y > Top + Bottom)
	{
		FSlateDrawElement::MakeBox(OutDrawElements, Layer++, Piece(AllottedGeometry, 0.0f, Top, Left, Size.Y - Top - Bottom),
			B[4], ESlateDrawEffect::None, Color);
	}
	if (B[6] && Size.Y > Top + Bottom)
	{
		FSlateDrawElement::MakeBox(OutDrawElements, Layer++,
			Piece(AllottedGeometry, Size.X - Right, Top, Right, Size.Y - Top - Bottom), B[6],
			ESlateDrawEffect::None, Color);
	}
	for (int32 I = 0; I < 4; ++I)
	{
		const FSlateBrush* Corner = B[I];
		if (!Corner)
		{
			continue;
		}
		const FVector2D S = Corner->GetImageSize();
		const float W = static_cast<float>(S.X);
		const float H = static_cast<float>(S.Y);
		// A corner bigger than the element is drawn at the size left of it, never a negative box.
		const float DrawW = FMath::Min(W, Size.X);
		const float DrawH = FMath::Min(H, Size.Y);
		const float X = (I == 0 || I == 2) ? 0.0f : Size.X - DrawW;
		const float Y = (I <= 1) ? 0.0f : Size.Y - DrawH;
		FSlateDrawElement::MakeBox(OutDrawElements, Layer++, Piece(AllottedGeometry, X, Y, DrawW, DrawH), Corner,
			ESlateDrawEffect::None, Color);
	}
	return Layer;
}

FVector2D SMwPieceFrame::ComputeDesiredSize(float) const
{
	return MinimumSize();
}

void SMwButton::Construct(const FArguments& InArgs)
{
	Theme = InArgs._Theme;
	OnClicked = InArgs._OnClicked;
	MinHeight = InArgs._Height;
	MinWidth = InArgs._MinWidth;

	TSharedRef<SMwText> Text = Theme.IsValid()
		? Theme->MakeText(InArgs._Text, Theme->Text(), InArgs._TextScale)
		: SNew(SMwText).Text(InArgs._Text);
	Label = Text;

	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()
		[
			SNew(SBox)
			[
				SAssignNew(Frame, SMwPieceFrame)
				.Theme(Theme)
				.TopLeft(TEXT("menu_button_frame_top_left_corner"))
				.TopRight(TEXT("menu_button_frame_top_right_corner"))
				.BottomLeft(TEXT("menu_button_frame_bottom_left_corner"))
				.BottomRight(TEXT("menu_button_frame_bottom_right_corner"))
				.Left(TEXT("menu_button_frame_left"))
				.Top(TEXT("menu_button_frame_top"))
				.Right(TEXT("menu_button_frame_right"))
				.Bottom(TEXT("menu_button_frame_bottom"))
			]
		]
		// The label of MW_Button sits in offset 4 3 128 16: four pixels from the frame, centred in what is left.
		+ SOverlay::Slot()
			.Padding(FMargin(4.0f, 3.0f))
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
		[
			Text
		]
	];

	// The frame is drawn behind the label: the overlay paints its slots in order, and the frame slot comes first.
}

FVector2D SMwButton::ComputeDesiredSize(float) const
{
	// The label of MW_Button sits four pixels inside the frame.
	const FVector2D Text = Label.IsValid() ? Label->GetDesiredSize() : FVector2D::ZeroVector;
	return FVector2D(FMath::Max(MinWidth, Text.X + 8.0f), FMath::Max(MinHeight, Text.Y + 6.0f));
}

void SMwButton::SetEnabled(bool bInEnabled)
{
	bEnabled = bInEnabled;
	bHovered = false;
	bPressed = false;
	RepaintState();
}

void SMwButton::SetText(const FText& InText)
{
	if (Label.IsValid())
	{
		Label->SetText(InText);
	}
}

void SMwButton::SetSelected(bool bInSelected)
{
	bSelected = bInSelected;
	RepaintState();
}

void SMwButton::RepaintState()
{
	if (!Theme.IsValid() || !Label.IsValid() || !Frame.IsValid())
	{
		return;
	}
	if (!bEnabled)
	{
		Label->SetColor(Theme->TextDisabled());
		Frame->SetTint(FLinearColor(0.6f, 0.6f, 0.6f, 1.0f));
	}
	else if (bPressed)
	{
		// The "pushed" state of the skin: the ink of fontcolour=normal_pressed on a frame sunk into the window.
		Label->SetColor(Theme->TextPressed());
		Frame->SetTint(FLinearColor(0.7f, 0.7f, 0.7f, 1.0f));
	}
	else if (bSelected)
	{
		// The "selected" state: the ink of fontcolour=active (the colour of the chosen line of a list) on the
		// frame of the pushed state, which is how the skin marks the tab that is on.
		Label->SetColor(Theme->TextSelected());
		Frame->SetTint(FLinearColor(0.75f, 0.75f, 0.75f, 1.0f));
	}
	else if (bHovered)
	{
		Label->SetColor(Theme->TextHover());
		Frame->SetTint(FLinearColor(1.25f, 1.25f, 1.25f, 1.0f));
	}
	else
	{
		Label->SetColor(Theme->Text());
		Frame->SetTint(FLinearColor::White);
	}
	Invalidate(EInvalidateWidgetReason::Paint);
}

FReply SMwButton::OnMouseButtonDown(const FGeometry&, const FPointerEvent& Event)
{
	if (!bEnabled || Event.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}
	bPressed = true;
	RepaintState();
	return FReply::Handled().CaptureMouse(SharedThis(this));
}

FReply SMwButton::OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (!bPressed || Event.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}
	bPressed = false;
	const FVector2D Local = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
	const bool bInside = Local.X >= 0.0f && Local.Y >= 0.0f && Local.X <= Geometry.Size.X && Local.Y <= Geometry.Size.Y;
	if (bEnabled && bInside)
	{
		OnClicked.ExecuteIfBound();
	}
	RepaintState();
	return FReply::Handled().ReleaseMouseCapture();
}

FReply SMwButton::OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event)
{
	const FVector2D Local = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
	const bool bInside = Local.X >= 0.0f && Local.Y >= 0.0f && Local.X <= Geometry.Size.X && Local.Y <= Geometry.Size.Y;
	if (bInside != bHovered)
	{
		bHovered = bInside;
		RepaintState();
	}
	return FReply::Unhandled();
}

void SMwButton::OnMouseLeave(const FPointerEvent&)
{
	if (bHovered)
	{
		bHovered = false;
		RepaintState();
	}
}

FReply SMwButton::OnKeyDown(const FGeometry&, const FKeyEvent& Event)
{
	if (!bEnabled)
	{
		return FReply::Unhandled();
	}
	if (Event.GetKey() == EKeys::Enter || Event.GetKey() == EKeys::SpaceBar)
	{
		OnClicked.ExecuteIfBound();
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

void SMwBar::Construct(const FArguments& InArgs)
{
	Theme = InArgs._Theme;
	FillColor = InArgs._FillColor;
	Fraction = FMath::Clamp(InArgs._Fraction, 0.0f, 1.0f);
	TrackHeight = InArgs._TrackHeight;
}

void SMwBar::SetFraction(float InFraction)
{
	Fraction = FMath::Clamp(InFraction, 0.0f, 1.0f);
	Invalidate(EInvalidateWidgetReason::Paint);
}

FVector2D SMwBar::ComputeDesiredSize(float) const
{
	// The bar of openmw_hud_energybar.skin.xml: a track 16x8 inside the thin box of MW_Box.
	return FVector2D(128.0f, TrackHeight + 4.0f);
}

int32 SMwBar::OnPaint(const FPaintArgs&, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool) const
{
	if (!Theme.IsValid())
	{
		return LayerId;
	}
	const FVector2D Size = AllottedGeometry.Size;
	const float Inset = 2.0f;
	const float TrackY = FMath::Max(Inset, (Size.Y - TrackHeight) * 0.5f);
	const float TrackW = FMath::Max(0.0f, Size.X - Inset * 2.0f);
	const float FillW = MwBarFillWidth(Size.X, Inset, Fraction);
	// The numbers of portion 2's doubt, once per bar: the frame said 50 % for 60 %, and the only way to tell the
	// geometry from the reading of the pixels is to print the geometry.
	if (!bLoggedGeometry)
	{
		bLoggedGeometry = true;
		UE_LOG(LogMw, Display, TEXT("mw bar size=%.0fx%.0f track=%.0f fraction=%.3f fill=%.0f"), Size.X, Size.Y,
			TrackW, Fraction, FillW);
	}
	int32 Layer = LayerId;
	if (const FSlateBrush* Track = Theme->Image(TEXT("menu_bar_gray")))
	{
		if (FMwUiTheme::Drawable(Track))
		{
			FSlateDrawElement::MakeBox(OutDrawElements, Layer++, Piece(AllottedGeometry, Inset, TrackY, TrackW, TrackHeight),
				Track, ESlateDrawEffect::None, FLinearColor(0.4f, 0.4f, 0.4f, 1.0f) * InWidgetStyle.GetColorAndOpacityTint());
		}
	}
	if (Fraction > 0.0f)
	{
		const FString Name = FillColor.Equals(Theme->BarMagic()) ? TEXT("menu_bar_blue")
			: FillColor.Equals(Theme->BarFatigue()) ? TEXT("menu_bar_green") : TEXT("menu_bar_red");
		if (const FSlateBrush* Fill = Theme->Image(Name))
		{
			if (FMwUiTheme::Drawable(Fill))
			{
				FSlateDrawElement::MakeBox(OutDrawElements, Layer++,
					Piece(AllottedGeometry, Inset, TrackY, FillW, TrackHeight), Fill, ESlateDrawEffect::None,
					FLinearColor::White * InWidgetStyle.GetColorAndOpacityTint());
			}
		}
	}
	// MW_Box around the track: the four corners of menu_thin_border_* at their size and the edges between them.
	// Portion 2 drew this as a nine-slice of menu_thin_border_left, which is a 2 px wide strip: stretched over
	// the 404 px of the demo bar it ran from (171,152,105) to (73,52,32) and hid the red fill under a gradient
	// whose end the eye read as the end of the fill - the "50 % for 60 %" of the frame.
	Layer = DrawThinBox(AllottedGeometry, OutDrawElements, Layer, *Theme, Size.X, Size.Y,
		InWidgetStyle.GetColorAndOpacityTint());
	return Layer;
}

void SMwTooltip::Construct(const FArguments& InArgs)
{
	const TSharedPtr<const FMwUiTheme> Theme = InArgs._Theme;
	Padding = InArgs._Padding;
	TSharedRef<SMwText> Text = Theme.IsValid()
		? Theme->MakeText(InArgs._Text, Theme->Text())
		: SNew(SMwText).Text(InArgs._Text);
	if (InArgs._MaxWidth > 0.0f)
	{
		Text->SetWrapWidth(InArgs._MaxWidth);
	}
	Label = Text;

	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()
		[
			// The dark ground of BlackBG under the thin box of MW_Box (openmw_box.skin.xml). Over the ground of
			// a window it comes out near black, which is what makes the tooltip read as a tooltip: the frame of
			// portion 2 drew the box and the text over the window with nothing between them.
			SNew(SColorBlock).Color_Lambda([Theme]()
			{
				return Theme.IsValid() ? Theme->Background() : FLinearColor(0.0f, 0.0f, 0.0f, 0.84f);
			})
		]
		+ SOverlay::Slot()
		[
			SNew(SBox)
			[
				SNew(SMwPieceFrame)
				.Theme(Theme)
				.TopLeft(TEXT("menu_thin_border_top_left_corner"))
				.TopRight(TEXT("menu_thin_border_top_right_corner"))
				.BottomLeft(TEXT("menu_thin_border_bottom_left_corner"))
				.BottomRight(TEXT("menu_thin_border_bottom_right_corner"))
				.Left(TEXT("menu_thin_border_left"))
				.Top(TEXT("menu_thin_border_top"))
				.Right(TEXT("menu_thin_border_right"))
				.Bottom(TEXT("menu_thin_border_bottom"))
			]
		]
		+ SOverlay::Slot()
			.Padding(FMargin(Padding))
		[
			Text
		]
	];
}

void SMwTooltip::SetText(const FText& InText)
{
	if (Label.IsValid())
	{
		Label->SetText(InText);
	}
}

void SMwCursor::Construct(const FArguments& InArgs)
{
	Theme = InArgs._Theme;
	// The cursor is under the pointer, which is anywhere: it must never take the hit test of a widget below it.
	SetVisibility(EVisibility::SelfHitTestInvisible);
}

int32 SMwCursor::OnPaint(const FPaintArgs&, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle&, bool) const
{
	if (!Theme.IsValid() || !FSlateApplication::IsInitialized())
	{
		return LayerId;
	}
	const FSlateBrush* Cursor = Theme->Image(TEXT("tx_cursor"));
	if (!FMwUiTheme::Drawable(Cursor))
	{
		return LayerId;
	}
	const TSharedPtr<SWindow> Window = FSlateApplication::Get().FindWidgetWindow(AsShared());
	if (!Window.IsValid())
	{
		return LayerId;
	}
	// The pointer of Slate is in screen pixels; the widgets of the UI live in the scaled units of the window.
	const FVector2D Desktop = FSlateApplication::Get().GetCursorPos();
	const FSlateLayoutTransform ScreenToWindow = Window->GetLocalToScreenTransform().Inverse();
	const FVector2D Local = AllottedGeometry.AbsoluteToLocal(ScreenToWindow.TransformPoint(Desktop));
	// The tip of the arrow of tx_cursor is at 7,0 of the bitmap - the Point of the arrow pointer of the game.
	const float HotSpotX = 7.0f;
	const float HotSpotY = 0.0f;
	const FVector2D CursorSize = Cursor->GetImageSize();
	FSlateDrawElement::MakeBox(OutDrawElements, LayerId,
		Piece(AllottedGeometry, Local.X - HotSpotX, Local.Y - HotSpotY, CursorSize.X, CursorSize.Y),
		Cursor, ESlateDrawEffect::None, FLinearColor::White);
	return LayerId + 1;
}

void SMwList::Construct(const FArguments& InArgs)
{
	Theme = InArgs._Theme;
	OnActivate = InArgs._OnActivate;
	TextScale = FMath::Max(1, InArgs._TextScale);
	Items = InArgs._Items;
	// MW_ListLine is one line of the font tall; OpenMW's rows are the font size plus two.
	RowHeightPx = (Theme.IsValid() && Theme->Face() ? Theme->Face()->Size : 16.0f) + 2.0f;

	ChildSlot
	[
		// MW_Box: the thin box around the whole list. The rows and the scrollbar are painted by this widget:
		// how many rows fit is only known once the list has a height, and the rows of portion 2 were child
		// widgets made in Construct, when the height was still 0 - the demo list kept one row and the F2 list
		// looked empty.
		SNew(SBox)
		[
			SNew(SMwPieceFrame)
			.Theme(Theme)
			.TopLeft(TEXT("menu_thin_border_top_left_corner"))
			.TopRight(TEXT("menu_thin_border_top_right_corner"))
			.BottomLeft(TEXT("menu_thin_border_bottom_left_corner"))
			.BottomRight(TEXT("menu_thin_border_bottom_right_corner"))
			.Left(TEXT("menu_thin_border_left"))
			.Top(TEXT("menu_thin_border_top"))
			.Right(TEXT("menu_thin_border_right"))
			.Bottom(TEXT("menu_thin_border_bottom"))
		]
	];
}

void SMwList::SetItems(const TArray<TSharedPtr<FString>>& InItems)
{
	Items = InItems;
	if (Selection >= Items.Num())
	{
		Selection = Items.Num() ? Items.Num() - 1 : INDEX_NONE;
	}
	ScrollIntoView(Selection);
	Invalidate(EInvalidateWidgetReason::Layout | EInvalidateWidgetReason::Paint);
}

void SMwList::SetSelection(int32 Index)
{
	Selection = FMath::Clamp(Index, 0, FMath::Max(0, Items.Num() - 1));
	if (Items.IsEmpty())
	{
		Selection = INDEX_NONE;
	}
	ScrollIntoView(Selection);
	Invalidate(EInvalidateWidgetReason::Paint);
}

int32 SMwList::VisibleRows() const
{
	// Before the first paint the height is not known; one row is the least a list of the game shows.
	return MwVisibleRows(ClientHeight, RowHeightPx);
}

bool SMwList::RowCenter(int32 Index, FVector2D& OutCenter) const
{
	if (!Items.IsValidIndex(Index) || Index < FirstVisibleRow)
	{
		return false;
	}
	if (Index >= FirstVisibleRow + VisibleRows())
	{
		return false;
	}
	// The same row box OnPaint draws (MwUiWidgets.cpp: RowY = inset + (I - FirstVisibleRow) * RowHeightPx).
	const float RowY = MwListInset + static_cast<float>(Index - FirstVisibleRow) * RowHeightPx;
	const FVector2D Local(ClientHeight > 0.0f ? 60.0f : 60.0f, RowY + RowHeightPx * 0.5f);
	const FGeometry Geometry = GetTickSpaceGeometry();
	OutCenter = Geometry.LocalToAbsolute(Local);
	return true;
}

void SMwList::ScrollIntoView(int32 Index)
{
	if (Index == INDEX_NONE || Items.IsEmpty())
	{
		return;
	}
	const int32 Visible = VisibleRows();
	if (Index < FirstVisibleRow)
	{
		FirstVisibleRow = Index;
	}
	else if (Index >= FirstVisibleRow + Visible)
	{
		FirstVisibleRow = Index - Visible + 1;
	}
	FirstVisibleRow = FMath::Clamp(FirstVisibleRow, 0, FMath::Max(0, Items.Num() - Visible));
	Invalidate(EInvalidateWidgetReason::Paint);
}

FVector2D SMwList::ListSize(const FGeometry& AllottedGeometry) const
{
	return AllottedGeometry.Size;
}

int32 SMwList::HitScrollbar(const FVector2D& Local, FVector2D Size) const
{
	const float ColumnX = static_cast<float>(Size.X) - MwListInset - MwScrollArrow;
	if (Local.X < ColumnX || Local.X > static_cast<float>(Size.X) - MwListInset
		|| Local.Y < MwListInset || Local.Y > static_cast<float>(Size.Y) - MwListInset)
	{
		return -1;
	}
	if (Local.Y < MwListInset + MwScrollArrow)
	{
		return 0;   // the up arrow
	}
	if (Local.Y > static_cast<float>(Size.Y) - MwListInset - MwScrollArrow)
	{
		return 2;   // the down arrow
	}
	return 1;      // the groove the thumb slides on
}

FReply SMwList::OnKeyDown(const FGeometry&, const FKeyEvent& Event)
{
	if (Items.IsEmpty())
	{
		return FReply::Unhandled();
	}
	const FKey Key = Event.GetKey();
	if (Key == EKeys::Down || Key == EKeys::Up)
	{
		const int32 At = Selection == INDEX_NONE ? (Key == EKeys::Down ? -1 : 0) : Selection;
		SetSelection(FMath::Clamp(At + (Key == EKeys::Down ? 1 : -1), 0, Items.Num() - 1));
		return FReply::Handled();
	}
	if (Key == EKeys::PageDown || Key == EKeys::PageUp)
	{
		const int32 Step = VisibleRows();
		SetSelection(FMath::Clamp(Selection + (Key == EKeys::PageDown ? Step : -Step), 0, Items.Num() - 1));
		return FReply::Handled();
	}
	if (Key == EKeys::Home)
	{
		SetSelection(0);
		return FReply::Handled();
	}
	if (Key == EKeys::End)
	{
		SetSelection(Items.Num() - 1);
		return FReply::Handled();
	}
	if (Key == EKeys::Enter)
	{
		OnActivate.ExecuteIfBound();
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

FReply SMwList::OnMouseWheel(const FGeometry&, const FPointerEvent& Event)
{
	const int32 Step = FMath::Max(1, FMath::TruncToInt(Event.GetWheelDelta() * 3.0f));
	FirstVisibleRow = FMath::Clamp(FirstVisibleRow - Step, 0, FMath::Max(0, Items.Num() - VisibleRows()));
	Invalidate(EInvalidateWidgetReason::Paint);
	return FReply::Handled();
}

FReply SMwList::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (Event.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}
	const FVector2D Size = Geometry.Size;
	const FVector2D Local = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
	const int32 Zone = HitScrollbar(Local, Size);
	const int32 Visible = VisibleRows();
	if (Zone == 0)
	{
		FirstVisibleRow = FMath::Max(0, FirstVisibleRow - 1);
		Invalidate(EInvalidateWidgetReason::Paint);
		return FReply::Handled().CaptureMouse(SharedThis(this));
	}
	if (Zone == 2)
	{
		FirstVisibleRow = FMath::Min(FirstVisibleRow + 1, FMath::Max(0, Items.Num() - Visible));
		Invalidate(EInvalidateWidgetReason::Paint);
		return FReply::Handled().CaptureMouse(SharedThis(this));
	}
	if (Zone == 1)
	{
		// A click on the groove jumps a page towards the pointer; a press on the thumb drags it.
		const float TrackTop = MwListInset + MwScrollArrow;
		const float TrackHeight = FMath::Max(0.0f, static_cast<float>(Size.Y) - 2.0f * MwListInset - 2.0f * MwScrollArrow);
		const FMwThumbRect Thumb = MwThumbRect(TrackHeight, Visible, Items.Num(), FirstVisibleRow);
		const float Scrollable = FMath::Max(1.0f, static_cast<float>(Items.Num() - Visible));
		const float ThumbTop = TrackTop + Thumb.Y;
		if (Local.Y >= ThumbTop && Local.Y <= ThumbTop + Thumb.Height)
		{
			bDraggingThumb = true;
			DragRowOffset = (Local.Y - ThumbTop) / FMath::Max(1.0f, TrackHeight - Thumb.Height) * Scrollable;
		}
		else
		{
			const int32 Rows2 = FMath::TruncToInt((Local.Y - TrackTop - Thumb.Height * 0.5f)
				/ FMath::Max(1.0f, TrackHeight - Thumb.Height) * Scrollable);
			FirstVisibleRow = FMath::Clamp(Rows2, 0, FMath::Max(0, Items.Num() - Visible));
		}
		Invalidate(EInvalidateWidgetReason::Paint);
		return FReply::Handled().CaptureMouse(SharedThis(this));
	}
	// A row: select it.
	const int32 Row = FirstVisibleRow + FMath::TruncToInt((Local.Y - MwListInset) / RowHeightPx);
	if (Row >= 0 && Row < Items.Num())
	{
		SetSelection(Row);
		return FReply::Handled().CaptureMouse(SharedThis(this));
	}
	return FReply::Unhandled();
}

FReply SMwList::OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (bDraggingThumb)
	{
		bDraggingThumb = false;
		return FReply::Handled().ReleaseMouseCapture();
	}
	return FReply::Handled().ReleaseMouseCapture();
}

FReply SMwList::OnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& Event)
{
	const FVector2D Local = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
	const int32 Row = FirstVisibleRow + FMath::TruncToInt((Local.Y - MwListInset) / RowHeightPx);
	if (Row >= 0 && Row < Items.Num())
	{
		SetSelection(Row);
		OnActivate.ExecuteIfBound();
	}
	return FReply::Handled();
}

int32 SMwList::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const FVector2D Size = AllottedGeometry.Size;
	ClientHeight = static_cast<float>(Size.Y) - 2.0f * MwListInset;
	// The box first, the rows and the scrollbar over it.
	int32 Layer = SCompoundWidget::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId,
		InWidgetStyle, bParentEnabled);
	if (!Theme.IsValid())
	{
		return Layer;
	}
	const FLinearColor Tint = InWidgetStyle.GetColorAndOpacityTint();
	const int32 Visible = MwVisibleRows(ClientHeight, RowHeightPx);
	FirstVisibleRow = FMath::Clamp(FirstVisibleRow, 0, FMath::Max(0, Items.Num() - Visible));

	// The rows: MW_ListLine, the ink of the selected line fontcolour=active.
	const FMwBitmapFont* Face = Theme->Face();
	if (Face && Visible > 0)
	{
		UTexture2D* Atlas = Theme->FaceAtlas();
		const float ClientW = FMath::Max(0.0f, static_cast<float>(Size.X) - MwListInset * 2.0f - MwScrollArrow);
		FMwTextLayoutOptions Options;
		Options.Scale = TextScale;
		for (int32 I = FirstVisibleRow; I < Items.Num() && I - FirstVisibleRow < Visible; ++I)
		{
			const FMwTextLayout Laid = MwLayoutText(*Face, *Items[I], Options);
			const float RowY = MwListInset + static_cast<float>(I - FirstVisibleRow) * RowHeightPx;
			const float TextY = RowY + FMath::Max(0.0f, (RowHeightPx - static_cast<float>(Laid.Height)) * 0.5f);
			const FGeometry RowGeom = AllottedGeometry.MakeChild(FVector2f(ClientW, RowHeightPx),
				FSlateLayoutTransform(FVector2f(MwListInset, TextY)));
			Layer = MwDrawTextLayout(OutDrawElements, Layer, RowGeom, Laid, Atlas,
				(I == Selection ? Theme->TextSelected() : Theme->Text()) * Tint);
		}
	}

	// The scrollbar: the 20 px column of the arrows on the right, the 16 px groove between them.
	const float ColumnX = static_cast<float>(Size.X) - MwListInset - MwScrollArrow;
	const float GrooveX = ColumnX + (MwScrollArrow - MwScrollGroove) * 0.5f;
	const float TrackTop = MwListInset + MwScrollArrow;
	const float TrackHeight = FMath::Max(0.0f, static_cast<float>(Size.Y) - 2.0f * MwListInset - 2.0f * MwScrollArrow);
	if (const FSlateBrush* Strip = Theme->Image(TEXT("menu_scroll_vertbar_vert")))
	{
		if (FMwUiTheme::Drawable(Strip))
		{
			// The TileRect of the skin: the 2 px strip tiled across the groove.
			for (float X = 0.0f; X + MwScrollStrip <= MwScrollGroove; X += MwScrollStrip)
			{
				FSlateDrawElement::MakeBox(OutDrawElements, Layer++,
					Piece(AllottedGeometry, GrooveX + X, TrackTop, MwScrollStrip, TrackHeight), Strip,
					ESlateDrawEffect::None, Tint);
			}
		}
	}
	if (TrackHeight >= 2.0f * MwScrollStrip)
	{
		if (const FSlateBrush* Cap = Theme->Image(TEXT("menu_scroll_vertbar_top")))
		{
			if (FMwUiTheme::Drawable(Cap))
			{
				FSlateDrawElement::MakeBox(OutDrawElements, Layer++,
					Piece(AllottedGeometry, GrooveX, TrackTop, MwScrollGroove, MwScrollStrip), Cap,
					ESlateDrawEffect::None, Tint);
			}
		}
		if (const FSlateBrush* Cap = Theme->Image(TEXT("menu_scroll_vertbar_bottom")))
		{
			if (FMwUiTheme::Drawable(Cap))
			{
				FSlateDrawElement::MakeBox(OutDrawElements, Layer++,
					Piece(AllottedGeometry, GrooveX, TrackTop + TrackHeight - MwScrollStrip, MwScrollGroove, MwScrollStrip),
					Cap, ESlateDrawEffect::None, Tint);
			}
		}
	}
	// The thumb: menu_scroll_scroller_top / _middle / _bottom, as long as the part of the list that is visible.
	if (Items.Num() > 0 && TrackHeight > 0.0f)
	{
		const FMwThumbRect Thumb = MwThumbRect(TrackHeight, Visible, Items.Num(), FirstVisibleRow);
		const float ThumbY = TrackTop + Thumb.Y;
		if (const FSlateBrush* PieceBrush = Theme->Image(TEXT("menu_scroll_scroller_top")))
		{
			if (FMwUiTheme::Drawable(PieceBrush))
			{
				FSlateDrawElement::MakeBox(OutDrawElements, Layer++,
					Piece(AllottedGeometry, GrooveX, ThumbY, MwScrollGroove, MwScrollStrip), PieceBrush,
					ESlateDrawEffect::None, Tint);
			}
		}
		if (Thumb.Height > 2.0f * MwScrollStrip)
		{
			if (const FSlateBrush* Middle = Theme->Image(TEXT("menu_scroll_scroller_middle")))
			{
				if (FMwUiTheme::Drawable(Middle))
				{
					FSlateDrawElement::MakeBox(OutDrawElements, Layer++,
						Piece(AllottedGeometry, GrooveX, ThumbY + MwScrollStrip, MwScrollGroove,
							Thumb.Height - 2.0f * MwScrollStrip), Middle, ESlateDrawEffect::None, Tint);
				}
			}
		}
		if (const FSlateBrush* PieceBrush = Theme->Image(TEXT("menu_scroll_scroller_bottom")))
		{
			if (FMwUiTheme::Drawable(PieceBrush))
			{
				FSlateDrawElement::MakeBox(OutDrawElements, Layer++,
					Piece(AllottedGeometry, GrooveX, ThumbY + Thumb.Height - MwScrollStrip, MwScrollGroove, MwScrollStrip),
					PieceBrush, ESlateDrawEffect::None, Tint);
			}
		}
	}
	// The arrows of the game: menu_scroll_up and menu_scroll_down, the 20x20 glyph of each 32x32 texture.
	if (const FSlateBrush* Up = Theme->Crop(TEXT("menu_scroll_up"), 0.0f, 0.0f, MwScrollArrow, MwScrollArrow))
	{
		if (FMwUiTheme::Drawable(Up))
		{
			FSlateDrawElement::MakeBox(OutDrawElements, Layer++,
				Piece(AllottedGeometry, ColumnX, MwListInset, MwScrollArrow, MwScrollArrow),
				Up, ESlateDrawEffect::None, Tint);
		}
	}
	if (const FSlateBrush* Down = Theme->Crop(TEXT("menu_scroll_down"), 0.0f, 0.0f, MwScrollArrow, MwScrollArrow))
	{
		if (FMwUiTheme::Drawable(Down))
		{
			FSlateDrawElement::MakeBox(OutDrawElements, Layer++,
				Piece(AllottedGeometry, ColumnX, static_cast<float>(Size.Y) - MwListInset - MwScrollArrow,
					MwScrollArrow, MwScrollArrow), Down, ESlateDrawEffect::None, Tint);
		}
	}
	return Layer;
}
