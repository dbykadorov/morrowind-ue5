#pragma once

#include "CoreMinimal.h"

class FMwDataFiles;

/* The bitmap font of Data Files/Fonts: a .fnt and the .tex it names, read the way FontLoader::loadBitmapFont
   of OpenMW 0.48 reads them (vendor/OpenMW-src/fontloader.cpp) and the way tools/tes3tool/fonts.py does.

   A .fnt is one fixed record: float fontSize, int 1, int 1, char name[284], then 256 GlyphInfo of 14 floats -
   296 + 14336 = 14632 bytes, no counts and no offsets. A slot is a byte of the game's code page, CP437 for an
   English game (fontloader.cpp:206-210). A .tex is int width, int height and width*height*4 bytes of RGBA; the
   ink of the glyphs is in the alpha channel and the RGB is white, so the colour of text is a tint, not a pixel. */

// The header of a .fnt and the record of one slot (fontloader.cpp:272-285).
inline constexpr int32 MwFontNameBytes = 284;
inline constexpr int32 MwFontGlyphFloats = 14;
inline constexpr int32 MwFontGlyphCount = 256;
inline constexpr int32 MwFontHeaderBytes = 4 + 4 + 4 + MwFontNameBytes;
inline constexpr int32 MwFontFileBytes = MwFontHeaderBytes + MwFontGlyphCount * MwFontGlyphFloats * 4;
// The markers MyGUI asks for and the fonts do not provide (fontloader.cpp:474-511): the text cursor reuses the
// '|' of slot 124, and a code point the font has no slot for is drawn with the '?' of slot 63.
inline constexpr int32 MwFontCursorSlot = 124;
inline constexpr int32 MwFontNotDefinedSlot = 63;

// One GlyphInfo. The four corners are fractions of the texture; only top_left.x, top_left.y, top_right.x and
// bottom_left.y make the rect, because bottom_left.x is not top_left.x in the shipped fonts.
struct FMwFontGlyph
{
	float UnusedA = 0.0f;
	float TopLeftX = 0.0f;
	float TopLeftY = 0.0f;
	float TopRightX = 0.0f;
	float TopRightY = 0.0f;
	float BottomLeftX = 0.0f;
	float BottomLeftY = 0.0f;
	float BottomRightX = 0.0f;
	float BottomRightY = 0.0f;
	// "width" of the file: the pen advance, which for a slot with an image is exactly the width of its rect.
	float Advance = 0.0f;
	float Height = 0.0f;
	float UnusedB = 0.0f;
	// "kerning": the x bearing, pen -> left edge of the image. For a slot with no image (the space) the fonts
	// store its width here instead, and leave Advance at 0.
	float Kerning = 0.0f;
	// Pixels from the baseline to the top of the image.
	float Ascent = 0.0f;
};

// The body of a .tex: a size and the pixels, ink in the alpha channel.
struct FMwFontTexture
{
	// The name the .fnt header gives it, as found in Data Files ("fonts/<name>.tex").
	FString Name;
	int32 Width = 0;
	int32 Height = 0;
	TArray<uint8> Rgba;
};

// One .fnt with the .tex it names.
struct FMwBitmapFont
{
	// The file name without its extension ("century_gothic_font_regular").
	FString Name;
	// The design height of a line in pixels: 16 for the regular face, 20 for century_gothic_big.
	float Size = 0.0f;
	FString TextureName;
	TArray<FMwFontGlyph> Glyphs;
	TSharedPtr<FMwFontTexture> Texture;
};

// The bytes of a .fnt. False with Error when they are not the record fontloader.cpp expects.
bool MwParseFont(TConstArrayView<uint8> Bytes, FMwBitmapFont& Out, FString& Error);
// The bytes of a .tex.
bool MwParseFontTexture(TConstArrayView<uint8> Bytes, FMwFontTexture& Out, FString& Error);
// Fonts/<name>.fnt and the .tex its header names, both through Data Files (BSA or loose, case-insensitive).
// The name may be given with or without the .fnt.
bool MwLoadFont(const FMwDataFiles& Files, const FString& Name, FMwBitmapFont& Out, FString& Error);

// The texture rect of a slot in texture pixels: x, y, w, h (fonts.py glyph_box).
FVector4 MwGlyphBox(const FMwFontGlyph& Glyph, int32 TextureWidth, int32 TextureHeight);
// The same rect in whole pixels; empty when the slot carries no image (fonts.py pixel_box and has_ink).
FIntRect MwGlyphRect(const FMwFontGlyph& Glyph, int32 TextureWidth, int32 TextureHeight);
// A slot with a real texture rect.
bool MwGlyphHasInk(const FMwFontGlyph& Glyph, int32 TextureWidth, int32 TextureHeight);
// How far the pen moves: the advance of a slot with an image, the kerning field of one without (fonts.py
// pen_advance - without it the space would not move the pen and words come out glued together).
float MwPenAdvance(const FMwFontGlyph& Glyph);

// The slot a code point is drawn with: its own slot in the CP437 reading of the file, else one of the
// FALLBACK_CODES signs (an em dash is drawn with the hyphen), else the NotDefined marker (fonts.py code_table).
int32 MwFontSlotFor(uint32 CodePoint);
// The glyph of a code point, or null when the font has no such slot at all.
const FMwFontGlyph* MwGlyphForCode(const FMwBitmapFont& Font, uint32 CodePoint);

// Where a line sits in the box it is wrapped to.
enum class EMwTextAlign : uint8
{
	Left,
	Center,
	Right,
};

struct FMwTextLayoutOptions
{
	// Lines are broken to this width and aligned in a box of it; 0 asks for no wrap.
	float WrapWidth = 0.0f;
	EMwTextAlign Align = EMwTextAlign::Left;
	// A whole-number zoom of the bitmap: the glyphs are drawn 1:1 at 1 (spec 4 of step 21).
	int32 Scale = 1;
};

// One drawn glyph: the atlas rect of the slot and the box it is painted into, in the widget's own pixels.
struct FMwTextGlyph
{
	uint32 Code = 0;
	int32 Slot = 0;
	int32 Line = 0;
	FIntRect Source = FIntRect();
	float X = 0.0f;
	float Y = 0.0f;
	float Width = 0.0f;
	float Height = 0.0f;
};

// A laid out text: what SMwText draws and what it asks the layout for.
struct FMwTextLayout
{
	TArray<FMwTextGlyph> Glyphs;
	// The pen width of every line, spaces included.
	TArray<float> LineWidths;
	int32 Lines = 0;
	float FontSize = 0.0f;
	// The height of a line box: the fontSize of the .fnt, scaled (the decision of the step 21 spec).
	float LineHeight = 0.0f;
	// The widest line: the width an unwrapped text asks for.
	float TextWidth = 0.0f;
	// The box the lines were aligned in: the wrap width, or the widest line without one.
	float Width = 0.0f;
	// Lines * LineHeight.
	float Height = 0.0f;
};

// Lays a text out with the rules of fonts.py layout_text: the pen moves by MwPenAdvance, the image of a glyph
// sits Kerning right of the pen and FontSize - Ascent below the top of its line box, a slot with no image moves
// the pen and draws nothing, words break at spaces and a word wider than the box keeps its own line.
// Code points outside the basic plane are not split into surrogate pairs: these fonts have no such glyph.
FMwTextLayout MwLayoutText(const FMwBitmapFont& Font, const FString& Text, const FMwTextLayoutOptions& Options);
