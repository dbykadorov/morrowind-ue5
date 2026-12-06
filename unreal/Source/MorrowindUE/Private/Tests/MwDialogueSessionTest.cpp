#include "Data/MwContent.h"
#include "Data/MwDialogue.h"
#include "Data/MwEsmReader.h"
#include "Data/MwHypertext.h"
#include "Data/MwPlayer.h"
#include "World/MwDialogueSession.h"
#include "World/MwWorldState.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/MwTestUtil.h"

// The logic of a conversation (World/MwDialogueSession.cpp: startDialogue, executeTopic, questionAnswered,
// getAvailableTopics and addTopicsFromText of dialoguemanagerimp.cpp, plus the three dialogue instructions of a
// result script) against the steps tools/tes3tool/dialogue.py and hypertext.py give for the same records: the
// conversation with Fargoth of the first scene, on the synthetic DIAL, INFO and NPC_ records of
// tests/runtime_fixtures.py. The session is driven through IMwDialogueController, exactly as the dialogue window
// of portion 2 drives it.

namespace MwDialogueSessionTest
{
	static FString JsonString(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key)
	{
		FString Value;
		return Obj->TryGetStringField(Key, Value) ? Value : FString();
	}

	static const TCHAR* KindName(FMwDialogueEntry::EKind Kind)
	{
		switch (Kind)
		{
		case FMwDialogueEntry::EKind::Greeting: return TEXT("Greeting");
		case FMwDialogueEntry::EKind::Topic: return TEXT("Topic");
		case FMwDialogueEntry::EKind::Answer: return TEXT("Answer");
		case FMwDialogueEntry::EKind::Choice: return TEXT("Choice");
		default: return TEXT("Notice");
		}
	}

	// One history entry: its kind, its runs and the text they make.
	static void CheckEntry(FAutomationTestBase& Test, const FString& Case, const TSharedPtr<FJsonObject>& Exp,
						   const FMwDialogueEntry& Got)
	{
		Test.TestEqual(Case + TEXT(" kind"), FString(KindName(Got.Kind)), JsonString(Exp, TEXT("kind")));

		const TArray<TSharedPtr<FJsonValue>>* Runs = nullptr;
		if (Test.TestTrue(Case + TEXT(" runs"), Exp->TryGetArrayField(TEXT("runs"), Runs) && Runs != nullptr))
		{
			Test.TestEqual(Case + TEXT(" run count"), Got.Runs.Num(), Runs->Num());
			for (int32 i = 0; i < Runs->Num() && i < Got.Runs.Num(); ++i)
			{
				const TSharedPtr<FJsonObject> Run = (*Runs)[i]->AsObject();
				if (!Run.IsValid())
				{
					continue;
				}
				const FString WantTopic = JsonString(Run, TEXT("topic"));
				Test.TestEqual(FString::Printf(TEXT("%s run %d text"), *Case, i), Got.Runs[i].Text,
						   JsonString(Run, TEXT("text")));
				Test.TestEqual(FString::Printf(TEXT("%s run %d topic"), *Case, i), Got.Runs[i].Topic, WantTopic);
			}
		}

		FString Joined;
		for (const FMwDialogueRun& Run : Got.Runs)
		{
			Joined += Run.Text;
		}
		Test.TestEqual(Case + TEXT(" laid out text"), Joined, JsonString(Exp, TEXT("substituted")));
	}

	// One notice of the history: a run of plain text and nothing else.
	static TSharedPtr<FJsonObject> NoticeRow(const FString& Text)
	{
		TSharedPtr<FJsonObject> Notice = MakeShared<FJsonObject>();
		Notice->SetStringField(TEXT("kind"), TEXT("Notice"));
		Notice->SetStringField(TEXT("substituted"), Text);
		TSharedPtr<FJsonObject> Run = MakeShared<FJsonObject>();
		Run->SetStringField(TEXT("text"), Text);
		TArray<TSharedPtr<FJsonValue>> Runs;
		Runs.Add(MakeShared<FJsonValueObject>(Run));
		Notice->SetArrayField(TEXT("runs"), Runs);
		return Notice;
	}

	// The topics of the list and the buttons of a Choice.
	static void CheckLists(FAutomationTestBase& Test, const FString& Case, const TSharedPtr<FJsonObject>& Step,
						   const FMwDialogueView& View)
	{
		const TArray<TSharedPtr<FJsonValue>>* Topics = nullptr;
		if (Test.TestTrue(Case + TEXT(" topics"), Step->TryGetArrayField(TEXT("topics"), Topics) && Topics != nullptr))
		{
			Test.TestEqual(Case + TEXT(" topic count"), View.Topics.Num(), Topics->Num());
			for (int32 i = 0; i < Topics->Num() && i < View.Topics.Num(); ++i)
			{
				Test.TestEqual(FString::Printf(TEXT("%s topic %d"), *Case, i), View.Topics[i],
						   (*Topics)[i]->AsString());
			}
		}
		const TArray<TSharedPtr<FJsonValue>>* Choices = nullptr;
		if (Test.TestTrue(Case + TEXT(" choices"), Step->TryGetArrayField(TEXT("choices"), Choices)
										  && Choices != nullptr))
		{
			Test.TestEqual(Case + TEXT(" choice count"), View.Choices.Num(), Choices->Num());
			for (int32 i = 0; i < Choices->Num() && i < View.Choices.Num(); ++i)
			{
				const TSharedPtr<FJsonObject> Choice = (*Choices)[i]->AsObject();
				if (!Choice.IsValid())
				{
					continue;
				}
				Test.TestEqual(FString::Printf(TEXT("%s choice %d text"), *Case, i), View.Choices[i].Text,
						   JsonString(Choice, TEXT("text")));
				Test.TestEqual(FString::Printf(TEXT("%s choice %d number"), *Case, i), View.Choices[i].Number,
						   static_cast<int32>(Choice->GetNumberField(TEXT("number"))));
			}
		}
	}

	// The NPC_ record of one id, from the last file that carries it (dialogue.py read_npc_brief).
	static MwDialogue::FNpcBrief ReadNpc(TConstArrayView<FString> Paths, const FString& Id, bool& OutFound)
	{
		MwDialogue::FNpcBrief Found;
		OutFound = false;
		for (const FString& Path : Paths)
		{
			FString Error;
			MwForEachEsmRecord(Path, [&](const FMwEsmRecord& Rec) -> bool
			{
				if (Rec.Type == TEXT("NPC_"))
				{
					const MwDialogue::FNpcBrief Brief = MwDialogue::ParseNpcBrief(Rec);
					if (Brief.Id.Equals(Id, ESearchCase::IgnoreCase))
					{
						Found = Brief;
						OutFound = true;
					}
				}
				return true;
			}, Error);
		}
		return Found;
	}

	// Where the ESM of the data check is: <repo>/runtime/mw, and the Data Files folder of config/paths.json for
	// a worktree that has no runtime folder of its own (the same walk MwDialogueTest.cpp makes).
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
			const FString Other = FPaths::Combine(Json->GetStringField(TEXT("morrowind_data_path")),
												  TEXT("Morrowind.esm"));
			if (FPaths::FileExists(Other))
			{
				return Other;
			}
		}
		return FString();
	}

	// The fixed character of the first scene, as the fixture writes it: the character of config/player.json.
	static FMwPlayer CharacterOf(const TSharedPtr<FJsonObject>& Row)
	{
		FMwPlayer Character;
		Character.Name = JsonString(Row, TEXT("name"));
		Character.Race = JsonString(Row, TEXT("race"));
		Character.bFemale = Row->GetBoolField(TEXT("female"));
		Character.Class = JsonString(Row, TEXT("class"));
		Character.Level = static_cast<int32>(Row->GetNumberField(TEXT("level")));
		return Character;
	}

	static MwDialogue::FPlayer FilterOf(const FMwPlayer& Character, const FString& Cell)
	{
		MwDialogue::FPlayer Player;
		Player.Race = Character.Race;
		Player.Class = Character.Class;
		Player.bFemale = Character.bFemale;
		Player.Level = Character.Level;
		Player.Cell = Cell;
		for (const FMwPlayerFaction& Faction : Character.Factions)
		{
			Player.FactionRanks.Add(Faction.Id.ToLower(), Faction.Rank);
		}
		return Player;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwDialogueSessionTest, "MorrowindUE.World.DialogueSession", MW_TEST_FLAGS)

bool FMwDialogueSessionTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("dialogue_session.json"));
	if (!TestNotNull(TEXT("dialogue_session.json"), Json.Get()))
	{
		return false;
	}

	// The store of the load order: the dialogue ESM of the fixture and the plugin of the conversation, read one
	// after the other (merge=false for the first, true for the second).
	const TArray<FString> Paths = {
		FPaths::Combine(MwTest::FixtureDir(), Json->GetStringField(TEXT("esm"))),
		FPaths::Combine(MwTest::FixtureDir(), Json->GetStringField(TEXT("esm_session"))),
	};
	MwDialogue::FStore Store;
	FString Error;
	if (!TestTrue(TEXT("the two ESMs read"), MwDialogue::AddEsms(Store, Paths, Error)))
	{
		AddError(TEXT("dialogue store: ") + Error);
		return false;
	}

	bool bHaveNpc = false;
	const MwDialogue::FNpcBrief Fargoth = MwDialogueSessionTest::ReadNpc(Paths, Json->GetStringField(TEXT("actor")),
																		bHaveNpc);
	if (!TestTrue(TEXT("the NPC_ record of the actor"), bHaveNpc))
	{
		return false;
	}
	const TSharedPtr<FJsonObject> NpcRow = Json->GetObjectField(TEXT("npc"));
	TestEqual(TEXT("the name of the NPC"), Fargoth.Name, MwDialogueSessionTest::JsonString(NpcRow, TEXT("name")));
	TestEqual(TEXT("the race of the NPC"), Fargoth.Race, MwDialogueSessionTest::JsonString(NpcRow, TEXT("race")));
	TestEqual(TEXT("the class of the NPC"), Fargoth.Class, MwDialogueSessionTest::JsonString(NpcRow, TEXT("class")));
	TestEqual(TEXT("the level of the NPC"), Fargoth.Level,
			   static_cast<int32>(NpcRow->GetNumberField(TEXT("level"))));
	TestEqual(TEXT("the base disposition of the NPC"), Fargoth.Disposition,
			   static_cast<int32>(NpcRow->GetNumberField(TEXT("disposition"))));

	// The player: config/player.json describes the same character.
	const FMwPlayer Character = MwDialogueSessionTest::CharacterOf(Json->GetObjectField(TEXT("player")));
	const FString Cell = Json->GetStringField(TEXT("cell"));

	FMwDialogueSession::FContext Context;
	Context.Store = &Store;
	Context.Character = Character;
	Context.Player = MwDialogueSessionTest::FilterOf(Character, Cell);
	Context.Cell = Cell;
	Context.Disposition = -1;   // the base disposition of the NPC_ record

	/* Runtime step 24 portion 3: the conversation runs the result script of every INFO over the world of the
	   game, so the fixture gets one too - the same two ESMs as content, and a world state of its own. The
	   topics the scripts make known live in that state, which is also where the filter reads the journal and
	   the pack from. */
	FMwContent Content;
	FString ContentError;
	if (!TestTrue(TEXT("the two ESMs read as content"), MwLoadContent(Paths, Content, ContentError)))
	{
		AddError(TEXT("content: ") + ContentError);
		return false;
	}
	UGameInstance* Instance = NewObject<UGameInstance>(GetTransientPackage());
	UMwWorldState* State = Instance ? NewObject<UMwWorldState>(Instance) : nullptr;
	if (!TestNotNull(TEXT("the world state"), State))
	{
		return false;
	}
	State->Clear();
	State->SetPlayer(Character);
	Context.World = State;
	Context.Content = &Content;
	Context.Globals = &State->GlobalValues();
	Context.ActorLocals = State->MutableScriptLocals(Fargoth.Id);
	Context.KnownTopics = &State->MutableKnownTopics();

	FMwDialogueSession Session;
	if (!TestTrue(TEXT("the conversation opens"), Session.Start(Fargoth.Id, Fargoth, Context)))
	{
		return false;
	}

	// The %variables of a reply: the values of this player, this NPC_ record and this cell.
	const TSharedPtr<FJsonObject> Variables = Json->GetObjectField(TEXT("variables"));
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Variables->Values)
	{
		const TOptional<FString>* Got = Session.Variables().Values.Find(Pair.Key);
		if (!TestTrue(TEXT("variable " + Pair.Key) + TEXT(" is a name of fixDefines"), Got != nullptr))
		{
			continue;
		}
		if (Pair.Value->Type == EJson::Null)
		{
			TestFalse(TEXT("variable " + Pair.Key) + TEXT(" answers nothing"), Got->IsSet());
		}
		else
		{
			TestTrue(TEXT("variable " + Pair.Key) + TEXT(" has a value"), Got->IsSet());
			TestEqual(TEXT("variable " + Pair.Key), Got->GetValue(), Pair.Value->AsString());
		}
	}

	// The topics this actor answers.
	TArray<FString> ActorTopics = Session.ActorTopics();
	ActorTopics.StableSort([](const FString& Left, const FString& Right) { return MwHypertext::CiLess(Left, Right); });
	const TArray<TSharedPtr<FJsonValue>>* ExpActorTopics = nullptr;
	if (TestTrue(TEXT("actor topics"), Json->TryGetArrayField(TEXT("actor_topics"), ExpActorTopics)
										&& ExpActorTopics != nullptr))
	{
		TestEqual(TEXT("actor topic count"), ActorTopics.Num(), ExpActorTopics->Num());
		for (int32 i = 0; i < ExpActorTopics->Num() && i < ActorTopics.Num(); ++i)
		{
			TestEqual(FString::Printf(TEXT("actor topic %d"), i), ActorTopics[i], (*ExpActorTopics)[i]->AsString());
		}
	}

	// The steps: open, ask, ask, answer the Choice, say goodbye. Every step is one call of the controller, and
	// the view is read again after it, as the window does.
	const TArray<TSharedPtr<FJsonValue>>* Steps = nullptr;
	if (!TestTrue(TEXT("steps"), Json->TryGetArrayField(TEXT("steps"), Steps) && Steps != nullptr))
	{
		return false;
	}
	int32 History = 0;
	for (int32 i = 0; i < Steps->Num(); ++i)
	{
		const TSharedPtr<FJsonObject> Step = (*Steps)[i]->AsObject();
		if (!TestTrue(FString::Printf(TEXT("step %d object"), i), Step.IsValid()))
		{
			continue;
		}
		const FString Name = FString::Printf(TEXT("step %d %s"), i, *MwDialogueSessionTest::JsonString(Step, TEXT("action")));

		const FString Action = MwDialogueSessionTest::JsonString(Step, TEXT("action"));
		if (Action == TEXT("ask"))
		{
			Session.AskTopic(MwDialogueSessionTest::JsonString(Step, TEXT("topic")));
		}
		else if (Action == TEXT("choose"))
		{
			Session.Choose(static_cast<int32>(Step->GetNumberField(TEXT("number"))));
		}
		else if (Action == TEXT("goodbye"))
		{
			Session.Goodbye();
		}

		// The entries the step added: the title of the topic, what the actor said, and the notices.
		TArray<TSharedPtr<FJsonObject>> Expected;
		const TSharedPtr<FJsonObject>* Heading = nullptr;
		if (Step->TryGetObjectField(TEXT("heading"), Heading) && Heading != nullptr)
		{
			Expected.Add(*Heading);
		}
		const TSharedPtr<FJsonObject>* Entry = nullptr;
		if (Step->TryGetObjectField(TEXT("entry"), Entry) && Entry != nullptr)
		{
			Expected.Add(*Entry);
		}
		const TArray<TSharedPtr<FJsonValue>>* Learnt = nullptr;
		if (Step->TryGetArrayField(TEXT("learnt"), Learnt) && Learnt != nullptr)
		{
			for (const TSharedPtr<FJsonValue>& Topic : *Learnt)
			{
				Expected.Add(MwDialogueSessionTest::NoticeRow(FString::Printf(TEXT("known topic: %s"), *Topic->AsString())));
			}
		}

		TestEqual(Name + TEXT(" history count"), Session.View().History.Num(), History + Expected.Num());
		for (int32 j = 0; j < Expected.Num() && History + j < Session.View().History.Num(); ++j)
		{
			MwDialogueSessionTest::CheckEntry(*this, FString::Printf(TEXT("%s entry %d"), *Name, j), Expected[j],
											  Session.View().History[History + j]);
		}
		History = Session.View().History.Num();

		MwDialogueSessionTest::CheckLists(*this, Name, Step, Session.View());
		if (Action == TEXT("goodbye"))
		{
			TestTrue(Name + TEXT(" ends the conversation"), Session.View().bEnded);
		}
	}

	// The disposition the bar of the window shows: the script of the answer the player chose said
	// `moddisposition -5`, and since runtime step 24 portion 3 that is the base disposition of the person, which
	// the session reads back from the world after every reply (mwscript_statsextensions.cpp:699-715).
	TestEqual(TEXT("the bar shows the disposition the scripts left"), Session.View().Disposition,
			  Fargoth.Disposition - 5);
	TestEqual(TEXT("and the world agrees"), State->NpcDisposition(Fargoth.Id, Fargoth), Fargoth.Disposition - 5);

	// The result script of an INFO is no longer read by hand: the runner of World/MwScriptRunner.cpp runs it
	// over the world of the game (runtime step 24 portion 3), and Tests/MwScriptRunnerTest.cpp and
	// Tests/MwScriptWorldTest.cpp are where its instructions are checked.

	// The player of the settings file: the character of the first scene, and the same when the file is missing.
	{
		FMwPlayer Player = FMwPlayer::Default();
		FString PlayerError;
		bool bUsedDefault = false;
		// The committed example: config/player.json is local to a machine and not in git (step 23).
		const FString Config = FPaths::Combine(FPaths::ProjectDir(), TEXT(".."), TEXT("config"), TEXT("player.example.json"));
		if (TestTrue(TEXT("config/player.example.json reads"),
					  MwPlayer::LoadConfig(Config, Player, PlayerError, &bUsedDefault)))
		{
			const TSharedPtr<FJsonObject> Row = Json->GetObjectField(TEXT("player"));
			TestFalse(TEXT("the settings file was there"), bUsedDefault);
			TestEqual(TEXT("the name of the player"), Player.Name,
					   MwDialogueSessionTest::JsonString(Row, TEXT("name")));
			TestEqual(TEXT("the race of the player"), Player.Race,
					   MwDialogueSessionTest::JsonString(Row, TEXT("race")));
			TestEqual(TEXT("the sex of the player"), Player.bFemale, Row->GetBoolField(TEXT("female")));
			TestEqual(TEXT("the class of the player"), Player.Class,
					   MwDialogueSessionTest::JsonString(Row, TEXT("class")));
			TestEqual(TEXT("the level of the player"), Player.Level,
					   static_cast<int32>(Row->GetNumberField(TEXT("level"))));
			TestEqual(TEXT("the factions of the player"), Player.Factions.Num(), 0);
			TestEqual(TEXT("no faction, no rank"), Player.RankIn(TEXT("Thieves Ref Guild")), -1);
		}

		// A file that is not there is the default character, not an error.
		FMwPlayer Missing;
		FString MissingError;
		bool bMissingDefault = false;
		TestTrue(TEXT("a missing settings file is not an error"),
				  MwPlayer::LoadConfig(FPaths::Combine(MwTest::FixtureDir(), TEXT("nope.json")), Missing,
									   MissingError, &bMissingDefault));
		TestTrue(TEXT("the default character was used"), bMissingDefault);
		TestEqual(TEXT("the default name"), Missing.Name, FMwPlayer::Default().Name);
		TestEqual(TEXT("the default race"), Missing.Race, FString(TEXT("Dark Elf")));
		TestFalse(TEXT("the default sex"), Missing.bFemale);
		TestEqual(TEXT("the default level"), Missing.Level, 1);

		// A faction list of ids and of objects.
		FMwPlayer Guild;
		FString GuildError;
		const FString Text = TEXT("{\"name\": \"Terun\", \"sex\": \"female\", \"factions\": "
								  "[\"Thieves Ref Guild\", {\"id\": \"Fighters Guild\", \"rank\": 3}]}");
		TSharedPtr<FJsonObject> Root;
		if (TestTrue(TEXT("the shape of a settings file parses"),
					  FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) && Root.IsValid()))
		{
			// The same fields LoadConfig reads, written to a file the reader can open.
			const FString Path = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("player_factions.json"));
			FString Serialized;
			TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Serialized);
			FJsonSerializer::Serialize(Root.ToSharedRef(), Writer);
			if (TestTrue(TEXT("the file with factions is written"), FFileHelper::SaveStringToFile(Serialized, *Path)))
			{
				TestTrue(TEXT("it reads"), MwPlayer::LoadConfig(Path, Guild, GuildError));
				TestTrue(TEXT("the sex of the file"), Guild.bFemale);
				TestEqual(TEXT("two factions"), Guild.Factions.Num(), 2);
				TestEqual(TEXT("the rank of a plain id"), Guild.RankIn(TEXT("thieves ref guild")), 0);
				TestEqual(TEXT("the rank of an object"), Guild.RankIn(TEXT("Fighters Guild")), 3);
				IFileManager::Get().Delete(*Path);
			}
		}
	}

	// Check that the displayed greeting comes from the installed ESM and that it teaches the expected topic.
	{
		const FString Morrowind = MwDialogueSessionTest::MorrowindEsmPath();
		if (Morrowind.IsEmpty())
		{
			AddWarning(TEXT("no Morrowind.esm: the greeting of the first scene is not checked against the game files"));
			return true;
		}
		MwDialogue::FStore MorrowindStore;
		FString StoreError;
		if (!TestTrue(TEXT("Morrowind.esm reads"), MwDialogue::AddEsm(MorrowindStore, Morrowind, StoreError)))
		{
			return false;
		}
		bool bFound = false;
		const TArray<FString> One{Morrowind};
		const MwDialogue::FNpcBrief RealFargoth =
			MwDialogueSessionTest::ReadNpc(One, TEXT("fargoth"), bFound);
		if (!TestTrue(TEXT("the NPC_ record of Fargoth"), bFound))
		{
			return false;
		}

		FMwDialogueSession::FContext RealContext;
		RealContext.Store = &MorrowindStore;
		RealContext.Character = FMwPlayer::Default();
		RealContext.Player = MwDialogueSessionTest::FilterOf(RealContext.Character, TEXT("Seyda Neen, Census Office"));
		RealContext.Cell = TEXT("Seyda Neen, Census Office");
		FMwDialogueSession Real;
		if (!TestTrue(TEXT("Fargoth has a greeting"), Real.Start(TEXT("fargoth"), RealFargoth, RealContext)))
		{
			return false;
		}
		// The greeting, and the notice of the one topic of its text Fargoth answers about ("imperial" is a topic
		// of Morrowind.esm too, but he has no answer for it, so addTopicsFromText leaves it out).
		TestEqual(TEXT("the greeting of the first scene"), Real.View().History.Num(), 2);
		if (Real.View().History.Num() > 0)
		{
			FString Said;
			for (const FMwDialogueRun& Run : Real.View().History[0].Runs)
			{
				Said += Run.Text;
			}
			TArray<MwHypertext::FMarkupSpan> GreetingSpans;
			bool bGreetingFound = false;
			for (const MwDialogue::FDialogue* Greeting : MorrowindStore.TopicsOfType(TEXT("greeting")))
			{
				if (!Greeting)
					continue;
				for (const MwDialogue::FInfo& Info : Greeting->Infos)
				{
					if (Info.bDeleted || Info.Text.IsEmpty())
						continue;
					GreetingSpans.Reset();
					if (MwHypertext::StripTopicMarkup(Info.Text, GreetingSpans) == Said)
					{
						bGreetingFound = true;
						break;
					}
				}
				if (bGreetingFound)
					break;
			}
			TestTrue(TEXT("the displayed greeting comes from the installed ESM"), bGreetingFound);
		}
		if (Real.View().History.Num() > 1)
		{
			FString Notice;
			for (const FMwDialogueRun& Run : Real.View().History[1].Runs)
			{
				Notice += Run.Text;
			}
			TestEqual(TEXT("the topic the greeting makes known"), Notice, FString(TEXT("known topic: ring")));
		}
		// The greeting mentions the ring, and Fargoth answers about it: the window can offer it.
		TestEqual(TEXT("the ring is the topic of the list"), Real.View().Topics.Num(), 1);
		if (!Real.View().Topics.IsEmpty())
		{
			TestEqual(TEXT("the topic of the list"), Real.View().Topics[0], FString(TEXT("ring")));
		}
	}
	return true;
}

/* Runtime step 28 portion 6b: the cell the dialogue filter compares an ANAM cell or a Function_NotCell name
   with is the NAME of the cell, not its key. World::getCellName of vendor/OpenMW-src mwworld_worldimp.cpp:680-691:
   the name of the cell record for an interior and for an exterior that carries one, the name of the region for an
   exterior without a name, and the GMST sDefaultCellname when neither is in the load order. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwDialogueCellNameTest, "MorrowindUE.World.DialogueCellName", MW_TEST_FLAGS)

bool FMwDialogueCellNameTest::RunTest(const FString&)
{
	FMwContent Content;

	// An interior: the key is its lower-cased name, the record holds the name the game shows.
	FMwContentCell Yurt;
	Yurt.Name = TEXT("Zainab Camp, Ababael Timsar-Dadisun's Yurt");
	Content.Interiors.Add(TEXT("zainab camp, ababael timsar-dadisun's yurt"), Yurt);
	TestEqual(TEXT("the name of an interior"),
			FMwDialogueSession::CellNameOf(Content, TEXT("zainab camp, ababael timsar-dadisun's yurt")),
			Yurt.Name);

	// An exterior that carries a name of its own: 13,-8 is "Zainab Camp".
	FMwContentCell Camp;
	Camp.Name = TEXT("Zainab Camp");
	Content.Exteriors.Add(FIntPoint(13, -8), Camp);
	TestEqual(TEXT("the name of a named exterior"), FMwDialogueSession::CellNameOf(Content, TEXT("13,-8")),
			FString(TEXT("Zainab Camp")));

	// An exterior with no name: the name of its region. The RGNN subrecord of the CELL header gives the region.
	FMwContentCell Bare;
	Bare.Header = FMwEsmRecord{ TEXT("CELL"), 0, { 'R', 'G', 'N', 'N', 7, 0, 0, 0, 't', 'e', 'l', ' ', 'v', 'o', 's' }, 0 };
	Content.Exteriors.Add(FIntPoint(13, -9), Bare);
	FMwEsmRegion TelVos;
	TelVos.Id = TEXT("tel vos");
	TelVos.Name = TEXT("Tel Vos");
	Content.Regions.Add(TEXT("tel vos"), TelVos);
	TestEqual(TEXT("the name of an unnamed exterior is the name of its region"),
			FMwDialogueSession::CellNameOf(Content, TEXT("13,-9")), FString(TEXT("Tel Vos")));

	// Neither the cell nor its region is known: the GMST sDefaultCellname.
	FMwEsmGmst DefaultCell;
	DefaultCell.Name = TEXT("sdefaultcellname");
	DefaultCell.Type = TEXT('s');
	DefaultCell.Text = TEXT("Unknown Cell");
	Content.Gmsts.Add(TEXT("sdefaultcellname"), DefaultCell);
	TestEqual(TEXT("the name of a cell with no record and no region"),
			FMwDialogueSession::CellNameOf(Content, TEXT("7,7")), FString(TEXT("Unknown Cell")));

	/* The filter of Data/MwDialogue.h compares the ANAM cell of an INFO as a case-blind prefix of that name: the
	   INFO of "Zainab Camp" answers in 13,-8 and not in the region of an unnamed cell. */
	TestTrue(TEXT("the ANAM cell matches the name of the exterior"),
			MwDialogue::CellMatches(FMwDialogueSession::CellNameOf(Content, TEXT("13,-8")), TEXT("zainab camp")));
	TestFalse(TEXT("the ANAM cell does not match a cell the actor is not in"),
			MwDialogue::CellMatches(FMwDialogueSession::CellNameOf(Content, TEXT("13,-9")), TEXT("zainab camp")));
	return true;
}

/* Runtime step 28 portion 8: the key of an interior of the scene is the FILE of its cell (AMwCell::CellKey of
   World/MwCell.h:63, "interior/ghostgate_tower_of_dusk_eaab2312.cell.json"), while the ANAM cell of an INFO
   (filter.cpp:137-146) is the NAME of the cell. UMwWorldSubsystem::InteriorNames - the table the scene index fills
   through SetInteriorNames - is the only source of the pair file -> name, and both callers of a conversation
   (Game/MwActivate.cpp and World/MwQuestRun.cpp) ask UMwWorldSubsystem::DialogueCellName for it. The rule itself
   lives in FMwDialogueSession::CellNameOf, next to the exterior/region/GMST rule of World::getCellName, so the
   dialogue side has one place that turns a key into the name the filter compares. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwDialogueInteriorCellNameTest, "MorrowindUE.World.DialogueInteriorCellName", MW_TEST_FLAGS)

bool FMwDialogueInteriorCellNameTest::RunTest(const FString&)
{
	const FString File = TEXT("interior/ghostgate_tower_of_dusk_eaab2312.cell.json");
	const FString Name = TEXT("Ghostgate, Tower of Dusk");

	FMwContent Content;
	FMwContentCell Ghostgate;
	Ghostgate.Name = Name;
	Content.Interiors.Add(TEXT("ghostgate, tower of dusk"), Ghostgate);
	FMwContentCell Camp;
	Camp.Name = TEXT("Zainab Camp");
	Content.Exteriors.Add(FIntPoint(13, -8), Camp);

	TMap<FString, FString> InteriorFiles;
	InteriorFiles.Add(File, Name);

	TestEqual(TEXT("the file key of an interior gives the name of its cell record"),
			FMwDialogueSession::CellNameOf(Content, File, InteriorFiles), Name);
	TestEqual(TEXT("the name of the file is read the same way as the key of a cell record"),
			FMwDialogueSession::CellNameOf(Content, Name, InteriorFiles), Name);

	/* The INFO of the topic "inside the Ghostfence" (C0_Act_C_Expo step 3) has the ANAM cell "Ghostgate": it
	   answers in "Ghostgate, Tower of Dusk" and not in the file of that cell. */
	TestTrue(TEXT("the ANAM cell 'Ghostgate' matches the interior 'Ghostgate, Tower of Dusk'"),
			MwDialogue::CellMatches(FMwDialogueSession::CellNameOf(Content, File, InteriorFiles), TEXT("ghostgate")));
	TestFalse(TEXT("the file key alone matches nothing"),
			MwDialogue::CellMatches(FMwDialogueSession::CellNameOf(Content, File), TEXT("ghostgate")));

	// An exterior key is not in the table and still reads as before; a file the table does not know keeps its key.
	TestEqual(TEXT("an exterior key is not changed by the interior table"),
			FMwDialogueSession::CellNameOf(Content, TEXT("13,-8"), InteriorFiles), FString(TEXT("Zainab Camp")));
	TestEqual(TEXT("a cell file the index does not name keeps its key"),
			FMwDialogueSession::CellNameOf(Content, TEXT("interior/unknown_deadbeef.cell.json"), InteriorFiles),
			FString(TEXT("interior/unknown_deadbeef.cell.json")));

	/* The conversation itself: the greeting of the INFO whose ANAM cell is "Ghostgate" passes when the context is
	   opened with the name the world subsystem gives for the file of the cell, and fails with the file key alone. */
	MwDialogue::FStore Store;
	MwDialogue::FDialogue Greeting;
	Greeting.Id = TEXT("greeting 0");
	Greeting.Type = MwDialogue::TypeGreeting;
	Greeting.TypeName = TEXT("greeting");
	MwDialogue::FInfo Info;
	Info.Id = TEXT("19737113301854929492");
	Info.Cell = TEXT("ghostgate");
	Info.Text = TEXT("The Ghostfence keeps the daedra out of the Tower of Dusk.");
	Greeting.Infos.Add(Info);
	Store.Topics.Add(Greeting.Id, Greeting);
	Store.Order.Add(Greeting.Id);

	MwDialogue::FNpcBrief Npc;
	Npc.Id = TEXT("buoyant armiger_wander");
	Npc.Name = TEXT("Buoyant Armiger");

	FMwDialogueSession::FContext Context;
	Context.Store = &Store;
	Context.Content = &Content;
	Context.Cell = Name;
	FMwDialogueSession Session;
	TestTrue(TEXT("the greeting of the cell 'Ghostgate' answers in the interior of Ghostgate, Tower of Dusk"),
			Session.Start(TEXT("buoyant armiger_wander"), Npc, Context));

	Context.Cell = File;
	FMwDialogueSession Unresolved;
	TestFalse(TEXT("the file key of the interior is not the name the ANAM cell compares"),
			Unresolved.Start(TEXT("buoyant armiger_wander"), Npc, Context));
	return true;
}
