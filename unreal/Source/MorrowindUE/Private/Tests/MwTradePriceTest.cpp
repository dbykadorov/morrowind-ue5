/* Runtime step: the trade part of the growth step (Data/MwTrade.h) against the three ESMs. The player is the
   Dark Elf male Battlemage of Fay; the merchant is arrille. Every expected number is computed here from the
   formula of MwGrowth::BarterOffer. */

#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwGrowth.h"
#include "Data/MwStats.h"
#include "Data/MwTrade.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/MwTestUtil.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwTradePriceTest, "MorrowindUE.Data.Trade.Price", MW_TEST_FLAGS)

namespace MwTradePriceTest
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
}

bool FMwTradePriceTest::RunTest(const FString&)
{
	using namespace MwTradePriceTest;
	const FString Morrowind = EsmPath(TEXT("Morrowind.esm"));
	const FString Tribunal = EsmPath(TEXT("Tribunal.esm"));
	const FString Bloodmoon = EsmPath(TEXT("Bloodmoon.esm"));
	if (Morrowind.IsEmpty() || Tribunal.IsEmpty() || Bloodmoon.IsEmpty())
	{
		AddWarning(TEXT("Morrowind.esm, Tribunal.esm or Bloodmoon.esm is missing: the price is not checked"));
		return true;
	}
	FMwContent Content;
	FString Error;
	if (!TestTrue(TEXT("the three ESM read"), MwLoadContent({ Morrowind, Tribunal, Bloodmoon }, Content, Error)))
	{
		return false;
	}
	FMwActorStats Player;
	if (!TestTrue(TEXT("the player builds"),
		MwStats::BuildPlayer(Content, TEXT("Dark Elf"), false, TEXT("Battlemage"), TEXT("Fay"), Player, Error)))
	{
		return false;
	}
	FMwActorStats Merchant;
	if (!TestTrue(TEXT("arrille builds"), MwStats::ForNpc(Content, TEXT("arrille"), Merchant, Error)))
	{
		return false;
	}

	// The ids of the kinds: first in the sorted order of the ids that match.
	auto FirstItem = [&](const FString& Record, bool WantEnch, bool OnlyKey) -> FString
	{
		TArray<FString> Ids;
		Content.Items.GetKeys(Ids);
		Ids.Sort();
		for (const FString& Id : Ids)
		{
			const FMwEsmItem& Item = Content.Items[Id];
			if (Item.Record != Record) { continue; }
			if (Record == TEXT("WEAP") && (!Item.Enchant.IsEmpty()) != WantEnch) { continue; }
			if (Record == TEXT("MISC") && OnlyKey && Item.IsKey == 0) { continue; }
			return Id;
		}
		return FString();
	};
	auto FirstArmor = [&]() -> FString
	{
		TArray<FString> Ids;
		Content.Wearables.GetKeys(Ids);
		Ids.Sort();
		for (const FString& Id : Ids)
		{
			if (Content.Wearables[Id].Record == TEXT("ARMO")) { return Id; }
		}
		return FString();
	};
	auto FirstClothing = [&]() -> FString
	{
		TArray<FString> Ids;
		Content.Wearables.GetKeys(Ids);
		Ids.Sort();
		for (const FString& Id : Ids)
		{
			if (Content.Wearables[Id].Record == TEXT("CLOT")) { return Id; }
		}
		return FString();
	};
	const FString PlainWeapon = FirstItem(TEXT("WEAP"), false, false);
	const FString EnchWeapon = FirstItem(TEXT("WEAP"), true, false);
	const FString Potion = FirstItem(TEXT("ALCH"), false, false);
	const FString Key = FirstItem(TEXT("MISC"), false, true);
	const FString Armor = FirstArmor();
	const FString Clothing = FirstClothing();
	AddInfo(FString::Printf(TEXT("weapon: %s"), *PlainWeapon));
	AddInfo(FString::Printf(TEXT("enchanted weapon: %s"), *EnchWeapon));
	AddInfo(FString::Printf(TEXT("potion: %s"), *Potion));
	AddInfo(FString::Printf(TEXT("key: %s"), *Key));
	AddInfo(FString::Printf(TEXT("armor: %s"), *Armor));
	AddInfo(FString::Printf(TEXT("clothing: %s"), *Clothing));
	if (!TestTrue(TEXT("a plain weapon"), !PlainWeapon.IsEmpty())) { return false; }
	if (!TestTrue(TEXT("an enchanted weapon"), !EnchWeapon.IsEmpty())) { return false; }
	if (!TestTrue(TEXT("a potion"), !Potion.IsEmpty())) { return false; }
	if (!TestTrue(TEXT("a key"), !Key.IsEmpty())) { return false; }
	if (!TestTrue(TEXT("an armor"), !Armor.IsEmpty())) { return false; }
	if (!TestTrue(TEXT("a clothing"), !Clothing.IsEmpty())) { return false; }

	// (a) The barter service of the merchant.
	const int32 ArrilleServices = Content.Npcs.Contains(TEXT("arrille")) ? Content.Npcs[TEXT("arrille")].Services : 0;
	AddInfo(FString::Printf(TEXT("arrille services: 0x%04x"), ArrilleServices));
	TestFalse(TEXT("no services sells nothing"), MwTrade::OffersBarter(0));
	TestTrue(TEXT("magic items sell something"), MwTrade::OffersBarter(MwTrade::ServiceMagicItems));
	TestTrue(TEXT("arrille offers barter"), MwTrade::OffersBarter(ArrilleServices));

	// (b) canSell.
	TestTrue(TEXT("plain weapon buys"), MwTrade::CanSell(Content, PlainWeapon, MwTrade::ServiceWeapon));
	TestFalse(TEXT("plain weapon is no potion"), MwTrade::CanSell(Content, PlainWeapon, MwTrade::ServicePotions));
	TestFalse(TEXT("enchanted weapon is no potion"), MwTrade::CanSell(Content, EnchWeapon, MwTrade::ServicePotions));
	TestTrue(TEXT("enchanted weapon buys with magic"), MwTrade::CanSell(Content, EnchWeapon, MwTrade::ServicePotions | MwTrade::ServiceMagicItems));
	TestTrue(TEXT("a potion buys"), MwTrade::CanSell(Content, Potion, MwTrade::ServicePotions));
	TestFalse(TEXT("a potion is no weapon"), MwTrade::CanSell(Content, Potion, MwTrade::ServiceWeapon | MwTrade::ServiceMagicItems));
	TestFalse(TEXT("a key cannot be sold"), MwTrade::CanSell(Content, Key, MwTrade::ServiceAllItems));
	TestFalse(TEXT("gold_001 cannot be sold"), MwTrade::CanSell(Content, TEXT("gold_001"), MwTrade::ServiceAllItems));
	TestFalse(TEXT("an unknown id cannot be sold"), MwTrade::CanSell(Content, TEXT("no such item"), MwTrade::ServiceAllItems));
	TestTrue(TEXT("an armor buys"), MwTrade::CanSell(Content, Armor, MwTrade::ServiceArmor));
	TestTrue(TEXT("a clothing buys"), MwTrade::CanSell(Content, Clothing, MwTrade::ServiceClothing));
	TestFalse(TEXT("a clothing is no armor"), MwTrade::CanSell(Content, Clothing, MwTrade::ServiceArmor));

	// (c) getEffectiveValue.
	const double PlainValue = Content.Items[PlainWeapon].Value;
	TestEqual(TEXT("the effective value"), MwTrade::EffectiveValue(Content, PlainWeapon, 3), static_cast<int32>(PlainValue * 3));
	TestEqual(TEXT("an unknown id is 0"), MwTrade::EffectiveValue(Content, TEXT("no such item"), 3), 0);

	// (d) updateOffer.
	for (int32 Disp : { 30, 50, 90 })
	{
		for (int32 Base : { 1, 100 })
		{
			const int32 Buy = MwGrowth::BarterOffer(Content, Player, Merchant, Disp, Base, true);
			const int32 Sell = MwGrowth::BarterOffer(Content, Player, Merchant, Disp, Base, false);
			const int32 Cap = static_cast<int32>(FMath::Max(1.f, 0.75f * static_cast<float>(Base)));
			TestEqual(TEXT("the buy offer"), MwTrade::StackOffer(Content, Player, Merchant, Disp, Base, true, true), -FMath::Max(Cap, Buy));
			TestEqual(TEXT("the npc sell offer"), MwTrade::StackOffer(Content, Player, Merchant, Disp, Base, false, true), FMath::Min(Cap, Sell));
			TestEqual(TEXT("the creature sell offer"), MwTrade::StackOffer(Content, Player, Merchant, Disp, Base, false, false), Sell);
			TestTrue(TEXT("the buy offer is at least the cap"), -MwTrade::StackOffer(Content, Player, Merchant, Disp, Base, true, true) >= Cap);
			TestTrue(TEXT("the npc sell offer is at most the cap"), MwTrade::StackOffer(Content, Player, Merchant, Disp, Base, false, true) <= Cap);
			AddInfo(FString::Printf(TEXT("disp %d base %d sell %d (cap %d buy %d)"), Disp, Base, Sell, Cap, Buy));
		}
	}
	return true;
}
