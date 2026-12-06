#include "Data/MwTrade.h"
#include "Data/MwContent.h"
#include "Data/MwGrowth.h"
#include "Data/MwStats.h"
#include "Data/MwEsmParse.h"
#include "Data/MwWalkRules.h"

namespace MwTrade
{
	bool OffersBarter(int32 Services)
	{
		return (Services & (ServiceAllItems | ServiceMagicItems)) != 0;
	}

	static bool IsGoldId(const FString& Id)
	{
		const FString Lower = Id.ToLower();
		return Lower == TEXT("gold_001") || Lower == TEXT("gold_005") || Lower == TEXT("gold_010")
			|| Lower == TEXT("gold_025") || Lower == TEXT("gold_100");
	}

	bool CanSell(const FMwContent& Content, const FString& ItemId, int32 Services)
	{
		const FString Lower = ItemId.ToLower();
		const FMwEsmItem* Item = Content.Items.Find(Lower);
		if (Item)
		{
			const FString Record = Item->Record;
			const bool bEnch = !Item->Enchant.IsEmpty();
			if (Record == TEXT("WEAP"))
			{
				return (Services & ServiceWeapon) != 0 || ((Services & ServiceMagicItems) != 0 && bEnch);
			}
			if (Record == TEXT("BOOK"))
			{
				return (Services & ServiceBooks) != 0 || ((Services & ServiceMagicItems) != 0 && bEnch);
			}
			if (Record == TEXT("INGR"))
			{
				return (Services & ServiceIngredients) != 0;
			}
			if (Record == TEXT("LOCK"))
			{
				return (Services & ServicePicks) != 0;
			}
			if (Record == TEXT("PROB"))
			{
				return (Services & ServiceProbes) != 0;
			}
			if (Record == TEXT("LIGH"))
			{
				return (Services & ServiceLights) != 0;
			}
			if (Record == TEXT("APPA"))
			{
				return (Services & ServiceApparatus) != 0;
			}
			if (Record == TEXT("REPA"))
			{
				return (Services & ServiceRepairItem) != 0;
			}
			if (Record == TEXT("ALCH"))
			{
				return (Services & ServicePotions) != 0;
			}
			if (Record == TEXT("MISC"))
			{
				return (Services & ServiceMisc) != 0 && Item->IsKey == 0 && !IsGoldId(Lower);
			}
			return false;
		}
		const FMwEsmWearable* Wear = Content.Wearables.Find(Lower);
		if (Wear)
		{
			const bool bEnch = !Wear->Enchant.IsEmpty();
			if (Wear->Record == TEXT("ARMO"))
			{
				return (Services & ServiceArmor) != 0 || ((Services & ServiceMagicItems) != 0 && bEnch);
			}
			if (Wear->Record == TEXT("CLOT"))
			{
				return (Services & ServiceClothing) != 0 || ((Services & ServiceMagicItems) != 0 && bEnch);
			}
			return false;
		}
		return false;
	}

	int32 EffectiveValue(const FMwContent& Content, const FString& ItemId, int32 Count)
	{
		const FString Lower = ItemId.ToLower();
		const FMwEsmItem* Item = Content.Items.Find(Lower);
		if (Item)
		{
			return static_cast<int32>(Item->Value * Count);
		}
		const FMwEsmWearable* Wear = Content.Wearables.Find(Lower);
		if (Wear)
		{
			return static_cast<int32>(Wear->Value * Count);
		}
		return 0;
	}

	int32 StackOffer(const FMwContent& Content, const FMwActorStats& Player, const FMwActorStats& Merchant,
		int32 Disposition, int32 BaseValue, bool bPlayerBuys, bool bMerchantIsNpc)
	{
		const int32 Cap = static_cast<int32>(FMath::Max(1.f, 0.75f * static_cast<float>(BaseValue)));
		if (bPlayerBuys)
		{
			return -FMath::Max(Cap, MwGrowth::BarterOffer(Content, Player, Merchant, Disposition, BaseValue, true));
		}
		const int32 Sell = MwGrowth::BarterOffer(Content, Player, Merchant, Disposition, BaseValue, false);
		return bMerchantIsNpc ? FMath::Min(Cap, Sell) : Sell;
	}
}

namespace MwTrade
{
	static float HaggleRating(
		const FMwContent& Content,
		const FMwActorStats& Actor,
		int32 Disposition,
		bool bIsPlayer,
		const MwWalkRules::Gmsts& Rules)
	{
		float Rating = 0.0f;
		if (bIsPlayer)
		{
			const float Offset = float(Content.GmstNumber(TEXT("fDispositionMod"), 1.0)) * (float(Disposition) - 50.0f);
			Rating = Offset;
		}

		Rating += Actor.Skills[24].Value();
		Rating += 0.1f * Actor.Attributes[7].Value();
		Rating += 0.2f * Actor.Attributes[6].Value();

		Rating *= float(MwWalkRules::FatigueTerm(Rules, Actor.Fatigue.Current, Actor.Fatigue.Base));
		return Rating;
	}

	FMwHaggleResult Haggle(
		const FMwContent& Content,
		const FMwActorStats& Player,
		const FMwActorStats& Merchant,
		bool bMerchantIsNpc,
		int32 Disposition,
		int32 PlayerOffer,
		int32 MerchantOffer,
		int32 Roll)
	{
		FMwHaggleResult Result;

		if (PlayerOffer <= MerchantOffer)
		{
			Result.bAccepted = true;
			return Result;
		}

		if (!bMerchantIsNpc)
		{
			return Result;
		}

		if (MerchantOffer < 0 && PlayerOffer > 0)
		{
			return Result;
		}

		const int64 PlayerMagnitude = PlayerOffer < 0 ? -static_cast<int64>(PlayerOffer) : static_cast<int64>(PlayerOffer);
		const int64 MerchantMagnitude = MerchantOffer < 0 ? -static_cast<int64>(MerchantOffer) : static_cast<int64>(MerchantOffer);

		const int64 Denominator = MerchantOffer < 0 ? MerchantMagnitude : PlayerMagnitude;
		const int64 Difference = MerchantOffer < 0 ? MerchantMagnitude - PlayerMagnitude : PlayerMagnitude - MerchantMagnitude;
		if (Denominator <= 0 || Difference <= 0)
		{
			return Result;
		}

		const int32 Improvement = static_cast<int32>(Difference * 100 / Denominator);

		const MwWalkRules::Gmsts Rules = MwGrowth::WalkGmsts(Content);
		const float PlayerRating = HaggleRating(Content, Player, Disposition, true, Rules);
		const float MerchantRating = HaggleRating(Content, Merchant, Disposition, false, Rules);

		const float Threshold =
			static_cast<float>(Content.GmstNumber(TEXT("fBargainOfferMulti"), -4.0)) * Improvement
			+ float(Content.GmstNumber(TEXT("fBargainOfferBase"), 50.0))
			+ float(int32(PlayerRating - MerchantRating));

		if (float(Roll) > Threshold)
		{
			return Result;
		}

		Result.bAccepted = true;
		Result.SkillGain = FMath::FloorToFloat(100.0f * float(Difference) / float(Denominator));
		return Result;
	}

	EMwBarterRefusal CheckOffer(int32 Balance, bool bAnythingSelected, int32 PlayerGold, int32 MerchantGold)
	{
		if (!bAnythingSelected)
		{
			return EMwBarterRefusal::NothingOffered;
		}
		if (Balance < 0 && PlayerGold < -Balance)
		{
			return EMwBarterRefusal::PlayerGold;
		}
		if (Balance > 0 && MerchantGold < Balance)
		{
			return EMwBarterRefusal::MerchantGold;
		}
		return EMwBarterRefusal::None;
	}

	int32 BarterDispositionDelta(const FMwContent& Content, bool bSuccess, bool bMerchantIsNpc)
	{
		if (!bMerchantIsNpc)
		{
			return 0;
		}
		return bSuccess ? static_cast<int32>(Content.GmstNumber(TEXT("iBarterSuccessDisposition"), 1.0))
						: static_cast<int32>(Content.GmstNumber(TEXT("iBarterFailDisposition"), -1.0));
	}

	bool GoldPoolDue(const FMwContent& Content, double NowHours, double LastRestockHours)
	{
		return NowHours >= LastRestockHours + Content.GmstNumber(TEXT("fBarterGoldResetDelay"), 24.0);
	}

	TArray<FMwTradeSlot> RestockSlots(TConstArrayView<FMwEsmNpcItem> Record, const TArray<FMwTradeSlot>& Current)
	{
		TArray<FMwTradeSlot> Out = Current;
		for (const FMwEsmNpcItem& Line : Record)
		{
			if (Line.Count >= 0)
			{
				continue;
			}
			const int32 Want = -Line.Count;
			FMwTradeSlot* Slot = Out.FindByPredicate([&Line](const FMwTradeSlot& S) { return S.Id.Equals(Line.Id, ESearchCase::IgnoreCase); });
			if (Slot == nullptr)
			{
				Out.Add({ Line.Id, Want });
			}
			else if (Slot->Count < Want)
			{
				Slot->Count = Want;
			}
		}
		return Out;
	}

	FMwTravelOffer TravelOffer(const FMwContent& Content, const FMwActorStats& Player, const FMwActorStats& Npc,
		int32 Disposition, bool bFromInterior, const FVector& PlayerPosMw, const FVector& DestPosMw)
	{
		FMwTravelOffer Offer;
		int32 Price = 0;
		if (bFromInterior)
		{
			Price = static_cast<int32>(Content.GmstNumber(TEXT("fMagesGuildTravel"), 30.0));
		}
		else
		{
			const float D = static_cast<float>(FVector::Dist(PlayerPosMw, DestPosMw));
			const float Mult = static_cast<float>(Content.GmstNumber(TEXT("fTravelMult"), 4000.0));
			Price = Mult != 0.f ? static_cast<int32>(D / Mult) : static_cast<int32>(D);
			const float D2 = static_cast<float>(FVector::Dist2D(PlayerPosMw, DestPosMw));
			Offer.Hours = static_cast<int32>(D2 / static_cast<float>(Content.GmstNumber(TEXT("fTravelTimeMult"), 16000.0)));
		}
		Price = FMath::Max(1, Price);
		Offer.Price = MwGrowth::BarterOffer(Content, Player, Npc, Disposition, Price, true);
		return Offer;
	}
}
