#pragma once

#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwEsmParse.h"

/* The look label and the item tooltip of roadmap stage 3: the lines the game shows when the crosshair rests on
   an object, or when the mouse rests on a slot of the inventory. The port of tools/tes3tool/tooltips.py, which
   is itself a reading of MWGui::ToolTips of vendor/OpenMW-src/tooltips.cpp and of the getToolTipInfo of every
   class of mwclass: `getToolTipViaPtr` asks the class whether the reference has a tool tip at all, builds the
   caption and the text out of the helpers of tooltips.cpp, and `createToolTip` draws the caption and then the
   text with its first newline removed. The label of the world and the tooltip of an inventory slot are the same
   text; only the icon differs.

   The prefixes are GMST names written as #{sWeight}, which MyGUI's setCaptionWithReplacing replaces with the
   string of the GMST record of that name (FMwContent::Gmsts, read by MwLoadContent). tools/tes3tool/tooltips.py
   is the reference and tests/fixtures/runtime/tooltips.json - written by tooltip_cases() of
   tests/runtime_fixtures.py over the same module - is what Tests/MwTooltipTest.cpp compares this file with. */
namespace MwTooltip
{
	// Constants::UnitsPerFoot, the divisor of the reach line of weapon.cpp.
	inline constexpr double UnitsPerFoot = 16.0;
	// ESM::UnbreakableLock, the value cellref.cpp gives a reference that has a key and no lock level.
	// (MwEsmUnbreakableLock of Data/MwEsmParse.h is the same number.)

	// ESM::Enchantment::Type of loadench.hpp: the two middle types wear out and get a charge bar.
	inline constexpr int32 EnchantmentWhenStrikes = 1;
	inline constexpr int32 EnchantmentWhenUsed = 2;

	// ESM::WeaponType::Flags of loadweap.hpp.
	inline constexpr int32 WeaponTwoHanded = 0x01;
	inline constexpr int32 WeaponHasHealth = 0x02;

	// Miscellaneous::isGold of misc.cpp: the five coin ids, compared without case.
	const TArray<FString>& GoldIds();

	/* The settings of files/settings-default.cfg that change a tooltip, and the two of the module
	   (tooltips.py DEFAULT_SETTINGS). show_trapped is the answer of OpenMW 0.48, which does show the trap line
	   of a container and of a door; see the note in the report of the g-tooltips groundwork. */
	struct FSettings
	{
		bool bShowProjectileDamage = false;	// [Game] show projectile damage = false
		bool bShowMeleeInfo = false;		// [Game] show melee info = false
		bool bShowEffectDuration = false;	// [Game] show effect duration = false
		bool bRebalanceSoulGemValues = false;	// [Game] rebalance soul gem values = false
		bool bFullHelp = false;			// ToolTips::getFullHelp, the Ctrl+T of the HUD
		bool bShowTrapped = true;		// "#{sTrapped}"
	};

	FSettings DefaultSettings();

	// ------------------------------------------------------------------ the helpers of tooltips.cpp

	// ToolTips::toString for a number: setprecision(3) only when the value is not a whole number.
	FString ToString(double Value);
	inline FString ToString(int32 Value) { return FString::FromInt(Value); }

	// MyGUI::setCaptionWithReplacing: every #{name} becomes the string of that GMST record, and a name the
	// store does not have is left as it is.
	FString Resolve(const FString& Text, const FMwContent& Content);
	// The #{name} tokens a tooltip has and the content does not define, in the order they appear.
	TArray<FString> MissingGmsts(const FString& Text, const FMwContent& Content);

	FString WeightString(double Weight, const FString& Prefix);	// nothing at all when the weight is 0
	FString ValueString(int32 Value, const FString& Prefix);	// nothing at all when the value is 0
	FString PercentString(double Value, const FString& Prefix);	// the value times hundred, with a per cent sign
	FString MiscString(const FString& Text, const FString& Prefix);	// nothing at all when the text is empty
	FString CountString(int32 Count);				// " (n)" for anything but a single one
	// ToolTips::getDurationString: at most two units, and "0 s" for less than a second. The prefix of
	// light.cpp already carries its own newline, so the caller passes "\n#{sDuration}".
	FString DurationString(double Duration, const FString& Prefix);

	// ------------------------------------------------------------------ what a tooltip reads

	/* One base record as far as a tooltip reads it: one struct for the classes of mwclass, the way items.py
	   returns one dict per record. RecordOf below fills it from the records of the content; a test or a caller
	   can also fill it by hand. */
	struct FRecord
	{
		// "MISC", "WEAP", "ARMO", "CLOT", "BOOK", "INGR", "ALCH", "LIGH", "APPA", "LOCK", "PROB", "REPA",
		// "CONT", "DOOR", "ACTI", "NPC_", "CREA" or "STAT".
		FString Record;
		FString Kind;	// the kind name tooltips.py reports ("misc", "weapon", ...)
		FString Id;
		FString Name;
		FString Icon;
		FString Script;
		double Weight = 0.0;
		double Value = 0.0;

		// MISC: the int32 isKey of MCDT.
		int32 IsKey = 0;

		// WEAP: the WPDT type, health, speed and reach, the three damage pairs and the ENCH id. For ARMO the
		// same Type field is the slot of the piece (loadarmo.hpp), which decides the armour skill; for APPA it
		// is the AADT type, which a tooltip does not read.
		int32 Type = -1;
		int32 Health = 0;
		double Speed = 0.0;
		double Reach = 0.0;
		int32 ChopMin = 0;
		int32 ChopMax = 0;
		int32 SlashMin = 0;
		int32 SlashMax = 0;
		int32 ThrustMin = 0;
		int32 ThrustMax = 0;
		FString Enchant;

		// ARMO: the mArmor of AODT, the rating a tooltip shows scaled by the skill of the wearer.
		int32 Armor = 0;

		// LIGH: the LHDT time, and the Carry flag that makes a light an item at all.
		int32 Time = 0;
		bool bCarryable = false;

		// APPA, LOCK, PROB and REPA: the quality, and the uses of the three tools.
		double Quality = 0.0;
		int32 Uses = 0;

		// INGR and ALCH: the effects, and for an INGR the four the hack of loadingr.cpp leaves behind.
		TArray<FMwEsmEffect> Effects;
		TArray<FMwEsmEffect> Fixed;

		// CREA: NPDT mSoul, what a soul gem of this creature is worth.
		int32 SoulValue = 0;
	};

	// The record of one of the classes a tooltip can be built for; false when the content knows no such id, or
	// knows it as a record that has no tooltip class.
	bool RecordFor(const FString& BaseId, const FMwContent& Content, FRecord& Out);

	FRecord RecordOf(const FMwEsmItem& Item);
	FRecord RecordOf(const FMwEsmWearable& Wearable);
	FRecord RecordOf(const FMwEsmContainer& Container);
	FRecord RecordOf(const FMwEsmNamed& Named);
	FRecord RecordOf(const FMwEsmCreature& Creature);
	FRecord RecordOf(const FMwEsmNpc& Npc);

	/* What a tooltip reads of a cell reference: the fields of cellref.cpp tooltips.py uses. RefOf fills it from
	   the FMwEsmRef of a parsed cell. */
	struct FRef
	{
		FString BaseId;
		FString Owner;
		FString Soul;
		FString Faction;
		int32 FactionRank = 0;
		FString GlobalVariable;
		// INTV: the count of a stack or the charge of a thing; unset without the subrecord.
		TOptional<int32> Charge;
		TOptional<double> EnchantCharge;
		int32 GoldValue = 0;
		int32 LockLevel = 0;
		FString Key;
		FString Trap;
		// DODT and DNAM: a teleporting door and the cell it leads to.
		bool bTeleport = false;
		FString DestCell;
	};

	FRef RefOf(const FMwEsmRef& Ref);

	// The three armour skills of a wearer (armor.cpp scales the rating by the one of the slot). Without an
	// actor the rating of the record itself is reported, which is what a wearer whose skill is iBaseArmorSkill
	// (30 in Morrowind.esm) sees.
	struct FActorSkills
	{
		double LightArmor = 30.0;
		double MediumArmor = 30.0;
		double HeavyArmor = 30.0;
	};

	// ------------------------------------------------------------------ the tooltip

	struct FInfo
	{
		FString Kind;
		FString Record;
		FString Id;
		bool bHasToolTip = false;
		// The two strings of the ToolTipInfo of tooltips.cpp, with their #{name} tokens...
		FString Caption;
		FString Text;
		// ...and resolved against the GMST records of the content.
		FString CaptionResolved;
		FString TextResolved;
		// The lines of the box: the caption, then the text without its first newline; empty lines dropped.
		TArray<FString> Lines;
		FString Icon;
		FString Enchant;		// the ENCH id of the record
		FString EnchantType;	// "CastOnce", "WhenStrikes", "WhenUsed" or "ConstantEffect"
		// The magic effects of an INGR or an ALCH by id: the name table of ESM::MagicEffect is not vendored.
		TArray<int32> EffectIds;
		bool bIsPotion = false;
		bool bIsIngredient = false;
		// The charge bar of an enchanted item that wears out: "Charge:" and the two numbers.
		bool bHasCharge = false;
		FString ChargeLabel;
		int32 ChargeValue = 0;
		int32 ChargeMax = 0;
		// The XCHG charge of the reference, when it has one: what the bar shows instead of the charge of the
		// enchantment (info["remaining_enchant_charge"] of tooltips.py).
		TOptional<int32> RemainingEnchantCharge;
		// What only some of the classes answer for; the bHas... says which.
		bool bHasArmorRating = false;
		int32 ArmorRating = 0;
		bool bHasDuration = false;
		double Duration = 0.0;
		FString WeaponClass;	// "Melee", "Ranged", "Thrown" or "Ammo"
		bool bHasGold = false;
		bool bGold = false;
		bool bHasValue = false;
		int32 Value = 0;
		// The reference belongs to somebody: the HUD colours the label and the crosshair for it (spec 3, the
		// red mark of OpenMW).
		bool bOwned = false;
		TArray<FString> MissingGmst;
	};

	// The getName of the class: the FNAM of the record, else its id - except for the two classes that return
	// the name alone (activator.cpp) or nothing at all (static.cpp).
	FString NameOf(const FRecord& Record);
	// The hasToolTip of the class: static.cpp false, light.cpp without the Carry flag false, activator.cpp
	// without a name false, everything else true for a reference read from the ESM.
	bool HasToolTip(const FRecord& Record);

	// The tooltip of one reference of one base record, as the class of OpenMW 0.48 builds it. `Ref` may be
	// null for an item that is only in the inventory, `Count` is the size of the stack and `Skills` the armour
	// skills of the wearer or null.
	FInfo ToolTipInfo(const FRecord& Record, const FRef* Ref, int32 Count, const FMwContent& Content,
					   const FSettings& Settings, const FActorSkills* Skills = nullptr);

	// The same for one reference of a cell looked up by its base id; false when the content has no record for
	// that id, which is what describe_reference of tooltips.py reports as "no record for the base id".
	bool ForReference(const FString& BaseId, const FMwEsmRef* Ref, int32 Count, const FMwContent& Content,
					   FInfo& Out, const FSettings& Settings, const FActorSkills* Skills = nullptr);

	// The whole tooltip as one string: the caption, then the text of the box.
	FString ToolTipText(const FInfo& Info);

	// ------------------------------------------------------------------ the pieces, for the tests

	// ToolTips::getSoulString: the soul of the reference, named by its creature record.
	FString SoulString(const FRef& Ref, const FMwContent& Content);
	// Miscellaneous::getValue of misc.cpp: the record value, the NAM9 of the reference, the soul multiplier.
	int32 MiscValue(const FRecord& Record, const FRef* Ref, int32 Count, const FMwContent& Content,
					const FSettings& Settings);
	// ToolTips::getCellRefString, the full-help block: owner, faction, rank, thefts, global.
	FString CellRefString(const FRef& Ref, const FMwContent& Content);
	// The lock and trap text container.cpp and door.cpp build from the same three lines.
	FString LockAndTrapLines(const FRef& Ref, const FSettings& Settings);
	// Class::getItemHealth and the maximum: the INTV charge of the reference, else the record's own.
	void ItemHealth(const FRecord& Record, const FRef* Ref, int32& OutCurrent, int32& OutMax);
	// The remaining uses of a lockpick, probe or repair.
	int32 ToolUses(const FRecord& Record, const FRef* Ref);
	// Light::getRemainingUsageTime: the record time until the reference spent some of it.
	double LightDuration(const FRecord& Record, const FRef* Ref);
	// Armor::getEquipmentSkill: the slot of the piece against its i*Weight GMST; -1 for a slot the switch of
	// the class does not name, else the index into LightArmor, MediumArmor and HeavyArmor.
	int32 ArmorEquipmentSkill(const FRecord& Record, const FMwContent& Content);
	// Armor::getEffectiveArmorRating: mArmor scaled by the skill of the armour type over iBaseArmorSkill.
	double ArmorRating(const FRecord& Record, const FMwContent& Content, const FActorSkills* Skills = nullptr);
}
