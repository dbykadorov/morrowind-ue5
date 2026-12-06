/* MwBitmapFont.cpp */
#include "Data/MwBitmapFont.h"
#include "Data/MwDataFiles.h"
#include "Misc/Paths.h"

namespace
{
	// The code point of every slot under CP437, the code page OpenMW picks for a WINDOWS-1252 game
	// (fontloader.cpp:206-210, fonts.py slot_code). All 256 bytes of CP437 decode to something, so the
	// upper half of a Morrowind font is accented letters and box drawing, not CP1252 punctuation.
	const uint16 GCp437Code[MwFontGlyphCount] = {
		0, 1, 2, 3, 4, 5, 6, 7,
		8, 9, 10, 11, 12, 13, 14, 15,
		16, 17, 18, 19, 20, 21, 22, 23,
		24, 25, 26, 27, 28, 29, 30, 31,
		32, 33, 34, 35, 36, 37, 38, 39,
		40, 41, 42, 43, 44, 45, 46, 47,
		48, 49, 50, 51, 52, 53, 54, 55,
		56, 57, 58, 59, 60, 61, 62, 63,
		64, 65, 66, 67, 68, 69, 70, 71,
		72, 73, 74, 75, 76, 77, 78, 79,
		80, 81, 82, 83, 84, 85, 86, 87,
		88, 89, 90, 91, 92, 93, 94, 95,
		96, 97, 98, 99, 100, 101, 102, 103,
		104, 105, 106, 107, 108, 109, 110, 111,
		112, 113, 114, 115, 116, 117, 118, 119,
		120, 121, 122, 123, 124, 125, 126, 127,
		199, 252, 233, 226, 228, 224, 229, 231,
		234, 235, 232, 239, 238, 236, 196, 197,
		201, 230, 198, 244, 246, 242, 251, 249,
		255, 214, 220, 162, 163, 165, 8359, 402,
		225, 237, 243, 250, 241, 209, 170, 186,
		191, 8976, 172, 189, 188, 161, 171, 187,
		9617, 9618, 9619, 9474, 9508, 9569, 9570, 9558,
		9557, 9571, 9553, 9559, 9565, 9564, 9563, 9488,
		9492, 9524, 9516, 9500, 9472, 9532, 9566, 9567,
		9562, 9556, 9577, 9574, 9568, 9552, 9580, 9575,
		9576, 9572, 9573, 9561, 9560, 9554, 9555, 9579,
		9578, 9496, 9484, 9608, 9604, 9612, 9616, 9600,
		945, 223, 915, 960, 931, 963, 181, 964,
		934, 920, 937, 948, 8734, 966, 949, 8745,
		8801, 177, 8805, 8804, 8992, 8993, 247, 8776,
		176, 8729, 183, 8730, 8319, 178, 9632, 160,
	};

	// fontloader.cpp:400-459 (fonts.py FALLBACK_CODES): a sign the fonts do not have is drawn with a similar
	// one - an em dash with the hyphen of slot 45, a curly quote with the straight one.
	const TPair<int32, uint32> GFallbackCodes[] = {
		{156, 162}, {89, 165}, {221, 166}, {99, 169},
		{97, 170}, {60, 171}, {45, 173}, {114, 174},
		{45, 175}, {241, 177}, {50, 178}, {51, 179},
		{44, 184}, {49, 185}, {111, 186}, {62, 187},
		{63, 191}, {65, 198}, {79, 216}, {97, 230},
		{111, 248}, {79, 338}, {111, 339}, {83, 346},
		{115, 347}, {89, 376}, {90, 381}, {122, 382},
		{102, 402}, {94, 710}, {126, 732}, {69, 1025},
		{137, 1105}, {45, 8210}, {45, 8211}, {45, 8212},
		{39, 8216}, {39, 8217}, {44, 8218}, {39, 8219},
		{34, 8220}, {34, 8221}, {44, 8222}, {34, 8223},
		{43, 8224}, {216, 8225}, {46, 8230}, {37, 8240},
		{60, 8249}, {62, 8250}, {101, 8364}, {84, 8482},
		{45, 8722},
	};

	// code point -> slot, made once from the two tables above the way fonts.py code_table does: a slot's own
	// code point first, then the fallbacks, and the first registration of a code point wins.
	const TMap<uint32, int32>& FontCodeTable()
	{
		static TMap<uint32, int32> Table = []
		{
			TMap<uint32, int32> T;
			for (int32 Slot = 0; Slot < MwFontGlyphCount; ++Slot)
			{
				T.Add(GCp437Code[Slot], Slot);
			}
			for (const TPair<int32, uint32>& Pair : GFallbackCodes)
			{
				if (!T.Contains(Pair.Value))
				{
					T.Add(Pair.Value, Pair.Key);
				}
			}
			return T;
		}();
		return Table;
	}
}

bool MwParseFont(TConstArrayView<uint8> Bytes, FMwBitmapFont& Out, FString& Error)
{
	if (Bytes.Num() < MwFontHeaderBytes)
	{
		Error = FString::Printf(TEXT("font too small to be a .fnt: %d bytes"), Bytes.Num());
		return false;
	}
	const float Size = *reinterpret_cast<const float*>(Bytes.GetData());
	for (const int32 Offset : {4, 8})
	{
		const int32 Marker = *reinterpret_cast<const int32*>(Bytes.GetData() + Offset);
		if (Marker != 1)
		{
			Error = FString::Printf(TEXT("unexpected value %d at offset %d of the font header"), Marker, Offset);
			return false;
		}
	}
	if (Bytes.Num() < MwFontFileBytes)
	{
		Error = FString::Printf(TEXT("font too small to hold 256 glyphs: %d bytes, %d needed"), Bytes.Num(),
			MwFontFileBytes);
		return false;
	}
	FString TextureName;
	for (int32 I = 0; I < MwFontNameBytes; ++I)
	{
		const char C = static_cast<char>(Bytes[12 + I]);
		if (C == 0)
		{
			break;
		}
		TextureName.Append(FString::Chr(C));
	}

	Out = FMwBitmapFont();
	Out.Size = Size;
	Out.TextureName = TextureName;
	Out.Glyphs.SetNum(MwFontGlyphCount);
	for (int32 Slot = 0; Slot < MwFontGlyphCount; ++Slot)
	{
		const float* F = reinterpret_cast<const float*>(Bytes.GetData() + MwFontHeaderBytes + Slot * (MwFontGlyphFloats * 4));
		FMwFontGlyph& G = Out.Glyphs[Slot];
		G.UnusedA = F[0];
		G.TopLeftX = F[1];
		G.TopLeftY = F[2];
		G.TopRightX = F[3];
		G.TopRightY = F[4];
		G.BottomLeftX = F[5];
		G.BottomLeftY = F[6];
		G.BottomRightX = F[7];
		G.BottomRightY = F[8];
		G.Advance = F[9];
		G.Height = F[10];
		G.UnusedB = F[11];
		G.Kerning = F[12];
		G.Ascent = F[13];
	}
	return true;
}

bool MwParseFontTexture(TConstArrayView<uint8> Bytes, FMwFontTexture& Out, FString& Error)
{
	if (Bytes.Num() < 8)
	{
		Error = TEXT("bitmap too small to be a .tex");
		return false;
	}
	const int32 Width = *reinterpret_cast<const int32*>(Bytes.GetData());
	const int32 Height = *reinterpret_cast<const int32*>(Bytes.GetData() + 4);
	if (Width <= 0 || Height <= 0)
	{
		Error = FString::Printf(TEXT("bad .tex size %dx%d"), Width, Height);
		return false;
	}
	const int64 Need = static_cast<int64>(Width) * Height * 4;
	if (Bytes.Num() < 8 + Need)
	{
		Error = FString::Printf(TEXT(".tex holds %d bytes, %lld needed for %dx%d"), Bytes.Num(), Need, Width, Height);
		return false;
	}
	Out = FMwFontTexture();
	Out.Width = Width;
	Out.Height = Height;
	Out.Rgba.Append(Bytes.GetData() + 8, static_cast<int32>(Need));
	return true;
}

bool MwLoadFont(const FMwDataFiles& Files, const FString& InName, FMwBitmapFont& Out, FString& Error)
{
	// "century_gothic_font_regular", "...regular.fnt" and "Fonts/...fnt" all name the same file.
	FString Name = InName.TrimStartAndEnd();
	Name.ReplaceInline(TEXT("\\"), TEXT("/"), ESearchCase::CaseSensitive);
	if (Name.EndsWith(TEXT(".fnt"), ESearchCase::IgnoreCase))
	{
		Name = FPaths::GetBaseFilename(Name);
	}
	if (!Name.Contains(TEXT("/")))
	{
		Name = TEXT("fonts/") + Name;
	}
	const FString FntPath = Name + TEXT(".fnt");
	TArray<uint8> Bytes;
	if (!Files.Read(FntPath, Bytes))
	{
		Error = TEXT("not found in Data Files: ") + FntPath;
		return false;
	}
	if (!MwParseFont(Bytes, Out, Error))
	{
		return false;
	}
	Out.Name = FPaths::GetBaseFilename(Name);

	// The .tex comes from the header and is matched case-insensitively: daedric_font.fnt names
	// "Daedric_font_0_Lod_A" while the file on disk is lower case (fonts.py find_tex).
	const FString Folder = FPaths::GetPath(Name);
	const FString TexPath = (Folder.IsEmpty() ? FString() : Folder + TEXT("/")) + Out.TextureName + TEXT(".tex");
	TArray<uint8> TexBytes;
	if (!Files.Read(TexPath, TexBytes))
	{
		Error = TEXT("the font names a bitmap that is not in Data Files: ") + TexPath;
		return false;
	}
	FMwFontTexture Parsed;
	if (!MwParseFontTexture(TexBytes, Parsed, Error))
	{
		return false;
	}
	Parsed.Name = TexPath;
	Out.Texture = MakeShared<FMwFontTexture>(MoveTemp(Parsed));
	return true;
}

FVector4 MwGlyphBox(const FMwFontGlyph& Glyph, int32 TextureWidth, int32 TextureHeight)
{
	const float X = Glyph.TopLeftX * TextureWidth;
	const float Y = Glyph.TopLeftY * TextureHeight;
	const float W = Glyph.TopRightX * TextureWidth - X;
	const float H = Glyph.BottomLeftY * TextureHeight - Y;
	return FVector4(X, Y, W, H);
}

FIntRect MwGlyphRect(const FMwFontGlyph& Glyph, int32 TextureWidth, int32 TextureHeight)
{
	const FVector4 Box = MwGlyphBox(Glyph, TextureWidth, TextureHeight);
	const int32 Left = FMath::RoundToInt(Box.X);
	const int32 Top = FMath::RoundToInt(Box.Y);
	return FIntRect(Left, Top, Left + FMath::RoundToInt(Box.Z), Top + FMath::RoundToInt(Box.W));
}

bool MwGlyphHasInk(const FMwFontGlyph& Glyph, int32 TextureWidth, int32 TextureHeight)
{
	const FIntRect Rect = MwGlyphRect(Glyph, TextureWidth, TextureHeight);
	return Rect.Width() > 0 && Rect.Height() > 0;
}

float MwPenAdvance(const FMwFontGlyph& Glyph)
{
	return Glyph.Advance > 0.0f ? Glyph.Advance : Glyph.Kerning;
}

int32 MwFontSlotFor(uint32 CodePoint)
{
	const int32* Slot = FontCodeTable().Find(CodePoint);
	return Slot ? *Slot : MwFontNotDefinedSlot;
}

const FMwFontGlyph* MwGlyphForCode(const FMwBitmapFont& Font, uint32 CodePoint)
{
	const int32 Slot = MwFontSlotFor(CodePoint);
	return Font.Glyphs.IsValidIndex(Slot) ? &Font.Glyphs[Slot] : nullptr;
}

FMwTextLayout MwLayoutText(const FMwBitmapFont& Font, const FString& Text, const FMwTextLayoutOptions& Options)
{
	FMwTextLayout Layout;
	Layout.FontSize = Font.Size;
	const int32 Scale = FMath::Max(1, Options.Scale);
	Layout.LineHeight = Font.Size * Scale;

	const int32 TextureWidth = Font.Texture.IsValid() ? Font.Texture->Width : 0;
	const int32 TextureHeight = Font.Texture.IsValid() ? Font.Texture->Height : 0;

	// The pen width of a line: every slot moves the pen, the ones without an image by their kerning field.
	auto Measure = [&Font, TextureWidth, TextureHeight](const FString& Line)
	{
		float Pen = 0.0f;
		for (const TCHAR Ch : Line)
		{
			const FMwFontGlyph* Glyph = MwGlyphForCode(Font, static_cast<uint32>(Ch));
			Pen += Glyph ? MwPenAdvance(*Glyph) : 0.0f;
		}
		return Pen;
	};

	// The newlines of the text first, then a greedy word wrap: words split at spaces, and a word wider than
	// the box keeps a line of its own and overflows it (fonts.py wrap_lines).
	const float SpaceWidth = [&Font]
	{
		const FMwFontGlyph* Space = MwGlyphForCode(Font, 32u);
		return Space ? MwPenAdvance(*Space) : 0.0f;
	}();
	// The newlines of the text first: an empty text is one empty line, and the widget still asks for a
	// line box of it.
	TArray<FString> Rows;
	Text.ParseIntoArray(Rows, TEXT("\n"), /*CullEmpty =*/ false);
	TArray<FString> Wrapped;
	for (const FString& Row : Rows)
	{
		if (Options.WrapWidth <= 0.0f)
		{
			Wrapped.Add(Row);
			continue;
		}
		TArray<FString> Words;
		Row.ParseIntoArray(Words, TEXT(" "), /*CullEmpty =*/ false);
		FString Line;
		float Pen = 0.0f;
		for (const FString& Word : Words)
		{
			const float Width = Measure(Word);
			if (!Line.IsEmpty() && Pen + SpaceWidth + Width > Options.WrapWidth)
			{
				Wrapped.Add(Line);
				Line = Word;
				Pen = Width;
			}
			else
			{
				if (!Line.IsEmpty())
				{
					Line += TEXT(" ");
					Pen += SpaceWidth;
				}
				Line += Word;
				Pen += Width;
			}
		}
		Wrapped.Add(Line);
	}
	Rows = MoveTemp(Wrapped);

	// The width of every line before the zoom: the alignment works in the unscaled box, as fonts.py does.
	TArray<float> UnscaledWidths;
	UnscaledWidths.SetNum(Rows.Num());
	float Widest = 0.0f;
	for (int32 Row = 0; Row < Rows.Num(); ++Row)
	{
		UnscaledWidths[Row] = Measure(Rows[Row]);
		Widest = FMath::Max(Widest, UnscaledWidths[Row]);
		Layout.LineWidths.Add(UnscaledWidths[Row] * Scale);
	}
	Layout.Lines = Rows.Num();
	Layout.TextWidth = Widest * Scale;
	const float Box = Options.WrapWidth > 0.0f ? Options.WrapWidth : Widest;
	Layout.Width = Box * Scale;
	Layout.Height = Layout.Lines * Layout.LineHeight;

	for (int32 Row = 0; Row < Rows.Num(); ++Row)
	{
		// The line sits in the box it was wrapped to; a line wider than the box is not pushed out of it.
		const float Slack = Box - UnscaledWidths[Row];
		const float Offset = Options.Align == EMwTextAlign::Left ? 0.0f
			: Options.Align == EMwTextAlign::Center ? Slack * 0.5f : Slack;
		float Pen = 0.0f;
		for (const TCHAR Ch : Rows[Row])
		{
			const FMwFontGlyph* Glyph = MwGlyphForCode(Font, static_cast<uint32>(Ch));
			if (!Glyph)
			{
				continue;
			}
			const FIntRect Rect = MwGlyphRect(*Glyph, TextureWidth, TextureHeight);
			if (Rect.Width() > 0 && Rect.Height() > 0)
			{
				FMwTextGlyph Out;
				Out.Code = static_cast<uint32>(Ch);
				Out.Slot = static_cast<int32>(Glyph - Font.Glyphs.GetData());
				Out.Line = Row;
				Out.Source = Rect;
				Out.X = (Offset + Pen + Glyph->Kerning) * Scale;
				// The baseline is the bottom of the line box, so the image hangs below it when it is taller
				// than the ascent (fonts.py render_line).
				Out.Y = (Row * Font.Size + (Font.Size - Glyph->Ascent)) * Scale;
				Out.Width = Rect.Width() * static_cast<float>(Scale);
				Out.Height = Rect.Height() * static_cast<float>(Scale);
				Layout.Glyphs.Add(Out);
			}
			Pen += MwPenAdvance(*Glyph);
		}
	}
	return Layout;
}
