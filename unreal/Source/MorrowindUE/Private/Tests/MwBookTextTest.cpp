/* Runtime step 42: the text of a book record (Data/MwBookText.h). No ESM: the parser and the sections
   are checked against the literal markup of the test cases, with synthetic project coverage. */

#include "CoreMinimal.h"
#include "Data/MwBookText.h"
#include "Misc/AutomationTest.h"
#include "Tests/MwTestUtil.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwBookTextTest, "MorrowindUE.Data.BookText", MW_TEST_FLAGS)

bool FMwBookTextTest::RunTest(const FString&)
{
	// 1. a centered <div> and the text of the book
	{
		const TArray<MwBookText::FBlock> Blocks = MwBookText::Parse(TEXT("<DIV ALIGN=\"CENTER\">Title<BR>Line two<BR>"));
		TestEqual(TEXT("case 1: a block"), Blocks.Num(), 1);
		if (Blocks.Num() == 1)
		{
			TestEqual(TEXT("case 1: text"), Blocks[0].Text, TEXT("Title\nLine two"));
			TestEqual(TEXT("case 1: align"), Blocks[0].Align, TEXT("center"));
			TestFalse(TEXT("case 1: not an image"), Blocks[0].bImage);
		}
	}

	// 2. plain input is one left-aligned text block
	{
		const TArray<MwBookText::FBlock> Blocks = MwBookText::Parse(TEXT("No tags at all"));
		TestEqual(TEXT("case 2: one block"), Blocks.Num(), 1);
		if (Blocks.Num() == 1)
		{
			TestEqual(TEXT("case 2: text"), Blocks[0].Text, TEXT("No tags at all"));
			TestEqual(TEXT("case 2: align"), Blocks[0].Align, TEXT("left"));
			TestFalse(TEXT("case 2: not an image"), Blocks[0].bImage);
		}
	}

	// 3. a <p> and a <br>; the trailing text is preserved
	{
		const TArray<MwBookText::FBlock> Blocks = MwBookText::Parse(TEXT("A<P>B<BR>C"));
		TestEqual(TEXT("case 3: a block"), Blocks.Num(), 1);
		if (Blocks.Num() == 1)
		{
			TestEqual(TEXT("case 3: text"), Blocks[0].Text, TEXT("A\n\nB\nC"));
			TestEqual(TEXT("case 3: align"), Blocks[0].Align, TEXT("left"));
		}
	}

	// 4. a leading <br> is ignored
	{
		const TArray<MwBookText::FBlock> Blocks = MwBookText::Parse(TEXT("<BR>Text<BR>"));
		TestEqual(TEXT("case 4: a block"), Blocks.Num(), 1);
		if (Blocks.Num() == 1)
		{
			TestEqual(TEXT("case 4: text"), Blocks[0].Text, TEXT("Text"));
		}
	}

	// 5. the raw newline after <br> is ignored
	{
		const TArray<MwBookText::FBlock> Blocks = MwBookText::Parse(TEXT("A<BR>\nB<BR>"));
		TestEqual(TEXT("case 5: a block"), Blocks.Num(), 1);
		if (Blocks.Num() == 1)
		{
			TestEqual(TEXT("case 5: text"), Blocks[0].Text, TEXT("A\nB"));
		}
	}

	// 6. a <font> tag is ignored (the colour and the face are not ported)
	{
		const TArray<MwBookText::FBlock> Blocks = MwBookText::Parse(TEXT("<FONT COLOR=\"000000\">A<BR></FONT>B<BR>"));
		TestEqual(TEXT("case 6: two blocks"), Blocks.Num(), 2);
		if (Blocks.Num() == 2)
		{
			TestEqual(TEXT("case 6: first text"), Blocks[0].Text, TEXT("A"));
			TestEqual(TEXT("case 6: second text"), Blocks[1].Text, TEXT("B"));
		}
	}

	// 7. an <img> is an image block; the text after it is a text block
	{
		const TArray<MwBookText::FBlock> Blocks = MwBookText::Parse(TEXT("<IMG SRC=\"bookart\\x.bmp\" WIDTH=\"10\" HEIGHT=\"20\"><BR>T<BR>"));
		TestEqual(TEXT("case 7: two blocks"), Blocks.Num(), 2);
		if (Blocks.Num() >= 2)
		{
			TestTrue(TEXT("case 7: the first block is an image"), Blocks[0].bImage);
			TestEqual(TEXT("case 7: image src"), Blocks[0].ImageSrc, TEXT("bookart\\x.bmp"));
			TestEqual(TEXT("case 7: image width"), Blocks[0].ImageWidth, 10);
			TestEqual(TEXT("case 7: image height"), Blocks[0].ImageHeight, 20);
			TestTrue(TEXT("case 7: the last block is a text block"), !Blocks[1].bImage);
			TestTrue(TEXT("case 7: the last text contains T"), Blocks[1].Text.Contains(TEXT("T")));
		}
	}

	// 8. the sections of the blocks of case 1
	{
		const TArray<MwBookText::FBlock> Blocks = MwBookText::Parse(TEXT("<DIV ALIGN=\"CENTER\">Title<BR>Line two<BR>"));
		const MwJournal::FView View = MwBookText::Sections(Blocks);
		TestEqual(TEXT("case 8: one section"), View.Num(), 1);
		if (View.Num() == 1)
		{
			TestEqual(TEXT("case 8: kind"), View[0].Kind, TEXT("book"));
			TestEqual(TEXT("case 8: gap"), View[0].Gap, 0);
			TestEqual(TEXT("case 8: align"), View[0].Align, TEXT("center"));
			TestEqual(TEXT("case 8: three runs"), View[0].Runs.Num(), 3);
			if (View[0].Runs.Num() == 3)
			{
				TestEqual(TEXT("case 8: first run"), View[0].Runs[0].Text, TEXT("Title"));
				TestFalse(TEXT("case 8: first run is not a break"), View[0].Runs[0].bBreak);
				TestTrue(TEXT("case 8: middle run is a break"), View[0].Runs[1].bBreak);
				TestEqual(TEXT("case 8: third run"), View[0].Runs[2].Text, TEXT("Line two"));
				TestFalse(TEXT("case 8: third run is not a break"), View[0].Runs[2].bBreak);
			}
		}
	}

	// 9. an unterminated tag: the parse ends and what there is is returned
	{
		const TArray<MwBookText::FBlock> Blocks = MwBookText::Parse(TEXT("<DIV ALIGN=\"CENTER\">x<BR"));
		(void)Blocks;    // no crash is the check
	}

	// 10. Runtime step 42: the quotes of the game (bytes 0x93, 0x94 of WINDOWS-1252) are quotes, not control codes.
	{
		FString Quoted = TEXT("Ax<BR>");
		Quoted[0] = static_cast<TCHAR>(0x93);
		Quoted[1] = static_cast<TCHAR>(0x94);
		const TArray<MwBookText::FBlock> Blocks = MwBookText::Parse(Quoted);
		if (TestEqual(TEXT("one block"), Blocks.Num(), 1))
		{
			TestEqual(TEXT("left quote"), static_cast<int32>(Blocks[0].Text[0]), 0x201C);
			TestEqual(TEXT("right quote"), static_cast<int32>(Blocks[0].Text[1]), 0x201D);
		}
	}

	// 11. a single-quoted right-align <div>: Alpha is right-aligned, Beta is left-aligned
	{
		const TArray<MwBookText::FBlock> Blocks = MwBookText::Parse(TEXT("<DIV ALIGN='RIGHT'>Alpha</DIV>Beta"));
		TestEqual(TEXT("case 11: two blocks"), Blocks.Num(), 2);
		if (Blocks.Num() == 2)
		{
			TestEqual(TEXT("case 11: first text"), Blocks[0].Text, TEXT("Alpha"));
			TestEqual(TEXT("case 11: first align"), Blocks[0].Align, TEXT("right"));
			TestEqual(TEXT("case 11: second text"), Blocks[1].Text, TEXT("Beta"));
			TestEqual(TEXT("case 11: second align"), Blocks[1].Align, TEXT("left"));
		}
	}

	// 12. an <img> with a single-quoted src containing '>' followed by a space, whitespace around '='
	// and unquoted width/height: the src and the positive dimensions are verified
	{
		const TArray<MwBookText::FBlock> Blocks = MwBookText::Parse(TEXT("<IMG SRC = 'a> b.bmp' WIDTH = 10 HEIGHT = 20>"));
		TestEqual(TEXT("case 12: one block"), Blocks.Num(), 1);
		if (Blocks.Num() == 1)
		{
			TestTrue(TEXT("case 12: the block is an image"), Blocks[0].bImage);
			TestEqual(TEXT("case 12: image src"), Blocks[0].ImageSrc, TEXT("a> b.bmp"));
			TestTrue(TEXT("case 12: image width is positive"), Blocks[0].ImageWidth > 0);
			TestTrue(TEXT("case 12: image height is positive"), Blocks[0].ImageHeight > 0);
		}
	}

	return true;
}
