#include "Data/MwBookText.h"

namespace MwBookText
{
	namespace
	{
		struct FBookTag {
			FString Name;
			bool bClosing = false;
			TMap<FString, FString> Attributes;
		};

		static bool ReadBookTag(const FString& Text, int32 At, int32& After, FBookTag& Out)
		{
			After = At;
			Out = FBookTag();

			const int32 Len = Text.Len();
			if (At < 0 || At >= Len) return false;
			if (Text[At] != '<') return false;

			auto IsSpace = [](TCHAR C) { return C == ' ' || C == '\t' || C == '\n' || C == '\r'; };

			int32 Pos = At + 1;

			bool bClosing = false;
			if (Pos < Len && Text[Pos] == '/')
			{
				bClosing = true;
				Pos++;
			}

			// Tag name: ASCII letter at start, then read until whitespace, '/', '>'.
			if (Pos >= Len) return false;
			const TCHAR First = Text[Pos];
			if (!((First >= 'A' && First <= 'Z') || (First >= 'a' && First <= 'z'))) return false;

			const int32 NameStart = Pos;
			while (Pos < Len)
			{
				const TCHAR C = Text[Pos];
				if (C == ' ' || C == '\t' || C == '\n' || C == '\r' || C == '/' || C == '>') break;
				Pos++;
			}
			if (Pos == NameStart) return false;
			const FString Name = Text.Mid(NameStart, Pos - NameStart);

			// Scan for closing '>' outside single/double quotes.
			int32 Scan = Pos;
			bool bInSingle = false;
			bool bInDouble = false;
			int32 ClosePos = -1;
			while (Scan < Len)
			{
				const TCHAR C = Text[Scan];
				if (bInSingle)
				{
					if (C == '\'') bInSingle = false;
				}
				else if (bInDouble)
				{
					if (C == '\"') bInDouble = false;
				}
				else if (C == '\'') bInSingle = true;
				else if (C == '\"') bInDouble = true;
				else if (C == '>') { ClosePos = Scan; break; }
				else if (C == '<') return false;
				Scan++;
			}
			if (ClosePos < 0) return false; // missing terminator or unterminated quote
			if (bInSingle || bInDouble) return false;

			// Self-closing slash: last non-space char before '>' is '/'.
			int32 Prev = ClosePos - 1;
			while (Prev >= Pos && IsSpace(Text[Prev])) Prev--;
			bool bSelfClosing = false;
			if (Prev >= Pos && Text[Prev] == '/')
			{
				bSelfClosing = true;
			}

			const int32 AttrEnd = bSelfClosing ? Prev : ClosePos;

			// Parse attributes between end of name and the slash/'>'.
			int32 P = Pos;
			while (P < AttrEnd)
			{
				while (P < AttrEnd && IsSpace(Text[P])) P++;
				if (P >= AttrEnd) break;

				// Attribute name: read until '=', whitespace, '/', '>'.
				const int32 AttrNameStart = P;
				while (P < AttrEnd)
				{
					const TCHAR C = Text[P];
					if (C == '=' || C == '/' || C == '>' || IsSpace(C)) break;
					P++;
				}
				if (P == AttrNameStart) return false; // empty attribute name
				const FString AttrName = Text.Mid(AttrNameStart, P - AttrNameStart);

				// Skip whitespace before '='.
				while (P < AttrEnd && IsSpace(Text[P])) P++;

				FString AttrValue;
				if (P < AttrEnd && Text[P] == '=')
				{
					P++;
					while (P < AttrEnd && IsSpace(Text[P])) P++;
					if (P >= AttrEnd) return false; // '=' with no value

					const TCHAR Quote = Text[P];
					if (Quote == '\'' || Quote == '\"')
					{
						const int32 ValueStart = P + 1;
						int32 ValueEnd = ValueStart;
						bool bClosed = false;
						while (ValueEnd < AttrEnd)
						{
							if (Text[ValueEnd] == Quote) { bClosed = true; break; }
							ValueEnd++;
						}
						if (!bClosed) return false; // unterminated quoted value
						AttrValue = Text.Mid(ValueStart, ValueEnd - ValueStart);
						P = ValueEnd + 1;
					}
					else
					{
						const int32 ValueStart = P;
						while (P < AttrEnd && !IsSpace(Text[P])) P++;
						if (P == ValueStart) return false; // empty unquoted value
						AttrValue = Text.Mid(ValueStart, P - ValueStart);
					}
				}
				// else: bare attribute with no value; keep empty value.

				// Skip whitespace after value.
				while (P < AttrEnd && IsSpace(Text[P])) P++;

				// Case-insensitive key, preserve original bytes in value.
				Out.Attributes.Add(AttrName.ToLower(), AttrValue);
			}

			Out.Name = Name.ToLower();
			Out.bClosing = bClosing;
			if (bSelfClosing && (Out.Name == "br" || Out.Name == "img")) Out.bClosing = false;
			After = ClosePos + 1;
			return true;
		}
	}

	FString FromWindows1252(const FString& Text)
	{
		// Map the Windows-1252 control range to its Unicode characters.
		static const uint16 Cp1252[32] = {
			0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
			0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178 };
		FString Out = Text;
		for (TCHAR& Ch : Out.GetCharArray())
		{
			if (Ch >= 0x80 && Ch <= 0x9F)
			{
				Ch = static_cast<TCHAR>(Cp1252[Ch - 0x80]);
			}
		}
		return Out;
	}

	TArray<FBlock> Parse(const FString& Markup)
	{
		TArray<FBlock> Blocks;

		const FString Text = FromWindows1252(Markup);
		const int32 Len = Text.Len();

		// Alignment stack; starts with "left".
		TArray<FString> AlignStack;
		AlignStack.Add(TEXT("left"));

		FString Current;

		auto CurrentAlign = [&]() -> FString
		{
			return AlignStack.Last();
		};

		auto Flush = [&]()
		{
			// Trim trailing newline delimiters.
			while (Current.Len() > 0)
			{
				const TCHAR C = Current[Current.Len() - 1];
				if (C == TEXT('\n') || C == TEXT('\r'))
				{
					Current.RemoveAt(Current.Len() - 1);
				}
				else
				{
					break;
				}
			}

			if (Current.Len() == 0)
			{
				Current.Empty();
				return;
			}

			FBlock Block;
			Block.Text = Current;
			Block.Align = CurrentAlign();
			Block.bImage = false;
			Block.ImageSrc.Empty();
			Block.ImageWidth = 0;
			Block.ImageHeight = 0;
			Blocks.Add(Block);
			Current.Empty();
		};

		auto SkipRawEol = [&](int32& At)
		{
			if (At < Len && Text[At] == TEXT('\r'))
			{
				At++;
				if (At < Len && Text[At] == TEXT('\n'))
				{
					At++;
				}
			}
			else if (At < Len && Text[At] == TEXT('\n'))
			{
				At++;
			}
		};

		int32 At = 0;
		while (At < Len)
		{
			FBookTag Tag;
			int32 After = At;
			if (ReadBookTag(Text, At, After, Tag))
			{
				const FString& Name = Tag.Name;

				if (!Tag.bClosing && Name == TEXT("br"))
				{
					// One break: append one newline.
					if (!Current.IsEmpty())
					{
						Current.AppendChar(TEXT('\n'));
					}
					At = After;
					SkipRawEol(At);
					continue;
				}
				else if (!Tag.bClosing && Name == TEXT("p"))
				{
					// Two breaks: append two newlines.
					if (!Current.IsEmpty())
					{
						Current.Append(TEXT("\n\n"));
					}
					At = After;
					SkipRawEol(At);
					continue;
				}
				else if (Name == TEXT("font"))
				{
					// Font tag (opening or closing) separates text runs.
					Flush();
					At = After;
					continue;
				}
				else if (!Tag.bClosing && Name == TEXT("div"))
				{
					// Flush current run, then push alignment.
					Flush();
					FString Align = CurrentAlign();
					if (Tag.Attributes.Contains(TEXT("align")))
					{
						Align = Tag.Attributes[TEXT("align")].ToLower();
					}
					if (Align != TEXT("left") && Align != TEXT("center") && Align != TEXT("right"))
					{
						Align = CurrentAlign();
					}
					AlignStack.Add(Align);
					At = After;
					continue;
				}
				else if (Tag.bClosing && Name == TEXT("div"))
				{
					// Flush current run, then restore alignment on closing div.
					Flush();
					if (AlignStack.Num() > 1)
					{
						AlignStack.Pop();
					}
					At = After;
					continue;
				}
				else if (!Tag.bClosing && Name == TEXT("img"))
				{
					// Flush current run, then create image block if valid.
					Flush();

					FString Src;
					if (Tag.Attributes.Contains(TEXT("src")))
					{
						Src = Tag.Attributes[TEXT("src")];
					}

					int32 Width = 0;
					int32 Height = 0;
					if (Tag.Attributes.Contains(TEXT("width")))
					{
						Width = FCString::Atoi(*Tag.Attributes[TEXT("width")]);
					}
					if (Tag.Attributes.Contains(TEXT("height")))
					{
						Height = FCString::Atoi(*Tag.Attributes[TEXT("height")]);
					}

					if (!Src.IsEmpty() && Width > 0 && Height > 0)
					{
						FBlock Block;
						Block.Text.Empty();
						Block.Align = CurrentAlign();
						Block.bImage = true;
						Block.ImageSrc = Src;
						Block.ImageWidth = Width;
						Block.ImageHeight = Height;
						Blocks.Add(Block);
					}

					At = After;
					continue;
				}
				else
				{
					// Unknown valid tag: ignore it, keep contents intact.
					At = After;
					continue;
				}
			}

			// Invalid tag: append literal character.
			const TCHAR C = Text[At];
			if (C == TEXT('\r'))
			{
				// CRLF -> one LF; lone CR -> LF.
				if (At + 1 < Len && Text[At + 1] == TEXT('\n'))
				{
					Current.AppendChar(TEXT('\n'));
					At += 2;
				}
				else
				{
					Current.AppendChar(TEXT('\n'));
					At += 1;
				}
			}
			else if (C == TEXT('\n'))
			{
				Current.AppendChar(TEXT('\n'));
				At += 1;
			}
			else
			{
				Current.AppendChar(C);
				At += 1;
			}
		}

		Flush();

		return Blocks;
	}

	MwJournal::FView Sections(const TArray<FBlock>& Blocks)
	{
		MwJournal::FView View;

		for (const FBlock& Block : Blocks)
		{
			if (Block.bImage)
				continue;

			// The text of the block, split at '\n' into pieces: a body run per piece, a break run between two
			// pieces. An empty piece contributes its line break.
			TArray<FString> Pieces;
			FString Piece;
			for (int32 I = 0; I < Block.Text.Len(); ++I)
			{
				const TCHAR ch = Block.Text[I];
				if (ch == '\n')
				{
					Pieces.Add(Piece);
					Piece = FString();
				}
				else
				{
					Piece.AppendChar(ch);
				}
			}
			Pieces.Add(Piece);

			MwJournal::FSection Section;
			Section.Kind = TEXT("book");
			Section.Gap = 0;
			Section.Align = Block.Align;

			for (int32 I = 0; I < Pieces.Num(); ++I)
			{
				if (!Pieces[I].IsEmpty())
				{
					MwJournal::FRun Run;
					Run.Text = Pieces[I];
					Run.Style = TEXT("body");
					Section.Runs.Add(Run);
				}

				if (I + 1 < Pieces.Num())
				{
					MwJournal::FRun Break;
					Break.bBreak = true;
					Section.Runs.Add(Break);
				}
			}

			View.Add(Section);
		}

		return View;
	}
}
