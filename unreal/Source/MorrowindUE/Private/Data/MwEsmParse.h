#pragma once

#include "CoreMinimal.h"
#include "Data/MwEsmReader.h"

struct FMwEsmCellHeader
{
	bool bValid = false;
	uint32 Flags = 0;
	FIntPoint Grid = FIntPoint::ZeroValue;
	FString Name;
};

struct FMwEsmCellEnv
{
	FVector3f Ambient;
	FVector3f Sunlight;
	FVector3f FogColor;
	float FogDensity = 0.f;
	TOptional<double> WaterHeight;
	// Which parts a record really had (runtime step 30 portion 3b). A later file that re-lists a cell with NAME and
	// DATA but no AMBI must not wipe the ambient of the file that first defined the cell.
	bool bHasAmbi = false;
	bool bHasWater = false;
	// The DATA flags of the latest record that touched the cell (0x01 interior, 0x02 water).
	uint32 Flags = 0;
	bool bHasFlags = false;
	// loadcell.hpp NoSleep: sleeping without a bed is not allowed
	bool NoSleep() const { return (Flags & 0x04) != 0; }
};

struct FMwEsmRef
{
	uint32 Frmr = 0;
	FString BaseId;
	FVector Pos = FVector::ZeroVector;
	FVector Rot = FVector::ZeroVector;
	double Scale = 1.0;
	bool bHasDoor = false;
	FVector DoorPos = FVector::ZeroVector;
	FVector DoorRot = FVector::ZeroVector;
	FString DoorCell;
	bool bDeleted = false;
	TOptional<FIntPoint> MovedTo;
	// The rest of what vendor/OpenMW-src/cellref.cpp reads for a reference (tools/tes3tool/items.py
	// parse_cell_references). The scene code above reads only the place, the door, the scale and DELE, so these
	// fields are additions: nothing that drew a reference before draws them now.
	// ANAM: the person or the faction that owns the thing.
	FString Owner;
	// BNAM: the GLOB record that switches the reference on and off.
	FString GlobalVariable;
	// XSOL: the soul of a trapped creature.
	FString Soul;
	// CNAM and INDX: the faction that owns the thing and the rank in it.
	FString Faction;
	int32 FactionRank = 0;
	// INTV: the count of a stack or the charge of a thing; unset without the subrecord.
	TOptional<int32> Charge;
	// XCHG: the enchantment charge of the reference as the float cellref.cpp keeps it.
	TOptional<double> EnchantCharge;
	// NAM9: the value of a piece of gold ("This is 5 for Gold_005 references, 100 for Gold_100 and so on").
	int32 GoldValue = 0;
	// FLTV: the lock level, an int32 in the file. A reference with a key and no lock level is locked for good
	// (cellref.cpp: "if (cellRef.mLockLevel == 0 && !cellRef.mKey.empty())") and loses its trap.
	int32 LockLevel = 0;
	// KNAM: the key that opens it.
	FString Key;
	// TNAM: the trap set on it.
	FString Trap;
	// UNAM: the blocked byte of the reference, -1 without the subrecord.
	int32 ReferenceBlocked = -1;
	// SCRI: the script the cell overrides for this reference. Morrowind.esm, Tribunal.esm and Bloodmoon.esm
	// never write it (tools/tes3tool/mwscript_survey.py collect_file: 1475 + 368 + 610 attachments, none of
	// them of kind "reference"), so the script of a reference is the script of the record it points at -
	// which is what OpenMW does too: `getScript` returns `ref->mBase->mScript` (activator.cpp:85,
	// container.cpp:233, door.cpp:262, creature.cpp:495). A plugin that names one wins, as mwinterp.py says.
	FString Script;
	// XSCL clamped to 0.5..2.0, which is what cellref.cpp keeps ("cellRef.mScale = std::clamp(cellRef.mScale,
	// 0.5f, 2.0f)"). Scale stays the number of the file - items.py calls it scale_stored - because the scene
	// code reads it as it is.
	double ScaleClamped = 1.0;
};

// cellref.hpp: "const int UnbreakableLock = std::numeric_limits<int>::max();".
constexpr int32 MwEsmUnbreakableLock = 2147483647;
// cellref.cpp clamps the scale of a reference to these two numbers.
constexpr double MwEsmScaleMin = 0.5;
constexpr double MwEsmScaleMax = 2.0;

struct FMwEsmLand
{
	FIntPoint Grid;
	TArray<float> Heights;
	TArray<FVector3f> Colors;
	TArray<FIntVector> Normals;
	TArray<int32> TextureIndices;
};

bool MwEsmObjectOf(const FMwEsmRecord& Rec, FString& OutIdLower, FString& OutModel);
bool MwEsmLightOf(const FMwEsmRecord& Rec, FString& OutIdLower, int32& OutRadius, FIntVector& OutColor, int32& OutFlags);
FMwEsmCellHeader MwEsmCellHeaderOf(const FMwEsmRecord& Rec);
FMwEsmCellEnv MwEsmCellEnvOf(const FMwEsmRecord& Rec);
// Apply one cell record onto an environment the earlier files already filled: only the subrecords this record
// repeats are replaced, the rest stays (OpenMW 0.48 store.cpp merge + loadcell.cpp subrecords).
void MwEsmCellEnvApply(FMwEsmCellEnv& Into, const FMwEsmRecord& Rec);
TArray<FMwEsmRef> MwEsmCellRefsOf(const FMwEsmRecord& Rec);
bool MwEsmLandOf(const FMwEsmRecord& Rec, FMwEsmLand& Out);
bool MwEsmLandTextureOf(const FMwEsmRecord& Rec, int32& OutIndex, FString& OutTexture);

struct FMwEsmGlobal
{
	FString Id;
	// 's' short, 'l' long, 'f' float.
	TCHAR Type = TEXT('f');
	float Value = 0.f;
};

struct FMwEsmRegionSound
{
	FString Sound;
	int32 Chance = 0;
};

struct FMwEsmRegion
{
	FString Id;
	FString Name;
	// Chances of the ten weathers, per cent; Morrowind.esm has eight, the rest are zero.
	TArray<int32> Weather;
	FString SleepCreature;
	TArray<FMwEsmRegionSound> Sounds;
};

/* A GMST record (tools/tes3tool/esm_reader.py read_gmsts): the NAME subrecord is the name of the setting and
   its value is one of FLTV (float), INTV (int) or STRV (string). MyGUI's setCaptionWithReplacing replaces every
   #{sName} of an interface string with the string of the record of that name, so the tooltip lines of
   Data/MwTooltip.h are written with those tokens and resolved from these records. */
struct FMwEsmGmst
{
	FString Name;
	// 'f' from FLTV, 'i' from INTV, 's' from STRV; 'f' when the record carries no value subrecord.
	TCHAR Type = TEXT('f');
	double Number = 0.0;
	FString Text;
};

// A GMST record.
FMwEsmGmst MwEsmGmstOf(const FMwEsmRecord& Rec);

// A DOOR, ACTI or STAT record as far as a tooltip reads it (tooltips.py parse_door and parse_static, which
// read the same four subrecords loadacti.hpp does). A CONT record has its own struct below.
struct FMwEsmNamed
{
	// "DOOR", "ACTI" or "STAT".
	FString Record;
	FString Id;
	FString Name;
	FString Model;
	FString Script;
};

// One of the three records above; false for any other record type or for one without an id.
bool MwEsmNamedOf(const FMwEsmRecord& Rec, FMwEsmNamed& Out);

// A GLOB record (tools/tes3tool/esm_reader.py parse_glob).
FMwEsmGlobal MwEsmGlobalOf(const FMwEsmRecord& Rec);
// A REGN record (tools/tes3tool/audio_records.py parse_regn).
FMwEsmRegion MwEsmRegionOf(const FMwEsmRecord& Rec);
// The region id of a CELL record: the first RGNN before the first FRMR, or empty.
FString MwEsmCellRegionOf(const FMwEsmRecord& Rec);

struct FMwEsmSound
{
	FString Id;
	// Relative to the Sound folder of Data Files, as the record has it (back slashes).
	FString File;
	// 0..255.
	int32 Volume = 0;
	int32 MinRange = 0;
	int32 MaxRange = 0;
};

struct FMwEsmDoorSounds
{
	FString Id;
	FString Open;
	FString Close;
};

// A SOUN record (tools/tes3tool/audio_records.py parse_soun).
FMwEsmSound MwEsmSoundOf(const FMwEsmRecord& Rec);
// The sounds of a DOOR record: SNAM opens, ANAM closes (tools/tes3tool/sound_survey.py door_sounds).
FMwEsmDoorSounds MwEsmDoorSoundsOf(const FMwEsmRecord& Rec);
// The sound id of a LIGH record (its SNAM), or empty.
FString MwEsmLightSoundOf(const FMwEsmRecord& Rec);

// One NPCO subrecord of a NPC_ record: the int32 count and the id of the item
// (tools/tes3tool/equipment.py parse_npc_inventory, runtime step 19). autoEquip needs the count to know
// whether it has to unstack an item, and an id of a leveled list carries one as a placeholder.
struct FMwEsmNpcItem
{
	int32 Count = 0;
	FString Id;
};

// One travel destination of an NPC or a creature (components/esm3/transport.cpp): DODT is 6 floats - the
// position x, y, z and the rotation x, y, z in radians; an optional DNAM after it names the interior cell.
struct FMwEsmTravelDest
{
	FVector PosMw = FVector::ZeroVector;
	FVector RotRad = FVector::ZeroVector;
	FString CellName;
};

struct FMwEsmNpc
{
	FString Id;
	FString Name;
	FString Race;
	FString Class;
	// Ids of BODY records.
	FString Head;
	FString Hair;
	// A model of its own (rare: most people are built from body parts).
	FString Model;
	bool bFemale = false;
	// FLAG bit 0x0010: an auto-calculated record (the 12 byte NPDT): the attributes, the skills, the health,
	// the magicka and the fatigue stay 0.
	bool bAutoCalc = false;
	// AIDT mServices (aipackage.hpp AIData: uint16 hello, 6 bytes, int32 services at offset 8); 0x4000 = Training
	int32 Services = 0;
	// AIDT mFight (aipackage.hpp AIData: uint8 at offset 2, right after the uint16 hello)
	uint8 Fight = 0;
	// NPDT mLevel, the int16 of the subrecord (0 without a complete one).
	int32 Level = 0;
	// NPDT mAttributes: Strength, Intelligence, Willpower, Agility, Speed, Endurance, Personality, Luck
	// (0 with the auto-calc form).
	int32 Attributes[8] = { 0 };
	// NPDT mSkills, the 27 skills (0 with the auto-calc form).
	int32 Skills[27] = { 0 };
	int32 Health = 0;
	int32 Magicka = 0;
	int32 Fatigue = 0;
	int32 Disposition = 0;
	int32 Reputation = 0;
	int32 Rank = 0;
	int32 Gold = 0;
	// The NPCS subrecords of the record, in order: the spells of the NPC.
	TArray<FString> Spells;
	// The item ids of the NPCO subrecords, in order.
	TArray<FString> Items;
	// The same NPCO subrecords with their count (equipment.py parse_npc_inventory), in the order of the file.
	TArray<FMwEsmNpcItem> Inventory;
	// DODT/DNAM in the order of the file
	TArray<FMwEsmTravelDest> Destinations;
};

struct FMwEsmCreature
{
	FString Id;
	FString Name;
	FString Model;
	// The FLAG int32 of the record, and the eight bits of the Flags enum of ESM::Creature
	// (vendor/OpenMW-src/loadcrea.hpp). Base (0x08) is the bit the header comments "This flag is set for every
	// actor in Bethesda ESMs"; Essential is 0x80, and only two records of Morrowind.esm set it. The bits above
	// 0x80 are no flags of a creature: loadcrea.hpp keeps them in an "unsigned char mFlags".
	uint32 Flags = 0;
	bool bBipedal = false;
	bool bRespawn = false;
	bool bWeapon = false;
	bool bBase = false;
	bool bSwims = false;
	bool bFlies = false;
	bool bWalks = false;
	bool bEssential = false;
	// NPDT mSoul, the fourteenth int of the 24 of loadcrea.hpp: what a soul gem holding this creature is worth
	// (misc.cpp multiplies the value of the gem by it).
	int32 Soul = 0;
	// The eight attributes of the NPDT, Strength first (0 without a complete subrecord).
	int32 Attributes[8] = { 0 };
	int32 Health = 0;
	int32 Magicka = 0;
	int32 Fatigue = 0;
	// The NPCS subrecords of the record, in order: the spells of the creature.
	TArray<FString> Spells;
	// NPDT mLevel, the second int of the 24 of loadcrea.hpp: the level CreatureStats::getLevel answers, which
	// Function_Level of filter.cpp:384 reads for a creature as well as for a person.
	int32 Level = 1;
	// The SCRI subrecord of the record: the script its reference has locals for (loadcrea.hpp mScript, read by
	// Creature::getScript of creature.cpp:491-496). Empty when the record names none.
	FString Script;
	// NPDT mGold: the gold pool of a creature merchant at the start.
	int32 Gold = 0;
	// AIDT mServices, as FMwEsmNpc::Services
	int32 Services = 0;
	// AIDT mFight, as FMwEsmNpc::Fight
	uint8 Fight = 0;
	// The NPCO subrecords with their count, in the order of the file: the same 36 byte shape as
	// FMwEsmNpc::Inventory (loadcont.hpp reads NPCO for containers too), the loot a defeated creature leaves.
	TArray<FMwEsmNpcItem> Inventory;
	TArray<FMwEsmTravelDest> Destinations;
};

// One entry of a leveled list: the id it names (a CREA record, another LEVC list, or - for the cattle of the
// vampire lairs - a NPC_ record) and the level the entry stands at.
struct FMwEsmLeveledEntry
{
	FString Id;
	int32 Level = 0;
};

// A LEVC record (tools/tes3tool/leveled.py parse_leveled_creature, runtime step 15).
struct FMwEsmLeveledCreature
{
	FString Id;
	// The DATA int32: bit 0x01 is AllLevels of a creature list (CreatureLevList of loadlevlist.hpp); the 0x02
	// an item list uses for it means nothing here (Data/MwLeveled.h).
	uint32 Flags = 0;
	// The NNAM byte: out of a hundred rolls this many spawn nothing.
	int32 ChanceNone = 0;
	TArray<FMwEsmLeveledEntry> Entries;
};

struct FMwEsmBodyPart
{
	FString Id;
	FString Model;
	FString Race;
	// BYDT: the part of the body (0 head, 1 hair, ...), -1 without BYDT.
	int32 Part = -1;
	bool bVampire = false;
	bool bFemale = false;
	// BYDT: bit 0x02 of the flags, a part only a NPC wears.
	bool bNotPlayable = false;
	// BYDT: 0 skin, 1 clothing, 2 armor; -1 without BYDT.
	int32 Type = -1;
};

// A RACE record (tools/tes3tool/actor_survey.py parse_race).
struct FMwEsmRace
{
	FString Id;
	FString Name;
	// The RADT flags: bit 0x0001 playable, bit 0x0002 beast (Argonian and Khajiit).
	bool bPlayable = false;
	bool bBeast = false;
	// The height of the race scales z and its weight scales x and y; 1.0 without a complete RADT.
	double HeightMale = 1.0;
	double HeightFemale = 1.0;
	double WeightMale = 1.0;
	double WeightFemale = 1.0;
	// The eight RADT attributes of the male, Strength first.
	int32 AttributesMale[8] = { 0 };
	// The eight RADT attributes of the female, Strength first.
	int32 AttributesFemale[8] = { 0 };
	// The seven RADT pairs (Skill, Bonus): a pair whose skill is -1 is dropped.
	TArray<TPair<int32, int32>> SkillBonuses;
	// The NPCS subrecords of the record, in order: the abilities of the race.
	TArray<FString> Spells;
	// A RACE record of Morrowind carries no list of body parts: the parts of a race are its BODY records.
	TArray<FString> Parts;
};

// A NPC_ record (tools/tes3tool/actor_survey.py parse_npc).
FMwEsmNpc MwEsmNpcOf(const FMwEsmRecord& Rec);

// One part reference of a CLOT or ARMO record (equipment.py parse_part_references): the INDX byte, the part
// reference type of loadarmo.hpp, and the id of the BODY record it names for a male and for a female NPC.
// Morrowind.esm names them BNAM and CNAM; an ESP writes TNAM for the male and BNAM for the female id. Both
// empty: the item reserves its part and draws nothing (boots have no ankle mesh).
struct FMwEsmPartRef
{
	int32 Part = -1;
	FString Male;
	FString Female;
};

// A CLOT or ARMO record: the thing an NPC wears (equipment.py parse_clothing and parse_armor, loadclot.hpp and
// loadarmo.hpp).
struct FMwEsmWearable
{
	// "CLOT" or "ARMO": the record the item comes from, which is also its kind for autoEquip.
	FString Record;
	bool bArmor = false;
	FString Id;
	FString Name;
	FString Model;
	FString Icon;
	// The type number of the CTDT/AODT, -1 without a complete one; the name of that type, empty out of range.
	int32 Type = -1;
	FString TypeName;
	double Weight = 0.0;
	double Value = 0.0;
	// AODT only: a CLOT record carries no health and no armor rating, which is why these are optional.
	TOptional<int32> Health;
	TOptional<int32> Armor;
	// The ENCH subrecord of an ESP, ENAM in the original ESM files.
	FString Enchant;
	FString Script;
	TArray<FMwEsmPartRef> Parts;
};

// A CLOT record (equipment.py parse_clothing): the CTDT fields and the part references.
FMwEsmWearable MwEsmClothingOf(const FMwEsmRecord& Rec);
// An ARMO record (equipment.py parse_armor): the AODT fields and the part references.
FMwEsmWearable MwEsmArmorOf(const FMwEsmRecord& Rec);
// The type names of loadclot.hpp and loadarmo.hpp, in the order of their enum; empty for a type out of range.
FString MwEsmClothingTypeName(int32 Type);
FString MwEsmArmorTypeName(int32 Type);
// A CREA record (parse_creature).
FMwEsmCreature MwEsmCreatureOf(const FMwEsmRecord& Rec);
// A LEVC record (leveled.py parse_leveled_creature): a leveled creature list.
FMwEsmLeveledCreature MwEsmLeveledCreatureOf(const FMwEsmRecord& Rec);

// A leveled item list (tools/tes3tool/leveled.py parse_leveled_item, runtime step 19).
struct FMwEsmLeveledItem
{
	FString Id;
	// The DATA int32: bit 0x01 is Each and bit 0x02 AllLevels of an item list (ItemLevList of loadlevlist
	//.hpp) - the all levels bit of a creature list is 0x01 there, "for levelled creatures the flags are
	// swapped" (Data/MwLeveled.h). Over Morrowind.esm the value is 1 (136 lists), 3 (67), 0 (13) or 2 (11).
	uint32 Flags = 0;
	// The NNAM byte: out of a hundred rolls this many name nothing.
	int32 ChanceNone = 0;
	TArray<FMwEsmLeveledEntry> Entries;
};
// A BODY record (parse_body_part).
FMwEsmBodyPart MwEsmBodyPartOf(const FMwEsmRecord& Rec);

// --------------------------------------------------------------------- the items and the containers of stage 3

// One effect of an ALCH record (ESM::ENAMstruct of vendor/OpenMW-src/effectlist.hpp: short effect, signed char
// skill and attribute, then range, area, duration and the min and max magnitude as int32) or one of the four
// effects of an INGR record (IRDT of loadingr.hpp, which carries only the first three numbers of that shape).
struct FMwEsmEffect
{
	int32 Effect = 0;
	int32 Skill = 0;
	int32 Attribute = 0;
	// An INGR effect has no range, area, duration or magnitude: only the ALCH loader reads them.
	int32 Range = 0;
	int32 Area = 0;
	int32 Duration = 0;
	int32 MagnitudeMin = 0;
	int32 MagnitudeMax = 0;
};

// A CLAS record: the id, the name and the CLDT of the class - int32 Attribute[2], int32 Specialization
// (0 Combat, 1 Magic, 2 Stealth), the 5 pairs of int32 skills (the secondary one first), the IsPlayable
// int32 (bit 1) and the Calc number (not kept).
struct FMwEsmClass
{
	FString Id;
	FString Name;
	int32 Specialization = 0;
	int32 Attributes[2] = { 0 };
	int32 Major[5] = { 0 };
	int32 Minor[5] = { 0 };
	bool bPlayable = false;
	// CLDT mCalc (loadclas.hpp, int32 at offset 56): the services of the class
	int32 Services = 0;
};

// A BSGN record: the id, the name and the NPCS subrecords of the record: the ids of the spells.
struct FMwEsmBirthsign
{
	FString Id;
	FString Name;
	TArray<FString> Spells;
};

// A SKIL record: the INDX of the skill and the SKDT of the record (int32 Attribute, int32 Specialization,
// the four floats of the UseValue array).
struct FMwEsmSkill
{
	int32 Index = 0;
	int32 Attribute = 0;
	int32 Specialization = 0;
	float UseValues[4] = { 0.f };
};

// A SPEL record: the id, the name, the SPDT of the record (int32 Type, int32 Cost, int32 Flags) and the
// ENAM effects of the record.
struct FMwEsmSpell
{
	FString Id;
	FString Name;
	int32 Type = 0;
	int32 Cost = 0;
	int32 Flags = 0;
	TArray<FMwEsmEffect> Effects;
};

// An MGEF record: the INDX of the effect and the MEDT of the record (int32 School, float BaseCost and
// int32 Flags; the rest of the 36 bytes is skipped).
struct FMwEsmMagicEffect
{
	int32 Index = 0;
	int32 School = 0;
	float BaseCost = 0.f;
	int32 Flags = 0;
};

// A CLAS record.
FMwEsmClass MwEsmClassOf(const FMwEsmRecord& Rec);
// A BSGN record.
FMwEsmBirthsign MwEsmBirthsignOf(const FMwEsmRecord& Rec);
// A SKIL record.
FMwEsmSkill MwEsmSkillOf(const FMwEsmRecord& Rec);
// A SPEL record.
FMwEsmSpell MwEsmSpellOf(const FMwEsmRecord& Rec);
// An MGEF record.
FMwEsmMagicEffect MwEsmMagicEffectOf(const FMwEsmRecord& Rec);

// A carryable item record of roadmap stage 3 (tools/tes3tool/items.py): MISC, WEAP, BOOK, INGR, ALCH, LIGH,
// APPA, LOCK, PROB and REPA, each with the fields the Python reference keeps. One struct for the ten record
// types, the way items.py returns one dict per record: the fields of the other types stay at their default.
// A CLOT or ARMO record keeps its own struct (FMwEsmWearable above), which equipment.py and items.py both read
// so that the inventory and the dressing rule of an NPC use one record for the same item.
struct FMwEsmItem
{
	// "MISC", "WEAP", ... and the kind name items.py reports for it ("misc", "weapon", ...).
	FString Record;
	FString Kind;
	FString Id;
	FString Name;
	FString Model;
	FString Icon;
	FString Script;
	double Weight = 0.0;
	double Value = 0.0;

	// MISC: the int32 isKey of MCDT, kept as a number because loadmisc.hpp says "There are many keys in
	// Morrowind.esm that has this set to 0".
	int32 IsKey = 0;

	// WEAP: the WPDT of loadweap.hpp. Type is the ESM::Weapon::Type number, -1 without a complete WPDT.
	int32 Type = -1;
	FString TypeName;
	int32 Health = 0;
	double Speed = 0.0;
	double Reach = 0.0;
	// The ENAM enchantment id and the mEnchant of WPDT, whose real value is mEnchant/10.f.
	FString Enchant;
	int32 EnchantPoints = 0;
	// The chop, slash and thrust min-max pairs of WPDT, written as uchar[2] each.
	int32 ChopMin = 0;
	int32 ChopMax = 0;
	int32 SlashMin = 0;
	int32 SlashMax = 0;
	int32 ThrustMin = 0;
	int32 ThrustMax = 0;
	// The int32 flags of WPDT: Magical 0x01 and Silver 0x02 (WEAPON_FLAGS of items.py).
	uint32 Flags = 0;
	bool bMagical = false;
	bool bSilver = false;

	// BOOK: the BKDT of loadbook.hpp - isScroll, the skill the book teaches (the SkillEnum of loadskil.hpp, -1
	// without one) and the enchantment points - and the TEXT page.
	int32 IsScroll = 0;
	int32 Skill = -1;
	FString SkillName;
	FString Text;
	// BOOK and WEAP both name an enchantment; EnchantPoints is shared by the two (BKDT mEnchant).

	// INGR and ALCH: the effects of the record. INGR keeps the four raw effects and, next to them, the four the
	// "horrible hack to fix broken data in record" of loadingr.cpp leaves behind: an effect id that is not one
	// of 85, 22, 17, 79, 74 loses its attribute, one that is not 89, 26, 21, 83, 78 loses its skill (-1).
	TArray<FMwEsmEffect> Effects;
	TArray<FMwEsmEffect> Fixed;

	// ALCH: the int32 autoCalc of ALDT.
	int32 AutoCalc = 0;

	// LIGH: the LHDT of loadligh.hpp. Only a light with the Carry flag (0x002) is an item; without it the record
	// is one of the lamps a cell places. SNAM is the sound of the light.
	int32 Time = 0;
	int32 Radius = 0;
	FIntVector Color = FIntVector::ZeroValue;
	bool bCarryable = false;
	FString Sound;
	// The int32 flags of LHDT (LIGHT_FLAGS of items.py); Carry is in bCarryable.
	bool bDynamic = false;
	bool bNegative = false;
	bool bFlicker = false;
	bool bFire = false;
	bool bOffByDefault = false;
	bool bFlickerSlow = false;
	bool bPulse = false;
	bool bPulseSlow = false;

	// APPA: the AADT type (MortarPestle..Retort) and its quality. LOCK, PROB and REPA: the quality and the
	// number of uses - LKDT and PBDT write quality before uses, RIDT uses before quality.
	double Quality = 0.0;
	int32 Uses = 0;
};

// A MISC record (loadmisc.hpp): MCDT is float weight, int value, int isKey.
FMwEsmItem MwEsmMiscOf(const FMwEsmRecord& Rec);
// A WEAP record (loadweap.hpp): the 32 byte WPDT and the ENAM enchantment id.
FMwEsmItem MwEsmWeaponOf(const FMwEsmRecord& Rec);
// A BOOK record (loadbook.hpp): BKDT and the TEXT page.
FMwEsmItem MwEsmBookOf(const FMwEsmRecord& Rec);
// An INGR record (loadingr.hpp): IRDT, its four effects and the fixed ones.
FMwEsmItem MwEsmIngredientOf(const FMwEsmRecord& Rec);
// An ALCH record (loadalch.hpp): ALDT, the ENAM effects, and the icon read from TEXT.
FMwEsmItem MwEsmPotionOf(const FMwEsmRecord& Rec);
// A LIGH record (loadligh.hpp) as an item: bCarryable says whether it is one at all. The radius and the
// colour of the lamp of a cell are already read by MwEsmLightOf above.
FMwEsmItem MwEsmLightItemOf(const FMwEsmRecord& Rec);
// An APPA record (loadappa.hpp): AADT type, quality, weight, value.
FMwEsmItem MwEsmApparatusOf(const FMwEsmRecord& Rec);
// A LOCK, PROB or REPA record: weight, value and a quality/uses pair, in the order of its own header.
FMwEsmItem MwEsmLockpickOf(const FMwEsmRecord& Rec);
FMwEsmItem MwEsmProbeOf(const FMwEsmRecord& Rec);
FMwEsmItem MwEsmRepairOf(const FMwEsmRecord& Rec);
// The ten carryable record types of stage 3 (items.py ITEM_RECORD_TYPES without ARMO and CLOT).
bool MwEsmIsItemRecordType(const FString& Type);

// The record types that can name a script with a SCRI subrecord: the object loaders of
// vendor/OpenMW-src (loadacti.cpp, loadnpc.cpp, loadcont.cpp, loadcrea.hpp, loadstatic.hpp, loaddoor.hpp,
// loadligh.hpp, the item loaders) read it into the record's mScript. The list is SCRIPT_RECORD_TYPES of
// tools/tes3tool/mwscript_survey.py, which is what counted the attachments of the three ESMs.
bool MwEsmScriptRecordType(const FString& Type);
// The item of one of those ten record types; false for any other record, which is what items.py parse_item
// raises ItemError for.
bool MwEsmItemOf(const FMwEsmRecord& Rec, FMwEsmItem& Out);
// The name of the WPDT type (ESM::Weapon::Type of loadweap.hpp), of the AADT type (loadappa.hpp) and of the
// BKDT skill (the SkillEnum of loadskil.hpp); empty for a number out of range.
FString MwEsmWeaponTypeName(int32 Type);
FString MwEsmApparatusTypeName(int32 Type);
FString MwEsmSkillName(int32 Skill);

// A CONT record (tools/tes3tool/items.py parse_container, vendor/OpenMW-src/loadcont.hpp): the name, the
// model, the script, the CNDT capacity - loadcont.hpp itself asks "Not sure, might be max total weight
// allowed?" - the FLAG flags and the contents. The contents are NPCO subrecords, not CNTO: loadcont.cpp reads
// "NPCO", the inventory subrecord of a NPC_ record, and so the contents have the same shape as the inventory
// of a person.
struct FMwEsmContainer
{
	FString Id;
	FString Name;
	FString Model;
	FString Script;
	double Capacity = 0.0;
	// The FLAG int32: Organic 0x01, Respawn 0x02 and the bit 0x08 the loader of OpenMW insists on.
	uint32 Flags = 0;
	bool bOrganic = false;
	bool bRespawns = false;
	// The NPCO lines of the record, in the order of the file: the int32 count and the id of the item or list.
	TArray<FMwEsmNpcItem> Contents;
};

// A CONT record.
FMwEsmContainer MwEsmContainerOf(const FMwEsmRecord& Rec);

// An ENCH record (tooltips.py parse_enchantment, ESM::Enchantment of vendor/OpenMW-src/loadench.hpp): the id,
// which is NAME in the original ESM files and EDID in the later formats, the ENDT int32s (type, cost, charge,
// flags) and the ENAM effects. An item names one with the ENAM subrecord of its own record.
struct FMwEsmEnchantment
{
	FString Id;
	// 0 CastOnce, 1 WhenStrikes, 2 WhenUsed, 3 ConstantEffect; the last two do not wear out.
	int32 Type = 0;
	int32 Cost = 0;
	int32 Charge = 0;
	uint32 Flags = 0;
	FString TypeName;
	TArray<FMwEsmEffect> Effects;
};

// An ENCH record.
FMwEsmEnchantment MwEsmEnchantmentOf(const FMwEsmRecord& Rec);
// The name of ESM::Enchantment::Type (loadench.hpp); empty for a type out of range.
FString MwEsmEnchantmentTypeName(int32 Type);
// A RACE record (parse_race): its flags and the height and the weight of each sex.
FMwEsmRace MwEsmRaceOf(const FMwEsmRecord& Rec);
// A LEVI record (leveled.py parse_leveled_item): a leveled item list, its entries written as INAM ids.
FMwEsmLeveledItem MwEsmLeveledItemOf(const FMwEsmRecord& Rec);
