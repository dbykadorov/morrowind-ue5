/* MwSaveLoadWindow.cpp */
#include "UI/MwSaveLoadWindow.h"

#include "Data/MwBitmapFont.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "MwLog.h"
#include "UI/MwUiSubsystem.h"
#include "UI/MwUiTheme.h"
#include "UI/MwUiWidgets.h"
#include "UI/MwUiWindow.h"
#include "UI/MwStartScreen.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "World/MwSaveGame.h"
#include "World/MwWorldSubsystem.h"

namespace
{
	/* The dialog of the window that is open now. Like SMwCellList::Current, it is one object per process: the
	 window of the stack is the only one of its kind at a time, and mw.ui_shot and the tests read the list through
	 it. */
	TSharedPtr<FMwUiSaveLoadDialog> CurrentDialog;

	FEditableTextBoxStyle& NameStyle(const TSharedPtr<const FMwUiTheme>& Theme)
	{
		static FEditableTextBoxStyle Style;
		static bool bSet = false;
		if (!bSet && Theme.IsValid())
		{
			Style.SetForegroundColor(Theme->Text());
			Style.SetFocusedForegroundColor(Theme->TextHover());
			Style.SetBackgroundColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.6f));
			Style.TextStyle.ColorAndOpacity = FSlateColor(Theme->Text());
			Style.TextStyle.HighlightColor = FSlateColor(Theme->TextSelected());
			Style.Padding = FMargin(4.0f, 2.0f);
			bSet = true;
		}
		return Style;
	}

	TSharedRef<SMwButton> MakeButton(const TSharedPtr<const FMwUiTheme>& Theme, const FString& Text,
		const FSimpleDelegate& OnClicked)
	{
		return SNew(SMwButton).Theme(Theme).Text(FText::FromString(Text)).Height(24.0f).MinWidth(90.0f)
			.OnClicked(OnClicked);
	}

	/* The size of the two dialogs. The load window of S5 was 460 px wide and the longest row of its list needed
	 764 px: the text ran under the scrollbar and out of the window. 640 px is under 70% of the 1280 px viewport
	 the acceptance runs at (spec 6.4 gives the load dialog the wider of the two). */
	constexpr float SaveWindowWidth = 520.0f;
	constexpr float LoadWindowWidth = 640.0f;
	constexpr float DialogHeight = 320.0f;

	/* The width of the part of SMwList a row is drawn in (UI/MwUiWidgets.cpp OnPaint): the client of the window
	 (8 px of MW_Window on each side, MwUiWindow.h), less the thin frame of the list (3 px) and the 20 px column
	 of the scrollbar. */
	float MwRowAreaWidth(float WindowWidth)
	{
		return FMath::Max(0.0f, WindowWidth - 2.0f * SMwWindow::ClientLeft - 2.0f * 3.0f - 20.0f);
	}

	/* The last characters of a row that fit in that width, with the ellipsis the task asks for when something is
	 cut. Measured with the advances of the bitmap face, the same numbers MwLayoutText lays the glyphs out with. */
	FString MwClipRow(const TSharedPtr<const FMwUiTheme>& Theme, const FString& Text, float MaxWidth)
	{
		const FMwBitmapFont* Face = Theme.IsValid() ? Theme->Face() : nullptr;
		if (Face == nullptr || MaxWidth <= 0.0f)
		{
			return Text;
		}
		FMwTextLayoutOptions Options;
		Options.Scale = 1;
		if (MwLayoutText(*Face, Text, Options).TextWidth <= MaxWidth)
		{
			return Text;
		}
		const FString Ellipsis = TEXT("...");
		for (int32 Cut = Text.Len() - 1; Cut >= 0; --Cut)
		{
			const FString Try = Text.Left(Cut) + Ellipsis;
			if (MwLayoutText(*Face, Try, Options).TextWidth <= MaxWidth)
			{
				return Try;
			}
		}
		return Ellipsis;
	}
}

FMwUiSaveLoadDialog::FMwUiSaveLoadDialog(UWorld* InWorld, EMode InMode)
	: World(InWorld), Mode(InMode)
{
	UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
	Theme = Ui ? Ui->ThemeShared() : nullptr;
}

FString FMwUiSaveLoadDialog::RowText(const MwSaveGame::FSlotInfo& Info, EMode Mode)
{
	if (Mode == EMode::Save)
	{
		// The save dialog of OpenMW names the slot and says where and when it was made; the name is what the
		// player writes, the rest is the reminder of what is already there.
		return FString::Printf(TEXT("%s  %s  %s"), *Info.Slot, *Info.CellKey, *Info.GameDate);
	}
	// Spec 6.4: the row of the load list carries the name, the cell, the game date and the real time.
	return FString::Printf(TEXT("%s  %s (%s)  %s  %s"), *Info.Slot, *Info.CellKey, *Info.CellName,
		*Info.GameDate, *Info.SavedAt);
}

/* What the list of the load window shows. The key of the cell and its name are the same cell twice when the
   save was made in a cell the content files do not name (the frames of S5 read -2,-9 (-2,-9)), so the row keeps
   one of them: the name when there is one and it differs from the key, the key otherwise. */
FString FMwUiSaveLoadDialog::CellLabel(const MwSaveGame::FSlotInfo& Info)
{
	if (Info.CellName.IsEmpty() || Info.CellName == Info.CellKey)
	{
		return Info.CellKey;
	}
	return Info.CellName;
}

FString FMwUiSaveLoadDialog::DisplayRow(const MwSaveGame::FSlotInfo& Info, EMode Mode)
{
	if (Mode == EMode::Save)
	{
		return RowText(Info, Mode);
	}
	return FString::Printf(TEXT("%s  %s  %s  %s"), *Info.Slot, *CellLabel(Info), *Info.GameDate, *Info.SavedAt);
}

void FMwUiSaveLoadDialog::RefreshSlots()
{	Slots = MwSaveGame::ListSlots();
	Rows.Reset();
	for (const MwSaveGame::FSlotInfo& Info : Slots)
	{
		Rows.Add(MakeShared<FString>(MwClipRow(Theme, DisplayRow(Info, Mode), ListAreaWidth)));
	}
	if (List.IsValid())
	{
		List->SetItems(Rows);
		List->SetSelection(Selected >= 0 && Selected < Rows.Num() ? Selected : INDEX_NONE);
	}
	UE_LOG(LogMw, Display, TEXT("save load window: %d slot(s) in %s"), Slots.Num(), *MwSaveGame::SaveDirectory());
}

FString FMwUiSaveLoadDialog::SlotName() const
{
	/* The load dialog has no field of the name: the slot to load is the row the player picked. mw.ui_press and
	 the buttons of the save dialog both go through SetSlotName, so one member carries the choice of both. */
	if (Mode == EMode::Load)
	{
		return ChosenSlot;
	}
	return NameField.IsValid() ? NameField->GetText().ToString() : ChosenSlot;
}

void FMwUiSaveLoadDialog::SetSlotName(const FString& Name)
{
	ChosenSlot = Name;
	if (NameField.IsValid())
	{
		NameField->SetText(FText::FromString(Name));
	}
}

TSharedRef<SWidget> FMwUiSaveLoadDialog::BuildContent()
{
	RefreshSlots();
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	Box->AddSlot().FillHeight(1.0f).Padding(0.0f, 0.0f, 0.0f, 8.0f)
	[
		SAssignNew(List, SMwList).Theme(Theme).TextScale(1).Items(Rows)
		.OnActivate(FSimpleDelegate::CreateLambda([this]() {
			const int32 At = List.IsValid() ? List->GetSelection() : INDEX_NONE;
			if (At >= 0 && At < Slots.Num())
			{
				Selected = At;
				SetSlotName(Slots[At].Slot);
				UE_LOG(LogMw, Display, TEXT("save load window: row %d is slot %s"), At, *Slots[At].Slot);
			}
		}))
	];
	/* Spec 6.4 keeps the field of the name in the save dialog: the player writes the slot to write. The load
	   dialog reads the slot from the row that is picked, so it has no field of its own - in the frames of S5 the
	   empty Slot name line took the place of a row of the list. */
	if (Mode == EMode::Save)
	{
		Box->AddSlot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 8.0f)
		[
			SAssignNew(NameField, SEditableTextBox)
			.Style(&NameStyle(Theme))
			.HintText(FText::FromString(TEXT("Slot name")))
		];
	}
	Box->AddSlot().AutoHeight()
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 6.0f, 0.0f)
		[
			MakeButton(Theme, Mode == EMode::Save ? TEXT("Save") : TEXT("Load"),
				FSimpleDelegate::CreateLambda([this]() { Mode == EMode::Save ? OnSave() : OnLoad(); }))
		]
		+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 6.0f, 0.0f)
		[
			MakeButton(Theme, TEXT("Delete"), FSimpleDelegate::CreateLambda([this]() { OnDelete(); }))
		]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			MakeButton(Theme, TEXT("Cancel"), FSimpleDelegate::CreateLambda([this]() { OnCancel(); }))
		]
	];
	return Box;
}

void FMwUiSaveLoadDialog::OnCancel()
{
	UE_LOG(LogMw, Display, TEXT("save load window: cancelled"));
	if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World))
	{
		Ui->CloseWindow(Window);
	}
}

void FMwUiSaveLoadDialog::OnDelete()
{
	/* The interface of the game is drawn with the bitmap face of Morrowind, whose atlas has no Cyrillic glyphs,
	 so the words of these windows are in English, like the rest of the interface (runtime step 21). */
	const FString Name = SlotName();
	if (Name.IsEmpty())
	{
		if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World))
		{
			Ui->ShowMessage(TEXT("Choose a slot or write its name"));
		}
		return;
	}
	if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World))
	{
		Ui->ShowMessageBox(FText::FromString(FString::Printf(TEXT("Delete the save %s?"), *Name)),
			{ TEXT("Delete"), TEXT("Cancel") },
			[Ui, Name](int32 Answer)
			{
				if (Answer != 0)
				{
					return;
				}
				FString Message;
				if (!MwSaveGame::DeleteSlot(Name, Message))
				{
					Ui->ShowMessage(TEXT("There is no save named " + Name));
					return;
				}
				Ui->ShowMessage(TEXT("Deleted: ") + Name);
				// The list of the window the player is looking at has one row less now.
				if (CurrentDialog.IsValid())
				{
					CurrentDialog->RefreshSlots();
				}
			});
	}
}

void FMwUiSaveLoadDialog::OnSave()
{
	UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
	const FString Name = SlotName();
	if (Name.IsEmpty())
	{
		if (Ui)
		{
			Ui->ShowMessage(TEXT("Write a save name first"));
		}
		return;
	}
	if (!MwSaveGame::IsSafeSlotName(Name))
	{
		if (Ui)
		{
			Ui->ShowMessage(FString::Printf(TEXT("Cannot save: \"%s\" is not a slot name"), *Name));
		}
		return;
	}
	/* Spec 6.4: writing over a slot that already exists is asked first. The check of spec 6.3 is made by
	 WriteSlot when the frame ends; the menu being open is not one of its reasons. */
	if (IFileManager::Get().FileExists(*MwSaveGame::SlotPath(Name)))
	{
		if (Ui)
		{
			UWorld* W = World;
			Ui->ShowMessageBox(FText::FromString(FString::Printf(TEXT("Overwrite the save %s?"), *Name)),
				{ TEXT("Overwrite"), TEXT("Cancel") },
				[W, Ui, Name](int32 Answer)
				{
					if (Answer != 0)
					{
						return;
					}
					UMwWorldSubsystem* Loader = W ? W->GetSubsystem<UMwWorldSubsystem>() : nullptr;
					if (Loader == nullptr)
					{
						Ui->ShowMessage(TEXT("The game is not ready to save"));
						return;
					}
					// Spec 9 point 5: the write happens at the end of the frame, after the script frame.
					Loader->QueueSave(Name);
					// Spec 9 point 7: the save of the menu closes the menu with it.
					Ui->CloseAll();
					Ui->ShowMessage(FString::Printf(TEXT("Saving %s at the end of the frame"), *Name));
				});
		}
		return;
	}
	UMwWorldSubsystem* Loader = World ? World->GetSubsystem<UMwWorldSubsystem>() : nullptr;
	if (Loader == nullptr)
	{
		if (Ui)
		{
			Ui->ShowMessage(TEXT("The game is not ready to save"));
		}
		return;
	}
	Loader->QueueSave(Name);
	if (Ui)
	{
		Ui->CloseAll();
		Ui->ShowMessage(FString::Printf(TEXT("Saving %s at the end of the frame"), *Name));
	}
}

void FMwUiSaveLoadDialog::OnLoad()
{
	UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
	const FString Name = SlotName();
	if (Name.IsEmpty())
	{
		if (Ui)
		{
			Ui->ShowMessage(TEXT("Choose a slot from the list"));
		}
		return;
	}
	/* Spec 6.2 point 2: the file is read and checked whole before anything of the world changes, and a different
	 list of content files is a question, not a warning. The check touches nothing, so Cancel leaves the world
	 exactly as it was. */
	const MwSaveGame::FSlotCheck Check = MwSaveGame::CheckSlot(World, Name);
	if (Check.Result == MwSaveGame::ESlotCheck::Unreadable)
	{
		if (Ui)
		{
			Ui->ShowMessage(FString::Printf(TEXT("The load failed: %s"), *Check.Error));
		}
		return;
	}
	if (!Check.BlockedReason.IsEmpty())
	{
		if (Ui)
		{
			Ui->ShowMessage(FString::Printf(TEXT("Cannot load: %s"), *Check.BlockedReason));
		}
		return;
	}
	if (Check.Result == MwSaveGame::ESlotCheck::Mismatch)
	{
		MwSaveLoad::OpenPluginWarning(World, Name);
		return;
	}
	if (Ui)
	{
		// Spec 9 point 7: the menu and its dialogs close, the pause of the menu ends, and then the world is loaded.
		Ui->CloseAll();
	}
	/* Runtime step 40: the load of a slot that was started from the start screen closes that screen, and a load that
	   does not happen puts the screen back. MwStart::LoadSlotWithScreen is the only place where the flag of the
	   screen is closed by a load, so the title music and the Esc of the pawn follow it (Review Focus 1 and 2). */
	FString Message;
	if (MwStart::LoadSlotWithScreen(World, Check, Message))
	{
		if (Ui)
		{
			Ui->ShowMessage(TEXT("Loaded: ") + Name);
		}
	}
	else
	{
		UE_LOG(LogMw, Warning, TEXT("menu load %s: %s"), *Name, *Message);
		if (Ui)
		{
			Ui->ShowMessage(Message);
		}
	}
}

bool MwSaveLoad::OpenSaveWindow(UWorld* World)
{
	UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
	if (Ui == nullptr)
	{
		return false;
	}
	// Spec 6.3: the window does not open when the game cannot save, and the reason goes to the screen.
	const FString Reason = MwSaveGame::SaveBlockedReason(World);
	if (!Reason.IsEmpty())
	{
		Ui->ShowMessage(FString::Printf(TEXT("Cannot save: %s"), *Reason));
		UE_LOG(LogMw, Warning, TEXT("save window refused: %s"), *Reason);
		return false;
	}
	CurrentDialog = MakeShared<FMwUiSaveLoadDialog>(World, FMwUiSaveLoadDialog::EMode::Save);
	CurrentDialog->ListAreaWidth = MwRowAreaWidth(SaveWindowWidth);
	FMwUiWindowDesc Desc;
	Desc.Title = FText::FromString(TEXT("Save Game"));
	Desc.Content = CurrentDialog->BuildContent();
	Desc.Size = FVector2D(SaveWindowWidth, DialogHeight);
	Desc.bModal = true;
	CurrentDialog->Window = Ui->OpenWindow(Desc);
	return CurrentDialog->Window.IsValid();
}

bool MwSaveLoad::OpenLoadWindow(UWorld* World)
{
	UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
	if (Ui == nullptr)
	{
		return false;
	}
	const FString Reason = MwSaveGame::LoadBlockedReason(World);
	if (!Reason.IsEmpty())
	{
		Ui->ShowMessage(FString::Printf(TEXT("Cannot load: %s"), *Reason));
		UE_LOG(LogMw, Warning, TEXT("load window refused: %s"), *Reason);
		return false;
	}
	CurrentDialog = MakeShared<FMwUiSaveLoadDialog>(World, FMwUiSaveLoadDialog::EMode::Load);
	CurrentDialog->ListAreaWidth = MwRowAreaWidth(LoadWindowWidth);
	FMwUiWindowDesc Desc;
	Desc.Title = FText::FromString(TEXT("Load Game"));
	Desc.Content = CurrentDialog->BuildContent();
	Desc.Size = FVector2D(LoadWindowWidth, DialogHeight);
	Desc.bModal = true;
	CurrentDialog->Window = Ui->OpenWindow(Desc);
	return CurrentDialog->Window.IsValid();
}

TSharedPtr<SMwWindow> MwSaveLoad::OpenPluginWarning(UWorld* World, const FString& Slot)
{
	UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World);
	if (Ui == nullptr)
	{
		return nullptr;
	}
	const MwSaveGame::FSlotCheck Check = MwSaveGame::CheckSlot(World, Slot);
	if (Check.Result == MwSaveGame::ESlotCheck::Unreadable)
	{
		Ui->ShowMessage(FString::Printf(TEXT("The load failed: %s"), *Check.Error));
		return nullptr;
	}
	FString Text = FString::Printf(TEXT("The save %s was made with other content files than this game loads."), *Slot);
	for (const FString& Difference : Check.Differences)
	{
		Text += TEXT("\n") + Difference;
	}
	UE_LOG(LogMw, Warning, TEXT("plugin warning for %s: %d difference(s)"), *Slot, Check.Differences.Num());
	return Ui->ShowMessageBox(FText::FromString(Text), { TEXT("Load anyway"), TEXT("Cancel") },
		[World, Slot](int32 Answer)
		{
			if (Answer != 0)
			{
				// Cancel: the check read the file and compared the lists, nothing of the world was touched.
				UE_LOG(LogMw, Display, TEXT("plugin warning: the load of %s was cancelled, the world is unchanged"),
					*Slot);
				return;
			}
			UMwUiSubsystem* Ui2 = UMwUiSubsystem::Get(World);
			if (Ui2)
			{
				Ui2->CloseAll();
			}
			const MwSaveGame::FSlotCheck Again = MwSaveGame::CheckSlot(World, Slot);
			FString Message;
			if (MwStart::LoadSlotWithScreen(World, Again, Message))
			{
				if (Ui2)
				{
					Ui2->ShowMessage(TEXT("Loaded: ") + Slot);
				}
			}
			else
			{
				UE_LOG(LogMw, Warning, TEXT("load anyway %s: %s"), *Slot, *Message);
				if (Ui2)
				{
					Ui2->ShowMessage(Message);
				}
			}
		});
}

FMwUiSaveLoadDialog* MwSaveLoad::Current()
{
	return CurrentDialog.IsValid() ? CurrentDialog.Get() : nullptr;
}

TSharedPtr<SMwWindow> MwSaveLoad::CurrentWindow()
{
	return CurrentDialog.IsValid() ? CurrentDialog->Window : nullptr;
}
