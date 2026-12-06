/* The dialogue window of runtime step 23 (portion 2), the part of it that runs without a viewport:

   - UI/MwDialogueFake: the conversation the window is drawn from in the tests and the frames. Its greeting is
     the one the Python reference of tools/tes3tool/dialogue.py reads for Fargoth, run by run, and the ring
     topic has to give a Choice, because that is what the acceptance of the step asks for.
   - MwLayoutStyledSpans: the break of a paragraph whose words have several colours, which is what makes a
     topic in the text a link of the skins' link colour and the words around it plain.
   - MwDialogueColours: the ink of the window, the three colours FMwUiTheme does not carry read from the
     settings the skins read.

   The window itself needs a viewport to open on, so what is checked here is its data and its geometry; the
   frames of mw.ui_shot window=dialogue are the check of what it draws. */
#include "CoreMinimal.h"
#include "Data/MwBitmapFont.h"
#include "Data/MwFallback.h"
#include "Misc/AutomationTest.h"
#include "Tests/MwTestUtil.h"
#include "UI/MwDialogueFake.h"
#include "UI/MwDialogueWindow.h"
#include "UI/MwUiTheme.h"

namespace MwDialogueUiTest
{
	// A face of 8 px slots and a 16 px line, every slot with ink: enough to check where the lines break and
	// where the box of a link lands, without Data Files.
	FMwBitmapFont FakeFont()
	{
		FMwBitmapFont Font;
		Font.Name = TEXT("fake_face");
		Font.Size = 16.0f;
		Font.Texture = MakeShared<FMwFontTexture>();
		Font.Texture->Name = TEXT("fake_atlas");
		Font.Texture->Width = 128;
		Font.Texture->Height = 128;
		Font.Glyphs.SetNum(MwFontGlyphCount);
		for (FMwFontGlyph& Glyph : Font.Glyphs)
		{
			Glyph.TopLeftX = 0.0f;
			Glyph.TopLeftY = 0.0f;
			Glyph.TopRightX = 8.0f / 128.0f;
			Glyph.TopRightY = 0.0f;
			Glyph.BottomLeftX = 0.0f;
			Glyph.BottomLeftY = 16.0f / 128.0f;
			Glyph.BottomRightX = 8.0f / 128.0f;
			Glyph.BottomRightY = 16.0f / 128.0f;
			Glyph.Advance = 8.0f;
			Glyph.Height = 16.0f;
			Glyph.Kerning = 0.0f;
			Glyph.Ascent = 12.0f;
		}
		return Font;
	}

	FString PlainText(const FMwDialogueEntry& Entry)
	{
		FString Out;
		for (const FMwDialogueRun& Run : Entry.Runs)
		{
			Out += Run.Text;
		}
		return Out;
	}
}

// ------------------------------------------------------------------ the fake conversation

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwDialogueFakeTest, "MorrowindUE.UI.DialogueFake", MW_TEST_FLAGS)

bool FMwDialogueFakeTest::RunTest(const FString&)
{
	FMwDialogueFake Fake;
	const FMwDialogueView& V = Fake.View();

	TestEqual(TEXT("the title of the window is the name of the NPC"), V.NpcName, FString(TEXT("Fargoth")));
	// The disposition of the NPC_ record, the number over the bar.
	TestEqual(TEXT("the disposition of Fargoth"), V.Disposition, 50);
	TestEqual(TEXT("one entry when the talk opens"), V.History.Num(), 1);
	TestTrue(TEXT("it is the greeting"), V.History[0].Kind == FMwDialogueEntry::EKind::Greeting);

	// The greeting of "Greeting 5" as the reference reads it, and as tests/fixtures/runtime/hypertext.json
	// keeps the runs of it.
	TestEqual(TEXT("the greeting word for word"), MwDialogueUiTest::PlainText(V.History[0]),
		FString(TEXT("I misplaced my silver ring.")));
	TestEqual(TEXT("three runs"), V.History[0].Runs.Num(), 3);
	TestEqual(TEXT("the link of the greeting"), V.History[0].Runs[1].Topic, FString(TEXT("ring")));
	TestEqual(TEXT("the link is the word itself"), V.History[0].Runs[1].Text, FString(TEXT("ring")));
	TestEqual(TEXT("the point after it is plain"), V.History[0].Runs[2].Topic, FString());

	// The list of the right: case-insensitive alphabetical, as OpenMW sorts the keywords.
	TestTrue(TEXT("the ring is a topic"), V.Topics.ContainsByPredicate([](const FString& T)
	{
		return T.Equals(TEXT("ring"), ESearchCase::IgnoreCase);
	}));
	bool bSorted = true;
	for (int32 I = 1; I < V.Topics.Num(); ++I)
	{
		bSorted = bSorted && V.Topics[I - 1].ToLower().Compare(V.Topics[I].ToLower()) <= 0;
	}
	TestTrue(TEXT("the topics are in the order of the list"), bSorted);

	// The ring: the title of the topic, the answer, and the two buttons of the quest.
	Fake.AskTopic(TEXT("ring"));
	TestEqual(TEXT("asked once"), Fake.AskCount(), 1);
	TestEqual(TEXT("three entries now"), Fake.View().History.Num(), 3);
	TestTrue(TEXT("the topic title"), Fake.View().History[1].Kind == FMwDialogueEntry::EKind::Topic);
	TestEqual(TEXT("the title is the topic"), MwDialogueUiTest::PlainText(Fake.View().History[1]), FString(TEXT("ring")));
	TestTrue(TEXT("the answer"), Fake.View().History[2].Kind == FMwDialogueEntry::EKind::Answer);
	TestEqual(TEXT("two choices wait"), Fake.View().Choices.Num(), 2);
	TestEqual(TEXT("the first choice is 1"), Fake.View().Choices[0].Number, 1);
	TestEqual(TEXT("the second is 2"), Fake.View().Choices[1].Number, 2);
	TestTrue(TEXT("the answer of the quest names a new topic"), Fake.View().Topics.Contains(TEXT("Alit")));
	// A topic learnt is put in the order of the list, not appended to it.
	bool bSortedAgain = true;
	for (int32 I = 1; I < Fake.View().Topics.Num(); ++I)
	{
		bSortedAgain = bSortedAgain
			&& Fake.View().Topics[I - 1].ToLower().Compare(Fake.View().Topics[I].ToLower()) <= 0;
	}
	TestTrue(TEXT("the list is still in the order of the list"), bSortedAgain);

	/* A choice answered: the buttons go, and the history gains the line the player chose, the answer of the NPC
	   to it, and the notice of the journal line the result script would write (stage 5 has no journal yet) -
	   six entries in all, the three of the ring plus these three. */
	Fake.Choose(1);
	TestEqual(TEXT("no choice waits"), Fake.View().Choices.Num(), 0);
	TestEqual(TEXT("six entries"), Fake.View().History.Num(), 6);
	TestTrue(TEXT("the line the player chose"), Fake.View().History[3].Kind == FMwDialogueEntry::EKind::Choice);
	TestEqual(TEXT("the line is the text of the button"), MwDialogueUiTest::PlainText(Fake.View().History[3]),
		FString(TEXT("Yes, I will help you.")));
	TestTrue(TEXT("the answer to the choice"), Fake.View().History[4].Kind == FMwDialogueEntry::EKind::Answer);
	TestTrue(TEXT("the journal line of the result script"),
		Fake.View().History[5].Kind == FMwDialogueEntry::EKind::Notice);
	Fake.Choose(2);
	TestEqual(TEXT("the second answer too"), Fake.View().Choices.Num(), 0);
	TestTrue(TEXT("a notice of what is not done yet"),
		Fake.View().History.Last().Kind == FMwDialogueEntry::EKind::Notice);

	// A topic the fake has no line for is a notice, not an empty answer.
	Fake.AskTopic(TEXT("something else"));
	TestTrue(TEXT("the notice"), Fake.View().History.Last().Kind == FMwDialogueEntry::EKind::Notice);

	// Goodbye ends the talk; the window closes on bEnded.
	TestFalse(TEXT("the talk has not ended yet"), Fake.View().bEnded);
	Fake.Goodbye();
	TestTrue(TEXT("goodbye ends it"), Fake.bEnded());
	TestEqual(TEXT("goodbye counted"), Fake.GoodbyeCount(), 1);
	return true;
}

// ------------------------------------------------------------------ the layout of several colours

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwDialogueStyledTextTest, "MorrowindUE.UI.DialogueStyledText", MW_TEST_FLAGS)

bool FMwDialogueStyledTextTest::RunTest(const FString&)
{
	const FMwBitmapFont Font = MwDialogueUiTest::FakeFont();

	// 8 px to a glyph and a space: "one two" is 56, "three" would not fit under 100, so the break lands where
	// MwLayoutText of Data/MwBitmapFont puts it.
	TArray<FMwDialogueSpan> Spans;
	Spans.Add(FMwDialogueSpan{ TEXT("one two "), FLinearColor::White, FString() });
	Spans.Add(FMwDialogueSpan{ TEXT("three"), FLinearColor::Red, TEXT("T") });
	Spans.Add(FMwDialogueSpan{ TEXT(" four five"), FLinearColor::White, FString() });
	const FMwStyledParagraph P = MwLayoutStyledSpans(Font, Spans, 100.0f, 1);

	TestEqual(TEXT("three lines"), P.Lines, 3);
	TestEqual(TEXT("the height is three line boxes"), P.Height, 48.0f);
	TestEqual(TEXT("the box the text breaks to"), P.Width, 100.0f);
	// 3 + 3 + 5 + 4 + 4 letters; the spaces move the pen and draw nothing.
	TestEqual(TEXT("one glyph per letter"), P.Glyphs.Num(), 19);
	TestEqual(TEXT("the colours of the spans"), P.SpanColors.Num(), 3);
	TestEqual(TEXT("the topic of the middle span"), P.SpanTopics[1], FString(TEXT("T")));

	int32 LinkGlyphs = 0;
	float LinkX0 = 1000.0f, LinkX1 = -1.0f, LinkY0 = 1000.0f, LinkY1 = -1.0f;
	for (const FMwStyledGlyph& G : P.Glyphs)
	{
		if (G.Span != 1)
		{
			continue;
		}
		++LinkGlyphs;
		LinkX0 = FMath::Min(LinkX0, G.X);
		LinkX1 = FMath::Max(LinkX1, G.X + G.Width);
		LinkY0 = FMath::Min(LinkY0, G.Y);
		LinkY1 = FMath::Max(LinkY1, G.Y + G.Height);
		TestEqual(TEXT("the link is on the second line"), G.Line, 1);
	}
	TestEqual(TEXT("five letters of the link"), LinkGlyphs, 5);
	// The link starts the second line: the words before it filled the first.
	TestEqual(TEXT("the link starts at the left edge"), LinkX0, 0.0f);
	TestEqual(TEXT("the link is five glyphs wide"), LinkX1 - LinkX0, 40.0f);
	// The second line box starts at 16; the image of a glyph hangs FontSize - Ascent below its top.
	TestEqual(TEXT("the link sits in the second line box"), LinkY0, 20.0f);
	TestEqual(TEXT("and is a line box tall"), LinkY1 - LinkY0, 16.0f);

	// A span that ends with a space and the next one do not make two spaces of it: the pen of the second line
	// is the words and one space between them.
	TArray<FMwDialogueSpan> Joined;
	Joined.Add(FMwDialogueSpan{ TEXT("ab "), FLinearColor::White, FString() });
	Joined.Add(FMwDialogueSpan{ TEXT("cd"), FLinearColor::White, FString() });
	const FMwStyledParagraph J = MwLayoutStyledSpans(Font, Joined, 0.0f, 1);
	TestEqual(TEXT("one line"), J.Lines, 1);
	TestEqual(TEXT("four letters"), J.Glyphs.Num(), 4);
	float LastRight = 0.0f;
	for (const FMwStyledGlyph& G : J.Glyphs)
	{
		LastRight = FMath::Max(LastRight, G.X + G.Width);
	}
	// ab (16) + space (8) + cd (16)
	TestEqual(TEXT("one space between the spans"), LastRight, 40.0f);

	// The zoom of the bitmap: the break works in the unscaled box, as MwLayoutText does, and the box and the
	// line boxes are doubled.
	const FMwStyledParagraph Z = MwLayoutStyledSpans(Font, Spans, 100.0f, 2);
	TestEqual(TEXT("the same three lines"), Z.Lines, 3);
	TestEqual(TEXT("the box is doubled"), Z.Width, 200.0f);
	TestEqual(TEXT("the line boxes are doubled"), Z.Height, 96.0f);
	return true;
}

// ------------------------------------------------------------------ the ink of the window

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwDialogueColoursTest, "MorrowindUE.UI.DialogueColours", MW_TEST_FLAGS)

bool FMwDialogueColoursTest::RunTest(const FString&)
{
	const FMwUiTheme Theme;   // the colours of the skins, as the theme holds them before any load
	FMwFallback Settings;
	Settings.Add(TEXT("fontcolor_color_link"), TEXT("10,20,30"));
	Settings.Add(TEXT("fontcolor_color_link_over"), TEXT("40,50,60"));
	Settings.Add(TEXT("fontcolor_color_notify"), TEXT("70,80,90"));

	const FMwDialogueColours C = MwDialogueColours(Theme, &Settings);
	TestTrue(TEXT("the normal ink is the theme's"), C.Normal == Theme.Text());
	TestTrue(TEXT("the heading is the theme's header"), C.Header == Theme.Header());
	TestTrue(TEXT("the link colour of the settings"),
		C.Link == FLinearColor(10 / 255.f, 20 / 255.f, 30 / 255.f));
	TestTrue(TEXT("the link of a hovered word"),
		C.LinkHover == FLinearColor(40 / 255.f, 50 / 255.f, 60 / 255.f));
	TestTrue(TEXT("a line of the game"),
		C.Notice == FLinearColor(70 / 255.f, 80 / 255.f, 90 / 255.f));

	// Without the settings the colours of Morrowind's own fallback.cfg stand.
	const FMwDialogueColours D = MwDialogueColours(Theme, nullptr);
	TestTrue(TEXT("fontcolor_color_link of the game"),
		D.Link == FLinearColor(112 / 255.f, 126 / 255.f, 207 / 255.f));
	TestTrue(TEXT("fontcolor_color_link_over of the game"),
		D.LinkHover == FLinearColor(143 / 255.f, 155 / 255.f, 218 / 255.f));

	// The window is the size of openmw_dialogue_window.layout.
	TestEqual(TEXT("the width of the layout"), FMwUiDialogueWindow::WindowWidth, 588.0f);
	TestEqual(TEXT("the height of the layout"), FMwUiDialogueWindow::WindowHeight, 433.0f);
	return true;
}
