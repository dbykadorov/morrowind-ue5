#pragma once

#include "CoreMinimal.h"
#include "World/MwDialogueView.h"

/* A conversation that is not the game's: the dialogue window is drawn from it in the tests and in the frames of
   mw.ui_shot window=dialogue, before World/MwDialogueSession is wired to it (runtime step 23, portion 2).

   What it says is the first playable scene of Morrowind as the Python reference of tools/tes3tool reads it:
   Fargoth in Fargoth's hiding place, disposition 50, the greeting of "Greeting 5" with "ring" as a topic link
   (the same three runs tests/fixtures/runtime/hypertext.json keeps), and the ring quest giving a Choice. The
   answers of the other topics are ours - the point is that the window has something to draw for every kind of
   entry: a greeting, a topic title, an answer, a link, a choice, a notice. */
class FMwDialogueFake : public IMwDialogueController
{
public:
	FMwDialogueFake();

	virtual const FMwDialogueView& View() const override { return View_; }
	virtual void AskTopic(const FString& Topic) override;
	virtual void Choose(int32 Number) override;
	virtual void Goodbye() override;

	// What the window and a test read back.
	bool bEnded() const { return View_.bEnded; }
	int32 AskCount() const { return Asks; }
	int32 ChooseCount() const { return Chooses; }
	int32 GoodbyeCount() const { return Goodbyes; }

	// The greeting of the reference, split as the hypertext parser splits it.
	static FMwDialogueEntry GreetingEntry();

private:
	void AddEntry(FMwDialogueEntry::EKind Kind, const FString& Text);
	void AddAnswer(const FString& Text);

	FMwDialogueView View_;
	// How often each action ran, for the log of a dev command and for a test.
	int32 Asks = 0;
	int32 Chooses = 0;
	int32 Goodbyes = 0;
};
