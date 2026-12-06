// Copyright (c) Morrowind Contributors. See LICENSE.

// Roadmap stage 9, portion S5 (docs/design/2026-11-17-runtime-step39-save-design.md 6.4, 9 point 7): the main
// menu of the game, the window Esc opens. It is built on the elements of runtime step 21 (UI/MwUiSubsystem.h,
// UI/MwUiWidgets.h) and the buttons are the textures of the original main menu (menu_return, menu_newgame,
// menu_savegame, menu_loadgame, menu_exitgame, each 128x64 in Morrowind.bsa, with the _over and _pressed states).
// The menu is the owner of the pause of the world: while it or one of its dialogs is in the stack of windows the
// clock, the weather and the scripts stand (Game/MwGameInstance.cpp, World/MwWorldSubsystem.cpp).

#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SWidget.h"

class UWorld;
class FMwUiTheme;
class UMwUiSubsystem;
class SMwText;

namespace MwMenu
{
	/* The size of a button of the main menu of the game: the textures textures/menu_*.dds of Morrowind.bsa are
	   128x64 each. The start screen of runtime step 40 (UI/MwStartScreen.h) stacks its buttons with the same
	   numbers, so the two menus share one button size and one button widget. */
	static constexpr float ButtonWidth = 128.0f;
	static constexpr float ButtonHeight = 64.0f;

	/* One button of the menu. `Name` is what mw.menu press=<name> and a test use; `Caption` is the text a button
	   shows when Data Files has no texture of the game; `Texture` is the name MwUiTheme loads from Data Files. */
	struct FButtonDef
	{
		FString Name;
		FString Caption;
		FString Texture;
	};

	// The five buttons of spec 6.4, top to bottom.
	const TArray<FButtonDef>& Buttons();
	// The def of one button by name, case-insensitive; null when the name is not a button of the menu.
	const FButtonDef* FindButton(const FString& Name);
	// True when the theme can draw the texture of this button (Data Files has it and the render thread took it).
	bool HasTexture(const FMwUiTheme& Theme, const FButtonDef& Def);

	/* The content of the menu window: the five buttons stacked in the middle. Called by
	 UMwUiSubsystem::OpenMainMenu and by a test that wants the layout without a viewport. */
	TSharedRef<SWidget> BuildContent(UMwUiSubsystem* Ui, UWorld* World);

	/* What a button does, by name: Return closes the menu, New game asks and restarts the world, Save and Load
	 open the dialogs of UI/MwSaveLoadWindow.h, Exit asks and closes the game. mw.menu press=<name> uses it, so the
	 owner can check the menu without a mouse. */
	bool Press(UWorld* World, const FString& Name);

	/* The new game of spec 6.4: the same path the game takes after character creation (runtime step 26 portion 1).
	 UMwWorldState::ResetToWorldStart puts the world back to the state config/start_after_chargen.json describes,
	 and UMwGameInstance::Travel moves the player to the cell the exit door of the office leaves it in - the target
	 AMwGameMode::PickTarget picks at the start of a new game. */
	bool StartNewGame(UWorld* World);
}

/* One button of a menu of the game (spec 6.4 of step 39 and spec 4 of step 40): the texture of the original game
   when Data Files has it, the text button of runtime step 21 when it does not. The three states of the original
   are the three textures of the BSA: menu_return, menu_return_over, menu_return_pressed.

   The texture is asked for in every paint, the way SMwPieceFrame does: a brush kept as a member would point at a
   texture the render thread has not made yet, and MakeBox dereferences that resource (the crash the theme prewarm
   of step 21 was written against). UI/MwMainMenu.cpp and UI/MwStartScreen.cpp build their buttons with this one
   widget, so neither menu repeats the other.

   A button whose Texture Data Files does not have falls back to SMwButton of the same width: that is how the
   Continue button of the start screen is drawn, since the game has no texture for it. */
class SMwMenuButton : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SMwMenuButton)
		: _Width(MwMenu::ButtonWidth), _Height(MwMenu::ButtonHeight), _Plain(false)
	{}
		SLATE_ARGUMENT(TSharedPtr<const FMwUiTheme>, Theme)
		SLATE_ARGUMENT(FString, Texture)
		SLATE_ARGUMENT(FText, Text)
		SLATE_ARGUMENT(float, Width)
		SLATE_ARGUMENT(float, Height)
		/* Runtime step 40: a button with no texture of the game drawn as the bare word in the game's font, twice
		 its size, in the colours of the text (normal, normal_over, normal_pressed) - the Continue button of the
		 start screen, which then sits among the gold words of menu_* without the frame of a step 21 button. */
		SLATE_ARGUMENT(bool, Plain)
		SLATE_EVENT(FSimpleDelegate, OnClicked)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual void OnMouseLeave(const FPointerEvent& Event) override;
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override;

protected:
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
		bool bParentEnabled) const override;

private:
	TSharedPtr<const FMwUiTheme> Theme;
	FString Texture;
	FSimpleDelegate OnClicked;
	float Width = MwMenu::ButtonWidth;
	float Height = MwMenu::ButtonHeight;
	// False when Data Files has no texture of this button: then the SMwButton child draws it.
	bool bImage = false;
	// The bare word of Plain, recoloured by the state of the mouse.
	TSharedPtr<class SMwText> Label;
	void UpdateLabel() const;
	mutable bool bHovered = false;
	mutable bool bPressed = false;
};
