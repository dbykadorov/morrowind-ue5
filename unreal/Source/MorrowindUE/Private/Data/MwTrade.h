#pragma once
#include "CoreMinimal.h"
struct FMwContent;
struct FMwActorStats;
struct FMwEsmNpcItem;

enum class EMwBarterRefusal : uint8 { None, NothingOffered, PlayerGold, MerchantGold };
struct FMwHaggleResult { bool bAccepted = false; float SkillGain = 0.f; };
struct FMwTradeSlot { FString Id; int32 Count = 0; };

namespace MwTrade
{
	// trading.cpp Trading::haggle. Roll = rollDice(100) + 1, i.e. 1..100, given by the caller.
	FMwHaggleResult Haggle(const FMwContent& Content, const FMwActorStats& Player, const FMwActorStats& Merchant,
		bool bMerchantIsNpc, int32 Disposition, int32 PlayerOffer, int32 MerchantOffer, int32 Roll);
	// tradewindow.cpp onOfferButtonClicked, the checks before haggle, in its order.
	EMwBarterRefusal CheckOffer(int32 Balance, bool bAnythingSelected, int32 PlayerGold, int32 MerchantGold);
	// iBarterSuccessDisposition / iBarterFailDisposition; 0 for a creature.
	int32 BarterDispositionDelta(const FMwContent& Content, bool bSuccess, bool bMerchantIsNpc);
	// DialogueWindow::restock: NowHours >= LastRestockHours + fBarterGoldResetDelay (default 24).
	bool GoldPoolDue(const FMwContent& Content, double NowHours, double LastRestockHours);
	// Restock of the record lines with a negative count: the slot of that id is raised to |count| if lower
	// (added if missing); all other slots unchanged, order kept, new slots appended in record order.
	TArray<FMwTradeSlot> RestockSlots(TConstArrayView<FMwEsmNpcItem> Record, const TArray<FMwTradeSlot>& Current);
}

namespace MwTrade
{
	// ESM::NPC::Services of loadnpc.hpp.
	constexpr int32 ServiceWeapon = 0x00001, ServiceArmor = 0x00002, ServiceClothing = 0x00004, ServiceBooks = 0x00008,
		ServiceIngredients = 0x00010, ServicePicks = 0x00020, ServiceProbes = 0x00040, ServiceLights = 0x00080,
		ServiceApparatus = 0x00100, ServiceRepairItem = 0x00200, ServiceMisc = 0x00400, ServiceMagicItems = 0x01000,
		ServicePotions = 0x02000, ServiceAllItems = 0x027FF;

	// The merchant sells anything: Services & (AllItems | MagicItems) != 0.
	bool OffersBarter(int32 Services);
	// mwclass_*.cpp canSell for the item id (lower-cased lookup in Content.Items, then Content.Wearables).
	// false for an unknown id and for gold.
	bool CanSell(const FMwContent& Content, const FString& ItemId, int32 Services);
	// tradewindow.cpp getEffectiveValue with item health share 1: int(Value * Count); 0 for an unknown id.
	int32 EffectiveValue(const FMwContent& Content, const FString& ItemId, int32 Count);
	// TradeWindow::updateOffer for one stack, signed as merchantOffer. BaseValue = EffectiveValue of the stack.
	// cap = int(max(1.f, 0.75f * BaseValue)).
	// bPlayerBuys: -max(cap, MwGrowth::BarterOffer(..., BaseValue, true)).
	// else NPC: +min(cap, MwGrowth::BarterOffer(..., BaseValue, false)); creature: +BarterOffer(..., false).
	int32 StackOffer(const FMwContent& Content, const FMwActorStats& Player, const FMwActorStats& Merchant,
		int32 Disposition, int32 BaseValue, bool bPlayerBuys, bool bMerchantIsNpc);
}

struct FMwTravelOffer { int32 Price = 0; int32 Hours = 0; };

namespace MwTrade
{
	// travelwindow.cpp addDestination + onTravelButtonClick. bFromInterior: the NPC stands in an interior cell
	// (fMagesGuildTravel, no time passes). The price goes through getBarterOffer in both cases.
	FMwTravelOffer TravelOffer(const FMwContent& Content, const FMwActorStats& Player, const FMwActorStats& Npc,
		int32 Disposition, bool bFromInterior, const FVector& PlayerPosMw, const FVector& DestPosMw);
}
