/* Runtime step 41: the character statistics of an actor, the way tools/tes3tool/stats.py computes them. */

#include "Data/MwStats.h"
#include "MwLog.h"

#include <algorithm>
#include <cmath>

namespace MwStats
{
	// the attributes, in the order of stats.py
	static constexpr int32 AttrStrength = 0;
	static constexpr int32 AttrIntelligence = 1;
	static constexpr int32 AttrWillpower = 2;
	static constexpr int32 AttrAgility = 3;
	static constexpr int32 AttrEndurance = 5;

	// the magic effects we know how to apply (all other effects are skipped)
	static constexpr int32 EffectFortifyAttribute = 79;
	static constexpr int32 EffectFortifySkill = 83;
	static constexpr int32 EffectFortifyMaxMagicka = 84;

	// class specializations (OpenMW 0.48 ESM::Class::Combat / Magic / Stealth)
	static constexpr int32 ClassSpecCombat = 0;
	static constexpr int32 ClassSpecStealth = 2;

	// The magicka multiplier of the actor: the GMST of the load order, 1.0 for the player and 2.0 for an NPC
	// when it is missing. One warning line, the way stats.py would fall back silently.
	static double MagickaMult(const FMwContent& Content, bool bPlayer)
	{
		const FString Key = bPlayer ? TEXT("fpcbasemagickamult") : TEXT("fnpcbasemagickamult");
		const FMwEsmGmst* Gmst = Content.Gmsts.Find(Key);
		if (Gmst != nullptr)
		{
			return Gmst->Number;
		}
		const double Fallback = bPlayer ? 1.0 : 2.0;
		// Once per GMST: the stats of every actor ask for it.
		static bool bWarned[2] = { false, false };
		if (!bWarned[bPlayer ? 0 : 1])
		{
			bWarned[bPlayer ? 0 : 1] = true;
			UE_LOG(LogMw, Warning, TEXT("MwStats: no %s GMST: the magicka multiplier is %.1f"), *Key, Fallback);
		}
		return Fallback;
	}

	static void RecalcFatigue(FMwActorStats& Stats)
	{
		const int32 Strength = Stats.Attributes[AttrStrength].Base + Stats.Attributes[AttrStrength].Modifier;
		const int32 Willpower = Stats.Attributes[AttrWillpower].Base + Stats.Attributes[AttrWillpower].Modifier;
		const int32 Agility = Stats.Attributes[AttrAgility].Base + Stats.Attributes[AttrAgility].Modifier;
		const int32 Endurance = Stats.Attributes[AttrEndurance].Base + Stats.Attributes[AttrEndurance].Modifier;
		const int32 Total = Strength + Willpower + Agility + Endurance;
		const int32 Base = Total >= 0 ? Total : 0;
		const double OldBase = Stats.Fatigue.Base;
		const double OldCurrent = Stats.Fatigue.Current;
		const double Ratio = (OldBase > 0.0) ? (OldCurrent / OldBase) : 0.0;
		Stats.Fatigue.Base = static_cast<float>(Base);
		Stats.Fatigue.Current = static_cast<float>(Base * Ratio);
	}

	static void SetSkill(FMwActorStats& Stats, int32 Index, int32 Base, int32 Modifier)
	{
		if (!(0 <= Index && Index < 27))
		{
			return;
		}
		const FMwStat Current = Stats.Skills[Index];
		if (Current.Base == Base && Current.Modifier == Modifier)
		{
			return;
		}
		Stats.Skills[Index] = { Base, Modifier };
	}

	static void SetHealth(FMwActorStats& Stats, int32 Value)
	{
		Stats.Health.Base = static_cast<float>(Value);
		Stats.Health.Current = static_cast<float>(Value);
	}

	static void SetMagicka(FMwActorStats& Stats, float Value)
	{
		Stats.Magicka.Base = Value;
		Stats.Magicka.Current = Value;
	}

	static void SetFatigue(FMwActorStats& Stats, float Value)
	{
		Stats.Fatigue.Base = Value;
		Stats.Fatigue.Current = Value;
	}

	// health = floor(0.5 * (strength + endurance)) by base
	static void UpdateHealth(FMwActorStats& Stats)
	{
		const int32 Endurance = Stats.Attributes[AttrEndurance].Base;
		const int32 Strength = Stats.Attributes[AttrStrength].Base;
		const int32 Health = static_cast<int32>(std::floor(0.5 * (Strength + Endurance)));
		Stats.Health.Base = static_cast<float>(Health);
		Stats.Health.Current = static_cast<float>(Health);
	}

	static void CurrentFromModified(FMwActorStats& Stats)
	{
		Stats.Health.Current = Stats.Health.Base;
		Stats.Magicka.Current = Stats.Magicka.Base;
		Stats.Fatigue.Current = Stats.Fatigue.Base;
	}

	int32 RoundIeee754(double Value)
	{
		double Rounded = std::round(Value);
		if (std::fabs(std::fabs(Value) - std::fabs(Rounded)) == 0.5)
		{
			int64 Magnitude = static_cast<int64>(std::fabs(Rounded));
			if (Magnitude % 2 == 1)
			{
				Rounded = (Value < 0.0) ? Rounded + 1.0 : Rounded - 1.0;
			}
		}
		return static_cast<int32>(Rounded);
	}

	void SetAttribute(const FMwContent& Content, FMwActorStats& Stats, int32 Index, int32 Base, int32 Modifier)
	{
		if (!(0 <= Index && Index < 8))
		{
			UE_LOG(LogMw, Warning, TEXT("MwStats: attribute index %d out of range"), Index);
			return;
		}
		const FMwStat Current = Stats.Attributes[Index];
		if (Current.Base == Base && Current.Modifier == Modifier)
		{
			return;
		}
		Stats.Attributes[Index] = { Base, Modifier };
		if (Index == AttrIntelligence)
		{
			RecalculateMagicka(Content, Stats);
		}
		else if (Index == AttrStrength || Index == AttrWillpower || Index == AttrAgility || Index == AttrEndurance)
		{
			RecalcFatigue(Stats);
		}
	}

	void RecalculateMagicka(const FMwContent& Content, FMwActorStats& Stats)
	{
		const int32 Intelligence = Stats.Attributes[AttrIntelligence].Base + Stats.Attributes[AttrIntelligence].Modifier;
		const double Base = (MagickaMult(Content, Stats.bPlayer) + Stats.FortifyMaxMagicka * 0.1) * Intelligence;
		const double OldBase = Stats.Magicka.Base;
		const double OldCurrent = Stats.Magicka.Current;
		const double Ratio = (OldBase > 0.0) ? (OldCurrent / OldBase) : 0.0;
		Stats.Magicka.Base = static_cast<float>(Base);
		Stats.Magicka.Current = static_cast<float>(Base * Ratio);
	}

	static void ApplySpellAbility(const FMwContent& Content, FMwActorStats& Stats, const FString& SpellId)
	{
		if (SpellId.IsEmpty())
		{
			return;
		}
		const FString Key = SpellId.ToLower();
		const FMwEsmSpell* Spell = Content.Spells.Find(Key);
		if (Spell == nullptr)
		{
			return;
		}
		if (Spell->Type != 1)
		{
			return;
		}
		bool bApplied = false;
		for (const FMwEsmEffect& Fx : Spell->Effects)
		{
			if (Fx.Effect == EffectFortifyAttribute)
			{
				const int32 Attribute = Fx.Attribute;
				if (0 <= Attribute && Attribute < 8)
				{
					SetAttribute(Content, Stats, Attribute, Stats.Attributes[Attribute].Base,
						Stats.Attributes[Attribute].Modifier + Fx.MagnitudeMin);
					bApplied = true;
				}
			}
			else if (Fx.Effect == EffectFortifySkill)
			{
				const int32 Skill = Fx.Skill;
				if (0 <= Skill && Skill < 27)
				{
					SetSkill(Stats, Skill, Stats.Skills[Skill].Base, Stats.Skills[Skill].Modifier + Fx.MagnitudeMin);
					bApplied = true;
				}
			}
			else if (Fx.Effect == EffectFortifyMaxMagicka)
			{
				Stats.FortifyMaxMagicka += Fx.MagnitudeMin;
				RecalculateMagicka(Content, Stats);
				bApplied = true;
			}
		}
		if (bApplied)
		{
			Stats.Abilities.Add(Key);
		}
	}

	void ApplyAbilities(const FMwContent& Content, FMwActorStats& Stats, const TArray<FString>& SpellIds)
	{
		for (const FString& SpellId : SpellIds)
		{
			ApplySpellAbility(Content, Stats, SpellId);
		}
	}

	bool BuildPlayer(const FMwContent& Content, const FString& RaceId, bool bFemale, const FString& ClassId,
		const FString& BirthsignId, FMwActorStats& Out, FString& Error)
	{
		const FMwEsmRace* Race = Content.Races.Find(RaceId.ToLower());
		if (Race == nullptr)
		{
			Error = FString::Printf(TEXT("race not found: %s"), *RaceId);
			return false;
		}
		const FMwEsmClass* Class = Content.Classes.Find(ClassId.ToLower());
		if (Class == nullptr)
		{
			Error = FString::Printf(TEXT("class not found: %s"), *ClassId);
			return false;
		}
		const FMwEsmBirthsign* Sign = nullptr;
		if (!BirthsignId.IsEmpty())
		{
			Sign = Content.Birthsigns.Find(BirthsignId.ToLower());
		}

		Out = FMwActorStats();
		Out.bPlayer = true;
		Out.Level = 1;

		// race attributes
		for (int32 I = 0; I < 8; ++I)
		{
			const int32 Value = bFemale ? Race->AttributesFemale[I] : Race->AttributesMale[I];
			SetAttribute(Content, Out, I, Value, 0);
		}

		// race skills: 5 + race bonus
		for (int32 I = 0; I < 27; ++I)
		{
			int32 Bonus = 0;
			for (const TPair<int32, int32>& Pair : Race->SkillBonuses)
			{
				if (Pair.Key == I)
				{
					Bonus = Pair.Value;
					break;
				}
			}
			SetSkill(Out, I, 5 + Bonus, 0);
		}

		// class: +10 to two attributes, +25 major skills, +10 minor skills, +5 to the skills of the class specialization
		for (int32 I = 0; I < 2; ++I)
		{
			const int32 Attr = Class->Attributes[I];
			if (0 <= Attr && Attr < 8)
			{
				SetAttribute(Content, Out, Attr, Out.Attributes[Attr].Base + 10, Out.Attributes[Attr].Modifier);
			}
		}
		for (int32 I = 0; I < 2; ++I)
		{
			const int32 Bonus = I == 0 ? 10 : 25;
			for (int32 J = 0; J < 5; ++J)
			{
				const int32 Skill = I == 0 ? Class->Minor[J] : Class->Major[J];
				if (0 <= Skill && Skill < 27)
				{
					SetSkill(Out, Skill, Out.Skills[Skill].Base + Bonus, Out.Skills[Skill].Modifier);
				}
			}
		}
		for (const auto& Pair : Content.Skills)
		{
			if (Pair.Value.Specialization == Class->Specialization && 0 <= Pair.Key && Pair.Key < 27)
			{
				SetSkill(Out, Pair.Key, Out.Skills[Pair.Key].Base + 5, Out.Skills[Pair.Key].Modifier);
			}
		}

		// health = floor(0.5 * (strength + endurance)) by base
		UpdateHealth(Out);

		// abilities: race + birthsign
		TArray<FString> AbilityIds(Race->Spells);
		if (Sign != nullptr)
		{
			AbilityIds.Append(Sign->Spells);
		}
		ApplyAbilities(Content, Out, AbilityIds);

		// the current of all three dynamics = modified
		CurrentFromModified(Out);

		return true;
	}

	static int32 ComputeNpcBases(const FMwContent& Content, const FMwEsmRace& Race, const FMwEsmClass& Class, int32 Level, bool bFemale, int32 (&Attributes)[8], int32 (&Skills)[27])
	{
		int32 MinorCount[27] = {};
		int32 MajorCount[27] = {};
		for (const int32 SkillIndex : Class.Minor)
		{
			if ((SkillIndex >= 0) && (SkillIndex < 27))
			{
				++MinorCount[SkillIndex];
			}
		}
		for (const int32 SkillIndex : Class.Major)
		{
			if ((SkillIndex >= 0) && (SkillIndex < 27))
			{
				++MajorCount[SkillIndex];
			}
		}

		float Slope[8] = {};
		for (int32 SkillIndex = 0; SkillIndex < 27; ++SkillIndex)
		{
			const FMwEsmSkill* SkillRecord = Content.Skills.Find(SkillIndex);
			if (SkillRecord == nullptr)
			{
				continue;
			}
			const int32 Attribute = SkillRecord->Attribute;
			if ((Attribute < 0) || (Attribute >= 8))
			{
				continue;
			}
			float Coefficient;
			if (MajorCount[SkillIndex] > 0)
			{
				Coefficient = 1.f;
			}
			else if (MinorCount[SkillIndex] > 0)
			{
				Coefficient = 0.5f;
			}
			else
			{
				Coefficient = 0.2f;
			}
			Slope[Attribute] = Slope[Attribute] + Coefficient;
		}

		int32 Favored[8] = {};
		for (const int32 Attribute : Class.Attributes)
		{
			if (Attribute >= 0 && Attribute < 8)
			{
				++Favored[Attribute];
			}
		}

		for (int32 Attribute = 0; Attribute < 8; ++Attribute)
		{
			const int32 RaceAttribute = bFemale ? Race.AttributesFemale[Attribute] : Race.AttributesMale[Attribute];
			float Value = static_cast<float>(RaceAttribute + (10 * Favored[Attribute])) + (static_cast<float>(Level - 1) * Slope[Attribute]);
			Attributes[Attribute] = FMath::Min(100, RoundIeee754(Value));
		}

		for (int32 SkillIndex = 0; SkillIndex < 27; ++SkillIndex)
		{
			const int32 MinorOccurrences = MinorCount[SkillIndex];
			const int32 MajorOccurrences = MajorCount[SkillIndex];
			const bool bMember = ((MinorOccurrences > 0) || (MajorOccurrences > 0));

			const FMwEsmSkill* SkillRecord = Content.Skills.Find(SkillIndex);
			const bool bSpec = ((SkillRecord != nullptr) && (SkillRecord->Specialization == Class.Specialization));

			const int32 Base = (5 + (10 * MinorOccurrences) + (25 * MajorOccurrences));
			float Value = static_cast<float>(Base);

			int32 RacialBonus = 0;
			for (const TPair<int32, int32>& Pair : Race.SkillBonuses)
			{
				if (Pair.Key == SkillIndex)
				{
					RacialBonus = Pair.Value;
					break;
				}
			}
			Value = Value + static_cast<float>(RacialBonus);

			if (bSpec)
			{
				Value = Value + 5.f;
			}

			float SkillSlope = bMember ? 1.f : 0.1f;
			if (bSpec)
			{
				SkillSlope = SkillSlope + 0.5f;
			}
			Value = Value + (static_cast<float>(Level - 1) * SkillSlope);

			Skills[SkillIndex] = FMath::Min(100, RoundIeee754(Value));
		}

		int32 HealthGrowth = 3;
		if (Class.Specialization == ClassSpecCombat)
		{
			HealthGrowth = HealthGrowth + 2;
		}
		else if (Class.Specialization == ClassSpecStealth)
		{
			HealthGrowth = HealthGrowth + 1;
		}
		const bool bFavoredEndurance = ((Class.Attributes[0] == AttrEndurance) || (Class.Attributes[1] == AttrEndurance));
		if (bFavoredEndurance)
		{
			HealthGrowth = HealthGrowth + 1;
		}

		const int32 Health = static_cast<int32>(std::floor(0.5f * (Attributes[AttrStrength] + Attributes[AttrEndurance]))) + ((Level - 1) * HealthGrowth);
		return Health;
	}

	static bool AutocalcNpc(const FMwContent& Content, const FMwEsmNpc& Record, FMwActorStats& Out, FString& Error)
	{
		const FString NpcId = Record.Id;
		if (Record.Class.IsEmpty())
		{
			Error = FString::Printf(TEXT("%s: no class"), *NpcId);
			return false;
		}
		const FMwEsmClass* Class = Content.Classes.Find(Record.Class.ToLower());
		if (Class == nullptr)
		{
			Error = FString::Printf(TEXT("%s: no class"), *NpcId);
			return false;
		}
		const FMwEsmRace* Race = Content.Races.Find(Record.Race.ToLower());
		if (Race == nullptr)
		{
			Error = FString::Printf(TEXT("%s: no race"), *NpcId);
			return false;
		}

		Out = FMwActorStats();
		Out.bPlayer = false;
		Out.Level = Record.Level;

		SetHealth(Out, 10);
		SetMagicka(Out, 10.0f);
		SetFatigue(Out, 10.0f);

		// race attributes
		for (int32 I = 0; I < 8; ++I)
		{
			const int32 Value = Record.bFemale ? Race->AttributesFemale[I] : Race->AttributesMale[I];
			SetAttribute(Content, Out, I, Value, 0);
		}

		// class: +10
		for (int32 I = 0; I < 2; ++I)
		{
			const int32 Attr = Class->Attributes[I];
			if (0 <= Attr && Attr < 8)
			{
				SetAttribute(Content, Out, Attr, Out.Attributes[Attr].Base + 10, Out.Attributes[Attr].Modifier);
			}
		}

		int32 Attributes[8];
		int32 Skills[27];
		const int32 Health = ComputeNpcBases(Content, *Race, *Class, Out.Level, Record.bFemale, Attributes, Skills);
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Attributes); ++Index)
		{
			SetAttribute(Content, Out, Index, Attributes[Index], 0);
		}
		SetHealth(Out, Health);
		for (int32 Index = 0; Index < UE_ARRAY_COUNT(Skills); ++Index)
		{
			SetSkill(Out, Index, Skills[Index], 0);
		}

		RecalculateMagicka(Content, Out);

		// abilities: race, then the NPC itself
		TArray<FString> AbilityIds(Race->Spells);
		AbilityIds.Append(Record.Spells);
		ApplyAbilities(Content, Out, AbilityIds);

		return true;
	}

	bool ForNpc(const FMwContent& Content, const FString& NpcId, FMwActorStats& Out, FString& Error)
	{
		const FMwEsmNpc* Record = Content.Npcs.Find(NpcId.ToLower());
		if (Record == nullptr)
		{
			Error = FString::Printf(TEXT("npc not found: %s"), *NpcId);
			return false;
		}
		if (Record->bAutoCalc)
		{
			return AutocalcNpc(Content, *Record, Out, Error);
		}

		Out = FMwActorStats();
		Out.bPlayer = false;
		Out.Level = Record->Level;

		for (int32 I = 0; I < 8; ++I)
		{
			SetAttribute(Content, Out, I, Record->Attributes[I], 0);
		}
		for (int32 I = 0; I < 27; ++I)
		{
			SetSkill(Out, I, Record->Skills[I], 0);
		}
		SetHealth(Out, Record->Health);
		SetMagicka(Out, static_cast<float>(Record->Magicka));
		SetFatigue(Out, static_cast<float>(Record->Fatigue));

		// abilities: race, then the NPC itself
		TArray<FString> AbilityIds;
		const FMwEsmRace* Race = Content.Races.Find(Record->Race.ToLower());
		if (Race != nullptr)
		{
			AbilityIds.Append(Race->Spells);
		}
		AbilityIds.Append(Record->Spells);
		ApplyAbilities(Content, Out, AbilityIds);

		return true;
	}

	bool ForCreature(const FMwContent& Content, const FString& CreatureId, FMwActorStats& Out, FString& Error)
	{
		const FMwEsmCreature* Record = Content.Creatures.Find(CreatureId.ToLower());
		if (Record == nullptr)
		{
			Error = FString::Printf(TEXT("creature not found: %s"), *CreatureId);
			return false;
		}

		Out = FMwActorStats();
		Out.bPlayer = false;
		Out.Level = Record->Level;

		for (int32 I = 0; I < 8; ++I)
		{
			SetAttribute(Content, Out, I, Record->Attributes[I], 0);
		}
		SetHealth(Out, Record->Health);
		SetMagicka(Out, static_cast<float>(Record->Magicka));
		SetFatigue(Out, static_cast<float>(Record->Fatigue));

		// the abilities of the creature itself (creatures have no race)
		ApplyAbilities(Content, Out, Record->Spells);

		return true;
	}
}
// ------------------------------------------------------------------------------------------
// The level-up: the skill grows when it reaches its progress requirement (OpenMW 0.48 NpcStats).
// No windows, no messages; the functions change the data and say what happened.
// The GMST records are read lower-cased, the way Content.Gmsts holds them (the ESM writes iLevelupTotal,
// iLevelupMajorMult, ... and the store of OpenMW looks a GMST id up without case). Missing GMST records carry the
// Morrowind defaults: total 10, major/minor mult 1, every attribute mult 1, iLevelupSpecialization 1,
// fLevelUpHealthEndMult 0.1, fMajorSkillBonus 0.75, fMinorSkillBonus 1.0, fMiscSkillBonus 1.25,
// fSpecialSkillBonus 0.8 and iLevelUp01Mult..10Mult {01:2, 02:2, 03:2, 04:2, 05:3, 06:3, 07:3, 08:4, 09:4, 10:5}.
// ------------------------------------------------------------------------------------------
namespace MwStats
{
	// The default iLevelUpNNMult of Morrowind (the table of the task, for a missing GMST record).
	static int32 LevelupMultDefault(int32 Num)
	{
		static constexpr int32 Table[10] = { 2, 2, 2, 2, 3, 3, 3, 4, 4, 5 };
		if (!(1 <= Num && Num <= 10))
		{
			return 1;
		}
		return Table[Num - 1];
	}

	enum class EMwSkillClass : uint8 { Minor, Major, Misc };

	static EMwSkillClass ClassifySkill(const FMwEsmClass& Class, int32 Skill)
	{
		for (int32 I = 0; I < 5; ++I)
		{
			if (Class.Minor[I] == Skill)
			{
				return EMwSkillClass::Minor;
			}
			if (Class.Major[I] == Skill)
			{
				return EMwSkillClass::Major;
			}
		}
		return EMwSkillClass::Misc;
	}

	// A multiplier that is not positive would stop the growth: it becomes 1 and the record warns about it.
	static float PositiveFactor(float Factor, const TCHAR* Name)
	{
		if (Factor <= 0.f)
		{
			UE_LOG(LogMw, Warning, TEXT("MwStats: %s is %f, using 1 instead"), Name, Factor);
			return 1.f;
		}
		return Factor;
	}

	float SkillProgressRequirement(const FMwContent& Content, const FMwEsmClass& Class, const FMwActorStats& Stats,
		int32 Skill)
	{
		if (Skill < 0 || Skill >= 27)
		{
			return 0.f;
		}
		const float Base = static_cast<float>(1 + Stats.Skills[Skill].Base);
		float Factor = 1.f;
		switch (ClassifySkill(Class, Skill))
		{
		case EMwSkillClass::Minor: Factor = PositiveFactor(static_cast<float>(Content.GmstNumber(TEXT("fMinorSkillBonus"), 1.0)), TEXT("fMinorSkillBonus")); break;
		case EMwSkillClass::Major: Factor = PositiveFactor(static_cast<float>(Content.GmstNumber(TEXT("fMajorSkillBonus"), 0.75)), TEXT("fMajorSkillBonus")); break;
		case EMwSkillClass::Misc: Factor = PositiveFactor(static_cast<float>(Content.GmstNumber(TEXT("fMiscSkillBonus"), 1.25)), TEXT("fMiscSkillBonus")); break;
		}
		float SpecializationFactor = 1.f;
		if (const FMwEsmSkill* Record = Content.Skills.Find(Skill))
		{
			if (Record->Specialization == Class.Specialization)
			{
				SpecializationFactor = PositiveFactor(static_cast<float>(Content.GmstNumber(TEXT("fSpecialSkillBonus"), 0.8)), TEXT("fSpecialSkillBonus"));
			}
		}
		return (Base * Factor) * SpecializationFactor;
	}

	bool IncreaseSkill(const FMwContent& Content, const FMwEsmClass& Class, int32 Skill, FMwActorStats& Stats,
		FMwLevelProgress& Progress, bool bPreserveProgress, bool& OutLevelUpReady)
	{
		OutLevelUpReady = false;
		if (Skill < 0 || Skill >= 27)
		{
			return false;
		}
		const FMwEsmSkill* Record = Content.Skills.Find(Skill);
		if (!Record || Stats.Skills[Skill].Base >= 100)
		{
			return false;
		}

		// The level progress only grows for a class skill; the increase of the attribute grows for every skill.
		const EMwSkillClass SkillClass = ClassifySkill(Class, Skill);
		const int32 Attribute = FMath::Clamp(Record->Attribute, 0, 7);
		if (SkillClass == EMwSkillClass::Minor)
		{
			Progress.Progress += static_cast<int32>(Content.GmstNumber(TEXT("iLevelUpMinorMult"), 1));
		}
		else if (SkillClass == EMwSkillClass::Major)
		{
			Progress.Progress += static_cast<int32>(Content.GmstNumber(TEXT("iLevelUpMajorMult"), 1));
		}
		int32& Increase = Progress.SkillIncreases[Attribute];
		switch (SkillClass)
		{
		case EMwSkillClass::Minor: Increase += static_cast<int32>(Content.GmstNumber(TEXT("iLevelUpMinorMultAttribute"), 1)); break;
		case EMwSkillClass::Major: Increase += static_cast<int32>(Content.GmstNumber(TEXT("iLevelUpMajorMultAttribute"), 1)); break;
		case EMwSkillClass::Misc: Increase += static_cast<int32>(Content.GmstNumber(TEXT("iLevelupMiscMultAttriubte"), 1)); break;
		}
		Progress.SpecIncreases[FMath::Clamp(Record->Specialization, 0, 2)] += static_cast<int32>(Content.GmstNumber(TEXT("iLevelupSpecialization"), 1));

		Stats.Skills[Skill].Base += 1;
		if (!bPreserveProgress)
		{
			Progress.SkillProgress[Skill] = 0.f;
		}

		const int32 Total = static_cast<int32>(Content.GmstNumber(TEXT("iLevelUpTotal"), 10));
		OutLevelUpReady = Progress.Progress >= Total;
		return true;
	}

	bool UseSkill(const FMwContent& Content, const FMwEsmClass& Class, int32 Skill, int32 UsageType, float ExtraFactor,
		FMwActorStats& Stats, FMwLevelProgress& Progress, bool& OutLevelUpReady)
	{
		OutLevelUpReady = false;
		if (Skill < 0 || Skill >= 27 || UsageType >= 4)
		{
			return false;
		}
		const FMwEsmSkill* Record = Content.Skills.Find(Skill);
		if (!Record)
		{
			return false;
		}

		float Gain = 1.f;
		if (UsageType >= 0)
		{
			Gain = Record->UseValues[UsageType];
			if (Gain < 0.f)
			{
				return false;
			}
		}
		Gain *= ExtraFactor;
		Progress.SkillProgress[Skill] += Gain;

		if (static_cast<int32>(Progress.SkillProgress[Skill]) >= static_cast<int32>(SkillProgressRequirement(Content, Class, Stats, Skill)))
		{
			return IncreaseSkill(Content, Class, Skill, Stats, Progress, false, OutLevelUpReady);
		}
		return false;
	}

	int32 LevelupAttributeMultiplier(const FMwContent& Content, const FMwLevelProgress& Progress, int32 Attribute)
	{
		if (Attribute < 0 || Attribute > 7)
		{
			return 1;
		}

		int32 Count = Progress.SkillIncreases[Attribute];
		if (Count == 0)
		{
			return 1;
		}

		if (Count > 10)
		{
			Count = 10;
		}

		const FString Key = FString::Printf(TEXT("iLevelUp%02dMult"), Count);
		return static_cast<int32>(Content.GmstNumber(*Key, LevelupMultDefault(Count)));
	}

	void LevelUp(const FMwContent& Content, FMwActorStats& Stats, FMwLevelProgress& Progress)
	{
		Progress.Progress = FMath::Max(0, Progress.Progress - static_cast<int32>(Content.GmstNumber(TEXT("iLevelUpTotal"), 10.0)));

		for (int32& Increase : Progress.SkillIncreases)
		{
			Increase = 0;
		}

		const float HealthMult = Content.GmstNumber(TEXT("fLevelUpHealthEndMult"), 0.1);

		const float HealthIncrease = static_cast<float>(Stats.Attributes[AttrEndurance].Base) * HealthMult;

		Stats.Health.Base += HealthIncrease;
		Stats.Health.Current = FMath::Max(1.f, Stats.Health.Current + HealthIncrease);

		Stats.Level += 1;
	}
}

// ------------------------------------------------------------------ the stat functions of the scripts (T4b)

namespace MwStats
{
	namespace
	{
		const TCHAR* const AttributeNames[8] = { TEXT("strength"), TEXT("intelligence"), TEXT("willpower"),
			TEXT("agility"), TEXT("speed"), TEXT("endurance"), TEXT("personality"), TEXT("luck") };
		// ESM::Skill::SkillEnum order, the names the script functions carry (GetBlock .. ModHandToHand).
		const TCHAR* const SkillNames[27] = { TEXT("block"), TEXT("armorer"), TEXT("mediumarmor"),
			TEXT("heavyarmor"), TEXT("bluntweapon"), TEXT("longblade"), TEXT("axe"), TEXT("spear"),
			TEXT("athletics"), TEXT("enchant"), TEXT("destruction"), TEXT("alteration"), TEXT("illusion"),
			TEXT("conjuration"), TEXT("mysticism"), TEXT("restoration"), TEXT("alchemy"), TEXT("unarmored"),
			TEXT("security"), TEXT("sneak"), TEXT("acrobatics"), TEXT("lightarmor"), TEXT("shortblade"),
			TEXT("marksman"), TEXT("mercantile"), TEXT("speechcraft"), TEXT("handtohand") };

		/* modStat of mwscript_statsextensions.cpp:44-64. OpenMW keeps a modifier and a damage; here they are one
		   signed Modifier (the modifier minus the damage), which is what the modified value reads. */
		void ModStat(int32 Base, int32 Modifier, float Amount, int32& OutBase, int32& OutModifier)
		{
			const float B = static_cast<float>(Base);
			const float M = static_cast<float>(Modifier);
			const float Modified = B + M;
			if ((M <= 0.f || B >= 100.f) && Amount > 0.f)
			{
				Amount = FMath::Clamp(100.f - Modified, 0.f, Amount);
			}
			float NewModified = Modified + Amount;
			if (NewModified < 0.f)
			{
				if (Modified >= 0.f)
				{
					NewModified = 0.f;
				}
				else if (NewModified < Modified)
				{
					NewModified = Modified;
				}
			}
			const float NewBase = FMath::Clamp(B + Amount, 0.f, 100.f);
			OutBase = FMath::RoundToInt(NewBase);
			OutModifier = FMath::RoundToInt(NewModified - NewBase);
		}

		/* DynamicStat::setCurrent of mwmechanics_stat.cpp: above the maximum only when allowed, below zero only
		   when allowed (the fatigue). The maximum here is the base: a fortify of a dynamic stat is the step of magic. */
		void SetCurrent(FMwDynamicStat& Stat, float Value, bool bAllowBelowZero, bool bAllowAboveMax)
		{
			if (Value > Stat.Current)
			{
				if (Value <= Stat.Base || bAllowAboveMax)
				{
					Stat.Current = Value;
				}
				else if (Stat.Current <= Stat.Base)
				{
					Stat.Current = Stat.Base;
				}
			}
			else if (Value > 0.f || bAllowBelowZero)
			{
				Stat.Current = Value;
			}
			else if (Stat.Current > 0.f)
			{
				Stat.Current = 0.f;
			}
		}
	}

	int32 AttributeIndex(const FString& Name)
	{
		for (int32 I = 0; I < 8; ++I)
		{
			if (Name.Equals(AttributeNames[I], ESearchCase::IgnoreCase))
			{
				return I;
			}
		}
		return -1;
	}

	int32 SkillIndex(const FString& Name)
	{
		for (int32 I = 0; I < 27; ++I)
		{
			if (Name.Equals(SkillNames[I], ESearchCase::IgnoreCase))
			{
				return I;
			}
		}
		return -1;
	}

	bool ScriptStat(const FMwContent& Content, FMwActorStats& Stats, const FString& Stat, EMwStatOp Op, float Value,
		float& OutResult)
	{
		OutResult = 0.f;
		if (Stat.Equals(TEXT("level"), ESearchCase::IgnoreCase))
		{
			if (Op == EMwStatOp::Get)
			{
				OutResult = static_cast<float>(Stats.Level);
				return true;
			}
			if (Op == EMwStatOp::Set)
			{
				Stats.Level = static_cast<int32>(Value);
				return true;
			}
			return false;
		}

		const int32 Attribute = AttributeIndex(Stat);
		const int32 Skill = Attribute < 0 ? SkillIndex(Stat) : -1;
		if (Attribute >= 0 || Skill >= 0)
		{
			FMwStat& Target = Attribute >= 0 ? Stats.Attributes[Attribute] : Stats.Skills[Skill];
			int32 Base = Target.Base;
			int32 Modifier = Target.Modifier;
			switch (Op)
			{
			case EMwStatOp::Get:
				OutResult = static_cast<float>(FMath::Max(0, Target.Base + Target.Modifier));
				return true;
			case EMwStatOp::Set:
				// setBase(value, true): the modifier and the damage are cleared.
				Base = static_cast<int32>(Value);
				Modifier = 0;
				break;
			case EMwStatOp::Mod:
				ModStat(Target.Base, Target.Modifier, Value, Base, Modifier);
				break;
			default:
				return false;
			}
			if (Attribute >= 0)
			{
				SetAttribute(Content, Stats, Attribute, Base, Modifier);
			}
			else
			{
				Target.Base = Base;
				Target.Modifier = Modifier;
			}
			return true;
		}

		FMwDynamicStat* Dynamic = nullptr;
		bool bFatigue = false;
		bool bMagicka = false;
		if (Stat.Equals(TEXT("health"), ESearchCase::IgnoreCase))
		{
			Dynamic = &Stats.Health;
		}
		else if (Stat.Equals(TEXT("magicka"), ESearchCase::IgnoreCase))
		{
			Dynamic = &Stats.Magicka;
			bMagicka = true;
		}
		else if (Stat.Equals(TEXT("fatigue"), ESearchCase::IgnoreCase))
		{
			Dynamic = &Stats.Fatigue;
			bFatigue = true;
		}
		if (Dynamic == nullptr)
		{
			return false;
		}
		switch (Op)
		{
		case EMwStatOp::Get:
			// OpGetDynamic: the current value; GetMagicka never answers below zero.
			OutResult = bMagicka ? FMath::Max(0.f, Dynamic->Current) : Dynamic->Current;
			return true;
		case EMwStatOp::GetRatio:
			// DynamicStat::getRatio: 1 when the maximum is 0.
			OutResult = Dynamic->Base == 0.f ? 1.f : Dynamic->Current / Dynamic->Base;
			return true;
		case EMwStatOp::Set:
			// OpSetDynamic: the base, and the current follows it.
			Dynamic->Base = Value;
			SetCurrent(*Dynamic, Dynamic->Base, true, true);
			return true;
		case EMwStatOp::Mod:
		{
			// OpModDynamic: the base moves (not below 0, except the fatigue) and the current moves with it.
			const float Current = Dynamic->Current;
			Dynamic->Base = bFatigue ? Dynamic->Base + Value : FMath::Max(0.f, Dynamic->Base + Value);
			SetCurrent(*Dynamic, Current + Value, true, true);
			return true;
		}
		case EMwStatOp::ModCurrent:
			// OpModCurrentDynamic: not above the maximum, below zero only for the fatigue.
			SetCurrent(*Dynamic, Dynamic->Current + Value, bFatigue, false);
			return true;
		default:
			return false;
		}
	}
}
