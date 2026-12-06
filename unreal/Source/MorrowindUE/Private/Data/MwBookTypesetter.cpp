#include "Data/MwBookTypesetter.h"
#include "Data/MwBitmapFont.h"

namespace MwBook
{
namespace
{
	struct FAnnotatedGlyph
	{
		TCHAR Code = 0;
		int32 Width = 0;
		int32 RunIndex = -1;
	};

	struct FAnnotatedParagraph
	{
		TArray<FAnnotatedGlyph> Glyphs;
	};

	inline int32 GlyphWidth(const FMwBitmapFont& Font, TCHAR Code)
	{
		const FMwFontGlyph* Glyph = MwGlyphForCode(Font, static_cast<uint32>(Code));
		if (!Glyph)
		{
			return 0;
		}
		int32 Width = int32(Glyph->Advance + Glyph->Kerning);
		return FMath::Max(0, Width);
	}

	inline bool IsWhitespace(TCHAR Code)
	{
		return Code == TEXT(' ') || Code == TEXT('\t') || Code == TEXT('\v') || Code == TEXT('\f');
	}



	TArray<FLine> LayoutSection(const FMwBitmapFont& Font, const MwJournal::FSection& Section, int32 PageWidth)
	{
		// Step 1: normalize CRLF and flatten glyphs grouped per paragraph.
		TArray<FAnnotatedParagraph> Paragraphs;
		FAnnotatedParagraph CurrentParagraph;

		for (int32 RunIndex = 0; RunIndex < Section.Runs.Num(); ++RunIndex)
		{
			const MwJournal::FRun& Run = Section.Runs[RunIndex];
			FString Text = Run.Text;
			Text.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
			Text.ReplaceInline(TEXT("\r"), TEXT("\n"));

			for (int32 i = 0; i < Text.Len(); ++i)
			{
				TCHAR C = Text[i];
				if (C == TEXT('\n'))
				{
					Paragraphs.Add(MoveTemp(CurrentParagraph));
					CurrentParagraph = FAnnotatedParagraph();
				}
				else
				{
					FAnnotatedGlyph Glyph;
					Glyph.Code = C;
					Glyph.Width = GlyphWidth(Font, C);
					Glyph.RunIndex = RunIndex;
					CurrentParagraph.Glyphs.Add(Glyph);
				}
			}

			if (Run.bBreak)
			{
				Paragraphs.Add(MoveTemp(CurrentParagraph));
				CurrentParagraph = FAnnotatedParagraph();
			}
		}

		// No implicit EOF blank line: only flush if the current paragraph has glyphs.
		if (CurrentParagraph.Glyphs.Num() > 0)
		{
			Paragraphs.Add(MoveTemp(CurrentParagraph));
		}

		TArray<FLine> Lines;

		auto BuildLine = [&](const TArray<FAnnotatedGlyph>& Glyphs) -> FLine
		{
			FLine Line;
			Line.Section = Section.Kind;
			Line.Top = 0;
			Line.Bottom = 0;

			int32 X = 0;
			int32 i = 0;
			while (i < Glyphs.Num())
			{
				int32 RunIndex = Glyphs[i].RunIndex;
				FString Text;
				int32 Left = X;
				while (i < Glyphs.Num() && Glyphs[i].RunIndex == RunIndex)
				{
					Text.AppendChar(Glyphs[i].Code);
					X += Glyphs[i].Width;
					++i;
				}
				int32 Right = X;

				FRun Run;
				Run.Text = Text;
				Run.Style = Section.Runs[RunIndex].Style;
				Run.Link = Section.Runs[RunIndex].Link;
				Run.Left = Left;
				Run.Right = Right;
				Line.Runs.Add(MoveTemp(Run));
			}

			Line.Left = 0;
			Line.Right = X;
			return Line;
		};

		auto EmitLine = [&](const TArray<FAnnotatedGlyph>& Glyphs)
		{
			FLine Line = BuildLine(Glyphs);

			// Apply align shift after measuring the line.
			int32 LineWidth = Line.Right - Line.Left;
			int32 Shift = 0;
			if (Section.Align == TEXT("center"))
			{
				Shift = (PageWidth - LineWidth) / 2;
			}
			else if (Section.Align == TEXT("right"))
			{
				Shift = PageWidth - LineWidth;
			}
			// "left" (or anything else): no shift.
			Shift = FMath::Max(0, Shift);

			for (FRun& Run : Line.Runs)
			{
				Run.Left += Shift;
				Run.Right += Shift;
			}
			Line.Left += Shift;
			Line.Right += Shift;

			Lines.Add(MoveTemp(Line));
		};

		for (const FAnnotatedParagraph& Paragraph : Paragraphs)
		{
			TArray<FAnnotatedGlyph> CurrentLine;
			int32 CurrentWidth = 0;
			int32 PendingSep = 0;
			int32 PendingSepStart = 0;
			bool bPendingSep = false;

			int32 i = 0;
			while (i < Paragraph.Glyphs.Num())
			{
				if (IsWhitespace(Paragraph.Glyphs[i].Code))
				{
					// Accumulate a whitespace run.
					PendingSepStart = i;
					int32 SepWidth = 0;
					while (i < Paragraph.Glyphs.Num() && IsWhitespace(Paragraph.Glyphs[i].Code))
					{
						SepWidth += Paragraph.Glyphs[i].Width;
						++i;
					}
					PendingSep = SepWidth;
					bPendingSep = true;
					continue;
				}

				// Word: accumulate non-whitespace glyphs.
				int32 WordStart = i;
				int32 WordWidth = 0;
				while (i < Paragraph.Glyphs.Num() && !IsWhitespace(Paragraph.Glyphs[i].Code))
				{
					WordWidth += Paragraph.Glyphs[i].Width;
					++i;
				}
				int32 WordEnd = i;
				TArray<FAnnotatedGlyph> WordGlyphs;
				for (int32 j = WordStart; j < WordEnd; ++j)
				{
					WordGlyphs.Add(Paragraph.Glyphs[j]);
				}

				if (WordWidth > PageWidth)
				{
					// Word alone is wider than the line: split at glyph boundary.
					// Flush the current line first (if it has glyphs).
					if (CurrentLine.Num() > 0)
					{
						EmitLine(CurrentLine);
						CurrentLine.Reset();
						CurrentWidth = 0;
					}
					bPendingSep = false;
					PendingSep = 0;

					int32 k = 0;
					while (k < WordGlyphs.Num())
					{
						TArray<FAnnotatedGlyph> Chunk;
						int32 ChunkWidth = 0;
						while (k < WordGlyphs.Num())
						{
							int32 W = WordGlyphs[k].Width;
							if (Chunk.Num() > 0 && ChunkWidth + W > PageWidth)
							{
								break;
							}
							Chunk.Add(WordGlyphs[k]);
							ChunkWidth += W;
							++k;
						}
						if (k < WordGlyphs.Num())
						{
							// More glyphs remain: this chunk is a complete line.
							EmitLine(Chunk);
						}
						else
						{
							// Last chunk becomes the current line.
							CurrentLine = MoveTemp(Chunk);
							CurrentWidth = ChunkWidth;
						}
					}
					continue;
				}

				if (CurrentLine.Num() == 0)
				{
					// Leading separator dropped.
					bPendingSep = false;
					PendingSep = 0;
					for (const FAnnotatedGlyph& G : WordGlyphs)
					{
						CurrentLine.Add(G);
					}
					CurrentWidth = WordWidth;
					continue;
				}

				int32 Sep = bPendingSep ? PendingSep : 0;
				if (CurrentWidth + Sep + WordWidth <= PageWidth)
				{
					// Carry the separator spacing that fits followed by the word.
					if (bPendingSep)
					{
						for (int32 SepIndex = PendingSepStart; SepIndex < WordStart; ++SepIndex)
						{
							CurrentLine.Add(Paragraph.Glyphs[SepIndex]);
						}
					}
					for (const FAnnotatedGlyph& G : WordGlyphs)
					{
						CurrentLine.Add(G);
					}
					CurrentWidth += Sep + WordWidth;
					bPendingSep = false;
					PendingSep = 0;
					continue;
				}

				// Wrap: flush current line, drop the separator, start new line with the word.
				EmitLine(CurrentLine);
				CurrentLine.Reset();
				CurrentWidth = 0;
				bPendingSep = false;
				PendingSep = 0;
				for (const FAnnotatedGlyph& G : WordGlyphs)
				{
					CurrentLine.Add(G);
				}
				CurrentWidth = WordWidth;
			}

			// End of paragraph: flush the current line even if empty.
			EmitLine(CurrentLine);
		}

		return Lines;
	}
}

FBook Typeset(const FMwBitmapFont& Font, TConstArrayView<MwJournal::FSection> View,
	int32 PageWidth, int32 PageHeight, int32 LineHeight, bool bFlow)
{
	FBook Book;
	Book.PageWidth = PageWidth;
	Book.PageHeight = PageHeight;
	Book.LineHeight = LineHeight;
	if (PageWidth <= 0 || PageHeight <= 0 || LineHeight <= 0)
	{
		return Book;
	}

	auto AddPage = [&Book]()
	{
		const int32 Top = Book.Pages.IsEmpty() ? 0 : Book.Pages.Last().Bottom;
		FPage& Page = Book.Pages.AddDefaulted_GetRef();
		Page.Top = Top;
		Page.Bottom = Top;
	};

	for (const MwJournal::FSection& Section : View)
	{
		TArray<FLine> Lines = LayoutSection(Font, Section, PageWidth);
		if (Lines.IsEmpty())
		{
			continue;
		}
		++Book.Sections;
		int32 Gap = 0;
		if (Book.Pages.IsEmpty())
		{
			AddPage();
		}
		else
		{
			const FPage& Page = Book.Pages.Last();
			const int64 Used = static_cast<int64>(Page.Bottom) - Page.Top;
			Gap = FMath::Max(0, Section.Gap);
			const int64 SectionHeight = static_cast<int64>(Lines.Num()) * LineHeight;
			const bool bKeepTogether = !bFlow && SectionHeight <= PageHeight;
			const int64 Required = Used + Gap + (bKeepTogether ? SectionHeight : LineHeight);
			if (Required > PageHeight)
			{
				AddPage();
				Gap = 0;
			}
		}
		Book.Pages.Last().Bottom += Gap;
		for (FLine& Line : Lines)
		{
			const FPage& Current = Book.Pages.Last();
			if (!Current.Lines.IsEmpty() && static_cast<int64>(Current.Bottom) - Current.Top + LineHeight > PageHeight)
			{
				AddPage();
			}
			FPage& Page = Book.Pages.Last();
			Line.Top = Page.Bottom;
			Page.Bottom += LineHeight;
			Line.Bottom = Page.Bottom;
			Page.Lines.Add(MoveTemp(Line));
		}
	}
	return Book;
}
}
