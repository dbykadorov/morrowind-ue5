#include "Data/MwDialogue.h"
#include "Data/MwEsmReader.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/MwTestUtil.h"
#include "Misc/AutomationTest.h"

// The DIAL and INFO records of an ESM and the speaker/player part of the dialogue filter
// (tools/tes3tool/dialogue.py: loaddial.cpp, loadinfo.cpp, filter.cpp and selectwrapper.cpp of OpenMW 0.48)
// against the synthetic DIAL, INFO and NPC_ records of tests/runtime_fixtures.py and the answers the Python
// filter gives them.

namespace MwDialogueTest
{
	// The fixture JSON of one case: the speaker, the player and the state the filter is given.
	struct FCase
	{
		MwDialogue::FSpeaker Speaker;
		MwDialogue::FPlayer Player;
		MwDialogue::FState State;
		/* The values the reference of the actor has written for the locals its script declares; FState.Locals
		   points here, so a case is not copied around. */
		TMap<FString, double> OwnLocals;
	};

	static FString JsonString(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key)
	{
		return Obj->GetStringField(Key);
	}

	static int32 JsonInt(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key)
	{
		return static_cast<int32>(Obj->GetNumberField(Key));
	}

	// The "hex" of a fixture record, framed as the record of an ESM.
	static FMwEsmRecord HexRecord(const FString& Type, const FString& Hex)
	{
		FMwEsmRecord Rec;
		Rec.Type = Type;
		Rec.Data = MwTest::HexToBytes(Hex);
		return Rec;
	}

	// One condition of a fixture row against the condition the C++ reader made of the same SCVR.
	static void CheckCondition(FAutomationTestBase& Test, const FString& Case, const TSharedPtr<FJsonObject>& Exp,
							   const MwDialogue::FCondition& Got)
	{
		Test.TestEqual(Case + TEXT(" rule"), Got.Rule, JsonString(Exp, TEXT("rule")));
		Test.TestEqual(Case + TEXT(" unknown"), Got.Unknown, JsonString(Exp, TEXT("unknown")));
		Test.TestEqual(Case + TEXT(" type"), Got.Type, JsonString(Exp, TEXT("type")));
		Test.TestEqual(Case + TEXT(" tag"), Got.Tag, JsonString(Exp, TEXT("tag")));
		Test.TestEqual(Case + TEXT(" compare"), Got.Compare, JsonString(Exp, TEXT("compare")));
		Test.TestEqual(Case + TEXT(" name"), Got.Name, JsonString(Exp, TEXT("name")));
		Test.TestEqual(Case + TEXT(" function"), Got.Function, JsonString(Exp, TEXT("function")));
		const TSharedPtr<FJsonValue> Index = Exp->TryGetField(TEXT("index"));
		Test.TestEqual(Case + TEXT(" index set"), Got.Index.IsSet(), Index.IsValid() && Index->Type != EJson::Null);
		if (Index.IsValid() && Index->Type == EJson::Number)
		{
			Test.TestEqual(Case + TEXT(" index"), Got.Index.GetValue(), static_cast<int32>(Index->AsNumber()));
		}
		Test.TestEqual(Case + TEXT(" argument"), Got.Argument, JsonInt(Exp, TEXT("argument")));
		Test.TestEqual(Case + TEXT(" select type"), Got.SelectType, JsonString(Exp, TEXT("select_type")));
		Test.TestEqual(Case + TEXT(" value type"), Got.ValueType, JsonString(Exp, TEXT("value_type")));
		Test.TestEqual(Case + TEXT(" value"), Got.Value, Exp->GetNumberField(TEXT("value")));
	}

	// One INFO of a fixture row against the INFO the C++ reader made of the same record.
	static void CheckInfo(FAutomationTestBase& Test, const FString& Case, const TSharedPtr<FJsonObject>& Exp,
						  const MwDialogue::FInfo& Got)
	{
		Test.TestEqual(Case + TEXT(" id"), Got.Id, JsonString(Exp, TEXT("id")));
		Test.TestEqual(Case + TEXT(" prev"), Got.Prev, JsonString(Exp, TEXT("prev")));
		Test.TestEqual(Case + TEXT(" next"), Got.Next, JsonString(Exp, TEXT("next")));
		Test.TestEqual(Case + TEXT(" deleted"), Got.bDeleted, Exp->GetBoolField(TEXT("deleted")));
		Test.TestEqual(Case + TEXT(" actor"), Got.Actor, JsonString(Exp, TEXT("actor")));
		Test.TestEqual(Case + TEXT(" race"), Got.Race, JsonString(Exp, TEXT("race")));
		Test.TestEqual(Case + TEXT(" class"), Got.Class, JsonString(Exp, TEXT("class")));
		Test.TestEqual(Case + TEXT(" faction"), Got.Faction, JsonString(Exp, TEXT("faction")));
		Test.TestEqual(Case + TEXT(" factionless"), Got.bFactionLess, Exp->GetBoolField(TEXT("faction_less")));
		Test.TestEqual(Case + TEXT(" pc faction"), Got.PcFaction, JsonString(Exp, TEXT("pc_faction")));
		Test.TestEqual(Case + TEXT(" pc rank"), Got.PcRank, JsonInt(Exp, TEXT("pc_rank")));
		Test.TestEqual(Case + TEXT(" cell"), Got.Cell, JsonString(Exp, TEXT("cell")));
		Test.TestEqual(Case + TEXT(" rank"), Got.Rank, JsonInt(Exp, TEXT("rank")));
		Test.TestEqual(Case + TEXT(" gender"), Got.Gender, JsonInt(Exp, TEXT("gender")));
		Test.TestEqual(Case + TEXT(" disposition"), Got.Disposition, JsonInt(Exp, TEXT("disposition")));
		Test.TestEqual(Case + TEXT(" journal index"), Got.JournalIndex, JsonInt(Exp, TEXT("journal_index")));
		Test.TestEqual(Case + TEXT(" unknown1"), Got.Unknown1, JsonInt(Exp, TEXT("unknown1")));
		Test.TestEqual(Case + TEXT(" unknown2"), Got.Unknown2, JsonInt(Exp, TEXT("unknown2")));
		Test.TestEqual(Case + TEXT(" sound"), Got.Sound, JsonString(Exp, TEXT("sound")));
		Test.TestEqual(Case + TEXT(" text"), Got.Text, JsonString(Exp, TEXT("text")));
		Test.TestEqual(Case + TEXT(" script"), Got.ResultScript, JsonString(Exp, TEXT("result_script")));
		Test.TestEqual(Case + TEXT(" quest"), Got.QuestStatus, JsonString(Exp, TEXT("quest_status")));

		const TArray<TSharedPtr<FJsonValue>>* ExpConditions = nullptr;
		if (!Test.TestTrue(Case + TEXT(" conditions"), Exp->TryGetArrayField(TEXT("conditions"), ExpConditions)
												&& ExpConditions != nullptr))
		{
			return;
		}
		Test.TestEqual(Case + TEXT(" condition count"), Got.Conditions.Num(), ExpConditions->Num());
		for (int32 i = 0; i < ExpConditions->Num() && i < Got.Conditions.Num(); ++i)
		{
			const TSharedPtr<FJsonObject> ExpCondition = (*ExpConditions)[i]->AsObject();
			if (Test.TestTrue(Case + TEXT(" condition object"), ExpCondition.IsValid()))
			{
				CheckCondition(Test, FString::Printf(TEXT("%s condition %d"), *Case, i), ExpCondition,
							   Got.Conditions[i]);
			}
		}
	}

	// The speaker, the player and the state of one case.
	static FCase MakeCase(const TSharedPtr<FJsonObject>& ExpSpeaker, const TSharedPtr<FJsonObject>& ExpPlayer,
						  const TSharedPtr<FJsonObject>& ExpState)
	{
		FCase Case;
		Case.Speaker.Id = ExpSpeaker->GetStringField(TEXT("rec_id"));
		Case.Speaker.Race = ExpSpeaker->GetStringField(TEXT("race"));
		Case.Speaker.Class = ExpSpeaker->GetStringField(TEXT("class_name"));
		Case.Speaker.Faction = ExpSpeaker->GetStringField(TEXT("faction"));
		Case.Speaker.Rank = static_cast<int32>(ExpSpeaker->GetNumberField(TEXT("rank")));
		Case.Speaker.bFemale = ExpSpeaker->GetBoolField(TEXT("female"));
		Case.Speaker.Cell = ExpSpeaker->GetStringField(TEXT("cell"));
		Case.Speaker.Disposition = static_cast<int32>(ExpSpeaker->GetNumberField(TEXT("disposition")));
		Case.Speaker.Level = static_cast<int32>(ExpSpeaker->GetNumberField(TEXT("level")));
		Case.Speaker.Reputation = static_cast<int32>(ExpSpeaker->GetNumberField(TEXT("reputation")));
		Case.Speaker.Script = ExpSpeaker->GetStringField(TEXT("script"));
		Case.Speaker.bIsNpc = ExpSpeaker->GetBoolField(TEXT("is_npc"));

		Case.Player.Race = ExpPlayer->GetStringField(TEXT("race"));
		Case.Player.Class = ExpPlayer->GetStringField(TEXT("class_name"));
		Case.Player.bFemale = ExpPlayer->GetBoolField(TEXT("female"));
		Case.Player.Cell = ExpPlayer->GetStringField(TEXT("cell"));
		Case.Player.Level = static_cast<int32>(ExpPlayer->GetNumberField(TEXT("level")));
		Case.Player.Reputation = static_cast<int32>(ExpPlayer->GetNumberField(TEXT("reputation")));
		Case.Player.CrimeLevel = static_cast<int32>(ExpPlayer->GetNumberField(TEXT("crime_level")));
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair :
			 ExpPlayer->GetObjectField(TEXT("faction_ranks"))->Values)
		{
			Case.Player.FactionRanks.Add(Pair.Key.ToLower(), static_cast<int32>(Pair.Value->AsNumber()));
		}
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : ExpPlayer->GetObjectField(TEXT("journal"))->Values)
		{
			Case.Player.Journal.Add(Pair.Key.ToLower(), static_cast<int32>(Pair.Value->AsNumber()));
		}
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : ExpPlayer->GetObjectField(TEXT("items"))->Values)
		{
			Case.Player.Items.Add(Pair.Key.ToLower(), static_cast<int32>(Pair.Value->AsNumber()));
		}
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : ExpPlayer->GetObjectField(TEXT("deaths"))->Values)
		{
			Case.Player.Deaths.Add(Pair.Key.ToLower(), static_cast<int32>(Pair.Value->AsNumber()));
		}
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : ExpPlayer->GetObjectField(TEXT("attributes"))->Values)
		{
			Case.Player.Attributes.Add(FCString::Atoi(*Pair.Key), static_cast<int32>(Pair.Value->AsNumber()));
		}
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : ExpPlayer->GetObjectField(TEXT("skills"))->Values)
		{
			Case.Player.Skills.Add(FCString::Atoi(*Pair.Key), static_cast<int32>(Pair.Value->AsNumber()));
		}

		Case.State.Choice = static_cast<int32>(ExpState->GetNumberField(TEXT("choice")));
		Case.State.bTalkedToPc = ExpState->GetBoolField(TEXT("talked_to_pc"));
		Case.State.bExterior = ExpState->GetBoolField(TEXT("exterior"));
		Case.State.Weather = static_cast<int32>(ExpState->GetNumberField(TEXT("weather")));
		// The script conditions of runtime step 23 portion 3: the globals of the load order and the locals the
		// script of the actor declares, with the values its reference has written.
		if (const TSharedPtr<FJsonObject>* Globals = nullptr; ExpState->TryGetObjectField(TEXT("globals"), Globals))
		{
			// A `globals` object, even an empty one, means this run read the GLOB records: the None of the fixture
			// is what leaves Function_Global unanswered.
			Case.State.bGlobalsKnown = true;
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*Globals)->Values)
			{
				Case.State.Globals.Add(Pair.Key.ToLower(), Pair.Value->AsNumber());
			}
		}
		if (const TSharedPtr<FJsonObject>* Declared = nullptr;
			ExpState->TryGetObjectField(TEXT("local_types"), Declared))
		{
			// Same for the locals: an object means the SCPT record of the speaker was read. A speaker with no
			// script answers Function_Local false and Function_NotLocal true even without it.
			Case.State.bLocalsKnown = true;
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*Declared)->Values)
			{
				const FString Type = Pair.Value->AsString();
				Case.State.LocalTypes.Add(Pair.Key.ToLower(), Type.IsEmpty() ? TEXT('s') : Type[0]);
			}
		}
		if (const TSharedPtr<FJsonObject>* Locals = nullptr; ExpState->TryGetObjectField(TEXT("locals"), Locals))
		{
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*Locals)->Values)
			{
				Case.OwnLocals.Add(Pair.Key.ToLower(), Pair.Value->AsNumber());
			}
		}
		Case.State.Locals = &Case.OwnLocals;
		return Case;
	}

	// The INFO ids that passed, and the count of every condition the filter could not answer.
	static void CheckIds(FAutomationTestBase& Test, const FString& Case, const TArray<TSharedPtr<FJsonValue>>* Exp,
						 const TArray<const MwDialogue::FInfo*>& Got)
	{
		Test.TestEqual(Case + TEXT(" count"), Got.Num(), Exp->Num());
		for (int32 i = 0; i < Exp->Num() && i < Got.Num(); ++i)
		{
			Test.TestEqual(FString::Printf(TEXT("%s %d"), *Case, i), Got[i]->Id, (*Exp)[i]->AsString());
		}
	}

	static void CheckUnsupported(FAutomationTestBase& Test, const FString& Case, const TSharedPtr<FJsonObject>& Exp,
								 const TMap<FString, int32>& Got)
	{
		Test.TestEqual(Case + TEXT(" count"), Got.Num(), Exp->Values.Num());
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Exp->Values)
		{
			Test.TestEqual(FString::Printf(TEXT("%s %s"), *Case, *Pair.Key), Got.FindRef(Pair.Key),
						   static_cast<int32>(Pair.Value->AsNumber()));
		}
	}

	// The greetings of a case: every row of the fixture is [the topic it came from, the id of the INFO].
	static void CheckGreetings(FAutomationTestBase& Test, const FString& Case,
								const TArray<TSharedPtr<FJsonValue>>* Exp, const TArray<MwDialogue::FGreeting>& Got)
	{
		Test.TestEqual(Case + TEXT(" count"), Got.Num(), Exp->Num());
		for (int32 i = 0; i < Exp->Num() && i < Got.Num(); ++i)
		{
			const TArray<TSharedPtr<FJsonValue>>* Row = nullptr;
			if (!Test.TestTrue(FString::Printf(TEXT("%s %d row"), *Case, i),
								 (*Exp)[i]->TryGetArray(Row) && Row != nullptr && Row->Num() == 2))
			{
				continue;
			}
			const FString RowCase = FString::Printf(TEXT("%s %d"), *Case, i);
			Test.TestEqual(RowCase + TEXT(" topic"), Got[i].Topic, (*Row)[0]->AsString());
			Test.TestEqual(RowCase + TEXT(" info"), FString(Got[i].Info ? Got[i].Info->Id : FString()),
						   (*Row)[1]->AsString());
		}
	}

	// Where the ESM of the data check is: <repo>/runtime/mw, and the Data Files folder of config/paths.json for
	// a worktree that has no runtime folder of its own.
	static FString MorrowindEsmPath()
	{
		const FString Repo = FPaths::Combine(FPaths::ProjectDir(), TEXT(".."));
		const FString Direct = FPaths::Combine(Repo, TEXT("runtime"), TEXT("mw"), TEXT("Morrowind.esm"));
		if (FPaths::FileExists(Direct))
		{
			return Direct;
		}
		FString Text;
		TSharedPtr<FJsonObject> Json;
		if (FFileHelper::LoadFileToString(Text, *FPaths::Combine(Repo, TEXT("config"), TEXT("paths.json")))
			&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) && Json.IsValid())
		{
			const FString DataDir = Json->GetStringField(TEXT("morrowind_data_path"));
			const FString Other = FPaths::Combine(DataDir, TEXT("Morrowind.esm"));
			if (FPaths::FileExists(Other))
			{
				return Other;
			}
		}
		return FString();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwDialogueTest, "MorrowindUE.Data.Dialogue", MW_TEST_FLAGS)

bool FMwDialogueTest::RunTest(const FString&)
{
	using namespace MwDialogue;

	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("dialogue.json"));
	if (!TestNotNull(TEXT("dialogue.json"), Json.Get()))
	{
		return false;
	}

	// The names and the tables the reader and the filter share with dialogue.py.
	const TSharedPtr<FJsonObject> DialTypes = Json->GetObjectField(TEXT("dial_types"));
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : DialTypes->Values)
	{
		const int32 Type = FCString::Atoi(*Pair.Key);
		TestEqual(FString::Printf(TEXT("dial type %s"), *Pair.Key), FString(TopicTypeName(Type)),
				  Pair.Value->AsString());
		TestEqual(FString::Printf(TEXT("dial type of name %s"), *Pair.Value->AsString()),
				  TopicTypeOfName(Pair.Value->AsString()), Type);
	}
	TestEqual(TEXT("an unknown type number"), FString(TopicTypeName(-7)), FString(TEXT("unknown")));
	TestEqual(TEXT("an unknown type name"), TopicTypeOfName(TEXT("nope")), TypeUnknown);

	const TSharedPtr<FJsonObject> Compares = Json->GetObjectField(TEXT("compares"));
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Compares->Values)
	{
		TestEqual(FString::Printf(TEXT("compare %s"), *Pair.Key), CompareName(Pair.Key[0]), Pair.Value->AsString());
	}
	TestEqual(TEXT("no compare character"), CompareName(TEXT('\0')), FString());
	TestEqual(TEXT("a compare character this filter does not know"), CompareName(TEXT('9')), FString(TEXT("9")));

	const TSharedPtr<FJsonObject> Functions = Json->GetObjectField(TEXT("functions"));
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Functions->Values)
	{
		const int32 Index = FCString::Atoi(*Pair.Key);
		TestEqual(FString::Printf(TEXT("function %d"), Index), FunctionName(Index), Pair.Value->AsString());
	}
	TestEqual(TEXT("a skill index"), FunctionName(20), FString(TEXT("Function_PcSkill")));
	TestEqual(TEXT("an attribute index"), FunctionName(55), FString(TEXT("Function_PcAttribute")));
	TestEqual(TEXT("a dynamic stat index"), FunctionName(64), FString(TEXT("Function_PcDynamicStat")));
	TestEqual(TEXT("an AI setting index"), FunctionName(70), FString(TEXT("Function_AiSetting")));
	TestEqual(TEXT("an index decodeFunction has no case for"), FunctionName(99), FString(TEXT("Function_False")));
	TestEqual(TEXT("the skill of an index"), FunctionArgument(20), 9);
	TestEqual(TEXT("the attribute of an index"), FunctionArgument(55), 5);
	TestEqual(TEXT("the dynamic stat of an index"), FunctionArgument(9), 2);
	TestEqual(TEXT("the AI setting of an index"), FunctionArgument(69), 3);
	TestEqual(TEXT("no argument"), FunctionArgument(6), 0);

	const TSharedPtr<FJsonObject> SelectTypes = Json->GetObjectField(TEXT("select_types"));
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : SelectTypes->Values)
	{
		const TArray<TSharedPtr<FJsonValue>>* Names = nullptr;
		if (TestTrue(FString::Printf(TEXT("select type %s list"), *Pair.Key),
					 Pair.Value->TryGetArray(Names) && Names != nullptr))
		{
			for (const TSharedPtr<FJsonValue>& Value : *Names)
			{
				TestEqual(FString::Printf(TEXT("select type of %s"), *Value->AsString()), SelectType(Value->AsString()),
						  Pair.Key);
			}
		}
	}
	TestEqual(TEXT("a function of no select type"), SelectType(TEXT("Function_None")), FString(TEXT("none")));

	// The rules of parse_select_rule: the characters of the string and the function they name.
	const TArray<TSharedPtr<FJsonValue>>* RuleValues = nullptr;
	if (!TestTrue(TEXT("rules"), Json->TryGetArrayField(TEXT("rules"), RuleValues) && RuleValues != nullptr))
	{
		return false;
	}
	for (int32 i = 0; i < RuleValues->Num(); ++i)
	{
		const TSharedPtr<FJsonObject> Exp = (*RuleValues)[i]->AsObject();
		if (!TestTrue(FString::Printf(TEXT("rule %d object"), i), Exp.IsValid()))
		{
			continue;
		}
		MwDialogueTest::CheckCondition(*this, FString::Printf(TEXT("rule %d"), i), Exp, ParseSelectRule(Exp->GetStringField(TEXT("rule"))));
	}

	// The DIAL records: the id, the type and the DELE of the record.
	const TArray<TSharedPtr<FJsonValue>>* DialValues = nullptr;
	if (!TestTrue(TEXT("dialogues"), Json->TryGetArrayField(TEXT("dialogues"), DialValues)
									 && DialValues != nullptr))
	{
		return false;
	}
	for (int32 i = 0; i < DialValues->Num(); ++i)
	{
		const TSharedPtr<FJsonObject> Exp = (*DialValues)[i]->AsObject();
		if (!TestTrue(FString::Printf(TEXT("dial %d object"), i), Exp.IsValid()))
		{
			continue;
		}
		const FDialogue Got = ParseDialogue(MwDialogueTest::HexRecord(TEXT("DIAL"), Exp->GetStringField(TEXT("hex"))));
		const FString Case = FString::Printf(TEXT("dial %s"), *Exp->GetStringField(TEXT("id")));
		TestEqual(Case + TEXT(" id"), Got.Id, Exp->GetStringField(TEXT("id")));
		TestEqual(Case + TEXT(" type"), Got.Type, static_cast<int32>(Exp->GetNumberField(TEXT("type"))));
		TestEqual(Case + TEXT(" type name"), Got.TypeName, Exp->GetStringField(TEXT("type_name")));
		TestEqual(Case + TEXT(" deleted"), Got.bDeleted, Exp->GetBoolField(TEXT("deleted")));
	}

	// The INFO records: every subrecord loadinfo.cpp reads.
	const TArray<TSharedPtr<FJsonValue>>* InfoValues = nullptr;
	if (!TestTrue(TEXT("infos"), Json->TryGetArrayField(TEXT("infos"), InfoValues) && InfoValues != nullptr))
	{
		return false;
	}
	for (int32 i = 0; i < InfoValues->Num(); ++i)
	{
		const TSharedPtr<FJsonObject> Exp = (*InfoValues)[i]->AsObject();
		if (!TestTrue(FString::Printf(TEXT("info %d object"), i), Exp.IsValid()))
		{
			continue;
		}
		const FInfo Got = ParseInfo(MwDialogueTest::HexRecord(TEXT("INFO"), Exp->GetStringField(TEXT("hex"))));
		MwDialogueTest::CheckInfo(*this, FString::Printf(TEXT("info %s"), *Exp->GetStringField(TEXT("id"))), Exp, Got);
	}

	// The NPC_ records: what the speaker of a dialogue is made of.
	TArray<FNpcBrief> Npcs;
	const TArray<TSharedPtr<FJsonValue>>* NpcValues = nullptr;
	if (!TestTrue(TEXT("npcs"), Json->TryGetArrayField(TEXT("npcs"), NpcValues) && NpcValues != nullptr))
	{
		return false;
	}
	for (int32 i = 0; i < NpcValues->Num(); ++i)
	{
		const TSharedPtr<FJsonObject> Exp = (*NpcValues)[i]->AsObject();
		if (!TestTrue(FString::Printf(TEXT("npc %d object"), i), Exp.IsValid()))
		{
			continue;
		}
		const FNpcBrief Got = ParseNpcBrief(MwDialogueTest::HexRecord(TEXT("NPC_"), Exp->GetStringField(TEXT("hex"))));
		const FString Case = FString::Printf(TEXT("npc %s"), *Exp->GetStringField(TEXT("id")));
		TestEqual(Case + TEXT(" id"), Got.Id, Exp->GetStringField(TEXT("id")));
		TestEqual(Case + TEXT(" name"), Got.Name, Exp->GetStringField(TEXT("name")));
		TestEqual(Case + TEXT(" race"), Got.Race, Exp->GetStringField(TEXT("race")));
		TestEqual(Case + TEXT(" class"), Got.Class, Exp->GetStringField(TEXT("class")));
		TestEqual(Case + TEXT(" faction"), Got.Faction, Exp->GetStringField(TEXT("faction")));
		TestEqual(Case + TEXT(" script"), Got.Script, Exp->GetStringField(TEXT("script")));
		TestEqual(Case + TEXT(" female"), Got.bFemale, Exp->GetBoolField(TEXT("female")));
		TestEqual(Case + TEXT(" level"), Got.Level, static_cast<int32>(Exp->GetNumberField(TEXT("level"))));
		TestEqual(Case + TEXT(" disposition"), Got.Disposition, static_cast<int32>(Exp->GetNumberField(TEXT("disposition"))));
		TestEqual(Case + TEXT(" reputation"), Got.Reputation, static_cast<int32>(Exp->GetNumberField(TEXT("reputation"))));
		TestEqual(Case + TEXT(" rank"), Got.Rank, static_cast<int32>(Exp->GetNumberField(TEXT("rank"))));
		TestEqual(Case + TEXT(" gold"), Got.Gold, static_cast<int32>(Exp->GetNumberField(TEXT("gold"))));
		Npcs.Add(Got);
	}

	// The store of one ESM: the topics by their lower-cased id, the INFOs of every topic in the order of its
	// chain, and what the file held.
	const FString FixtureDir = MwTest::FixtureDir();
	const FString EsmPath = FPaths::Combine(FixtureDir, Json->GetStringField(TEXT("esm")));
	const FString PluginPath = FPaths::Combine(FixtureDir, Json->GetStringField(TEXT("esm_plugin")));
	const FString BothPath = FPaths::Combine(FixtureDir, Json->GetStringField(TEXT("esm_both")));

	auto CheckStore = [&](const TSharedPtr<FJsonObject>& Exp, const FStore& Store)
	{
		const TArray<TSharedPtr<FJsonValue>>* Order = nullptr;
		if (!TestTrue(TEXT("store order"), Exp->TryGetArrayField(TEXT("order"), Order) && Order != nullptr))
		{
			return;
		}
		TestEqual(TEXT("store order count"), Store.Order.Num(), Order->Num());
		for (int32 i = 0; i < Order->Num() && i < Store.Order.Num(); ++i)
		{
			TestEqual(FString::Printf(TEXT("store order %d"), i), Store.Order[i], (*Order)[i]->AsString());
		}
		const TSharedPtr<FJsonObject> Counts = Exp->GetObjectField(TEXT("counts"));
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Counts->Values)
		{
			TestEqual(FString::Printf(TEXT("store count %s"), *Pair.Key), Store.Counts.FindRef(Pair.Key),
					  static_cast<int32>(Pair.Value->AsNumber()));
		}
		TestEqual(TEXT("store topic count"), Store.Topics.Num(), Exp->GetArrayField(TEXT("topics")).Num());
		const TArray<TSharedPtr<FJsonValue>>* Topics = nullptr;
		if (!TestTrue(TEXT("store topics"), Exp->TryGetArrayField(TEXT("topics"), Topics) && Topics != nullptr))
		{
			return;
		}
		for (const TSharedPtr<FJsonValue>& Value : *Topics)
		{
			const TSharedPtr<FJsonObject> ExpTopic = Value->AsObject();
			if (!TestTrue(TEXT("store topic object"), ExpTopic.IsValid()))
			{
				continue;
			}
			const FString Key = ExpTopic->GetStringField(TEXT("key"));
			const FDialogue* Topic = Store.Topics.Find(Key);
			if (!TestTrue(FString::Printf(TEXT("topic %s"), *Key), Topic != nullptr))
			{
				continue;
			}
			const FString Case = FString::Printf(TEXT("topic %s"), *Key);
			TestEqual(Case + TEXT(" id"), Topic->Id, ExpTopic->GetStringField(TEXT("id")));
			TestEqual(Case + TEXT(" type"), Topic->Type, static_cast<int32>(ExpTopic->GetNumberField(TEXT("type"))));
			TestEqual(Case + TEXT(" type name"), Topic->TypeName, ExpTopic->GetStringField(TEXT("type_name")));
			TestEqual(Case + TEXT(" deleted"), Topic->bDeleted, ExpTopic->GetBoolField(TEXT("deleted")));
			const TArray<TSharedPtr<FJsonValue>>* Infos = nullptr;
			if (!TestTrue(Case + TEXT(" infos"), ExpTopic->TryGetArrayField(TEXT("infos"), Infos)
											  && Infos != nullptr))
			{
				continue;
			}
			TestEqual(Case + TEXT(" info count"), Topic->Infos.Num(), Infos->Num());
			for (int32 i = 0; i < Infos->Num() && i < Topic->Infos.Num(); ++i)
			{
				const TSharedPtr<FJsonObject> ExpInfo = (*Infos)[i]->AsObject();
				if (TestTrue(Case + TEXT(" info object"), ExpInfo.IsValid()))
				{
					MwDialogueTest::CheckInfo(*this, FString::Printf(TEXT("%s info %d"), *Key, i), ExpInfo,
											  Topic->Infos[i]);
				}
			}
		}
	};

	FStore Store;
	FString Error;
	TestTrue(TEXT("the fixture ESM reads"), AddEsm(Store, EsmPath, Error, false));
	if (!Error.IsEmpty())
	{
		AddError(FString(TEXT("AddEsm: ")) + Error);
	}
	CheckStore(Json->GetObjectField(TEXT("store")), Store);

	// The same records read as two files of one load order: AddEsms gives readInfo the flag of esmstore.cpp:176,
	// merge=false for the base file and merge=true for the plugin, so the plugin adds its INFO to the ring topic
	// of the base file - and, having no PNAM, to the front of it (loaddial.cpp 116-117).
	FStore Merged;
	TArray<FString> Files;
	Files.Add(EsmPath);
	Files.Add(PluginPath);
	TestTrue(TEXT("the two ESMs read"), AddEsms(Merged, Files, Error));
	CheckStore(Json->GetObjectField(TEXT("store_merged")), Merged);

	// The same records joined into one file: one file means merge=false for every INFO of it, so every record
	// goes to the end of the list and the ring topic keeps the order of the file with ring5 last. Reading the
	// two files is therefore not the same as reading them joined.
	FStore Both;
	TestTrue(TEXT("the joined ESM reads"), AddEsm(Both, BothPath, Error, false));
	CheckStore(Json->GetObjectField(TEXT("store_both")), Both);
	if (const FDialogue* Ring = Both.Topic(TEXT("ring")))
	{
		TestEqual(TEXT("the joined file keeps ring5 at the end"), Ring->Infos.Num(), 5);
		if (Ring->Infos.Num() == 5)
		{
			TestEqual(TEXT("joined ring 0"), Ring->Infos[0].Id, FString(TEXT("ring1")));
			TestEqual(TEXT("joined ring 4"), Ring->Infos[4].Id, FString(TEXT("ring5")));
		}
	}
	if (const FDialogue* Ring = Merged.Topic(TEXT("ring")))
	{
		TestEqual(TEXT("the plugin puts ring5 in front"), Ring->Infos.Num(), 5);
		if (Ring->Infos.Num() == 5)
		{
			TestEqual(TEXT("merged ring 0"), Ring->Infos[0].Id, FString(TEXT("ring5")));
			TestEqual(TEXT("merged ring 1"), Ring->Infos[1].Id, FString(TEXT("ring1")));
			TestEqual(TEXT("merged ring 4"), Ring->Infos[4].Id, FString(TEXT("ring4")));
		}
	}

	// The order of the store is the order OpenMW walks it: the ids sorted with a plain string compare, so the
	// lower-case "greeting 0" of the fixture comes after the capital "Greeting 5".
	const TArray<const FDialogue*> Greetings0 = Store.TopicsOfType(TEXT("greeting"));
	TArray<FString> GreetingIds;
	for (const FDialogue* Topic : Greetings0)
	{
		GreetingIds.Add(Topic->Id);
	}
	TestEqual(TEXT("four greeting topics"), GreetingIds.Num(), 4);
	if (GreetingIds.Num() == 4)
	{
		TestEqual(TEXT("greeting 0"), GreetingIds[0], FString(TEXT("Greeting 1")));
		TestEqual(TEXT("greeting 1"), GreetingIds[1], FString(TEXT("Greeting 10")));
		TestEqual(TEXT("greeting 2"), GreetingIds[2], FString(TEXT("Greeting 5")));
		TestEqual(TEXT("greeting 3"), GreetingIds[3], FString(TEXT("greeting 0")));
	}
	// A topic a later record deletes keeps its id and its type and holds no INFO.
	TestTrue(TEXT("the deleted topic is still a topic"), Store.Topic(TEXT("GONE Topic")) != nullptr);
	if (const FDialogue* Gone = Store.Topic(TEXT("gone topic")))
	{
		TestEqual(TEXT("the deleted topic holds no INFO"), Gone->Infos.Num(), 0);
		TestEqual(TEXT("its type is the type of the first record"), Gone->TypeName, FString(TEXT("topic")));
	}
	TestEqual(TEXT("the topic of an id of another case"), Store.Topic(TEXT("RING"))->Infos.Num(), 4);
	TestNull(TEXT("no topic of that id"), Store.Topic(TEXT("nope")));
	TestEqual(TEXT("InfosOf of no topic"), Store.InfosOf(TEXT("nope")).Num(), 0);
	TestEqual(TEXT("InfosOf of a topic"), Store.InfosOf(TEXT("ring")).Num(), 4);

	// The chain of loaddial.cpp. The three records below are the records of one file, so readInfo gets merge=false
	// for them (esmstore.cpp:176 `esm.getIndex() != 0`) and only appends: the order of the list is the order of
	// the file, whatever the PNAMs name. dialogue.py info_order with merge=false gives the same three.
	{
		FDialogue Topic;
		FInfo First;
		First.Id = TEXT("a");
		FInfo Second;
		Second.Id = TEXT("b");
		Second.Prev = TEXT("a");
		FInfo Third;
		Third.Id = TEXT("c");
		Third.Prev = TEXT("b");
		MwDialogue::AddInfo(Topic, MoveTemp(First), false);
		MwDialogue::AddInfo(Topic, MoveTemp(Third), false);   // its PNAM names nothing yet, and nothing moves it
		MwDialogue::AddInfo(Topic, MoveTemp(Second), false);  // the same: the file wrote the chain back to front
		TestEqual(TEXT("the chain of one file"), Topic.Infos.Num(), 3);
		if (Topic.Infos.Num() == 3)
		{
			TestEqual(TEXT("file 0"), Topic.Infos[0].Id, FString(TEXT("a")));
			TestEqual(TEXT("file 1"), Topic.Infos[1].Id, FString(TEXT("c")));
			TestEqual(TEXT("file 2"), Topic.Infos[2].Id, FString(TEXT("b")));
		}
		// The same chain of a later file, where readInfo does place the records: c names nothing yet and goes to
		// the end, and b goes right behind the a it names. dialogue.py info_order with merge=true gives a, b, c.
		FDialogue Later;
		{
			FInfo A;
			A.Id = TEXT("a");
			FInfo C;
			C.Id = TEXT("c");
			C.Prev = TEXT("b");
			FInfo B;
			B.Id = TEXT("b");
			B.Prev = TEXT("a");
			MwDialogue::AddInfo(Later, MoveTemp(A), true);
			MwDialogue::AddInfo(Later, MoveTemp(C), true);
			MwDialogue::AddInfo(Later, MoveTemp(B), true);
		}
		TestEqual(TEXT("the chain of a later file"), Later.Infos.Num(), 3);
		if (Later.Infos.Num() == 3)
		{
			TestEqual(TEXT("merge 0"), Later.Infos[0].Id, FString(TEXT("a")));
			TestEqual(TEXT("merge 1"), Later.Infos[1].Id, FString(TEXT("b")));
			TestEqual(TEXT("merge 2"), Later.Infos[2].Id, FString(TEXT("c")));
		}
		// The same record of a later file stays where it stands; a record whose PNAM changed moves.
		FInfo Again;
		Again.Id = TEXT("c");
		Again.Prev = TEXT("a");
		Again.Text = TEXT("re-linked");
		MwDialogue::AddInfo(Topic, MoveTemp(Again), true);
		TestEqual(TEXT("still three INFOs"), Topic.Infos.Num(), 3);
		if (Topic.Infos.Num() == 3)
		{
			TestEqual(TEXT("re-linked behind a"), Topic.Infos[1].Id, FString(TEXT("c")));
			TestEqual(TEXT("the new record"), Topic.Infos[1].Text, FString(TEXT("re-linked")));
			TestEqual(TEXT("b moved on"), Topic.Infos[2].Id, FString(TEXT("b")));
		}
		FInfo Same;
		Same.Id = TEXT("b");
		Same.Prev = TEXT("a");
		Same.Text = TEXT("edited");
		MwDialogue::AddInfo(Topic, MoveTemp(Same), true);
		TestEqual(TEXT("the same PNAM replaces in place"), Topic.Infos[1].Id, FString(TEXT("c")));
		TestEqual(TEXT("b keeps its place"), Topic.Infos[2].Text, FString(TEXT("edited")));
		// A record with no PNAM that a later file adds goes to the front of the list (loaddial.cpp 116-117),
		// which is what the ring5 of the fixture does to the ring topic of the base file.
		FInfo Front;
		Front.Id = TEXT("d");
		Front.Text = TEXT("another file");
		MwDialogue::AddInfo(Topic, MoveTemp(Front), true);
		TestEqual(TEXT("the new record is in front"), Topic.Infos.Num(), 4);
		if (Topic.Infos.Num() == 4)
		{
			TestEqual(TEXT("front 0"), Topic.Infos[0].Id, FString(TEXT("d")));
			TestEqual(TEXT("front 1"), Topic.Infos[1].Id, FString(TEXT("a")));
			TestEqual(TEXT("front 2"), Topic.Infos[2].Id, FString(TEXT("c")));
			TestEqual(TEXT("front 3"), Topic.Infos[3].Id, FString(TEXT("b")));
		}
		// The same record of a first file is only appended, however: merge=false never moves anything.
		FDialogue FirstFile;
		FInfo Head;
		Head.Id = TEXT("a");
		FInfo Front2;
		Front2.Id = TEXT("d");
		MwDialogue::AddInfo(FirstFile, MoveTemp(Head), false);
		MwDialogue::AddInfo(FirstFile, MoveTemp(Front2), false);
		TestEqual(TEXT("a no-PNAM record of the first file stays at the end"), FirstFile.Infos.Num(), 2);
		if (FirstFile.Infos.Num() == 2)
		{
			TestEqual(TEXT("first file 0"), FirstFile.Infos[0].Id, FString(TEXT("a")));
			TestEqual(TEXT("first file 1"), FirstFile.Infos[1].Id, FString(TEXT("d")));
		}
	}

	// The speakers, the players and the states of the cases.
	TMap<FString, MwDialogueTest::FCase> Cases;
	const TArray<TSharedPtr<FJsonValue>> ExpSpeakers = Json->GetArrayField(TEXT("speakers"));
	const TArray<TSharedPtr<FJsonValue>> ExpPlayers = Json->GetArrayField(TEXT("players"));
	const TArray<TSharedPtr<FJsonValue>> ExpStates = Json->GetArrayField(TEXT("states"));
	TMap<FString, TSharedPtr<FJsonObject>> SpeakerRows;
	for (const TSharedPtr<FJsonValue>& Value : ExpSpeakers)
	{
		SpeakerRows.Add(Value->AsObject()->GetStringField(TEXT("key")), Value->AsObject());
	}
	TMap<FString, TSharedPtr<FJsonObject>> PlayerRows;
	for (const TSharedPtr<FJsonValue>& Value : ExpPlayers)
	{
		PlayerRows.Add(Value->AsObject()->GetStringField(TEXT("key")), Value->AsObject());
	}
	TMap<FString, TSharedPtr<FJsonObject>> StateRows;
	for (const TSharedPtr<FJsonValue>& Value : ExpStates)
	{
		StateRows.Add(Value->AsObject()->GetStringField(TEXT("key")), Value->AsObject());
	}

	// A person of the fixture: the NPC_ record of the row, read by ParseNpcBrief and made a speaker by
	// SpeakerFromNpc, is the speaker the Python Speaker.from_npc made.
	for (const TPair<FString, TSharedPtr<FJsonObject>>& Pair : SpeakerRows)
	{
		const TSharedPtr<FJsonObject> ExpSpeakerRow = Pair.Value;
		const FString Hex = ExpSpeakerRow->GetStringField(TEXT("npc_hex"));
		if (Hex.IsEmpty())
		{
			continue;   // the creature: no NPC_ record, the speaker says so itself
		}
		const FString Key = ExpSpeakerRow->GetStringField(TEXT("key"));
		const FNpcBrief* Npc = Npcs.FindByPredicate([&Key](const FNpcBrief& Rec) { return Rec.Id == Key; });
		if (!TestTrue(FString::Printf(TEXT("the NPC_ record of %s"), *Key), Npc != nullptr))
		{
			continue;
		}
		const int32 Disposition = static_cast<int32>(ExpSpeakerRow->GetNumberField(TEXT("disposition")));
		const FSpeaker Made = SpeakerFromNpc(*Npc, ExpSpeakerRow->GetStringField(TEXT("cell")), Disposition);
		const TSharedPtr<FJsonObject> Exp = ExpSpeakerRow->GetObjectField(TEXT("speaker"));
		TestEqual(Key + TEXT(" id"), Made.Id, Exp->GetStringField(TEXT("rec_id")));
		TestEqual(Key + TEXT(" race"), Made.Race, Exp->GetStringField(TEXT("race")));
		TestEqual(Key + TEXT(" class"), Made.Class, Exp->GetStringField(TEXT("class_name")));
		TestEqual(Key + TEXT(" faction"), Made.Faction, Exp->GetStringField(TEXT("faction")));
		TestEqual(Key + TEXT(" rank"), Made.Rank, static_cast<int32>(Exp->GetNumberField(TEXT("rank"))));
		TestEqual(Key + TEXT(" female"), Made.bFemale, Exp->GetBoolField(TEXT("female")));
		TestEqual(Key + TEXT(" cell"), Made.Cell, Exp->GetStringField(TEXT("cell")));
		TestEqual(Key + TEXT(" disposition"), Made.Disposition,
				  static_cast<int32>(Exp->GetNumberField(TEXT("disposition"))));
		TestEqual(Key + TEXT(" level"), Made.Level, static_cast<int32>(Exp->GetNumberField(TEXT("level"))));
		TestEqual(Key + TEXT(" reputation"), Made.Reputation, static_cast<int32>(Exp->GetNumberField(TEXT("reputation"))));
		TestEqual(Key + TEXT(" script"), Made.Script, Exp->GetStringField(TEXT("script")));
		TestEqual(Key + TEXT(" is npc"), Made.bIsNpc, Exp->GetBoolField(TEXT("is_npc")));
	}

	const TArray<TSharedPtr<FJsonValue>>* CaseValues = nullptr;
	if (!TestTrue(TEXT("cases"), Json->TryGetArrayField(TEXT("cases"), CaseValues) && CaseValues != nullptr))
	{
		return false;
	}
	for (const TSharedPtr<FJsonValue>& Value : *CaseValues)
	{
		const TSharedPtr<FJsonObject> Exp = Value->AsObject();
		if (!TestTrue(TEXT("case object"), Exp.IsValid()))
		{
			continue;
		}
		const FString Name = Exp->GetStringField(TEXT("name"));
		const TSharedPtr<FJsonObject>* SpeakerRow = SpeakerRows.Find(Exp->GetStringField(TEXT("speaker")));
		const TSharedPtr<FJsonObject>* PlayerRow = PlayerRows.Find(Exp->GetStringField(TEXT("player")));
		const TSharedPtr<FJsonObject>* StateRow = StateRows.Find(Exp->GetStringField(TEXT("state")));
		if (!TestTrue(Name + TEXT(" rows"), SpeakerRow && PlayerRow && StateRow))
		{
			continue;
		}
		const MwDialogueTest::FCase Made =
			MwDialogueTest::MakeCase((*SpeakerRow)->GetObjectField(TEXT("speaker")),
									 (*PlayerRow)->GetObjectField(TEXT("player")),
									 (*StateRow)->GetObjectField(TEXT("state")));

		// Every topic of the store through Filter::list and Filter::search, permissive and strict.
		const TArray<TSharedPtr<FJsonValue>>* TopicCases = nullptr;
		if (!TestTrue(Name + TEXT(" topics"), Exp->TryGetArrayField(TEXT("topics"), TopicCases)
										  && TopicCases != nullptr))
		{
			continue;
		}
		for (const TSharedPtr<FJsonValue>& TopicValue : *TopicCases)
		{
			const TSharedPtr<FJsonObject> ExpTopic = TopicValue->AsObject();
			if (!TestTrue(Name + TEXT(" topic object"), ExpTopic.IsValid()))
			{
				continue;
			}
			const FString TopicId = ExpTopic->GetStringField(TEXT("topic"));
			const FDialogue* Topic = Store.Topic(TopicId);
			if (!TestTrue(FString::Printf(TEXT("%s topic %s"), *Name, *TopicId), Topic != nullptr))
			{
				continue;
			}
			const FString Case = FString::Printf(TEXT("%s %s"), *Name, *TopicId);
			for (const bool bStrict : {false, true})
			{
				const FString Suffix = bStrict ? TEXT(" strict") : FString();
				const TCHAR* AllKey = bStrict ? TEXT("all_strict") : TEXT("all");
				const TCHAR* FirstKey = bStrict ? TEXT("first_strict") : TEXT("first");
				const TCHAR* SkippedKey = bStrict ? TEXT("unsupported_strict") : TEXT("unsupported");

				TMap<FString, int32> Unsupported;
				const TArray<const FInfo*> Infos =
					ListInfos(*Topic, Made.Speaker, Made.Player, Made.State, Unsupported, true, false, bStrict);
				const TArray<TSharedPtr<FJsonValue>>* ExpAll = nullptr;
				if (TestTrue(Case + TEXT(" all list") + Suffix,
							 ExpTopic->TryGetArrayField(AllKey, ExpAll) && ExpAll != nullptr))
				{
					MwDialogueTest::CheckIds(*this, Case + TEXT(" all") + Suffix, ExpAll, Infos);
				}
				MwDialogueTest::CheckUnsupported(*this, Case + TEXT(" unsupported") + Suffix,
												 ExpTopic->GetObjectField(SkippedKey), Unsupported);

				const FString ExpFirst = ExpTopic->GetStringField(FirstKey);
				const FInfo* First = Search(*Topic, Made.Speaker, Made.Player, Made.State, bStrict);
				if (ExpFirst.IsEmpty())
				{
					TestNull(Case + TEXT(" first") + Suffix, First);
				}
				else if (TestNotNull(Case + TEXT(" first") + Suffix, First))
				{
					TestEqual(Case + TEXT(" first") + Suffix, FString(First->Id), ExpFirst);
				}
			}
		}

		// The greetings startDialogue would give, permissive and strict, and what the plugin of the load order
		// adds to them.
		const TSharedPtr<FJsonObject> ExpGreetings = Exp->GetObjectField(TEXT("greetings"));
		for (const bool bStrict : {false, true})
		{
			const FString Suffix = bStrict ? TEXT(" strict") : FString();
			TMap<FString, int32> Unsupported;
			const TArray<FGreeting> Found =
				Greetings(Store, Made.Speaker, Made.Player, Made.State, Unsupported, true, bStrict);
			const TArray<TSharedPtr<FJsonValue>>* ExpAll = nullptr;
			if (TestTrue(Name + TEXT(" greetings list") + Suffix,
						 ExpGreetings->TryGetArrayField(bStrict ? TEXT("all_strict") : TEXT("all"), ExpAll)
						 && ExpAll != nullptr))
			{
				MwDialogueTest::CheckGreetings(*this, Name + TEXT(" greetings") + Suffix, ExpAll, Found);
			}
			MwDialogueTest::CheckUnsupported(*this, Name + TEXT(" greetings unsupported") + Suffix,
											 ExpGreetings->GetObjectField(
												 bStrict ? TEXT("unsupported_strict") : TEXT("unsupported")),
											 Unsupported);

			TMap<FString, int32> FirstUnsupported;
			const TArray<FGreeting> FirstRun =
				Greetings(Store, Made.Speaker, Made.Player, Made.State, FirstUnsupported, false, bStrict);
			const TArray<TSharedPtr<FJsonValue>>* ExpFirst = nullptr;
			if (TestTrue(Name + TEXT(" first greeting list") + Suffix,
						 ExpGreetings->TryGetArrayField(bStrict ? TEXT("first_strict") : TEXT("first"), ExpFirst)
						 && ExpFirst != nullptr))
			{
				if (ExpFirst->Num() == 0)
				{
					TestEqual(Name + TEXT(" no first greeting") + Suffix, FirstRun.Num(), 0);
				}
				else if (TestEqual(Name + TEXT(" one first greeting") + Suffix, FirstRun.Num(), 1)
						 && ExpFirst->Num() == 2)
				{
					TestEqual(Name + TEXT(" first greeting topic") + Suffix, FirstRun[0].Topic,
							  (*ExpFirst)[0]->AsString());
					TestEqual(Name + TEXT(" first greeting info") + Suffix, FString(FirstRun[0].Info->Id),
							  (*ExpFirst)[1]->AsString());
				}
			}
		}

		const TSharedPtr<FJsonObject> ExpMerged = Exp->GetObjectField(TEXT("merged_greetings"));
		{
			TMap<FString, int32> Unsupported;
			const TArray<FGreeting> Found =
				Greetings(Merged, Made.Speaker, Made.Player, Made.State, Unsupported, true, false);
			const TArray<TSharedPtr<FJsonValue>>* ExpAll = nullptr;
			if (TestTrue(Name + TEXT(" merged greetings list"),
						 ExpMerged->TryGetArrayField(TEXT("all"), ExpAll) && ExpAll != nullptr))
			{
				MwDialogueTest::CheckGreetings(*this, Name + TEXT(" merged greetings"), ExpAll, Found);
			}
			MwDialogueTest::CheckUnsupported(*this, Name + TEXT(" merged unsupported"),
											 ExpMerged->GetObjectField(TEXT("unsupported")), Unsupported);
		}
	}

	// One INFO of the fixture through every part of the filter, so a case that fails says which part it was.
	{
		const FDialogue* Ring = Store.Topic(TEXT("ring"));
		const FInfo* Ring2 = Ring->Infos.FindByPredicate([](const FInfo& Info) { return Info.Id == TEXT("ring2"); });
		if (!TestNotNull(TEXT("ring2"), Ring2))
		{
			return true;
		}
		FSpeaker Speaker;
		Speaker.Id = TEXT("fargoth");
		Speaker.Race = TEXT("Wood Elf");
		Speaker.Class = TEXT("Commoner");
		Speaker.Rank = -1;
		Speaker.Disposition = 50;
		Speaker.Level = 2;
		FPlayer Player;
		Player.Race = TEXT("Dark Elf");
		Player.Cell = TEXT("Seyda Neen");
		FState State;

		TestTrue(TEXT("the speaker of the INFO"), TestActor(*Ring2, Speaker));
		TestTrue(TEXT("the player of the scene"), TestPlayer(*Ring2, Player, Speaker));
		TestTrue(TEXT("the disposition of the speaker"), TestDisposition(*Ring2, Speaker));

		TArray<FString> Skipped;
		TestFalse(TEXT("no choice yet"), TestConditions(*Ring2, Speaker, Player, State, false, Skipped));
		TestEqual(TEXT("nothing was unanswered"), Skipped.Num(), 0);
		State.Choice = 2;
		TestFalse(TEXT("no ring in the inventory"), TestConditions(*Ring2, Speaker, Player, State, false, Skipped));
		Player.Items.Add(TEXT("ring_keley"), 1);
		TestTrue(TEXT("the ring is there"), TestConditions(*Ring2, Speaker, Player, State, false, Skipped));

		// isNpcOnly of selectwrapper.cpp: a creature passes a condition only an NPC can answer, an NPC of the id
		// the NotId rule names does not.
		FSpeaker Creature;
		Creature.Id = TEXT("mudcrab");
		Creature.Race = TEXT("Crab");
		Creature.bIsNpc = false;
		FSpeaker Same = Speaker;
		Same.Id = TEXT("svalk");
		const FInfo* Odd2 = Store.Topic(TEXT("odd topic"))
							   ->Infos.FindByPredicate([](const FInfo& Info) { return Info.Id == TEXT("odd2"); });
		if (TestNotNull(TEXT("odd2"), Odd2) && Odd2->Conditions.Num() >= 3)
		{
			const FCondition& NotId = Odd2->Conditions[2];
			TestEqual(TEXT("the rule of the NotId condition"), NotId.Function, FString(TEXT("Function_NotId")));
			FString Why;
			TestTrue(TEXT("a creature passes it"), TestCondition(NotId, Creature, Player, State, true, Why));
			TestEqual(TEXT("and reports nothing"), Why, FString());
			TestFalse(TEXT("an NPC of that id does not pass it in strict mode"),
					  TestCondition(NotId, Same, Player, State, true, Why));
			TestEqual(TEXT("and still reports nothing"), Why, FString());
		}
		// A script variable is answered since runtime step 23 portion 3 (Filter::testFunctionLocal): an actor that
		// names no script has no locals, so Function_Local fails for him; with a script that declares the name the
		// value the reference wrote - 0 while it wrote none - decides, and nothing is reported either way.
		const FInfo* Odd1 = Store.Topic(TEXT("odd topic"))
							   ->Infos.FindByPredicate([](const FInfo& Info) { return Info.Id == TEXT("odd1"); });
		if (TestNotNull(TEXT("odd1"), Odd1) && !Odd1->Conditions.IsEmpty())
		{
			// A conversation of the game knows the locals (FState::bLocalsKnown); without it the rule is unanswered.
			State.bLocalsKnown = true;
			FString Why;
			TestFalse(TEXT("no script, no local"),
					 TestCondition(Odd1->Conditions[0], Speaker, Player, State, false, Why));
			TestEqual(TEXT("and nothing is reported"), Why, FString());
			TestFalse(TEXT("strict mode answers it the same way"),
					  TestCondition(Odd1->Conditions[0], Speaker, Player, State, true, Why));
			TestEqual(TEXT("and still reports nothing"), Why, FString());

			FSpeaker Svalk = Speaker;
			Svalk.Id = TEXT("svalk");
			Svalk.Script = TEXT("svalk_topic");
			State.LocalTypes.Add(TEXT("nolore"), TEXT('s'));
			TestTrue(TEXT("the declared local of the script is 0"),
					 TestCondition(Odd1->Conditions[0], Svalk, Player, State, true, Why));
			TestEqual(TEXT("and nothing is reported for it"), Why, FString());
			const TMap<FString, double> Written{{TEXT("nolore"), 1.0}};
			State.Locals = &Written;
			TestFalse(TEXT("the value the reference wrote decides"),
					  TestCondition(Odd1->Conditions[0], Svalk, Player, State, true, Why));
			State.Locals = nullptr;
			State.bLocalsKnown = false;
			// The locals of the SCPT record of the load order, which is what a session fills FState.LocalTypes from.
			const TMap<FString, TCHAR>* Declared = Store.ScriptLocalsFor(TEXT("Svalk_Topic"));
			if (TestNotNull(TEXT("the SCPT record of the fixture declares its locals"), Declared))
			{
				TestTrue(TEXT("nolore is a short"),
						 Declared->Find(TEXT("nolore")) != nullptr && (*Declared->Find(TEXT("nolore"))) == TEXT('s'));
				TestTrue(TEXT("timer is a float"),
						 Declared->Find(TEXT("timer")) != nullptr && (*Declared->Find(TEXT("timer"))) == TEXT('f'));
				TestEqual(TEXT("and nothing else is declared"), Declared->Num(), 3);
			}
		}
	}

	/* The local conditions of a speaker whose SCPT record this run did not read (dialogue.py test_condition, and
	   filter.cpp testFunctionLocal 174-206): an actor that NAMES NO script has no locals at all, so Function_Local
	   fails and Function_NotLocal passes even when the locals are unknown; only a scripted actor leaves them
	   unanswered, which strict mode then rejects. */
	{
		FCondition Local;
		Local.Rule = TEXT("01473");
		Local.Type = TEXT("1");
		Local.Compare = TEXT("==");
		Local.Name = TEXT("nolore");
		Local.Function = TEXT("Function_Local");
		Local.SelectType = TEXT("numeric");
		Local.Value = 0.0;
		FCondition NotLocal = Local;
		NotLocal.Function = TEXT("Function_NotLocal");

		FSpeaker Scriptless;
		Scriptless.Id = TEXT("scriptless npc");
		FSpeaker Scripted = Scriptless;
		Scripted.Script = TEXT("svalk_topic");

		const FPlayer Nobody;
		const FState Unknown; // bLocalsKnown false: no SCPT record was read
		FString Why;
		TestFalse(TEXT("a scriptless speaker has no local, so Function_Local fails in strict mode"),
				  TestCondition(Local, Scriptless, Nobody, Unknown, true, Why));
		TestEqual(TEXT("and the filter answered it instead of reporting it"), Why, FString());
		TestTrue(TEXT("the same speaker passes Function_NotLocal in strict mode"),
				 TestCondition(NotLocal, Scriptless, Nobody, Unknown, true, Why));
		TestEqual(TEXT("and nothing is reported for it either"), Why, FString());

		TestFalse(TEXT("a scripted speaker with unknown locals fails Function_Local in strict mode"),
				  TestCondition(Local, Scripted, Nobody, Unknown, true, Why));
		TestEqual(TEXT("Function_Local is the unanswered function"), Why, FString(TEXT("Function_Local")));
		TestFalse(TEXT("Function_NotLocal is unanswered too, so strict mode rejects it"),
				  TestCondition(NotLocal, Scripted, Nobody, Unknown, true, Why));
		TestEqual(TEXT("Function_NotLocal is the unanswered function"), Why, FString(TEXT("Function_NotLocal")));
		TestTrue(TEXT("outside strict mode an unanswered local condition passes"),
				 TestCondition(Local, Scripted, Nobody, Unknown, false, Why));
		TestEqual(TEXT("and is still reported"), Why, FString(TEXT("Function_Local")));
	}

	// The rank of a faction the player never joined. Filter::testPlayer (filter.cpp:113-123) looks the faction up
	// in the map of the factions the player joined and closes the INFO when it is not there, and
	// Filter::getFactionRank answers -1 for it; a TMap::FindRef answers 0, the rank of the lowest recruit, which
	// opened the greeting INFO 2350315055279237208 of the chargen boat guard (DNAM "Imperial Legion", DATA pc_rank
	// -1, SCVR '01475' Function_FactionRankDiff <= 1 and SCVR '12sX0WearingLegionUni' Function_Global == 0).
	{
		FInfo LegionInfo;
		LegionInfo.Id = TEXT("2350315055279237208");
		LegionInfo.PcFaction = TEXT("Imperial Legion");
		FSpeaker Guard;
		Guard.Id = TEXT("chargen boat guard 1");
		Guard.Faction = TEXT("Imperial Legion");
		Guard.Rank = 1;
		FPlayer Nobody;
		TestFalse(TEXT("a player that never joined the faction of the INFO"), TestPlayer(LegionInfo, Nobody, Guard));
		FPlayer Officer;
		Officer.FactionRanks.Add(TEXT("imperial legion"), 0);
		TestTrue(TEXT("the lowest rank of that faction opens it"), TestPlayer(LegionInfo, Officer, Guard));

		// '01473' is Function_FactionRankDiff compared with '>=': the difference of a player that is in no faction
		// and of a rank 1 guard is -1 - 1 = -2, and not the -1 that a rank 0 player would answer.
		FCondition Diff;
		Diff.Rule = TEXT("01473");
		Diff.Function = TEXT("Function_FactionRankDiff");
		Diff.Compare = TEXT(">=");
		const FState Plain;
		FString UnsupportedFunction;
		Diff.Value = -2.0;
		TestTrue(TEXT("the rank difference reaches -2"),
				 TestCondition(Diff, Guard, Nobody, Plain, false, UnsupportedFunction));
		Diff.Value = -1.0;
		TestFalse(TEXT("and is not the -1 of a recruit"),
				  TestCondition(Diff, Guard, Nobody, Plain, false, UnsupportedFunction));
		Officer.FactionRanks.Add(TEXT("imperial legion"), 3);
		Diff.Value = 2.0;
		TestTrue(TEXT("an officer of rank 3 answers 3 - 1 = 2"),
				 TestCondition(Diff, Guard, Officer, Plain, false, UnsupportedFunction));
	}

	// The data check: what Fargoth greets the fixed character of the first scene with at journal index 0, the
	// answer the survey of tools/tes3tool/dialogue.py reports for Morrowind.esm.
	{
		const FString Morrowind = MwDialogueTest::MorrowindEsmPath();
		if (Morrowind.IsEmpty())
		{
			AddWarning(TEXT("no Morrowind.esm: the first scene is not checked against the game files"));
			return true;
		}
		FStore MorrowindStore;
		FString MorrowindError;
		TestTrue(TEXT("Morrowind.esm reads"), AddEsm(MorrowindStore, Morrowind, MorrowindError));
		TestEqual(TEXT("the DIAL records of Morrowind.esm"), MorrowindStore.Counts.FindRef(TEXT("dial")), 2358);
		TestEqual(TEXT("the INFO records of Morrowind.esm"), MorrowindStore.Counts.FindRef(TEXT("info")), 23693);
		TestEqual(TEXT("the topic records"), MorrowindStore.Counts.FindRef(TEXT("dial_topic")), 1698);
		TestEqual(TEXT("the journal records"), MorrowindStore.Counts.FindRef(TEXT("dial_journal")), 632);
		TestEqual(TEXT("the greeting records"), MorrowindStore.Counts.FindRef(TEXT("dial_greeting")), 10);

		// The person of the scene, from its NPC_ record.
		FNpcBrief Fargoth;
		FString NpcError;
		MwForEachEsmRecord(Morrowind, [&](const FMwEsmRecord& Rec) -> bool
		{
			if (Rec.Type == TEXT("NPC_"))
			{
				const FNpcBrief Brief = ParseNpcBrief(Rec);
				if (Brief.Id.Equals(TEXT("fargoth"), ESearchCase::IgnoreCase))
				{
					Fargoth = Brief;
					return false;
				}
			}
			return true;
		}, NpcError);
		TestEqual(TEXT("Fargoth's race"), Fargoth.Race, FString(TEXT("Wood Elf")));
		TestEqual(TEXT("Fargoth's class"), Fargoth.Class, FString(TEXT("Commoner")));
		TestEqual(TEXT("Fargoth has no faction"), Fargoth.Faction, FString());
		TestEqual(TEXT("Fargoth's level"), Fargoth.Level, 2);
		TestEqual(TEXT("Fargoth's base disposition"), Fargoth.Disposition, 50);

		const FSpeaker Speaker = SpeakerFromNpc(Fargoth, TEXT("Seyda Neen, Census Office"));
		TestEqual(TEXT("a factionless NPC has no rank"), Speaker.Rank, -1);
		FPlayer Player;
		Player.Race = TEXT("Dark Elf");
		Player.Cell = TEXT("Seyda Neen, Census Office");
		Player.Level = 1;
		const FState State;
		TMap<FString, int32> Unsupported;
		// Strict mode: only the INFOs whose conditions this filter really answers. The journal of a new player
		// holds nothing, so the index of MS_FargothRing is 0.
		const TArray<FGreeting> Found = Greetings(MorrowindStore, Speaker, Player, State, Unsupported, false, true);
		if (TestEqual(TEXT("one greeting of the scene"), Found.Num(), 1) && Found.Num() == 1)
		{
			TestEqual(TEXT("the greeting topic"), Found[0].Topic, FString(TEXT("Greeting 5")));
			TestEqual(TEXT("the greeting"), Found[0].Info->Id, FString(TEXT("31191105114705102")));
			TestEqual(TEXT("one condition"), Found[0].Info->Conditions.Num(), 1);
			if (!Found[0].Info->Conditions.IsEmpty())
			{
				const FCondition& Condition = Found[0].Info->Conditions[0];
				TestEqual(TEXT("the condition"), Condition.Function, FString(TEXT("Function_Journal")));
				TestEqual(TEXT("its compare"), Condition.Compare, FString(TEXT("==")));
				TestEqual(TEXT("its topic"), Condition.Name, FString(TEXT("MS_FargothRing")));
				TestEqual(TEXT("the journal index it asks for"), Condition.Value, 0.0);
			}
		}
		// The journal topic of that quest holds the two entries the survey reports.
		if (const FDialogue* Journal = MorrowindStore.Topic(TEXT("MS_FargothRing")))
		{
			TestEqual(TEXT("the journal topic is a journal"), Journal->TypeName, FString(TEXT("journal")));
			TestEqual(TEXT("two entries"), Journal->Infos.Num(), 2);
			TArray<int32> Indexes;
			for (const FInfo& Info : Journal->Infos)
			{
				Indexes.Add(Info.JournalIndex);
			}
			TestTrue(TEXT("index 10"), Indexes.Contains(10));
			TestTrue(TEXT("index 100"), Indexes.Contains(100));
		}
	}

	return true;
}
// Runtime step 28 portion 10: a creature can be the actor of a conversation. filter.cpp decides which INFO a
// creature gets: an INFO that names no actor is refused (filter.cpp:34-37), the rules of race, class, faction,
// rank and sex are skipped (filter.cpp:43-97), every disposition rule passes (filter.cpp:161-167), and a
// condition only an NPC can answer passes too (SelectWrapper::isNpcOnly, selectwrapper.cpp:257-277, read by
// filter.cpp:210-213). The conversation of a person is not changed by any of it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwDialogueCreatureTest, "MorrowindUE.Data.DialogueCreature", MW_TEST_FLAGS)

bool FMwDialogueCreatureTest::RunTest(const FString&)
{
	using namespace MwDialogue;

	const FString Morrowind = MwDialogueTest::MorrowindEsmPath();
	if (Morrowind.IsEmpty())
	{
		AddWarning(TEXT("no Morrowind.esm: the creature speaker is not checked against the game files"));
		return true;
	}
	FStore Store;
	FString Error;
	if (!TestTrue(TEXT("Morrowind.esm reads"), AddEsm(Store, Morrowind, Error)))
	{
		return false;
	}

	// The CREA record of the creature of the C2_Sunder route.
	FMwEsmCreature Dagoth;
	FString VisitError;
	MwForEachEsmRecord(Morrowind, [&](const FMwEsmRecord& Rec) -> bool
	{
		if (Rec.Type == TEXT("CREA"))
		{
			const FMwEsmCreature Creature = MwEsmCreatureOf(Rec);
			if (Creature.Id.Equals(TEXT("dagoth endus"), ESearchCase::IgnoreCase))
			{
				Dagoth = Creature;
				return false;
			}
		}
		return true;
	}, VisitError);
	if (!TestTrue(TEXT("the CREA record of dagoth endus is read"), !Dagoth.Id.IsEmpty()))
	{
		return false;
	}
	TestEqual(TEXT("the name of the record"), Dagoth.Name, FString(TEXT("Dagoth Endus")));
	TestTrue(TEXT("the SCRI of the record is parsed"), !Dagoth.Script.IsEmpty());

	const FSpeaker Creature = SpeakerFromCreature(Dagoth, TEXT("Endusal, Kagrenac's study"));
	TestEqual(TEXT("a creature is not an NPC"), Creature.bIsNpc, false);
	TestEqual(TEXT("the id of the speaker"), Creature.Id, FString(TEXT("dagoth endus")));
	TestEqual(TEXT("the name of the speaker"), Creature.Name, FString(TEXT("Dagoth Endus")));
	TestEqual(TEXT("the script of the speaker is the script of the record"), Creature.Script, Dagoth.Script);
	TestEqual(TEXT("a creature has no faction and no rank"), Creature.Rank, -1);
	TestEqual(TEXT("the level of the speaker is the NPDT level"), Creature.Level, Dagoth.Level);

	// The INFO of the route names the creature as its actor: the filter gives it to her.
	const FDialogue* Brandy = Store.Topic(TEXT("Dagoth brandy"));
	if (TestNotNull(TEXT("the topic Dagoth brandy"), Brandy))
	{
		const FInfo* Named = Brandy->Infos.FindByPredicate([](const FInfo& Info)
		{
			return Info.Id == TEXT("1077130385364227457");
		});
		if (TestNotNull(TEXT("the INFO of the route"), Named))
		{
			TestEqual(TEXT("the INFO names the creature"), Named->Actor, FString(TEXT("dagoth endus")));
			TestTrue(TEXT("the creature speaker of that INFO"), TestActor(*Named, Creature));
		}
		// An INFO that names no actor at all: filter.cpp:34-37 refuses it for a creature and gives it to a person.
		FInfo Generic;
		Generic.Id = TEXT("no-actor-info");
		TestFalse(TEXT("a creature does not answer an INFO that names no one"), TestActor(Generic, Creature));
		FSpeaker Person = Creature;
		Person.bIsNpc = true;
		TestTrue(TEXT("a person does, with everything else equal"), TestActor(Generic, Person));
		// The disposition of an INFO is not asked of a creature (filter.cpp:161-167).
		FInfo Wanted;
		Wanted.Id = TEXT("disposition test");
		Wanted.Actor = TEXT("dagoth endus");
		Wanted.Disposition = 90;
		TestTrue(TEXT("every disposition rule passes for a creature"), TestDisposition(Wanted, Creature));
		FSpeaker Cold = Creature;
		Cold.bIsNpc = true;
		Cold.Disposition = 30;
		TestFalse(TEXT("and not for a person of 30"), TestDisposition(Wanted, Cold));
	}

	// The conversation of a person is unchanged: Fargoth still greets the fixed character of the first scene.
	FNpcBrief Fargoth;
	MwForEachEsmRecord(Morrowind, [&](const FMwEsmRecord& Rec) -> bool
	{
		if (Rec.Type == TEXT("NPC_"))
		{
			const FNpcBrief Brief = ParseNpcBrief(Rec);
			if (Brief.Id.Equals(TEXT("fargoth"), ESearchCase::IgnoreCase))
			{
				Fargoth = Brief;
				return false;
			}
		}
		return true;
	}, VisitError);
	const FSpeaker Speaker = SpeakerFromNpc(Fargoth, TEXT("Seyda Neen, Census Office"));
	TestEqual(TEXT("a person is an NPC"), Speaker.bIsNpc, true);
	FPlayer Player;
	Player.Race = TEXT("Dark Elf");
	Player.Cell = TEXT("Seyda Neen, Census Office");
	FState State;
	TMap<FString, int32> Unsupported;
	const TArray<FGreeting> Found = Greetings(Store, Speaker, Player, State, Unsupported, false, true);
	TestEqual(TEXT("one greeting of the scene"), Found.Num(), 1);
	if (!Found.IsEmpty())
	{
		TestEqual(TEXT("the greeting topic"), Found[0].Topic, FString(TEXT("Greeting 5")));
	}
	return true;
}
