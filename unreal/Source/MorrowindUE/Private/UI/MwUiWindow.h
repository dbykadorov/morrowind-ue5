#pragma once

#include "CoreMinimal.h"
#include "Input/Events.h"
#include "Input/Reply.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class FMwUiTheme;
class SBox;

/* The window of the interface (openmw_windows.skin.xml MW_Window): the dark ground of BlackBG, the thick border
   of menu_thick_border_* twice - once at the edge, once under the head block - the head block of the title, and
   the client area inside. The title block is what the player drags to move the window, as in the skin's
   invisible "Action" button over the caption. */
class SMwWindow : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SMwWindow)
		: _Size(FVector2D(320.0, 240.0))
		, _bDraggable(true)
		, _bFramed(true)
	{}
		SLATE_ARGUMENT(FText, Title)
		SLATE_ARGUMENT(TSharedPtr<class SWidget>, Content)
		SLATE_ARGUMENT(TSharedPtr<const FMwUiTheme>, Theme)
		// The whole window, frame included (MW_Window is 256x256 in the skin).
		SLATE_ARGUMENT(FVector2D, Size)
		SLATE_ARGUMENT(bool, bDraggable)
		/* Draw the chrome of MW_Window at all. The journal book of step 27 portion 3 has none of its own
		   (openmw_journal.layout: the Window skin is "" and the book image IS the window), so its window is the
		   content box and nothing else: no BlackBG, no border, no head block, no client offset. */
		SLATE_ARGUMENT(bool, bFramed)
		// Esc was pressed while the window had the keyboard.
		SLATE_EVENT(FSimpleDelegate, OnEscape)
		/* A key the window answers itself (FMwUiWindowDesc::OnKey): the journal book closes on J, which the pawn
		   never sees while a modal window holds the input (runtime step 27 portion 3). */
		SLATE_ARGUMENT(TFunction<FReply(const FKeyEvent&)>, OnKey)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	// The box of the stack whose padding places this window.
	void SetHolder(const TSharedPtr<SBox>& InHolder);
	void SetPosition(const FVector2D& InPosition);
	FVector2D GetPosition() const { return Position; }
	FVector2D GetWindowSize() const { return WindowSize; }
	FVector2D GetContentSize() const;
	FVector2D GetContentDesiredSize() const;
	TSharedPtr<class SWidget> GetContent() const { return Content; }

	// The head block: 4 px inside the frame, 20 px tall (HB_ALL of the skin).
	static constexpr float HeadTop = 4.0f;
	static constexpr float HeadHeight = 20.0f;
	// The client area of MW_Window: offset 8 28, 8 px from the sides and the bottom.
	static constexpr float ClientLeft = 8.0f;
	static constexpr float ClientTop = 28.0f;

	virtual bool SupportsKeyboardFocus() const override { return true; }
	// Esc closes the window: the preview reaches the window before the widget inside it has the key.
	virtual FReply OnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;

private:
	TSharedPtr<const FMwUiTheme> Theme;
	TSharedPtr<class SWidget> Content;
	TSharedPtr<SBox> Holder;
	FVector2D Position = FVector2D::ZeroVector;
	FVector2D WindowSize = FVector2D(320.0, 240.0);
	FSimpleDelegate OnEscape;
	TFunction<FReply(const FKeyEvent&)> OnKey;
	// False for a window that is only its content (the journal book).
	bool bFramed = true;
	// Dragging the head block: where the pointer was in the window when the button went down.
	bool bDragging = false;
	FVector2D DragGrab = FVector2D::ZeroVector;
};
