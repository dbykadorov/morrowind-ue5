/* MwDialogueFake.cpp */
#include "UI/MwDialogueFake.h"
#include "MwLog.h"

namespace
{
	// Synthetic test text: the words before the topic, the topic, the point after it.
	const TCHAR* GreetingBefore = TEXT("I misplaced my silver ");
	const TCHAR* GreetingLink = TEXT("ring");
	const TCHAR* GreetingAfter = TEXT(".");

	// What the fake answers for the topics of the list. The words of the reference are Fargoth's; the rest is
	// ours, since the answers of the real INFOs come from World/MwDialogueSession.
	struct FAnswer
	{
		const TCHAR* Topic;
		const TCHAR* Text;
	};
	const FAnswer Answers[] =
	{
		{ TEXT("background"), TEXT("I was born in Grahtwood. We came up the river when the Imperials started ")
			TEXT("taking the wood.") },
		{ TEXT("Bitter Coast region"), TEXT("The Bitter Coast is mud and water and mosquitoes, but it is home. ")
			TEXT("My mother says the Ashlands are drier.") },
		{ TEXT("boat"), TEXT("A boat came up the river at night. The Imperials were in it, and I have not seen ")
			TEXT("my ring since.") },
		{ TEXT("ship"), TEXT("The ship that brought you goes back to Ebonheart when the tide serves.") },
		{ TEXT("the Imperials"), TEXT("They measure the trees and write in their books. My father says they will ")
			TEXT("take the wood next.") },
	};

	// The two buttons of the ring quest, the numbers its INFOs test with Function_Choice.
	const TCHAR* ChoiceHelp = TEXT("Yes, I will help you.");
	const TCHAR* ChoiceRefuse = TEXT("No, I am not going to help you.");
}

FMwDialogueFake::FMwDialogueFake()
{
	View_.NpcName = TEXT("Fargoth");
	// The disposition of the NPC record, what the bar under the name shows.
	View_.Disposition = 50;
	View_.History.Add(GreetingEntry());
	// The topics the player knows and the NPC can speak, in the order of the list: case-insensitive alphabetical.
	View_.Topics = {
		TEXT("background"),
		TEXT("Bitter Coast region"),
		TEXT("boat"),
		TEXT("ring"),
		TEXT("ship"),
		TEXT("the Imperials"),
	};
}

FMwDialogueEntry FMwDialogueFake::GreetingEntry()
{
	FMwDialogueEntry Entry;
	Entry.Kind = FMwDialogueEntry::EKind::Greeting;
	Entry.Runs.Add(FMwDialogueRun{ GreetingBefore, FString() });
	Entry.Runs.Add(FMwDialogueRun{ GreetingLink, TEXT("ring") });
	Entry.Runs.Add(FMwDialogueRun{ GreetingAfter, FString() });
	return Entry;
}

void FMwDialogueFake::AddEntry(FMwDialogueEntry::EKind Kind, const FString& Text)
{
	FMwDialogueEntry Entry;
	Entry.Kind = Kind;
	Entry.Runs.Add(FMwDialogueRun{ Text, FString() });
	View_.History.Add(MoveTemp(Entry));
}

void FMwDialogueFake::AddAnswer(const FString& Text)
{
	AddEntry(FMwDialogueEntry::EKind::Answer, Text);
}

void FMwDialogueFake::AskTopic(const FString& Topic)
{
	++Asks;
	// The title of the topic the player asked, drawn as a heading.
	AddEntry(FMwDialogueEntry::EKind::Topic, Topic);

	if (Topic.Equals(TEXT("ring"), ESearchCase::IgnoreCase))
	{
		/* The answer of the ring quest. The Alit it names is a new topic: the window has to show it in the list
		   of the right, which is what AddTopic does in the real session. */
		FMwDialogueEntry Answer;
		Answer.Kind = FMwDialogueEntry::EKind::Answer;
		Answer.Runs.Add(FMwDialogueRun{ TEXT("You mean my ring? Oh, I don't know how to thank you! An "), FString() });
		Answer.Runs.Add(FMwDialogueRun{ TEXT("Alit"), TEXT("Alit") });
		Answer.Runs.Add(FMwDialogueRun{ FString(TEXT(" swallowed it - I saw the beast take it down by the river. ")
			TEXT("Will you help me get it back?")), FString() });
		View_.History.Add(MoveTemp(Answer));
		// The topic the answer names, not the one that was asked: the player learns it now.
		if (!View_.Topics.ContainsByPredicate([](const FString& T)
		{
			return T.Equals(TEXT("Alit"), ESearchCase::IgnoreCase);
		}))
		{
			View_.Topics.Add(TEXT("Alit"));
			// The order of the list, not the order they were learnt.
			View_.Topics.Sort([](const FString& A, const FString& B)
			{
				return A.ToLower().Compare(B.ToLower()) < 0;
			});
		}
		View_.Choices = {
			FMwDialogueChoice{ ChoiceHelp, 1 },
			FMwDialogueChoice{ ChoiceRefuse, 2 },
		};
		UE_LOG(LogMw, Display, TEXT("mw dialogue fake: asked '%s', %d choices wait"), *Topic, View_.Choices.Num());
		return;
	}

	for (const FAnswer& Answer : Answers)
	{
		if (Topic.Equals(Answer.Topic, ESearchCase::IgnoreCase))
		{
			AddAnswer(Answer.Text);
			UE_LOG(LogMw, Display, TEXT("mw dialogue fake: asked '%s'"), *Topic);
			return;
		}
	}
	// A topic the fake has no line for: the notice the window draws in the ink of fontcolour=notify.
	AddEntry(FMwDialogueEntry::EKind::Notice, FString::Printf(TEXT("The fake has nothing to say about '%s'."), *Topic));
}

void FMwDialogueFake::Choose(int32 Number)
{
	++Chooses;
	for (const FMwDialogueChoice& Choice : View_.Choices)
	{
		if (Choice.Number == Number)
		{
			// The line of the answer the player chose, then what the NPC said to it.
			AddEntry(FMwDialogueEntry::EKind::Choice, Choice.Text);
			break;
		}
	}
	View_.Choices.Reset();
	if (Number == 1)
	{
		AddAnswer(TEXT("Thank you! I will not forget it, I promise. Take this, it is more useful to you than to me."));
	}
	else
	{
		AddAnswer(TEXT("Oh. All right. I will ask the others, I suppose."));
	}
	// The result script of the real INFO writes the journal; the journal is stage 5 of the roadmap.
	AddEntry(FMwDialogueEntry::EKind::Notice, TEXT("Journal \"MS_FargothRing\" is not done yet (stage 5)."));
	UE_LOG(LogMw, Display, TEXT("mw dialogue fake: choice %d"), Number);
}

void FMwDialogueFake::Goodbye()
{
	++Goodbyes;
	View_.bEnded = true;
	UE_LOG(LogMw, Display, TEXT("mw dialogue fake: goodbye"));
}
