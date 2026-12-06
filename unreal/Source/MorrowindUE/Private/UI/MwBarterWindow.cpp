/* Runtime step 43: the barter window of UMwUiSubsystem (mwgui_tradewindow.cpp, tradeitemmodel.cpp,
   openmw_trade_window.layout) and the count window (countdialog.cpp, openmw_count_window.layout).

   The rules are Data/MwTrade: what a merchant trades (CanSell), the price of a stack (StackOffer), the checks of
   Offer (CheckOffer), the haggle (Haggle) and the change of the disposition. The window keeps the offer the way
   the trade models of OpenMW keep their borrowed items: a good chosen to buy shows in the inventory of the player
   and leaves the window of the merchant, a stack offered for sale shows in the window of the merchant and leaves
   the inventory; a click on a borrowed item gives it back. Nothing moves in the world until the offer is taken. */

#include "UI/MwUiSubsystem.h"

#include "Data/MwEquipment.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Data/MwGrowth.h"
#include "Data/MwStats.h"
#include "Data/MwTooltip.h"
#include "Data/MwTrade.h"
#include "Game/MwGameInstance.h"
#include "Game/MwGameMode.h"
#include "UObject/UObjectIterator.h"
#include "World/MwActivatableComponent.h"
#include "MwLog.h"
#include "UI/MwUiItemGrid.h"
#include "UI/MwUiItemWindows.h"
#include "UI/MwUiTheme.h"
#include "UI/MwUiWidgets.h"
#include "UI/MwUiWindow.h"
#include "UI/SMwText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "World/MwSound.h"
#include "World/MwWorldState.h"

namespace
{
	const TCHAR* const BarterGoldId = TEXT("gold_001");
	constexpr float BarterWidth = 420.0f;
	constexpr float BarterHeight = 420.0f;
	// FMwUiItemWindows::WindowWidth: the inventory beside the barter window.
	constexpr float BarterInventoryWidth = 320.0f;

	struct FMwBarterTab
	{
		const TCHAR* Gmst;
		const TCHAR* Fallback;
		uint32 Category;
	};
	const FMwBarterTab BarterTabs[] = {
		{ TEXT("sAllTab"), TEXT("All"), MwItemGrid::All },
		{ TEXT("sWeaponTab"), TEXT("Weapon"), MwItemGrid::Weapon },
		{ TEXT("sApparelTab"), TEXT("Apparel"), MwItemGrid::Apparel },
		{ TEXT("sMagicTab"), TEXT("Magic"), MwItemGrid::Magic },
		{ TEXT("sMiscTab"), TEXT("Misc"), MwItemGrid::Misc },
	};

	int32 CountIn(const TMap<FString, int32>& Map, const FString& Id)
	{
		const int32* Found = Map.Find(Id.ToLower());
		return Found != nullptr ? *Found : 0;
	}

	void AddTo(TArray<MwItemGrid::FStack>& Stacks, const FString& Id, int32 Delta)
	{
		for (MwItemGrid::FStack& Stack : Stacks)
		{
			if (Stack.Id.Equals(Id, ESearchCase::IgnoreCase))
			{
				Stack.Count += Delta;
				return;
			}
		}
		if (Delta > 0)
		{
			MwItemGrid::FStack Stack;
			Stack.Id = Id;
			Stack.Count = Delta;
			Stacks.Add(MoveTemp(Stack));
		}
	}

	void DropEmpty(TArray<MwItemGrid::FStack>& Stacks)
	{
		Stacks.RemoveAll([](const MwItemGrid::FStack& Stack) { return Stack.Count <= 0; });
	}
}

/* The offer under way: the merchant, the goods chosen to buy and the stacks offered for sale (lower-cased id to
   count), the merchant offer of updateOffer and the balance the -/+ buttons move (mCurrentBalance). */
// A container or a thing of the cell the merchant owns (getContainersOwnedBy, getItemsOwnedBy of worldimp.cpp).
struct FMwOwnedSource
{
	FString CellKey;
	uint32 RefNum = 0;
	FString BaseId;
	bool bContainer = false;
};

struct FMwBarterState
{
	TArray<FMwOwnedSource> Sources;
	FString NpcId;
	FString Name;
	int32 Disposition = 50;
	bool bNpc = true;
	int32 Services = 0;
	uint32 Category = MwItemGrid::All;
	TMap<FString, int32> Buy;
	TMap<FString, int32> Sell;
	int32 MerchantOffer = 0;
	int32 Balance = 0;
	TSharedPtr<SMwItemGrid> Grid;
	TSharedPtr<SMwText> PlayerGold;
	TSharedPtr<SMwText> MerchantGold;
	TSharedPtr<SMwText> Total;
	TArray<TSharedPtr<SMwButton>> Tabs;
	// The count window: what it asks about and what OK does with the number.
	int32 CountValue = 1;
	int32 CountMax = 1;
	TSharedPtr<SMwText> CountText;
	TFunction<void(int32)> CountOk;
};

namespace
{
	// The goods the merchant offers now: its carried stacks less one of each worn thing and less the gold, those it
	// trades by its services (tradeitemmodel.cpp update: !canSell is skipped, equipped items are not for sale).
	TArray<MwItemGrid::FStack> MerchantStacks(const FMwContent& Content, const UMwWorldState& State, const FMwBarterState& B)
	{
		TArray<MwItemGrid::FStack> Out;
		const TArray<UMwWorldState::FSlot>* Slots = State.NpcSlots(B.NpcId);
		if (Slots == nullptr)
		{
			return Out;
		}
		TMap<FString, int32> Worn;
		if (const FMwEsmNpc* Npc = Content.Npcs.Find(B.NpcId.ToLower()))
		{
			for (const TPair<FString, MwEquipment::FWornItem>& Slot : MwEquipment::AutoEquip(Npc->Inventory, Content.Wearables))
			{
				Worn.FindOrAdd(Slot.Value.Id.ToLower()) += 1;
			}
		}
		for (const UMwWorldState::FSlot& Slot : *Slots)
		{
			if (!MwTrade::CanSell(Content, Slot.Id, B.Services))
			{
				continue;
			}
			AddTo(Out, Slot.Id, Slot.Count - CountIn(Worn, Slot.Id));
		}
		// The containers and the things of the cell the merchant owns (TradeItemModel: itemSources).
		for (const FMwOwnedSource& Source : B.Sources)
		{
			if (Source.bContainer)
			{
				if (const MwItems::FContents* Contents = State.ContainerContents(Source.CellKey, Source.RefNum))
				{
					for (const MwLeveled::FInventoryEntry& Entry : Contents->Items)
					{
						if (MwTrade::CanSell(Content, Entry.Id, B.Services))
						{
							AddTo(Out, Entry.Id, Entry.Count);
						}
					}
				}
			}
			else if (!State.IsTaken(Source.CellKey, Source.RefNum) && MwTrade::CanSell(Content, Source.BaseId, B.Services))
			{
				AddTo(Out, Source.BaseId, 1);
			}
		}
		DropEmpty(Out);
		return Out;
	}

	int32 SumOffer(const FMwContent& Content, const FMwActorStats& Player, const FMwActorStats& Merchant, const FMwBarterState& B)
	{
		int32 Offer = 0;
		for (const TPair<FString, int32>& Line : B.Buy)
		{
			Offer += MwTrade::StackOffer(Content, Player, Merchant, B.Disposition, MwTrade::EffectiveValue(Content, Line.Key, Line.Value),
				true, B.bNpc);
		}
		for (const TPair<FString, int32>& Line : B.Sell)
		{
			Offer += MwTrade::StackOffer(Content, Player, Merchant, B.Disposition, MwTrade::EffectiveValue(Content, Line.Key, Line.Value),
				false, B.bNpc);
		}
		return Offer;
	}
}

bool UMwUiSubsystem::OpenBarterWindow(const FString& NpcId, int32 Disposition)
{
	if (BarterWindow.IsValid() && !IsWindowOpen(BarterWindow))
	{
		CloseBarterWindow();
	}
	UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance());
	UMwWorldState* State = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMwWorldState>() : nullptr;
	if (Instance == nullptr || State == nullptr || !Instance->Content.IsValid() || BarterWindow.IsValid() || !EnsureRoot())
	{
		return false;
	}
	const FMwContent& Content = *Instance->Content;
	const FString Lower = NpcId.ToLower();
	TSharedPtr<FMwBarterState> B = MakeShared<FMwBarterState>();
	B->NpcId = Lower;
	B->Disposition = Disposition;
	if (const FMwEsmNpc* Npc = Content.Npcs.Find(Lower))
	{
		B->Services = Npc->Services;
		B->Name = Npc->Name.IsEmpty() ? Npc->Id : Npc->Name;
		TArray<FString> Leveled;
		State->SeedNpcInventory(Lower, Content, Leveled);
	}
	else if (const FMwEsmCreature* Creature = Content.Creatures.Find(Lower))
	{
		B->bNpc = false;
		B->Services = Creature->Services;
		B->Name = Creature->Name.IsEmpty() ? Creature->Id : Creature->Name;
	}
	if (!MwTrade::OffersBarter(B->Services))
	{
		return false;
	}
	// The conversation restocks when it opens; a window opened without it (mw.barter) does the same, at most once
	// per fBarterGoldResetDelay hours either way.
	State->RestockMerchant(Content, Lower);
	// The cell the merchant stands in is the cell of the player: its containers and things owned by the merchant.
	if (const AMwGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<AMwGameMode>() : nullptr;
		Mode != nullptr && Mode->CellTarget().Kind == EMwCellKind::Interior)
	{
		const FString CellKey = Mode->CellTarget().Name;
		if (const FMwContentCell* Cell = Content.Interiors.Find(CellKey.ToLower()))
		{
			for (const FMwContentRef& Ref : Cell->Refs)
			{
				if (Ref.Ref.bDeleted || !Ref.Ref.Owner.Equals(Lower, ESearchCase::IgnoreCase))
				{
					continue;
				}
				const FString Base = Ref.Ref.BaseId.ToLower();
				FMwOwnedSource Source;
				Source.CellKey = CellKey;
				Source.RefNum = Ref.RefNum;
				Source.BaseId = Ref.Ref.BaseId;
				if (Content.Containers.Contains(Base))
				{
					Source.bContainer = State->OpenContainer(CellKey, Ref.RefNum, Ref.Ref.BaseId, Content) != nullptr;
					if (Source.bContainer)
					{
						B->Sources.Add(Source);
					}
				}
				else if (Content.Items.Contains(Base) || Content.Wearables.Contains(Base))
				{
					B->Sources.Add(Source);
				}
			}
		}
	}
	Barter = B;
	Theme();
	const TSharedPtr<FMwUiTheme> T = ThemePtr;

	TSharedRef<SHorizontalBox> TabRow = SNew(SHorizontalBox);
	for (const FMwBarterTab& Def : BarterTabs)
	{
		TSharedPtr<SMwButton> Button;
		const uint32 Category = Def.Category;
		TabRow->AddSlot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)
		[
			SAssignNew(Button, SMwButton).Theme(T).Text(FText::FromString(Content.GmstText(Def.Gmst, Def.Fallback)))
			.Height(24.0f).MinWidth(52.0f)
			.OnClicked(FSimpleDelegate::CreateLambda([this, Category]()
			{
				if (Barter.IsValid())
				{
					Barter->Category = Category;
					RebuildBarter();
				}
			}))
		];
		B->Tabs.Add(Button);
	}
	B->Grid = SNew(SMwItemGrid).Theme(T)
		.OnClicked(FOnMwItemClicked::CreateLambda([this](const FString& Id) { BarterBuy(Id); }));
	B->PlayerGold = T->MakeText(FText::GetEmpty(), T->Text());
	B->MerchantGold = T->MakeText(FText::GetEmpty(), T->Text());
	B->Total = T->MakeText(FText::GetEmpty(), T->Text());

	auto Button = [this, T](const FString& Caption, TFunction<void()> Action)
	{
		return SNew(SMwButton).Theme(T).Text(FText::FromString(Caption))
			.OnClicked(FSimpleDelegate::CreateLambda([Action]() { Action(); }));
	};
	FMwUiWindowDesc Desc;
	Desc.Title = FText::FromString(B->Name);
	Desc.Size = FVector2D(BarterWidth, BarterHeight);
	Desc.bModal = true;
	Desc.OnKey = [this](const FKeyEvent& Key)
	{
		if (Key.GetKey() == EKeys::Escape)
		{
			CloseBarterWindow();
			return FReply::Handled();
		}
		return FReply::Unhandled();
	};
	Desc.Content = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(6.f, 4.f)[ TabRow ]
		+ SVerticalBox::Slot().FillHeight(1.f).Padding(6.f, 2.f)[ B->Grid.ToSharedRef() ]
		+ SVerticalBox::Slot().AutoHeight().Padding(6.f, 2.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f)[ B->PlayerGold.ToSharedRef() ]
			+ SHorizontalBox::Slot().AutoWidth()[ B->MerchantGold.ToSharedRef() ]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(6.f, 2.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)[ B->Total.ToSharedRef() ]
			+ SHorizontalBox::Slot().AutoWidth()[ Button(TEXT("-"), [this]() { BarterAdjust(-1); }) ]
			+ SHorizontalBox::Slot().AutoWidth().Padding(4.f, 0.f, 0.f, 0.f)[ Button(TEXT("+"), [this]() { BarterAdjust(1); }) ]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(6.f, 6.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f)
			[
				Button(Content.GmstText(TEXT("sMaxSale"), TEXT("Max Sale")), [this]() { BarterMaxSale(); })
			]
			+ SHorizontalBox::Slot().AutoWidth().Padding(4.f, 0.f)
			[
				Button(Content.GmstText(TEXT("sBarterDialog8"), TEXT("Offer")), [this]() { BarterOffer(0); })
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				Button(Content.GmstText(TEXT("sCancel"), TEXT("Cancel")), [this]() { CloseBarterWindow(); })
			]
		];
	// The pair centred: the merchant on the left, the inventory of the player on the right.
	UWorld* ViewWorld = GetWorld();
	UGameViewportClient* ViewClient = ViewWorld ? ViewWorld->GetGameViewport() : nullptr;
	const FIntPoint Pixels = (ViewClient && ViewClient->Viewport) ? ViewClient->Viewport->GetSizeXY() : FIntPoint(1280, 720);
	const FVector2D View = FVector2D(Pixels.X, Pixels.Y) / FMath::Max(0.01f, Scale());
	constexpr float Gap = 12.0f;
	const float X0 = FMath::Max(8.0f, static_cast<float>(View.X - (BarterWidth + Gap + BarterInventoryWidth)) * 0.5f);
	const float Y = FMath::Max(8.0f, static_cast<float>(View.Y - BarterHeight) * 0.5f);
	Desc.Position = FVector2D(X0, Y);
	BarterWindow = OpenWindow(Desc);

	// The inventory beside it sells instead of using (InventoryWindow::setTrading).
	FMwUiItemWindows& Items = ItemWindows();
	Items.TradeClick = [this](const FString& Id) { return BarterSell(Id); };
	Items.TradeAdjust = [this](TArray<MwItemGrid::FStack>& Stacks)
	{
		if (!Barter.IsValid())
		{
			return;
		}
		for (const TPair<FString, int32>& Line : Barter->Sell)
		{
			AddTo(Stacks, Line.Key, -Line.Value);
		}
		for (const TPair<FString, int32>& Line : Barter->Buy)
		{
			AddTo(Stacks, Line.Key, Line.Value);
		}
		DropEmpty(Stacks);
	};
	Items.OpenInventory();
	if (const TSharedPtr<SMwWindow> Inventory = InventoryWindowWidget())
	{
		Inventory->SetPosition(FVector2D(X0 + BarterWidth + Gap, Y));
	}
	RebuildBarter();
	TArray<FString> Goods;
	for (const MwItemGrid::FStack& Good : MerchantStacks(Content, *State, *B))
	{
		Goods.Add(FString::Printf(TEXT("%s:%d"), *Good.Id, Good.Count));
	}
	UE_LOG(LogMw, Display, TEXT("barter: goods of %s: %s"), *Lower, *FString::Join(Goods, TEXT(" ")));
	UE_LOG(LogMw, Display, TEXT("barter: %s (%s), disposition %d, services 0x%x, merchant gold %d, player gold %d, goods %d"),
		*Lower, B->bNpc ? TEXT("npc") : TEXT("creature"), Disposition, B->Services, State->MerchantGold(Content, Lower),
		State->Count(BarterGoldId), B->Grid.IsValid() ? B->Grid->NumItems() : 0);
	return BarterWindow.IsValid();
}

void UMwUiSubsystem::CloseBarterWindow()
{
	CloseCountWindow();
	if (ItemWindowsPtr.IsValid())
	{
		ItemWindowsPtr->TradeClick = nullptr;
		ItemWindowsPtr->TradeAdjust = nullptr;
		ItemWindowsPtr->CloseInventory();
	}
	if (BarterWindow.IsValid())
	{
		CloseWindow(BarterWindow);
	}
	BarterWindow.Reset();
	if (Barter.IsValid())
	{
		UE_LOG(LogMw, Display, TEXT("barter: %s closed"), *Barter->NpcId);
	}
	Barter.Reset();
}

void UMwUiSubsystem::RebuildBarter()
{
	UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance());
	UMwWorldState* State = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMwWorldState>() : nullptr;
	if (!Barter.IsValid() || Instance == nullptr || State == nullptr || !Instance->Content.IsValid())
	{
		return;
	}
	const FMwContent& Content = *Instance->Content;
	FMwBarterState& B = *Barter;
	// updateOffer: the balance follows the change of the merchant offer; nothing borrowed resets it.
	FMwActorStats Merchant;
	State->ActorStats(Content, B.NpcId, Merchant);
	const int32 Offer = SumOffer(Content, State->PlayerStats(&Content), Merchant, B);
	B.Balance += Offer - B.MerchantOffer;
	B.MerchantOffer = Offer;
	if (B.Buy.IsEmpty() && B.Sell.IsEmpty())
	{
		B.Balance = 0;
		B.MerchantOffer = 0;
	}
	TArray<MwItemGrid::FStack> Stacks = MerchantStacks(Content, *State, B);
	for (const TPair<FString, int32>& Line : B.Buy)
	{
		AddTo(Stacks, Line.Key, -Line.Value);
	}
	for (const TPair<FString, int32>& Line : B.Sell)
	{
		AddTo(Stacks, Line.Key, Line.Value);
	}
	DropEmpty(Stacks);
	if (B.Grid.IsValid())
	{
		B.Grid->SetItems(MwItemGrid::Build(Stacks, Content, B.Category, MwTooltip::DefaultSettings()));
	}
	for (int32 I = 0; I < B.Tabs.Num() && I < UE_ARRAY_COUNT(BarterTabs); ++I)
	{
		if (B.Tabs[I].IsValid())
		{
			B.Tabs[I]->SetSelected(BarterTabs[I].Category == B.Category);
		}
	}
	// updateLabels.
	if (B.PlayerGold.IsValid())
	{
		B.PlayerGold->SetText(FText::FromString(FString::Printf(TEXT("%s %d"), *Content.GmstText(TEXT("sYourGold"), TEXT("Your Gold")),
			State->Count(BarterGoldId))));
	}
	if (B.MerchantGold.IsValid())
	{
		B.MerchantGold->SetText(FText::FromString(FString::Printf(TEXT("%s %d"),
			*Content.GmstText(TEXT("sSellerGold"), TEXT("Seller Gold")), State->MerchantGold(Content, B.NpcId))));
	}
	if (B.Total.IsValid())
	{
		const bool bCost = B.Balance < 0;
		B.Total->SetText(FText::FromString(FString::Printf(TEXT("%s %d"),
			*Content.GmstText(bCost ? TEXT("sTotalCost") : TEXT("sTotalSold"), bCost ? TEXT("Total Cost") : TEXT("Total Sold")),
			FMath::Abs(B.Balance))));
	}
	if (ItemWindowsPtr.IsValid())
	{
		ItemWindowsPtr->Refresh();
	}
}

bool UMwUiSubsystem::BarterBuy(const FString& Id, int32 Count)
{
	UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance());
	UMwWorldState* State = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMwWorldState>() : nullptr;
	if (!Barter.IsValid() || Instance == nullptr || State == nullptr || !Instance->Content.IsValid())
	{
		return false;
	}
	const FMwContent& Content = *Instance->Content;
	FMwBarterState& B = *Barter;
	const FString Lower = Id.ToLower();
	// A stack of the player shown here is one offered for sale: the click takes it back.
	const int32 Offered = CountIn(B.Sell, Lower);
	int32 Available = Offered;
	if (Offered == 0)
	{
		for (const MwItemGrid::FStack& Good : MerchantStacks(Content, *State, B))
		{
			if (Good.Id.Equals(Lower, ESearchCase::IgnoreCase))
			{
				Available = Good.Count - CountIn(B.Buy, Lower);
			}
		}
	}
	if (Available <= 0)
	{
		return false;
	}
	if (Count <= 0 && Available > 1)
	{
		OpenCountWindow(Lower, Available, [this, Lower](int32 N) { BarterBuy(Lower, N); });
		return true;
	}
	const int32 N = FMath::Clamp(Count <= 0 ? 1 : Count, 1, Available);
	if (Offered > 0)
	{
		B.Sell[Lower] -= N;
		if (B.Sell[Lower] <= 0)
		{
			B.Sell.Remove(Lower);
		}
	}
	else
	{
		B.Buy.FindOrAdd(Lower) += N;
	}
	UE_LOG(LogMw, Display, TEXT("barter: %s %s x%d"), Offered > 0 ? TEXT("take back") : TEXT("buy"), *Lower, N);
	RebuildBarter();
	return true;
}

bool UMwUiSubsystem::BarterSell(const FString& Id, int32 Count)
{
	UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance());
	UMwWorldState* State = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMwWorldState>() : nullptr;
	if (!Barter.IsValid() || Instance == nullptr || State == nullptr || !Instance->Content.IsValid())
	{
		return false;
	}
	const FMwContent& Content = *Instance->Content;
	FMwBarterState& B = *Barter;
	const FString Lower = Id.ToLower();
	// A good of the merchant shown in the inventory is one chosen to buy: the click gives it back.
	const int32 Chosen = CountIn(B.Buy, Lower);
	int32 Available = Chosen;
	if (Chosen == 0)
	{
		// sellToNpc: only what the merchant trades in; gold is never sold.
		if (!MwTrade::CanSell(Content, Lower, B.Services))
		{
			UE_LOG(LogMw, Display, TEXT("barter: %s does not buy %s"), *B.NpcId, *Lower);
			return false;
		}
		Available = State->Count(Lower) - CountIn(B.Sell, Lower);
	}
	if (Available <= 0)
	{
		return false;
	}
	if (Count <= 0 && Available > 1)
	{
		OpenCountWindow(Lower, Available, [this, Lower](int32 N) { BarterSell(Lower, N); });
		return true;
	}
	const int32 N = FMath::Clamp(Count <= 0 ? 1 : Count, 1, Available);
	if (Chosen > 0)
	{
		B.Buy[Lower] -= N;
		if (B.Buy[Lower] <= 0)
		{
			B.Buy.Remove(Lower);
		}
	}
	else
	{
		B.Sell.FindOrAdd(Lower) += N;
	}
	UE_LOG(LogMw, Display, TEXT("barter: %s %s x%d"), Chosen > 0 ? TEXT("give back") : TEXT("sell"), *Lower, N);
	RebuildBarter();
	return true;
}

void UMwUiSubsystem::BarterAdjust(int32 Delta)
{
	if (!Barter.IsValid() || (Barter->Buy.IsEmpty() && Barter->Sell.IsEmpty()))
	{
		return;
	}
	// onIncreaseButtonTriggered / onDecreaseButtonTriggered: + moves the total away from zero on its own side.
	int32& Balance = Barter->Balance;
	if (Balance < 0)
	{
		Balance -= Delta;
	}
	else
	{
		Balance += Delta;
	}
	RebuildBarter();
}

void UMwUiSubsystem::BarterMaxSale()
{
	UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance());
	UMwWorldState* State = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMwWorldState>() : nullptr;
	if (!Barter.IsValid() || Instance == nullptr || State == nullptr || !Instance->Content.IsValid())
	{
		return;
	}
	// onMaxSaleButtonClicked: the balance becomes all the gold of the merchant.
	Barter->Balance = State->MerchantGold(*Instance->Content, Barter->NpcId);
	RebuildBarter();
}

int32 UMwUiSubsystem::BarterBalance() const
{
	return Barter.IsValid() ? Barter->Balance : 0;
}

bool UMwUiSubsystem::BarterOffer(int32 Roll)
{
	UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance());
	UMwWorldState* State = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMwWorldState>() : nullptr;
	if (!Barter.IsValid() || Instance == nullptr || State == nullptr || !Instance->Content.IsValid())
	{
		return false;
	}
	const FMwContent& Content = *Instance->Content;
	FMwBarterState& B = *Barter;
	const int32 PlayerGold = State->Count(BarterGoldId);
	const int32 MerchantGold = State->MerchantGold(Content, B.NpcId);
	const bool bAny = !B.Buy.IsEmpty() || !B.Sell.IsEmpty();
	switch (MwTrade::CheckOffer(B.Balance, bAny, PlayerGold, MerchantGold))
	{
	case EMwBarterRefusal::NothingOffered:
		ShowMessage(Content.GmstText(TEXT("sBarterDialog11"), TEXT("You have not selected anything to trade.")));
		return false;
	case EMwBarterRefusal::PlayerGold:
		ShowMessage(Content.GmstText(TEXT("sBarterDialog1"), TEXT("You do not have enough gold.")));
		return false;
	case EMwBarterRefusal::MerchantGold:
		ShowMessage(Content.GmstText(TEXT("sBarterDialog2"), TEXT("The merchant does not have enough gold.")));
		return false;
	default:
		break;
	}
	FMwActorStats Merchant;
	State->ActorStats(Content, B.NpcId, Merchant);
	FMwActorStats& Player = State->MutablePlayerStats(&Content);
	const int32 Dice = Roll >= 1 ? Roll : FMath::RandRange(1, 100);
	const FMwHaggleResult Result = MwTrade::Haggle(Content, Player, Merchant, B.bNpc, B.Disposition, B.Balance, B.MerchantOffer, Dice);
	// applyBarterDispositionChange: the disposition moves either way, for an NPC.
	const int32 Delta = MwTrade::BarterDispositionDelta(Content, Result.bAccepted, B.bNpc);
	if (Delta != 0)
	{
		B.Disposition = FMath::Clamp(B.Disposition + Delta, 0, 100);
		State->SetNpcDisposition(B.NpcId, B.Disposition);
	}
	UE_LOG(LogMw, Display, TEXT("barter: offer %d against %d, roll %d: %s, disposition %d"), B.Balance, B.MerchantOffer, Dice,
		Result.bAccepted ? TEXT("taken") : TEXT("refused"), B.Disposition);
	if (!Result.bAccepted)
	{
		ShowMessage(Content.GmstText(TEXT("sNotifyMessage9"), TEXT("Your offer has been refused.")));
		return false;
	}
	// transferItems of both models, then the gold, then the pool of the merchant.
	for (const TPair<FString, int32>& Line : B.Buy)
	{
		// What the merchant carries first, then its containers, then its things of the cell (itemSources order).
		int32 Left = Line.Value;
		const int32 Carried = FMath::Min(Left, State->NpcCount(B.NpcId, Line.Key));
		if (Carried > 0 && State->NpcRemove(B.NpcId, Line.Key, Carried))
		{
			State->Give(Line.Key, Carried);
			Left -= Carried;
		}
		for (const FMwOwnedSource& Source : B.Sources)
		{
			if (Left <= 0)
			{
				break;
			}
			if (Source.bContainer)
			{
				const MwItems::FContents* Contents = State->ContainerContents(Source.CellKey, Source.RefNum);
				const MwLeveled::FInventoryEntry* Entry = Contents != nullptr
					? Contents->Items.FindByPredicate([&Line](const MwLeveled::FInventoryEntry& E) { return E.Id.Equals(Line.Key, ESearchCase::IgnoreCase); })
					: nullptr;
				const int32 Take = Entry != nullptr ? FMath::Min(Left, Entry->Count) : 0;
				// TakeFrom puts the stack into the inventory of the player.
				if (Take > 0 && State->TakeFrom(Source.CellKey, Source.RefNum, Line.Key, Take))
				{
					Left -= Take;
				}
			}
			else if (Source.BaseId.Equals(Line.Key, ESearchCase::IgnoreCase) && !State->IsTaken(Source.CellKey, Source.RefNum)
				&& State->Take(Source.CellKey, Source.RefNum, Source.BaseId, 1))
			{
				// The thing leaves the shelf the way a picked up thing does.
				for (TObjectIterator<UMwActivatableComponent> It; It; ++It)
				{
					if (It->GetWorld() == GetWorld() && It->RefNum == Source.RefNum && It->CellKey == Source.CellKey)
					{
						It->Retire();
					}
				}
				Left -= 1;
			}
		}
		if (Left > 0)
		{
			UE_LOG(LogMw, Warning, TEXT("barter: %d of %s were not found with %s"), Left, *Line.Key, *B.NpcId);
		}
	}
	for (const TPair<FString, int32>& Line : B.Sell)
	{
		State->Remove(Line.Key, Line.Value);
		State->NpcGive(B.NpcId, Line.Key, Line.Value);
	}
	if (B.Balance < 0)
	{
		State->Remove(BarterGoldId, -B.Balance);
	}
	else if (B.Balance > 0)
	{
		State->Give(BarterGoldId, B.Balance);
	}
	State->SetMerchantGold(Content, B.NpcId, MerchantGold - B.Balance);
	// skillUsageSucceeded(Mercantile, 0, skillGain).
	if (Result.SkillGain > 0.f)
	{
		if (const FMwEsmClass* Class = Content.Classes.Find(State->Player().Class.ToLower()))
		{
			bool bReady = false;
			if (MwStats::UseSkill(Content, *Class, 24, 0, Result.SkillGain, Player, State->PlayerProgress(), bReady))
			{
				ShowMessage(MwGrowth::SkillRaisedMessage(Content, 24, Player.Skills[24].Base, false));
			}
			if (bReady)
			{
				ShowMessage(MwGrowth::LevelUpReadyMessage(Content));
			}
		}
	}
	if (UMwSoundSubsystem* Sounds = Instance->GetSubsystem<UMwSoundSubsystem>())
	{
		Sounds->Play(TEXT("Item Gold Up"));
	}
	UE_LOG(LogMw, Display, TEXT("barter: done with %s, balance %d, player gold %d, merchant gold %d, mercantile %d, gain %.0f"),
		*B.NpcId, B.Balance, State->Count(BarterGoldId), State->MerchantGold(Content, B.NpcId), Player.Skills[24].Base,
		Result.SkillGain);
	// removeGuiMode(GM_Barter): back to the conversation.
	CloseBarterWindow();
	return true;
}

bool UMwUiSubsystem::BarterGoodCenter(const FString& Id, FVector2D& OutCenter) const
{
	if (!Barter.IsValid() || !Barter->Grid.IsValid())
	{
		return false;
	}
	const int32 Index = Barter->Grid->IndexOfItem(Id);
	return Index != INDEX_NONE && Barter->Grid->CellCenter(Index, OutCenter);
}

FString UMwUiSubsystem::BarterFirstGood() const
{
	if (!Barter.IsValid() || !Barter->Grid.IsValid() || Barter->Grid->ItemsRef().IsEmpty())
	{
		return FString();
	}
	for (const MwItemGrid::FCell& Cell : Barter->Grid->ItemsRef())
	{
		if (Cell.Count == 1)
		{
			return Cell.Id;
		}
	}
	return Barter->Grid->ItemsRef()[0].Id;
}

void UMwUiSubsystem::CountWindowOk()
{
	if (!Barter.IsValid() || !CountWindow.IsValid())
	{
		return;
	}
	const int32 N = Barter->CountValue;
	const TFunction<void(int32)> Then = Barter->CountOk;
	CloseCountWindow();
	if (Then)
	{
		Then(N);
	}
}

void UMwUiSubsystem::OpenCountWindow(const FString& Id, int32 Max, TFunction<void(int32)> OnOk)
{
	UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance());
	if (!Barter.IsValid() || Instance == nullptr || !Instance->Content.IsValid())
	{
		return;
	}
	CloseCountWindow();
	const FMwContent& Content = *Instance->Content;
	const TSharedPtr<FMwUiTheme> T = ThemePtr;
	FMwBarterState& B = *Barter;
	B.CountValue = Max;
	B.CountMax = Max;
	B.CountOk = MoveTemp(OnOk);
	B.CountText = T->MakeText(FText::GetEmpty(), T->Text());
	FString Name = Id;
	MwItemGrid::FCell Cell;
	if (MwItemGrid::CellFor(Id, Max, Content, MwTooltip::DefaultSettings(), Cell))
	{
		Name = Cell.Name;
	}
	auto Refresh = [this]()
	{
		if (Barter.IsValid() && Barter->CountText.IsValid())
		{
			Barter->CountText->SetText(FText::FromString(FString::Printf(TEXT("%d / %d"), Barter->CountValue, Barter->CountMax)));
		}
	};
	auto Step = [this, Refresh](int32 Delta)
	{
		if (Barter.IsValid())
		{
			Barter->CountValue = FMath::Clamp(Barter->CountValue + Delta, 1, Barter->CountMax);
			Refresh();
		}
	};
	auto Ok = [this]()
	{
		if (!Barter.IsValid())
		{
			return;
		}
		const int32 N = Barter->CountValue;
		const TFunction<void(int32)> Then = Barter->CountOk;
		CloseCountWindow();
		if (Then)
		{
			Then(N);
		}
	};
	FMwUiWindowDesc Desc;
	Desc.Title = FText::GetEmpty();
	Desc.Size = FVector2D(300.0, 130.0);
	Desc.bModal = true;
	Desc.OnKey = [this, Ok](const FKeyEvent& Key)
	{
		if (Key.GetKey() == EKeys::Escape)
		{
			CloseCountWindow();
			return FReply::Handled();
		}
		if (Key.GetKey() == EKeys::Enter)
		{
			Ok();
			return FReply::Handled();
		}
		return FReply::Unhandled();
	};
	Desc.Content = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(4.f)[ T->MakeText(FText::FromString(Name), T->Header()) ]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(4.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SMwButton).Theme(T).Text(FText::FromString(TEXT("-"))).OnClicked(FSimpleDelegate::CreateLambda([Step]() { Step(-1); }))
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10.f, 0.f)[ B.CountText.ToSharedRef() ]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SMwButton).Theme(T).Text(FText::FromString(TEXT("+"))).OnClicked(FSimpleDelegate::CreateLambda([Step]() { Step(1); }))
			]
		]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(6.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)
			[
				SNew(SMwButton).Theme(T).Text(FText::FromString(Content.GmstText(TEXT("sOk"), TEXT("OK"))))
				.OnClicked(FSimpleDelegate::CreateLambda([Ok]() { Ok(); }))
			]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SMwButton).Theme(T).Text(FText::FromString(Content.GmstText(TEXT("sCancel"), TEXT("Cancel"))))
				.OnClicked(FSimpleDelegate::CreateLambda([this]() { CloseCountWindow(); }))
			]
		];
	CountWindow = OpenWindow(Desc);
	Refresh();
	UE_LOG(LogMw, Display, TEXT("barter: count window for %s, max %d"), *Id, Max);
}

void UMwUiSubsystem::CloseCountWindow()
{
	if (CountWindow.IsValid())
	{
		CloseWindow(CountWindow);
	}
	CountWindow.Reset();
	if (Barter.IsValid())
	{
		Barter->CountOk = nullptr;
		Barter->CountText.Reset();
	}
}
