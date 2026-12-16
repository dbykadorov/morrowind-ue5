/* Runtime step 43: the travel window of UMwUiSubsystem (mwgui_travelwindow.cpp, openmw_travel_window.layout).
   The price and the hours are Data/MwTrade (TravelOffer); a trip takes the gold into the pool of the NPC, sleeps
   the hours away (rest(hours, true) and advanceTime(hours)), ends the conversation and moves the player through
   UMwGameInstance::Travel, whose loading screen stands in for fadeScreenOut. */

#include "UI/MwUiSubsystem.h"

#include "Data/MwGrowth.h"
#include "Data/MwTrade.h"
#include "Game/MwGameInstance.h"
#include "Game/MwGameMode.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Data/MwCoords.h"
#include "MwLog.h"
#include "World/MwSound.h"
#include "UI/MwDialogueWindow.h"
#include "UI/MwUiTheme.h"
#include "UI/MwUiWidgets.h"
#include "UI/MwUiWindow.h"
#include "UI/SMwText.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "World/MwWorldState.h"

namespace
{
	const TCHAR* const TravelGoldId = TEXT("gold_001");

	// One row of the window: where it goes and what it costs.
	struct FMwTravelRow
	{
		FMwTravelTarget Target;
		FString Label;
		int32 Price = 0;
		int32 Hours = 0;
	};

	const TArray<FMwEsmTravelDest>* DestinationsOf(const FMwContent& Content, const FString& Id)
	{
		const FString Lower = Id.ToLower();
		if (const FMwEsmNpc* Npc = Content.Npcs.Find(Lower))
		{
			return &Npc->Destinations;
		}
		if (const FMwEsmCreature* Creature = Content.Creatures.Find(Lower))
		{
			return &Creature->Destinations;
		}
		return nullptr;
	}

	// The rows the NPC offers from where the player stands now; false without a scene or a pawn.
	bool TravelRows(UGameInstance* GameInstance, const FMwContent& Content, UMwWorldState& State, const FString& NpcId,
		int32 Disposition, TArray<FMwTravelRow>& Out)
	{
		UWorld* World = GameInstance != nullptr ? GameInstance->GetWorld() : nullptr;
		const AMwGameMode* Mode = World != nullptr ? World->GetAuthGameMode<AMwGameMode>() : nullptr;
		APlayerController* Controller = World != nullptr ? World->GetFirstPlayerController() : nullptr;
		const APawn* Pawn = Controller != nullptr ? Controller->GetPawn() : nullptr;
		const TArray<FMwEsmTravelDest>* Destinations = DestinationsOf(Content, NpcId);
		FMwActorStats Npc;
		if (Mode == nullptr || Pawn == nullptr || Destinations == nullptr || !State.ActorStats(Content, NpcId, Npc))
		{
			return false;
		}
		// travelwindow.cpp: !mPtr.getCell()->isExterior() - the NPC stands where the player stands.
		const bool bInterior = Mode->CellTarget().Kind == EMwCellKind::Interior;
		const FVector PlayerMw = MwCoords::ToMwPosition(Pawn->GetActorLocation());
		const FMwActorStats& Player = State.PlayerStats(&Content);
		for (const FMwEsmTravelDest& Dest : *Destinations)
		{
			FMwDoorDesc Door;
			Door.Pos = Dest.PosMw;
			Door.RotDeg = FVector(FMath::RadiansToDegrees(Dest.RotRad.X), FMath::RadiansToDegrees(Dest.RotRad.Y),
				FMath::RadiansToDegrees(Dest.RotRad.Z));
			Door.Cell = Dest.CellName;
			FMwTravelRow Row;
			Row.Target = MwTravelFromDoor(Door, Mode->GetScene().Index);
			Row.Label = MwDoorLabel(Door, Mode->GetScene().Index);
			if (Row.Target.Kind == EMwCellKind::Exterior && Row.Target.Name.IsEmpty())
			{
				// World::getCellName of an exterior: the name of the cell, else the name of its region.
				if (const FMwContentCell* Cell = Content.Exteriors.Find(Row.Target.Grid))
				{
					FString Name = Cell->Name;
					if (Name.IsEmpty())
					{
						const FMwEsmRegion* Region = Content.Regions.Find(MwEsmCellRegionOf(Cell->Header).ToLower());
						Name = Region != nullptr ? Region->Name : FString();
					}
					if (!Name.IsEmpty())
					{
						Row.Label = Name;
					}
				}
			}
			const FMwTravelOffer Offer = MwTrade::TravelOffer(Content, Player, Npc, Disposition, bInterior, PlayerMw, Dest.PosMw);
			Row.Price = Offer.Price;
			Row.Hours = Offer.Hours;
			Out.Add(MoveTemp(Row));
		}
		return true;
	}
}

bool UMwUiSubsystem::OpenTravelWindow(const FString& NpcId, int32 Disposition)
{
	if (TravelWindow.IsValid() && !IsWindowOpen(TravelWindow))
	{
		TravelWindow.Reset();
	}
	UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance());
	UMwWorldState* State = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMwWorldState>() : nullptr;
	if (Instance == nullptr || State == nullptr || !Instance->Content.IsValid() || TravelWindow.IsValid() || !EnsureRoot())
	{
		return false;
	}
	const FMwContent& Content = *Instance->Content;
	TArray<FMwTravelRow> Rows;
	if (!TravelRows(GetGameInstance(), Content, *State, NpcId, Disposition, Rows) || Rows.IsEmpty())
	{
		UE_LOG(LogMw, Display, TEXT("travel: %s offers no destination here"), *NpcId);
		return false;
	}
	TravelNpcId = NpcId;
	TravelDisposition = Disposition;
	Theme();
	const TSharedPtr<FMwUiTheme> T = ThemePtr;
	const int32 Gold = State->Count(TravelGoldId);

	// addDestination: "<cell> - <price>gp"; a row the player cannot pay for is disabled.
	const TSharedRef<SVerticalBox> Options = SNew(SVerticalBox);
	TArray<FString> Log;
	const FString Gp = Content.GmstText(TEXT("sgp"), TEXT("gp"));
	for (int32 Index = 0; Index < Rows.Num(); ++Index)
	{
		const FMwTravelRow& Row = Rows[Index];
		const FString Caption = FString::Printf(TEXT("%s   -   %d%s"), *Row.Label, Row.Price, *Gp);
		Log.Add(FString::Printf(TEXT("%s:%d:%dh"), *Row.Label, Row.Price, Row.Hours));
		Options->AddSlot().AutoHeight().Padding(4.f, 2.f)
		[
			SNew(SMwButton).Theme(T).Text(FText::FromString(Caption)).TextScale(1)
			.IsEnabled(Row.Price <= Gold && Row.Target.Kind != EMwCellKind::None)
			.OnClicked(FSimpleDelegate::CreateLambda([this, Index]() { TravelTo(Index); }))
		];
	}
	const FString GoldText = FString::Printf(TEXT("%s: %d"), *Content.GmstText(TEXT("sYourGold"), TEXT("Your gold")), Gold);

	FMwUiWindowDesc Desc;
	Desc.Title = FText::GetEmpty();
	Desc.Size = FVector2D(450.0, 120.0 + 28.0 * Rows.Num());
	Desc.bModal = true;
	Desc.Content = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 2.f)
		[
			T->MakeText(FText::FromString(Content.GmstText(TEXT("sServiceTravelTitle"), TEXT("Travel"))), T->Header())
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(5.f, 2.f)
		[
			T->MakeText(FText::FromString(Content.GmstText(TEXT("sTravelServiceTitle"), TEXT("Select destination"))), T->Text())
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(6.f, 4.f)[ Options ]
		+ SVerticalBox::Slot().AutoHeight().Padding(8.f, 6.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)[ T->MakeText(FText::FromString(GoldText), T->Text()) ]
			+ SHorizontalBox::Slot().AutoWidth()
			[
				SNew(SMwButton).Theme(T).Text(FText::FromString(Content.GmstText(TEXT("sCancel"), TEXT("Cancel"))))
				.OnClicked(FSimpleDelegate::CreateLambda([this]() { CloseTravelWindow(); }))
			]
		];
	TravelWindow = OpenWindow(Desc);
	UE_LOG(LogMw, Display, TEXT("travel: %s, disposition %d, gold %d, rows %s"), *NpcId, Disposition, Gold,
		*FString::Join(Log, TEXT(" ")));
	return TravelWindow.IsValid();
}

void UMwUiSubsystem::CloseTravelWindow()
{
	if (TravelWindow.IsValid())
	{
		CloseWindow(TravelWindow);
	}
	TravelWindow.Reset();
}

bool UMwUiSubsystem::TravelTo(int32 Index)
{
	UMwGameInstance* Instance = Cast<UMwGameInstance>(GetGameInstance());
	UMwWorldState* State = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMwWorldState>() : nullptr;
	if (Instance == nullptr || State == nullptr || !Instance->Content.IsValid() || TravelNpcId.IsEmpty())
	{
		return false;
	}
	const FMwContent& Content = *Instance->Content;
	TArray<FMwTravelRow> Rows;
	if (!TravelRows(GetGameInstance(), Content, *State, TravelNpcId, TravelDisposition, Rows) || !Rows.IsValidIndex(Index))
	{
		return false;
	}
	const FMwTravelRow Row = Rows[Index];
	const int32 Gold = State->Count(TravelGoldId);
	if (Row.Price > Gold || Row.Target.Kind == EMwCellKind::None)
	{
		// onTravelButtonClick returns when the player cannot pay; a destination outside the scene is no trip.
		UE_LOG(LogMw, Display, TEXT("travel: %s costs %d, the player has %d gold (target kind %d)"), *Row.Label, Row.Price,
			Gold, static_cast<int32>(Row.Target.Kind));
		return false;
	}
	// The gold goes from the player into the pool of the NPC.
	State->Remove(TravelGoldId, Row.Price);
	State->SetMerchantGold(Content, TravelNpcId, State->MerchantGold(Content, TravelNpcId) + Row.Price);
	if (Row.Hours > 0)
	{
		// rest(hours, true) and advanceTime(hours): the trip is spent asleep.
		FMwActorStats& Player = State->MutablePlayerStats(&Content);
		MwGrowth::RestHours(Content, Player, Row.Hours, true, State->TotalWeight(Content));
		Instance->Environment.AdvanceHours(static_cast<double>(Row.Hours), Instance->Environment.Region, Content);
		State->SetGameClock(Instance->Environment.Time);
	}
	else if (UMwSoundSubsystem* Sounds = Instance->GetSubsystem<UMwSoundSubsystem>())
	{
		// The guild guide: "mysticism cast".
		Sounds->Play(TEXT("mysticism cast"));
	}
	UE_LOG(LogMw, Display, TEXT("travel: %s to %s for %d gold, %d hours, gold left %d, hour %.2f"), *TravelNpcId,
		*Row.Label, Row.Price, Row.Hours, State->Count(TravelGoldId), Instance->Environment.Time.Hour);
	CloseTravelWindow();
	if (DialoguePtr.IsValid())
	{
		DialoguePtr->SayGoodbye();
	}
	CloseDialogue();
	// OpenMW s43 travelwindow ActionTeleport(..., true): the paid travel carries nearby followers.
	Instance->Travel(GetGameInstance()->GetWorld(), Row.Target, false, true);
	return true;
}
