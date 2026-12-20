#pragma once

#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwDialogue.h"

/* The character statistics of an actor, the way tools/tes3tool/stats.py computes them (runtime step 41):
   the player (BuildPlayer), a person (ForNpc, with or without the auto-calculation) and a creature
   (ForCreature).

   stats.py is the reference: an actor keeps eight attributes, 27 skills, the health, the magicka and the fatigue,
   and the fortifying abilities of the species and the birthsign are applied on top of the base values. The
   magicka multiplier comes from the GMST records: fPCbaseMagickaMult for the player and fNPCbaseMagickaMult for
   an NPC (a person). Without the GMST the multiplier is 1.0 for a player and 2.0 for an NPC, with one warning. */

struct FMwStat
{
	int32 Base = 0;
	int32 Modifier = 0;
	int32 Value() const { return Base + Modifier; }
};

struct FMwDynamicStat
{
	float Base = 0.f;
	float Current = 0.f;
};

/* Level progress and skill growth of an actor (OpenMW 0.48 NpcStats): the level progress, the skill increases
   per attribute and per specialization and the progress of each skill. No windows, no messages: the functions
   of namespace MwStats only change the data and say what happened. */
struct FMwLevelProgress
{
	int32 Progress = 0;            // mLevelProgress
	int32 SkillIncreases[8] = {};  // mSkillIncreases, by attribute
	int32 SpecIncreases[3] = {};   // mSpecIncreases, by specialization
	float SkillProgress[27] = {};  // SkillValue::mProgress
};

struct FMwActorStats
{
	int32 Level = 1;
	bool bPlayer = false;
	// The pending death notification of one placed reference (the second slice of the generic runtime combat):
	// true from the hit that took the reference from above zero health to zero until ConsumeActorCombatDeath
	// takes it back, so the notification survives a save/load. False in every base record.
	bool bCombatDeathPending = false;
	// The script combat overrides of one placed reference (OpenMW mFight/mCombat): -1 means the natural
	// fight value (never set by a script), 0..100 the fight percentage a script set. Saved with the per-ref
	// record as the optional script_fight.
	int8 ScriptFight = -1;
	// The script combat override of one placed reference (OpenMW mCombat): 0 natural, 1 forced toward the
	// player, -1 stop. Saved with the per-ref record as the optional script_combat.
	int8 ScriptCombat = 0;
	float FortifyMaxMagicka = 0.f;
	FMwStat Attributes[8] = {};
	FMwStat Skills[27] = {};
	FMwDynamicStat Health, Magicka, Fatigue;
	TArray<FString> Abilities;   // the ability ids that were applied, lower-cased
	// Explicit lower-case spell id overrides versus the content defaults, for future script spellbook support:
	// never applied effect ids. Empty means the content defaults stand.
	TArray<FString> GrantedSpells;
	TArray<FString> RemovedSpells;
	// The active levitation potion dose (effect id 10): the seconds left and the magnitude the drink rolled.
	// Both zero means no dose; the save writes the pair only when both are positive and clamps an
	// inconsistent pair back to inactive. A repeated drink refreshes this single supported dose.
	float LevitationSeconds = 0.f;
	float LevitationMagnitude = 0.f;
	// The active Restore Health potion dose (effect id 75): the seconds left and the health per second the
	// drink rolled. Both zero means no dose; the save writes the pair only when both are positive and clamps
	// an inconsistent pair back to inactive. A single dose is active at a time: a second drink while the dose
	// is active is rejected, not wasted on a refresh.
	float RestoreHealthSeconds = 0.f;
	float RestoreHealthMagnitude = 0.f;
	// The runtime half of OpenMW HitOnMe (mLastHitAttempt): the lower-case id of the item that last struck
	// this actor, empty for an unarmed hit. Saved with the per-ref record as the optional combat_last_hit_item.
	FString CombatLastHitItem;
};

// What a script does with a stat (MWScript::Stats of OpenMW 0.48, mwscript_statsextensions.cpp): GetHealth,
// SetHealth, ModHealth, ModCurrentHealth, GetHealthGetRatio and the same for every attribute and skill.
enum class EMwStatOp : uint8 { Get, Set, Mod, ModCurrent, GetRatio };

namespace MwStats
{
	/* The stat functions of the scripts, on one actor. Stat is the name the scripts use: the eight attributes
	   ("strength" .. "luck"), the 27 skills ("block" .. "handtohand"), "health", "magicka", "fatigue" and
	   "level". False for an unknown name or an op that name does not have (ModCurrent of an attribute, GetRatio
	   of a skill); OutResult is what Get and GetRatio answer. The rules are the opcodes of OpenMW 0.48:
	   OpGet/Set/ModAttribute (modStat), OpGet/Set/Mod/ModCurrentDynamic, OpGetDynamicGetRatio,
	   OpGet/Set/ModSkill, OpGet/SetLevel. */
	bool ScriptStat(const FMwContent& Content, FMwActorStats& Stats, const FString& Stat, EMwStatOp Op, float Value,
		float& OutResult);
	// The index of an attribute or a skill by its script name, -1 for none.
	int32 AttributeIndex(const FString& Name);
	int32 SkillIndex(const FString& Name);

	// Rounds the way OpenMW rounds a half: halves round to even (stats.py round_ieee_754).
	int32 RoundIeee754(double Value);
	// Sets one attribute and keeps the side effects of Stats.set_attribute in stats.py: an INT change recalculates
	// the magicka, a change of strength, willpower, agility or endurance recalculates the fatigue (the ratio of the
	// current fatigue to the base stays).
	void SetAttribute(const FMwContent& Content, FMwActorStats& Stats, int32 Index, int32 Base, int32 Modifier);
	// Sets the base and the current magicka of the actor: intelligence times the multiplier plus the fortify
	// magicka; the current stays at the ratio of the previous base.
	void RecalculateMagicka(const FMwContent& Content, FMwActorStats& Stats);
	// Applies the type-1 spells of the actor (fortify attribute 79, fortify skill 83, fortify max magicka 84).
	void ApplyAbilities(const FMwContent& Content, FMwActorStats& Stats, const TArray<FString>& SpellIds);
	// The player: Dark Elf male, Battlemage, Fay, level 1 (stats.py build_player). False + Error for an unknown
	// race or class; a missing birthsign simply carries no spells.
	bool BuildPlayer(const FMwContent& Content, const FString& RaceId, bool bFemale, const FString& ClassId,
		const FString& BirthsignId, FMwActorStats& Out, FString& Error);
	// A person by id. False + Error for an unknown person, or for an auto-calculated record whose race or class
	// is missing from the store.
	bool ForNpc(const FMwContent& Content, const FString& NpcId, FMwActorStats& Out, FString& Error);
	// A creature by id. False + Error for an unknown creature.
	bool ForCreature(const FMwContent& Content, const FString& CreatureId, FMwActorStats& Out, FString& Error);
	// The progress requirement of one skill of the actor (OpenMW NpcStats::getSkillProgressRequirement): 1 + base, times the
	// type factor (fMajorSkillBonus for a major skill, fMinorSkillBonus for a minor one, fMiscSkillBonus otherwise), times
	// fSpecialSkillBonus when the skill's specialization is the class's. Missing GMST records carry the Morrowind defaults.
	float SkillProgressRequirement(const FMwContent& Content, const FMwEsmClass& Class, const FMwActorStats& Stats, int32 Skill);
	// True when the skill went up (OpenMW NpcStats::increaseSkill). OutLevelUpReady - the Progress reached iLevelUpTotal,
	// the "rest and meditate" moment. bPreserveProgress keeps the progress of the skill. A skill at 100 or more does not grow.
	bool IncreaseSkill(const FMwContent& Content, const FMwEsmClass& Class, int32 Skill, FMwActorStats& Stats,
		FMwLevelProgress& Progress, bool bPreserveProgress, bool& OutLevelUpReady);
	// usageType -1 means gain 1; 0..3 - the SKIL UseValues[usageType]; true when the skill went up
	// (OpenMW NpcStats::useSkill). ExtraFactor multiplies the gain.
	bool UseSkill(const FMwContent& Content, const FMwEsmClass& Class, int32 Skill, int32 UsageType, float ExtraFactor,
		FMwActorStats& Stats, FMwLevelProgress& Progress, bool& OutLevelUpReady);
	// The attribute multiplier of a level-up (OpenMW NpcStats::getLevelupAttributeMultiplier): 1 without increases,
	// otherwise the iLevelUpNNMult of the smaller of the increase count and 10.
	int32 LevelupAttributeMultiplier(const FMwContent& Content, const FMwLevelProgress& Progress, int32 Attribute);
	// The level-up (OpenMW NpcStats::levelUp): Progress -= iLevelUpTotal (never below 0), SkillIncreases = 0, health base
	// += Endurance base * fLevelUpHealthEndMult, current = max(1, current + gain), level + 1.
	void LevelUp(const FMwContent& Content, FMwActorStats& Stats, FMwLevelProgress& Progress);
	/* The skills and the attributes the filter of Data/MwDialogue.h reads for the player, by the
	   index it asks for: the 8 attributes and the 27 skills of an actor. The level of the character is
	   not this function's business. */
	inline void FillDialoguePlayer(const FMwActorStats& Stats, MwDialogue::FPlayer& Out)
	{
		for (int32 I = 0; I < 8; ++I)
		{
			Out.Attributes.Add(I, Stats.Attributes[I].Value());
		}
		for (int32 I = 0; I < 27; ++I)
		{
			Out.Skills.Add(I, Stats.Skills[I].Value());
		}
	}
}
