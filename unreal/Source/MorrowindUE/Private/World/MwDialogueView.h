#pragma once

#include "CoreMinimal.h"

// The contract between the logic of a conversation (World/MwDialogueSession, runtime step 23 portion 1) and the
// dialogue window (UI/MwDialogueWindow, portion 2): what the window shows and the four things the player can do.
// The window never decides anything; it draws an FMwDialogueView and calls IMwDialogueController.

// One run of the text of an entry: plain text, or a topic the player can click (Data/MwHypertext runs).
struct FMwDialogueRun
{
	FString Text;
	// Empty for plain text; the topic id (as the dialogue store knows it) for a link.
	FString Topic;
};

// One entry of the history pane, in the order it was said.
struct FMwDialogueEntry
{
	enum class EKind : uint8
	{
		Greeting,   // what the NPC said when the conversation opened
		Topic,      // the title of a topic the player asked about (drawn as a heading)
		Answer,     // what the NPC answered
		Choice,     // the text of the answer the player chose
		Notice      // a line of the game (a topic was learnt, "not done yet" in development builds)
	};
	EKind Kind = EKind::Answer;
	TArray<FMwDialogueRun> Runs;
};

// A button of a Choice: its text and the number the INFOs test with Function_Choice.
struct FMwDialogueChoice
{
	FString Text;
	int32 Number = 0;
};

// Everything the window draws.
struct FMwDialogueView
{
	FString NpcName;
	// 0..100, the bar under the name.
	int32 Disposition = 0;
	// The gold_001 the pack holds, for the bribe button; -1 when the window is not over a person.
	int32 AvailableBribeGold = -1;
	TArray<FMwDialogueEntry> History;
	// The topics of the right-hand list, in the order of the list (case-insensitive alphabetical, as OpenMW).
	TArray<FString> Topics;
	/* Runtime step 42: the services the NPC offers, shown above the topics (DialogueWindow::updateTopics: Training
	   is sServiceTrainingTitle), and the record id of the NPC the window opens a service for. */
	TArray<FString> Services;
	// Runtime step 43: the ServiceType of each row of Services (mwbase/dialoguemanager.hpp: Barter 1, Training 4,
	// Travel 5).
	TArray<int32> ServiceKinds;
	FString NpcId;
	// Non-empty while a Choice waits for an answer: the window shows these buttons and nothing else is clickable.
	TArray<FMwDialogueChoice> Choices;
	// True once Goodbye ran in a reply script (DialogueManager::goodbye): the topics and the links are locked and
	// only "Goodbye" answers; the window stays open until the player says goodbye.
	bool bGoodbyeOnly = false;
	// True once the player said goodbye: the window closes.
	bool bEnded = false;
};

// The four actions of the window. The view is read again after each call.
class IMwDialogueController
{
public:
	virtual ~IMwDialogueController() = default;
	virtual const FMwDialogueView& View() const = 0;
	// A click on a topic of the list or on a link of the history.
	virtual void AskTopic(const FString& Topic) = 0;
	// A click on a Choice button.
	virtual void Choose(int32 Number) = 0;
	// The Goodbye button (or Esc).
	virtual void Goodbye() = 0;
	// The Bribe button: offer `Gold` gold_001 to the NPC (DialogueManager::bribe).
	virtual bool Bribe(int32 Gold) { return false; }
	/* Runtime step 43: DialogueManager::checkServiceRefused before a service window opens. True when the topic
	   "Service Refusal" answered for that ServiceType: the answer is in the history and the window stays shut. */
	virtual bool CheckServiceRefused(int32 Service) { return false; }
};
