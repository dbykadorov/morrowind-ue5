/* MwMainMenu.cpp */
#include "UI/MwMainMenu.h"

#include "Data/MwStartState.h"
#include "Data/MwCoords.h"
#include "Engine/World.h"
#include "Game/MwGameInstance.h"
#include "Game/MwGameMode.h"
#include "HAL/PlatformMisc.h"
#include "MwLog.h"
#include "Rendering/DrawElements.h"
#include "UI/MwSaveLoadWindow.h"
#include "UI/SMwText.h"
#include "UI/MwUiSubsystem.h"
#include "UI/MwUiTheme.h"
#include "UI/MwUiWidgets.h"
#include "UI/MwUiWindow.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "World/MwWorldState.h"

/* The button of the main menu and of the start screen is declared in UI/MwMainMenu.h: both menus stack the same
   128x64 buttons, so the widget is written once. */

void SMwMenuButton::Construct(const FArguments& InArgs)
{
	Theme = InArgs._Theme;
	Texture = InArgs._Texture;
	Width = InArgs._Width;
	Height = InArgs._Height;
	OnClicked = InArgs._OnClicked;
	bImage = Theme.IsValid() && !Texture.IsEmpty() && FMwUiTheme::Drawable(Theme->Image(Texture));
	if (!bImage && InArgs._Plain && Theme.IsValid())
	{
		Label = Theme->MakeText(InArgs._Text, Theme->Text(), 2);
		ChildSlot
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			Label.ToSharedRef()
		];
	}
	else if (!bImage)
	{
		// No texture of the game: the text button of step 21 (menu_button_frame_* and the game's font).
		ChildSlot[
			SNew(SMwButton)
			.Theme(Theme)
			.Text(InArgs._Text)
			.Height(24.0f)
			.MinWidth(Width)
			.OnClicked(OnClicked)
		];
	}
}

void SMwMenuButton::UpdateLabel() const
{
	if (Label.IsValid() && Theme.IsValid())
	{
		Label->SetColor(bPressed ? Theme->TextPressed() : (bHovered ? Theme->TextHover() : Theme->Text()));
	}
}

FReply SMwMenuButton::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	bPressed = true;
	UpdateLabel();
	return FReply::Handled();
}

FReply SMwMenuButton::OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event)
{
	// A click that started on this button and ended on it: the state of the skin's pushed button.
	if (bPressed)
	{
		OnClicked.ExecuteIfBound();
	}
	bPressed = false;
	UpdateLabel();
	return FReply::Handled();
}

FReply SMwMenuButton::OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event)
{
	bHovered = true;
	UpdateLabel();
	return FReply::Handled();
}

void SMwMenuButton::OnMouseLeave(const FPointerEvent& Event)
{
	bHovered = false;
	bPressed = false;
	UpdateLabel();
}

FReply SMwMenuButton::OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if (Event.GetKey() == EKeys::Enter || Event.GetKey() == EKeys::SpaceBar)
	{
		OnClicked.ExecuteIfBound();
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

FVector2D SMwMenuButton::ComputeDesiredSize(float LayoutScaleMultiplier) const
{
	return (bImage || Label.IsValid()) ? FVector2D(Width, Height) : FVector2D(Width, 24.0f);
}

int32 SMwMenuButton::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle,
	bool bParentEnabled) const
{
	if (!bImage || !Theme.IsValid())
	{
		// The text button of step 21 is a child of this widget: without the base paint it would never be drawn.
		return SCompoundWidget::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle,
			bParentEnabled);
	}
	const FString State = bPressed ? Texture + TEXT("_pressed") : (bHovered ? Texture + TEXT("_over") : Texture);
	const FSlateBrush* Brush = Theme->Image(State);
	if (!FMwUiTheme::Drawable(Brush))
	{
		Brush = Theme->Image(Texture);
	}
	if (FMwUiTheme::Drawable(Brush))
	{
		FSlateDrawElement::MakeBox(OutDrawElements, LayerId, AllottedGeometry.ToPaintGeometry(), Brush);
	}
	return LayerId + 1;
}

const TArray<MwMenu::FButtonDef>& MwMenu::Buttons()
{
	// The order of spec 6.4, top to bottom. The texture names are the files of Morrowind.bsa (textures/menu_*.dds,
	// 128x64 each); they are the ones OpenMW's MMMainMenu names.
	static const TArray<FButtonDef> Defs = {
		{ TEXT("return"), TEXT("Return"), TEXT("menu_return") },
		{ TEXT("newgame"), TEXT("New Game"), TEXT("menu_newgame") },
		{ TEXT("save"), TEXT("Save"), TEXT("menu_savegame") },
		{ TEXT("load"), TEXT("Load"), TEXT("menu_loadgame") },
		{ TEXT("exit"), TEXT("Exit"), TEXT("menu_exitgame") },
	};
	return Defs;
}

const MwMenu::FButtonDef* MwMenu::FindButton(const FString& Name)
{	for (const FButtonDef& Def : Buttons())
	{
		if (Def.Name.Equals(Name, ESearchCase::IgnoreCase))
		{
			return &Def;
		}
	}
	return nullptr;
}

bool MwMenu::HasTexture(const FMwUiTheme& Theme, const FButtonDef& Def)
{
	return FMwUiTheme::Drawable(Theme.Image(Def.Texture));
}

/* The window of the menu is 300x360 (UI/MwUiSubsystem.cpp OpenMainMenu). MW_Window puts its client area 28 px
   below the top of the window and 8 px above the bottom (MwUiWindow.h ClientTop and ClientLeft), so the content
   has 324 px of height. Five buttons of the game are 128x64 each: 320 px. Portion S5 gave every button 6 px of
   padding above it, which asks for 350 px, and the last one - Exit - was cut by the bottom of the window.
   The main menu of the original stacks its buttons one under another, so the row of them is 320 px with 2 px of
   margin at the top and the same 2 px at the bottom. */
namespace
{
	constexpr float MenuTopMargin = 2.0f;
	constexpr float MenuClientHeight = 360.0f - SMwWindow::ClientTop - SMwWindow::ClientLeft;
	/* The five buttons and the two margins must fit the client of the window, or the last button is cut. */
	static_assert(5 * static_cast<int32>(MwMenu::ButtonHeight) + 2 * static_cast<int32>(MenuTopMargin)
		<= static_cast<int32>(MenuClientHeight),
		"the main menu window is too small for its five buttons");
}

TSharedRef<SWidget> MwMenu::BuildContent(UMwUiSubsystem* Ui, UWorld* World)
{
	const TSharedPtr<const FMwUiTheme> Theme = Ui ? Ui->ThemeShared() : nullptr;
	TSharedRef<SVerticalBox> Column = SNew(SVerticalBox);
	for (int32 I = 0; I < Buttons().Num(); ++I)
	{
		const FButtonDef& Def = Buttons()[I];
		const FString Name = Def.Name;
		Column->AddSlot().AutoHeight().Padding(0.0f, I == 0 ? MenuTopMargin : 0.0f, 0.0f, 0.0f)
		[
			SNew(SBox).WidthOverride(MwMenu::ButtonWidth).HeightOverride(MwMenu::ButtonHeight)
			[
				SNew(SMwMenuButton)
				.Theme(Theme)
				.Texture(Def.Texture)
				.Text(FText::FromString(Def.Caption))
				.Width(MwMenu::ButtonWidth)
				.Height(MwMenu::ButtonHeight)
				.OnClicked(FSimpleDelegate::CreateLambda([World, Name]() { MwMenu::Press(World, Name); }))
			]
		];
	}
	return Column;
}

bool MwMenu::StartNewGame(UWorld* World)
{
	UMwGameInstance* Instance = World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
	UMwWorldState* State = World ? UMwWorldState::Get(World) : nullptr;
	if (Instance == nullptr || State == nullptr)
	{
		UE_LOG(LogMw, Warning, TEXT("menu: new game needs a game instance and a world state"));
		return false;
	}
	// The windows go first: the pause of the menu ends with them (spec 9 point 7).
	if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World))
	{
		Ui->CloseAll();
	}
	/* The state of a new game: the same function a quest run uses between quests and a load uses before it puts
	   the file of a slot on top of the world (World/MwWorldState.cpp ResetToWorldStart -> Clear, SeedAfterCharGen,
	   ResetGlobalScripts + AddStartup). */
	State->ResetToWorldStart(Instance->Content.Get());

	const AMwGameMode* Mode = World->GetAuthGameMode<AMwGameMode>();
	FMwTravelTarget Target;
	if (Mode != nullptr && Mode->HasScene())
	{
		const FMwStartState& Start = State->StartAfterCharGen();
		if (Start.bValid)
		{
			Target = MwTravelTargetFor(Mode->GetScene().Index, Start.Cell);
			if (Target.Kind != EMwCellKind::None)
			{
				Target.PosMw = Start.Pos;
				Target.RotDeg = FVector(0.0, 0.0, FMath::RadiansToDegrees(Start.FacingRad));
			}
		}
		if (Target.Kind == EMwCellKind::None)
		{
		 Target.Kind = EMwCellKind::Exterior;
		 Target.Grid = MwCoords::GridOf(Mode->GetScene().PlayerStartMw);
		 Target.PosMw = Mode->GetScene().PlayerStartMw;
		 Target.RotDeg = FVector(0.0, 0.0, Mode->GetScene().PlayerRotZ);
		}
	}
	if (Target.Kind == EMwCellKind::None)
	{
		UE_LOG(LogMw, Warning, TEXT("menu: new game has no cell to travel to"));
		return false;
	}
	// The clock and the scripts stand while the cells of the new cell are built, as a load does.
	Instance->BeginLoadPause(World);
	Instance->Travel(World, Target);
	const FString Where = Target.Name.IsEmpty()
		? FString::Printf(TEXT("%d,%d"), Target.Grid.X, Target.Grid.Y)
		: Target.Name;
	UE_LOG(LogMw, Display, TEXT("menu: new game, the world is back to the start and the player travels to %s"),
		*Where);
	return true;
}

bool MwMenu::Press(UWorld* World, const FString& Name)
{
	const FButtonDef* Def = FindButton(Name);
	if (Def == nullptr)
	{
		UE_LOG(LogMw, Warning, TEXT("menu: no button '%s'"), *Name);
		return false;
	}
	UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
	if (Ui == nullptr)
	{
		UE_LOG(LogMw, Warning, TEXT("menu: no ui subsystem to answer '%s'"), *Name);
		return false;
	}
	UE_LOG(LogMw, Display, TEXT("menu: button %s"), *Def->Name);
	if (Def->Name == TEXT("return"))
	{
		Ui->CloseMainMenu();
		return true;
	}
	if (Def->Name == TEXT("save"))
	{
	 MwSaveLoad::OpenSaveWindow(World);
		return true;
	}
	if (Def->Name == TEXT("load"))
	{
		MwSaveLoad::OpenLoadWindow(World);
		return true;
	}
	if (Def->Name == TEXT("newgame"))
	{
		Ui->ShowMessageBox(FText::FromString(TEXT("Start a new game? Everything that is not saved is lost.")),
			{ TEXT("New Game"), TEXT("Cancel") },
			[World](int32 Answer)
			{
				if (Answer == 0)
				{
					MwMenu::StartNewGame(World);
				}
			});
		return true;
	}
	if (Def->Name == TEXT("exit"))
	{
		Ui->ShowMessageBox(FText::FromString(TEXT("Leave the game?")),
			{ TEXT("Exit"), TEXT("Cancel") },
			[](int32 Answer)
			{
				if (Answer == 0)
				{
					UE_LOG(LogMw, Display, TEXT("menu: exit asked, the game closes"));
					FPlatformMisc::RequestExit(false, TEXT("mw.menu exit"));
				}
			});
		return true;
	}
	return false;
}
