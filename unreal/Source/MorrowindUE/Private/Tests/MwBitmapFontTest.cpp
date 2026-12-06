#include "CoreMinimal.h"
#include "Data/MwBitmapFont.h"
#include "Dom/JsonObject.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Tests/MwTestUtil.h"
#include "UI/SMwText.h"
#include "Widgets/DeclarativeSyntaxSupport.h"

// The bitmap font of the interface (Data/MwBitmapFont.cpp) over the synthetic .fnt and .tex of
// tests/runtime_fixtures.py: the header and the 256 slots, the cp437 slot map with the FALLBACK_CODES signs,
// and the layout of a few strings - advance, kerning, line height, word wrap and alignment - against what
// tools/tes3tool/fonts.py layout_text made of the same files.

namespace
{
	// The fixture numbers are JSON doubles rounded to six decimals; the layout works in floats.
	constexpr float FontTolerance = 1e-3f;

	bool Near(float Got, double Expected)
	{
		return FMath::Abs(Got - static_cast<float>(Expected)) <= FontTolerance;
	}

	bool Near(const FVector4& Got, const TArray<TSharedPtr<FJsonValue>>& Expected)
	{
		return Near(Got.X, Expected[0]->AsNumber()) && Near(Got.Y, Expected[1]->AsNumber())
			&& Near(Got.Z, Expected[2]->AsNumber()) && Near(Got.W, Expected[3]->AsNumber());
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwBitmapFontTest, "MorrowindUE.Data.BitmapFont", MW_TEST_FLAGS)

bool FMwBitmapFontTest::RunTest(const FString&)
{
	const TSharedPtr<FJsonObject> Json = MwTest::LoadJson(TEXT("font/layout.json"));
	if (!Json.IsValid())
	{
		AddError(TEXT("no font/layout.json fixture: run tests/runtime_fixtures.py"));
		return false;
	}

	TArray<uint8> FntBytes;
	if (!FFileHelper::LoadFileToArray(FntBytes, *FPaths::Combine(MwTest::FixtureDir(), TEXT("font/fixture.fnt"))))
	{
		AddError(TEXT("no font/fixture.fnt fixture"));
		return false;
	}
	TArray<uint8> TexBytes;
	if (!FFileHelper::LoadFileToArray(TexBytes,
		*FPaths::Combine(MwTest::FixtureDir(), TEXT("font/fixture_font_tex.tex"))))
	{
		AddError(TEXT("no font/fixture_font_tex.tex fixture"));
		return false;
	}

	FMwBitmapFont Font;
	FString Error;
	if (!MwParseFont(TConstArrayView<uint8>(FntBytes.GetData(), FntBytes.Num()), Font, Error))
	{
		AddError(FString::Printf(TEXT("the fixture .fnt does not parse: %s"), *Error));
		return false;
	}
	Font.Texture = MakeShared<FMwFontTexture>();
	if (!MwParseFontTexture(TConstArrayView<uint8>(TexBytes.GetData(), TexBytes.Num()), *Font.Texture, Error))
	{
		// The .tex is attached by hand here: the test reads the two files, MwLoadFont would look them up in Data Files.
		AddError(FString::Printf(TEXT("the fixture .tex does not parse: %s"), *Error));
		return false;
	}

	TestEqual(TEXT("font size"), Font.Size, static_cast<float>(Json->GetNumberField(TEXT("size"))));
	const TSharedPtr<FJsonObject> Tex = Json->GetObjectField(TEXT("texture"));
	TestEqual(TEXT("texture name"), Font.TextureName, Tex->GetStringField(TEXT("name")));
	TestEqual(TEXT("glyph count"), Font.Glyphs.Num(), MwFontGlyphCount);

	// The cp437 slot map: every slot's own code point, and the slot a code point is drawn with.
	int32 SlotErrors = 0;
	for (const TSharedPtr<FJsonValue>& Value : Json->GetArrayField(TEXT("slots")))
	{
		const TSharedPtr<FJsonObject> Entry = Value->AsObject();
		const int32 Slot = static_cast<int32>(Entry->GetNumberField(TEXT("slot")));
		const TSharedPtr<FJsonValue> Code = Entry->TryGetField(TEXT("code"));
		if (!Code.IsValid())
		{
			continue;
		}
		const uint32 CodePoint = static_cast<uint32>(Code->AsNumber());
		if (MwFontSlotFor(CodePoint) != Slot)
		{
			++SlotErrors;
		}
	}
	TestEqual(TEXT("slots whose code point maps elsewhere"), SlotErrors, 0);

	{
		const TSharedPtr<FJsonObject> Codes = Json->GetObjectField(TEXT("slot_for_code"));
		int32 FallbackErrors = 0;
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Codes->Values)
		{
			const uint32 CodePoint = static_cast<uint32>(FCString::Strtoui64(*Pair.Key, nullptr, 10));
			const int32 Expected = static_cast<int32>(Pair.Value->AsNumber());
			if (MwFontSlotFor(CodePoint) != Expected)
			{
				++FallbackErrors;
			}
		}
		TestEqual(TEXT("code points mapped to the wrong slot"), FallbackErrors, 0);
		// The three the layout cases lean on: a cp437 letter, a fallback sign, and a code point the font has not.
		TestEqual(TEXT("e-acute is slot 130"), MwFontSlotFor(0xE9), 130);
		TestEqual(TEXT("em dash is the hyphen of slot 45"), MwFontSlotFor(0x2014), 45);
		TestEqual(TEXT("Cyrillic A is the NotDefined marker"), MwFontSlotFor(0x410), MwFontNotDefinedSlot);
	}

	// The texture rect of a slot ignores bottom_left.x and bottom_right, which the fixture made wrong on purpose.
	{
		const FMwFontGlyph& G = Font.Glyphs[65];
		const FIntRect Rect = MwGlyphRect(G, Font.Texture->Width, Font.Texture->Height);
		TestEqual(TEXT("rect left of slot 65"), Rect.Min.X, 16);
		TestEqual(TEXT("rect top of slot 65"), Rect.Min.Y, 64);
		TestEqual(TEXT("rect width of slot 65"), Rect.Width(), static_cast<int32>(G.Advance));
		TestEqual(TEXT("rect height of slot 65"), Rect.Height(), static_cast<int32>(G.Height));
		TestFalse(TEXT("the space has no image"), MwGlyphHasInk(Font.Glyphs[32], Font.Texture->Width, Font.Texture->Height));
		TestEqual(TEXT("the space still moves the pen"), MwPenAdvance(Font.Glyphs[32]), Font.Glyphs[32].Kerning);
	}

	int32 CaseErrors = 0;
	for (const TSharedPtr<FJsonValue>& Value : Json->GetArrayField(TEXT("cases")))
	{
		const TSharedPtr<FJsonObject> Case = Value->AsObject();
		const FString Name = Case->GetStringField(TEXT("name"));
		FMwTextLayoutOptions Options;
		Options.WrapWidth = static_cast<float>(Case->GetNumberField(TEXT("wrap")));
		const FString Align = Case->GetStringField(TEXT("align"));
		Options.Align = Align == TEXT("center") ? EMwTextAlign::Center
			: Align == TEXT("right") ? EMwTextAlign::Right : EMwTextAlign::Left;
		Options.Scale = static_cast<int32>(Case->GetNumberField(TEXT("scale")));
		const FMwTextLayout Got = MwLayoutText(Font, Case->GetStringField(TEXT("text")), Options);

		TestEqual(Name + TEXT(" lines"), Got.Lines, static_cast<int32>(Case->GetNumberField(TEXT("lines"))));
		TestTrue(Name + TEXT(" line height"), Near(Got.LineHeight, Case->GetNumberField(TEXT("line_height"))));
		TestTrue(Name + TEXT(" width"), Near(Got.Width, Case->GetNumberField(TEXT("width"))));
		TestTrue(Name + TEXT(" height"), Near(Got.Height, Case->GetNumberField(TEXT("height"))));
		TestTrue(Name + TEXT(" text width"), Near(Got.TextWidth, Case->GetNumberField(TEXT("text_width"))));

		const TArray<TSharedPtr<FJsonValue>>* Widths = nullptr;
		if (Case->TryGetArrayField(TEXT("line_widths"), Widths))
		{
			TestEqual(Name + TEXT(" line width count"), Got.LineWidths.Num(), Widths->Num());
			for (int32 I = 0; I < Widths->Num() && I < Got.LineWidths.Num(); ++I)
			{
				TestTrue(FString::Printf(TEXT("%s line %d width"), *Name, I),
					Near(Got.LineWidths[I], (*Widths)[I]->AsNumber()));
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* Expected = nullptr;
		Case->TryGetArrayField(TEXT("glyphs"), Expected);
		if (!TestTrue(Name + TEXT(" glyphs"), Expected != nullptr))
		{
			continue;
		}
		TestEqual(Name + TEXT(" glyph count"), Got.Glyphs.Num(), Expected->Num());
		for (int32 I = 0; I < Expected->Num() && I < Got.Glyphs.Num(); ++I)
		{
			const TSharedPtr<FJsonObject> Want = (*Expected)[I]->AsObject();
			const FMwTextGlyph& Have = Got.Glyphs[I];
			const FString GlyphName = FString::Printf(TEXT("%s glyph %d"), *Name, I);
			TestEqual(GlyphName + TEXT(" code"), Have.Code, static_cast<uint32>(Want->GetNumberField(TEXT("code"))));
			TestEqual(GlyphName + TEXT(" slot"), Have.Slot, static_cast<int32>(Want->GetNumberField(TEXT("slot"))));
			TestEqual(GlyphName + TEXT(" line"), Have.Line, static_cast<int32>(Want->GetNumberField(TEXT("line"))));
			const TArray<TSharedPtr<FJsonValue>>* Src = nullptr;
			if (Want->TryGetArrayField(TEXT("src"), Src))
			{
				TestEqual(GlyphName + TEXT(" src left"), Have.Source.Min.X, static_cast<int32>((*Src)[0]->AsNumber()));
				TestEqual(GlyphName + TEXT(" src top"), Have.Source.Min.Y, static_cast<int32>((*Src)[1]->AsNumber()));
				TestEqual(GlyphName + TEXT(" src right"), Have.Source.Max.X, static_cast<int32>((*Src)[2]->AsNumber()));
				TestEqual(GlyphName + TEXT(" src bottom"), Have.Source.Max.Y, static_cast<int32>((*Src)[3]->AsNumber()));
			}
			const bool bPlace = Near(Have.X, Want->GetNumberField(TEXT("x")))
				&& Near(Have.Y, Want->GetNumberField(TEXT("y")))
				&& Near(Have.Width, Want->GetNumberField(TEXT("w")))
				&& Near(Have.Height, Want->GetNumberField(TEXT("h")));
			if (!bPlace)
			{
				++CaseErrors;
				AddError(FString::Printf(TEXT("%s: got x=%.3f y=%.3f w=%.3f h=%.3f, wanted x=%.3f y=%.3f w=%.3f h=%.3f"),
					*GlyphName, Have.X, Have.Y, Have.Width, Have.Height, Want->GetNumberField(TEXT("x")),
					Want->GetNumberField(TEXT("y")), Want->GetNumberField(TEXT("w")), Want->GetNumberField(TEXT("h"))));
			}
		}
	}
	TestEqual(TEXT("glyphs placed differently than fonts.py"), CaseErrors, 0);

	/* SMwText has to lay the string out again when one of the inputs of the layout changes. The label under the
	   crosshair is the case that showed it: FMwUiTheme::MakeText builds the widget with its text and gives it its
	   face, which is what lays it out, and the HUD asks for the centring afterwards - a cache that is not dropped
	   there keeps the left aligned layout of the first paint. The string has two lines of different width, so the
	   test also says that every line is centred and not only the one the box is measured by. */
	{
		const FString TwoRows = TEXT("line one\nline two");
		const TSharedRef<SMwText> Widget = SNew(SMwText).Text(FText::FromString(TwoRows));
		// No atlas: the layout does not need the texture, only the face, and the test draws nothing.
		Widget->SetFont(MakeShared<FMwBitmapFont>(Font), nullptr);

		FMwTextLayoutOptions Options;
		const FMwTextLayout Left = MwLayoutText(Font, TwoRows, Options);
		Options.Align = EMwTextAlign::Center;
		const FMwTextLayout Centred = MwLayoutText(Font, TwoRows, Options);

		Widget->SetAlignment(EMwTextAlign::Center);
		const FMwTextLayout& Got = Widget->GetLayout();
		TestEqual(TEXT("the widget laid out another number of lines"), Got.Lines, Centred.Lines);
		TestEqual(TEXT("the widget laid out another number of glyphs"), Got.Glyphs.Num(), Centred.Glyphs.Num());
		int32 Wrong = 0, Moved = 0;
		for (int32 I = 0; I < Got.Glyphs.Num() && I < Centred.Glyphs.Num() && I < Left.Glyphs.Num(); ++I)
		{
			if (!Near(Got.Glyphs[I].X, Centred.Glyphs[I].X) || !Near(Got.Glyphs[I].Y, Centred.Glyphs[I].Y))
			{
				++Wrong;
			}
			// The second line is the shorter of the two: centring moves its glyphs, leaving them where they were does not.
			if (Got.Glyphs[I].Line == 1 && !Near(Got.Glyphs[I].X, Left.Glyphs[I].X))
			{
				++Moved;
			}
		}
		TestEqual(TEXT("glyphs of the widget not placed as the centred layout"), Wrong, 0);
		TestTrue(TEXT("the second line of a centred widget did not move"), Moved > 0);

		// The same for the text: a widget that is told a new string lays out the new one.
		Widget->SetText(FText::FromString(TEXT("one")));
		TestEqual(TEXT("the widget kept the rows of the old text"), Widget->GetLayout().Lines, 1);
	}
	return !HasAnyErrors();
}
