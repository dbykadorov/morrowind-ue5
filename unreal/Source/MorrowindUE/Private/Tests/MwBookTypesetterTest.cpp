#include "Data/MwBitmapFont.h"
#include "Data/MwBookTypesetter.h"
#include "Misc/AutomationTest.h"
#include "Tests/MwTestUtil.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwBookTypesetterTest, "MorrowindUE.Data.BookTypesetter", MW_TEST_FLAGS)

bool FMwBookTypesetterTest::RunTest(const FString&)
{
	FMwBitmapFont Font;
	Font.Glyphs.SetNum(256);
	for (FMwFontGlyph& Glyph : Font.Glyphs)
	{
		Glyph.Advance = 5.0f;
	}
	MwJournal::FView View;
	MwJournal::FSection& Section = View.AddDefaulted_GetRef();
	Section.Kind = TEXT("sample");
	Section.Gap = 0;
	Section.Align = TEXT("center");
	Section.Runs.AddDefaulted_GetRef().Text = TEXT("abcdef");

	const MwBook::FBook Book = MwBook::Typeset(Font, View, 20, 60, 10, true);
	if (!TestEqual(TEXT("one page"), Book.Pages.Num(), 1))
	{
		return false;
	}
	const TArray<MwBook::FLine>& Lines = Book.Pages[0].Lines;
	if (!TestEqual(TEXT("long word wraps"), Lines.Num(), 2))
	{
		return false;
	}
	if (TestEqual(TEXT("one run per line"), Lines[0].Runs.Num() + Lines[1].Runs.Num(), 2)
		&& Lines[0].Runs.Num() == 1 && Lines[1].Runs.Num() == 1)
	{
		TestEqual(TEXT("first piece"), Lines[0].Runs[0].Text, TEXT("abcd"));
		TestEqual(TEXT("last piece"), Lines[1].Runs[0].Text, TEXT("ef"));
	}
	TestEqual(TEXT("centered left"), Lines[1].Left, 5);
	TestEqual(TEXT("centered right"), Lines[1].Right, 15);

	MwJournal::FView SpaceView;
	MwJournal::FSection& SpaceSection = SpaceView.AddDefaulted_GetRef();
	SpaceSection.Gap = 0;
	SpaceSection.Runs.AddDefaulted_GetRef().Text = TEXT("one two");

	const MwBook::FBook SpaceBook = MwBook::Typeset(Font, SpaceView, 35, 60, 10, true);
	if (TestEqual(TEXT("spacing one page"), SpaceBook.Pages.Num(), 1))
	{
		const TArray<MwBook::FLine>& SpaceLines = SpaceBook.Pages[0].Lines;
		if (TestEqual(TEXT("spacing one line"), SpaceLines.Num(), 1))
		{
			const TArray<MwBook::FRun>& SpaceRuns = SpaceLines[0].Runs;
			if (TestEqual(TEXT("spacing one run"), SpaceRuns.Num(), 1))
			{
				TestEqual(TEXT("spacing text"), SpaceRuns[0].Text, TEXT("one two"));
			}
			TestEqual(TEXT("spacing right"), SpaceLines[0].Right, 35);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwBookPageLayoutTest, "MorrowindUE.Data.BookPageLayout", MW_TEST_FLAGS)

bool FMwBookPageLayoutTest::RunTest(const FString&)
{
	FMwBitmapFont Font;
	Font.Glyphs.SetNum(256);
	for (FMwFontGlyph& Glyph : Font.Glyphs)
	{
		Glyph.Advance = 5.0f;
	}
	MwJournal::FView View;
	MwJournal::FSection& First = View.AddDefaulted_GetRef();
	First.Gap = 0;
	First.Runs.AddDefaulted_GetRef().Text = TEXT("ab");
	MwJournal::FRun& Link = First.Runs.AddDefaulted_GetRef();
	Link.Text = TEXT("cd");
	Link.Style = TEXT("link");
	Link.Link = TEXT("next");

	MwJournal::FSection& Second = View.AddDefaulted_GetRef();
	Second.Gap = 0;
	Second.Runs.AddDefaulted_GetRef().Text = TEXT("xy");
	Second.Runs.AddDefaulted_GetRef().bBreak = true;
	Second.Runs.AddDefaulted_GetRef().Text = TEXT("z");

	const MwBook::FBook Bound = MwBook::Typeset(Font, View, 20, 20, 10, false);
	if (TestEqual(TEXT("section pagination"), Bound.Pages.Num(), 2))
	{
		TestEqual(TEXT("second section kept together"), Bound.Pages[1].Lines.Num(), 2);
		if (TestEqual(TEXT("first section has one line"), Bound.Pages[0].Lines.Num(), 1))
		{
			const auto& Runs = Bound.Pages[0].Lines[0].Runs;
			if (TestEqual(TEXT("one run per style"), Runs.Num(), 2))
			{
				TestEqual(TEXT("link target"), Runs[1].Link, TEXT("next"));
				TestEqual(TEXT("link style"), Runs[1].Style, TEXT("link"));
				TestEqual(TEXT("link left"), Runs[1].Left, 10);
				TestEqual(TEXT("link right"), Runs[1].Right, 20);
			}
		}
	}

	const MwBook::FBook Flow = MwBook::Typeset(Font, View, 20, 20, 10, true);
	if (TestEqual(TEXT("flow pagination"), Flow.Pages.Num(), 2))
	{
		TestEqual(TEXT("flow fills first page"), Flow.Pages[0].Lines.Num(), 2);
		TestEqual(TEXT("flow continues on second page"), Flow.Pages[1].Lines.Num(), 1);
		TestEqual(TEXT("continuous page coordinates"), Flow.Pages[0].Bottom, Flow.Pages[1].Top);
	}
	return true;
}
