#include "Data/MwContent.h"
#include "Data/MwDialogue.h"
#include "Data/MwEsmReader.h"
#include "Data/MwJournal.h"
#include "Data/MwPlayer.h"
#include "Data/MwStartState.h"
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

// The journal of Data/MwJournal.h against the Python reference tools/tes3tool/journal.py, which writes
// runtime/cache/reports/journal_reference.json for one fixed scenario: the state config/start_after_chargen.json
// leaves after character creation, then `Journal, "MS_FargothRing", 10` on 16 Last Seed (Day 1), the same quest at
// 100 two game days later, and the answer of Fargoth to the topic "ring". The scenario is run on the C++ model -
// the entries with their INFO id and their day stamp, the quests with their index, finished flag and QSTN name,
// the topic entries, the date lines of journalviewmodel.cpp:249-266, the topic index and the runs of the sections
// with their links are compared with the model reference. Synthetic geometry is checked in MwBookTypesetterTest.
//
// The second test is stage 2 of this portion: the conversation itself writes the topic entry
// (DialogueManager::executeTopic, dialoguemanagerimp.cpp:315-330), and the journal of the world state is what it
// writes to.

namespace MwJournalTest
{
	static FString JsonString(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key)
	{
		FString Value;
		return Obj->TryGetStringField(Key, Value) ? Value : FString();
	}

	static int32 JsonInt(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Key)
	{
		double Value = 0.0;
		return Obj->TryGetNumberField(Key, Value) ? static_cast<int32>(Value) : 0;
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

	// The reports folder: <repo>/runtime/cache/reports, and the cache_dir of config/paths.json for a worktree
	// that has no runtime folder of its own (the same walk MwScriptFrameTest.cpp makes).
	static FString ReportPath(const FString& Name)
	{
		const FString Repo = FPaths::Combine(FPaths::ProjectDir(), TEXT(".."));
		const FString Direct = FPaths::Combine(Repo, TEXT("runtime"), TEXT("cache"), TEXT("reports"), Name);
		if (FPaths::FileExists(Direct))
		{
			return Direct;
		}
		FString Text;
		TSharedPtr<FJsonObject> Json;
		if (FFileHelper::LoadFileToString(Text, *FPaths::Combine(Repo, TEXT("config"), TEXT("paths.json")))
			&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) && Json.IsValid())
		{
			const FString Other = FPaths::Combine(Json->GetStringField(TEXT("cache_dir")), TEXT("reports"), Name);
			if (FPaths::FileExists(Other))
			{
				return Other;
			}
		}
		return FString();
	}

	static TSharedPtr<FJsonObject> LoadReport(FAutomationTestBase& Test, const FString& Path)
	{
		FString Text;
		TSharedPtr<FJsonObject> Root;
		if (!Test.TestTrue(TEXT("the reference file reads"),
			 FFileHelper::LoadFileToString(Text, *Path)
			 && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) && Root.IsValid()))
		{
			return nullptr;
		}
		return Root;
	}

	// The NPC_ record of one id (the walk MwDialogueSessionTest.cpp makes).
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

	// ------------------------------------------------------------------ the sections of a view

/* The view itself - the sections the window hands the typesetter - compared with what journal.py built:
	the kind of every section, the gap of the sectionBreak above it, its alignment, and the runs of it (one
    write call each) with their text, style and link. */
	static void CompareView(FAutomationTestBase& Test, const FString& Case, const TSharedPtr<FJsonObject>& JsonView,
							const MwJournal::FView& View)
	{
		const TArray<TSharedPtr<FJsonValue>>* Want = nullptr;
		if (!JsonView.IsValid() || !JsonView->TryGetArrayField(TEXT("view_sections"), Want) || Want == nullptr)
		{
			Test.AddError(Case + TEXT(": the reference has no view_sections"));
			return;
		}
		Test.TestEqual(Case + TEXT(" section count"), View.Num(), Want->Num());
		const int32 Count = FMath::Min(View.Num(), Want->Num());
		for (int32 S = 0; S < Count; ++S)
		{
			const TSharedPtr<FJsonObject> Section = (*Want)[S]->AsObject();
			const MwJournal::FSection& Have = View[S];
			const FString SectionCase = FString::Printf(TEXT("%s section %d"), *Case, S);
			if (!Section.IsValid())
			{
				continue;
			}
			Test.TestEqual(SectionCase + TEXT(" kind"), Have.Kind, JsonString(Section, TEXT("kind")));
			Test.TestEqual(SectionCase + TEXT(" gap"), Have.Gap, JsonInt(Section, TEXT("gap")));
			Test.TestEqual(SectionCase + TEXT(" align"), Have.Align, JsonString(Section, TEXT("align")));
			const TArray<TSharedPtr<FJsonValue>>* Runs = nullptr;
			Section->TryGetArrayField(TEXT("runs"), Runs);
			const int32 RunCount = Runs != nullptr ? Runs->Num() : 0;
			int32 HaveRuns = 0;
			for (const MwJournal::FRun& Run : Have.Runs)
			{
				if (!Run.bBreak)
				{
					++HaveRuns;
				}
			}
			Test.TestEqual(SectionCase + TEXT(" run count"), HaveRuns, RunCount);
			int32 R = 0;
			for (const MwJournal::FRun& Run : Have.Runs)
			{
				if (Run.bBreak || R >= RunCount)
				{
					continue;
				}
				const TSharedPtr<FJsonObject> WantRun = (*Runs)[R]->AsObject();
				const FString RunCase = FString::Printf(TEXT("%s run %d"), *SectionCase, R);
				if (WantRun.IsValid())
				{
					Test.TestEqual(RunCase + TEXT(" text"), Run.Text, JsonString(WantRun, TEXT("text")));
					Test.TestEqual(RunCase + TEXT(" style"), Run.Style, JsonString(WantRun, TEXT("style")));
					Test.TestEqual(RunCase + TEXT(" link"), Run.Link, JsonString(WantRun, TEXT("link")));
				}
				++R;
			}
		}
	}

	// The world state of a test: a game instance of its own, as MwScriptWorldTest.cpp makes one.
	static UMwWorldState* MakeWorldState(FAutomationTestBase& Test, UGameInstance*& OutInstance)
	{
		OutInstance = NewObject<UGameInstance>(GetTransientPackage());
		UMwWorldState* State = OutInstance ? NewObject<UMwWorldState>(OutInstance) : nullptr;
		if (!Test.TestNotNull(TEXT("the world state"), State))
		{
			return nullptr;
		}
		State->Clear();
		return State;
	}

	// The INFO of the topic that the reference picked for the answer of Fargoth: the first of his with no
	// condition (journal.py reference(), the note "topic_entry" of the file).
	static FString FargothRingInfo(const MwDialogue::FStore& Store)
	{
		for (const MwDialogue::FInfo* Info : Store.InfosOf(TEXT("ring")))
		{
			if (Info->Actor.ToLower() == TEXT("fargoth") && Info->Conditions.IsEmpty())
			{
				return Info->Id;
			}
		}
		return FString();
	}
}

// ------------------------------------------------------------------ the model and the views

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwJournalReferenceTest, "MorrowindUE.Data.MwJournal.Reference", MW_TEST_FLAGS)

bool FMwJournalReferenceTest::RunTest(const FString&)
{
	using namespace MwJournalTest;

	const FString Report = ReportPath(TEXT("journal_reference.json"));
	if (Report.IsEmpty())
	{
		AddWarning(TEXT("no runtime/cache/reports/journal_reference.json: the journal comparison is skipped. "
						"Write it with python tools/tes3tool/journal.py (the ue check does that)"));
		return true;
	}
	const TSharedPtr<FJsonObject> Root = LoadReport(*this, Report);
	if (!Root.IsValid())
	{
		return false;
	}

	const FString EsmPath = MorrowindEsmPath();
	if (!TestTrue(TEXT("Morrowind.esm is there"), !EsmPath.IsEmpty()))
	{
		return false;
	}
	FMwContent Content;
	FString ContentError;
	if (!TestTrue(TEXT("Morrowind.esm reads as content"), MwLoadContent(TArray<FString>{ EsmPath }, Content, ContentError)))
	{
		return false;
	}

	UGameInstance* Instance = nullptr;
	UMwWorldState* State = MakeWorldState(*this, Instance);
	if (State == nullptr)
	{
		return false;
	}
	FString StoreError;
	const MwDialogue::FStore* Store = State->DialogueStore(Content, StoreError);
	if (!TestNotNull(TEXT("the dialogue store of the load order"), Store))
	{
		return false;
	}

	// The clock of the scenario: 16 Last Seed, day 1 of the world (journal_reference.json "start"."date").
	const TSharedPtr<FJsonObject> StartDate = Root->GetObjectField(TEXT("start"))->GetObjectField(TEXT("date"));
	FMwGameTime Time;
	Time.Day = JsonInt(StartDate, TEXT("day_of_month"));
	Time.Month = JsonInt(StartDate, TEXT("month"));
	Time.Year = JsonInt(StartDate, TEXT("year"));
	Time.DaysPassed = JsonInt(StartDate, TEXT("days_passed"));
	State->SetGameClock(Time);
	TestEqual(TEXT("the month name of the clock"), MwJournal::MonthName(Content, Time.Month),
			  JsonString(StartDate, TEXT("month_name")));

	// The journal the state after character creation leaves, as the reference seeds it.
	FString StartError;
	const FMwStartState StartState = MwStartState::LoadFromRepository(StartError);
	if (!TestTrue(TEXT("config/start_after_chargen.json is there"), StartState.bValid))
	{
		return false;
	}
	for (const FMwStartJournal& Entry : StartState.Journal)
	{
		State->AddJournalEntry(*Store, Entry.Quest, Entry.Index, TEXT("player"));
	}

	// The ring quest: index 10 on the first day, 100 two game days later.
	TestTrue(TEXT("the entry at 10 is added"),
			 State->AddJournalEntry(*Store, TEXT("MS_FargothRing"), 10, TEXT("fargoth")).bAdded);
	const TSharedPtr<FJsonObject> Later = Root->GetObjectField(TEXT("start"))->GetObjectField(TEXT("later"));
	Time.Day = JsonInt(Later, TEXT("day_of_month"));
	Time.Month = JsonInt(Later, TEXT("month"));
	Time.DaysPassed = JsonInt(Later, TEXT("days_passed"));
	State->SetGameClock(Time);
	TestTrue(TEXT("the entry at 100 is added"),
			 State->AddJournalEntry(*Store, TEXT("MS_FargothRing"), 100, TEXT("fargoth")).bAdded);

	// The answer of Fargoth to "ring" (the topic entry of the scenario).
	const FString RingInfo = FargothRingInfo(*Store);
	if (!TestTrue(TEXT("Fargoth answers the topic ring"), !RingInfo.IsEmpty()))
	{
		return false;
	}
	State->AddTopicEntry(*Store, TEXT("ring"), RingInfo, TEXT("Fargoth"));

	const TSharedPtr<FJsonObject> Journal = Root->GetObjectField(TEXT("journal"));

	// -- the quests: index, finished, name, entries
	const TArray<TSharedPtr<FJsonValue>>* Quests = nullptr;
	if (TestTrue(TEXT("the reference lists its quests"),
		 Journal->TryGetArrayField(TEXT("quests"), Quests) && Quests != nullptr))
	{
		TestEqual(TEXT("as many quests"), State->JournalModel().Quests().Num(), Quests->Num());
		for (const TSharedPtr<FJsonValue>& Value : *Quests)
		{
			const TSharedPtr<FJsonObject> Quest = Value->AsObject();
			if (!Quest.IsValid())
			{
				continue;
			}
			const FString Id = JsonString(Quest, TEXT("id"));
			const TSharedPtr<MwJournal::FQuest> Got = State->JournalModel().QuestOf(Id);
			if (!TestNotNull(FString::Printf(TEXT("the journal knows %s"), *Id), Got.Get()))
			{
				continue;
			}
			TestEqual(Id + TEXT(" index"), Got->Index, JsonInt(Quest, TEXT("index")));
			TestEqual(Id + TEXT(" finished"), Got->bFinished, Quest->GetBoolField(TEXT("finished")));
			TestEqual(Id + TEXT(" name"), Got->Name(*Store), JsonString(Quest, TEXT("name")));
			const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
			if (Quest->TryGetArrayField(TEXT("entries"), Entries) && Entries != nullptr)
			{
				TestEqual(Id + TEXT(" entry count"), Got->Entries.Num(), Entries->Num());
				for (int32 I = 0; I < Entries->Num() && I < Got->Entries.Num(); ++I)
				{
					TestEqual(Id + FString::Printf(TEXT(" entry %d"), I), Got->Entries[I].InfoId,
							  (*Entries)[I]->AsString());
				}
			}
		}
	}

	// -- the entries of mJournal, with their day stamp and their date line
	const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
	if (TestTrue(TEXT("the reference lists its entries"),
		 Journal->TryGetArrayField(TEXT("entries"), Entries) && Entries != nullptr))
	{
		const TArray<MwJournal::FJournalEntry>& Got = State->JournalEntries();
		TestEqual(TEXT("as many journal entries"), Got.Num(), Entries->Num());
		for (int32 I = 0; I < Entries->Num() && I < Got.Num(); ++I)
		{
			const TSharedPtr<FJsonObject> Want = (*Entries)[I]->AsObject();
			if (!Want.IsValid())
			{
				continue;
			}
			const FString Case = FString::Printf(TEXT("entry %d"), I);
			TestEqual(Case + TEXT(" topic"), Got[I].Topic, JsonString(Want, TEXT("topic")));
			TestEqual(Case + TEXT(" info"), Got[I].InfoId, JsonString(Want, TEXT("info_id")));
			TestEqual(Case + TEXT(" text"), Got[I].Text, JsonString(Want, TEXT("text")));
			TestEqual(Case + TEXT(" day"), Got[I].Day, JsonInt(Want, TEXT("day")));
			TestEqual(Case + TEXT(" month"), Got[I].Month, JsonInt(Want, TEXT("month")));
			TestEqual(Case + TEXT(" day of month"), Got[I].DayOfMonth, JsonInt(Want, TEXT("day_of_month")));
			// The date line the book shows (journalviewmodel.cpp:249-266).
			TestEqual(Case + TEXT(" timestamp"), MwJournal::TimestampText(Got[I], Content),
					  JsonString(Want, TEXT("timestamp")));
		}
	}

	// -- the topic entries
	const TArray<TSharedPtr<FJsonValue>>* Topics = nullptr;
	if (TestTrue(TEXT("the reference lists its topics"),
		 Journal->TryGetArrayField(TEXT("topics"), Topics) && Topics != nullptr))
	{
		TestEqual(TEXT("as many journal topics"), State->JournalModel().Topics().Num(), Topics->Num());
		for (const TSharedPtr<FJsonValue>& Value : *Topics)
		{
			const TSharedPtr<FJsonObject> Topic = Value->AsObject();
			if (!Topic.IsValid())
			{
				continue;
			}
			const FString Id = JsonString(Topic, TEXT("id"));
			const TSharedPtr<MwJournal::FTopic> Got = State->JournalModel().TopicOf(Id);
			if (!TestNotNull(FString::Printf(TEXT("the journal has a topic %s"), *Id), Got.Get()))
			{
				continue;
			}
			const TArray<TSharedPtr<FJsonValue>>* TopicEntries = nullptr;
			if (!Topic->TryGetArrayField(TEXT("entries"), TopicEntries) || TopicEntries == nullptr)
			{
				continue;
			}
			TestEqual(Id + TEXT(" entry count"), Got->Entries.Num(), TopicEntries->Num());
			for (int32 I = 0; I < TopicEntries->Num() && I < Got->Entries.Num(); ++I)
			{
				const TSharedPtr<FJsonObject> Want = (*TopicEntries)[I]->AsObject();
				if (!Want.IsValid())
				{
					continue;
				}
				const FString Case = Id + FString::Printf(TEXT(" entry %d"), I);
				TestEqual(Case + TEXT(" info"), Got->Entries[I].InfoId, JsonString(Want, TEXT("info_id")));
				TestEqual(Case + TEXT(" actor"), Got->Entries[I].ActorName, JsonString(Want, TEXT("actor")));
				TestEqual(Case + TEXT(" text"), Got->Entries[I].Text, JsonString(Want, TEXT("text")));
			}
		}
	}

	// -- the views: the runs of the sections, with their links
	const TSharedPtr<FJsonObject> Views = Root->GetObjectField(TEXT("views"));
	CompareView(*this, TEXT("journal view"), Views->GetObjectField(TEXT("journal")),
				MwJournal::JournalSections(State->JournalModel(), *Store, Content));
	CompareView(*this, TEXT("topic index"), Views->GetObjectField(TEXT("topic_index")),
				MwJournal::TopicIndexSections(State->JournalModel()));
	CompareView(*this, TEXT("topic page"), Views->GetObjectField(TEXT("topic_page")),
				MwJournal::TopicPageSections(State->JournalModel(), *Store, Content, TEXT("ring")));
	// The quest page of the reference is asked by the quest id: a quest of Morrowind.esm has no QSTN name.
	const FString QuestId = TEXT("MS_FargothRing");
	CompareView(*this, TEXT("quest page"), Views->GetObjectField(TEXT("quest_page")),
				MwJournal::QuestPageSections(State->JournalModel(), *Store, Content, QuestId));
	TestEqual(TEXT("the quest list of Morrowind.esm is empty (no QSTN name)"),
			  MwJournal::QuestListSections(State->JournalModel(), *Store, true).Num(), 0);
	TestEqual(TEXT("and the list of all quests too"),
			  MwJournal::QuestListSections(State->JournalModel(), *Store, false).Num(), 0);

	// -- the topic list of a letter (the TopicsList widget of journalwindow.cpp)
	const TSharedPtr<FJsonObject> Lists = Root->GetObjectField(TEXT("lists"));
	if (Lists.IsValid())
	{
		const TSharedPtr<FJsonObject> TopicLists = Lists->GetObjectField(TEXT("topic_lists"));
		if (TopicLists.IsValid())
		{
			for (TCHAR Letter = TEXT('A'); Letter <= TEXT('Z'); ++Letter)
			{
				const FString Key = FString::Chr(Letter);
				const TArray<TSharedPtr<FJsonValue>>* Want = nullptr;
				if (!TopicLists->TryGetArrayField(Key, Want) || Want == nullptr)
				{
					continue;
				}
				const TArray<FString> Got = MwJournal::TopicListNames(State->JournalModel(), Letter);
				TestEqual(Key + TEXT(" topic list"), Got.Num(), Want->Num());
				for (int32 I = 0; I < Got.Num() && I < Want->Num(); ++I)
				{
					TestEqual(Key + FString::Printf(TEXT(" topic list %d"), I), Got[I], (*Want)[I]->AsString());
				}
			}
		}
	}

	return true;
}

// ------------------------------------------------------------------ the conversation writes the topic entry

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwJournalTopicEntryTest, "MorrowindUE.Data.MwJournal.TopicEntryFromDialogue",
								 MW_TEST_FLAGS)

bool FMwJournalTopicEntryTest::RunTest(const FString&)
{
	using namespace MwJournalTest;

	const FString EsmPath = MorrowindEsmPath();
	if (!TestTrue(TEXT("Morrowind.esm is there"), !EsmPath.IsEmpty()))
	{
		return false;
	}
	FMwContent Content;
	FString ContentError;
	if (!TestTrue(TEXT("Morrowind.esm reads as content"), MwLoadContent(TArray<FString>{ EsmPath }, Content, ContentError)))
	{
		return false;
	}

	UGameInstance* Instance = nullptr;
	UMwWorldState* State = MakeWorldState(*this, Instance);
	if (State == nullptr)
	{
		return false;
	}
	FString StoreError;
	const MwDialogue::FStore* Store = State->DialogueStore(Content, StoreError);
	if (!TestNotNull(TEXT("the dialogue store of the load order"), Store))
	{
		return false;
	}

	bool bFound = false;
	const MwDialogue::FNpcBrief Fargoth = MwJournalTest::ReadNpc(TArray<FString>{ EsmPath }, TEXT("fargoth"), bFound);
	if (!TestTrue(TEXT("the NPC_ record of Fargoth"), bFound))
	{
		return false;
	}

	const FMwPlayer Character = FMwPlayer::Default();
	FMwDialogueSession::FContext Context;
	Context.Store = Store;
	Context.Character = Character;
	Context.Player = MwJournalTest::FilterOf(Character, TEXT("Fargoth's House"));
	Context.Cell = TEXT("Fargoth's House");
	Context.World = State;
	Context.Content = &Content;
	Context.Globals = &State->GlobalValues();
	Context.ActorLocals = State->MutableScriptLocals(TEXT("fargoth"));
	// The player has heard about the ring: the greeting of the first scene makes it known in the game.
	State->LearnTopic(TEXT("ring"));

	FMwDialogueSession Session;
	if (!TestTrue(TEXT("Fargoth has a greeting"), Session.Start(TEXT("fargoth"), Fargoth, Context)))
	{
		return false;
	}
	// A greeting is not an answer to a topic: DialogueManager only writes the journal for a topic of type topic
	// (dialoguemanagerimp.cpp:315), so the journal of the world still has no topic at all.
	TestEqual(TEXT("the greeting wrote no topic entry"), State->JournalModel().Topics().Num(), 0);

	Session.AskTopic(TEXT("ring"));
	const TSharedPtr<MwJournal::FTopic> Topic = State->JournalModel().TopicOf(TEXT("ring"));
	if (!TestNotNull(TEXT("the answer to ring is in the journal"), Topic.Get()))
	{
		return false;
	}
	TestEqual(TEXT("one entry"), Topic->Entries.Num(), 1);
	if (Topic->Entries.Num() == 0)
	{
		return false;
	}
	// The INFO that answered is one of Fargoth's INFOs for the topic, and the actor is the name of his record
	// (Journal::addTopic, journalimp.cpp:124-131).
	const FString InfoId = Topic->Entries[0].InfoId;
	TestEqual(TEXT("the actor of the entry"), Topic->Entries[0].ActorName, Fargoth.Name);
	bool bOfTopic = false;
	for (const MwDialogue::FInfo* Info : Store->InfosOf(TEXT("ring")))
	{
		if (Info->Id == InfoId)
		{
			bOfTopic = true;
			TestEqual(TEXT("the text of the entry is the answer"), Topic->Entries[0].Text,
					  MwHypertext::FixDefines(Info->Text, Session.Variables(), /*bDialogue*/ true));
		}
	}
	TestTrue(TEXT("the entry names an INFO of the topic ring"), bOfTopic);

	// Topic::addEntry bails out on an INFO the topic already has (topic.cpp:21-35): asking again adds nothing.
	Session.AskTopic(TEXT("ring"));
	TestEqual(TEXT("asking again adds no entry"), State->JournalModel().TopicOf(TEXT("ring"))->Entries.Num(), 1);

	// The topic index and the topic page of the book show it. The index is the alphabet in two centred columns
	// (createLatinJournalIndex), and the letter of a topic is asked of the list widget.
	const MwJournal::FView Index = MwJournal::TopicIndexSections(State->JournalModel());
	TestEqual(TEXT("two index columns"), Index.Num(), 2);
	if (Index.Num() == 2)
	{
		TestEqual(TEXT("the first letter"), Index[0].Runs[0].Text, FString(TEXT("( A )")));
		TestEqual(TEXT("the second column starts at N"), Index[1].Runs[0].Text, FString(TEXT("( N )")));
		TestEqual(TEXT("and it is centred"), Index[1].Align, FString(TEXT("center")));
	}
	TestEqual(TEXT("the list of R holds ring"), MwJournal::TopicListNames(State->JournalModel(), TEXT('R')),
			  TArray<FString>{ TEXT("ring") });
	const MwJournal::FView Page = MwJournal::TopicPageSections(State->JournalModel(), *Store, Content,
															   TEXT("ring"));
	TestEqual(TEXT("the page of the topic has a title and the entry"), Page.Num(), 2);
	if (Page.Num() == 2)
	{
		TestEqual(TEXT("the title"), Page[0].Kind, FString(TEXT("title")));
		TestEqual(TEXT("of the topic"), Page[0].Runs[0].Text, FString(TEXT("ring")));
		// AddTopicEntry: the actor, `, "`, the text, and the closing quote (journalbooks.cpp:90-112).
		const MwJournal::FSection& Entry = Page[1];
		TestEqual(TEXT("the entry names who answered"), Entry.Runs[0].Text, Fargoth.Name);
		TestEqual(TEXT("and opens the quote"), Entry.Runs[1].Text, FString(TEXT(", \"")));
		TestEqual(TEXT("and closes it"), Entry.Runs.Last().Text, FString(TEXT("\"")));
	}

	// The reference file, when it is there: the same INFO answered the topic there too.
	const FString Report = ReportPath(TEXT("journal_reference.json"));
	if (Report.IsEmpty())
	{
		AddWarning(TEXT("no runtime/cache/reports/journal_reference.json: the topic entry is not compared with "
						"the reference"));
		return true;
	}
	const TSharedPtr<FJsonObject> Root = LoadReport(*this, Report);
	if (!Root.IsValid())
	{
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Topics = nullptr;
	if (!Root->GetObjectField(TEXT("journal"))->TryGetArrayField(TEXT("topics"), Topics) || Topics == nullptr
		|| Topics->Num() == 0)
	{
		AddError(TEXT("the reference has no topic entry"));
		return false;
	}
	const TSharedPtr<FJsonObject> WantTopic = (*Topics)[0]->AsObject();
	const TArray<TSharedPtr<FJsonValue>>* WantEntries = nullptr;
	if (!WantTopic.IsValid() || !WantTopic->TryGetArrayField(TEXT("entries"), WantEntries)
		|| WantEntries == nullptr || WantEntries->Num() == 0)
	{
		AddError(TEXT("the topic of the reference has no entry"));
		return false;
	}
	const TSharedPtr<FJsonObject> Want = (*WantEntries)[0]->AsObject();
	TestEqual(TEXT("the topic entry of the conversation is the one of the reference"), InfoId,
			  JsonString(Want, TEXT("info_id")));
	TestEqual(TEXT("with the same text"), Topic->Entries[0].Text, JsonString(Want, TEXT("text")));
	TestEqual(TEXT("and the same actor"), Topic->Entries[0].ActorName, JsonString(Want, TEXT("actor")));
	return true;
}
