/* MwUiItemWindows.cpp */
#include "UI/MwUiItemWindows.h"
#include "Data/MwContent.h"
#include "Data/MwItems.h"
#include "Data/MwLeveled.h"
#include "Data/MwTooltip.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Game/MwGameInstance.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "MwLog.h"
#include "UI/MwUiSubsystem.h"
#include "UI/MwUiTheme.h"
#include "UI/MwUiWidgets.h"
#include "UI/MwUiWindow.h"
#include "UI/SMwText.h"
#include "UnrealClient.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "World/MwWorldState.h"

namespace
{
	// The five tabs of openmw_inventory_window.layout (AllButton, WeaponButton, ApparelButton, MagicButton,
	// MiscButton). Their captions are written in the layout, not in a GMST: Morrowind.esm has no sAll, sWeapon,
	// sApparel or sMisc record, and sMagic is "Magicka", which is not the name of a tab.
	struct FTabDef
	{
		const TCHAR* Caption;
		uint32 Category;
	};
	const FTabDef FilterTabs[] =
	{
		{ TEXT("All"), MwItemGrid::All },
		{ TEXT("Weapon"), MwItemGrid::Weapon },
		{ TEXT("Apparel"), MwItemGrid::Apparel },
		{ TEXT("Magic"), MwItemGrid::Magic },
		{ TEXT("Misc"), MwItemGrid::Misc },
	};

	// The size of the viewport in the units of the interface: the window of the stack is placed in those.
	FVector2D ViewSize(const UMwUiSubsystem* Ui)
	{
		UWorld* World = Ui ? Ui->GetWorld() : nullptr;
		UGameViewportClient* Viewport = World ? World->GetGameViewport() : nullptr;
		const FIntPoint Pixels = (Viewport && Viewport->Viewport) ? Viewport->Viewport->GetSizeXY()
			: FIntPoint(1280, 720);
		const float Scale = FMath::Max(0.01f, Ui ? Ui->Scale() : 1.0f);
		return FVector2D(static_cast<float>(Pixels.X) / Scale, static_cast<float>(Pixels.Y) / Scale);
	}
}

FMwUiItemWindows::FMwUiItemWindows(UMwUiSubsystem* InOwner)
	: Owner(InOwner)
{
}

UMwWorldState* FMwUiItemWindows::WorldState() const
{
	return Owner ? UMwWorldState::Get(Owner->GetWorld()) : nullptr;
}

const FMwContent* FMwUiItemWindows::Content() const
{
	const UGameInstance* Instance = Owner ? Owner->GetGameInstance() : nullptr;
	const UMwGameInstance* Game = Instance ? Cast<UMwGameInstance>(Instance) : nullptr;
	return Game ? Game->Content.Get() : nullptr;
}

bool FMwUiItemWindows::IsInventoryOpen() const
{
	return InventoryWindow.IsValid() && Owner && Owner->IsWindowOpen(InventoryWindow);
}

bool FMwUiItemWindows::IsContainerOpen() const
{
	return ContainerWindow.IsValid() && Owner && Owner->IsWindowOpen(ContainerWindow);
}

FVector2D FMwUiItemWindows::InventoryPosition() const
{
	const FVector2D View = ViewSize(Owner);
	if (!IsContainerOpen() && Owner && Owner->IsStatsOpen())
	{
		// Runtime step 41: the menu mode - the stats window on the left, the inventory on the right.
		constexpr float Gap = 12.0f;
		const float X0 = FMath::Max(8.0f, (View.X - (UMwUiSubsystem::StatsWindowWidth + Gap + WindowWidth)) * 0.5f);
		return FVector2D(X0 + UMwUiSubsystem::StatsWindowWidth + Gap, FMath::Max(8.0f, (View.Y - WindowHeight) * 0.5f));
	}
	if (IsContainerOpen())
	{
		// The pair centred on the screen: the container on the left, the inventory on the right, which is how
		// the window settings of OpenMW put the two of them.
		constexpr float Gap = 12.0f;
		const float X0 = FMath::Max(8.0f, (View.X - (2.0f * WindowWidth + Gap)) * 0.5f);
		const float Y = FMath::Max(8.0f, (View.Y - WindowHeight) * 0.5f);
		return FVector2D(X0 + WindowWidth + Gap, Y);
	}
	return FVector2D(FMath::Max(8.0f, (View.X - WindowWidth) * 0.5f),
		FMath::Max(8.0f, (View.Y - WindowHeight) * 0.5f));
}

FVector2D FMwUiItemWindows::ContainerPosition() const
{
	const FVector2D View = ViewSize(Owner);
	if (IsInventoryOpen())
	{
		constexpr float Gap = 12.0f;
		const float X0 = FMath::Max(8.0f, (View.X - (2.0f * WindowWidth + Gap)) * 0.5f);
		const float Y = FMath::Max(8.0f, (View.Y - WindowHeight) * 0.5f);
		return FVector2D(X0, Y);
	}
	return FVector2D(FMath::Max(8.0f, (View.X - WindowWidth) * 0.5f),
		FMath::Max(8.0f, (View.Y - WindowHeight) * 0.5f));
}

TSharedRef<SHorizontalBox> FMwUiItemWindows::BuildTabs()
{
	const TSharedPtr<const FMwUiTheme> Theme = Owner->ThemeShared();
	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	Tabs.Reset();
	for (const FTabDef& Def : FilterTabs)
	{
		TSharedPtr<SMwButton> Button;
		Row->AddSlot().AutoWidth().Padding(0.0f, 0.0f, 4.0f, 0.0f)
		[
			SAssignNew(Button, SMwButton)
			.Theme(Theme)
			.Text(FText::FromString(Def.Caption))
			.Height(24.0f)
			.MinWidth(52.0f)
			.OnClicked(FSimpleDelegate::CreateLambda([this, Def]() { SetFilterCategory(Def.Category); }))
		];
		if (Button.IsValid())
		{
			Button->SetSelected(Def.Category == Category);
			Tabs.Add(Button);
		}
	}
	return Row;
}

void FMwUiItemWindows::SetFilterCategory(uint32 InCategory)
{
	if (Category == InCategory)
	{
		return;
	}
	Category = InCategory;
	for (int32 I = 0; I < Tabs.Num() && I < UE_ARRAY_COUNT(FilterTabs); ++I)
	{
		if (Tabs[I].IsValid())
		{
			Tabs[I]->SetSelected(FilterTabs[I].Category == Category);
		}
	}
	UE_LOG(LogMw, Display, TEXT("mw inventory: filter %u"), Category);
	Refresh();
}

void FMwUiItemWindows::BuildInventory()
{
	const TSharedPtr<const FMwUiTheme> Theme = Owner->ThemeShared();
	if (!Theme.IsValid())
	{
		return;
	}
	const FMwContent* C = Content();
	const UMwUiSubsystem* Ui = Owner;

	TSharedRef<SMwItemGrid> Grid = SNew(SMwItemGrid).Theme(Theme)
		.OnClicked(FOnMwItemClicked::CreateLambda([this](const FString& Id) { OnInventoryCellClicked(Id); }));
	TSharedRef<SMwTooltip> Tip = SNew(SMwTooltip).Theme(Theme).Text(FText::GetEmpty()).MaxWidth(260.0f);
	Tip->SetVisibility(EVisibility::Collapsed);
	Grid->SetToolTip(Tip);
	InventoryGrid = Grid;

	const TWeakPtr<SMwItemGrid> WeakGrid = Grid;
	TSharedRef<SOverlay> View = SNew(SOverlay)
		+ SOverlay::Slot()
		[
			Grid
		]
		// The tooltip of the hovered cell, beside it. It is a slot of the same overlay so that it can reach past
		// the grid, the way the tooltip of the game reaches past the window it belongs to.
		+ SOverlay::Slot()
			.HAlign(HAlign_Left)
			.VAlign(VAlign_Top)
			.Padding(TAttribute<FMargin>::CreateLambda([WeakGrid]()
			{
				const TSharedPtr<SMwItemGrid> G = WeakGrid.Pin();
				const FVector2D Off = G.IsValid() ? G->ToolTipOffset() : FVector2D(0.0, 0.0);
				return FMargin(Off.X, Off.Y, 0.0, 0.0);
			}))
		[
			Tip
		];

	const TSharedRef<SMwText> Weight = Theme->MakeText(FText::GetEmpty(), Theme->Text());
	WeightLine = Weight;

	const TSharedRef<SVerticalBox> Box = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 6.0f)
		[
			BuildTabs()
		]
		+ SVerticalBox::Slot().FillHeight(1.0f)
		[
			View
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f, 0.0f, 0.0f)
		[
			Weight
		];

	FMwUiWindowDesc Desc;
	// The title of the window is the string of the GMST record sInventory ("Inventory"), the caption OpenMW's
	// inventory layout writes.
	Desc.Title = FText::FromString(C ? MwTooltip::Resolve(TEXT("#{sInventory}"), *C) : FString(TEXT("Inventory")));
	Desc.Content = Box;
	Desc.Size = FVector2D(WindowWidth, WindowHeight);
	// Not modal: the container window has to take clicks while the inventory is under it in the stack.
	Desc.bModal = false;
	Desc.Position = InventoryPosition();
	InventoryWindow = Owner->OpenWindow(Desc);
	Refresh();
}

bool FMwUiItemWindows::OpenInventory()
{
	if (IsInventoryOpen())
	{
		return true;
	}
	if (!Owner || !Owner->EnsureRoot())
	{
		UE_LOG(LogMw, Warning, TEXT("mw inventory: no viewport to open the window on"));
		return false;
	}
	BuildInventory();
	return InventoryWindow.IsValid();
}

bool FMwUiItemWindows::ToggleInventory()
{
	if (IsInventoryOpen())
	{
		CloseInventory();
		return false;
	}
	return OpenInventory();
}

void FMwUiItemWindows::CloseInventory()
{
	if (InventoryWindow.IsValid() && Owner)
	{
		Owner->CloseWindow(InventoryWindow);
	}
	InventoryWindow.Reset();
	InventoryGrid.Reset();
	WeightLine.Reset();
	Tabs.Reset();
}

void FMwUiItemWindows::BuildContainer()
{
	const TSharedPtr<const FMwUiTheme> Theme = Owner->ThemeShared();
	const FMwContent* C = Content();
	if (!Theme.IsValid() || C == nullptr)
	{
		return;
	}

	TSharedRef<SMwItemGrid> Grid = SNew(SMwItemGrid).Theme(Theme)
		.OnClicked(FOnMwItemClicked::CreateLambda([this](const FString& Id) { OnContainerCellClicked(Id); }));
	TSharedRef<SMwTooltip> Tip = SNew(SMwTooltip).Theme(Theme).Text(FText::GetEmpty()).MaxWidth(260.0f);
	Tip->SetVisibility(EVisibility::Collapsed);
	Grid->SetToolTip(Tip);
	ContainerGrid = Grid;

	const TWeakPtr<SMwItemGrid> WeakGrid = Grid;
	TSharedRef<SOverlay> View = SNew(SOverlay)
		+ SOverlay::Slot()
		[
			Grid
		]
		+ SOverlay::Slot()
			.HAlign(HAlign_Left)
			.VAlign(VAlign_Top)
			.Padding(TAttribute<FMargin>::CreateLambda([WeakGrid]()
			{
				const TSharedPtr<SMwItemGrid> G = WeakGrid.Pin();
				const FVector2D Off = G.IsValid() ? G->ToolTipOffset() : FVector2D(0.0, 0.0);
				return FMargin(Off.X, Off.Y, 0.0, 0.0);
			}))
		[
			Tip
		];

	// The two buttons of the container window: sTakeAll and sClose, the captions of OpenMW's
	// openmw_container_window.layout (TakeButton and CloseButton).
	TSharedRef<SHorizontalBox> Buttons = SNew(SHorizontalBox);
	Buttons->AddSlot().AutoWidth().Padding(0.0f, 0.0f, 6.0f, 0.0f)
	[
		SNew(SMwButton).Theme(Theme).MinWidth(96.0f)
		.Text(FText::FromString(C->GmstText(TEXT("sTakeAll"), TEXT("Take All"))))
		.OnClicked(FSimpleDelegate::CreateLambda([this]() { OnTakeAll(); }))
	];
	Buttons->AddSlot().AutoWidth()
	[
		SAssignNew(ContainerClose, SMwButton).Theme(Theme).MinWidth(96.0f)
		.Text(FText::FromString(C->GmstText(TEXT("sClose"), TEXT("Close"))))
		.OnClicked(FSimpleDelegate::CreateLambda([this]() { CloseContainer(); }))
	];

	const TSharedRef<SVerticalBox> Box = SNew(SVerticalBox)
		+ SVerticalBox::Slot().FillHeight(1.0f)
		[
			View
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 6.0f, 0.0f, 0.0f)
		[
			Buttons
		];

	// The title is the name of the container: Container::getName, the FNAM of the record else its id.
	MwTooltip::FRecord Record;
	FString Title = ContainerBaseId;
	if (MwTooltip::RecordFor(ContainerBaseId, *C, Record))
	{
		Title = MwTooltip::NameOf(Record);
	}

	FMwUiWindowDesc Desc;
	Desc.Title = FText::FromString(Title);
	Desc.Content = Box;
	Desc.Size = FVector2D(WindowWidth, WindowHeight);
	Desc.bModal = false;
	Desc.Position = ContainerPosition();
	ContainerWindow = Owner->OpenWindow(Desc);
	Refresh();
}

bool FMwUiItemWindows::OpenContainer(const FString& CellKey, uint32 RefNum, const FString& BaseId)
{
	UMwWorldState* State = WorldState();
	const FMwContent* C = Content();
	if (!Owner || State == nullptr || C == nullptr || CellKey.IsEmpty() || BaseId.IsEmpty())
	{
		UE_LOG(LogMw, Warning, TEXT("mw container: no world state or no records"));
		return false;
	}
	// The contents are rolled once, at the first opening (spec 4 of the step 22 design).
	if (State->OpenContainer(CellKey, RefNum, BaseId, *C) == nullptr)
	{
		UE_LOG(LogMw, Warning, TEXT("mw container: %s has no CONT record"), *BaseId);
		return false;
	}
	ContainerCellKey = CellKey;
	ContainerRefNum = RefNum;
	ContainerBaseId = BaseId;

	// OpenMW opens the inventory with a container: the two windows are the two halves of the transfer.
	OpenInventory();
	if (!Owner->EnsureRoot())
	{
		UE_LOG(LogMw, Warning, TEXT("mw container: no viewport to open the window on"));
		return false;
	}
	BuildContainer();
	// The inventory moved when the container came next to it.
	if (InventoryWindow.IsValid())
	{
		InventoryWindow->SetPosition(InventoryPosition());
	}
	UE_LOG(LogMw, Display, TEXT("mw container: %s ref %u open, %d stacks"), *BaseId, RefNum,
		State->ContainerContents(CellKey, RefNum) ? State->ContainerContents(CellKey, RefNum)->Items.Num() : 0);
	return ContainerWindow.IsValid();
}

void FMwUiItemWindows::CloseContainer()
{
	if (ContainerWindow.IsValid() && Owner)
	{
		Owner->CloseWindow(ContainerWindow);
	}
	ContainerWindow.Reset();
	ContainerGrid.Reset();
	ContainerCellKey.Reset();
	ContainerBaseId.Reset();
	ContainerRefNum = 0;
	// The two windows are one mode in OpenMW: closing the container takes the inventory with it.
	CloseInventory();
}

bool FMwUiItemWindows::ClickVisibleInventoryItem(const FString& ItemId)
{
	if (!IsInventoryOpen() || !InventoryGrid.IsValid() || InventoryGrid->IndexOfItem(ItemId) == INDEX_NONE)
	{
		return false;
	}
	OnInventoryCellClicked(ItemId);
	return true;
}

void FMwUiItemWindows::OnInventoryCellClicked(const FString& Id)
{
	UMwWorldState* State = WorldState();
	if (State == nullptr)
	{
		return;
	}
	if (TradeClick)
	{
		// Runtime step 43: the inventory beside the barter window sells instead of using.
		if (TradeClick(Id))
		{
			Refresh();
		}
		return;
	}
	if (!IsContainerOpen())
	{
		// The drink path: a supported Restore Health potion is consumed by the inventory click.
		if (const FMwContent* C = Content(); C != nullptr && State->TryDrinkRestoreHealthPotion(*C, Id))
		{
			UE_LOG(LogMw, Display, TEXT("mw inventory: drank %s"), *Id);
			if (Owner)
			{
				Owner->ShowMessage(TEXT("Restore Health"));
			}
			Refresh();
			return;
		}
		// Runtime step 42: a book of the inventory opens to be read, without the Take button.
		if (Owner && Owner->OpenBookWindow(Id, nullptr))
		{
			return;
		}
		if (const FMwContent* C = Content(); C && State->TryDrinkLevitationPotion(*C, Id))
		{
			UE_LOG(LogMw, Display, TEXT("mw inventory: drank '%s'"), *Id);
			if (Owner)
			{
				Owner->ShowMessage(TEXT("Levitation"));
			}
			Refresh();
			return;
		}
		// Runtime step 45: -MWCombatPilot only, an inventory click equips or unequips the item; the book above
		// and the container and barter paths keep their own behavior.
		static const bool bCombatPilot = FParse::Param(FCommandLine::Get(), TEXT("MWCombatPilot"));
		if (bCombatPilot)
		{
			const FMwContent* C = Content();
			if (C != nullptr && State->TogglePlayerEquipment(*C, Id))
			{
				// The name of the record for the message, its id when no record names it.
				MwTooltip::FRecord Record;
				FString Name = Id;
				if (MwTooltip::RecordFor(Id, *C, Record))
				{
					Name = MwTooltip::NameOf(Record);
				}
				const bool bNowEquipped = State->IsPlayerItemEquipped(Id);
				UE_LOG(LogMw, Display, TEXT("mw inventory: %s '%s'"),
					bNowEquipped ? TEXT("Equipped") : TEXT("Unequipped"), *Id);
				if (Owner)
				{
					Owner->ShowMessage(FString::Printf(TEXT("%s: %s"),
						bNowEquipped ? TEXT("Equipped") : TEXT("Unequipped"), *Name));
				}
				Refresh();
				return;
			}
		}
		// There is nothing to move it to: no equipment yet (spec 2 of the step 22 design) and no discard.
		UE_LOG(LogMw, Display, TEXT("mw inventory: '%s' clicked with no container open"), *Id);
		return;
	}
	if (MwItemGrid::PutStack(*State, ContainerCellKey, ContainerRefNum, Id))
	{
		Refresh();
	}
}

int32 FMwUiItemWindows::ContainerCellIndex(const FString& ItemId) const
{
	return ContainerGrid.IsValid() ? ContainerGrid->IndexOfItem(ItemId) : INDEX_NONE;
}

bool FMwUiItemWindows::ContainerCellCenter(const FString& ItemId, FVector2D& OutCenter) const
{
	const int32 Index = ContainerCellIndex(ItemId);
	return Index != INDEX_NONE && ContainerGrid->CellCenter(Index, OutCenter);
}

bool FMwUiItemWindows::ContainerCloseButtonCenter(FVector2D& OutCenter) const
{
	if (!ContainerClose.IsValid())
	{
		return false;
	}
	const FGeometry Geometry = ContainerClose->GetTickSpaceGeometry();
	OutCenter = Geometry.GetAbsolutePosition() + Geometry.Size * 0.5f;
	return true;
}

void FMwUiItemWindows::OnContainerCellClicked(const FString& Id)
{
	UMwWorldState* State = WorldState();
	if (State == nullptr)
	{
		return;
	}
	if (MwItemGrid::TakeStack(*State, ContainerCellKey, ContainerRefNum, Id))
	{
		Refresh();
	}
}

void FMwUiItemWindows::OnTakeAll()
{
	UMwWorldState* State = WorldState();
	if (State == nullptr || ContainerCellKey.IsEmpty())
	{
		return;
	}
	State->TakeAllFrom(ContainerCellKey, ContainerRefNum);
	// OpenMW closes the window after taking everything (onTakeAllButtonClicked ends in removeGuiMode).
	CloseContainer();
}

void FMwUiItemWindows::Refresh()
{
	UMwWorldState* State = WorldState();
	const FMwContent* C = Content();
	if (State == nullptr || C == nullptr)
	{
		return;
	}
	const MwTooltip::FSettings Settings = MwTooltip::DefaultSettings();

	if (InventoryGrid.IsValid())
	{
		TArray<MwItemGrid::FStack> Stacks;
		for (const UMwWorldState::FSlot& Slot : State->Slots())
		{
			MwItemGrid::FStack Stack;
			Stack.Id = Slot.Id;
			Stack.Count = Slot.Count;
			Stacks.Add(MoveTemp(Stack));
		}
		if (TradeAdjust)
		{
			TradeAdjust(Stacks);
		}
		InventoryGrid->SetItems(MwItemGrid::Build(Stacks, *C, Category, Settings));
	}
	if (WeightLine.IsValid())
	{
		// The weight line of the inventory window: the string of the GMST sEncumbrance and the weight of what
		// the player carries. There is no maximum yet - the capacity of OpenMW comes from the strength of a
		// character, and there is no character in this build (spec 3.2).
		const FString Label = MwTooltip::Resolve(TEXT("#{sEncumbrance}"), *C);
		const FString Value = MwTooltip::ToString(State->TotalWeight(*C));
		WeightLine->SetText(FText::FromString(FString::Printf(TEXT("%s: %s"), *Label, *Value)));
	}
	if (ContainerGrid.IsValid() && !ContainerCellKey.IsEmpty())
	{
		// The contents are copied out: the pointer OpenContainer returns points into a TMap that grows.
		TArray<MwItemGrid::FStack> Stacks;
		const MwItems::FContents* Contents = State->ContainerContents(ContainerCellKey, ContainerRefNum);
		if (Contents != nullptr)
		{
			for (const MwLeveled::FInventoryEntry& Entry : Contents->Items)
			{
				MwItemGrid::FStack Stack;
				Stack.Id = Entry.Id;
				Stack.Count = Entry.Count;
				Stacks.Add(MoveTemp(Stack));
			}
		}
		ContainerGrid->SetItems(MwItemGrid::Build(Stacks, *C, MwItemGrid::All, Settings));
	}
}
