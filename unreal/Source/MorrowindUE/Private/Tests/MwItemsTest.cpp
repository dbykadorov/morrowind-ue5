#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwEsmParse.h"
#include "Data/MwItems.h"
#include "Data/MwLeveled.h"
#include "Dom/JsonValue.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

// The item, container and cell reference records of roadmap stage 3 over the synthetic records of
// tests/runtime_fixtures.py: the ten carryable record types with the data subrecord of the loader of OpenMW
// 0.48 items.py follows (loadmisc.hpp, loadweap.hpp, loadbook.hpp, loadingr.hpp, loadalch.hpp, loadligh.hpp,
// loadappa.hpp, loadlock.hpp, loadprob.hpp, loadrepa.hpp), the CONT record with its NPCO lines (loadcont.cpp
// reads "NPCO", not CNTO), the fields cellref.cpp reads for a reference of a cell, and the contents of a
// container rolled by the leveled item rule of Data/MwLeveled.h with the seed of the reference
// (Data/MwItems.h). The expected numbers are what tools/tes3tool/items.py produced.

// A 64 bit number of the fixture: it is kept as a decimal string, because a JSON number would lose its low
// bits on the way through a double.
static uint64 MwItemsFixtureUint64(const FString& Text)
{
	return FCString::Strtoui64(*Text, nullptr, 10);
}

static FString MwItemsFixtureText(uint64 Value)
{
	return FString::Printf(TEXT("%llu"), Value);
}

// The int32 flags of a record against the flags_named dict of items.py: the value and the named bits. The
// dict is empty when the record has no data subrecord at all, which is the same as no flags.
static void MwItemsTestFlags(FAutomationTestBase& Test, const FString& Case, const TSharedPtr<FJsonObject>& Exp,
							 uint32 Got, TConstArrayView<TPair<FString, uint32>> Bits)
{
	const TSharedPtr<FJsonValue> Value = Exp->TryGetField(TEXT("value"));
	if (!Value.IsValid())
	{
		Test.TestEqual(Case + TEXT(" no flags"), Got, 0u);
		return;
	}
	Test.TestEqual(Case + TEXT(" flag value"), Got, static_cast<uint32>(Value->AsNumber()));
	for (const TPair<FString, uint32>& Bit : Bits)
	{
		Test.TestEqual(Case + FString(TEXT(" flag ")) + Bit.Key, (Got & Bit.Value) != 0, Exp->GetBoolField(Bit.Key));
	}
}

// The effects of an INGR (three numbers per effect) or of an ALCH (the eight of ESM::ENAMstruct).
static void MwItemsTestEffects(FAutomationTestBase& Test, const FString& Case,
							   const TArray<TSharedPtr<FJsonValue>>* ExpEffects,
							   const TArray<FMwEsmEffect>& Got)
{
	if (!Test.TestTrue(Case + TEXT(" effects"), ExpEffects != nullptr))
	{
		return;
	}
	Test.TestEqual(Case + TEXT(" effect count"), Got.Num(), ExpEffects->Num());
	for (int32 I = 0; I < ExpEffects->Num() && I < Got.Num(); ++I)
	{
		const TSharedPtr<FJsonObject> Exp = (*ExpEffects)[I]->AsObject();
		if (!Test.TestTrue(Case + TEXT(" effect object"), Exp.IsValid()))
		{
			continue;
		}
		const FString EffectCase = Case + FString::Printf(TEXT(" effect %d"), I);
		Test.TestEqual(EffectCase + TEXT(" effect"), Got[I].Effect, static_cast<int32>(Exp->GetNumberField(TEXT("effect"))));
		Test.TestEqual(EffectCase + TEXT(" skill"), Got[I].Skill, static_cast<int32>(Exp->GetNumberField(TEXT("skill"))));
		Test.TestEqual(EffectCase + TEXT(" attribute"), Got[I].Attribute,
				  static_cast<int32>(Exp->GetNumberField(TEXT("attribute"))));
		// An INGR effect carries no range, area, duration or magnitude: the record leaves them at 0.
		const TSharedPtr<FJsonValue> Range = Exp->TryGetField(TEXT("range"));
		Test.TestEqual(EffectCase + TEXT(" range"), Got[I].Range,
				  Range.IsValid() ? static_cast<int32>(Range->AsNumber()) : 0);
		const TSharedPtr<FJsonValue> Area = Exp->TryGetField(TEXT("area"));
		Test.TestEqual(EffectCase + TEXT(" area"), Got[I].Area, Area.IsValid() ? static_cast<int32>(Area->AsNumber()) : 0);
		const TSharedPtr<FJsonValue> Duration = Exp->TryGetField(TEXT("duration"));
		Test.TestEqual(EffectCase + TEXT(" duration"), Got[I].Duration,
				  Duration.IsValid() ? static_cast<int32>(Duration->AsNumber()) : 0);
		const TSharedPtr<FJsonValue> Magnitude = Exp->TryGetField(TEXT("magnitude"));
		if (Magnitude.IsValid() && Magnitude->Type == EJson::Array)
		{
			const TArray<TSharedPtr<FJsonValue>>* Pair = nullptr;
			if (Magnitude->TryGetArray(Pair) && Pair != nullptr && Pair->Num() == 2)
			{
				Test.TestEqual(EffectCase + TEXT(" magnitude min"), Got[I].MagnitudeMin,
						  static_cast<int32>((*Pair)[0]->AsNumber()));
				Test.TestEqual(EffectCase + TEXT(" magnitude max"), Got[I].MagnitudeMax,
						  static_cast<int32>((*Pair)[1]->AsNumber()));
			}
		}
		else
		{
			Test.TestEqual(EffectCase + TEXT(" magnitude min"), Got[I].MagnitudeMin, 0);
			Test.TestEqual(EffectCase + TEXT(" magnitude max"), Got[I].MagnitudeMax, 0);
		}
	}
}

// The fields every item record has, and the ones of its own record type.
static void MwItemsTestItem(FAutomationTestBase& Test, const FString& Case, const TSharedPtr<FJsonObject>& Exp,
							const FMwEsmItem& Got)
{
	Test.TestEqual(Case + TEXT(" record"), Got.Record, Exp->GetStringField(TEXT("record")));
	Test.TestEqual(Case + TEXT(" kind"), Got.Kind, Exp->GetStringField(TEXT("kind")));
	Test.TestEqual(Case + TEXT(" id"), Got.Id, Exp->GetStringField(TEXT("id")));
	Test.TestEqual(Case + TEXT(" name"), Got.Name, Exp->GetStringField(TEXT("name")));
	Test.TestEqual(Case + TEXT(" model"), Got.Model, Exp->GetStringField(TEXT("model")));
	Test.TestEqual(Case + TEXT(" icon"), Got.Icon, Exp->GetStringField(TEXT("icon")));
	Test.TestEqual(Case + TEXT(" script"), Got.Script, Exp->GetStringField(TEXT("script")));
	Test.TestEqual(Case + TEXT(" weight"), Got.Weight, Exp->GetNumberField(TEXT("weight")));
	Test.TestEqual(Case + TEXT(" value"), Got.Value, Exp->GetNumberField(TEXT("value")));

	const FString Record = Exp->GetStringField(TEXT("record"));
	if (Record == TEXT("MISC"))
	{
		Test.TestEqual(Case + TEXT(" is key"), Got.IsKey, static_cast<int32>(Exp->GetNumberField(TEXT("is_key"))));
	}
	if (Record == TEXT("WEAP") || Record == TEXT("APPA"))
	{
		Test.TestEqual(Case + TEXT(" type"), Got.Type, static_cast<int32>(Exp->GetNumberField(TEXT("type"))));
		Test.TestEqual(Case + TEXT(" type name"), Got.TypeName, Exp->GetStringField(TEXT("type_name")));
	}
	if (Record == TEXT("WEAP"))
	{
		Test.TestEqual(Case + TEXT(" health"), Got.Health, static_cast<int32>(Exp->GetNumberField(TEXT("health"))));
		Test.TestEqual(Case + TEXT(" speed"), Got.Speed, Exp->GetNumberField(TEXT("speed")));
		Test.TestEqual(Case + TEXT(" reach"), Got.Reach, Exp->GetNumberField(TEXT("reach")));
		Test.TestEqual(Case + TEXT(" enchant"), Got.Enchant, Exp->GetStringField(TEXT("enchant")));
		Test.TestEqual(Case + TEXT(" enchant points"), Got.EnchantPoints,
				  static_cast<int32>(Exp->GetNumberField(TEXT("enchant_points"))));
		const TSharedPtr<FJsonObject> Damage = Exp->GetObjectField(TEXT("damage"));
		const TArray<TSharedPtr<FJsonValue>>* Chop = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* Slash = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* Thrust = nullptr;
		if (Test.TestTrue(Case + TEXT(" damage pairs"), Damage->TryGetArrayField(TEXT("chop"), Chop)
											&& Chop != nullptr && Chop->Num() == 2
											&& Damage->TryGetArrayField(TEXT("slash"), Slash) && Slash != nullptr
											&& Slash->Num() == 2
											&& Damage->TryGetArrayField(TEXT("thrust"), Thrust) && Thrust != nullptr
											&& Thrust->Num() == 2))
		{
			Test.TestEqual(Case + TEXT(" chop min"), Got.ChopMin, static_cast<int32>((*Chop)[0]->AsNumber()));
			Test.TestEqual(Case + TEXT(" chop max"), Got.ChopMax, static_cast<int32>((*Chop)[1]->AsNumber()));
			Test.TestEqual(Case + TEXT(" slash min"), Got.SlashMin, static_cast<int32>((*Slash)[0]->AsNumber()));
			Test.TestEqual(Case + TEXT(" slash max"), Got.SlashMax, static_cast<int32>((*Slash)[1]->AsNumber()));
			Test.TestEqual(Case + TEXT(" thrust min"), Got.ThrustMin, static_cast<int32>((*Thrust)[0]->AsNumber()));
			Test.TestEqual(Case + TEXT(" thrust max"), Got.ThrustMax, static_cast<int32>((*Thrust)[1]->AsNumber()));
		}
		const TPair<FString, uint32> WeaponBits[] = {
			{ TEXT("magical"), 0x01 },
			{ TEXT("silver"), 0x02 },
		};
		MwItemsTestFlags(Test, Case, Exp->GetObjectField(TEXT("flags")), Got.Flags, WeaponBits);
	}
	if (Record == TEXT("BOOK"))
	{
		Test.TestEqual(Case + TEXT(" is scroll"), Got.IsScroll, static_cast<int32>(Exp->GetNumberField(TEXT("is_scroll"))));
		Test.TestEqual(Case + TEXT(" skill"), Got.Skill, static_cast<int32>(Exp->GetNumberField(TEXT("skill"))));
		Test.TestEqual(Case + TEXT(" skill name"), Got.SkillName, Exp->GetStringField(TEXT("skill_name")));
		Test.TestEqual(Case + TEXT(" text"), Got.Text, Exp->GetStringField(TEXT("text")));
		Test.TestEqual(Case + TEXT(" enchant"), Got.Enchant, Exp->GetStringField(TEXT("enchant")));
		Test.TestEqual(Case + TEXT(" enchant points"), Got.EnchantPoints,
				  static_cast<int32>(Exp->GetNumberField(TEXT("enchant_points"))));
	}
	if (Record == TEXT("INGR"))
	{
		const TArray<TSharedPtr<FJsonValue>>* Effects = nullptr;
		const TArray<TSharedPtr<FJsonValue>>* Fixed = nullptr;
		Exp->TryGetArrayField(TEXT("effects"), Effects);
		Exp->TryGetArrayField(TEXT("fixed"), Fixed);
		MwItemsTestEffects(Test, Case + FString(TEXT(" raw")), Effects, Got.Effects);
		MwItemsTestEffects(Test, Case + FString(TEXT(" fixed")), Fixed, Got.Fixed);
	}
	if (Record == TEXT("ALCH"))
	{
		Test.TestEqual(Case + TEXT(" auto calc"), Got.AutoCalc, static_cast<int32>(Exp->GetNumberField(TEXT("auto_calc"))));
		const TArray<TSharedPtr<FJsonValue>>* Effects = nullptr;
		Exp->TryGetArrayField(TEXT("effects"), Effects);
		MwItemsTestEffects(Test, Case, Effects, Got.Effects);
	}
	if (Record == TEXT("LIGH"))
	{
		Test.TestEqual(Case + TEXT(" time"), Got.Time, static_cast<int32>(Exp->GetNumberField(TEXT("time"))));
		Test.TestEqual(Case + TEXT(" radius"), Got.Radius, static_cast<int32>(Exp->GetNumberField(TEXT("radius"))));
		Test.TestEqual(Case + TEXT(" carryable"), Got.bCarryable, Exp->GetBoolField(TEXT("carryable")));
		Test.TestEqual(Case + TEXT(" sound"), Got.Sound, Exp->GetStringField(TEXT("sound")));
		const TArray<TSharedPtr<FJsonValue>>* Color = nullptr;
		if (Test.TestTrue(Case + TEXT(" color"), Exp->TryGetArrayField(TEXT("color"), Color) && Color != nullptr
										&& Color->Num() == 3))
		{
			Test.TestEqual(Case + TEXT(" color r"), Got.Color.X, static_cast<int32>((*Color)[0]->AsNumber()));
			Test.TestEqual(Case + TEXT(" color g"), Got.Color.Y, static_cast<int32>((*Color)[1]->AsNumber()));
			Test.TestEqual(Case + TEXT(" color b"), Got.Color.Z, static_cast<int32>((*Color)[2]->AsNumber()));
		}
		const TPair<FString, uint32> LightBits[] = {
			{ TEXT("dynamic"), 0x001 },
			{ TEXT("carry"), 0x002 },
			{ TEXT("negative"), 0x004 },
			{ TEXT("flicker"), 0x008 },
			{ TEXT("fire"), 0x010 },
			{ TEXT("off_by_default"), 0x020 },
			{ TEXT("flicker_slow"), 0x040 },
			{ TEXT("pulse"), 0x080 },
			{ TEXT("pulse_slow"), 0x100 },
		};
		MwItemsTestFlags(Test, Case, Exp->GetObjectField(TEXT("flags")), Got.Flags, LightBits);
	}
	if (Record == TEXT("APPA") || Record == TEXT("LOCK") || Record == TEXT("PROB") || Record == TEXT("REPA"))
	{
		Test.TestEqual(Case + TEXT(" quality"), Got.Quality, Exp->GetNumberField(TEXT("quality")));
	}
	if (Record == TEXT("LOCK") || Record == TEXT("PROB") || Record == TEXT("REPA"))
	{
		Test.TestEqual(Case + TEXT(" uses"), Got.Uses, static_cast<int32>(Exp->GetNumberField(TEXT("uses"))));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwItemsTest, "MorrowindUE.Data.Items", MW_TEST_FLAGS)

bool FMwItemsTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("items.json"));
	if (!TestNotNull(TEXT("items.json"), Json.Get()))
	{
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* ItemValues = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* ClothingValues = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* ArmorValues = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* ListValues = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* ContainerValues = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* CellValues = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* ContentValues = nullptr;
	if (!Json->TryGetArrayField(TEXT("items"), ItemValues)
		|| !Json->TryGetArrayField(TEXT("clothing"), ClothingValues)
		|| !Json->TryGetArrayField(TEXT("armor"), ArmorValues)
		|| !Json->TryGetArrayField(TEXT("lists"), ListValues)
		|| !Json->TryGetArrayField(TEXT("containers"), ContainerValues)
		|| !Json->TryGetArrayField(TEXT("cells"), CellValues)
		|| !Json->TryGetArrayField(TEXT("contents"), ContentValues))
	{
		TestTrue(TEXT("items.json has items, clothing, armor, lists, containers, cells and contents"), false);
		return false;
	}

	// The type names of the records: the same tables items.py keeps (WEAPON_TYPES, APPARATUS_TYPES and
	// SKILL_NAMES of loadweap.hpp, loadappa.hpp and loadskil.hpp).
	const TSharedPtr<FJsonObject> Names = Json->GetObjectField(TEXT("names"));
	const TSharedPtr<FJsonObject> WeaponTypes = Names->GetObjectField(TEXT("weapon_types"));
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : WeaponTypes->Values)
	{
		const int32 Type = FCString::Atoi(*Pair.Key);
		TestEqual(FString::Printf(TEXT("weapon type %d"), Type), MwEsmWeaponTypeName(Type), Pair.Value->AsString());
	}
	const TArray<TSharedPtr<FJsonValue>>* ApparatusTypes = nullptr;
	if (TestTrue(TEXT("apparatus types"), Names->TryGetArrayField(TEXT("apparatus_types"), ApparatusTypes)
									&& ApparatusTypes != nullptr))
	{
		for (int32 I = 0; I < ApparatusTypes->Num(); ++I)
		{
			TestEqual(FString::Printf(TEXT("apparatus type %d"), I), MwEsmApparatusTypeName(I),
					  (*ApparatusTypes)[I]->AsString());
		}
	}
	const TArray<TSharedPtr<FJsonValue>>* SkillNames = nullptr;
	if (TestTrue(TEXT("skill names"), Names->TryGetArrayField(TEXT("skills"), SkillNames)
									&& SkillNames != nullptr))
	{
		for (int32 I = 0; I < SkillNames->Num(); ++I)
		{
			TestEqual(FString::Printf(TEXT("skill %d"), I), MwEsmSkillName(I), (*SkillNames)[I]->AsString());
		}
		// A number out of range of the SkillEnum has no name, and neither has one below it.
		TestEqual(TEXT("no skill name for 27"), MwEsmSkillName(27), FString());
		TestEqual(TEXT("no skill name for -1"), MwEsmSkillName(-1), FString());
	}

	// The content the container contents resolve against: the item records of the fixture land in Objects, the
	// LEVI lists in LeveledItems and the CONT records in Containers, as MwLoadContent puts them there.
	FMwContent Content;
	for (const TSharedPtr<FJsonValue>& Value : *ItemValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("item case"), Exp.Get()))
		{
			continue;
		}
		FMwEsmRecord Rec;
		Rec.Type = Exp->GetStringField(TEXT("record"));
		Rec.Data = MwTest::HexToBytes(Exp->GetStringField(TEXT("hex")));
		FMwEsmItem Got;
		if (!TestTrue(Rec.Type + TEXT(" is an item record"), MwEsmItemOf(Rec, Got)))
		{
			continue;
		}
		MwItemsTestItem(*this, FString::Printf(TEXT("item %s"), *Exp->GetStringField(TEXT("id"))), Exp, Got);
		FMwContentObject Obj;
		Obj.Type = Rec.Type;
		Obj.Model = Got.Model;
		// A LIGH record without the Carry flag is one of the lamps of a cell, not an item (loadligh.hpp), and
		// the leveled rule of items.py does not know it either.
		if (Rec.Type == TEXT("LIGH") && !Got.bCarryable)
		{
			Content.LightsStatic.Add(Got.Id.ToLower(), Got);
		}
		else
		{
			Content.Objects.Add(Got.Id.ToLower(), Obj);
			Content.Items.Add(Got.Id.ToLower(), Got);
		}
	}
	// A record that is not one of the ten is no item: what items.py parse_item raises ItemError for.
	{
		FMwEsmRecord Rec;
		Rec.Type = TEXT("STAT");
		FMwEsmItem Got;
		TestFalse(TEXT("a STAT record is no item"), MwEsmItemOf(Rec, Got));
		TestFalse(TEXT("STAT is no item record type"), MwEsmIsItemRecordType(TEXT("STAT")));
		TestTrue(TEXT("MISC is an item record type"), MwEsmIsItemRecordType(TEXT("MISC")));
		TestTrue(TEXT("REPA is an item record type"), MwEsmIsItemRecordType(TEXT("REPA")));
	}

	// The CLOT and the ARMO record of the fixture: items.py reuses the parse of equipment.py for those two, so
	// the inventory of a container and the dressing rule of an NPC read one record.
	for (const TSharedPtr<FJsonValue>& Value : *ClothingValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("clothing case"), Exp.Get()))
		{
			continue;
		}
		FMwEsmRecord Rec;
		Rec.Type = TEXT("CLOT");
		Rec.Data = MwTest::HexToBytes(Exp->GetStringField(TEXT("hex")));
		const FMwEsmWearable Got = MwEsmClothingOf(Rec);
		const FString Case = FString::Printf(TEXT("clothing %s"), *Exp->GetStringField(TEXT("id")));
		TestEqual(Case + TEXT(" kind"), Got.bArmor, false);
		TestEqual(Case + TEXT(" weight"), Got.Weight, Exp->GetNumberField(TEXT("weight")));
		TestEqual(Case + TEXT(" value"), Got.Value, Exp->GetNumberField(TEXT("value")));
		FMwContentObject Obj;
		Obj.Type = TEXT("CLOT");
		Content.Objects.Add(Got.Id.ToLower(), Obj);
		Content.Wearables.Add(Got.Id.ToLower(), Got);
	}
	for (const TSharedPtr<FJsonValue>& Value : *ArmorValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("armor case"), Exp.Get()))
		{
			continue;
		}
		FMwEsmRecord Rec;
		Rec.Type = TEXT("ARMO");
		Rec.Data = MwTest::HexToBytes(Exp->GetStringField(TEXT("hex")));
		const FMwEsmWearable Got = MwEsmArmorOf(Rec);
		const FString Case = FString::Printf(TEXT("armor %s"), *Exp->GetStringField(TEXT("id")));
		TestEqual(Case + TEXT(" kind"), Got.bArmor, true);
		TestEqual(Case + TEXT(" weight"), Got.Weight, Exp->GetNumberField(TEXT("weight")));
		TestEqual(Case + TEXT(" value"), Got.Value, Exp->GetNumberField(TEXT("value")));
		FMwContentObject Obj;
		Obj.Type = TEXT("ARMO");
		Content.Objects.Add(Got.Id.ToLower(), Obj);
		Content.Wearables.Add(Got.Id.ToLower(), Got);
	}

	// The LEVI lists a container line can name.
	for (const TSharedPtr<FJsonValue>& Value : *ListValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("list case"), Exp.Get()))
		{
			continue;
		}
		FMwEsmRecord Rec;
		Rec.Type = TEXT("LEVI");
		Rec.Data = MwTest::HexToBytes(Exp->GetStringField(TEXT("hex")));
		const FMwEsmLeveledItem Got = MwEsmLeveledItemOf(Rec);
		const FString Case = FString::Printf(TEXT("list %s"), *Exp->GetStringField(TEXT("id")));
		TestEqual(Case + TEXT(" id"), Got.Id, Exp->GetStringField(TEXT("id")));
		TestEqual(Case + TEXT(" flags"), static_cast<int32>(Got.Flags),
				  static_cast<int32>(Exp->GetNumberField(TEXT("flags"))));
		TestEqual(Case + TEXT(" chance none"), Got.ChanceNone,
				  static_cast<int32>(Exp->GetNumberField(TEXT("chance_none"))));
		const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
		if (TestTrue(Case + TEXT(" entries"), Exp->TryGetArrayField(TEXT("entries"), Entries)
										&& Entries != nullptr))
		{
			TestEqual(Case + TEXT(" entry count"), Got.Entries.Num(), Entries->Num());
			for (int32 I = 0; I < Entries->Num() && I < Got.Entries.Num(); ++I)
			{
				const TSharedPtr<FJsonObject> ExpEntry = (*Entries)[I]->AsObject();
				if (!TestTrue(Case + TEXT(" entry object"), ExpEntry.IsValid()))
				{
					continue;
				}
				const FString EntryCase = FString::Printf(TEXT("%s entry %d"), *Case, I);
				TestEqual(EntryCase + TEXT(" id"), Got.Entries[I].Id, ExpEntry->GetStringField(TEXT("id")));
				TestEqual(EntryCase + TEXT(" level"), Got.Entries[I].Level,
						  static_cast<int32>(ExpEntry->GetNumberField(TEXT("level"))));
			}
		}
		Content.LeveledItems.Add(Got.Id.ToLower(), Got);
	}

	// The CONT records: the CNDT capacity, the FLAG bits of loadcont.hpp and the NPCO lines.
	for (const TSharedPtr<FJsonValue>& Value : *ContainerValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("container case"), Exp.Get()))
		{
			continue;
		}
		FMwEsmRecord Rec;
		Rec.Type = TEXT("CONT");
		Rec.Data = MwTest::HexToBytes(Exp->GetStringField(TEXT("hex")));
		const FMwEsmContainer Got = MwEsmContainerOf(Rec);
		const FString Case = FString::Printf(TEXT("container %s"), *Exp->GetStringField(TEXT("id")));
		TestEqual(Case + TEXT(" id"), Got.Id, Exp->GetStringField(TEXT("id")));
		TestEqual(Case + TEXT(" name"), Got.Name, Exp->GetStringField(TEXT("name")));
		TestEqual(Case + TEXT(" model"), Got.Model, Exp->GetStringField(TEXT("model")));
		TestEqual(Case + TEXT(" script"), Got.Script, Exp->GetStringField(TEXT("script")));
		TestEqual(Case + TEXT(" capacity"), Got.Capacity, Exp->GetNumberField(TEXT("capacity")));
		TestEqual(Case + TEXT(" organic"), Got.bOrganic, Exp->GetBoolField(TEXT("organic")));
		TestEqual(Case + TEXT(" respawns"), Got.bRespawns, Exp->GetBoolField(TEXT("respawns")));
		const TPair<FString, uint32> ContainerBits[] = {
			{ TEXT("organic"), 0x01 },
			{ TEXT("respawns"), 0x02 },
			{ TEXT("unknown"), 0x08 },
		};
		MwItemsTestFlags(*this, Case, Exp->GetObjectField(TEXT("flags")), Got.Flags, ContainerBits);
		const TArray<TSharedPtr<FJsonValue>>* Lines = nullptr;
		if (TestTrue(Case + TEXT(" contents"), Exp->TryGetArrayField(TEXT("contents"), Lines)
										&& Lines != nullptr))
		{
			TestEqual(Case + TEXT(" line count"), Got.Contents.Num(), Lines->Num());
			for (int32 I = 0; I < Lines->Num() && I < Got.Contents.Num(); ++I)
			{
				const TSharedPtr<FJsonObject> ExpLine = (*Lines)[I]->AsObject();
				if (!TestTrue(Case + TEXT(" line object"), ExpLine.IsValid()))
				{
					continue;
				}
				const FString LineCase = FString::Printf(TEXT("%s line %d"), *Case, I);
				TestEqual(LineCase + TEXT(" id"), Got.Contents[I].Id, ExpLine->GetStringField(TEXT("id")));
				TestEqual(LineCase + TEXT(" count"), Got.Contents[I].Count,
						  static_cast<int32>(ExpLine->GetNumberField(TEXT("count"))));
			}
		}
		Content.Containers.Add(Got.Id.ToLower(), Got);
	}

	// The references of the two cells: every field cellref.cpp reads. MwEsmCellRefsOf keeps a deleted
	// reference and one with no base id, which items.py drops, so the expected references are looked up by
	// their number and the two extra ones are checked where they are.
	for (const TSharedPtr<FJsonValue>& Value : *CellValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("cell case"), Exp.Get()))
		{
			continue;
		}
		FMwEsmRecord Rec;
		Rec.Type = TEXT("CELL");
		Rec.Data = MwTest::HexToBytes(Exp->GetStringField(TEXT("hex")));
		const TArray<FMwEsmRef> Got = MwEsmCellRefsOf(Rec);
		const FString CellName = Exp->GetStringField(TEXT("name"));
		const TArray<TSharedPtr<FJsonValue>>* ExpRefs = nullptr;
		if (!TestTrue(FString::Printf(TEXT("cell %s refs"), *CellName),
					  Exp->TryGetArrayField(TEXT("refs"), ExpRefs) && ExpRefs != nullptr))
		{
			continue;
		}
		for (const TSharedPtr<FJsonValue>& RefValue : *ExpRefs)
		{
			const TSharedPtr<FJsonObject> ExpRef = RefValue->AsObject();
			if (!TestTrue(TEXT("ref object"), ExpRef.IsValid()))
			{
				continue;
			}
			const uint32 RefNum = static_cast<uint32>(ExpRef->GetNumberField(TEXT("refnum")));
			const FString Case = FString::Printf(TEXT("cell %s ref %u"), *CellName, RefNum);
			const FMwEsmRef* Found = Got.FindByPredicate([RefNum](const FMwEsmRef& R) { return R.Frmr == RefNum; });
			if (!TestTrue(Case + TEXT(" parsed"), Found != nullptr))
			{
				continue;
			}
			TestEqual(Case + TEXT(" base id"), Found->BaseId, ExpRef->GetStringField(TEXT("base_id")));
			const TArray<TSharedPtr<FJsonValue>>* Pos = nullptr;
			const TArray<TSharedPtr<FJsonValue>>* Rot = nullptr;
			if (ExpRef->TryGetArrayField(TEXT("pos"), Pos) && Pos != nullptr && Pos->Num() == 3)
			{
				TestEqual(Case + TEXT(" pos x"), Found->Pos.X, (*Pos)[0]->AsNumber());
				TestEqual(Case + TEXT(" pos y"), Found->Pos.Y, (*Pos)[1]->AsNumber());
				TestEqual(Case + TEXT(" pos z"), Found->Pos.Z, (*Pos)[2]->AsNumber());
			}
			if (ExpRef->TryGetArrayField(TEXT("rot"), Rot) && Rot != nullptr && Rot->Num() == 3)
			{
				TestEqual(Case + TEXT(" rot x"), Found->Rot.X, (*Rot)[0]->AsNumber());
				TestEqual(Case + TEXT(" rot y"), Found->Rot.Y, (*Rot)[1]->AsNumber());
				TestEqual(Case + TEXT(" rot z"), Found->Rot.Z, (*Rot)[2]->AsNumber());
			}
			// items.py keeps the clamped scale in "scale" and the number of the file in "scale_stored"; the
			// C++ struct keeps the number of the file in Scale, which is what the scene code places with, and
			// the clamped one in ScaleClamped.
			TestEqual(Case + TEXT(" scale clamped"), Found->ScaleClamped, ExpRef->GetNumberField(TEXT("scale")));
			const TSharedPtr<FJsonValue> Stored = ExpRef->TryGetField(TEXT("scale_stored"));
			if (Stored.IsValid())
			{
				TestEqual(Case + TEXT(" scale stored"), Found->Scale, Stored->AsNumber());
			}
			else
			{
				TestEqual(Case + TEXT(" scale of a reference without XSCL"), Found->Scale, 1.0);
			}
			TestEqual(Case + TEXT(" owner"), Found->Owner, ExpRef->GetStringField(TEXT("owner")));
			TestEqual(Case + TEXT(" global"), Found->GlobalVariable, ExpRef->GetStringField(TEXT("global_variable")));
			TestEqual(Case + TEXT(" soul"), Found->Soul, ExpRef->GetStringField(TEXT("soul")));
			TestEqual(Case + TEXT(" faction"), Found->Faction, ExpRef->GetStringField(TEXT("faction")));
			TestEqual(Case + TEXT(" faction rank"), Found->FactionRank,
					  static_cast<int32>(ExpRef->GetNumberField(TEXT("faction_rank"))));
			const TSharedPtr<FJsonValue> Charge = ExpRef->TryGetField(TEXT("charge"));
			const bool bHasCharge = Charge.IsValid() && Charge->Type == EJson::Number;
			TestEqual(Case + TEXT(" charge set"), Found->Charge.IsSet(), bHasCharge);
			if (bHasCharge)
			{
				TestEqual(Case + TEXT(" charge"), Found->Charge.GetValue(), static_cast<int32>(Charge->AsNumber()));
			}
			const TSharedPtr<FJsonValue> EnchantCharge = ExpRef->TryGetField(TEXT("enchant_charge"));
			const bool bHasEnchantCharge = EnchantCharge.IsValid() && EnchantCharge->Type == EJson::Number;
			TestEqual(Case + TEXT(" enchant charge set"), Found->EnchantCharge.IsSet(), bHasEnchantCharge);
			if (bHasEnchantCharge)
			{
				TestEqual(Case + TEXT(" enchant charge"), Found->EnchantCharge.GetValue(),
						  EnchantCharge->AsNumber());
			}
			TestEqual(Case + TEXT(" gold value"), Found->GoldValue,
					  static_cast<int32>(ExpRef->GetNumberField(TEXT("gold_value"))));
			TestEqual(Case + TEXT(" lock level"), Found->LockLevel,
					  static_cast<int32>(ExpRef->GetNumberField(TEXT("lock_level"))));
			TestEqual(Case + TEXT(" key"), Found->Key, ExpRef->GetStringField(TEXT("key")));
			TestEqual(Case + TEXT(" trap"), Found->Trap, ExpRef->GetStringField(TEXT("trap")));
			TestEqual(Case + TEXT(" blocked"), Found->ReferenceBlocked,
					  static_cast<int32>(ExpRef->GetNumberField(TEXT("reference_blocked"))));
			TestEqual(Case + TEXT(" door cell"), Found->DoorCell, ExpRef->GetStringField(TEXT("dest_cell")));
			const TSharedPtr<FJsonValue> DoorValue = ExpRef->TryGetField(TEXT("door_dest"));
			TSharedPtr<FJsonObject> Door;
			// items.py writes door_dest for every reference: null when the reference is no door.
			if (DoorValue.IsValid() && DoorValue->Type == EJson::Object)
			{
				Door = DoorValue->AsObject();
			}
			TestEqual(Case + TEXT(" has door"), Found->bHasDoor, Door.IsValid());
			if (Door.IsValid())
			{
				const TArray<TSharedPtr<FJsonValue>>* DoorPos = nullptr;
				if (Door->TryGetArrayField(TEXT("pos"), DoorPos) && DoorPos != nullptr && DoorPos->Num() == 3)
				{
					TestEqual(Case + TEXT(" door pos x"), Found->DoorPos.X, (*DoorPos)[0]->AsNumber());
					TestEqual(Case + TEXT(" door pos y"), Found->DoorPos.Y, (*DoorPos)[1]->AsNumber());
					TestEqual(Case + TEXT(" door pos z"), Found->DoorPos.Z, (*DoorPos)[2]->AsNumber());
				}
			}
		}
		// The two references items.py drops: the parse of the cell keeps them and says which one is which.
		int32 DeletedCount = 0;
		int32 EmptyCount = 0;
		for (const FMwEsmRef& Ref : Got)
		{
			if (Ref.bDeleted)
			{
				++DeletedCount;
			}
			if (Ref.BaseId.IsEmpty())
			{
				++EmptyCount;
			}
		}
		TestEqual(FString::Printf(TEXT("cell %s deleted references"), *CellName), DeletedCount,
				  CellName == TEXT("Seyda Neen") ? 1 : 0);
		TestEqual(FString::Printf(TEXT("cell %s references with no base id"), *CellName), EmptyCount,
				  CellName == TEXT("Seyda Neen") ? 1 : 0);
	}

	// The contents of every container of the two cells: the NPCO lines of the CONT record through the leveled
	// item rule, with the generator of the reference (leveled.reference_seed of the key of the cell and the
	// number of the reference).
	MwLeveled::FItemStore Store;
	Store.Content = &Content;
	for (const TSharedPtr<FJsonValue>& Value : *ContentValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("contents case"), Exp.Get()))
		{
			continue;
		}
		const FString CellKey = Exp->GetStringField(TEXT("cell"));
		const uint32 RefNum = static_cast<uint32>(Exp->GetNumberField(TEXT("refnum")));
		const FString ContainerId = Exp->GetStringField(TEXT("container"));
		const FString Case = FString::Printf(TEXT("contents %s %u"), *CellKey, RefNum);
		const FMwEsmContainer* Container = Content.Containers.Find(ContainerId.ToLower());
		if (!TestTrue(Case + TEXT(" container record"), Container != nullptr))
		{
			continue;
		}
		// The seed of the reference, and the store the rule resolves the lines against.
		TestEqual(Case + TEXT(" seed"), MwItemsFixtureText(MwItems::ContainerSeed(CellKey, RefNum)),
				  Exp->GetStringField(TEXT("seed")));
		const MwItems::FContents Got = MwItems::ResolveContainer(CellKey, RefNum, *Container, Store);
		TestEqual(Case + TEXT(" seed"), MwItemsFixtureText(Got.Seed), Exp->GetStringField(TEXT("seed")));
		TestEqual(Case + TEXT(" state"), MwItemsFixtureText(Got.State), Exp->GetStringField(TEXT("state")));
		const TArray<TSharedPtr<FJsonValue>>* ExpItems = nullptr;
		if (TestTrue(Case + TEXT(" items"), Exp->TryGetArrayField(TEXT("contents"), ExpItems)
										&& ExpItems != nullptr))
		{
			TestEqual(Case + TEXT(" item count"), Got.Items.Num(), ExpItems->Num());
			for (int32 I = 0; I < ExpItems->Num() && I < Got.Items.Num(); ++I)
			{
				const TSharedPtr<FJsonObject> ExpItem = (*ExpItems)[I]->AsObject();
				if (!TestTrue(Case + TEXT(" item object"), ExpItem.IsValid()))
				{
					continue;
				}
				const FString ItemCase = FString::Printf(TEXT("%s item %d"), *Case, I);
				TestEqual(ItemCase + TEXT(" id"), Got.Items[I].Id, ExpItem->GetStringField(TEXT("id")));
				TestEqual(ItemCase + TEXT(" count"), Got.Items[I].Count,
						  static_cast<int32>(ExpItem->GetNumberField(TEXT("count"))));
			}
		}
		const TArray<TSharedPtr<FJsonValue>>* ExpPicks = nullptr;
		if (TestTrue(Case + TEXT(" picks"), Exp->TryGetArrayField(TEXT("picks"), ExpPicks)
										&& ExpPicks != nullptr))
		{
			TestEqual(Case + TEXT(" roll count"), Got.Rolls.Num(), ExpPicks->Num());
			for (int32 I = 0; I < ExpPicks->Num() && I < Got.Rolls.Num(); ++I)
			{
				const TSharedPtr<FJsonObject> ExpPick = (*ExpPicks)[I]->AsObject();
				if (!TestTrue(Case + TEXT(" pick object"), ExpPick.IsValid()))
				{
					continue;
				}
				const FString PickCase = FString::Printf(TEXT("%s pick %d"), *Case, I);
				TestEqual(PickCase + TEXT(" id"), Got.Rolls[I].Id, ExpPick->GetStringField(TEXT("id")));
				TestEqual(PickCase + TEXT(" count"), Got.Rolls[I].Count,
						  static_cast<int32>(ExpPick->GetNumberField(TEXT("count"))));
				TestEqual(PickCase + TEXT(" kind"), MwLeveled::KindName(Got.Rolls[I].Kind),
						  ExpPick->GetStringField(TEXT("kind")));
				TestEqual(PickCase + TEXT(" why"), Got.Rolls[I].Why, ExpPick->GetStringField(TEXT("why")));
				TestEqual(PickCase + TEXT(" depth"), Got.Rolls[I].Depth,
						  static_cast<int32>(ExpPick->GetNumberField(TEXT("depth"))));
				TestEqual(PickCase + TEXT(" list"), Got.Rolls[I].List, ExpPick->GetStringField(TEXT("list")));
			}
		}
		TestEqual(Case + TEXT(" weight"), MwItems::WeightOf(Got, Content), Exp->GetNumberField(TEXT("weight")));

		// The same through the content: the CONT record looked up by the base id of the reference.
		MwItems::FContents ByBase;
		TestTrue(Case + TEXT(" resolved by base id"),
				 MwItems::ResolveContainerOf(CellKey, RefNum, ContainerId, Content, ByBase));
		TestEqual(Case + TEXT(" same item count by base id"), ByBase.Items.Num(), Got.Items.Num());
		TestFalse(Case + TEXT(" no such container"),
				  MwItems::ResolveContainerOf(CellKey, RefNum, TEXT("no_such_container"), Content, ByBase));
	}

	// The lamps of the fixture are not items: the content keeps them apart, the way items.py splits the LIGH
	// records of the load order.
	TestEqual(TEXT("carryable light is an item"), Content.Items.Contains(TEXT("ex_light_c_01")), true);
	TestEqual(TEXT("light with every flag is an item"), Content.Items.Contains(TEXT("ex_light_all_flags")), true);
	TestEqual(TEXT("lamp of the watch is no item"), Content.Items.Contains(TEXT("ex_lamp_of_the_watch")), false);
	TestEqual(TEXT("lamp of the watch is a lamp"), Content.LightsStatic.Contains(TEXT("ex_lamp_of_the_watch")), true);
	if (const FMwEsmItem* Lamp = Content.LightsStatic.Find(TEXT("ex_lamp_of_the_watch")))
	{
		TestEqual(TEXT("lamp radius"), Lamp->Radius, 512);
		TestEqual(TEXT("lamp is off by default"), Lamp->bOffByDefault, true);
	}
	// The leveled rule knows the items of the fixture and the lists of them.
	TestEqual(TEXT("store knows an item"), Store.KindOf(TEXT("ex_misc_wood_cup")), TEXT("item"));
	TestEqual(TEXT("store knows a list"), Store.KindOf(TEXT("ex_list_cups")), TEXT("LEVI"));
	TestEqual(TEXT("store knows no such record"), Store.KindOf(TEXT("ex_iron_arrow")), FString());

	return true;
}
