#pragma once
#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwStats.h"
#include "Data/MwWalkRules.h"

struct FMwMoveCounters { float SecondsRunning = 0.f; float SecondsSwimming = 0.f; };
struct FMwMoveSample { float Dt = 0.f; bool bMoving = false; bool bRunning = false; bool bSwimming = false; bool bJumped = false; };
struct FMwGrowthEvents { TArray<int32> SkillsRaised; bool bLevelUpReady = false; };

namespace MwGrowth
{
	MwWalkRules::Gmsts WalkGmsts(const FMwContent& Content);
	double Capacity(const FMwContent& Content, const FMwActorStats& Stats);
	double Encumbrance(const FMwContent& Content, const FMwActorStats& Stats, double InventoryWeight);
	bool Overloaded(const FMwContent& Content, const FMwActorStats& Stats, double InventoryWeight);
	MwWalkRules::PlayerInputs PlayerInputs(const FMwContent& Content, const FMwActorStats& Stats, double InventoryWeight);
	float MoveFatigueLossPerSecond(const FMwContent& Content, bool bRunning, bool bSwimming, double NormEnc);
	float JumpFatigueLoss(const FMwContent& Content, double NormEnc);
	float FatigueReturnPerSecond(const FMwContent& Content, const FMwActorStats& Stats);
	FMwGrowthEvents TickPlayer(const FMwContent& Content, const FMwEsmClass& Class, const FMwMoveSample& Sample,
		double InventoryWeight, FMwActorStats& Stats, FMwLevelProgress& Progress, FMwMoveCounters& Counters);
}

enum class EMwRestCheck : uint8 { Ok, OnlyWait, InAir, Underwater };

namespace MwGrowth
{
	EMwRestCheck CanRest(bool bInAir, bool bUnderwater, bool bCellNoSleep, bool bFromBed);
	void RestHours(const FMwContent& Content, FMwActorStats& Stats, int32 Hours, bool bSleep, double InventoryWeight);
	int32 HoursUntilHealed(const FMwContent& Content, const FMwActorStats& Stats);
	bool ReadBook(const FMwContent& Content, const FMwEsmClass& Class, const FString& BookId, TSet<FString>& ReadBooks,
		FMwActorStats& Stats, FMwLevelProgress& Progress, int32& OutSkill, bool& OutLevelUpReady);
}

namespace MwGrowth
{
	// The GMST of a skill name, ESM::Skill::sSkillNameIds ("sSkillBlock" .. "sSkillHandtohand"); null out of range.
	const TCHAR* SkillGmstId(int32 Skill);
	// npcstats.cpp increaseSkill: sNotifyMessage39 ("Your %s skill increased to %d.") with the GMST name of the skill
	// and the new base; a book puts sBookSkillMessage on a line before it.
	FString SkillRaisedMessage(const FMwContent& Content, int32 Skill, int32 NewBase, bool bBook);
	// sLevelUpMsg: the progress reached iLevelUpTotal ("You should rest and meditate on what you've learned.").
	FString LevelUpReadyMessage(const FMwContent& Content);
	// levelupdialog.cpp getLevelupClassImage: the picture of textures/levelup/ for the skill increases of the level by
	// specialization (combat, magic, stealth) - "acrobat" when there are none.
	FString LevelUpClassImage(int32 CombatIncreases, int32 MagicIncreases, int32 StealthIncreases);
}

// Why a training is refused (trainingwindow.cpp onTrainingSelected), in the order it is checked.
enum class EMwTrainRefusal : uint8 { None, NotEnoughGold, TrainerSkillTooLow, AttributeTooLow };

namespace MwGrowth
{
	// The NPC record offers the Training service (AIDT services bit 0x4000, mwclass_npc.cpp getServices).
	bool OffersTraining(const FMwContent& Content, const FString& NpcId);
	// The three skills a trainer teaches: the best by value, ties by the lower index (trainingwindow.cpp sortSkills).
	TArray<int32> TrainerSkills(const FMwActorStats& Trainer);
	// MechanicsManager::getBarterOffer of OpenMW 0.48: the price the seller asks (bBuying) or pays.
	int32 BarterOffer(const FMwContent& Content, const FMwActorStats& Player, const FMwActorStats& Seller, int32 Disposition,
		int32 BasePrice, bool bBuying);
	// max(1, player base skill * iTrainingMod) through BarterOffer (trainingwindow.cpp setPtr).
	int32 TrainingPrice(const FMwContent& Content, const FMwActorStats& Player, const FMwActorStats& Trainer, int32 Skill,
		int32 Disposition);
	EMwTrainRefusal CanTrain(const FMwContent& Content, const FMwActorStats& Player, const FMwActorStats& Trainer,
		int32 Skill, int32 Price, int32 PlayerGold);
}
