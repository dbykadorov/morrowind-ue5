#pragma once

#include "CoreMinimal.h"
#include "Data/MwDialogue.h"
#include "Data/MwHypertext.h"
#include "Data/MwPlayer.h"
#include "World/MwDialogueView.h"
#include "World/MwScriptWorld.h"

class UMwWorldState;
struct FMwContent;

/* One conversation with one actor: MWDialogue::DialogueManager of vendor/OpenMW-src
   (dialoguemanagerimp.cpp), the part of it that a conversation of roadmap stage 4 needs.

   - `Start` is startDialogue: it searches every topic of type greeting in the order of the store, and the first
     INFO the filter of Data/MwDialogue.h passes is the greeting. Its result script runs, and the topics its
     text mentions become known (addTopicsFromText: only the topics this actor answers).
   - the topics of the list are getAvailableTopics: the topics of type topic this actor answers -
     updateActorKnownTopics, one search per topic - out of the topics the player knows, sorted with ciLess.
   - `AskTopic` is keywordSelected and executeTopic: the first INFO of the topic that passes the filter answers,
     its result script runs, and its text makes new topics known.
   - `Choose` is questionAnswered: the same topic is searched again with the choice in the state, and the INFO
     whose Function_Choice matches answers.
   - `Goodbye` ends it.

   The filter runs in the strict mode of dialogue.py: a condition this filter cannot answer - a global, a local,
   the cell of the actor - rejects the INFO instead of passing, which is what hypertext.actor_known_topics does
     for the topics of the list. The names of those conditions are counted in Unsupported().

   The text of a reply goes through Interpreter::fixDefinesDialog (Data/MwHypertext.h) with the values of the
   player of config/player.json, the NPC_ record and the cell; the topics its text mentions are taken from the
   text before that, as startDialogue hands the raw info->mResponse to addTopicsFromText.

   The window (UI/MwDialogueWindow, portion 2) only reads View() and calls the four actions. */
class FMwDialogueSession : public IMwDialogueController
{
public:
	// What the conversation reads. The store belongs to the load order and outlives the session; the known
	// topics belong to UMwWorldState, which is where they stay between conversations (null: the session keeps
	// its own set, which is what a test wants).
	struct FContext
	{
		const MwDialogue::FStore* Store = nullptr;
		// config/player.json: the name and the values of the %variables of a reply.
		FMwPlayer Character;
		// The same character as the filter of Data/MwDialogue.h asks about: race, class, sex, level, the ranks
		// in factions, and the journal and the inventory the world state keeps.
		MwDialogue::FPlayer Player;
		// The speaker's cell. The player can stand in a different cell.
		FString Cell;
		TOptional<FString> PlayerCellOverride;
		// The lower-cased topic ids the player knows (DialogueManager::mKnownTopics).
		TSet<FString>* KnownTopics = nullptr;
		// The disposition of the actor; < 0 keeps the base disposition of the NPC_ record.
		int32 Disposition = -1;
		// Has this actor talked to the player before (Function_TalkedToPc)?
		bool bTalkedToPc = false;
		// The parts of the world a condition asks about: exterior and weather.
		MwDialogue::FState State;
		/* The globals of the load order (UMwWorldState::GlobalValues: the GLOB records of the files with the
		   value the world has given them since, random100 included). Null: no global, and every Function_Global
		   condition reads 0, which is what OpenMW's GlobalVariables does for a name it never saw. */
		const TMap<FString, double>* Globals = nullptr;
		/* The script locals of this actor's reference (UMwWorldState::MutableScriptLocals), which a result script
		   of roadmap stage 5 will write. The declarations come from the store: the SCPT record the NPC_ record
		   names. Null: the reference has written nothing, and a declared local reads 0. Asked under the id the
		   scripts name the reference by (its record id), the same key the frame world and the result script use;
		   a conversation that runs against the world of the game takes the map from that world anyway (step 25
		   portion 4d). */
		TSharedPtr<TMap<FString, double>> ActorLocals;

		/* The world a result script runs against (runtime step 24 portion 3): the state of the game and the
		   content of the load order, which `World/MwScriptWorld.h` needs. Both together, or neither: without them
		   the conversation says what the INFO says and its script does nothing, which is what a test that only
		   looks at the filter and the text wants. */
		UMwWorldState* World = nullptr;
		const FMwContent* Content = nullptr;
	};

	/* Open the conversation with a person: the reference the player activated and its NPC_ record. False when the
	   store is missing or no greeting INFO passes the filter, which is what startDialogue returning false means. */
	bool Start(const FString& NpcRefId, const MwDialogue::FNpcBrief& Npc, const FContext& Context);

	/* Open the conversation with a creature (runtime step 28 portion 10): the reference the player activated and
	   its CREA record. OpenMW talks to a creature as well - Creature::activate of vendor/OpenMW-src
	   /mwclass_creature.cpp:459-462 hands out ActionTalk when the creature is neither in combat nor knocked down -
	   so the same startDialogue runs with a speaker whose bIsNpc is false. What a creature has not (race, class,
	   faction, rank, sex, disposition) stays empty: filter.cpp never asks for it (testActor :43-97,
	   testDisposition :161-167, SelectWrapper::isNpcOnly of selectwrapper.cpp:257-277), and the %variables of a
	   reply that name those fields of the actor get no value (interp_defines.cpp:119-141 reads them from the
	   NPC_ record of the reference). */
	bool Start(const FString& ActorRefId, const FMwEsmCreature& Creature, const FContext& Context);

	// IMwDialogueController
	const FMwDialogueView& View() const override { return View_; }
	void AskTopic(const FString& Topic) override;
	void Choose(int32 Number) override;
	void Goodbye() override;
	bool Bribe(int32 Gold) override;
	bool CheckServiceRefused(int32 Service) override;

	bool Started() const { return bStarted; }
	/* The journal and the pack the filter asks the player about, read again from the world state. A route that
		hands over an item between two steps of one conversation (runtime step 28 portion 2) must be seen by the
		next search of the filter, as the player who picked the item up before clicking the button is. */
	void RefreshPlayerFromWorld();
	// The topics this actor answers, in the order of the store (updateActorKnownTopics).
	TArray<FString> ActorTopics() const;
	// How often each condition the filter could not answer was met over this conversation.
	const TMap<FString, int32>& Unsupported() const { return Unsupported_; }
	/* How often an instruction, a function or a member of a result script was not done, by name: the report of
	   the runner over this conversation (World/MwScriptRunner.h). With `mw.dialogue_debug 1` the same names are
	   said in the history, in the form they are logged in. */
	const TMap<FString, int32>& ScriptUnsupported() const { return ScriptUnsupported_; }
	/* What the last reply asked the game to say: the GMST line of an item that reached or left the pack of the
	   player and of a new journal entry (mwscript_containerextensions.cpp:158-174 and 271-289,
	   journalimp.cpp:90 and 113). The HUD shows them; the conversation does not swallow them. */
	const TArray<FString>& ScriptMessages() const { return ScriptMessages_; }
	// The values of the %variables of a reply, for the window and for a test.
	const MwHypertext::FTextVariables& Variables() const { return Variables_; }

	/* The name of a cell the dialogue filter compares (runtime step 28 portion 6b): World::getCellName of
	   mwworld_worldimp.cpp:680-691 - the NAME of the cell record for an interior and for an exterior that has
	   one, the NAME of its region for an exterior with no name, and the GMST sDefaultCellname when neither is
	   known. The key of the cell ("x,y" outside, the lower-cased name inside) is not that name: the actor of
	   13,-8 stands in "Zainab Camp", and the ANAM cell of an INFO (filter.cpp:137-146) and Function_NotCell
	   (filter.cpp:486-491) compare against the name. */
	static FString CellNameOf(const FMwContent& Content, const FString& CellKey);
	/* The same name for a key that is not the key of a cell record: the key of an interior built from the scene is
	   the FILE of its cell ("interior/ghostgate_tower_of_dusk_eaab2312.cell.json", AMwCell::CellKey of
	   World/MwCell.h:63), and the filter of Data/MwDialogue.h compares an ANAM cell with the NAME of the cell.
	   `InteriorFiles` is that file -> name table, the one UMwWorldSubsystem::InteriorNames keeps (runtime step 28
	   portion 8). A key the table does not know is read as before. */
	static FString CellNameOf(const FMwContent& Content, const FString& CellKey, const TMap<FString, FString>& InteriorFiles);

	// The %variables of a reply for one player, one actor record and one cell (fixDefinesDialog).
	static MwHypertext::FTextVariables MakeVariables(const FMwPlayer& Character, const MwDialogue::FNpcBrief& Npc,
													 const FString& Cell);

private:
	// The body of both Start overloads: the speaker is already built, the cell name comes from the context.
	bool StartWithSpeaker(const FString& ActorRefId, const MwDialogue::FSpeaker& Speaker,
																			 const MwDialogue::FNpcBrief& Brief, const FContext& Context);
	bool OpenGreeting();
	void PublishReply(FMwDialogueEntry::EKind Kind, const MwDialogue::FInfo& Info,
					  const MwDialogue::FDialogue* JournalTopic);
	void UpdateActorKnownTopics();
	TArray<FString> AvailableTopics() const;
	// HyperTextParser::parseHyperText over every dialogue id of the store: the topic ids a text mentions.
	TArray<FString> TopicIdsFromText(const FString& Text) const;
	// DialogueManager::addTopicsFromText: the ids of the text this actor answers and the player did not know.
	TArray<FString> AddTopicsFromText(const FString& Text);
	// The side effects of one result script: the runner over the world of the game, its buttons, its goodbye,
	// the topics it makes known, and the disposition the bar has to show.
	void ApplyScript(const MwDialogue::FInfo& Info);
	/* The journal entry of an answered topic (runtime step 27 portion 2): DialogueManager::executeTopic
	   (dialoguemanagerimp.cpp:315-330) and questionAnswered (:497-505) hand the topic, the INFO and the actor to
	   Journal::addTopic (journalimp.cpp:124-131) when the topic is of type topic and the INFO that answered is one
	   of that topic's own - the INFO of a refusal group is not added. Greetings, persuasion and voice are not of
	   that type, and the script command AddTopic is not an answer at all: it goes to DialogueManager::addTopic
	   (mwscript_dialogueextensions.cpp:97), which only makes the topic known. */
	void AddTopicJournalEntry(const MwDialogue::FDialogue& Topic, const MwDialogue::FInfo& Info);
	// (RefreshPlayerFromWorld, declared above: the filter asks the player for the journal and the pack, both from
	// the state of the world now.)
	/* The filter reads the locals of the actor from the map the world state owns, at the moment of the reply
	   (step 25 portion 4d): a result script of this very conversation may have written them a moment ago, and
	   the next INFO of the same conversation has to see that write. Pointing at the map is not enough for a
	   reply that comes after a write through another path, so every search asks for it again. */
	void ArmActorLocals();
	/* The instructions the last reply could not do: always in the log, and - with `mw.dialogue_debug 1` - also
	   in the history, in the form the log writes them. */
	void SayUnsupported();
	// One entry of the history: the text with its links, laid out over the topics of the list.
	void AddEntry(FMwDialogueEntry::EKind Kind, const FString& Text);
	void AddNotice(const FString& Text);

	FMwDialogueView View_;

	const MwDialogue::FStore* Store_ = nullptr;
	/* The record of the actor as the session reads it: the brief of the NPC_ record for a person, the fields a
	   CREA record has (id, name, script, level) for a creature. It feeds the name of the window, the name the
	   journal writes and the %variables of a reply; the filter reads the speaker, not this. */
	MwDialogue::FNpcBrief ActorBrief_;
	MwDialogue::FSpeaker Speaker_;
	MwDialogue::FPlayer Player_;
	MwDialogue::FState State_;
	MwHypertext::FTextVariables Variables_;
	// The topics the player knows; points to the set of the world state or to OwnKnown_.
	TSet<FString>* Known_ = nullptr;
	TSet<FString> OwnKnown_;
	// The topics this actor answers: the lower-cased id to the id of the store, and the keys in the order of
	// the store.
	TMap<FString, FString> ActorKnownTopics_;
	TArray<FString> ActorOrder_;
	// Every dialogue id of the store, lower-cased: the keyword search of parseTopicIdsFromText.
	MwHypertext::FKeywordSearch AllTopicIds_;
	FString LastTopic_;
	bool bStarted = false;
	// The temporary disposition change of the last bribe, added to the world disposition on top of the base.
	int32 BribeSessionOffset_ = 0;
	TMap<FString, int32> Unsupported_;
	// Runtime step 24 portion 3: the world of the runner, and what the scripts of this conversation did.
	TSharedPtr<FMwScriptWorld> Script_;
	FString ActorId_;
	// The state of the game this conversation writes to (null when it runs on a fake world): the journal of the
	// answered topics goes there (step 27 portion 2).
	UMwWorldState* World_ = nullptr;
	// The load order (runtime step 43: the GMST titles of a service refusal); null in a test without content.
	const FMwContent* Content_ = nullptr;
	// The locals the script of this actor declares: the SCPT record its NPC_ record names.
	TMap<FString, TCHAR> LocalTypes_;
	/* The locals of the reference of this actor, the map UMwWorldState owns for it (step 25 portion 4d). The
	   state is the single owner: the result script writes it through FMwScriptWorld::CommitLocals, the frame
	   scripts write it through the same map, and the filter reads that same map. Held as a shared pointer, so
	   the session cannot be left with a dangling one, and never copied. */
	TSharedPtr<TMap<FString, double>> ActorLocals_;
	TMap<FString, int32> ScriptUnsupported_;
	TArray<FString> ScriptMessages_;
};
