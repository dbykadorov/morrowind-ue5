#include "Game/MwCellListWidget.h"
#include "Data/MwScene.h"
#include "Game/MwGameInstance.h"
#include "GameFramework/PlayerController.h"
#include "MwLog.h"
#include "UI/MwUiSubsystem.h"
#include "UI/MwUiTheme.h"
#include "UI/MwUiWindow.h"
#include "UI/MwUiWidgets.h"
#include "UI/SMwText.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"

TSharedPtr<SMwWindow> SMwCellList::Current;

TArray<FString> MwFilterCells(const FMwCellIndex& Index, const FString& Query)
{
	// Display maps hold the original casing; a name without an entry is listed as its lower-case key.
	TSet<FString> Names;
	for (const TPair<FString, FString>& P : Index.InteriorFiles)
	{
		const FString* Shown = Index.InteriorDisplayNames.Find(P.Key);
		Names.Add(Shown ? *Shown : P.Key);
	}
	for (const TPair<FString, FIntPoint>& P : Index.ExteriorNames)
	{
		const FString* Shown = Index.ExteriorDisplayNames.Find(P.Key);
		Names.Add(Shown ? *Shown : P.Key);
	}

	const FString Needle = Query.TrimStartAndEnd();
	TArray<FString> Result;
	for (const FString& Name : Names)
	{
		if (Needle.IsEmpty() || Name.Contains(Needle, ESearchCase::IgnoreCase))
		{
			Result.Add(Name);
		}
	}
	Result.Sort([](const FString& A, const FString& B)
	{
		const int32 C = A.Compare(B, ESearchCase::IgnoreCase);
		return C != 0 ? C < 0 : A < B;
	});
	if (Result.Num() > MwMaxListedCells)
	{
		Result.SetNum(MwMaxListedCells);
	}
	return Result;
}

void SMwCellList::Construct(const FArguments&, APlayerController* InController, const FMwCellIndex& InIndex)
{
	Controller = InController;
	Index = InIndex;
	UMwUiSubsystem* Ui = UMwUiSubsystem::Get(InController ? InController->GetWorld() : nullptr);
	FMwUiTheme* Theme = Ui ? &Ui->Theme() : nullptr;

	OnQueryChanged(FText::GetEmpty());

	// The search box stays the engine's SEditableTextBox: SMwText draws glyphs, it does not edit text. Its ink is
	// the colour of the game's skins, its ground the dark one of a window (spec 21 leaves the edit widget for later).
	SearchStyle = MakeShared<FEditableTextBoxStyle>();
	if (Theme)
	{
		SearchStyle->SetForegroundColor(Theme->Text());
		SearchStyle->SetFocusedForegroundColor(Theme->TextHover());
		SearchStyle->SetBackgroundColor(FLinearColor(0.0f, 0.0f, 0.0f, 0.6f));
		SearchStyle->TextStyle.ColorAndOpacity = FSlateColor(Theme->Text());
		SearchStyle->TextStyle.HighlightColor = FSlateColor(Theme->TextSelected());
		SearchStyle->Padding = FMargin(4.0f, 2.0f);
	}

	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
		[
			SAssignNew(Search, SEditableTextBox)
			.Style(SearchStyle.Get())
			.HintText(FText::FromString(TEXT("Search cells (Enter: go, Esc: close)")))
			.OnTextChanged(this, &SMwCellList::OnQueryChanged)
		]
		+ SVerticalBox::Slot().FillHeight(1.f)
		[
			SAssignNew(List, SMwList)
			.Theme(Ui ? Ui->ThemeShared() : nullptr)
			.Items(Items)
			.OnActivate(FSimpleDelegate::CreateLambda([this]() { GoToSelected(); }))
		]
	];
}

void SMwCellList::OnQueryChanged(const FText& Text)
{
	Items.Reset();
	for (const FString& Name : MwFilterCells(Index, Text.ToString()))
	{
		Items.Add(MakeShared<FString>(Name));
	}
	if (List.IsValid())
	{
		List->SetItems(Items);
		List->SetSelection(Items.IsEmpty() ? INDEX_NONE : 0);
	}
}

void SMwCellList::GoToSelected()
{
	if (Items.IsEmpty() || !List.IsValid())
	{
		return;
	}
	const int32 At = List->GetSelection();
	GoTo(At == INDEX_NONE ? *Items[0] : *Items[At]);
}

void SMwCellList::GoTo(const FString& Name)
{
	APlayerController* PC = Controller;
	UWorld* World = PC ? PC->GetWorld() : nullptr;
	UMwGameInstance* Instance = World ? Cast<UMwGameInstance>(World->GetGameInstance()) : nullptr;
	if (!Instance)
	{
		return;
	}
	// The same path as mw.coc.
	const FMwTravelTarget Target = MwTravelTargetFor(Index, Name);
	if (Target.Kind == EMwCellKind::None)
	{
		UE_LOG(LogMw, Warning, TEXT("cell list: unknown cell '%s'"), *Name);
		return;
	}
	if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(World))
	{
		Ui->CloseWindow(Current);
	}
	Instance->Travel(World, Target);
}

FReply SMwCellList::OnPreviewKeyDown(const FGeometry&, const FKeyEvent& KeyEvent)
{
	const FKey Key = KeyEvent.GetKey();
	// Holding F2 repeats the key: it must not close the window the press just opened.
	if (KeyEvent.IsRepeat() && (Key == EKeys::Escape || Key == EKeys::F2))
	{
		return FReply::Handled();
	}
	if (Key == EKeys::F2)
	{
		if (UMwUiSubsystem* Ui = UMwUiSubsystem::Get(Controller ? Controller->GetWorld() : nullptr))
		{
			Ui->CloseWindow(Current);
		}
		return FReply::Handled();
	}
	// Enter goes to the selected cell (the first one without a selection), whichever of the box and the list has focus.
	if (Key == EKeys::Enter && !KeyEvent.IsRepeat())
	{
		GoToSelected();
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

void SMwCellList::Open(APlayerController* PC, const FMwCellIndex& Index)
{
	if (!PC || !PC->GetWorld() || Current.IsValid())
	{
		return;
	}
	UMwUiSubsystem* Ui = UMwUiSubsystem::Get(PC->GetWorld());
	if (!Ui)
	{
		UE_LOG(LogMw, Warning, TEXT("cell list: no ui subsystem"));
		return;
	}
	FMwUiWindowDesc Desc;
	Desc.Title = FText::FromString(TEXT("Cells"));
	Desc.Content = SNew(SMwCellList, PC, Index);
	// The window of the old F2 box: 520x640, the frame of MW_Window around it.
	Desc.Size = FVector2D(520.0, 640.0);
	Desc.bModal = true;
	if (const TSharedPtr<SMwWindow> Window = Ui->OpenWindow(Desc))
	{
		Current = Window;
		UE_LOG(LogMw, Display, TEXT("cell list opened"));
	}
}
