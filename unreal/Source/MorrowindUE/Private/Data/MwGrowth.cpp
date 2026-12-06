/* Runtime step 42: the movement part of the growth step (Data/MwGrowth.h). Every formula is ported from
   OpenMW 0.48: mwclass_npc.cpp getCapacity and getNormalizedEncumbrance, character.cpp 2025-2050 (the move
   fatigue loss), physicssystem.cpp handleJump (the jump fatigue loss), actors.cpp calculateRestoration (the
   fatigue return) and character.cpp 1997-2018 (the athletics usage). */

#include "Data/MwGrowth.h"

namespace MwGrowth
{
	MwWalkRules::Gmsts WalkGmsts(const FMwContent& Content)
	{
		MwWalkRules::Gmsts G;
		G.fMinWalkSpeed = Content.GmstNumber(TEXT("fMinWalkSpeed"), G.fMinWalkSpeed);
		G.fMaxWalkSpeed = Content.GmstNumber(TEXT("fMaxWalkSpeed"), G.fMaxWalkSpeed);
		G.fEncumberedMoveEffect = Content.GmstNumber(TEXT("fEncumberedMoveEffect"), G.fEncumberedMoveEffect);
		G.fSneakSpeedMultiplier = Content.GmstNumber(TEXT("fSneakSpeedMultiplier"), G.fSneakSpeedMultiplier);
		G.fAthleticsRunBonus = Content.GmstNumber(TEXT("fAthleticsRunBonus"), G.fAthleticsRunBonus);
		G.fBaseRunMultiplier = Content.GmstNumber(TEXT("fBaseRunMultiplier"), G.fBaseRunMultiplier);
		G.fSwimRunBase = Content.GmstNumber(TEXT("fSwimRunBase"), G.fSwimRunBase);
		G.fSwimRunAthleticsMult = Content.GmstNumber(TEXT("fSwimRunAthleticsMult"), G.fSwimRunAthleticsMult);
		G.fJumpEncumbranceBase = Content.GmstNumber(TEXT("fJumpEncumbranceBase"), G.fJumpEncumbranceBase);
		G.fJumpEncumbranceMultiplier = Content.GmstNumber(TEXT("fJumpEncumbranceMultiplier"), G.fJumpEncumbranceMultiplier);
		G.fJumpAcrobaticsBase = Content.GmstNumber(TEXT("fJumpAcrobaticsBase"), G.fJumpAcrobaticsBase);
		G.fJumpAcroMultiplier = Content.GmstNumber(TEXT("fJumpAcroMultiplier"), G.fJumpAcroMultiplier);
		G.fJumpRunMultiplier = Content.GmstNumber(TEXT("fJumpRunMultiplier"), G.fJumpRunMultiplier);
		G.fJumpMoveBase = Content.GmstNumber(TEXT("fJumpMoveBase"), G.fJumpMoveBase);
		G.fJumpMoveMult = Content.GmstNumber(TEXT("fJumpMoveMult"), G.fJumpMoveMult);
		G.fFatigueBase = Content.GmstNumber(TEXT("fFatigueBase"), G.fFatigueBase);
		G.fFatigueMult = Content.GmstNumber(TEXT("fFatigueMult"), G.fFatigueMult);
		return G;
	}

	double Capacity(const FMwContent& Content, const FMwActorStats& Stats)
	{
		// mwclass_npc.cpp getCapacity: strength times fEncumbranceStrMult
		return Stats.Attributes[0].Value() * Content.GmstNumber(TEXT("fEncumbranceStrMult"), 5.0);
	}

	double Encumbrance(const FMwContent& Content, const FMwActorStats& Stats, double InventoryWeight)
	{
		// mwclass_npc.cpp getNormalizedEncumbrance
		const double Cap = Capacity(Content, Stats);
		return (Cap <= 0.0) ? 1.0 : InventoryWeight / Cap;
	}

	bool Overloaded(const FMwContent& Content, const FMwActorStats& Stats, double InventoryWeight)
	{
		return InventoryWeight > Capacity(Content, Stats);
	}

	MwWalkRules::PlayerInputs PlayerInputs(const FMwContent& Content, const FMwActorStats& Stats, double InventoryWeight)
	{
		MwWalkRules::PlayerInputs In;
		In.Speed = Stats.Attributes[4].Value();
		In.Athletics = Stats.Skills[8].Value();
		In.Acrobatics = Stats.Skills[20].Value();
		In.NormEncumbrance = Encumbrance(Content, Stats, InventoryWeight);
		In.Sneaking = false;
		In.SwiftSwim = 0.0;
		In.FatigueCur = Stats.Fatigue.Current;
		In.FatigueMax = Stats.Fatigue.Base;
		return In;
	}

	float MoveFatigueLossPerSecond(const FMwContent& Content, bool bRunning, bool bSwimming, double NormEnc)
	{
		// character.cpp 2025-2050
		if (bSwimming && !bRunning)
		{
			return static_cast<float>(Content.GmstNumber(TEXT("fFatigueSwimWalkBase"), 0.0)
				+ NormEnc * Content.GmstNumber(TEXT("fFatigueSwimWalkMult"), 0.0));
		}
		if (bSwimming && bRunning)
		{
			return static_cast<float>(Content.GmstNumber(TEXT("fFatigueSwimRunBase"), 0.0)
				+ NormEnc * Content.GmstNumber(TEXT("fFatigueSwimRunMult"), 0.0));
		}
		if (!bSwimming && bRunning)
		{
			return static_cast<float>(Content.GmstNumber(TEXT("fFatigueRunBase"), 0.0)
				+ NormEnc * Content.GmstNumber(TEXT("fFatigueRunMult"), 0.0));
		}
		return 0.0f;
	}

	float JumpFatigueLoss(const FMwContent& Content, double NormEnc)
	{
		// physicssystem.cpp handleJump
		return static_cast<float>(Content.GmstNumber(TEXT("fFatigueJumpBase"), 0.0)
			+ FMath::Min(1.0, NormEnc) * Content.GmstNumber(TEXT("fFatigueJumpMult"), 0.0));
	}

	float FatigueReturnPerSecond(const FMwContent& Content, const FMwActorStats& Stats)
	{
		// actors.cpp calculateRestoration, awake
		return static_cast<float>(Content.GmstNumber(TEXT("fFatigueReturnBase"), 0.0)
			+ Content.GmstNumber(TEXT("fFatigueReturnMult"), 0.0) * Stats.Attributes[5].Value());
	}

	FMwGrowthEvents TickPlayer(const FMwContent& Content, const FMwEsmClass& Class, const FMwMoveSample& Sample,
		double InventoryWeight, FMwActorStats& Stats, FMwLevelProgress& Progress, FMwMoveCounters& Counters)
	{
		FMwGrowthEvents Events;
		const double NormEnc = Encumbrance(Content, Stats, InventoryWeight);

		// 1. Athletics (character.cpp 1997-2018), only when moving.
		if (Sample.bMoving)
		{
			if (Sample.bSwimming)
			{
				Counters.SecondsSwimming += Sample.Dt;
				while (Counters.SecondsSwimming > 1.0f)
				{
					bool bReady = false;
					if (MwStats::UseSkill(Content, Class, 8, 1, 1.0f, Stats, Progress, bReady))
					{
						Events.SkillsRaised.Add(8);
					}
					Events.bLevelUpReady |= bReady;
					Counters.SecondsSwimming -= 1.0f;
				}
			}
			else if (Sample.bRunning)
			{
				Counters.SecondsRunning += Sample.Dt;
				while (Counters.SecondsRunning > 1.0f)
				{
					bool bReady = false;
					if (MwStats::UseSkill(Content, Class, 8, 0, 1.0f, Stats, Progress, bReady))
					{
						Events.SkillsRaised.Add(8);
					}
					Events.bLevelUpReady |= bReady;
					Counters.SecondsRunning -= 1.0f;
				}
			}
		}

		// 2. Move loss.
		if (!Overloaded(Content, Stats, InventoryWeight))
		{
			const float Loss = MoveFatigueLossPerSecond(Content, Sample.bRunning && Sample.bMoving, Sample.bSwimming, NormEnc) * Sample.Dt;
			if (Stats.Fatigue.Current >= 0.0f)
			{
				Stats.Fatigue.Current = FMath::Max(0.0f, Stats.Fatigue.Current - Loss);
			}
			else
			{
				Stats.Fatigue.Current -= Loss;
			}
		}

		// 3. Jump.
		if (Sample.bJumped)
		{
			bool bReady = false;
			if (MwStats::UseSkill(Content, Class, 20, 0, 1.0f, Stats, Progress, bReady))
			{
				Events.SkillsRaised.Add(20);
			}
			Events.bLevelUpReady |= bReady;
			Stats.Fatigue.Current = FMath::Max(0.0f, Stats.Fatigue.Current - JumpFatigueLoss(Content, NormEnc));
		}

		// 4. Return.
		if (Stats.Fatigue.Current < Stats.Fatigue.Base)
		{
			Stats.Fatigue.Current = FMath::Min(Stats.Fatigue.Base, Stats.Fatigue.Current + Sample.Dt * FatigueReturnPerSecond(Content, Stats));
		}

		return Events;
	}
}

namespace MwGrowth
{
	EMwRestCheck CanRest(bool bInAir, bool bUnderwater, bool bCellNoSleep, bool bFromBed)
	{
		// worldimp.cpp canRest + waitdialog.cpp
		if (bFromBed)
		{
			return EMwRestCheck::Ok;
		}
		if (bUnderwater)
		{
			return EMwRestCheck::Underwater;
		}
		if (bInAir)
		{
			return EMwRestCheck::InAir;
		}
		if (bCellNoSleep)
		{
			return EMwRestCheck::OnlyWait;
		}
		return EMwRestCheck::Ok;
	}

	void RestHours(const FMwContent& Content, FMwActorStats& Stats, int32 Hours, bool bSleep, double InventoryWeight)
	{
		// actors.cpp restoreDynamicStats, called once per hour by the wait dialog
		const double End = Stats.Attributes[5].Value();
		const double Int = Stats.Attributes[1].Value();
		const double fRestMagicMult = Content.GmstNumber(TEXT("fRestMagicMult"), 0.15);
		const double fFatigueReturnBase = Content.GmstNumber(TEXT("fFatigueReturnBase"), 0.0);
		const double fFatigueReturnMult = Content.GmstNumber(TEXT("fFatigueReturnMult"), 0.0);
		const double fEndFatigueMult = Content.GmstNumber(TEXT("fEndFatigueMult"), 0.0);
		for (int32 I = 0; I < Hours; ++I)
		{
			if (bSleep)
			{
				Stats.Health.Current = FMath::Min(Stats.Health.Base, Stats.Health.Current + 0.1 * End);
				Stats.Magicka.Current = FMath::Min(Stats.Magicka.Base, Stats.Magicka.Current + fRestMagicMult * Int);
			}
			if (Stats.Fatigue.Current < Stats.Fatigue.Base)
			{
				const double NormEnc = Encumbrance(Content, Stats, InventoryWeight);
				const double NormEncClamped = FMath::Min(1.0, NormEnc);
				const double x = (fFatigueReturnBase + fFatigueReturnMult * (1.0 - NormEncClamped)) * (fEndFatigueMult * End);
				Stats.Fatigue.Current = FMath::Min(Stats.Fatigue.Base, Stats.Fatigue.Current + 3600.0 * x);
			}
		}
	}

	int32 HoursUntilHealed(const FMwContent& Content, const FMwActorStats& Stats)
	{
		// actors.cpp getHoursToRest
		const double End = Stats.Attributes[5].Value();
		const double Int = Stats.Attributes[1].Value();
		const double fRestMagicMult = Content.GmstNumber(TEXT("fRestMagicMult"), 0.15);
		const double hp = 0.1 * End;
		const double mp = fRestMagicMult * Int;
		const double healthHours = hp > 0.0 ? (Stats.Health.Base - Stats.Health.Current) / hp : 1.0;
		const double magickaHours = mp > 0.0 ? (Stats.Magicka.Base - Stats.Magicka.Current) / mp : 1.0;
		return FMath::CeilToInt(FMath::Max(1.0, FMath::Max(healthHours, magickaHours)));
	}

	bool ReadBook(const FMwContent& Content, const FMwEsmClass& Class, const FString& BookId, TSet<FString>& ReadBooks,
		FMwActorStats& Stats, FMwLevelProgress& Progress, int32& OutSkill, bool& OutLevelUpReady)
	{
		// mwclass_book ActionRead + npcstats.cpp increaseSkill
		OutSkill = -1;
		OutLevelUpReady = false;
		const FString Id = BookId.ToLower();
		const FMwEsmItem* Book = Content.Items.Find(Id);
		if (Book == nullptr || Book->Skill < 0 || ReadBooks.Contains(Id))
		{
			return false;
		}
		const int32 Skill = Book->Skill;
		const bool bResult = MwStats::IncreaseSkill(Content, Class, Skill, Stats, Progress, true /*preserve progress*/, OutLevelUpReady);
		ReadBooks.Add(Id);
		OutSkill = Skill;
		return bResult;
	}
}

namespace MwGrowth
{
	const TCHAR* SkillGmstId(int32 Skill)
	{
		static const TCHAR* const Ids[27] = { TEXT("sSkillBlock"), TEXT("sSkillArmorer"), TEXT("sSkillMediumarmor"),
			TEXT("sSkillHeavyarmor"), TEXT("sSkillBluntweapon"), TEXT("sSkillLongblade"), TEXT("sSkillAxe"),
			TEXT("sSkillSpear"), TEXT("sSkillAthletics"), TEXT("sSkillEnchant"), TEXT("sSkillDestruction"),
			TEXT("sSkillAlteration"), TEXT("sSkillIllusion"), TEXT("sSkillConjuration"), TEXT("sSkillMysticism"),
			TEXT("sSkillRestoration"), TEXT("sSkillAlchemy"), TEXT("sSkillUnarmored"), TEXT("sSkillSecurity"),
			TEXT("sSkillSneak"), TEXT("sSkillAcrobatics"), TEXT("sSkillLightarmor"), TEXT("sSkillShortblade"),
			TEXT("sSkillMarksman"), TEXT("sSkillMercantile"), TEXT("sSkillSpeechcraft"), TEXT("sSkillHandtohand") };
		return (Skill >= 0 && Skill < 27) ? Ids[Skill] : nullptr;
	}

	FString SkillRaisedMessage(const FMwContent& Content, int32 Skill, int32 NewBase, bool bBook)
	{
		const TCHAR* Id = SkillGmstId(Skill);
		const FString Name = Id ? Content.GmstText(Id, Id) : FString::FromInt(Skill);
		FString Message = Content.GmstText(TEXT("sNotifyMessage39"), TEXT("Your %s skill increased to %d."));
		Message = Message.Replace(TEXT("%s"), *Name).Replace(TEXT("%d"), *FString::FromInt(NewBase));
		if (bBook)
		{
			Message = Content.GmstText(TEXT("sBookSkillMessage"), TEXT("You have read a skill book.")) + TEXT("\n") + Message;
		}
		return Message;
	}

	FString LevelUpReadyMessage(const FMwContent& Content)
	{
		return Content.GmstText(TEXT("sLevelUpMsg"), TEXT("You should rest and meditate on what you've learned."));
	}

	FString LevelUpClassImage(int32 CombatIncreases, int32 MagicIncreases, int32 StealthIncreases)
	{
		FString Ret = TEXT("acrobat");
		const int32 Total = CombatIncreases + MagicIncreases + StealthIncreases;
		if (Total == 0)
		{
			return Ret;
		}
		const int32 Combat = static_cast<int32>(static_cast<float>(CombatIncreases) / Total * 10.f);
		const int32 Magic = static_cast<int32>(static_cast<float>(MagicIncreases) / Total * 10.f);
		const int32 Stealth = static_cast<int32>(static_cast<float>(StealthIncreases) / Total * 10.f);
		if (Combat > 7) { Ret = TEXT("warrior"); }
		else if (Magic > 7) { Ret = TEXT("mage"); }
		else if (Stealth > 7) { Ret = TEXT("thief"); }
		switch (Combat)
		{
		case 7: Ret = TEXT("warrior"); break;
		case 6: Ret = Stealth == 1 ? TEXT("barbarian") : (Stealth == 3 ? TEXT("crusader") : TEXT("knight")); break;
		case 5: Ret = Stealth == 3 ? TEXT("scout") : TEXT("archer"); break;
		case 4: Ret = TEXT("rogue"); break;
		default: break;
		}
		switch (Magic)
		{
		case 7: Ret = TEXT("mage"); break;
		// The original compares combatIncreases (not the fraction) with 3 here; kept as it is.
		case 6: Ret = Combat == 2 ? TEXT("sorcerer") : (CombatIncreases == 3 ? TEXT("healer") : TEXT("battlemage")); break;
		case 5: Ret = TEXT("witchhunter"); break;
		case 4: Ret = TEXT("spellsword"); break;
		default: break;
		}
		switch (Stealth)
		{
		case 7: Ret = TEXT("thief"); break;
		case 6: Ret = Magic == 1 ? TEXT("agent") : (MagicIncreases == 3 ? TEXT("assassin") : TEXT("acrobat")); break;
		case 5: Ret = MagicIncreases == 3 ? TEXT("monk") : TEXT("pilgrim"); break;
		case 3: if (Magic == 3) { Ret = TEXT("bard"); } break;
		default: break;
		}
		return Ret;
	}

	bool OffersTraining(const FMwContent& Content, const FString& NpcId)
	{
		const FMwEsmNpc* Npc = Content.Npcs.Find(NpcId.ToLower());
		return Npc != nullptr && (Npc->Services & 0x4000) != 0;
	}

	TArray<int32> TrainerSkills(const FMwActorStats& Trainer)
	{
		TArray<int32> Order;
		for (int32 I = 0; I < 27; ++I)
		{
			Order.Add(I);
		}
		Order.StableSort([&Trainer](int32 A, int32 B)
		{
			const int32 VA = Trainer.Skills[A].Value();
			const int32 VB = Trainer.Skills[B].Value();
			return VA != VB ? VA > VB : A < B;
		});
		Order.SetNum(3);
		return Order;
	}

	int32 BarterOffer(const FMwContent& Content, const FMwActorStats& Player, const FMwActorStats& Seller, int32 Disposition, int32 BasePrice, bool bBuying)
	{
		if (BasePrice == 0)
		{
			return 0;
		}

		const MwWalkRules::Gmsts Gmsts = WalkGmsts(Content);

		const auto ActorRating = [&Gmsts](const FMwActorStats& Actor, int32 DispositionOffset) -> float
		{
			const float Mercantile = FMath::Min(static_cast<float>(Actor.Skills[24].Value()), 100.f);
			const float Luck = FMath::Min(0.1f * Actor.Attributes[7].Value(), 10.f);
			const float Personality = FMath::Min(0.2f * Actor.Attributes[6].Value(), 10.f);

			const float Rating = DispositionOffset + Mercantile + Luck + Personality;
			return Rating * static_cast<float>(MwWalkRules::FatigueTerm(Gmsts, Actor.Fatigue.Current, Actor.Fatigue.Base));
		};

		const float PlayerRating = ActorRating(Player, Disposition - 50);
		const float SellerRating = ActorRating(Seller, 0);

		const float Scale = bBuying
			? (100.0f - (PlayerRating - SellerRating) / 2.0f) * 0.01f
			: (50.f - 0.5f * (SellerRating - PlayerRating)) * 0.01f;

		const float Scaled = static_cast<float>(BasePrice) * Scale;
		return FMath::Max(1, static_cast<int32>(Scaled));
	}

	int32 TrainingPrice(const FMwContent& Content, const FMwActorStats& Player, const FMwActorStats& Trainer, int32 Skill,
		int32 Disposition)
	{
		const int32 Mod = static_cast<int32>(Content.GmstNumber(TEXT("iTrainingMod"), 10.0));
		const int32 Base = FMath::Max(1, Player.Skills[Skill].Base * Mod);
		return BarterOffer(Content, Player, Trainer, Disposition, Base, true);
	}

	EMwTrainRefusal CanTrain(const FMwContent& Content, const FMwActorStats& Player, const FMwActorStats& Trainer,
		int32 Skill, int32 Price, int32 PlayerGold)
	{
		if (Price > PlayerGold)
		{
			return EMwTrainRefusal::NotEnoughGold;
		}
		if (Trainer.Skills[Skill].Value() <= Player.Skills[Skill].Base)
		{
			return EMwTrainRefusal::TrainerSkillTooLow;
		}
		// You can not train a skill above its governing attribute.
		const FMwEsmSkill* Record = Content.Skills.Find(Skill);
		const int32 Attribute = Record ? Record->Attribute : 0;
		if (Player.Skills[Skill].Base >= Player.Attributes[Attribute].Base)
		{
			return EMwTrainRefusal::AttributeTooLow;
		}
		return EMwTrainRefusal::None;
	}
}
