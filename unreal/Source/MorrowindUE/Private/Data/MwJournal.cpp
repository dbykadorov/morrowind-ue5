#include "Data/MwJournal.h"

#include "Data/MwContent.h"

namespace MwJournal
{
namespace
{
	// The key of a topic or a quest in the containers of the journal: lower-cased, which is what
	// DialogueManager::executeTopic hands Journal::addTopic (dialoguemanagerimp.cpp:327).
	FString KeyOf(const FString& TopicId) { return TopicId.ToLower(); }

	/* The order of `std::map<std::string, ...>` (journalimp.hpp:14-15): ascending by the bytes of the key, and
	the keys of the journal are lower-cased (Journal::getQuest / getTopic are handed the lower-cased topic id,
	and journalimp.cpp:282 inserts `record.mTopic`). FString's own operator< is not that - it goes through the
	locale-aware comparison of the engine - so the byte order is spelled out here. Every walk over the quests and
	the topics (the quest list, the topic index, the keyword search that makes the links of a text) follows it. */
	int32 CompareKeys(const FString& A, const FString& B)
	{
		const int32 Num = FMath::Min(A.Len(), B.Len());
		for (int32 I = 0; I < Num; ++I)
		{
			const uint8 Ca = static_cast<uint8>(A[I]);
			const uint8 Cb = static_cast<uint8>(B[I]);
			if (Ca != Cb)
			{
				return Ca < Cb ? -1 : 1;
			}
		}
		if (A.Len() == B.Len())
		{
			return 0;
		}
		return A.Len() < B.Len() ? -1 : 1;
	}

	// The place a new quest or topic of that key goes to: the position std::map's insert would give it.
	template <typename T>
	void InsertByKey(TArray<TSharedPtr<T>>& List, const TSharedPtr<T>& Item)
	{
		int32 At = 0;
		while (At < List.Num() && CompareKeys(List[At]->Key, Item->Key) < 0)
		{
			++At;
		}
		List.Insert(Item, At);
	}

	// Topic::Topic (topic.cpp:13-16): the name of a topic is the id of its DIAL record.
	FString StoreTopicId(const MwDialogue::FStore& Store, const FString& TopicId)
	{
		const MwDialogue::FDialogue* Found = Store.Topic(TopicId);
		return Found != nullptr ? Found->Id : TopicId;
	}

	// The loop of Entry::Entry (journalentry.cpp:21-36) and of Quest::addEntry (quest.cpp:64-66).
	const MwDialogue::FInfo* FindInfo(const MwDialogue::FStore& Store, const FString& TopicId,
									  const FString& InfoId)
	{
		const MwDialogue::FDialogue* Topic = Store.Topic(TopicId);
		if (Topic == nullptr)
		{
			return nullptr;
		}
		for (const MwDialogue::FInfo& Info : Topic->Infos)
		{
			if (Info.Id == InfoId)
			{
				return &Info;
			}
		}
		return nullptr;
	}

	FSection MakeSection(const FString& Kind, TArray<FRun>&& Runs, int32 Gap = SectionGap,
						 const FString& Align = TEXT("left"))
	{
		FSection Section;
		Section.Kind = Kind;
		Section.Runs = MoveTemp(Runs);
		Section.Gap = Gap;
		Section.Align = Align;
		return Section;
	}

	FRun MakeRun(const FString& Text, const FString& Style, const FString& Link = FString())
	{
		FRun Run;
		Run.Text = Text;
		Run.Style = Style;
		Run.Link = Link;
		return Run;
	}

	FRun BreakRun()
	{
		FRun Run;
		Run.bBreak = true;
		return Run;
	}

	// visitSpans of a journal entry: the text with the logged topics as links
	// (journalviewmodel.cpp:96-140, MwHypertext::JournalRuns).
	void AddBodyRuns(TArray<FRun>& Runs, const FString& Text, TConstArrayView<FString> LoggedTopics)
	{
		for (const MwHypertext::FRun& Run : MwHypertext::JournalRuns(Text, LoggedTopics))
		{
			Runs.Add(MakeRun(Run.Text, Run.Topic.IsEmpty() ? TEXT("body") : TEXT("link"), Run.Topic));
		}
	}

	// One journal entry as AddJournalEntry writes it (journalbooks.cpp:62-87): the date line in the header
	// style, a line break, the text, and the sectionBreak (30) that goes above the next section.
	FSection EntrySection(const FJournalEntry& Entry, const FMwContent& Content,
						 TConstArrayView<FString> LoggedTopics)
	{
		TArray<FRun> Runs;
		Runs.Add(MakeRun(TimestampText(Entry, Content), TEXT("header")));
		Runs.Add(BreakRun());
		AddBodyRuns(Runs, Entry.Text, LoggedTopics);
		return MakeSection(TEXT("entry"), MoveTemp(Runs));
	}
} // namespace

// ------------------------------------------------------------------ the containers

bool FTopic::AddEntry(const FEntry& Entry)
{
	// Topic::addEntry (topic.cpp:21-35): "bail out if we already have heard this".
	for (const FEntry& Kept : Entries)
	{
		if (Kept.InfoId == Entry.InfoId)
		{
			return false;
		}
	}
	Entries.Add(Entry);
	// topic.cpp:34 `mEntries.push_back(entry); return true;` - the entry is new.
	return true;
}

bool FTopic::RemoveLastResponse(const FString& ActorName)
{
	// Topic::removeLastAddedResponse (topic.cpp:104-113): the last entry of that actor.
	for (int32 I = Entries.Num() - 1; I >= 0; --I)
	{
		if (Entries[I].ActorName == ActorName)
		{
			Entries.RemoveAt(I);
			return true;
		}
	}
	return false;
}

void FQuest::SetIndex(int32 NewIndex)
{
	// Quest::setIndex (quest.cpp:44-48): the index is set even with no entry for it.
	Index = NewIndex;
}

FString FQuest::Name(const MwDialogue::FStore& Store) const
{
	// Quest::getName (quest.cpp:26-38): the response of the first INFO with QSTN.
	const MwDialogue::FDialogue* Dial = Store.Topic(this->Topic);
	if (Dial == nullptr)
	{
		return FString();
	}
	for (const MwDialogue::FInfo& Info : Dial->Infos)
	{
		if (Info.QuestStatus == TEXT("name"))
		{
			return Info.Text;
		}
	}
	return FString();
}

bool FQuest::AddEntry(const MwDialogue::FStore& Store, const FEntry& Entry)
{
	const MwDialogue::FInfo* const Info = FindInfo(Store, Entry.Topic, Entry.InfoId);
	if (Info == nullptr || Info->JournalIndex == -1)
	{
		return false;
	}

	Index = FMath::Max(Index, Info->JournalIndex);

	if (Info->QuestStatus == TEXT("finished"))
	{
		bFinished = true;
	}
	else if (Info->QuestStatus == TEXT("restart"))
	{
		bFinished = false;
	}

	const bool bUnique = !Entries.ContainsByPredicate(
		[&](const FEntry& Existing) { return Existing.InfoId == Entry.InfoId; });

	if (bUnique)
	{
		Entries.Add(Entry);
	}

	return Info->QuestStatus == TEXT("restart");
}

// ------------------------------------------------------------------ the journal

TSharedPtr<FQuest> FJournal::GetQuest(const MwDialogue::FStore* Store, const FString& TopicId)
{
	const FString Key = KeyOf(TopicId);
	for (const TSharedPtr<FQuest>& Quest : QuestList)
	{
		if (Quest->Key == Key)
		{
			return Quest;
		}
	}
	// Journal::getQuest (journalimp.cpp:23-36): the quest of a topic never heard of starts at index 0, and
	// Topic::Topic (topic.cpp:13-16) takes its name from the DIAL record of the store.
	TSharedPtr<FQuest> Quest = MakeShared<FQuest>();
	Quest->Key = Key;
	Quest->Topic = Store != nullptr ? StoreTopicId(*Store, TopicId) : TopicId;
	InsertByKey<FQuest>(QuestList, Quest);
	return Quest;
}

TSharedPtr<FQuest> FJournal::QuestOf(const FString& TopicId) const
{
	const FString Key = KeyOf(TopicId);
	for (const TSharedPtr<FQuest>& Quest : QuestList)
	{
		if (Quest->Key == Key)
		{
			return Quest;
		}
	}
	return nullptr;
}

TSharedPtr<FTopic> FJournal::GetTopic(const MwDialogue::FStore* Store, const FString& TopicId)
{
	const FString Key = KeyOf(TopicId);
	for (const TSharedPtr<FTopic>& Topic : TopicList)
	{
		if (Topic->Key == Key)
		{
			return Topic;
		}
	}
	// Journal::getTopic (journalimp.cpp:38-51) with Topic::Topic (topic.cpp:13-16): the name the index shows is
	// the id of the DIAL record.
	TSharedPtr<FTopic> Topic = MakeShared<FTopic>();
	Topic->Key = Key;
	Topic->Topic = Store != nullptr ? StoreTopicId(*Store, TopicId) : TopicId;
	InsertByKey<FTopic>(TopicList, Topic);
	return Topic;
}

TSharedPtr<FTopic> FJournal::TopicOf(const FString& TopicId) const
{
	const FString Key = KeyOf(TopicId);
	for (const TSharedPtr<FTopic>& Topic : TopicList)
	{
		if (Topic->Key == Key)
		{
			return Topic;
		}
	}
	return nullptr;
}

FString FJournal::InfoIdForIndex(const MwDialogue::FStore& Store, const FString& TopicId, int32 Index)
{
	// JournalEntry::idFromIndex (journalentry.cpp:80-94): the first INFO with that journal index.
	const MwDialogue::FDialogue* Topic = Store.Topic(TopicId);
	if (Topic == nullptr)
	{
		return FString();
	}
	for (const MwDialogue::FInfo& Info : Topic->Infos)
	{
		if (Info.JournalIndex == Index)
		{
			return Info.Id;
		}
	}
	return FString();
}

FString FJournal::EntryText(const MwDialogue::FStore& Store, const FString& TopicId, const FString& InfoId,
							const MwHypertext::FTextVariables* Vars)
{
	// Entry::getText (journalentry.cpp:19-42): the response through Interpreter::fixDefinesDialog.
	const MwDialogue::FInfo* Info = FindInfo(Store, TopicId, InfoId);
	if (Info == nullptr)
	{
		return FString();
	}
	const MwHypertext::FTextVariables Defaults = MwHypertext::DefaultVariables();
	return MwHypertext::FixDefines(Info->Text, Vars != nullptr ? *Vars : Defaults, /*bDialogue*/ true);
}

FAddResult FJournal::AddEntry(const MwDialogue::FStore& Store, const FString& TopicId, int32 Index, const FString& ActorName, FDay Day, const MwHypertext::FTextVariables* Vars)
{
	FAddResult Result;
	Result.InfoId = InfoIdForIndex(Store, TopicId, Index);
	if (Result.InfoId.IsEmpty())
	{
		return Result;
	}

	const FString TopicKey = KeyOf(TopicId);
	const bool bDuplicate = EntriesList.ContainsByPredicate([&](const FJournalEntry& Existing)
	{
		return KeyOf(Existing.Topic) == TopicKey && Existing.InfoId == Result.InfoId;
	});

	if (bDuplicate)
	{
		Result.bMessage = JournalIndex(TopicId) < Index;
		if (Result.bMessage)
		{
			SetJournalIndex(&Store, TopicId, Index);
		}
		return Result;
	}

	FJournalEntry Entry;
	Entry.Topic = StoreTopicId(Store, TopicId);
	Entry.InfoId = Result.InfoId;
	Entry.Text = EntryText(Store, TopicId, Result.InfoId, Vars);
	Entry.ActorName = ActorName;
	Entry.Day = Day.Day;
	Entry.Month = Day.Month;
	Entry.DayOfMonth = Day.DayOfMonth;

	if (TSharedPtr<FQuest> Quest = GetQuest(&Store, TopicId))
	{
		if (Quest->AddEntry(Store, Entry))
		{
			for (const TSharedPtr<FQuest>& Other : QuestList)
			{
				if (Other->bFinished && Other.Get() != Quest.Get() && MwHypertext::CiEqual(Other->Name(Store), Quest->Name(Store)))
				{
					Other->bFinished = false;
					Result.Restarted.Add(Other->Topic);
				}
			}
		}
	}

	const bool bHasText = !Entry.Text.IsEmpty();
	Result.bAdded = bHasText;
	Result.bMessage = bHasText;
	if (bHasText)
	{
		EntriesList.Add(MoveTemp(Entry));
	}
	return Result;
}

void FJournal::SetJournalIndex(const MwDialogue::FStore* Store, const FString& TopicId, int32 Index)
{
	// Journal::setJournalIndex (journalimp.cpp:117-122).
	GetQuest(Store, TopicId)->SetIndex(Index);
}

int32 FJournal::JournalIndex(const FString& TopicId) const
{
	// Journal::getJournalIndex (journalimp.cpp:143-151): 0 for a quest the journal never saw.
	const TSharedPtr<FQuest> Quest = QuestOf(TopicId);
	return Quest.IsValid() ? Quest->Index : 0;
}

bool FJournal::AddTopic(const MwDialogue::FStore& Store, const FString& TopicId, const FString& InfoId,
						const FString& ActorName, const MwHypertext::FTextVariables* Vars)
{
	// Journal::addTopic (journalimp.cpp:124-131): the answer an actor gave is kept under the topic, with the
	// name of the actor (Entry::mActorName).
	TSharedPtr<FTopic> Topic = GetTopic(&Store, TopicId);
	FEntry Entry;
	Entry.Topic = Topic->Topic;
	Entry.InfoId = InfoId;
	Entry.Text = EntryText(Store, TopicId, InfoId, Vars);
	Entry.ActorName = ActorName;
	return Topic->AddEntry(Entry);
}

void FJournal::RemoveLastTopicResponse(const FString& TopicId, const FString& ActorName)
{
	// Journal::removeLastAddedTopicResponse (journalimp.cpp:133-141).
	TSharedPtr<FTopic> Topic = TopicOf(TopicId);
	if (!Topic.IsValid())
	{
		return;
	}
	Topic->RemoveLastResponse(ActorName);
	if (Topic->Entries.Num() == 0)
	{
		TopicList.Remove(Topic); // "all responses removed -> remove topic"
	}
}

TArray<FString> FJournal::LoggedTopics() const
{
	// ensureKeyWordSearchLoaded seeds the topics of mTopics (journalviewmodel.cpp:58-66).
	TArray<FString> Out;
	for (const TSharedPtr<FTopic>& Topic : TopicList)
	{
		Out.Add(Topic->Topic);
	}
	return Out;
}

void FJournal::Clear()
{
	// Journal::clear (journalimp.cpp:71-76).
	EntriesList.Reset();
	QuestList.Reset();
	TopicList.Reset();
}

// ------------------------------------------------------------------ what the book shows

FString MonthName(const FMwContent& Content, int32 Month)
{
	// ESM::GameState::sMonthNameIds (components/esm3/gamestate.cpp, not vendored) and World::getMonthName
	// (mwworld_worldimp.cpp:668-671).
	static const TCHAR* MonthGmst[] = {
		TEXT("sMonthMorningstar"), TEXT("sMonthSunsdawn"), TEXT("sMonthFirstseed"), TEXT("sMonthRainshand"),
		TEXT("sMonthSecondseed"), TEXT("sMonthMidyear"), TEXT("sMonthSunsheight"), TEXT("sMonthLastseed"),
		TEXT("sMonthHeartfire"), TEXT("sMonthFrostfall"), TEXT("sMonthSunsdusk"), TEXT("sMonthEveningstar"),
	};
	const int32 Index = ((Month % 12) + 12) % 12;
	return Content.GmstText(MonthGmst[Index], TEXT(""));
}

FString TimestampText(const FJournalEntry& Entry, const FMwContent& Content)
{
	// JournalEntryImpl::timestamp (journalviewmodel.cpp:249-266). MyGUI's LanguageManager replaces the
	// #{sDay} tag with the GMST of that name (the same replacement tooltips.resolve does).
	return FString::Printf(TEXT("%d %s (%s %d)"), Entry.DayOfMonth, *MonthName(Content, Entry.Month),
						   *Content.GmstText(TEXT("sDay"), TEXT("")), Entry.Day);
}

FView JournalSections(const FJournal& Journal, const MwDialogue::FStore& Store,
								 const FMwContent& Content, const FString& Quest)
{
	// visitJournalEntries (journalviewmodel.cpp:269-295).
	const TArray<FString> Logged = Journal.LoggedTopics();
	TArray<FString> InfoIds;
	if (!Quest.IsEmpty())
	{
		for (const TSharedPtr<FQuest>& Item : Journal.Quests())
		{
			// OpenMW matches the name of the quest only (journalviewmodel.cpp:273-277); a quest of
			// Morrowind.esm has no name, so the quest id is accepted here as well.
			if (MwHypertext::CiEqual(Item->Name(Store), Quest) || MwHypertext::CiEqual(Item->Topic, Quest))
			{
				for (const FEntry& Entry : Item->Entries)
				{
					InfoIds.AddUnique(Entry.InfoId);
				}
			}
		}
	}

	FView View;
	for (const FJournalEntry& Entry : Journal.Entries())
	{
		if (!Quest.IsEmpty() && !InfoIds.Contains(Entry.InfoId))
		{
			continue;
		}
		// AddJournalEntry (journalbooks.cpp:62-87) ends every entry with sectionBreak (30), which is the air
		// above the *next* section; the first entry of the book stands at the top of its page.
		FSection Section = EntrySection(Entry, Content, Logged);
		Section.Gap = View.Num() == 0 ? 0 : EntryGap;
		View.Add(MoveTemp(Section));
	}
	return View;
}

FView TopicIndexSections(const FJournal& Journal)
{
	// createLatinJournalIndex (journalbooks.cpp:226-256): for every letter of A..Z a hot span `( X )` and a
	// lineBreak, and one sectionBreak () before the 14th letter (i == 13, 'N'). That is two sections of 13
	// letters - the two pages the window shows in LeftTopicIndex and RightTopicIndex (mIndexPagesCount = 2,
	// :233) - and the whole typesetter is centred (setSectionAlignment (AlignCenter), :230). The letter is upper
	// case here; visitTopicNamesStartingWith lower-cases both sides of the compare (:308-323).
	FView View;
	TArray<FRun> Column[2];
	for (int32 I = 0; I < 26; ++I)
	{
		const TCHAR Letter = static_cast<TCHAR>(TEXT('A') + I);
		TArray<FRun>& Runs = Column[I >= 13 ? 1 : 0];
		Runs.Add(MakeRun(FString::Printf(TEXT("( %c )"), Letter), TEXT("link"), FString::Chr(Letter)));
		Runs.Add(BreakRun());
	}
	TArray<FRun> First = MoveTemp(Column[0]);
	TArray<FRun> Second = MoveTemp(Column[1]);
	View.Add(MakeSection(TEXT("index column"), MoveTemp(First), 0, TEXT("center")));
	View.Add(MakeSection(TEXT("index column"), MoveTemp(Second), SectionGap, TEXT("center")));
	return View;
}

TArray<FString> TopicListNames(const FJournal& Journal, TCHAR Letter)
{
	// visitTopicNamesStartingWith (journalviewmodel.cpp:308-323): the names the TopicsList widget of
	// journalwindow.cpp:474-489 shows for that letter, in the order of the topic map.
	TArray<FString> Out;
	const TCHAR Want = MwHypertext::ToLower(Letter);
	for (const TSharedPtr<FTopic>& Topic : Journal.Topics())
	{
		if (!Topic->Topic.IsEmpty() && MwHypertext::ToLower(Topic->Topic[0]) == Want)
		{
			Out.Add(Topic->Topic);
		}
	}
	return Out;
}

FView TopicPageSections(const FJournal& Journal, const MwDialogue::FStore& Store,
													const FMwContent& Content, const FString& TopicId)
{
	// createTopicBook (journalbooks.cpp:186-199): AddTopicName writes the name of the topic in the header style
	// and ends it with sectionBreak (), then the content `, "` is made (:193) and every answer of
	// visitTopicEntries is written by AddTopicEntry (:90-112): the actor, write (body, 0, 3) = `, "`, the text
	// with its spans, selectContent and write (body, 2, 3) = the closing quote, and sectionBreak (30).
	const TSharedPtr<FTopic> Topic = Journal.TopicOf(TopicId);
	FView View;
	if (!Topic.IsValid())
	{
		return View;
	}
	const TArray<FString> Logged = Journal.LoggedTopics();
	TArray<FRun> TitleRuns;
	TitleRuns.Add(MakeRun(Topic->Topic, TEXT("header")));
	View.Add(MakeSection(TEXT("title"), MoveTemp(TitleRuns), 0));
	for (const FEntry& Entry : Topic->Entries)
	{
		TArray<FRun> Runs;
		if (!Entry.ActorName.IsEmpty())
		{
			// TopicEntryImpl::source (journalviewmodel.cpp:335-338): the actor that answered.
			Runs.Add(MakeRun(Entry.ActorName, TEXT("body")));
		}
		Runs.Add(MakeRun(TEXT(", \""), TEXT("body")));
		AddBodyRuns(Runs, Entry.Text, Logged);
		Runs.Add(MakeRun(TEXT("\""), TEXT("body")));
		View.Add(MakeSection(TEXT("topic entry"), MoveTemp(Runs), View.Num() == 1 ? SectionGap : EntryGap));
	}
	return View;
}

FView QuestListSections(const FJournal& Journal, const MwDialogue::FStore& Store, bool bActiveOnly)
{
	// visitQuestNames (journalviewmodel.cpp:194-228).
	FView View;
	TArray<FString> Visited;
	for (const TSharedPtr<FQuest>& Quest : Journal.Quests())
	{
		const FString Name = Quest->Name(Store);
		// "a quest log should be considered finished when any quest ID in that log is finished".
		bool bFinished = false;
		for (const TSharedPtr<FQuest>& Other : Journal.Quests())
		{
			if (MwHypertext::CiEqual(Name, Other->Name(Store)) && Other->bFinished)
			{
				bFinished = true;
			}
		}
		if (bActiveOnly && bFinished)
		{
			continue;
		}
		if (Name.IsEmpty() || Visited.Contains(Name.ToLower()))
		{
			// "Morrowind.esm has no quest names ... those are not supposed to appear in the quest book".
			continue;
		}
		Visited.Add(Name.ToLower());
		TArray<FRun> QuestRuns;
		QuestRuns.Add(MakeRun(Name, bFinished ? TEXT("finished") : TEXT("link"), Name));
		View.Add(MakeSection(TEXT("quest"), MoveTemp(QuestRuns), 0));
	}
	return View;
}

FView QuestPageSections(const FJournal& Journal, const MwDialogue::FStore& Store,
													const FMwContent& Content, const FString& Quest)
{
	// createQuestBook (journalbooks.cpp:201-214): AddQuestName writes the name of the quest in the header style
	// with a sectionBreak () after it, and the entries come from AddJournalEntry built with add_header = false -
	// a quest page has no date line.
	FView View;
	TArray<FRun> TitleRuns;
	TitleRuns.Add(MakeRun(Quest, TEXT("header")));
	View.Add(MakeSection(TEXT("title"), MoveTemp(TitleRuns), 0));
	FView Entries = JournalSections(Journal, Store, Content, Quest);
	for (int32 I = 0; I < Entries.Num(); ++I)
	{
		FSection& Section = Entries[I];
		Section.Kind = TEXT("quest entry");
		TArray<FRun> Runs;
		for (const FRun& Run : Section.Runs)
		{
			if (Run.bBreak || Run.Style == TEXT("header"))
			{
				continue;
			}
			Runs.Add(Run);
		}
		Section.Runs = MoveTemp(Runs);
		Section.Gap = I == 0 ? SectionGap : EntryGap;
		View.Add(MoveTemp(Section));
	}
	return View;
}

} // namespace MwJournal
