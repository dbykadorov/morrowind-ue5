// The journal of the player: the model of `MWDialogue::Journal` and the views the book window shows
// (runtime step 27 portion 1). The Python reference is tools/tes3tool/journal.py, which writes
// runtime/cache/reports/journal_reference.json for the ring-quest scenario; Tests/MwJournalTest.cpp compares
// the two. The reference (read-only in vendor/OpenMW-src):
//
// - `journalimp.cpp`   `Journal::getQuest` / `getTopic` (23-51), `addEntry` (80-107: the INFO of that journal
//                      index, "bail out if we already have heard this", the index that still moves up, the
//                      restart of the other quests of the same name, "no need to show empty entries", the
//                      "#{sJournalEntry}" message), `setJournalIndex` (117-122), `addTopic` (124-131),
//                      `removeLastAddedTopicResponse` (133-141), `getJournalIndex` (143-151);
// - `journalentry.cpp` `Entry::Entry` (19-42: the text of the INFO through `Interpreter::fixDefinesDialog`),
//                      `JournalEntry::idFromIndex` (80-94), `StampedJournalEntry::makeFromQuest` (118-125:
//                      the day, month and day of the month of the clock at the moment of the entry);
// - `quest.cpp`        `Quest::getName` (26-38: the response of the QSTN INFO), `setIndex` (44-48),
//                      `addEntry` (60-83: QSTF / QSTR and the index that only goes up);
// - `topic.cpp`        `Topic::Topic` (13-16: the name is the id of the DIAL record) and `addEntry` (21-35,
//                      "bail out if we already have heard this");
// - `journalviewmodel.cpp` what the window shows: `ensureKeyWordSearchLoaded` (58-66), `visitQuestNames`
//                      (194-228), `JournalEntryImpl::timestamp` (249-266), `visitJournalEntries` (269-295),
//                      `visitTopicNamesStartingWith` (308-323), `visitTopicEntries` (344-352).
//
// Morrowind.esm has no QSTN / QSTF / QSTR subrecord at all (measured in portion 1: no INFO of the file has a
// quest status), so `Quest::getName` is "" for every quest of the base game and `visitQuestNames`
// (journalviewmodel.cpp:217-220) leaves them all out of the quest book. The views here do the same.
#pragma once

#include "CoreMinimal.h"
#include "Data/MwDialogue.h"
#include "Data/MwHypertext.h"

struct FMwContent;

namespace MwJournal
{
	// The day an entry was written: `StampedJournalEntry::makeFromQuest` (journalentry.cpp:118-125) takes the
	// globals `dayspassed`, `month` and `day` of the world at that moment. Day and day of the month are 1-based,
	// the month is 0-based (7 = Last Seed), the same triple FMwGameTime keeps (Data/MwGameTime.h).
	struct FDay
	{
		int32 Day = 1;
		int32 Month = 7;
		int32 DayOfMonth = 16;
	};

	// `MWDialogue::Entry` (journalentry.cpp:19-42): the INFO it came from, its text and who said it.
	struct FEntry
	{
		FString Topic;
		FString InfoId;
		FString Text;
		// Entry::mActorName, `actor.getClass().getName(actor)` of Journal::addTopic (journalimp.cpp:129).
		FString ActorName;
	};

	// `MWDialogue::StampedJournalEntry`: a quest entry with the day it was written. The list `Journal::mJournal`
	// holds these; a topic entry (below) has no stamp.
	struct FJournalEntry : FEntry
	{
		int32 Day = 0;
		int32 Month = 0;
		int32 DayOfMonth = 0;
	};

	// `MWDialogue::Topic` (topic.cpp): a topic and the entries the journal keeps for it. `Key` is the id the
	// journal's container holds it under - lower-cased, as DialogueManager::executeTopic hands it to
	// Journal::addTopic (dialoguemanagerimp.cpp:327) - and `Topic` is the id of the DIAL record, which is what
	// the window lists (Topic::getName, and visitTopicNamesStartingWith with `i->second.getName()`).
	struct FTopic
	{
		FString Key;
		FString Topic;
		TArray<FEntry> Entries;

		// Topic::addEntry (topic.cpp:21-35): one entry per INFO id.
		bool AddEntry(const FEntry& Entry);
		// Topic::removeLastAddedResponse (topic.cpp, the reverse loop over the entries of that actor).
		bool RemoveLastResponse(const FString& ActorName);
	};

	// `MWDialogue::Quest` (quest.cpp): a journal topic with an index and a finished flag. Its entries are a
	// slice of the same INFO ids that are in `Journal::mJournal` (the "slicing" of quest.cpp:81).
	struct FQuest : FTopic
	{
		int32 Index = 0;
		bool bFinished = false;

		// Quest::setIndex (quest.cpp:44-48): the index is set even with no entry for it.
		void SetIndex(int32 Index);
		// Quest::getName (quest.cpp:26-38): the response of the QSTN INFO of the topic, else "".
		FString Name(const MwDialogue::FStore& Store) const;
		// Quest::addEntry (quest.cpp:60-83). True when the INFO restarts the quest (QSTR).
		bool AddEntry(const MwDialogue::FStore& Store, const FEntry& Entry);
	};

	// What `Journal::addEntry` did, so the caller can say what OpenMW's window manager is told: the
	// "#{sJournalEntry}" message box (journalimp.cpp:90 and :113) and the quests this entry restarted.
	struct FAddResult
	{
		// The INFO of that journal index (JournalEntry::idFromIndex), "" when the index is unknown.
		FString InfoId;
		// False when the entry was already heard, or when its text is empty.
		bool bAdded = false;
		bool bMessage = false;
		// The other quests of the same name whose finished flag this entry cleared (QSTR).
		TArray<FString> Restarted;
	};

	/* The journal of the world: `MWDialogue::Journal`.

	The quests and the topics are kept in the order of OpenMW's containers: `std::map<std::string, ...>` keyed by
	the lower-cased topic id (journalimp.hpp:14-15), so every walk over them - the quest list, the topic index,
	the keyword search that makes the links of a text - is ascending by that key. `GetQuest` and `GetTopic`
	insert at the place that order gives them. */
	class FJournal
	{
	public:
		// `Journal::mJournal`, in the order they were written.
		const TArray<FJournalEntry>& Entries() const { return EntriesList; }
		const TArray<TSharedPtr<FQuest>>& Quests() const { return QuestList; }
		const TArray<TSharedPtr<FTopic>>& Topics() const { return TopicList; }

		// Journal::getQuest (journalimp.cpp:23-36): the quest of that topic, made when it is first heard of.
		// The store gives the new quest the id of its DIAL record (Topic::Topic, topic.cpp:13-16); a null store -
		// or a topic the store does not know - leaves the id that was passed in.
		TSharedPtr<FQuest> GetQuest(const MwDialogue::FStore* Store, const FString& TopicId);
		TSharedPtr<FQuest> QuestOf(const FString& TopicId) const;
		// Journal::getTopic (journalimp.cpp:38-51).
		TSharedPtr<FTopic> GetTopic(const MwDialogue::FStore* Store, const FString& TopicId);
		TSharedPtr<FTopic> TopicOf(const FString& TopicId) const;

		/* Journal::addEntry (journalimp.cpp:80-107): the INFO that holds that index of that topic becomes the
		entry, stamped with `Day`. `Vars` are the values of the %defines of the text (Entry::getText through
		Interpreter::fixDefinesDialog); null takes MwHypertext::DefaultVariables, the sample values the Python
		reference uses. An unknown index is the throw of JournalEntry::idFromIndex: false with nothing changed. */
		FAddResult AddEntry(const MwDialogue::FStore& Store, const FString& TopicId, int32 Index,
							const FString& ActorName = TEXT(""), FDay Day = FDay(),
							const MwHypertext::FTextVariables* Vars = nullptr);

		// Journal::setJournalIndex (journalimp.cpp:117-122) and getJournalIndex (143-151), 0 for a quest the
		// journal never saw.
		void SetJournalIndex(const MwDialogue::FStore* Store, const FString& TopicId, int32 Index);
		int32 JournalIndex(const FString& TopicId) const;

		// Journal::addTopic (journalimp.cpp:124-131): the answer an actor gave, kept under the topic.
		bool AddTopic(const MwDialogue::FStore& Store, const FString& TopicId, const FString& InfoId,
					  const FString& ActorName = TEXT(""), const MwHypertext::FTextVariables* Vars = nullptr);
		// Journal::removeLastAddedTopicResponse (journalimp.cpp:133-141).
		void RemoveLastTopicResponse(const FString& TopicId, const FString& ActorName);

		// The topics the journal has entries for: `ensureKeyWordSearchLoaded` seeds exactly these
		// (journalviewmodel.cpp:58-66), and they are the links of a journal text.
		TArray<FString> LoggedTopics() const;

		// The INFO of that journal index (JournalEntry::idFromIndex, journalentry.cpp:80-94); "" without it.
		static FString InfoIdForIndex(const MwDialogue::FStore& Store, const FString& TopicId, int32 Index);
		// Entry::getText: the response of that INFO through fixDefinesDialog (journalentry.cpp:19-42).
		static FString EntryText(const MwDialogue::FStore& Store, const FString& TopicId, const FString& InfoId,
								 const MwHypertext::FTextVariables* Vars = nullptr);

		void Clear();

	private:
		TArray<FJournalEntry> EntriesList;
		TArray<TSharedPtr<FQuest>> QuestList;
		TArray<TSharedPtr<FTopic>> TopicList;
	};

	// ------------------------------------------------------------------ what the book shows

	// The air OpenMW leaves above a new section of a book. `AddJournalEntry` and `AddTopicEntry` end every entry
	// with `sectionBreak (30)` (journalbooks.cpp:85 and :110); a name ends with `sectionBreak ()`, whose margin
	// is the default of the BookTypesetter interface - bookpage.hpp is not in the vendored subset, so 9 is the
	// number portion 1 guessed, and dialogue.cpp:174/:281/:624 use 9 for the same air.
	constexpr int32 SectionGap = 9;
	constexpr int32 EntryGap = 30;
	// journalbooks.cpp:312-316 createTypesetter -> BookTypesetter::create (240, 320); the topic index has its
	// own typesetter of 92 x 260 (journalbooks.cpp:228 and :265).
	constexpr int32 PageWidth = 240;
	constexpr int32 PageHeight = 320;
	constexpr int32 TopicIndexWidth = 92;
	constexpr int32 TopicIndexHeight = 260;
	// fontloader.cpp:199 mFontHeight = clamp(getInt("font size","GUI"),12,18) = 16; bookpage.cpp:535 uses it as
	// the height of a line.
	constexpr int32 LineHeight = 16;

	// One piece of a section: plain text, a link, or the break of a line. `Style` and `Link` are the words the
	// Python reference writes in journal_reference.json ("header", "body", "link", "title", "emphasis",
	// "finished"), so the two can be compared run by run.
	struct FRun
	{
		FString Text;
		FString Style = TEXT("body");
		FString Link;
		bool bBreak = false;
	};

	struct FSection
	{
		FString Kind;
		TArray<FRun> Runs;
		int32 Gap = SectionGap;
		FString Align = TEXT("left");
	};

	using FView = TArray<FSection>;

	// World::getMonthName (mwworld_worldimp.cpp:668-671): the sMonth... GMST of that month.
	FString MonthName(const FMwContent& Content, int32 Month);
	// JournalEntryImpl::timestamp (journalviewmodel.cpp:249-266):
	// `<day of month> <month name> (#{sDay} <dayspassed>)` with the tag replaced - "16 Last Seed (Day 1)".
	FString TimestampText(const FJournalEntry& Entry, const FMwContent& Content);

	// JournalViewModelImpl::visitJournalEntries (journalviewmodel.cpp:269-295) written by `AddJournalEntry`
	// (journalbooks.cpp:62-87): every entry, or the entries of one quest, each with its date line and the
	// sectionBreak (30) that puts air above the next one.
	FView JournalSections(const FJournal& Journal, const MwDialogue::FStore& Store, const FMwContent& Content,
						  const FString& Quest = TEXT(""));
	// createLatinJournalIndex (journalbooks.cpp:226-256): the 26 letters `( A )` .. `( Z )` as links, in two
	// centred sections of 13 - the two pages of the index the window shows in LeftTopicIndex / RightTopicIndex.
	FView TopicIndexSections(const FJournal& Journal);
	// The names of `visitTopicNamesStartingWith` (journalviewmodel.cpp:308-323) for one letter: the TopicsList
	// widget of journalwindow.cpp:474-489 shows these, it is a MyGUI list and not a typeset book.
	TArray<FString> TopicListNames(const FJournal& Journal, TCHAR Letter);
	// createTopicBook (journalbooks.cpp:186-199): the name of the topic, then for every answer of
	// visitTopicEntries the actor, `, "`, the text with its links and the closing `"`.
	FView TopicPageSections(const FJournal& Journal, const MwDialogue::FStore& Store, const FMwContent& Content,
							const FString& TopicId);
	// visitQuestNames (journalviewmodel.cpp:194-228): the quests of a name, once, without the finished ones
	// when asked for the active quests. Empty for Morrowind.esm, which has no quest names. The QuestsList
	// widget shows these names; they are not a typeset book.
	FView QuestListSections(const FJournal& Journal, const MwDialogue::FStore& Store, bool bActiveOnly = true);
	// createQuestBook (journalbooks.cpp:201-214): the name of the quest and its entries *without* the date line.
	FView QuestPageSections(const FJournal& Journal, const MwDialogue::FStore& Store, const FMwContent& Content,
							const FString& Quest);
}
