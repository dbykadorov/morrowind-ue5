#include "CoreMinimal.h"
#include "Data/MwContent.h"
#include "Data/MwEsmParse.h"
#include "Data/MwTooltip.h"
#include "Dom/JsonValue.h"
#include "Misc/AutomationTest.h"
#include "Tests/MwTestUtil.h"

// The lines of the look label and of the item tooltip over the synthetic records of
// tests/runtime_fixtures.py: the classes of vendor/OpenMW-src/mwclass as tools/tes3tool/tooltips.py reads them
// (misc with its gold, keys and soul gems, weapon with the type table of weapontype.hpp, armor with the
// Light/Medium/Heavy cut of getEquipmentSkill, clothing, book, ingredient, potion, light, apparatus, the three
// tools, container, door, activator, npc, creature and static), the helpers of tooltips.cpp, and the GMST
// records the #{sName} tokens resolve from. The expected lines are what tooltips.py produced.

// One expected value that may be absent: the classes answer for different extra fields.
static void MwTooltipTestOptionalNumber(FAutomationTestBase& Test, const FString& Case,
										const TSharedPtr<FJsonObject>& Exp, const TCHAR* Field, bool bHasGot,
										double Got)
{
	const TSharedPtr<FJsonValue> Value = Exp->TryGetField(Field);
	const bool bHasExp = Value.IsValid() && Value->Type == EJson::Number;
	Test.TestEqual(Case + FString::Printf(TEXT(" has %s"), Field), bHasGot, bHasExp);
	if (bHasExp && bHasGot)
	{
		Test.TestEqual(Case + FString::Printf(TEXT(" %s"), Field), Got, Value->AsNumber());
	}
}

static void MwTooltipTestOptionalString(FAutomationTestBase& Test, const FString& Case,
										const TSharedPtr<FJsonObject>& Exp, const TCHAR* Field,
										const FString& Got)
{
	const TSharedPtr<FJsonValue> Value = Exp->TryGetField(Field);
	const FString Expected = (Value.IsValid() && Value->Type == EJson::String) ? Value->AsString() : FString();
	Test.TestEqual(Case + FString::Printf(TEXT(" %s"), Field), Got, Expected);
}

static void MwTooltipTestLines(FAutomationTestBase& Test, const FString& Case,
							   const TSharedPtr<FJsonObject>& Exp, const TCHAR* Field,
							   const TArray<FString>& Got)
{
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (!Test.TestTrue(Case + FString::Printf(TEXT(" has %s"), Field), Exp->TryGetArrayField(Field, Values)))
	{
		return;
	}
	Test.TestEqual(Case + FString::Printf(TEXT(" %s count"), Field), Got.Num(), Values->Num());
	for (int32 I = 0; I < Values->Num() && I < Got.Num(); ++I)
	{
		Test.TestEqual(Case + FString::Printf(TEXT(" %s %d"), Field, I), Got[I], (*Values)[I]->AsString());
	}
}

static void MwTooltipTestEffectIds(FAutomationTestBase& Test, const FString& Case,
								   const TSharedPtr<FJsonObject>& Exp, const TArray<int32>& Got)
{
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (!Test.TestTrue(Case + TEXT(" has effect_ids"), Exp->TryGetArrayField(TEXT("effect_ids"), Values)))
	{
		return;
	}
	Test.TestEqual(Case + TEXT(" effect_ids count"), Got.Num(), Values->Num());
	for (int32 I = 0; I < Values->Num() && I < Got.Num(); ++I)
	{
		Test.TestEqual(Case + FString::Printf(TEXT(" effect_ids %d"), I), Got[I],
				   static_cast<int32>((*Values)[I]->AsNumber()));
	}
}

// The record of a case: the hex of the fixture through the reader of the record type, then the fields a
// tooltip reads.
static bool MwTooltipRecordFromHex(const FString& Type, const TArray<uint8>& Bytes, MwTooltip::FRecord& Out)
{
	FMwEsmRecord Rec;
	Rec.Type = Type;
	Rec.Data = Bytes;
	if (MwEsmIsItemRecordType(Type))
	{
		FMwEsmItem Item;
		if (!MwEsmItemOf(Rec, Item))
		{
			return false;
		}
		Out = MwTooltip::RecordOf(Item);
		return true;
	}
	if (Type == TEXT("CLOT"))
	{
		Out = MwTooltip::RecordOf(MwEsmClothingOf(Rec));
		return true;
	}
	if (Type == TEXT("ARMO"))
	{
		Out = MwTooltip::RecordOf(MwEsmArmorOf(Rec));
		return true;
	}
	if (Type == TEXT("CONT"))
	{
		Out = MwTooltip::RecordOf(MwEsmContainerOf(Rec));
		return true;
	}
	if (Type == TEXT("DOOR") || Type == TEXT("ACTI") || Type == TEXT("STAT"))
	{
		FMwEsmNamed Named;
		if (!MwEsmNamedOf(Rec, Named))
		{
			return false;
		}
		Out = MwTooltip::RecordOf(Named);
		return true;
	}
	if (Type == TEXT("NPC_"))
	{
		Out = MwTooltip::RecordOf(MwEsmNpcOf(Rec));
		return true;
	}
	if (Type == TEXT("CREA"))
	{
		Out = MwTooltip::RecordOf(MwEsmCreatureOf(Rec));
		return true;
	}
	return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwTooltipTest, "MorrowindUE.Data.Tooltips", MW_TEST_FLAGS)

bool FMwTooltipTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("tooltips.json"));
	if (!TestNotNull(TEXT("tooltips.json"), Json.Get()))
	{
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* GmstValues = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* RecordValues = nullptr;
	const TArray<TSharedPtr<FJsonValue>>* CaseValues = nullptr;
	if (!Json->TryGetArrayField(TEXT("gmsts"), GmstValues) || !Json->TryGetArrayField(TEXT("records"), RecordValues)
		|| !Json->TryGetArrayField(TEXT("cases"), CaseValues))
	{
		TestTrue(TEXT("tooltips.json has gmsts, records and cases"), false);
		return false;
	}

	// The GMST records: the name, the kind of the value and the value itself, with a later record of the same
	// name replacing an earlier one the way MwLoadContent merges the files of the load order.
	FMwContent Content;
	for (const TSharedPtr<FJsonValue>& Value : *GmstValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("gmst case"), Exp.Get()))
		{
			continue;
		}
		FMwEsmRecord Rec;
		Rec.Type = TEXT("GMST");
		Rec.Data = MwTest::HexToBytes(Exp->GetStringField(TEXT("hex")));
		const FMwEsmGmst Got = MwEsmGmstOf(Rec);
		if (!TestTrue(FString::Printf(TEXT("gmst %s has a name"), *Got.Name), !Got.Name.IsEmpty()))
		{
			continue;
		}
		Content.Gmsts.Add(Got.Name.ToLower(), Got);
	}
	if (const FMwEsmGmst* Weight = Content.Gmsts.Find(TEXT("sweight")))
	{
		TestEqual(TEXT("sWeight is a string"), Weight->Type, TEXT('s'));
		TestEqual(TEXT("sWeight"), Weight->Text, FString(TEXT("Weight")));
	}
	else
	{
		TestTrue(TEXT("sWeight"), false);
	}
	if (const FMwEsmGmst* Skill = Content.Gmsts.Find(TEXT("ibasearmorskill")))
	{
		TestEqual(TEXT("iBaseArmorSkill is an int"), Skill->Type, TEXT('i'));
		TestEqual(TEXT("iBaseArmorSkill"), Skill->Number, 30.0);
	}
	else
	{
		TestTrue(TEXT("iBaseArmorSkill"), false);
	}
	if (const FMwEsmGmst* Mod = Content.Gmsts.Find(TEXT("flightmaxmod")))
	{
		TestEqual(TEXT("fLightMaxMod is a float"), Mod->Type, TEXT('f'));
		TestEqual(TEXT("fLightMaxMod"), Mod->Number, 0.6, 1.0e-6);
	}
	else
	{
		TestTrue(TEXT("fLightMaxMod"), false);
	}
	// The fixture writes sUnlocked twice: the later record is the one the store answers with.
	TestEqual(TEXT("the later GMST wins"), Content.GmstText(TEXT("sUnlocked")), FString(TEXT("Unlocked")));
	// A name the store does not have: the default of GmstText and the number of GmstNumber.
	TestEqual(TEXT("no such GMST"), Content.GmstText(TEXT("sNoSuchThing"), TEXT("none")), FString(TEXT("none")));
	TestEqual(TEXT("no such number"), Content.GmstNumber(TEXT("iNoSuchThing"), 7.0), 7.0);
	// The #{name} replacement of MyGUI, case-insensitive, and a token the store does not have left standing.
	TestEqual(TEXT("resolve"), MwTooltip::Resolve(TEXT("\n#{sWeight}: 1 #{sVALUE}"), Content),
			  FString(TEXT("\nWeight: 1 Value")));
	TestEqual(TEXT("resolve keeps a name it does not have"),
			  MwTooltip::Resolve(TEXT(" #{sfeet}"), Content), FString(TEXT(" #{sfeet}")));
	const TArray<FString> Missing = MwTooltip::MissingGmsts(TEXT("#{sfeet} #{sWeight} #{sfeet}"), Content);
	TestEqual(TEXT("missing count"), Missing.Num(), 1);
	if (Missing.Num() > 0)
	{
		TestEqual(TEXT("missing name"), Missing[0], FString(TEXT("sfeet")));
	}

	// The records of the fixture, in the maps of the content: the tooltip looks a CREA record up for the soul
	// of a gem and an ENCH record for the line and the bar of an item.
	for (const TSharedPtr<FJsonValue>& Value : *RecordValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("record case"), Exp.Get()))
		{
			continue;
		}
		const FString Type = Exp->GetStringField(TEXT("record"));
		FMwEsmRecord Rec;
		Rec.Type = Type;
		Rec.Data = MwTest::HexToBytes(Exp->GetStringField(TEXT("hex")));
		if (Type == TEXT("ENCH"))
		{
			const FMwEsmEnchantment Enchant = MwEsmEnchantmentOf(Rec);
			Content.Enchantments.Add(Enchant.Id.ToLower(), Enchant);
			continue;
		}
		if (Type == TEXT("CREA"))
		{
			const FMwEsmCreature Creature = MwEsmCreatureOf(Rec);
			Content.Creatures.Add(Creature.Id.ToLower(), Creature);
			continue;
		}
		if (Type == TEXT("NPC_"))
		{
			const FMwEsmNpc Npc = MwEsmNpcOf(Rec);
			Content.Npcs.Add(Npc.Id.ToLower(), Npc);
			continue;
		}
		MwTooltip::FRecord Record;
		if (!MwTooltipRecordFromHex(Type, Rec.Data, Record))
		{
			TestTrue(FString::Printf(TEXT("the tooltip reads a %s record"), *Type), false);
			continue;
		}
		if (MwEsmIsItemRecordType(Type))
		{
			FMwEsmItem Item;
			MwEsmItemOf(Rec, Item);
			if (Type == TEXT("LIGH") && !Item.bCarryable)
			{
				Content.LightsStatic.Add(Item.Id.ToLower(), Item);
			}
			else
			{
				Content.Items.Add(Item.Id.ToLower(), Item);
			}
		}
		else if (Type == TEXT("CLOT") || Type == TEXT("ARMO"))
		{
			const FMwEsmWearable Wearable = (Type == TEXT("CLOT")) ? MwEsmClothingOf(Rec) : MwEsmArmorOf(Rec);
			Content.Wearables.Add(Wearable.Id.ToLower(), Wearable);
		}
		else if (Type == TEXT("CONT"))
		{
			const FMwEsmContainer Container = MwEsmContainerOf(Rec);
			Content.Containers.Add(Container.Id.ToLower(), Container);
		}
		else
		{
			FMwEsmNamed Named;
			MwEsmNamedOf(Rec, Named);
			Content.Named.Add(Named.Id.ToLower(), Named);
		}
	}
	TestEqual(TEXT("the soul creature is known"), Content.Creatures.Contains(TEXT("ex_crea_rat")), true);
	if (const FMwEsmCreature* Rat = Content.Creatures.Find(TEXT("ex_crea_rat")))
	{
		TestEqual(TEXT("the soul value of the rat"), Rat->Soul, 500);
	}
	TestEqual(TEXT("the enchantment is known"), Content.Enchantments.Contains(TEXT("ex_en_fire")), true);
	if (const FMwEsmEnchantment* Enchant = Content.Enchantments.Find(TEXT("ex_en_fire")))
	{
		TestEqual(TEXT("the enchantment type"), Enchant->Type, 1);
		TestEqual(TEXT("the enchantment charge"), Enchant->Charge, 100);
		TestEqual(TEXT("the enchantment type name"), Enchant->TypeName, FString(TEXT("WhenStrikes")));
	}
	TestEqual(TEXT("a door is known by its name"), Content.Named.Contains(TEXT("ex_door_office")), true);
	TestEqual(TEXT("a static is known"), Content.Named.Contains(TEXT("ex_vase_01")), true);

	// The helpers of tooltips.cpp on their own.
	TestEqual(TEXT("toString of a whole number"), MwTooltip::ToString(25.0), FString(TEXT("25")));
	TestEqual(TEXT("toString of a fraction"), MwTooltip::ToString(0.1), FString(TEXT("0.1")));
	TestEqual(TEXT("toString of three digits"), MwTooltip::ToString(12.345), FString(TEXT("12.3")));
	TestEqual(TEXT("toString of an int"), MwTooltip::ToString(7), FString(TEXT("7")));
	TestEqual(TEXT("no weight line for 0"), MwTooltip::WeightString(0.0, TEXT("#{sWeight}")), FString());
	TestEqual(TEXT("no value line for 0"), MwTooltip::ValueString(0, TEXT("#{sValue}")), FString());
	TestEqual(TEXT("no count line for one"), MwTooltip::CountString(1), FString());
	TestEqual(TEXT("the count of a stack"), MwTooltip::CountString(12), FString(TEXT(" (12)")));
	TestEqual(TEXT("the percent of a speed"), MwTooltip::PercentString(1.0, TEXT("#{sSpeed}")),
			  FString(TEXT("\n#{sSpeed}: 100%")));
	TestEqual(TEXT("duration below a second"), MwTooltip::DurationString(0.5, TEXT("\n#{sDuration}")),
			  FString(TEXT("\n#{sDuration}: 0 s")));
	TestEqual(TEXT("duration of ten minutes"), MwTooltip::DurationString(600.0, TEXT("\n#{sDuration}")),
			  FString(TEXT("\n#{sDuration}: 10 min ")));
	TestEqual(TEXT("duration of two units"), MwTooltip::DurationString(3600.0 + 120.0, TEXT("\n#{sDuration}")),
			  FString(TEXT("\n#{sDuration}: 1 h 2 min ")));
	TestEqual(TEXT("duration of a year and two days"),
			  MwTooltip::DurationString(365 * 86400.0 + 2 * 86400.0, TEXT("\n#{sDuration}")),
			  FString(TEXT("\n#{sDuration}: 1 y 2 d ")));

	// The armour skill of the slot: the i*Weight GMST of the piece against fLightMaxMod and fMedMaxMod.
	{
		MwTooltip::FRecord Record;
		Record.Record = TEXT("ARMO");
		Record.Type = 5;	// Boots, iBootsWeight 5 of the fixture.
		Record.Weight = 3.0;
		TestEqual(TEXT("light boots"), MwTooltip::ArmorEquipmentSkill(Record, Content), 0);
		Record.Weight = 4.5;
		TestEqual(TEXT("medium boots"), MwTooltip::ArmorEquipmentSkill(Record, Content), 1);
		Record.Weight = 5.0;
		TestEqual(TEXT("heavy boots"), MwTooltip::ArmorEquipmentSkill(Record, Content), 2);
		Record.Type = 42;
		TestEqual(TEXT("no skill for a slot out of range"), MwTooltip::ArmorEquipmentSkill(Record, Content), -1);
		// The rating of the record itself with no actor, and the skill of the wearer with one.
		Record.Type = 5;
		Record.Weight = 3.0;
		Record.Armor = 10;
		TestEqual(TEXT("the rating of the record"), MwTooltip::ArmorRating(Record, Content, nullptr), 10.0);
		const MwTooltip::FActorSkills Skills{ 15.0, 30.0, 60.0 };
		TestEqual(TEXT("the rating for a light armour skill of 15"),
				  MwTooltip::ArmorRating(Record, Content, &Skills), 5.0);
		Record.Weight = 0.0;
		TestEqual(TEXT("a piece that weighs nothing keeps its rating"),
				  MwTooltip::ArmorRating(Record, Content, &Skills), 10.0);
	}

	// The cases: one reference and its base record, and the lines of the box.
	const MwTooltip::FSettings Defaults = MwTooltip::DefaultSettings();
	for (const TSharedPtr<FJsonValue>& Value : *CaseValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestNotNull(TEXT("case"), Exp.Get()))
		{
			continue;
		}
		const FString Name = Exp->GetStringField(TEXT("name"));
		const FString Case = FString::Printf(TEXT("case %s"), *Name);
		const FString Type = Exp->GetStringField(TEXT("record"));
		MwTooltip::FRecord Record;
		if (!TestTrue(Case + TEXT(" record"),
					  MwTooltipRecordFromHex(Type, MwTest::HexToBytes(Exp->GetStringField(TEXT("hex"))), Record)))
		{
			continue;
		}

		// The settings of the case over the defaults of settings-default.cfg.
		MwTooltip::FSettings Settings = Defaults;
		if (const TSharedPtr<FJsonValue> SettingsValue = Exp->TryGetField(TEXT("settings")))
		{
			if (SettingsValue->Type == EJson::Object)
			{
				const TSharedPtr<FJsonObject> Over = SettingsValue->AsObject();
				// Only the keys the case names: the rest keep the defaults of settings-default.cfg.
				if (const TSharedPtr<FJsonValue> V = Over->TryGetField(TEXT("show_projectile_damage")))
				{
					Settings.bShowProjectileDamage = V->AsBool();
				}
				if (const TSharedPtr<FJsonValue> V = Over->TryGetField(TEXT("show_melee_info")))
				{
					Settings.bShowMeleeInfo = V->AsBool();
				}
				if (const TSharedPtr<FJsonValue> V = Over->TryGetField(TEXT("show_effect_duration")))
				{
					Settings.bShowEffectDuration = V->AsBool();
				}
				if (const TSharedPtr<FJsonValue> V = Over->TryGetField(TEXT("rebalance_soul_gem_values")))
				{
					Settings.bRebalanceSoulGemValues = V->AsBool();
				}
				if (const TSharedPtr<FJsonValue> V = Over->TryGetField(TEXT("full_help")))
				{
					Settings.bFullHelp = V->AsBool();
				}
				if (const TSharedPtr<FJsonValue> V = Over->TryGetField(TEXT("show_trapped")))
				{
					Settings.bShowTrapped = V->AsBool();
				}
			}
		}

		// The reference of the case: one FRMR of a CELL, or none for an item that is only in the inventory.
		const FString CellHex = Exp->GetStringField(TEXT("cell_hex"));
		TArray<FMwEsmRef> Refs;
		if (!CellHex.IsEmpty())
		{
			FMwEsmRecord Cell;
			Cell.Type = TEXT("CELL");
			Cell.Data = MwTest::HexToBytes(CellHex);
			Refs = MwEsmCellRefsOf(Cell);
			TestEqual(Case + TEXT(" one reference"), Refs.Num(), 1);
		}
		const MwTooltip::FRef Ref = Refs.Num() > 0 ? MwTooltip::RefOf(Refs[0]) : MwTooltip::FRef();
		const int32 Count = static_cast<int32>(Exp->GetNumberField(TEXT("count")));
		const MwTooltip::FInfo Got = MwTooltip::ToolTipInfo(Record, Refs.Num() > 0 ? &Ref : nullptr, Count,
															Content, Settings);
		const TSharedPtr<FJsonObject> Expected = Exp->GetObjectField(TEXT("expected"));
		const FString ExpectedCase = Case + TEXT(" expected");
		if (!TestNotNull(*ExpectedCase, Expected.Get()))
		{
			continue;
		}
		TestEqual(Case + TEXT(" kind"), Got.Kind, Expected->GetStringField(TEXT("kind")));
		TestEqual(Case + TEXT(" record"), Got.Record, Expected->GetStringField(TEXT("record")));
		TestEqual(Case + TEXT(" id"), Got.Id, Expected->GetStringField(TEXT("id")));
		TestEqual(Case + TEXT(" has_tool_tip"), Got.bHasToolTip, Expected->GetBoolField(TEXT("has_tool_tip")));
		TestEqual(Case + TEXT(" caption"), Got.CaptionResolved, Expected->GetStringField(TEXT("caption")));
		TestEqual(Case + TEXT(" text"), Got.TextResolved, Expected->GetStringField(TEXT("text")));
		MwTooltipTestLines(*this, Case, Expected, TEXT("lines"), Got.Lines);
		MwTooltipTestLines(*this, Case, Expected, TEXT("missing_gmst"), Got.MissingGmst);
		MwTooltipTestEffectIds(*this, Case, Expected, Got.EffectIds);
		MwTooltipTestOptionalString(*this, Case, Expected, TEXT("icon"), Got.Icon);
		MwTooltipTestOptionalString(*this, Case, Expected, TEXT("enchant"), Got.Enchant);
		MwTooltipTestOptionalString(*this, Case, Expected, TEXT("enchant_type"), Got.EnchantType);
		MwTooltipTestOptionalString(*this, Case, Expected, TEXT("weapon_class"), Got.WeaponClass);
		MwTooltipTestOptionalNumber(*this, Case, Expected, TEXT("armor_rating"), Got.bHasArmorRating,
									Got.ArmorRating);
		MwTooltipTestOptionalNumber(*this, Case, Expected, TEXT("duration"), Got.bHasDuration, Got.Duration);
		MwTooltipTestOptionalNumber(*this, Case, Expected, TEXT("value"), Got.bHasValue, Got.Value);
		{
			const TSharedPtr<FJsonValue> Gold = Expected->TryGetField(TEXT("gold"));
			const bool bHasGold = Gold.IsValid() && Gold->Type == EJson::Boolean;
			TestEqual(Case + TEXT(" has gold"), Got.bHasGold, bHasGold);
			if (bHasGold)
			{
				TestEqual(Case + TEXT(" gold"), Got.bGold, Gold->AsBool());
			}
		}
		{
			const TSharedPtr<FJsonValue> Charge = Expected->TryGetField(TEXT("charge"));
			const bool bHasCharge = Charge.IsValid() && Charge->Type == EJson::Object;
			TestEqual(Case + TEXT(" has charge"), Got.bHasCharge, bHasCharge);
			if (bHasCharge && Got.bHasCharge)
			{
				const TSharedPtr<FJsonObject> Bar = Charge->AsObject();
				TestEqual(Case + TEXT(" charge label"), Got.ChargeLabel, Bar->GetStringField(TEXT("label")));
				TestEqual(Case + TEXT(" charge value"), Got.ChargeValue,
						  static_cast<int32>(Bar->GetNumberField(TEXT("value"))));
				TestEqual(Case + TEXT(" charge max"), Got.ChargeMax,
						  static_cast<int32>(Bar->GetNumberField(TEXT("max"))));
			}
		}
		// The owned mark of the label: the reference belongs to somebody.
		TestEqual(Case + TEXT(" owned"), Got.bOwned, Exp->GetBoolField(TEXT("owned")));

		// The same tooltip through the content, by the base id of the reference.
		if (Refs.Num() > 0)
		{
			MwTooltip::FInfo ByBase;
			if (TestTrue(Case + TEXT(" found by base id"),
						 MwTooltip::ForReference(Refs[0].BaseId, &Refs[0], Count, Content, ByBase, Settings)))
			{
				TestEqual(Case + TEXT(" same caption"), ByBase.CaptionResolved, Got.CaptionResolved);
				TestEqual(Case + TEXT(" same line count"), ByBase.Lines.Num(), Got.Lines.Num());
			}
		}
	}

	// A base id the content does not know: no tooltip, the way describe_reference of tooltips.py reports it.
	{
		MwTooltip::FInfo Info;
		TestFalse(TEXT("no record for the base id"),
				  MwTooltip::ForReference(TEXT("no_such_record"), nullptr, 1, Content, Info, Defaults));
		TestEqual(TEXT("no lines"), Info.Lines.Num(), 0);
	}

	return true;
}
