#include "Data/MwTooltip.h"

/* The port of tools/tes3tool/tooltips.py: the helpers of MWGui::ToolTips (vendor/OpenMW-src/tooltips.cpp), the
   getToolTipInfo and hasToolTip of every class of mwclass, and the #{sName} resolution of MyGUI. The fixture of
   that Python module - tests/fixtures/runtime/tooltips.json, written by tooltip_cases() of
   tests/runtime_fixtures.py - is what Tests/MwTooltipTest.cpp compares these functions with, so a line that
   differs from the reference fails the test instead of the player's eye. */

namespace MwTooltip
{
namespace
{
	// ESM::Skill::sSkillNameIds of vendor/OpenMW-src/loadskil.cpp: the GMST name of the skill of a weapon type.
	const TCHAR* SkillNameIds[] = {
		TEXT("sSkillBlock"), TEXT("sSkillArmorer"), TEXT("sSkillMediumarmor"), TEXT("sSkillHeavyarmor"),
		TEXT("sSkillBluntweapon"), TEXT("sSkillLongblade"), TEXT("sSkillAxe"), TEXT("sSkillSpear"),
		TEXT("sSkillAthletics"), TEXT("sSkillEnchant"), TEXT("sSkillDestruction"), TEXT("sSkillAlteration"),
		TEXT("sSkillIllusion"), TEXT("sSkillConjuration"), TEXT("sSkillMysticism"), TEXT("sSkillRestoration"),
		TEXT("sSkillAlchemy"), TEXT("sSkillUnarmored"), TEXT("sSkillSecurity"), TEXT("sSkillSneak"),
		TEXT("sSkillAcrobatics"), TEXT("sSkillLightarmor"), TEXT("sSkillShortblade"), TEXT("sSkillMarksman"),
		TEXT("sSkillMercantile"), TEXT("sSkillSpeechcraft"), TEXT("sSkillHandtohand"),
	};

	// One row of sWeaponTypeList of vendor/OpenMW-src/weapontype.hpp: the usage skill, the weapon class and the
	// flags of ESM::WeaponType (loadweap.hpp).
	struct FWeaponType
	{
		int32 Skill;
		const TCHAR* Class;
		int32 Flags;
	};

	const TMap<int32, FWeaponType>& WeaponTypeTable()
	{
		static const TMap<int32, FWeaponType> Table = {
			{ -1, { 26, TEXT("Melee"), 0 } },			// None -> HandToHand
			{ -4, { 18, TEXT("Melee"), 0 } },			// PickProbe -> Security
			{ -3, { 26, TEXT("Melee"), WeaponTwoHanded } },	// Spell
			{ -2, { 26, TEXT("Melee"), WeaponTwoHanded } },	// HandToHand
			{ 0, { 22, TEXT("Melee"), WeaponHasHealth } },	// ShortBladeOneHand
			{ 1, { 5, TEXT("Melee"), WeaponHasHealth } },	// LongBladeOneHand
			{ 2, { 5, TEXT("Melee"), WeaponHasHealth | WeaponTwoHanded } },	// LongBladeTwoHand
			{ 3, { 4, TEXT("Melee"), WeaponHasHealth } },	// BluntOneHand
			{ 4, { 4, TEXT("Melee"), WeaponHasHealth | WeaponTwoHanded } },	// BluntTwoClose
			{ 5, { 4, TEXT("Melee"), WeaponHasHealth | WeaponTwoHanded } },	// BluntTwoWide
			{ 6, { 7, TEXT("Melee"), WeaponHasHealth | WeaponTwoHanded } },	// SpearTwoWide
			{ 7, { 6, TEXT("Melee"), WeaponHasHealth } },	// AxeOneHand
			{ 8, { 6, TEXT("Melee"), WeaponHasHealth | WeaponTwoHanded } },	// AxeTwoHand
			{ 9, { 23, TEXT("Ranged"), WeaponHasHealth | WeaponTwoHanded } },	// MarksmanBow
			{ 10, { 23, TEXT("Ranged"), WeaponHasHealth | WeaponTwoHanded } },	// MarksmanCrossbow
			{ 11, { 23, TEXT("Thrown"), 0 } },			// MarksmanThrown
			{ 12, { 23, TEXT("Ammo"), 0 } },			// Arrow
			{ 13, { 23, TEXT("Ammo"), 0 } },			// Bolt
		};
		return Table;
	}

	// ESM::Armor::Type of loadarmo.hpp: the slot of a piece decides which i*Weight GMST of
	// Armor::getEquipmentSkill the light/medium/heavy cut is made against.
	const TCHAR* ArmorSlotWeightGmst[] = {
		TEXT("iHelmWeight"), TEXT("iCuirassWeight"), TEXT("iPauldronWeight"), TEXT("iPauldronWeight"),
		TEXT("iGreavesWeight"), TEXT("iBootsWeight"), TEXT("iGauntletWeight"), TEXT("iGauntletWeight"),
		TEXT("iShieldWeight"), TEXT("iGauntletWeight"), TEXT("iGauntletWeight"),
	};

	// The three armour skills, in the order getEquipmentSkill decides between them, and the GMST of the word
	// armor.cpp writes next to the weight.
	const TCHAR* ArmorSkillGmst[] = { TEXT("#{sLight}"), TEXT("#{sMedium}"), TEXT("#{sHeavy}") };

	// The word of the #{sItemCast...} GMST of the enchantment type (ENCHANTMENT_TYPE_GMST of tooltips.py).
	const TCHAR* CastWord(int32 Type)
	{
		switch (Type)
		{
		case 0: return TEXT("Once");
		case 1: return TEXT("WhenStrikes");
		case 2: return TEXT("WhenUsed");
		case 3: return TEXT("Constant");
		default: return TEXT("");
		}
	}

	bool IsGoldId(const FString& Id)
	{
		for (const FString& Gold : GoldIds())
		{
			if (Id.Equals(Gold, ESearchCase::IgnoreCase))
			{
				return true;
			}
		}
		return false;
	}

	// The lines of a tooltip as the box shows them: the caption, then the text without its first newline.
	// createToolTip only removes the leading "\n"; an empty line of the text - the empty destination of an exit
	// door - is dropped here rather than kept as a blank row, so a caller compares the words and not the layout.
	TArray<FString> TooltipLines(const FString& CaptionResolved, const FString& TextResolved)
	{
		FString Text = TextResolved;
		if (Text.StartsWith(TEXT("\n")))
		{
			Text = Text.Mid(1);
		}
		TArray<FString> Lines;
		Lines.Add(CaptionResolved);
		TArray<FString> TextLines;
		Text.ParseIntoArray(TextLines, TEXT("\n"), true);
		Lines.Append(TextLines);
		Lines.RemoveAll([](const FString& Line) { return Line.IsEmpty(); });
		return Lines;
	}
}

const TArray<FString>& GoldIds()
{
	static const TArray<FString> Ids = { TEXT("gold_001"), TEXT("gold_005"), TEXT("gold_010"),
										 TEXT("gold_025"), TEXT("gold_100") };
	return Ids;
}

FSettings DefaultSettings()
{
	return FSettings();
}

FString ToString(double Value)
{
	// ToolTips::toString sets std::setprecision(3) only when the value is not a whole number, and otherwise
	// writes the default six significant digits - which is what the "g" format of Python does too. A whole
	// number is written as itself; the two agree for every value a record of Morrowind.esm carries (the survey
	// of tooltips.py has no weight or value above 100000).
	if (Value == FMath::TruncToDouble(Value) && FMath::Abs(Value) < 1.0e15)
	{
		return FString::Printf(TEXT("%lld"), static_cast<int64>(Value));
	}
	return FString::Printf(TEXT("%.3g"), Value);
}

FString Resolve(const FString& Text, const FMwContent& Content)
{
	if (Text.IsEmpty())
	{
		return Text;
	}
	FString Out;
	int32 At = 0;
	while (At < Text.Len())
	{
		const int32 Start = Text.Find(TEXT("#{"), ESearchCase::CaseSensitive, ESearchDir::FromStart, At);
		if (Start == INDEX_NONE)
		{
			Out += Text.Mid(At);
			break;
		}
		const int32 End = Text.Find(TEXT("}"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Start + 2);
		if (End == INDEX_NONE)
		{
			Out += Text.Mid(At);
			break;
		}
		Out += Text.Mid(At, Start - At);
		const FString Name = Text.Mid(Start + 2, End - Start - 2);
		if (Content.Gmsts.Contains(Name.ToLower()))
		{
			Out += Content.GmstText(*Name);
		}
		else
		{
			// A name the store does not have is left as it is, so a row shows what is missing instead of
			// silently dropping it.
			Out += Text.Mid(Start, End - Start + 1);
		}
		At = End + 1;
	}
	return Out;
}

TArray<FString> MissingGmsts(const FString& Text, const FMwContent& Content)
{
	TArray<FString> Seen;
	int32 At = 0;
	while (At < Text.Len())
	{
		const int32 Start = Text.Find(TEXT("#{"), ESearchCase::CaseSensitive, ESearchDir::FromStart, At);
		if (Start == INDEX_NONE)
		{
			break;
		}
		const int32 End = Text.Find(TEXT("}"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Start + 2);
		if (End == INDEX_NONE)
		{
			break;
		}
		const FString Name = Text.Mid(Start + 2, End - Start - 2);
		if (!Content.Gmsts.Contains(Name.ToLower()) && !Seen.Contains(Name))
		{
			Seen.Add(Name);
		}
		At = End + 1;
	}
	return Seen;
}

FString WeightString(double Weight, const FString& Prefix)
{
	if (Weight == 0.0)
	{
		return FString();
	}
	return TEXT("\n") + Prefix + TEXT(": ") + ToString(Weight);
}

FString ValueString(int32 Value, const FString& Prefix)
{
	if (Value == 0)
	{
		return FString();
	}
	return TEXT("\n") + Prefix + TEXT(": ") + ToString(Value);
}

FString PercentString(double Value, const FString& Prefix)
{
	if (Value == 0.0)
	{
		return FString();
	}
	return TEXT("\n") + Prefix + TEXT(": ") + ToString(Value * 100.0) + TEXT("%");
}

FString MiscString(const FString& InText, const FString& Prefix)
{
	if (InText.IsEmpty())
	{
		return FString();
	}
	return TEXT("\n") + Prefix + TEXT(": ") + InText;
}

FString CountString(int32 Count)
{
	if (Count == 1)
	{
		return FString();
	}
	return FString::Printf(TEXT(" (%d)"), Count);
}

FString DurationString(double Duration, const FString& Prefix)
{
	FString Ret = Prefix + TEXT(": ");
	if (Duration < 1.0)
	{
		return Ret + TEXT("0 s");
	}
	const int32 PerMinute = 60, PerHour = 3600, PerDay = 86400;
	const int32 PerMonth = PerDay * 30, PerYear = PerDay * 365;
	const int32 Total = static_cast<int32>(Duration);
	int32 Units = 0;
	const int32 Years = Total / PerYear;
	const int32 Months = (Total % PerYear) / PerMonth;
	const int32 Days = ((Total % PerYear) % PerMonth) / PerDay;
	const int32 Hours = (Total % PerDay) / PerHour;
	const int32 Minutes = (Total % PerHour) / PerMinute;
	const int32 Seconds = Total % PerMinute;
	if (Years)
	{
		++Units;
		Ret += ToString(Years) + TEXT(" y ");
	}
	if (Months)
	{
		++Units;
		Ret += ToString(Months) + TEXT(" mo ");
	}
	if (Units < 2 && Days)
	{
		++Units;
		Ret += ToString(Days) + TEXT(" d ");
	}
	if (Units < 2 && Hours)
	{
		++Units;
		Ret += ToString(Hours) + TEXT(" h ");
	}
	if (Units >= 2)
	{
		return Ret;
	}
	if (Minutes)
	{
		Ret += ToString(Minutes) + TEXT(" min ");
	}
	if (Seconds)
	{
		Ret += ToString(Seconds) + TEXT(" s ");
	}
	return Ret;
}

// ------------------------------------------------------------------ what a tooltip reads

FRecord RecordOf(const FMwEsmItem& Item)
{
	FRecord Out;
	Out.Record = Item.Record;
	Out.Kind = Item.Kind;
	Out.Id = Item.Id;
	Out.Name = Item.Name;
	Out.Icon = Item.Icon;
	Out.Script = Item.Script;
	Out.Weight = Item.Weight;
	Out.Value = Item.Value;
	Out.IsKey = Item.IsKey;
	Out.Type = Item.Type;
	Out.Health = Item.Health;
	Out.Speed = Item.Speed;
	Out.Reach = Item.Reach;
	Out.ChopMin = Item.ChopMin;
	Out.ChopMax = Item.ChopMax;
	Out.SlashMin = Item.SlashMin;
	Out.SlashMax = Item.SlashMax;
	Out.ThrustMin = Item.ThrustMin;
	Out.ThrustMax = Item.ThrustMax;
	Out.Enchant = Item.Enchant;
	Out.Time = Item.Time;
	Out.bCarryable = Item.bCarryable;
	Out.Quality = Item.Quality;
	Out.Uses = Item.Uses;
	Out.Effects = Item.Effects;
	Out.Fixed = Item.Fixed;
	return Out;
}

FRecord RecordOf(const FMwEsmWearable& Wearable)
{
	FRecord Out;
	Out.Record = Wearable.Record;
	Out.Kind = Wearable.bArmor ? TEXT("armor") : TEXT("clothing");
	Out.Id = Wearable.Id;
	Out.Name = Wearable.Name;
	Out.Icon = Wearable.Icon;
	Out.Script = Wearable.Script;
	Out.Weight = Wearable.Weight;
	Out.Value = Wearable.Value;
	Out.Type = Wearable.Type;
	Out.Health = Wearable.Health.IsSet() ? Wearable.Health.GetValue() : 0;
	Out.Armor = Wearable.Armor.IsSet() ? Wearable.Armor.GetValue() : 0;
	Out.Enchant = Wearable.Enchant;
	return Out;
}

FRecord RecordOf(const FMwEsmContainer& Container)
{
	FRecord Out;
	Out.Record = TEXT("CONT");
	Out.Kind = TEXT("container");
	Out.Id = Container.Id;
	Out.Name = Container.Name;
	Out.Script = Container.Script;
	return Out;
}

FRecord RecordOf(const FMwEsmNamed& Named)
{
	FRecord Out;
	Out.Record = Named.Record;
	Out.Kind = Named.Record == TEXT("DOOR") ? TEXT("door")
			: Named.Record == TEXT("ACTI") ? TEXT("activator") : TEXT("static");
	Out.Id = Named.Id;
	Out.Name = Named.Name;
	Out.Script = Named.Script;
	return Out;
}

FRecord RecordOf(const FMwEsmCreature& Creature)
{
	FRecord Out;
	Out.Record = TEXT("CREA");
	Out.Kind = TEXT("creature");
	Out.Id = Creature.Id;
	Out.Name = Creature.Name;
	Out.SoulValue = Creature.Soul;
	return Out;
}

FRecord RecordOf(const FMwEsmNpc& Npc)
{
	FRecord Out;
	Out.Record = TEXT("NPC_");
	Out.Kind = TEXT("npc");
	Out.Id = Npc.Id;
	Out.Name = Npc.Name;
	return Out;
}

bool RecordFor(const FString& BaseId, const FMwContent& Content, FRecord& Out)
{
	if (BaseId.IsEmpty())
	{
		return false;
	}
	const FString Key = BaseId.ToLower();
	if (const FMwEsmItem* Item = Content.Items.Find(Key))
	{
		Out = RecordOf(*Item);
		return true;
	}
	if (const FMwEsmWearable* Wearable = Content.Wearables.Find(Key))
	{
		Out = RecordOf(*Wearable);
		return true;
	}
	if (const FMwEsmContainer* Container = Content.Containers.Find(Key))
	{
		Out = RecordOf(*Container);
		return true;
	}
	if (const FMwEsmNamed* Named = Content.Named.Find(Key))
	{
		Out = RecordOf(*Named);
		return true;
	}
	if (const FMwEsmCreature* Creature = Content.Creatures.Find(Key))
	{
		Out = RecordOf(*Creature);
		return true;
	}
	if (const FMwEsmNpc* Npc = Content.Npcs.Find(Key))
	{
		Out = RecordOf(*Npc);
		return true;
	}
	// A LIGH record without the Carry flag is one of the lamps of a cell: the content keeps it out of Items,
	// and Light::hasToolTip answers false for it anyway.
	if (const FMwEsmItem* Lamp = Content.LightsStatic.Find(Key))
	{
		Out = RecordOf(*Lamp);
		return true;
	}
	return false;
}

FRef RefOf(const FMwEsmRef& Ref)
{
	FRef Out;
	Out.BaseId = Ref.BaseId;
	Out.Owner = Ref.Owner;
	Out.Soul = Ref.Soul;
	Out.Faction = Ref.Faction;
	Out.FactionRank = Ref.FactionRank;
	Out.GlobalVariable = Ref.GlobalVariable;
	Out.Charge = Ref.Charge;
	Out.EnchantCharge = Ref.EnchantCharge;
	Out.GoldValue = Ref.GoldValue;
	Out.LockLevel = Ref.LockLevel;
	Out.Key = Ref.Key;
	Out.Trap = Ref.Trap;
	// items.py sets teleport for a reference that carries DODT, which is what bHasDoor says of it.
	Out.bTeleport = Ref.bHasDoor;
	Out.DestCell = Ref.DoorCell;
	return Out;
}

// ------------------------------------------------------------------ the pieces, for the tests

FString SoulString(const FRef& Ref, const FMwContent& Content)
{
	if (Ref.Soul.IsEmpty())
	{
		return FString();
	}
	const FMwEsmCreature* Creature = Content.Creatures.Find(Ref.Soul.ToLower());
	if (Creature == nullptr)
	{
		return FString();
	}
	return TEXT(" (") + (Creature->Name.IsEmpty() ? Creature->Id : Creature->Name) + TEXT(")");
}

int32 MiscValue(const FRecord& Record, const FRef* Ref, int32 Count, const FMwContent& Content,
				const FSettings& Settings)
{
	int32 Value = static_cast<int32>(Record.Value);
	const int32 GoldValue = Ref ? Ref->GoldValue : 0;
	if (GoldValue > 1 && Count == 1)
	{
		Value = GoldValue;
	}
	const FMwEsmCreature* Creature = (Ref && !Ref->Soul.IsEmpty())
		? Content.Creatures.Find(Ref->Soul.ToLower()) : nullptr;
	if (Creature != nullptr)
	{
		const int32 SoulValue = Creature->Soul;
		if (Settings.bRebalanceSoulGemValues)
		{
			// The Morrowind Code Patch formula of misc.cpp: 0.0001*soul^3 + 2*soul.
			const double SoulFloat = 0.0001 * static_cast<double>(SoulValue) * SoulValue * SoulValue
								   + 2.0 * SoulValue;
			const bool bAzura = Ref && Ref->BaseId.Equals(TEXT("misc_soulgem_azura"), ESearchCase::IgnoreCase);
			Value = bAzura ? static_cast<int32>(Value + SoulFloat) : static_cast<int32>(SoulFloat);
		}
		else
		{
			Value *= SoulValue;
		}
	}
	return Value;
}

FString CellRefString(const FRef& Ref, const FMwContent& Content)
{
	// ToolTips::getCellRefString, the full-help block. The four prefixes are plain English in tooltips.cpp, not
	// GMST names. The faction rank of the file has no name here - the rank names live in the FACTION record,
	// which no tooltip of the survey reads - so the number stands, and get_value_string says nothing for 0.
	(void)Content;
	FString Ret = MiscString(Ref.Owner, TEXT("Owner"));
	if (!Ref.Faction.IsEmpty())
	{
		Ret += MiscString(Ref.Faction, TEXT("Owner Faction"));
		if (Ref.FactionRank >= 0)
		{
			Ret += ValueString(Ref.FactionRank, TEXT("Rank"));
		}
	}
	Ret += MiscString(Ref.GlobalVariable, TEXT("Global"));
	return Ret;
}

FString LockAndTrapLines(const FRef& Ref, const FSettings& Settings)
{
	FString Text;
	const int32 LockLevel = Ref.LockLevel;
	if (LockLevel > 0 && LockLevel != MwEsmUnbreakableLock)
	{
		Text += TEXT("\n#{sLockLevel}: ") + ToString(LockLevel);
	}
	else if (LockLevel < 0)
	{
		Text += TEXT("\n#{sUnlocked}");
	}
	if (Settings.bShowTrapped && !Ref.Trap.IsEmpty())
	{
		Text += TEXT("\n#{sTrapped}");
	}
	return Text;
}

void ItemHealth(const FRecord& Record, const FRef* Ref, int32& OutCurrent, int32& OutMax)
{
	// Class::getItemHealth and the maximum: the INTV charge of the reference, else the record's own.
	OutCurrent = (Ref && Ref->Charge.IsSet()) ? Ref->Charge.GetValue() : Record.Health;
	OutMax = Record.Health;
}

int32 ToolUses(const FRecord& Record, const FRef* Ref)
{
	return (Ref && Ref->Charge.IsSet()) ? Ref->Charge.GetValue() : Record.Uses;
}

double LightDuration(const FRecord& Record, const FRef* Ref)
{
	return (Ref && Ref->Charge.IsSet()) ? static_cast<double>(Ref->Charge.GetValue())
										: static_cast<double>(Record.Time);
}

int32 ArmorEquipmentSkill(const FRecord& Record, const FMwContent& Content)
{
	// Armor::getEquipmentSkill of mwclass_armor.cpp: floor(i*Weight) * fLightMaxMod (+0.0005) is the top of
	// light armour and * fMedMaxMod the top of medium; the answer indexes LightArmor, MediumArmor, HeavyArmor.
	if (Record.Type < 0 || Record.Type >= UE_ARRAY_COUNT(ArmorSlotWeightGmst))
	{
		return -1;
	}
	const double Slot = Content.GmstNumber(ArmorSlotWeightGmst[Record.Type], 0.0);
	const double Weight = Record.Weight;
	if (Weight <= Slot * Content.GmstNumber(TEXT("fLightMaxMod"), 0.6) + 0.0005)
	{
		return 0;
	}
	if (Weight <= Slot * Content.GmstNumber(TEXT("fMedMaxMod"), 0.9) + 0.0005)
	{
		return 1;
	}
	return 2;
}

double ArmorRating(const FRecord& Record, const FMwContent& Content, const FActorSkills* Skills)
{
	// Armor::getEffectiveArmorRating: mArmor * <the wearer's armour skill> / iBaseArmorSkill, and mArmor alone
	// when the record weighs nothing. With no actor the rating of the record itself is reported, which is what
	// a wearer whose skill equals iBaseArmorSkill (30 in Morrowind.esm) sees.
	const double Base = static_cast<double>(Record.Armor);
	if (Record.Weight == 0.0 || Skills == nullptr)
	{
		return Base;
	}
	const int32 Index = ArmorEquipmentSkill(Record, Content);
	if (Index < 0)
	{
		return Base;
	}
	const double Skill = Index == 0 ? Skills->LightArmor : Index == 1 ? Skills->MediumArmor
																	 : Skills->HeavyArmor;
	const double Divisor = Content.GmstNumber(TEXT("iBaseArmorSkill"), 30.0);
	return Base * Skill / (Divisor != 0.0 ? Divisor : 30.0);
}

// ------------------------------------------------------------------ the tooltips

namespace
{
	FInfo MakeInfo(const TCHAR* Kind, const FRecord& Record)
	{
		FInfo Info;
		Info.Kind = Kind;
		Info.Record = Record.Record;
		Info.Id = Record.Id;
		Info.bHasToolTip = true;
		Info.Icon = Record.Icon;
		return Info;
	}

	// The part createToolTip adds: the enchantment type line after the text, and the charge bar.
	FInfo Finish(FInfo Info, const FRecord& Record, const FRef* Ref, const FMwContent& Content,
				 const FSettings& Settings, const FString& EnchantId)
	{
		(void)Record;
		(void)Ref;
		if (!EnchantId.IsEmpty())
		{
			Info.Enchant = EnchantId;
			const FMwEsmEnchantment* Enchant = Content.Enchantments.Find(EnchantId.ToLower());
			if (Enchant != nullptr)
			{
				Info.EnchantType = Enchant->TypeName;
				Info.Text += FString(TEXT("\n#{sItemCast")) + CastWord(Enchant->Type) + TEXT("}");
				if (Enchant->Type == EnchantmentWhenStrikes || Enchant->Type == EnchantmentWhenUsed)
				{
					const int32 Max = Enchant->Charge;
					Info.bHasCharge = true;
					Info.ChargeLabel = TEXT("Charge:");
					Info.ChargeMax = Max;
					Info.ChargeValue = Info.RemainingEnchantCharge.IsSet()
										? Info.RemainingEnchantCharge.GetValue() : Max;
				}
			}
		}
		(void)Ref;
		Info.CaptionResolved = Resolve(Info.Caption, Content);
		Info.TextResolved = Resolve(Info.Text, Content);
		Info.Lines = TooltipLines(Info.CaptionResolved, Info.TextResolved);
		Info.MissingGmst = MissingGmsts(Info.Caption + Info.Text, Content);
		return Info;
	}

	// The full-help block every class appends after its own text.
	FString FullHelpTail(const FRecord& Record, const FRef* Ref, const FMwContent& Content,
						 const FSettings& Settings)
	{
		if (!Settings.bFullHelp)
		{
			return FString();
		}
		return (Ref ? CellRefString(*Ref, Content) : FString()) + MiscString(Record.Script, TEXT("Script"));
	}

	FInfo MiscToolTip(const FRecord& Record, const FRef* Ref, int32 Count, const FMwContent& Content,
					   const FSettings& Settings)
	{
		FInfo Info = MakeInfo(TEXT("misc"), Record);
		const bool bGold = Ref != nullptr && IsGoldId(Ref->BaseId);
		const int32 Value = MiscValue(Record, Ref, Count, Content, Settings);
		if (bGold)
		{
			Count = Count * Value;
		}
		const FString Soul = Ref ? SoulString(*Ref, Content) : FString();
		if (bGold)
		{
			Info.Caption = NameOf(Record) + FString::Printf(TEXT(" (%d)"), Count) + Soul;
		}
		else
		{
			Info.Caption = NameOf(Record) + CountString(Count) + Soul;
		}
		FString Text = WeightString(Record.Weight, TEXT("#{sWeight}"));
		if (!bGold && Record.IsKey == 0)
		{
			Text += ValueString(Value, TEXT("#{sValue}"));
		}
		Text += FullHelpTail(Record, Ref, Content, Settings);
		Info.Text = Text;
		Info.bHasGold = true;
		Info.bGold = bGold;
		Info.bHasValue = true;
		Info.Value = Value;
		return Finish(Info, Record, Ref, Content, Settings, FString());
	}

	FInfo WeaponToolTip(const FRecord& Record, const FRef* Ref, int32 Count, const FMwContent& Content,
							const FSettings& Settings)
	{
		FInfo Info = MakeInfo(TEXT("weapon"), Record);
		Info.Caption = NameOf(Record) + CountString(Count);

		FWeaponType Type;
		if (const FWeaponType* Found = WeaponTypeTable().Find(Record.Type))
		{
			Type = *Found;
		}
		else
		{
			Type = FWeaponType{26, TEXT("Melee"), 0};
		}

		const TCHAR* Class = Type.Class;
		Info.WeaponClass = Class;

		const bool bMelee = FCString::Strcmp(Class, TEXT("Melee")) == 0;
		const bool bAmmo = FCString::Strcmp(Class, TEXT("Ammo")) == 0;
		const bool bThrown = FCString::Strcmp(Class, TEXT("Thrown")) == 0;

		const auto DamageRow = [](const TCHAR* Label, int32 Min, int32 Max, int32 Mult = 1) -> FString
		{
			return FString(TEXT("\n#{")) + Label +
				   TEXT("}: ") + ToString(Min * Mult) +
				   TEXT(" - ") + ToString(Max * Mult);
		};

		FString Text;

		if (!bAmmo || Settings.bShowProjectileDamage)
		{
			Text += TEXT("\n#{sType} ");
			Text += Content.GmstText(SkillNameIds[Type.Skill]);

			if (bMelee)
			{
				Text += TEXT(", ");
				Text += Content.GmstText((Type.Flags & WeaponTwoHanded) ? TEXT("sTwoHanded") : TEXT("sOneHanded"));
				Text += DamageRow(TEXT("sChop"), Record.ChopMin, Record.ChopMax);
				Text += DamageRow(TEXT("sSlash"), Record.SlashMin, Record.SlashMax);
				Text += DamageRow(TEXT("sThrust"), Record.ThrustMin, Record.ThrustMax);
			}
			else
			{
				const int32 Mult = bThrown ? 2 : 1;
				Text += DamageRow(TEXT("sAttack"), Record.ChopMin, Record.ChopMax, Mult);
			}
		}

		if (Type.Flags & WeaponHasHealth)
		{
			int32 Current = 0;
			int32 Max = 0;
			ItemHealth(Record, Ref, Current, Max);
			Text += FString(TEXT("\n#{sCondition}: ")) +
					ToString(Current) + TEXT("/") + ToString(Max);
		}

		if (Settings.bShowMeleeInfo && bMelee)
		{
			Text += WeightString(
				Content.GmstNumber(TEXT("fCombatDistance"), 128.0) * Record.Reach / UnitsPerFoot,
				TEXT("#{sRange}"));
			Text += TEXT(" #{sfeet}");
		}

		if (Settings.bShowMeleeInfo && !bAmmo)
		{
			Text += PercentString(Record.Speed, TEXT("#{sAttributeSpeed}"));
		}

		Text += WeightString(Record.Weight, TEXT("#{sWeight}"));
		Text += ValueString(static_cast<int32>(Record.Value), TEXT("#{sValue}"));
		Text += FullHelpTail(Record, Ref, Content, Settings);

		Info.Text = Text;

		if (Ref && Ref->EnchantCharge.IsSet())
		{
			Info.RemainingEnchantCharge = static_cast<int32>(Ref->EnchantCharge.GetValue());
		}

		return Finish(Info, Record, Ref, Content, Settings, Record.Enchant);
	}

	FInfo ArmorToolTip(const FRecord& Record, const FRef* Ref, int32 Count, const FMwContent& Content,
					   const FSettings& Settings, const FActorSkills* Skills)
	{
		FInfo Info = MakeInfo(TEXT("armor"), Record);
		Info.Caption = NameOf(Record) + CountString(Count);
		const double Rating = ArmorRating(Record, Content, Skills);
		FString Text = TEXT("\n#{sArmorRating}: ") + ToString(static_cast<int32>(Rating));
		int32 Current = 0, Max = 0;
		ItemHealth(Record, Ref, Current, Max);
		Text += TEXT("\n#{sCondition}: ") + ToString(Current) + TEXT("/") + ToString(Max);
		if (Record.Weight != 0.0)
		{
			const int32 Index = ArmorEquipmentSkill(Record, Content);
			const FString TypeGmst = ArmorSkillGmst[Index >= 0 ? Index : 0];
			Text += TEXT("\n#{sWeight}: ") + ToString(Record.Weight) + TEXT(" (")
				  + Resolve(TypeGmst, Content) + TEXT(")");
		}
		Text += ValueString(static_cast<int32>(Record.Value), TEXT("#{sValue}"));
		Text += FullHelpTail(Record, Ref, Content, Settings);
		Info.Text = Text;
		Info.bHasArmorRating = true;
		Info.ArmorRating = static_cast<int32>(Rating);
		if (Ref && Ref->EnchantCharge.IsSet())
		{
			Info.RemainingEnchantCharge = static_cast<int32>(Ref->EnchantCharge.GetValue());
		}
		return Finish(Info, Record, Ref, Content, Settings, Record.Enchant);
	}

	// Clothing::getToolTipInfo and Book::getToolTipInfo: weight, value and the enchantment. A BOOK never sets a
	// remaining charge, so its bar shows the full charge of the enchantment.
	FInfo ClothingToolTip(const FRecord& Record, const FRef* Ref, int32 Count, const FMwContent& Content,
						  const FSettings& Settings, const TCHAR* Kind)
	{
		FInfo Info = MakeInfo(Kind, Record);
		Info.Caption = NameOf(Record) + CountString(Count);
		FString Text = WeightString(Record.Weight, TEXT("#{sWeight}"));
		Text += ValueString(static_cast<int32>(Record.Value), TEXT("#{sValue}"));
		Text += FullHelpTail(Record, Ref, Content, Settings);
		Info.Text = Text;
		if (Ref && Ref->EnchantCharge.IsSet() && FCString::Strcmp(Kind, TEXT("book")) != 0)
		{
			Info.RemainingEnchantCharge = static_cast<int32>(Ref->EnchantCharge.GetValue());
		}
		return Finish(Info, Record, Ref, Content, Settings, Record.Enchant);
	}

	// Ingredient::getToolTipInfo and Potion::getToolTipInfo: the weight, the value and the effects, which are
	// reported by id because the effect name table of ESM::MagicEffect is not vendored. An ingredient hides its
	// weight behind the usual helper, a potion does not.
	FInfo AlchemyToolTip(const FRecord& Record, const FRef* Ref, int32 Count, const FMwContent& Content,
						 const FSettings& Settings, const bool bPotion)
	{
		FInfo Info = MakeInfo(bPotion ? TEXT("potion") : TEXT("ingredient"), Record);
		Info.Caption = NameOf(Record) + CountString(Count);
		FString Text = bPotion ? TEXT("\n#{sWeight}: ") + ToString(Record.Weight)
							   : WeightString(Record.Weight, TEXT("#{sWeight}"));
		Text += ValueString(static_cast<int32>(Record.Value), TEXT("#{sValue}"));
		Text += FullHelpTail(Record, Ref, Content, Settings);
		Info.Text = Text;
		// An INGR reports the four effects the hack of loadingr.cpp leaves behind; an ALCH its ENAM list.
		const TArray<FMwEsmEffect>& List = (FCString::Strcmp(*Record.Record, TEXT("INGR")) == 0) ? Record.Fixed
																								: Record.Effects;
		for (const FMwEsmEffect& Effect : List)
		{
			if (bPotion || Effect.Effect >= 0)
			{
				Info.EffectIds.Add(Effect.Effect);
			}
		}
		Info.bIsPotion = bPotion;
		Info.bIsIngredient = !bPotion;
		return Finish(Info, Record, Ref, Content, Settings, FString());
	}

	FInfo LightToolTip(const FRecord& Record, const FRef* Ref, int32 Count, const FMwContent& Content,
					   const FSettings& Settings)
	{
		FInfo Info = MakeInfo(TEXT("light"), Record);
		Info.Caption = NameOf(Record) + CountString(Count);
		const double Duration = LightDuration(Record, Ref);
		FString Text;
		if (Settings.bShowEffectDuration && Duration != -1.0)
		{
			Text += DurationString(Duration, TEXT("\n#{sDuration}"));
		}
		Text += WeightString(Record.Weight, TEXT("#{sWeight}"));
		Text += ValueString(static_cast<int32>(Record.Value), TEXT("#{sValue}"));
		Text += FullHelpTail(Record, Ref, Content, Settings);
		Info.Text = Text;
		Info.bHasDuration = true;
		Info.Duration = Duration;
		return Finish(Info, Record, Ref, Content, Settings, FString());
	}

	FInfo ApparatusToolTip(const FRecord& Record, const FRef* Ref, int32 Count, const FMwContent& Content,
						   const FSettings& Settings)
	{
		FInfo Info = MakeInfo(TEXT("apparatus"), Record);
		Info.Caption = NameOf(Record) + CountString(Count);
		FString Text = TEXT("\n#{sQuality}: ") + ToString(Record.Quality);
		Text += WeightString(Record.Weight, TEXT("#{sWeight}"));
		Text += ValueString(static_cast<int32>(Record.Value), TEXT("#{sValue}"));
		Text += FullHelpTail(Record, Ref, Content, Settings);
		Info.Text = Text;
		return Finish(Info, Record, Ref, Content, Settings, FString());
	}

	// Lockpick, Probe and Repair::getToolTipInfo: uses, quality, weight, value.
	FInfo ToolToolTip(const FRecord& Record, const FRef* Ref, int32 Count, const FMwContent& Content,
					  const FSettings& Settings)
	{
		const TCHAR* Kind = Record.Record == TEXT("LOCK") ? TEXT("lockpick")
						: Record.Record == TEXT("PROB") ? TEXT("probe") : TEXT("repair");
		FInfo Info = MakeInfo(Kind, Record);
		Info.Caption = NameOf(Record) + CountString(Count);
		FString Text = TEXT("\n#{sUses}: ") + ToString(ToolUses(Record, Ref));
		Text += TEXT("\n#{sQuality}: ") + ToString(Record.Quality);
		Text += WeightString(Record.Weight, TEXT("#{sWeight}"));
		Text += ValueString(static_cast<int32>(Record.Value), TEXT("#{sValue}"));
		Text += FullHelpTail(Record, Ref, Content, Settings);
		Info.Text = Text;
		return Finish(Info, Record, Ref, Content, Settings, FString());
	}

	// Container::getToolTipInfo: the name - a container without a name is labelled by its id, it is not silent -
	// the lock and the trap.
	FInfo ContainerToolTip(const FRecord& Record, const FRef* Ref, const FMwContent& Content,
						   const FSettings& Settings)
	{
		FInfo Info = MakeInfo(TEXT("container"), Record);
		Info.Caption = NameOf(Record);
		Info.Text = (Ref ? LockAndTrapLines(*Ref, Settings) : FString())
				  + FullHelpTail(Record, Ref, Content, Settings);
		return Finish(Info, Record, Ref, Content, Settings, FString());
	}

	// Door::getToolTipInfo: "To" and the cell for a teleporting door, then the lock and the trap.
	FInfo DoorToolTip(const FRecord& Record, const FRef* Ref, const FMwContent& Content,
					  const FSettings& Settings)
	{
		FInfo Info = MakeInfo(TEXT("door"), Record);
		Info.Caption = NameOf(Record);
		FString Text;
		if (Ref && Ref->bTeleport)
		{
			Text += TEXT("\n#{sTo}");
			Text += TEXT("\n") + Ref->DestCell;
		}
		Text += Ref ? LockAndTrapLines(*Ref, Settings) : FString();
		Text += FullHelpTail(Record, Ref, Content, Settings);
		Info.Text = Text;
		return Finish(Info, Record, Ref, Content, Settings, FString());
	}

	// Activator::getToolTipInfo: the name of the record and nothing else - and hasToolTip is "the name is not
	// empty", so an unnamed activator has no label.
	FInfo ActivatorToolTip(const FRecord& Record, const FRef* Ref, int32 Count, const FMwContent& Content,
						   const FSettings& Settings)
	{
		FInfo Info = MakeInfo(TEXT("activator"), Record);
		Info.Caption = NameOf(Record) + CountString(Count);
		Info.Text = FullHelpTail(Record, Ref, Content, Settings);
		return Finish(Info, Record, Ref, Content, Settings, FString());
	}

	// Npc::getToolTipInfo and Creature::getToolTipInfo: the name or the id, and no text outside the full help.
	// (An NPC whose stats say werewolf is called by the GMST sWerewolfPopup, which is a Tribunal string and not
	// a state of a record read from the ESM.)
	FInfo ActorToolTip(const FRecord& Record, const FRef* Ref, const FMwContent& Content,
					   const FSettings& Settings)
	{
		const bool bNpc = FCString::Strcmp(*Record.Record, TEXT("NPC_")) == 0;
		FInfo Info = MakeInfo(bNpc ? TEXT("npc") : TEXT("creature"), Record);
		Info.Caption = NameOf(Record);
		Info.Text = FullHelpTail(Record, Ref, Content, Settings);
		return Finish(Info, Record, Ref, Content, Settings, FString());
	}
}

FString NameOf(const FRecord& Record)
{
	if (Record.Record == TEXT("STAT"))
	{
		return FString();
	}
	if (Record.Record == TEXT("ACTI"))
	{
		return Record.Name;
	}
	return Record.Name.IsEmpty() ? Record.Id : Record.Name;
}

bool HasToolTip(const FRecord& Record)
{
	if (Record.Record == TEXT("STAT"))
	{
		return false;
	}
	if (Record.Record == TEXT("LIGH"))
	{
		return Record.bCarryable;
	}
	if (Record.Record == TEXT("ACTI"))
	{
		return !Record.Name.IsEmpty();
	}
	static const TArray<FString> Types = { TEXT("MISC"), TEXT("WEAP"), TEXT("ARMO"), TEXT("CLOT"),
										   TEXT("BOOK"), TEXT("INGR"), TEXT("ALCH"), TEXT("LIGH"),
										   TEXT("APPA"), TEXT("LOCK"), TEXT("PROB"), TEXT("REPA"),
										   TEXT("CONT"), TEXT("DOOR"), TEXT("ACTI"), TEXT("NPC_"),
										   TEXT("CREA"), TEXT("STAT") };
	return Types.Contains(Record.Record);
}

FInfo ToolTipInfo(const FRecord& Record, const FRef* Ref, int32 Count, const FMwContent& Content,
				  const FSettings& Settings, const FActorSkills* Skills)
{
	FInfo Info;
	if (Record.Record == TEXT("MISC"))
	{
		Info = MiscToolTip(Record, Ref, Count, Content, Settings);
	}
	else if (Record.Record == TEXT("WEAP"))
	{
		Info = WeaponToolTip(Record, Ref, Count, Content, Settings);
	}
	else if (Record.Record == TEXT("ARMO"))
	{
		Info = ArmorToolTip(Record, Ref, Count, Content, Settings, Skills);
	}
	else if (Record.Record == TEXT("CLOT"))
	{
		Info = ClothingToolTip(Record, Ref, Count, Content, Settings, TEXT("clothing"));
	}
	else if (Record.Record == TEXT("BOOK"))
	{
		Info = ClothingToolTip(Record, Ref, Count, Content, Settings, TEXT("book"));
	}
	else if (Record.Record == TEXT("INGR"))
	{
		Info = AlchemyToolTip(Record, Ref, Count, Content, Settings, false);
	}
	else if (Record.Record == TEXT("ALCH"))
	{
		Info = AlchemyToolTip(Record, Ref, Count, Content, Settings, true);
	}
	else if (Record.Record == TEXT("LIGH"))
	{
		Info = LightToolTip(Record, Ref, Count, Content, Settings);
	}
	else if (Record.Record == TEXT("APPA"))
	{
		Info = ApparatusToolTip(Record, Ref, Count, Content, Settings);
	}
	else if (Record.Record == TEXT("LOCK") || Record.Record == TEXT("PROB") || Record.Record == TEXT("REPA"))
	{
		Info = ToolToolTip(Record, Ref, Count, Content, Settings);
	}
	else if (Record.Record == TEXT("CONT"))
	{
		Info = ContainerToolTip(Record, Ref, Content, Settings);
	}
	else if (Record.Record == TEXT("DOOR"))
	{
		Info = DoorToolTip(Record, Ref, Content, Settings);
	}
	else if (Record.Record == TEXT("ACTI"))
	{
		Info = ActivatorToolTip(Record, Ref, Count, Content, Settings);
	}
	else if (Record.Record == TEXT("NPC_") || Record.Record == TEXT("CREA"))
	{
		Info = ActorToolTip(Record, Ref, Content, Settings);
	}
	else
	{
		// Static of mwclass_static.cpp: no label at all. Any other record has no tooltip class either.
		Info.Kind = Record.Record == TEXT("STAT") ? FString(TEXT("static")) : FString();
		Info.Record = Record.Record;
		Info.Id = Record.Id;
		Info.bHasToolTip = false;
		Info.bOwned = Ref != nullptr && !Ref->Owner.IsEmpty();
		return Info;
	}
	Info.bHasToolTip = HasToolTip(Record) && Info.bHasToolTip;
	Info.bOwned = Ref != nullptr && !Ref->Owner.IsEmpty();
	if (!Info.bHasToolTip)
	{
		Info.Caption.Reset();
		Info.CaptionResolved.Reset();
		Info.Text.Reset();
		Info.TextResolved.Reset();
		Info.Lines.Reset();
	}
	return Info;
}

bool ForReference(const FString& BaseId, const FMwEsmRef* Ref, int32 Count, const FMwContent& Content,
				  FInfo& Out, const FSettings& Settings, const FActorSkills* Skills)
{
	FRecord Record;
	if (!RecordFor(BaseId, Content, Record))
	{
		Out = FInfo();
		Out.Id = BaseId;
		return false;
	}
	const TOptional<FRef> Local = Ref ? TOptional<FRef>(RefOf(*Ref)) : TOptional<FRef>();
	Out = ToolTipInfo(Record, Local.IsSet() ? &Local.GetValue() : nullptr, Count, Content, Settings, Skills);
	return true;
}

FString ToolTipText(const FInfo& Info)
{
	return FString::Join(Info.Lines, TEXT("\n"));
}

}
