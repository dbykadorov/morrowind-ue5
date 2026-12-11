// The topics of a dialogue and what an actor would say in them: the DIAL and INFO records of an ESM and the
// part of the filter of OpenMW 0.48 that needs no script (tools/tes3tool/dialogue.py).
//
// 1. `Dialogue::load` and `Dialogue::readInfo` of vendor/OpenMW-src/loaddial.cpp give a DIAL record: a NAME id
//    and a one byte DATA type (topic, voice, greeting, persuasion, journal; unknown for a deleted topic). The
//    INFO records of a topic follow it in the file, until a record that is neither turns the topic off.
// 2. `DialInfo::load` of vendor/OpenMW-src/loadinfo.cpp gives an INFO: the INAM id, the PNAM previous and the
//    NNAM next of the chain the filter walks, the 12 byte DATA (the disposition of a response or the journal
//    index of a journal entry - the two share a union - and the signed rank, gender and PC rank bytes), the
//    speaker filters ONAM actor / RNAM race / CNAM class / FNAM faction / ANAM cell / DNAM PC faction, the
//    NAME text, the SCVR conditions with the INTV or FLTV value behind each of them, the BNAM result script and
//    one of QSTN / QSTF / QSTR for the journal entries of Tribunal and later.
// 3. `Filter::testActor`, `testPlayer`, `testDisposition` and `testSelectStructs` of
//    vendor/OpenMW-src/filter.cpp decide which INFO of a topic an actor gives: the speaker, the player, the
//    conditions and at the end the disposition. `SelectWrapper::getFunction`, `decodeFunction`, `getArgument`,
//    `getType` and `isNpcOnly` of vendor/OpenMW-src/selectwrapper.cpp name the conditions; the three that need
//    a script (Function_Global, Function_Local, Function_NotLocal) are answered when this run knows the globals
//    of the load order and the locals of the script of the actor, and stay unanswered - a pass, which is what
//    `Type_None` does in `testSelectStruct`, rejected by `strict` mode - when it does not.
//
// Tests/MwDialogueTest.cpp compares this with the synthetic DIAL, INFO and NPC_ records of
// tests/runtime_fixtures.py, which tools/tes3tool/dialogue.py reads and filters.
#pragma once

#include "CoreMinimal.h"
#include "Data/MwEsmParse.h"
#include "Data/MwEsmReader.h"

struct FMwContent;

namespace MwDialogue
{
	// ESM::Dialogue::Type of vendor/OpenMW-src/loaddial.hpp; unknown is what a deleted topic gets.
	constexpr int32 TypeUnknown = -1;
	constexpr int32 TypeTopic = 0;
	constexpr int32 TypeVoice = 1;
	constexpr int32 TypeGreeting = 2;
	constexpr int32 TypePersuasion = 3;
	constexpr int32 TypeJournal = 4;

	// "topic", "voice", "greeting", "persuasion", "journal", "unknown".
	const TCHAR* TopicTypeName(int32 Type);
	// The type number of that name, or TypeUnknown.
	int32 TopicTypeOfName(const FString& Name);

	// ESM::DialInfo::Gender of loadinfo.hpp: an INFO that names no sex.
	constexpr int32 GenderAny = -1;
	// The FNAM faction id that means "the actor must belong to no faction at all" (loadinfo.cpp compares the id
	// to "FFFF"; the writer never produces it, so it is a marker only).
	constexpr const TCHAR* FactionlessId = TEXT("FFFF");
	// The DATA subrecord of an INFO: int unknown, int disposition-or-journal-index, four signed bytes.
	constexpr int32 InfoDataSize = 12;

	// The compare character of an SCVR rule (selectCompareImp of selectwrapper.cpp); "" for a rule with no
	// compare character and the character itself for one this filter does not know.
	FString CompareName(TCHAR Compare);

	// decodeFunction: the OpenMW name of a function index of a type "1" rule; an index it does not know is
	// Function_False. The indexes of a family (a skill, an attribute, a dynamic stat, an AI setting) name the
	// family, and getArgument says which one.
	FString FunctionName(int32 Index);
	// getArgument: the dynamic stat, attribute, skill or AI setting that index stands for.
	int32 FunctionArgument(int32 Index);
	// getType: how filter.cpp reads the value of that function - "integer", "numeric", "boolean", "inverted",
	// "none".
	FString SelectType(const FString& Function);

	// One SCVR subrecord and the INTV or FLTV value behind it (Variant::read with Format_Info). The rule string
	// is one character OpenMW never reads, the type character getFunction switches on, two characters that
	// decodeFunction reads as a decimal function index for type "1" and that name the value of the other types
	// ("JX" journal, "IX" item, "DX" dead, "XX" id, "FX" faction, "CX" class, "RX" race, "LX" cell, "sX"/"fX"
	// script variable), the compare character and the name of the thing the condition is about.
	struct FCondition
	{
		FString Rule;
		FString Unknown;
		FString Type;
		FString Tag;
		FString Compare;
		FString Name;
		FString Function;
		// The decimal function index of a type "1" rule; unset for the other types.
		TOptional<int32> Index;
		int32 Argument = 0;
		FString SelectType;
		// "int" for an INTV, "float" for an FLTV.
		FString ValueType;
		double Value = 0.0;
	};

	FCondition ParseSelectRule(const FString& Rule);

	// One INFO record: the chain, the speaker and player filters, the text, the conditions and the result script.
	struct FInfo
	{
		FString Id;
		FString Prev;
		FString Next;
		bool bDeleted = false;

		// The speaker filter: who may say this.
		FString Actor;
		FString Race;
		FString Class;
		FString Faction;
		bool bFactionLess = false;
		int32 Rank = -1;
		int32 Gender = GenderAny;
		// The player filter: which player may hear this, and where it stands.
		FString PcFaction;
		int32 PcRank = -1;
		FString Cell;

		// The DATA union: a response uses the disposition, a journal entry the index.
		int32 Unknown1 = 0;
		int32 Disposition = 0;
		int32 JournalIndex = 0;
		int32 Unknown2 = 0;

		FString Sound;
		FString Text;
		FString ResultScript;
		// "none", "name", "finished", "restart" (ESM::DialInfo::QuestStatus of loadinfo.hpp).
		FString QuestStatus = TEXT("none");

		TArray<FCondition> Conditions;
	};

	// One DIAL record and the INFOs that follow it in the file, in the order of the chain readInfo builds.
	struct FDialogue
	{
		FString Id;
		int32 Type = TypeUnknown;
		// TopicTypeName of the number above, the name the fixture and the survey use.
		FString TypeName;
		bool bDeleted = false;
		// The file that first named the topic.
		FString File;
		TArray<FInfo> Infos;
	};

	// loaddial.cpp readInfo with the merge flag ESMStore::load of apps/openmw/mwworld/esmstore.cpp:173-176 gives
	// it as `esm.getIndex() != 0`: false for every INFO of the first file of the load order, true for a later one.
	// With merge false - and always for the first INFO of a topic, the `mInfo.empty()` of line 81 - the record
	// goes to the end of the list, which keeps the order of that file. Only with merge and a list that already
	// holds something: a record whose PNAM names a record of the list goes right behind it, one whose PNAM names
	// nothing yet goes to the end, and one with no PNAM goes to the front (line 116-117). An id the list already
	// holds is replaced where it stands when its PNAM did not change, and placed again otherwise.
	void AddInfo(FDialogue& Topic, FInfo&& Info, bool bMerge);

	// The DIAL record of a topic (loaddial.cpp loadData): a DELE and no DATA makes the type unknown.
	FDialogue ParseDialogue(const FMwEsmRecord& Rec);
	// The INFO record (loadinfo.cpp DialInfo::load).
	FInfo ParseInfo(const FMwEsmRecord& Rec);

	// What an NPC_ record says about the person the dialogue is with (loadnpc.cpp): the fields testActor and the
	// actor conditions ask about. The faction of the record is the ANAM field; OpenMW's fallback of looking for
	// a faction with the id of the NPC is not done here.
	struct FNpcBrief
	{
		FString Id;
		FString Name;
		FString Race;
		FString Class;
		FString Faction;
		FString Script;
		bool bFemale = false;
		int32 Level = 1;
		int32 Disposition = 0;
		int32 Reputation = 0;
		int32 Rank = 0;
		int32 Gold = 0;
	};

	FNpcBrief ParseNpcBrief(const FMwEsmRecord& Rec);

	// ------------------------------------------------------------------ the filter

	// The actor a dialogue is with: what testActor and the actor conditions ask about. A creature has bIsNpc
	// false, which is what lets it pass every condition that only makes sense for an NPC (isNpcOnly).
	struct FSpeaker
	{
		FString Id;
		/* The name the window and the journal show: InterpreterContext::getActorName of
		   vendor/OpenMW-src/interpretercontext.cpp:276-287 - the NAME of the NPC_ record for a person, the FNAM of
		   the CREA record for a creature (Creature::getName, creature.cpp:214-220, which falls back to the id).
		   The filter itself never reads it. */
		FString Name;
		FString Race;
		FString Class;
		FString Faction;
		// NPC::getFactionRank: no faction, no rank.
		int32 Rank = -1;
		bool bFemale = false;
		FString Cell;
		int32 Disposition = 0;
		int32 Level = 1;
		int32 Reputation = 0;
		FString Script;
		bool bIsNpc = true;
	};

	// A Speaker from the NPC_ record of that id. `Disposition` < 0 keeps the base disposition of the NPDT; the
	// scene can hand the derived one instead.
	FSpeaker SpeakerFromNpc(const FNpcBrief& Npc, const FString& Cell, int32 Disposition = -1);

	/* A Speaker from the CREA record of that id (loadcrea.cpp): a creature has no race, no class, no faction, no
	   rank, no sex and no disposition, so those fields stay empty and bIsNpc is false. That is exactly what
	   filter.cpp reads as `isCreature`: testActor skips the race, class, faction, rank and gender rules for it
	   (filter.cpp:43, 55, 67, 75, 87, 97) and testDisposition passes every disposition rule (filter.cpp:161-167),
	   while an INFO that names no actor at all is refused (filter.cpp:34-37: "Creatures must not have topics aside
	   of those specific to their id"). The level is NPDT mLevel, which Function_Level of filter.cpp:384 reads for
	   a creature too. */
	FSpeaker SpeakerFromCreature(const FMwEsmCreature& Creature, const FString& Cell);

	// The player testPlayer and the player conditions ask about. The maps are keyed the way the filter looks
	// things up: lower-cased ids, and the index of the attribute, the skill or the dynamic stat.
	struct FPlayer
	{
		FString Race;
		FString Class;
		bool bFemale = false;
		FString Cell;
		int32 Level = 1;
		TMap<FString, int32> FactionRanks;
		TMap<FString, int32> Journal;
		TMap<FString, int32> Items;
		TMap<FString, int32> Deaths;
		int32 Reputation = 0;
		int32 CrimeLevel = 0;
		TMap<int32, int32> Attributes;
		TMap<int32, int32> Skills;

		/* The scripted disease membership of Function_PcCommonDisease, Function_PcBlightDisease and
		   Function_PcCorprus (filter.cpp:129-141), which the world fills from the known spells of the player
		   (FMwScriptWorld::FillPlayerDiseases). Unset keeps the old handling: the three conditions stay
		   unsupported and strict mode rejects them, so a run without a world answers exactly as before. */
		TOptional<bool> bCommonDisease;
		TOptional<bool> bBlightDisease;
		TOptional<bool> bCorprus;

		// getFactionRank: the rank of the player in a faction, -1 when it is in none.
		int32 RankIn(const FString& Faction) const;
		// ContainerStore::count of Function_Item.
		int32 CountItem(const FString& ItemId) const;
	};

	// The parts of the world a condition can ask about that are neither the speaker nor the player.
	struct FState
	{
		int32 Choice = -1;
		bool bTalkedToPc = false;
		bool bExterior = true;
		int32 Weather = 0;

		/* Function_Global (testSelectStructNumeric: "internally all globals are float :("): the globals of the
		   load order by lower-cased id. The value of a GLOB record is the FLTV read as a float; a short or long
		   global is that float re-read as an integer, which is what GlobalVariables::fill of OpenMW makes of the
		   type characters 's' and 'l' (Morrowind.esm writes Day, Month and Year as floats and PCRace as int bits,
		   so the type character is what decides). A name the world does not know is the 0 that
		   GlobalVariables::operator[] hands out. `random100` is one of them: the world rolls it every frame. */
		TMap<FString, double> Globals;
		// False: this run does not know the globals at all (the None of dialogue.py State.globals) - a
		// Function_Global rule stays unanswered. The session sets it when it hands the globals over; the test
		// sets it when the state of the fixture has a `globals` object, even an empty one.
		bool bGlobalsKnown = false;

		/* Function_Local and Function_NotLocal (Filter::testFunctionLocal): the locals the script of the actor
		   declares - lower-cased name to the type character 's', 'l' or 'f' of Compiler::DeclarationParser, read
		   from the source of the SCPT record its NPC_ record names - and the values the reference of that actor
		   has written (the ESM::PagedLocals of its reference data), null while it has written none. An actor that
		   names no script has no locals at all, which is what makes Function_Local fail and Function_NotLocal
		   pass for him. */
		TMap<FString, TCHAR> LocalTypes;
		const TMap<FString, double>* Locals = nullptr;
		// False: this run does not know the script locals (the None of dialogue.py State.local_types). Only a
		// speaker that NAMES a script then leaves Function_Local and Function_NotLocal unanswered: an actor with
		// no script has no locals at all, so Function_Local fails and Function_NotLocal passes even when the
		// locals were never read (filter.cpp testFunctionLocal, line 174-206). The test sets it when the state of
		// the fixture has a `local_types` object.
		bool bLocalsKnown = false;
	};

	// selectCompareImp: the compare of the rule against the value the filter computed. A compare this filter
	// does not know decides nothing: false.
	bool SelectCompare(const FString& Compare, double Value, double Wanted);

	// The cell filter of testPlayer and Function_NotCell: the name of the cell starts with it.
	bool CellMatches(const FString& Cell, const FString& Wanted);

	// Filter::testActor: the id, race, class, faction, rank and gender of the speaker.
	bool TestActor(const FInfo& Info, const FSpeaker& Speaker);
	// Filter::testPlayer: the faction and the rank of the player, and the cell it stands in.
	bool TestPlayer(const FInfo& Info, const FPlayer& Player, const FSpeaker& Speaker);
	// Filter::testDisposition: the derived disposition of the actor against the DATA disposition. `Invert` is
	// the form the service refusal of DialogueManager uses: the INFO asks for a disposition the actor does not
	// have.
	bool TestDisposition(const FInfo& Info, const FSpeaker& Speaker, bool Invert = false);

	/* The locals one script declares (Compiler::DeclarationParser of declarationparser.cpp): a line whose first
	   word is short, long or float and whose second word is the name. The scanner ends a line at ';' as well as
	   at a newline, a keyword or a number may stand as a name, and a re-declaration only warns - the first type
	   of the name stands. The names are lower-cased, as Locals::declare does. */
	TMap<FString, TCHAR> ParseScriptLocals(const FString& Source);

	// Filter::testFunctionLocal: the answer of a Function_Local rule for this actor. False when the actor names
	// no script or that script does not declare the name; a declared variable the reference has not written yet
	// compares as 0 (the `locals.isEmpty()` of filter.cpp).
	bool TestFunctionLocal(const FCondition& Condition, const FSpeaker& Speaker, const FState& State);

	// Filter::testSelectStruct for one condition. When the answer is no because the condition needs a script or
	// a part of the world this filter does not model, `OutUnsupported` names the function: an unanswered
	// condition passes, as Type_None does in filter.cpp, and strict mode rejects it instead.
	bool TestCondition(const FCondition& Condition, const FSpeaker& Speaker, const FPlayer& Player,
					   const FState& State, bool bStrict, FString& OutUnsupported);
	// Filter::testSelectStructs over the conditions of one INFO; the names of the conditions it could not answer
	// are added to `Unsupported` either way.
	bool TestConditions(const FInfo& Info, const FSpeaker& Speaker, const FPlayer& Player, const FState& State,
						bool bStrict, TArray<FString>& Unsupported);

	// ------------------------------------------------------------------ the store

	// The DIAL topics of the files read so far, each with the INFOs that followed it in the file. The topics are
	// keyed by their lower-cased id: a topic a later record names again keeps its id and its type and takes the
	// INFOs of the new record, and a DELE leaves the topic with none.
	struct FStore
	{
		TMap<FString, FDialogue> Topics;
		// The lower-cased topic ids in the order the files named them.
		TArray<FString> Order;
		// What the files held: "dial", "dial_topic" ..., "dial_deleted", "info", "info_deleted",
		// "info_with_conditions".
		TMap<FString, int32> Counts;
		/* The locals every SCPT record of the load order declares, by lower-cased script id (loadscpt.cpp reads
		   the record, Compiler::DeclarationParser the declarations out of its SCTX source). The dialogue filter
		   asks for the script of the actor the way ScriptManager::getLocals does. */
		TMap<FString, TMap<FString, TCHAR>> ScriptLocals;

		// The topic of that id, case insensitively; null without it.
		const FDialogue* Topic(const FString& Id) const;
		// Topics of one type name in the order OpenMW walks the store: Store<ESM::Dialogue>::setUp of
		// vendor/OpenMW-src/store.cpp sorts the topics by their id with a plain string compare, so "Greeting 0"
		// comes before "Greeting 1" and a deleted topic is not there at all.
		TArray<const FDialogue*> TopicsOfType(const FString& Type) const;
		// The INFOs of one topic, in the order of its chain; empty without the topic.
		TArray<const FInfo*> InfosOf(const FString& TopicId) const;
		// The locals that script declares, null when no SCPT record of the load order has that id.
		const TMap<FString, TCHAR>* ScriptLocalsFor(const FString& ScriptId) const;
	};

	// Every DIAL and its INFOs of one ESM, added to `Store` in the order of the file. A record that is neither
	// turns the topic the INFOs belong to off, which is what the reader of the file does. `bMerge` is the flag
	// readInfo gets: false for the first file of the load order, true for a later one (esmstore.cpp:176).
	bool AddEsm(FStore& Store, const FString& Path, FString& Error, bool bMerge = false);
	// The files of a load order, one after the other: readInfo gets merge=false for the first file of the list
	// and merge=true for every later one, which is `esm.getIndex() != 0` of esmstore.cpp:176. The INFOs of a
	// later file are placed by the chain, so reading two files is not the same as reading them joined.
	bool AddEsms(FStore& Store, TConstArrayView<FString> Paths, FString& Error);

	// The store of the load order the game started with: the files of the content in the order MwLoadContent
	// read them (FMwContent::Files), which is the order esmstore.cpp walks when the game starts. Built once when
	// the content loads and kept from then on (runtime step 23, spec 4).
	bool AddContent(FStore& Store, const FMwContent& Content, FString& Error);

	// Filter::list over one topic: the INFOs that pass, in the order of the chain, and how often each condition
	// the filter could not answer was met. bSearchAll=false stops at the first INFO that passes, which is what
	// Filter::search does.
	TArray<const FInfo*> ListInfos(const FDialogue& Topic, const FSpeaker& Speaker, const FPlayer& Player,
								   const FState& State, TMap<FString, int32>& Unsupported, bool bSearchAll = true,
								   bool bInvertDisposition = false, bool bStrict = false);
	// Filter::search: the first INFO of a topic that passes, or null.
	const FInfo* Search(const FDialogue& Topic, const FSpeaker& Speaker, const FPlayer& Player, const FState& State,
						bool bStrict = false);

	// One greeting the actor would give: the topic it came from and the INFO.
	struct FGreeting
	{
		FString Topic;
		const FInfo* Info = nullptr;
	};

	// What an actor says when the dialogue starts (DialogueManager::startDialogue): every topic of type greeting
	// is searched in the order of the store, and the first INFO that passes is the greeting. bSearchAll=true
	// keeps the suitable INFO of every greeting topic instead, which is what the survey wants.
	TArray<FGreeting> Greetings(const FStore& Store, const FSpeaker& Speaker, const FPlayer& Player,
								const FState& State, TMap<FString, int32>& Unsupported, bool bSearchAll = false,
								bool bStrict = false);
}
