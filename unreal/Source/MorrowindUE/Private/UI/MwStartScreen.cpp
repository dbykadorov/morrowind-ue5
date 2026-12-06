/* MwStartScreen.cpp */
#include "UI/MwStartScreen.h"

#include "Data/MwCachePaths.h"
#include "Data/MwDataFiles.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "MwLog.h"
#include "Rendering/DrawElements.h"
#include "Styling/SlateBrush.h"
#include "Game/MwGameInstance.h"
#include "Game/MwGameMode.h"
#include "UI/MwMainMenu.h"
#include "UI/MwSaveLoadWindow.h"
#include "UI/MwUiAssets.h"
#include "UI/MwUiTheme.h"
#include "UI/MwUiSubsystem.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "World/MwSaveGame.h"
#include "World/MwSound.h"

namespace
{
	/* The picture behind the buttons, drawn the way the loading screen draws its splash (UI/MwUiHud.cpp): the
	 viewport is filled and the overflow of one axis is cut, so the picture keeps its aspect - OpenMW's
	 `stretch menu background = false`. It is written here rather than borrowed from the loading screen because
	 the start screen is a layer of its own, not the loading screen with buttons on it. */
	class SMwStartBackground : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SMwStartBackground) {}
			SLATE_ARGUMENT(TWeakObjectPtr<UTexture2D>, Texture)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs)
		{
			Texture = InArgs._Texture;
			// The background takes no pointer: only the buttons under it answer the mouse.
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
			FSlateDrawElement::MakeBox(OutDrawElements, LayerId,
				AllottedGeometry.ToPaintGeometry(FVector2f(TexW * Zoom, TexH * Zoom),
					FSlateLayoutTransform(FVector2f((W - TexW * Zoom) * 0.5f, (H - TexH * Zoom) * 0.5f))),
				&Brush);
			return LayerId + 1;
		}

	private:
		TWeakObjectPtr<UTexture2D> Texture;
	};
}

const TArray<MwStart::FStartButtonDef>& MwStart::Buttons()
{
	/* Spec 4, top to bottom. The game has no texture for Continue: menu_return carries the word Return, so the
	 button of the newest save is the text button of runtime step 21 at the same 128x64 size - the choice the
	 specification leaves to the executor. The other three are the textures of Morrowind.bsa the main menu of
	 step 39 uses. */
	static const TArray<FStartButtonDef> Defs = {
		{ TEXT("continue"), TEXT("Continue"), TEXT("") },
		{ TEXT("newgame"), TEXT("New Game"), TEXT("menu_newgame") },
		{ TEXT("load"), TEXT("Load"), TEXT("menu_loadgame") },
		{ TEXT("exit"), TEXT("Exit"), TEXT("menu_exitgame") },
	};
	return Defs;
}

bool MwStart::ShouldShowMenu(const TCHAR* CommandLine)
{
	// -MWMenu wins over everything: the acceptance runs of step 40 carry commands and still want the screen.
	if (FParse::Param(CommandLine, TEXT("MWMenu")))
	{
		return true;
	}
	if (FParse::Param(CommandLine, TEXT("MWNoMenu")))
	{
		return false;
	}
	FString Value;
	// A start cell or console commands mean a run that wants the world, not a player at a screen.
	if (FParse::Value(CommandLine, TEXT("MWStart="), Value, false) && !Value.IsEmpty())
	{
		return false;
	}
	if (FParse::Value(CommandLine, TEXT("ExecCmds="), Value, false) && !Value.IsEmpty())
	{
		return false;
	}
	return true;
}

FString MwStart::ContinueSlot(const TArray<MwSaveGame::FSlotInfo>& Slots)
{
	return Slots.Num() > 0 ? Slots[0].Slot : FString();
}

FString MwStart::ContinueSlot()
{
	return ContinueSlot(MwSaveGame::ListSlots());
}

FString MwStart::TitleMusicFile(const FMwDataFiles& Files)
{
	/* Music/Special/morrowind title.mp3 of the Data Files. The name is looked up, not spelled out, so a folder
	 that writes the file differently still plays: the title track is the one of Music/Special whose name says
	 title. */
	for (const FString& Name : Files.List(TEXT("music/special"), TEXT("mp3")))
	{
		if (Name.Contains(TEXT("title")))
		{
			return Name;
		}
	}
	return FString();
}

void MwStart::CloseScreen(UWorld* World)
{
	UMwUiSubsystem* Ui = World ? UMwUiSubsystem::Get(World) : nullptr;
	UMwGameInstance* Instance = World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
	if (Ui != nullptr)
	{
		Ui->CloseStartScreen();
	}
	if (Instance != nullptr)
	{
		Instance->EndStartScreen();
		UMwSoundSubsystem* Sound = Instance->GetSubsystem<UMwSoundSubsystem>();
		if (Sound != nullptr)
		{
			Sound->StopTitleMusic();
		}
	}
}

/* The load of a slot reads the content files of the run (World/MwSaveGame.cpp CheckSlot and ApplySlot), and the
   start screen does not build the content before it is shown: the button that loads a slot builds it first. */
void EnsureContentForLoad(UWorld* World)
{
	UMwGameInstance* Instance = World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
	if (Instance == nullptr || Instance->Content.IsValid())
	{
		return;
	}
	const FMwCachePaths Paths = FMwCachePaths::FromCommandLine(FCommandLine::Get());
	if (!Instance->EnsureContent(Paths.ContentFiles))
	{
		UE_LOG(LogMw, Warning, TEXT("start screen: the content of the load is not built: %s"), *Instance->ContentError);
	}
}

bool MwStart::LoadSlotWithScreen(UWorld* World, const MwSaveGame::FSlotCheck& Check, FString& Message)
{
	UMwGameInstance* Instance = World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
	UMwUiSubsystem* Ui = World ? UMwUiSubsystem::Get(World) : nullptr;
	const bool bScreenWasOpen = Instance != nullptr && Instance->StartScreenOpen();
	if (bScreenWasOpen)
	{
		// Any load of a slot leaves the screen: the world of the slot is the world the player is in now.
		CloseScreen(World);
	}
	const bool bLoaded = MwSaveGame::ApplySlot(World, Check, Message);
	if (!bLoaded && bScreenWasOpen)
	{
		// The load did not happen: the screen is put back, with the reason of the failure on the hud.
		UE_LOG(LogMw, Warning, TEXT("start screen: the load did not start, the screen is back"));
		if (Ui != nullptr)
		{
			Ui->OpenStartScreen();
		}
	}
	return bLoaded;
}

bool MwStart::Press(UWorld* World, const FString& Name)
{
	UMwUiSubsystem* Ui = World ? UMwUiSubsystem::Get(World) : nullptr;
	UMwGameInstance* Instance = World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
	if (Ui == nullptr || Instance == nullptr)
	{
		UE_LOG(LogMw, Warning, TEXT("start screen: no ui subsystem or no game instance to answer '%s'"), *Name);
		return false;
	}
	const FStartButtonDef* Def = nullptr;
	for (const FStartButtonDef& Candidate : Buttons())
	{
		if (Candidate.Name.Equals(Name, ESearchCase::IgnoreCase))
		{
			Def = &Candidate;
			break;
		}
	}
	if (Def == nullptr)
	{
		UE_LOG(LogMw, Warning, TEXT("start screen: no button '%s'"), *Name);
		return false;
	}
	UE_LOG(LogMw, Display, TEXT("start screen: button %s"), *Def->Name);

	if (Def->Name == TEXT("continue"))
	{
		EnsureContentForLoad(World);
		const FString Slot = ContinueSlot();
		if (Slot.IsEmpty())
		{
			UE_LOG(LogMw, Warning, TEXT("start screen: there is no save to continue, the button is not built"));
			return false;
		}
		/* Spec 4: the newest slot is read and checked before anything of the world changes. A slot of another
		load order goes to the same window the load dialog uses; a slot that does not read is a message and the
		screen stays where it is. */
		const MwSaveGame::FSlotCheck Check = MwSaveGame::CheckSlot(World, Slot);
		if (Check.Result == MwSaveGame::ESlotCheck::Unreadable)
		{
			UE_LOG(LogMw, Warning, TEXT("start screen: the newest save %s does not read: %s"), *Slot, *Check.Error);
			Ui->ShowMessage(FString::Printf(TEXT("The load failed: %s"), *Check.Error));
			return false;
		}
		if (!Check.BlockedReason.IsEmpty())
		{
			UE_LOG(LogMw, Warning, TEXT("start screen: cannot continue %s: %s"), *Slot, *Check.BlockedReason);
			Ui->ShowMessage(FString::Printf(TEXT("Cannot load: %s"), *Check.BlockedReason));
			return false;
		}
		if (Check.Result == MwSaveGame::ESlotCheck::Mismatch)
		{
			UE_LOG(LogMw, Display, TEXT("start screen: %s was made with other content files, the load window asks"),
				*Slot);
			MwSaveLoad::OpenPluginWarning(World, Slot);
			return true;
		}
		UE_LOG(LogMw, Display, TEXT("start screen: continue loads %s saved at %s"), *Slot, *Check.Snapshot.Header.SavedAt);
		FString Message;
		if (!LoadSlotWithScreen(World, Check, Message))
		{
			UE_LOG(LogMw, Warning, TEXT("start screen: the load of %s failed: %s"), *Slot, *Message);
			Ui->ShowMessage(Message);
		}
		return true;
	}

	if (Def->Name == TEXT("newgame"))
	{
		/* Spec 4: no confirmation, there is nothing to lose at a start screen. The world of the screen was never
		built, so the new game is the start the game mode would take without the screen: PickTarget puts the player
		at the exit door of the Census and Excise Office (runtime step 26 portion 1). A load that was cancelled
		touched nothing of the world either, so the world is still clean. */
		UE_LOG(LogMw, Display, TEXT("start screen: new game, the world starts at the beginning of the scene"));
		CloseScreen(World);
		AMwGameMode* Mode = Cast<AMwGameMode>(World->GetAuthGameMode());
		if (Mode == nullptr)
		{
			UE_LOG(LogMw, Warning, TEXT("start screen: no game mode to start the world on"));
			return false;
		}
		Mode->StartWorld();
		return true;
	}

	if (Def->Name == TEXT("load"))
	{
		// The dialog of step 39 over the screen; Esc or Cancel closes it and the screen is still there.
		EnsureContentForLoad(World);
		UE_LOG(LogMw, Display, TEXT("start screen: the load window opens over the screen"));
		return MwSaveLoad::OpenLoadWindow(World);
	}

	if (Def->Name == TEXT("exit"))
	{
		UE_LOG(LogMw, Display, TEXT("start screen: exit asked, the game closes without a confirmation"));
		FPlatformMisc::RequestExit(false, TEXT("mw.start_menu exit"));
		return true;
	}
	return false;
}

void SMwStartScreen::Construct(const FArguments& InArgs)
{
	Theme = InArgs._Theme;
	UWorld* World = InArgs._World;
	UTexture2D* Picture = InArgs._Splash;
	Splash = InArgs._SplashName;

	TSharedRef<SVerticalBox> Column = SNew(SVerticalBox);
	const TArray<MwStart::FStartButtonDef>& Defs = MwStart::Buttons();
	for (int32 I = 0; I < Defs.Num(); ++I)
	{
		const MwStart::FStartButtonDef& Def = Defs[I];
		if (Def.Name == TEXT("continue") && MwStart::ContinueSlot().IsEmpty())
		{
			// Spec 4: no save, no Continue button.
			UE_LOG(LogMw, Display, TEXT("start screen: no save to continue, the Continue button is not built"));
			continue;
		}
		const FString Name = Def.Name;
		Column->AddSlot().AutoHeight().Padding(0.0f, I == 0 ? 2.0f : 0.0f, 0.0f, 2.0f)
		[
			SNew(SBox).WidthOverride(MwMenu::ButtonWidth).HeightOverride(MwMenu::ButtonHeight)
			[
				SNew(SMwMenuButton)
				.Theme(Theme)
				.Texture(Def.Texture)
				.Text(FText::FromString(Def.Caption))
				.Width(MwMenu::ButtonWidth)
				.Height(MwMenu::ButtonHeight)
				.Plain(Def.Texture.IsEmpty())
				.OnClicked(FSimpleDelegate::CreateLambda([World, Name]() { MwStart::Press(World, Name); }))
			]
		];
		++BuiltButtons;
	}

	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()
		[
			SNew(SMwStartBackground).Texture(Picture)
		]
		+ SOverlay::Slot()
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
		[
			Column
		]
	];
	SetVisibility(EVisibility::SelfHitTestInvisible);
}
