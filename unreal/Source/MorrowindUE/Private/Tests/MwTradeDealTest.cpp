/* Runtime step 43: haggle, the offer checks, the disposition change, the restock and the travel offer of
   Data/MwTrade.h against the three ESMs. The player is the Dark Elf male Battlemage of Fay; the merchant is
   arrille. Every expected number is computed here from the formula of OpenMW 0.48 written out again. */

#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwEsmParse.h"
#include "Data/MwGrowth.h"
#include "Data/MwStats.h"
#include "Data/MwTrade.h"
#include "Data/MwWalkRules.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/MwTestUtil.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwTradeDealTest, "MorrowindUE.Data.Trade.Deal", MW_TEST_FLAGS)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwTradeTravelTest, "MorrowindUE.Data.Trade.Travel", MW_TEST_FLAGS)

namespace MwTradeDealTest
{
	FString EsmPath(const FString& Name)
	{
		const FString Repo = FPaths::Combine(FPaths::ProjectDir(), TEXT(".."));
		const FString Direct = FPaths::Combine(Repo, TEXT("runtime"), TEXT("mw"), Name);
		if (FPaths::FileExists(Direct))
		{
			return Direct;
		}
		FString Text;
		TSharedPtr<FJsonObject> Json;
		if (FFileHelper::LoadFileToString(Text, *FPaths::Combine(Repo, TEXT("config"), TEXT("paths.json")))
			&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) && Json.IsValid())
		{
			const FString Other = FPaths::Combine(Json->GetStringField(TEXT("morrowind_data_path")), Name);
			if (FPaths::FileExists(Other))
			{
				return Other;
			}
		}
		return FString();
	}

	// Content, the player and arrille; false when the ESMs are missing (bSkip) or something does not load.
	bool Load(FAutomationTestBase& Test, FMwContent& Content, FMwActorStats& Player, FMwActorStats& Merchant, bool& bSkip)
	{
		bSkip = false;
		const FString Morrowind = EsmPath(TEXT("Morrowind.esm"));
		const FString Tribunal = EsmPath(TEXT("Tribunal.esm"));
		const FString Bloodmoon = EsmPath(TEXT("Bloodmoon.esm"));
		if (Morrowind.IsEmpty() || Tribunal.IsEmpty() || Bloodmoon.IsEmpty())
		{
			Test.AddWarning(TEXT("Morrowind.esm, Tribunal.esm or Bloodmoon.esm is missing: the trade is not checked"));
			bSkip = true;
			return false;
		}
		FString Error;
		return Test.TestTrue(TEXT("the three ESM read"), MwLoadContent({ Morrowind, Tribunal, Bloodmoon }, Content, Error))
			&& Test.TestTrue(TEXT("the player builds"),
				MwStats::BuildPlayer(Content, TEXT("Dark Elf"), false, TEXT("Battlemage"), TEXT("Fay"), Player, Error))
			&& Test.TestTrue(TEXT("arrille builds"), MwStats::ForNpc(Content, TEXT("arrille"), Merchant, Error));
	}

	// x of Trading::haggle written out again.
	float ExpectedX(const FMwContent& Content, const FMwActorStats& P, const FMwActorStats& M, int32 Disposition,
		int32 PlayerOffer, int32 MerchantOffer)
	{
		const bool bBuying = MerchantOffer < 0;
		const int32 A = FMath::Abs(MerchantOffer);
		const int32 B = FMath::Abs(PlayerOffer);
		const int32 D = bBuying ? 100 * (A - B) / A : 100 * (B - A) / B;
		const MwWalkRules::Gmsts G = MwGrowth::WalkGmsts(Content);
		const float Pc = (float(Content.GmstNumber(TEXT("fDispositionMod"), 1.0)) * (Disposition - 50)
			+ P.Skills[24].Value() + 0.1f * P.Attributes[7].Value() + 0.2f * P.Attributes[6].Value())
			* float(MwWalkRules::FatigueTerm(G, P.Fatigue.Current, P.Fatigue.Base));
		const float Npc = (M.Skills[24].Value() + 0.1f * M.Attributes[7].Value() + 0.2f * M.Attributes[6].Value())
			* float(MwWalkRules::FatigueTerm(G, M.Fatigue.Current, M.Fatigue.Base));
		return float(Content.GmstNumber(TEXT("fBargainOfferMulti"), -4.0)) * D
			+ float(Content.GmstNumber(TEXT("fBargainOfferBase"), 50.0)) + int32(Pc - Npc);
	}
}

bool FMwTradeDealTest::RunTest(const FString&)
{
	using namespace MwTradeDealTest;
	FMwContent Content;
	FMwActorStats Player;
	FMwActorStats Merchant;
	bool bSkip = false;
	if (!Load(*this, Content, Player, Merchant, bSkip))
	{
		return bSkip;
	}

	// An offer not worse for the merchant is taken at any roll; a creature never haggles.
	const FMwHaggleResult Even = MwTrade::Haggle(Content, Player, Merchant, true, 50, -100, -100, 100);
	TestTrue(TEXT("an even offer is taken"), Even.bAccepted);
	TestEqual(TEXT("an even offer teaches nothing"), Even.SkillGain, 0.f);
	TestFalse(TEXT("a creature refuses a worse offer"), MwTrade::Haggle(Content, Player, Merchant, false, 50, -90, -100, 1).bAccepted);

	// Buying for 90 what the merchant asks 100 for.
	const float XBuy = ExpectedX(Content, Player, Merchant, 50, -90, -100);
	AddInfo(FString::Printf(TEXT("x buying 100 for 90: %f"), XBuy));
	const FMwHaggleResult Buy1 = MwTrade::Haggle(Content, Player, Merchant, true, 50, -90, -100, 1);
	TestEqual(TEXT("buying, roll 1"), Buy1.bAccepted, 1.f <= XBuy);
	TestEqual(TEXT("buying, roll 100"), MwTrade::Haggle(Content, Player, Merchant, true, 50, -90, -100, 100).bAccepted, 100.f <= XBuy);
	if (Buy1.bAccepted)
	{
		TestEqual(TEXT("buying gain floor(100*10/100)"), Buy1.SkillGain, 10.f);
	}

	// Selling for 110 what the merchant offers 100 for.
	const float XSell = ExpectedX(Content, Player, Merchant, 50, 110, 100);
	AddInfo(FString::Printf(TEXT("x selling 100 for 110: %f"), XSell));
	const FMwHaggleResult Sell1 = MwTrade::Haggle(Content, Player, Merchant, true, 50, 110, 100, 1);
	TestEqual(TEXT("selling, roll 1"), Sell1.bAccepted, 1.f <= XSell);
	if (Sell1.bAccepted)
	{
		TestEqual(TEXT("selling gain floor(100*10/110)"), Sell1.SkillGain, 9.f);
	}
	// A friendly merchant: x is positive, the accepted path and the skill gain are reached.
	const float XFriend = ExpectedX(Content, Player, Merchant, 100, -90, -100);
	AddInfo(FString::Printf(TEXT("x buying 100 for 90 at disposition 100: %f"), XFriend));
	if (TestTrue(TEXT("x is positive at disposition 100"), XFriend >= 1.f))
	{
		const FMwHaggleResult Friend = MwTrade::Haggle(Content, Player, Merchant, true, 100, -90, -100, 1);
		TestTrue(TEXT("a friend takes 90 for 100"), Friend.bAccepted);
		TestEqual(TEXT("buying gain floor(100*10/100)"), Friend.SkillGain, 10.f);
		const FMwHaggleResult FriendSell = MwTrade::Haggle(Content, Player, Merchant, true, 100, 102, 100, 1);
		TestEqual(TEXT("a friend pays 102 for 100"), FriendSell.bAccepted, 1.f <= ExpectedX(Content, Player, Merchant, 100, 102, 100));
		if (FriendSell.bAccepted)
		{
			TestEqual(TEXT("selling gain floor(100*2/102)"), FriendSell.SkillGain, 1.f);
		}
	}
	const FMwHaggleResult LargePurchase = MwTrade::Haggle(Content, Player, Merchant, true, 50, -900000000, -1000000000, -10000);
	TestTrue(TEXT("a large purchase can be accepted"), LargePurchase.bAccepted);
	TestEqual(TEXT("a large concession keeps its percentage"), LargePurchase.SkillGain, 10.f);
	TestFalse(TEXT("a large purchase uses the same acceptance threshold"),
		MwTrade::Haggle(Content, Player, Merchant, true, 50, -900000000, -1000000000, FMath::FloorToInt(XBuy) + 1).bAccepted);

	TestFalse(TEXT("buying and asking for gold"),MwTrade::Haggle(Content, Player, Merchant, true, 50, 5, -100, 1).bAccepted);

	TestTrue(TEXT("nothing offered"), MwTrade::CheckOffer(0, false, 0, 0) == EMwBarterRefusal::NothingOffered);
	TestTrue(TEXT("the player is short"), MwTrade::CheckOffer(-50, true, 49, 0) == EMwBarterRefusal::PlayerGold);
	TestTrue(TEXT("the merchant is short"), MwTrade::CheckOffer(50, true, 0, 49) == EMwBarterRefusal::MerchantGold);
	TestTrue(TEXT("the player pays exactly"), MwTrade::CheckOffer(-50, true, 50, 0) == EMwBarterRefusal::None);
	TestTrue(TEXT("the merchant pays exactly"), MwTrade::CheckOffer(50, true, 0, 50) == EMwBarterRefusal::None);

	TestEqual(TEXT("success disposition"), MwTrade::BarterDispositionDelta(Content, true, true),
		int32(Content.GmstNumber(TEXT("iBarterSuccessDisposition"), 1.0)));
	TestEqual(TEXT("fail disposition"), MwTrade::BarterDispositionDelta(Content, false, true),
		int32(Content.GmstNumber(TEXT("iBarterFailDisposition"), -1.0)));
	TestEqual(TEXT("a creature keeps its disposition"), MwTrade::BarterDispositionDelta(Content, false, false), 0);

	const double Delay = Content.GmstNumber(TEXT("fBarterGoldResetDelay"), 24.0);
	TestTrue(TEXT("the pool is due after the delay"), MwTrade::GoldPoolDue(Content, 10.0 + Delay, 10.0));
	TestFalse(TEXT("not before"), MwTrade::GoldPoolDue(Content, 10.0 + Delay - 0.01, 10.0));

	TArray<FMwEsmNpcItem> Record;
	Record.Add({ -5, TEXT("arrow") });
	Record.Add({ 3, TEXT("bread") });
	Record.Add({ -2, TEXT("potion") });
	const TArray<FMwTradeSlot> Restocked = MwTrade::RestockSlots(Record,
		{ { TEXT("arrow"), 2 }, { TEXT("bread"), 0 }, { TEXT("other"), 7 } });
	if (TestEqual(TEXT("four slots"), Restocked.Num(), 4))
	{
		TestEqual(TEXT("arrow topped up"), Restocked[0].Count, 5);
		TestEqual(TEXT("bread untouched"), Restocked[1].Count, 0);
		TestEqual(TEXT("other untouched"), Restocked[2].Count, 7);
		TestTrue(TEXT("potion added last"), Restocked[3].Id == TEXT("potion") && Restocked[3].Count == 2);
	}
	const TArray<FMwTradeSlot> Plenty = MwTrade::RestockSlots(Record, { { TEXT("arrow"), 9 } });
	TestEqual(TEXT("more than the record stays"), Plenty[0].Count, 9);
	return true;
}

bool FMwTradeTravelTest::RunTest(const FString&)
{
	using namespace MwTradeDealTest;
	FMwContent Content;
	FMwActorStats Player;
	FMwActorStats Npc;
	bool bSkip = false;
	if (!Load(*this, Content, Player, Npc, bSkip))
	{
		return bSkip;
	}
	auto Barter = [&](int32 Price) { return MwGrowth::BarterOffer(Content, Player, Npc, 50, Price, true); };
	const float Mult = float(Content.GmstNumber(TEXT("fTravelMult"), 4000.0));
	const float TimeMult = float(Content.GmstNumber(TEXT("fTravelTimeMult"), 16000.0));
	const int32 Guild = int32(Content.GmstNumber(TEXT("fMagesGuildTravel"), 30.0));
	AddInfo(FString::Printf(TEXT("fTravelMult %f fTravelTimeMult %f fMagesGuildTravel %d"), Mult, TimeMult, Guild));

	const FMwTravelOffer Inside = MwTrade::TravelOffer(Content, Player, Npc, 50, true, FVector::ZeroVector, FVector(100000, 0, 0));
	TestEqual(TEXT("guild price"), Inside.Price, Barter(FMath::Max(1, Guild)));
	TestEqual(TEXT("guild takes no time"), Inside.Hours, 0);

	const FMwTravelOffer Flat = MwTrade::TravelOffer(Content, Player, Npc, 50, false, FVector::ZeroVector, FVector(40000, 30000, 0));
	TestEqual(TEXT("flat price"), Flat.Price, Barter(FMath::Max(1, int32(50000.f / Mult))));
	TestEqual(TEXT("flat hours"), Flat.Hours, int32(50000.f / TimeMult));

	const FMwTravelOffer High = MwTrade::TravelOffer(Content, Player, Npc, 50, false, FVector::ZeroVector, FVector(40000, 30000, 12000));
	TestEqual(TEXT("height does not change hours"), High.Hours, Flat.Hours);
	TestEqual(TEXT("height changes price"), High.Price,
		Barter(FMath::Max(1, int32(FMath::Sqrt(50000.f * 50000.f + 12000.f * 12000.f) / Mult))));

	const FMwTravelOffer Near = MwTrade::TravelOffer(Content, Player, Npc, 50, false, FVector::ZeroVector, FVector(10, 0, 0));
	TestEqual(TEXT("near price is at least 1 before barter"), Near.Price, Barter(1));
	TestEqual(TEXT("near hours"), Near.Hours, 0);
	AddInfo(FString::Printf(TEXT("flat %d/%dh high %d/%dh near %d/%dh"), Flat.Price, Flat.Hours, High.Price, High.Hours,
		Near.Price, Near.Hours));
	return true;
}
