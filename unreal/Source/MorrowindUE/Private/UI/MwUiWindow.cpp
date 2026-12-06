/* MwUiWindow.cpp */
#include "UI/MwUiWindow.h"
#include "UI/MwUiTheme.h"
#include "UI/MwUiWidgets.h"
#include "UI/SMwText.h"
#include "Widgets/Colors/SColorBlock.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SOverlay.h"

void SMwWindow::Construct(const FArguments& InArgs)
{
	Theme = InArgs._Theme;
	Content = InArgs._Content;
	WindowSize = InArgs._Size;
	OnEscape = InArgs._OnEscape;
	OnKey = InArgs._OnKey;
	const bool bDraggable = InArgs._bDraggable;
	bFramed = InArgs._bFramed;

	auto ThickFrame = [this]()
	{
		return SNew(SMwPieceFrame)
			.Theme(Theme)
			.TopLeft(TEXT("menu_thick_border_top_left_corner"))
			.TopRight(TEXT("menu_thick_border_top_right_corner"))
			.BottomLeft(TEXT("menu_thick_border_bottom_left_corner"))
			.BottomRight(TEXT("menu_thick_border_bottom_right_corner"))
			.Left(TEXT("menu_thick_border_left"))
			.Top(TEXT("menu_thick_border_top"))
			.Right(TEXT("menu_thick_border_right"))
			.Bottom(TEXT("menu_thick_border_bottom"));
	};

	TSharedRef<SMwText> Title = Theme.IsValid()
		? Theme->MakeText(InArgs._Title, Theme->Header())
		: SNew(SMwText).Text(InArgs._Title);

	/* The chrome of MW_Window, and the client area inside it. A window without chrome (bFramed, the journal book)
	   is only its content: the layout of openmw_journal.layout has no frame and no head block, and its boxes are
	   counted from the corner of the window. */
	const TSharedRef<SOverlay> Overlay = SNew(SOverlay);
	if (bFramed)
	{
		// BlackBG: the dark ground of the window (openmw_windows.skin.xml).
		Overlay->AddSlot()
		[
			SNew(SColorBlock).Color_Lambda([this]()
			{
				return Theme.IsValid() ? Theme->Background() : FLinearColor(0.0f, 0.0f, 0.0f, 0.5f);
			})
		];
		// The outer border of the window.
		Overlay->AddSlot()
		[
			SNew(SBox)[ ThickFrame() ]
		];
		// The head block of the title: HB_ALL, 4 px inside the frame and 20 px tall.
		Overlay->AddSlot()
			.Padding(FMargin(HeadTop, HeadTop, HeadTop, 0.0f))
			.VAlign(VAlign_Top)
		[
			SNew(SBox).HeightOverride(HeadHeight)
			[
				SNew(SMwPieceFrame)
				.Theme(Theme)
				.TopLeft(TEXT("menu_head_block_top_left_corner"))
				.TopRight(TEXT("menu_head_block_top_right_corner"))
				.BottomLeft(TEXT("menu_head_block_bottom_left_corner"))
				.BottomRight(TEXT("menu_head_block_bottom_right_corner"))
				.Left(TEXT("menu_head_block_left"))
				.Top(TEXT("menu_head_block_top"))
				.Right(TEXT("menu_head_block_right"))
				.Bottom(TEXT("menu_head_block_bottom"))
				.Fill(TEXT("menu_head_block_middle"))
			]
		];
		// The second border, under the head block (the inner TB_* of MW_Window).
		Overlay->AddSlot()
			.Padding(FMargin(HeadTop, HeadTop + HeadHeight, HeadTop, HeadTop))
		[
			SNew(SBox)[ ThickFrame() ]
		];
		// MW_Caption: the title centred in the head block.
		Overlay->AddSlot()
			.Padding(FMargin(HeadTop, HeadTop, HeadTop, 0.0f))
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Top)
		[
			SNew(SBox).HeightOverride(HeadHeight).HAlign(HAlign_Center).VAlign(VAlign_Center)[ Title ]
		];
	}
	// The client area of MW_Window: offset 8 28; the whole window when there is no frame.
	Overlay->AddSlot()
		.Padding(bFramed ? FMargin(ClientLeft, ClientTop, ClientLeft, ClientLeft) : FMargin(0.0f))
	[
		Content.IsValid() ? Content.ToSharedRef() : StaticCastSharedRef<SWidget>(SNew(SBox))
	];

	ChildSlot
	[
		SNew(SBox).WidthOverride(WindowSize.X).HeightOverride(WindowSize.Y)
		[
			Overlay
		]
	];

	// The window is the drag handle of its own head block; the widgets inside keep their mouse.
	if (bDraggable && bFramed)
	{
		SetVisibility(EVisibility::Visible);
	}
}

void SMwWindow::SetHolder(const TSharedPtr<SBox>& InHolder)
{
	Holder = InHolder;
	SetPosition(Position);
}

void SMwWindow::SetPosition(const FVector2D& InPosition)
{
	Position = InPosition;
	if (Holder.IsValid())
	{
		Holder->SetPadding(FMargin(Position.X, Position.Y, 0.0f, 0.0f));
	}
}

FVector2D SMwWindow::GetContentSize() const
{
	return FVector2D(FMath::Max(0.0, WindowSize.X - 2.0 * ClientLeft),
		FMath::Max(0.0, WindowSize.Y - ClientTop - ClientLeft));
}

FVector2D SMwWindow::GetContentDesiredSize() const
{
	return Content.IsValid() ? Content->GetDesiredSize() : FVector2D::ZeroVector;
}

FReply SMwWindow::OnPreviewKeyDown(const FGeometry&, const FKeyEvent& Event)
{
	// Runtime step 42: the window's own key handler first, so a window can answer Esc itself (the level-up window
	// takes no Esc, the rest and book windows close through their owner); unhandled, Esc closes the top window.
	if (OnKey)
	{
		const FReply Reply = OnKey(Event);
		if (Reply.IsEventHandled())
		{
			return Reply;
		}
	}
	if (Event.GetKey() == EKeys::Escape && !Event.IsRepeat())
	{
		OnEscape.ExecuteIfBound();
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

FReply SMwWindow::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (!bDragging && bFramed && Event.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		const FVector2D Local = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
		// The caption of MW_Window is the invisible Action button over the head block: that is what moves the window.
		if (Local.Y >= 0.0 && Local.Y <= ClientTop)
		{
			bDragging = true;
			// The pointer in the absolute units of the Slate window, and how far the window corner is from it.
			const FVector2D PointerAbsolute(Geometry.AbsolutePosition.X, Geometry.AbsolutePosition.Y);
			DragGrab = Position - (PointerAbsolute + Local);
			return FReply::Handled().CaptureMouse(SharedThis(this));
		}
	}
	return FReply::Unhandled();
}

FReply SMwWindow::OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (!bDragging)
	{
		return FReply::Unhandled();
	}
	const FVector2D Local = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
	const FVector2D PointerAbsolute(Geometry.AbsolutePosition.X, Geometry.AbsolutePosition.Y);
	SetPosition(PointerAbsolute + Local + DragGrab);
	return FReply::Handled();
}

FReply SMwWindow::OnMouseButtonUp(const FGeometry&, const FPointerEvent& Event)
{
	if (bDragging && Event.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		bDragging = false;
		return FReply::Handled().ReleaseMouseCapture();
	}
	return FReply::Unhandled();
}
